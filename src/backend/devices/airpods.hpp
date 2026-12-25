#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <poll.h>

// The battery of AirPods, which neither BlueZ nor UPower knows. They tell it on a Bluetooth channel of their own, in a
// protocol that Apple does not document (docs/ARCHITECTURE.md, "Devices"). A link asks once and hangs up; when anything
// is not as expected there is no number, never a guess.
namespace Devices::AirPods {

/// @brief Reads the level out of a packet: the lower one of the two earbuds, or that of the headphones. The case does not
/// count. nullopt if the packet is about something else, broken, or no earbud is there.
[[nodiscard]] std::optional<uint8_t> read_battery(std::span<const uint8_t> packet);

/// @brief Reads the address out of BlueZ's path, ".../dev_AA_BB_CC_DD_EE_FF", last byte first as the kernel wants it.
[[nodiscard]] std::optional<std::array<uint8_t, 6>> read_address(std::string_view path);

/// @brief One question to one device. It never blocks.
class Link {
public:
	using Clock = std::chrono::steady_clock;

	Link() = default;
	~Link();
	Link(const Link&)            = delete;
	Link& operator=(const Link&) = delete;

	/// @brief Asks a device that BlueZ says is connected; one asked before is dropped. `id` is its path at BlueZ.
	void ask(std::string_view id, Clock::time_point now);

	/// @brief Asks over a socket that is already open; for the tests.
	void ask(std::string_view id, int fd, Clock::time_point now);

	/// @brief Hangs up, if it is `id` that is being asked.
	void drop(std::string_view id);

	void close();

	/// @brief Returns the fd to watch and what for; -1 while there is nothing to wait for.
	[[nodiscard]] pollfd get_poll_fd() const;

	[[nodiscard]] std::optional<Clock::time_point> get_deadline() const;

	/// @brief Goes on; returns the level once, when it is known. get_id() is still valid then.
	[[nodiscard]] std::optional<uint8_t> process(Clock::time_point now);

	[[nodiscard]] const std::string& get_id() const { return id_; }

private:
	enum class Step : uint8_t {
		Idle,
		Waiting,    // before the next try
		Connecting,
		Greeted,    // the first packet is out
		Subscribed, // it was answered; levels may come
	};

	std::string       id_{};
	int               fd_{-1};
	Step              step_{};
	Clock::time_point next_{};     // while Waiting
	Clock::time_point give_up_{};

	void connect(Clock::time_point now);
	void retry(Clock::time_point now);
	bool send(std::span<const uint8_t> packet) const;
	void hang_up();
};

}
