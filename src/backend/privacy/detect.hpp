#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The decisions, free of I/O: which node, link, device or process counts.
namespace Privacy::Detail {

inline constexpr size_t   k_max_nodes{1024};
inline constexpr size_t   k_max_links{4096};
inline constexpr size_t   k_max_name{255};
inline constexpr uint32_t k_no_id{UINT32_MAX};

/// @brief What a PipeWire node is to us.
enum class NodeKind : uint8_t {
	Other,
	Source,   // a microphone or a virtual one
	Recorder, // an app's capture stream
	Camera,
};

/// @brief Classifies a node by the properties the registry announces.
[[nodiscard]] NodeKind classify_node(std::string_view media_class, std::string_view media_category);

/// @brief Properties that only a bound node tells.
struct NodeProps {
	std::string_view stream_monitor_{};
	std::string_view link_group_{};
	std::string_view device_api_{};
	std::string_view v4l2_driver_{};
};

/// @brief Returns true if a recorder is an app that listens, not a level meter or the inner end of a filter.
[[nodiscard]] bool is_listening_app(const NodeProps& props);

/// @brief Returns true for a camera, false for a shared screen or a loopback device.
[[nodiscard]] bool is_real_camera(const NodeProps& props);

/// @brief The part of the PipeWire graph that matters here.
class Graph {
public:
	/// @brief Adds a node; returns false if it does not matter or there are too many.
	bool add_node(uint32_t id, NodeKind kind, std::string_view name, uint32_t client);

	/// @brief Sets what the bound node told.
	void set_running(uint32_t id, bool is_running);
	void set_counted(uint32_t id, bool is_counted);

	/// @brief Adds a link between two nodes.
	void add_link(uint32_t id, uint32_t output_node, uint32_t input_node);

	/// @brief Marks a client as this process, whose streams never count.
	void add_own_client(uint32_t id);

	/// @brief Forgets a node, link or client.
	void remove(uint32_t id);

	/// @brief Returns true if an app records from a source.
	[[nodiscard]] bool is_mic_in_use() const;

	/// @brief Returns true if a camera streams.
	[[nodiscard]] bool is_camera_in_use() const;

	/// @brief Returns the source with that name, or k_no_id. A sink, whose monitor is recorded, is none.
	[[nodiscard]] uint32_t find_source(std::string_view name) const;

private:
	struct Node {
		uint32_t    id_{};
		NodeKind    kind_{};
		bool        is_running_{};
		bool        is_counted_{};
		uint32_t    client_{k_no_id};
		std::string name_{}; // sources only
	};

	struct Link {
		uint32_t id_{};
		uint32_t output_{};
		uint32_t input_{};
	};

	std::vector<Node>     nodes_{};
	std::vector<Link>     links_{};
	std::vector<uint32_t> own_clients_{};

	[[nodiscard]] const Node* find(uint32_t id) const;
	[[nodiscard]] Node*       find(uint32_t id);
};

/// @brief A flag that is shown only after it kept its value for a while.
class Debounce {
public:
	using Clock = std::chrono::steady_clock;

	Debounce(Clock::duration on_delay, Clock::duration off_delay) :
		on_delay_{on_delay},
		off_delay_{off_delay} {}

	/// @brief Takes the current value.
	void feed(bool value, Clock::time_point now);

	/// @brief Applies a value whose delay has passed.
	void commit(Clock::time_point now);

	/// @brief Returns when commit() has something to do.
	[[nodiscard]] std::optional<Clock::time_point> get_deadline() const { return deadline_; }

	/// @brief Returns the shown value.
	[[nodiscard]] bool get() const { return is_shown_; }

private:
	Clock::duration                  on_delay_{};
	Clock::duration                  off_delay_{};
	std::optional<Clock::time_point> deadline_{};
	bool                             is_shown_{};
};

/// @brief Learns the bursts of opens and closes that apps produce again and again while they look for cameras.
class ProbeFilter {
public:
	/// @brief Adds an event to the current burst.
	void add(int device, bool is_open);

	/// @brief Returns true if the current burst is one that was found to change nothing.
	[[nodiscard]] bool is_known() const;

	/// @brief Forgets the current burst.
	void drop() { burst_.clear(); }

	/// @brief Starts to examine the current burst.
	void examine();

	/// @brief Remembers the examined burst if it changed nothing and closed all it opened.
	void learn(bool has_changed);

	/// @brief Forgets everything, because the devices are others now.
	void reset() { *this = {}; }

private:
	struct Event {
		int  device_{};
		bool is_open_{};
		bool operator==(const Event&) const = default;
	};

	using Burst = std::vector<Event>;

	static constexpr size_t k_max_events{64};
	static constexpr size_t k_max_known{4};

	Burst                          burst_{};
	Burst                          examined_{};
	std::array<Burst, k_max_known> known_{};
	size_t                         next_known_{};

	[[nodiscard]] static bool is_balanced(const Burst& burst);
};

/// @brief Returns true for "video" and a number, the name of a V4L2 device node.
[[nodiscard]] bool is_video_name(std::string_view name);

/// @brief Returns true unless the device is known to be no camera.
/// @param udev_data What udev stored about it; a metadata node or an output lacks the capture capability.
/// @param sys_link  Target of its link in /sys/class/video4linux; loopback devices are virtual.
[[nodiscard]] bool is_capture_device(std::string_view udev_data, std::string_view sys_link);

/// @brief Returns true for PipeWire and its session manager, whose node state says more than their open files.
/// @param exe       Target of /proc/PID/exe.
/// @param owner_uid Owner of that file, so that a program in a home directory cannot hide behind the name.
[[nodiscard]] bool is_media_daemon(std::string_view exe, uint32_t owner_uid);

}
