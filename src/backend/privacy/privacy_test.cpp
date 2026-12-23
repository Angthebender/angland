#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <print>
#include <source_location>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include "backend/privacy/detect.hpp"
#include "backend/privacy/privacy.hpp"
#include "backend/privacy/source.hpp"
#include "backend/timer.hpp"

using namespace std;
using namespace std::chrono;
using namespace Privacy::Detail;

namespace {

int failures{};

void check(bool is_ok, string_view what, source_location at = source_location::current()) {
	if(is_ok)
		return;
	++failures;
	println(stderr, "FAILED line {}: {}", at.line(), what);
}

void test_nodes() {
	check(classify_node("Audio/Source", "") == NodeKind::Source, "microphone");
	check(classify_node("Audio/Source/Virtual", "") == NodeKind::Source, "virtual microphone");
	check(classify_node("Audio/Sink", "") == NodeKind::Other, "sink");
	check(classify_node("Stream/Input/Audio", "Capture") == NodeKind::Recorder, "recorder");
	check(classify_node("Stream/Output/Audio", "") == NodeKind::Other, "player");
	check(classify_node("Stream/Input/Video", "") == NodeKind::Other, "video consumer");
	check(classify_node("", "Duplex") == NodeKind::Recorder, "JACK client");
	check(classify_node("", "Filter") == NodeKind::Other, "equalizer");
	check(classify_node("Audio/Sourcerer", "") == NodeKind::Other, "similar name");

	check(is_listening_app({}), "plain stream");
	check(!is_listening_app({.stream_monitor_ = "true"}), "level meter");
	check(!is_listening_app({.link_group_ = "echo-cancel-1"}), "inner end of a filter");

	check(is_real_camera({.device_api_ = "v4l2", .v4l2_driver_ = "uvcvideo"}), "webcam");
	check(is_real_camera({.device_api_ = "libcamera"}), "libcamera");
	check(!is_real_camera({}), "shared screen");
	check(!is_real_camera({.device_api_ = "v4l2", .v4l2_driver_ = "v4l2 loopback"}), "loopback");
}

void test_graph() {
	Graph g{};
	check(g.add_node(1, NodeKind::Source, "mic", 100), "add source");
	check(!g.add_node(2, NodeKind::Other, "sink", 100), "sinks are not kept");
	check(g.add_node(3, NodeKind::Recorder, "app", 101), "add recorder");
	check(!g.add_node(3, NodeKind::Recorder, "app", 101), "no id twice");
	g.set_running(3, true);
	g.set_counted(3, true);
	check(!g.is_mic_in_use(), "not linked");
	g.add_link(10, 2, 3);
	check(!g.is_mic_in_use(), "records a monitor");
	g.add_link(11, 1, 3);
	check(g.is_mic_in_use(), "records the microphone");
	g.set_running(3, false);
	check(!g.is_mic_in_use(), "corked");
	g.set_running(3, true);
	g.set_counted(3, false);
	check(!g.is_mic_in_use(), "level meter");
	g.set_counted(3, true);
	g.add_own_client(101);
	check(!g.is_mic_in_use(), "our own stream");
	g.remove(101);
	check(g.is_mic_in_use(), "client id reused");
	g.remove(11);
	check(!g.is_mic_in_use(), "link gone");
	g.add_link(12, 1, 3);
	g.remove(1);
	check(!g.is_mic_in_use(), "microphone gone");

	check(g.add_node(4, NodeKind::Source, "mic", 100), "add source again");
	check(g.find_source("mic") == 4, "find source");
	check(g.find_source("app") == k_no_id, "a recorder is no source");
	check(g.find_source("sink") == k_no_id, "a monitor is no source");
	check(g.find_source("") == k_no_id, "no default");
	check(g.add_node(5, NodeKind::Source, string(100000, 'x'), 100), "endless name");
	check(g.find_source(string(100000, 'x')) == k_no_id, "endless name is not stored");

	check(g.add_node(6, NodeKind::Camera, "cam", 100), "add camera");
	g.set_running(6, true);
	check(!g.is_camera_in_use(), "unknown camera");
	g.set_counted(6, true);
	check(g.is_camera_in_use(), "camera streams");
	g.set_running(6, false);
	check(!g.is_camera_in_use(), "camera idle");

	for(uint32_t id{1000}; id < 1000 + 2 * k_max_nodes; ++id)
		g.add_node(id, NodeKind::Recorder, "", 1);
	check(!g.add_node(9999, NodeKind::Recorder, "", 1), "bounded");
}

void test_debounce() {
	const auto start{Debounce::Clock::now()};
	Debounce   d{300ms, 200ms};
	d.feed(true, start);
	d.commit(start + 299ms);
	check(!d.get(), "too early");
	d.feed(false, start + 299ms);
	check(!d.get_deadline(), "a probe leaves nothing to do");
	d.commit(start + 400ms);
	check(!d.get(), "a probe never shows");
	d.feed(true, start + 1s);
	d.feed(true, start + 1200ms);
	d.commit(start + 1300ms);
	check(d.get() && !d.get_deadline(), "shown after the delay, repeats do not extend it");
	d.feed(false, start + 2s);
	d.feed(true, start + 2100ms);
	d.commit(start + 2300ms);
	check(d.get(), "a short gap stays shown");
	d.feed(false, start + 3s);
	d.commit(start + 3200ms);
	check(!d.get(), "removed");
}

void test_probes() {
	ProbeFilter f{};
	const auto  probe_both = [&f] {
		for(const int device : {1, 2, 1}) {
			f.add(device, true);
			f.add(device, false);
		}
	};
	probe_both();
	check(!f.is_known(), "new burst");
	f.examine();
	f.learn(false);
	check(!f.is_known(), "an empty burst is never known");
	probe_both();
	check(f.is_known(), "same burst again");
	f.add(1, true);
	check(!f.is_known(), "a burst with an open at its end");
	f.examine();
	f.learn(false);
	probe_both();
	f.add(1, true);
	check(!f.is_known(), "an open device is never learned");
	f.examine();
	f.learn(true);
	probe_both();
	check(!f.is_known(), "a change forgets all");
	f.drop();
	f.add(1, false);
	f.examine();
	f.learn(false);
	f.add(1, false);
	check(!f.is_known(), "a lone close is never learned");
	f.drop();
	for(int i{}; i < 100; ++i) {
		f.add(1, true);
		f.add(1, false);
	}
	f.examine();
	f.learn(false);
	for(int i{}; i < 100; ++i) {
		f.add(1, true);
		f.add(1, false);
	}
	check(!f.is_known(), "endless bursts are not learned");
}

void test_devices() {
	check(is_video_name("video0") && is_video_name("video12"), "devices");
	check(!is_video_name("video") && !is_video_name("video0x") && !is_video_name("video123456") &&
			!is_video_name("v4l-subdev0") && !is_video_name("../video0"),
		"other names");
	constexpr string_view usb{"../../devices/pci0000:00/usb1/1-1/video4linux/video0"};
	check(is_capture_device("E:ID_V4L_VERSION=2\nE:ID_V4L_CAPABILITIES=:capture:\nE:ID_BUS=usb\n", usb), "camera");
	check(!is_capture_device("E:ID_V4L_CAPABILITIES=:\nE:X=:capture:\n", usb), "metadata node");
	check(!is_capture_device("E:ID_V4L_CAPABILITIES=:video_output:", usb), "output");
	check(is_capture_device("", ""), "unknown counts");
	check(!is_capture_device("E:ID_V4L_CAPABILITIES=:capture:\n", "../../devices/virtual/video4linux/video9"),
		"loopback");
	check(is_media_daemon("/usr/bin/pipewire", 0) && is_media_daemon("/usr/bin/wireplumber", 0), "daemons");
	check(!is_media_daemon("/home/x/pipewire", 1000), "somebody posing as the daemon");
	check(!is_media_daemon("/usr/bin/pipewire-evil", 0) && !is_media_daemon("", 0), "other programs");
}

void run_for(milliseconds time) {
	const auto end{steady_clock::now() + time};
	for(;;) {
		const auto left{duration_cast<milliseconds>(end - steady_clock::now()).count()};
		if(left <= 0)
			return;
		pollfd fds[]{{Timer::get_timer_fd(), POLLIN, 0}, {Privacy::get_fd(), POLLIN, 0}};
		poll(fds, 2, static_cast<int>(left));
		if(fds[0].revents)
			Timer::handle_events();
		if(fds[1].revents)
			Privacy::process();
	}
}

bool is_on() {
	return Privacy::get_state().is_camera_on_;
}

// Another process that holds the file open; its end closes it.
pid_t hold(const string& file) {
	const pid_t child{fork()};
	if(child == 0) {
		if(open(file.c_str(), O_RDWR) == -1)
			_exit(1);
		pause();
		_exit(0);
	}
	return child;
}

void release(pid_t child) {
	kill(child, SIGKILL);
	waitpid(child, nullptr, 0);
}

void probe(const string& file) {
	close(open(file.c_str(), O_RDWR));
}

int count_fds() {
	int n{};
	for([[maybe_unused]] const auto& entry : filesystem::directory_iterator{"/proc/self/fd"})
		++n;
	return n;
}

void test_camera() {
	char         pattern[]{"/tmp/angland-privacy-XXXXXX"};
	const string root{mkdtemp(pattern)};
	const string dev{root + "/dev"};
	const string proc{root + "/proc"};
	filesystem::create_directories(dev);
	filesystem::create_directories(proc);
	const auto add_device = [&](string_view name) { ofstream{format("{}/{}", dev, name)}; };
	add_device("video0");
	add_device("video-not");

	// PipeWire is left out: only the file side runs here.
	Timer::init();
	const int fds_before{count_fds()};
	Privacy::init({.dev_ = dev, .udev_ = root, .video_class_ = root});

	run_for(500ms);
	check(!is_on(), "nobody holds it");

	pid_t app{hold(dev + "/video0")};
	run_for(150ms);
	check(!is_on(), "not yet: it may be a probe");
	run_for(500ms);
	check(is_on(), "held");
	release(app);
	run_for(400ms);
	check(!is_on(), "released");

	bool was_on{};
	for(int i{}; i < 20; ++i) {
		probe(dev + "/video0");
		run_for(50ms);
		was_on = was_on || is_on();
	}
	run_for(500ms);
	check(!was_on && !is_on(), "probes never show");

	app = hold(dev + "/video0");
	run_for(700ms);
	check(is_on(), "an app that probed before now holds it");
	for(int i{}; i < 5; ++i) {
		probe(dev + "/video0");
		run_for(250ms);
	}
	check(is_on(), "probes by others change nothing");
	release(app);
	run_for(400ms);
	check(!is_on(), "released after probes");

	app = hold(dev + "/video0");
	const pid_t other{hold(dev + "/video0")};
	run_for(600ms);
	release(app);
	run_for(400ms);
	check(is_on(), "the second app still has it");
	release(other);
	run_for(400ms);
	check(!is_on(), "both gone");

	run_for(100ms);
	add_device("video7");
	run_for(100ms);
	app = hold(dev + "/video7");
	run_for(700ms);
	check(is_on(), "hotplugged device");
	filesystem::remove(dev + "/video7");
	run_for(500ms);
	release(app);
	run_for(500ms);
	check(!is_on(), "unplugged while in use");

	Privacy::shutdown();
	check(count_fds() == fds_before, "no fd left");

	app = hold(dev + "/video0");
	run_for(50ms);
	Privacy::init({.dev_ = dev, .udev_ = root, .video_class_ = root});
	run_for(700ms);
	check(is_on(), "in use before we started");
	release(app);
	run_for(400ms);
	Privacy::shutdown();

	// Nobody visible in /proc: another user's process.
	Privacy::init({.dev_ = dev, .proc_ = proc, .udev_ = root, .video_class_ = root});
	run_for(500ms);
	app = hold(dev + "/video0");
	run_for(600ms);
	check(is_on(), "held by a hidden process");
	release(app);
	run_for(400ms);
	check(!is_on(), "released by a hidden process");

	// A made up process that is only a symlink away from the device.
	filesystem::create_directories(proc + "/4242/fd");
	filesystem::create_symlink(dev + "/video0", proc + "/4242/fd/3");
	probe(dev + "/video0");
	run_for(600ms);
	check(is_on(), "found through the injected proc");
	Privacy::shutdown();

	// Shutdown while a scan is due or running.
	for(int i{}; i < 50; ++i) {
		Privacy::init({.dev_ = dev, .udev_ = root, .video_class_ = root});
		run_for(milliseconds{299 + i % 4});
		Privacy::shutdown();
	}
	check(count_fds() == fds_before, "no fd left after 50 restarts");
	Timer::shutdown();
	filesystem::remove_all(root);
}

}

int main() {
	test_nodes();
	test_graph();
	test_debounce();
	test_probes();
	test_devices();
	test_camera();
	println("{}", failures == 0 ? "ok" : format("{} failed", failures));
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
