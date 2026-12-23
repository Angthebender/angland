#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <dirent.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include "backend/privacy/detect.hpp"
#include "backend/privacy/source.hpp"
#include "utils/log.hpp"

using namespace std;
using namespace std::chrono;

namespace {

using namespace Privacy::Detail;

// A device that is only probed is closed again long before the first delay ends.
constexpr auto k_show_delay{300ms};
constexpr auto k_hide_delay{100ms};
constexpr auto k_longest_delay{1s}; // while devices keep being opened
// inotify merges equal neighbours, so a real open could hide in a known burst. It is found this late at worst.
constexpr auto   k_verify_delay{30s};
constexpr size_t k_max_devices{32};
constexpr int    k_max_fds{65536}; // looked at per process

struct Device {
	string name_{};
	int    watch_{-1};
	bool   is_open_{};  // the last event was an open
	bool   was_open_{}; // the same when the scan started, and nothing happened since
};

struct Found {
	string name_{};
	ino_t  inode_{};
	dev_t  file_system_{};
	dev_t  device_{};
	bool   is_held_{};    // by an app
	bool   is_visible_{}; // by anything whose files we may see
};

struct Scan {
	vector<Found> cameras_{};
	int           done_fd_{-1};
	jthread       thread_{};
};

Privacy::Paths   paths{};
int              epoll_fd{-1};
int              inotify_fd{-1};
int              done_fd{-1};
int              timer_fd{-1}; // not a Timer event: that would draw a frame each time
int              directory_watch{-1};
vector<Device>   devices{};
unique_ptr<Scan> scan{};

using TimePoint = steady_clock::time_point;

ProbeFilter         probes{};
optional<TimePoint> first_event{}; // that no scan has looked into
optional<TimePoint> scan_due{};
optional<TimePoint> verify_due{};
bool                is_camera_held{};

class Fd {
public:
	explicit Fd(int fd) :
		fd_{fd} {}

	~Fd() {
		if(fd_ != -1)
			close(fd_);
	}

	Fd(const Fd&)            = delete;
	Fd& operator=(const Fd&) = delete;

	int get() const { return fd_; }

