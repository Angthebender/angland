#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "app/calendars.hpp"
#include "scene/context.hpp"
#include "utils/struct.hpp"

// The events of one day, below the month of the calendar page.
namespace DayList {

struct Fonts {
	FontHandle body_{};
	FontHandle caption_{};
};

/// @brief What to show and where.
struct Desc {
	Fonts                                   fonts_{};
	std::shared_ptr<const Calendars::Month> month_{}; // nullptr while it is being loaded
	std::chrono::local_days                 day_{};
	float                                   y_{};          // top of the list in `parent`
	float                                   max_height_{}; // it scrolls beyond that
	float                                   end_{};        // room below the last row that belongs to the page's edge
	void (*on_link_)(std::string_view link){};
	void (*on_own_)(uint64_t id){}; // an event that can be changed was chosen
};

/// @brief Shows a day in place of the last one, which fades out. `parent` is as wide as the panel.
void show(Object::Context& ctx, Object::Handle parent, const Desc& desc, bool should_animate);

/// @brief Lets the list fade out.
void hide(bool should_animate);

/// @brief Forgets the list after its parent was destroyed.
void stop();

/// @brief Returns true while a day is shown.
[[nodiscard]] bool is_shown();

/// @brief Returns the height of the visible part, without `end_`; 0 while hidden.
[[nodiscard]] float get_height();

/// @brief Returns the link of the event that is on or comes next, else of the first one that has any.
[[nodiscard]] std::string get_link();

/// @brief Scrolls by `dy` pixels.
void scroll(float dy);

}
