#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "backend/devices/tracker.hpp"

namespace Devices {

/// @brief Alerts that wait for their turn.
class Queue {
public:
	using Clock = Tracker::Clock;

	/// @brief Adds an alert. A device that came and went again while waiting cancels itself out.
	void push(Alert alert, Clock::time_point now) {
		const auto it{std::ranges::find(
			waiting_, alert.device_.id_, [](const Waiting& w) -> const std::string& { return w.alert_.device_.id_; })};
		if(it != waiting_.end()) {
			const bool is_undone{it->alert_.is_connected_ != alert.is_connected_};
			waiting_.erase(it);
			if(is_undone)
				return;
		}
		waiting_.push_back({.alert_ = std::move(alert), .since_ = now});
		if(waiting_.size() > k_max)
			waiting_.pop_front();
	}

	/// @brief Updates the battery of a waiting alert.
	void set_battery(std::string_view id, uint8_t percent) {
		for(Waiting& w : waiting_)
			if(w.alert_.device_.id_ == id)
				w.alert_.device_.battery_ = percent;
	}

	/// @brief Takes the next one.
	[[nodiscard]] std::optional<Alert> pop() {
		if(waiting_.empty())
			return {};
		Alert alert{std::move(waiting_.front().alert_)};
		waiting_.pop_front();
		return alert;
	}

	/// @brief Drops what is no news any more, after something else had the island for a while.
	void drop_old(Clock::time_point now) {
		std::erase_if(waiting_, [now](const Waiting& w) { return now - w.since_ > k_news; });
	}

	void clear() { waiting_.clear(); }

	[[nodiscard]] bool is_empty() const { return waiting_.empty(); }

private:
	static constexpr size_t               k_max{20};
	static constexpr std::chrono::seconds k_news{10};

	struct Waiting {
		Alert             alert_{};
		Clock::time_point since_{};
	};

	std::deque<Waiting> waiting_{};
};

}
