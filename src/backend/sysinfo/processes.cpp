#include "backend/sysinfo/processes.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <csignal>
#include <filesystem>
#include <system_error>
#include <utility>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

namespace {

constexpr int k_kernel_threads{2}; // the parent of all of them

constexpr array<string_view, 10> k_interpreters{"python", "node", "bash", "sh", "zsh", "fish", "perl", "ruby", "java", "dash"};

constexpr array<string_view, 21> k_essential{"angland", "Hyprland", "hyprland", "sway", "niri", "kwin_wayland", "Xwayland", "systemd",
	"sddm", "greetd", "login", "dbus-daemon", "dbus-broker", "dbus-broker-launch", "pipewire", "pipewire-pulse", "wireplumber",
	"sshd", "start-hyprland", "uwsm", "hyprlock"};

class Folder {
public:
	explicit Folder(const char* path) : dir_{opendir(path)} {}
	Folder(const Folder&)            = delete;
	Folder& operator=(const Folder&) = delete;
	~Folder() {
		if(dir_)
			closedir(dir_);
	}
	dirent* next() { return dir_ ? readdir(dir_) : nullptr; }
	[[nodiscard]] int get_fd() const { return dir_ ? dirfd(dir_) : -1; }

private:
	DIR* dir_{};
};

template<size_t N>
string_view read_file(int folder, const string& path, array<char, N>& buffer) {
	const int fd{openat(folder, path.c_str(), O_RDONLY | O_CLOEXEC)};
	if(fd == -1)
		return {};
	const ssize_t size{::read(fd, buffer.data(), buffer.size())};
	close(fd);
	return size > 0 ? string_view{buffer.data(), static_cast<size_t>(size)} : string_view{};
}

/// @brief Takes the next number of a line of them.
optional<uint64_t> take_number(string_view& text) {
	text.remove_prefix(min(text.find_first_not_of(' '), text.size()));
	const bool is_negative{text.starts_with('-')};
	if(is_negative)
		text.remove_prefix(1);
	uint64_t value{};
	const auto [end, error]{from_chars(text.data(), text.data() + text.size(), value)};
	if(error != errc{})
		return nullopt;
	text.remove_prefix(static_cast<size_t>(end - text.data()));
	return is_negative ? 0 : value;
}

string_view get_file_name(string_view path) {
	return path.substr(path.rfind('/') + 1); // npos + 1 is 0
}

bool is_interpreter(string_view name) {
	return ranges::any_of(k_interpreters, [name](string_view i) {
		return name.starts_with(i) && name.find_first_not_of("0123456789.", i.size()) == string_view::npos;
	});
}

string read_link(int folder, const string& path) {
	array<char, 1024> buffer{};
	const ssize_t     size{readlinkat(folder, path.c_str(), buffer.data(), buffer.size())};
	return size > 0 ? string{buffer.data(), static_cast<size_t>(size)} : string{};
}

}

