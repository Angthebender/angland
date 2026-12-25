#include <print>
#include <string>
#include <string_view>

#include <unistd.h>

#include "app/API.hpp"
#include "app/control.hpp"
#include "app/main_loop.hpp"
#include "app/state_manager.hpp"
#include "utils/log.hpp"
#include "utils/struct.hpp"

using namespace std;

namespace {
constexpr int k_already_running{3}; // the service does not start again after this one
}

int main(int argc, char** argv) {
	const string_view command{argc > 1 ? argv[1] : ""};
	if(command == "settings") {
		Control::open_settings(argc > 2 ? argv[2] : "");
		return 0;
	}
	if(command.empty() || command == "start") {
		// From a terminal it goes to the background; a service or a script keeps it as its child.
		if(isatty(STDIN_FILENO) && isatty(STDOUT_FILENO))
			if(const int result{Control::start_in_background()}; result != Control::k_go_on)
				return result;
	} else if(command != "run") {
		string line{command};
		for(int i{2}; i < argc; ++i)
			line.append(" ").append(argv[i]);
		return Control::send(line);
	}

	Api::select_backend(argv);

	frame_logger(Log::LogLevel::Debug,
		"This build was compiled in debug mode.",
		"Performance may be reduced and additional debug output may appear.",
		"Run this command to switch to release version",
		"cmake --preset release-gcc",
		"cmake --build --preset release-gcc",
		"./build/release-gcc/angland"
		);

	if(!Control::init()) {
		println(stderr, "angland is already running; `angland help` lists what it can be told");
		return k_already_running;
	}
	MainLoop::init();
	Api::select_for_wayland();

	Api::init();

	const StateManager::Resources resources{
		.main_font_ = Api::load_font("Inter", 15, Text::Weight::DemiBold),
		.title_     = Api::load_font("Inter", 15, Text::Weight::DemiBold),
		.artist_    = Api::load_font("Inter", 13, Text::Weight::Medium),
		.time_      = Api::load_font("Inter", 11, Text::Weight::Medium),
		.label_     = Api::load_font("Inter", 13, Text::Weight::DemiBold),
	};

	StateManager::init(resources);
	StateManager::start();

	Api::run();
	Api::shutdown();
	return 0;
}
