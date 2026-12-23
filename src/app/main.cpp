#include <print>

#include "app/API.hpp"
#include "app/control.hpp"
#include "app/main_loop.hpp"
#include "app/state_manager.hpp"
#include "utils/log.hpp"
#include "utils/struct.hpp"

using namespace std;

int main(int argc, char** argv) {
	if(argc > 1)
		return Control::send(argv[1]);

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
		return 1;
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