namespace SysInfo {

optional<Stat> parse_stat(string_view line) {
	const size_t open{line.find('(')};
	const size_t close{line.rfind(')')};
	if(open == string_view::npos || close == string_view::npos || close < open || close + 3 >= line.size())
		return nullopt;
	Stat out{.name_ = line.substr(open + 1, close - open - 1)};
	string_view rest{line.substr(close + 3)}; // past ") S"
	for(int field{4}; field <= 22; ++field) {
		const auto value{take_number(rest)};
		if(!value)
			return nullopt;
		if(field == 4)
			out.parent_ = static_cast<int>(*value);
		else if(field == 14 || field == 15) // in user code and in the kernel
			out.ticks_ += *value;
		else if(field == 22)
			out.started_ = *value;
	}
	return out;
}

string name_program(string_view file, string_view arguments, string_view fallback) {
	constexpr string_view k_gone{" (deleted)"}; // updated while it runs
	if(file.ends_with(k_gone))
		file.remove_suffix(k_gone.size());
	const string_view name{get_file_name(file)};
	// Some programs live in a file named after their version, "claude/2.1.358".
	if(name.find_first_not_of("0123456789.") == string_view::npos)
		return string{fallback};
	if(!is_interpreter(name))
		return string{name};
	// The first argument that is no option is the script.
	size_t at{arguments.find('\0')};
	while(at != string_view::npos && at + 1 < arguments.size()) {
		const size_t      end{arguments.find('\0', at + 1)};
		const string_view argument{arguments.substr(at + 1, end == string_view::npos ? end : end - at - 1)};
		if(!argument.empty() && !argument.starts_with('-'))
			return string{get_file_name(argument)};
		if(argument == "-c" || argument == "-m")
			break; // code or a module, not a file
		at = end;
	}
	return string{name};
}

bool is_essential(string_view name) {
	return ranges::contains(k_essential, name) || is_interpreter(name) || name.starts_with("systemd") || name.starts_with("xdg-");
}

Activity ActivityReader::read() {
	Activity out{.memory_ = Usage::read_memory()};
	const Usage::Times now{Usage::read_times()};
	const uint64_t     elapsed{now.total_ > last_.total_ ? now.total_ - last_.total_ : 0};
	const bool         can_compare{last_.total_ != 0 && elapsed != 0};
	if(can_compare && now.idle_ >= last_.idle_ && now.idle_ - last_.idle_ <= elapsed)
		out.cpu_ = static_cast<float>(elapsed - (now.idle_ - last_.idle_)) * 100.f / static_cast<float>(elapsed);
	last_ = now;

	const uid_t                   own{getuid()};
	const auto                    page{static_cast<uint64_t>(sysconf(_SC_PAGESIZE))};
	unordered_map<string, size_t> index{};
	array<char, 1024>             buffer{};
	for(auto& [pid, known] : known_)
		known.is_seen_ = false;

	Folder proc{"/proc"};
	while(const dirent* const entry{proc.next()}) {
		const string_view folder{entry->d_name};
		int               pid{};
		if(from_chars(folder.data(), folder.data() + folder.size(), pid).ptr != folder.data() + folder.size() || pid <= 0)
			continue;
		const string path{folder};
		const auto   stat{parse_stat(read_file(proc.get_fd(), path + "/stat", buffer))};
		if(!stat || pid == k_kernel_threads || stat->parent_ == k_kernel_threads)
			continue;

		Known& known{known_[pid]};
		const bool is_new{known.started_ != stat->started_ || known.name_.empty()};
		if(is_new) {
			known = {.started_ = stat->started_, .ticks_ = stat->ticks_};
			struct stat info{};
			known.is_own_ = fstatat(proc.get_fd(), path.c_str(), &info, 0) == 0 && info.st_uid == own;
			const string      fallback{stat->name_}; // before the buffer is used again
			const string      file{read_link(proc.get_fd(), path + "/exe")};
			const string_view arguments{file.empty() ? string_view{} : read_file(proc.get_fd(), path + "/cmdline", buffer)};
			known.name_ = name_program(file, arguments, fallback);
		}
		known.is_seen_ = true;
		const uint64_t ticks{stat->ticks_ > known.ticks_ ? stat->ticks_ - known.ticks_ : 0};
		known.ticks_ = stat->ticks_;

		string_view pages{read_file(proc.get_fd(), path + "/statm", buffer)};
		static_cast<void>(take_number(pages)); // the size of its address space
		const uint64_t resident{take_number(pages).value_or(0)};
		const uint64_t shared{take_number(pages).value_or(0)};

		const auto [it, is_first]{index.try_emplace(known.name_, out.programs_.size())};
		if(is_first)
			out.programs_.push_back({.name_ = known.name_, .can_quit_ = !is_essential(known.name_)});
		Program& program{out.programs_[it->second]};
		if(can_compare)
			program.cpu_ += static_cast<float>(ticks) * 100.f / static_cast<float>(elapsed);
		program.memory_ += (resident > shared ? resident - shared : 0) * page;
		program.processes_.push_back({.pid_ = pid, .started_ = stat->started_});
		program.can_quit_ &= known.is_own_;
	}
	erase_if(known_, [](const auto& entry) { return !entry.second.is_seen_; });
	return out;
}

void quit(const Program& program) {
	if(!program.can_quit_)
		return;
	array<char, 1024> buffer{};
	for(const Process& p : program.processes_) {
		const auto stat{parse_stat(read_file(AT_FDCWD, "/proc/" + to_string(p.pid_) + "/stat", buffer))};
		if(stat && stat->started_ == p.started_)
			kill(p.pid_, SIGTERM);
	}
}

}
