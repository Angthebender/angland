#pragma once

#include <chrono>

#include "backend/calendar/own.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

// One line to write or change an event of one's own, below the month: "Lunch 1pm-2pm".
namespace EventEditor {

struct Desc {
	FontHandle body_{};
	FontHandle caption_{};
	Own::Event event_{}; // id 0 for a new one; its day is the one chosen
	float      x_{};
	float      y_{};
	float      width_{};
	void (*on_done_)(std::chrono::local_days day){}; // saved, deleted or given up; may stop the editor
};

/// @brief Appends the editor to `parent` and takes the keyboard.
void start(Object::Context& ctx, Object::Handle parent, const Desc& desc);

/// @brief Destroys the nodes. Does nothing if it is not open.
void stop();

/// @brief Moves the event to another day.
void set_day(std::chrono::local_days day);

[[nodiscard]] bool is_open();

[[nodiscard]] float get_height();

}
