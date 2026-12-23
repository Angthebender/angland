#include "app/views/month.hpp"

using namespace std::chrono;

// Everything is constexpr, so a wrong result does not even compile; ctest only shows that it was built.
namespace {

constexpr Month::Grid grid(int y, unsigned m, weekday first) {
	return Month::make_grid(year{y} / month{m}, first);
}

// December 2026 starts on a Tuesday.
static_assert(grid(2026, 12, Monday) == Month::Grid{.leading_ = 1, .days_ = 31, .weeks_ = 5});
static_assert(grid(2026, 12, Sunday) == Month::Grid{.leading_ = 2, .days_ = 31, .weeks_ = 5});
static_assert(grid(2026, 12, Saturday) == Month::Grid{.leading_ = 3, .days_ = 31, .weeks_ = 5});
// February 2027 starts on a Monday and has 28 days.
static_assert(grid(2027, 2, Monday) == Month::Grid{.leading_ = 0, .days_ = 28, .weeks_ = 4});
static_assert(grid(2027, 2, Sunday) == Month::Grid{.leading_ = 1, .days_ = 28, .weeks_ = 5});
// August 2026 starts on a Saturday.
static_assert(grid(2026, 8, Monday) == Month::Grid{.leading_ = 5, .days_ = 31, .weeks_ = 6});
static_assert(grid(2026, 8, Sunday) == Month::Grid{.leading_ = 6, .days_ = 31, .weeks_ = 6});
// Leap years.
static_assert(grid(2028, 2, Monday).days_ == 29);
static_assert(grid(2100, 2, Monday).days_ == 28);
static_assert(grid(2000, 2, Monday).days_ == 29);

// glibc: 1997-11-30 is a Sunday, 1997-12-01 a Monday.
static_assert(Month::to_first_weekday(19971130, 1) == Sunday);
static_assert(Month::to_first_weekday(19971130, 2) == Monday);
static_assert(Month::to_first_weekday(19971130, 7) == Saturday);
static_assert(Month::to_first_weekday(19971201, 1) == Monday);
static_assert(Month::to_first_weekday(19971201, 7) == Sunday);
static_assert(Month::to_first_weekday(0, 1) == Monday);
static_assert(Month::to_first_weekday(19971130, 0) == Monday);

}

int main() {}