	bool is_valid() const { return fd_ != -1; }

private:
	int fd_{-1};
};

// Calls f with each entry's name until it returns false. Unlike readdir() it does not allocate.
template<typename F>
void for_each_entry(int directory, F&& f) {
	alignas(dirent64) array<char, 4096> buffer{};
	for(;;) {
		const ssize_t size{getdents64(directory, buffer.data(), buffer.size())};
		if(size <= 0)
			return;
		for(ssize_t at{}; at < size;) {
			const auto* const entry{reinterpret_cast<const dirent64*>(buffer.data() + at)};
			if(!f(static_cast<const char*>(entry->d_name)))
				return;
			at += entry->d_reclen;
		}
	}
}

string_view read_link(int directory, const char* name, span<char> buffer) {
	const ssize_t size{readlinkat(directory, name, buffer.data(), buffer.size())};
	return size > 0 ? string_view{buffer.data(), static_cast<size_t>(size)} : string_view{};
}

vector<Found> find_cameras(const Privacy::Paths& from) {
	vector<Found> cameras{};
	const Fd      dev{open(from.dev_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
	if(!dev.is_valid())
		return cameras;
	for_each_entry(dev.get(), [&](const char* name) {
		struct stat status{};
		if(!is_video_name(name) || fstatat(dev.get(), name, &status, 0) == -1)
			return true;
		array<char, 4096> data{};
		array<char, 512>  link{};
		const string      id{format("{}/c{}:{}", from.udev_, major(status.st_rdev), minor(status.st_rdev))};
		const Fd          udev{open(id.c_str(), O_RDONLY | O_CLOEXEC)};
		const ssize_t     size{udev.is_valid() ? read(udev.get(), data.data(), data.size()) : 0};
		const string_view text{data.data(), static_cast<size_t>(max<ssize_t>(size, 0))};
		if(is_capture_device(text, read_link(AT_FDCWD, format("{}/{}", from.video_class_, name).c_str(), link)))
			cameras.push_back({name, status.st_ino, status.st_dev, status.st_rdev});
		return cameras.size() < k_max_devices;
	});
	return cameras;
}

bool is_daemon(int process) {
	array<char, 512>  buffer{};
	const string_view exe{read_link(process, "exe", buffer)};
	struct stat       status{};
	return !exe.empty() && fstatat(process, "exe", &status, 0) == 0 && is_media_daemon(exe, status.st_uid);
}

void look_at_process(int process, const string_view dev_name, vector<Found>& cameras) {
	const Fd files{openat(process, "fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
	if(!files.is_valid())
		return; // another user's
	int count{};
	for_each_entry(files.get(), [&](const char* name) {
		array<char, 512>  buffer{};
		const string_view target{read_link(files.get(), name, buffer)};
		// The path is only a filter, a sandbox may show another one. It keeps stat() away from dead network mounts.
		const size_t slash{target.rfind('/')};
		if(slash == string_view::npos || !is_video_name(target.substr(slash + 1)) ||
			!target.substr(0, slash).ends_with(dev_name))
			return ++count < k_max_fds;
		struct stat status{};
		if(fstatat(files.get(), name, &status, 0) == -1)
			return ++count < k_max_fds;
		for(Found& camera : cameras) {
			const bool is_same_file{status.st_ino == camera.inode_ && status.st_dev == camera.file_system_};
			if(!is_same_file && !(S_ISCHR(status.st_mode) && status.st_rdev == camera.device_))
				continue;
			camera.is_visible_ = true;
			camera.is_held_    = camera.is_held_ || !is_daemon(process);
		}
		return ++count < k_max_fds;
	});
}

// Runs on its own thread: reading every process's open files takes longer than a frame.
void run_scan(const stop_token& stop, const Privacy::Paths& from, Scan& result) {
	result.cameras_ = find_cameras(from);
	const Fd proc{open(from.proc_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
	if(proc.is_valid() && !result.cameras_.empty()) {
		const string      own{to_string(getpid())};
		const string_view dev{from.dev_};
		const string_view dev_name{dev.substr(dev.rfind('/') + 1)};
		for_each_entry(proc.get(), [&](const char* name) {
			if(name[0] >= '0' && name[0] <= '9' && own != name) {
				const Fd process{openat(proc.get(), name, O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
				if(process.is_valid())
					look_at_process(process.get(), dev_name, result.cameras_);
			}
			return !stop.stop_requested() && !ranges::all_of(result.cameras_, &Found::is_held_);
		});
	}
	eventfd_write(result.done_fd_, 1);
}

void arm_timer() {
	optional<TimePoint> due{scan_due};
	if(verify_due)
		due = due ? min(*due, *verify_due) : *verify_due;
	itimerspec spec{};
	if(due && !scan) { // a running scan arms it again when it is done
		const auto time{due->time_since_epoch()};
		spec.it_value.tv_sec  = duration_cast<seconds>(time).count();
		spec.it_value.tv_nsec = duration_cast<nanoseconds>(time % 1s).count();
	}
	timerfd_settime(timer_fd, TFD_TIMER_ABSTIME, &spec, nullptr);
}

void start_scan() {
	first_event.reset();
	scan_due.reset();
	verify_due.reset();
	probes.examine();
	for(Device& device : devices)
		device.was_open_ = device.is_open_;
	scan           = make_unique<Scan>();
	scan->done_fd_ = done_fd;
	try {
		scan->thread_ = jthread{[result = scan.get()](const stop_token& stop) { run_scan(stop, paths, *result); }};
	} catch(const system_error& error) {
		Log::logger(Log::LogLevel::Warning, "Privacy: cannot start a thread: {}", error.what());
		scan.reset();
	}
}

void schedule_scan() {
	const auto now{steady_clock::now()};
	if(probes.is_known()) {
		probes.drop();
		first_event.reset();
		scan_due.reset();
		if(!verify_due)
			verify_due = now + k_verify_delay;
	} else {
		if(!first_event)
			first_event = now;
		scan_due = min(now + (is_camera_held ? k_hide_delay : k_show_delay), *first_event + k_longest_delay);
	}
	arm_timer();
}

void finish_scan() {
	eventfd_t count{};
	if(eventfd_read(done_fd, &count) == -1 || !scan)
		return;
	scan->thread_.join();
	const vector<Found> cameras{std::move(scan->cameras_)};
	scan.reset();
	const bool is_held{ranges::any_of(cameras, [](const Found& camera) {
		if(camera.is_visible_)
			return camera.is_held_;
		// Opened and not closed, by a process whose files are hidden from us: another user's, or root's.
		const auto device{ranges::find(devices, camera.name_, &Device::name_)};
		return device != devices.end() && device->was_open_;
	})};
	probes.learn(exchange(is_camera_held, is_held) != is_held);
	request_update();
	arm_timer();
}

void check_timer() {
	uint64_t count{};
	if(read(timer_fd, &count, sizeof(count)) == sizeof(count) && !scan)
		start_scan();
}

// Watching a node needs no open(): the camera does not notice it.
void watch_device(const string_view name) {
	if(ranges::contains(devices, name, &Device::name_) || devices.size() >= k_max_devices)
		return;
	const string path{format("{}/{}", paths.dev_, name)};
	const int    watch{inotify_add_watch(inotify_fd, path.c_str(), IN_OPEN | IN_CLOSE)};
	if(watch == -1)
		return; // udev grants access a moment after the node appears; that is an IN_ATTRIB
	devices.push_back({.name_ = string{name}, .watch_ = watch});
}

void watch_all() {
	directory_watch = inotify_add_watch(inotify_fd, paths.dev_.c_str(), IN_CREATE | IN_ATTRIB | IN_ONLYDIR);
	const Fd dev{open(paths.dev_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
	if(!dev.is_valid())
		return;
	for_each_entry(dev.get(), [](const char* name) {
		if(is_video_name(name))
			watch_device(name);
		return true;
	});
}

bool handle_event(const inotify_event& event) {
	if(event.mask & IN_Q_OVERFLOW) {
		probes.reset();
		return true;
	}
	if(event.wd == directory_watch) {
		const string_view name{event.len > 0 ? static_cast<const char*>(event.name) : ""};
		const size_t      count{devices.size()};
		if(is_video_name(name))
			watch_device(name);
		if(devices.size() == count)
			return false;
		probes.reset();
		return true;
	}
	const auto device{ranges::find(devices, event.wd, &Device::watch_)};
	if(device == devices.end())
		return false;
	if(event.mask & IN_IGNORED) { // unplugged
		devices.erase(device);
		probes.reset();
		return true;
	}
	if(!(event.mask & (IN_OPEN | IN_CLOSE)))
		return false;
	device->is_open_  = (event.mask & IN_OPEN) != 0;
	device->was_open_ = false;
	probes.add(event.wd, device->is_open_);
	return true;
}

void read_events() {
	alignas(inotify_event) array<char, 4096> buffer{};
	bool                                     has_changed{};
	// Bounded per wakeup; epoll reports what is left.
	for(int i{}; i < 16; ++i) {
		const ssize_t size{read(inotify_fd, buffer.data(), buffer.size())};
		if(size <= 0)
			break;
		for(ssize_t at{}; at < size;) {
			const auto* const event{reinterpret_cast<const inotify_event*>(buffer.data() + at)};
			has_changed = handle_event(*event) || has_changed;
			at += static_cast<ssize_t>(sizeof(inotify_event) + event->len);
		}
	}
	if(has_changed)
		schedule_scan();
}

bool watch_fd(int fd) {
	epoll_event event{.events = EPOLLIN, .data = {.fd = fd}};
	return fd != -1 && epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &event) == 0;
}

}

namespace Privacy::Camera {

void init(Paths arg_paths) {
	if(epoll_fd != -1)
		return;
	paths      = std::move(arg_paths);
	epoll_fd   = epoll_create1(EPOLL_CLOEXEC);
	inotify_fd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
	done_fd    = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	timer_fd   = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
	if(epoll_fd == -1 || !watch_fd(inotify_fd) || !watch_fd(done_fd) || !watch_fd(timer_fd)) {
		Log::logger(Log::LogLevel::Warning, "Privacy: cannot watch the cameras: {}", strerror(errno));
		shutdown();
		return;
	}
	watch_all();
	if(!devices.empty())
		schedule_scan();
}

void shutdown() {
	scan.reset(); // stops and joins the thread
	for(int* const fd : {&inotify_fd, &done_fd, &timer_fd, &epoll_fd})
		if(*fd != -1)
			close(exchange(*fd, -1));
	devices.clear();
	probes.reset();
	first_event.reset();
	scan_due.reset();
	verify_due.reset();
	directory_watch = -1;
	is_camera_held  = false;
}

int get_fd() {
	return epoll_fd;
}

void process() {
	if(epoll_fd == -1)
		return;
	read_events(); // first: a close that came during the scan outdates its result
	finish_scan();
	check_timer();
}

bool is_held() {
	return is_camera_held;
}

}
