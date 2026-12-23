#include "backend/privacy/detect.hpp"

#include <algorithm>
#include <array>
#include <utility>

using namespace std;

namespace Privacy::Detail {

NodeKind classify_node(const string_view media_class, const string_view media_category) {
	if(media_class == "Audio/Source" || media_class == "Audio/Source/Virtual" || media_class == "Audio/Duplex")
		return NodeKind::Source;
	if(media_class == "Video/Source")
		return NodeKind::Camera;
	// JACK clients have no class. A filter such as an equalizer has none either, but calls itself "Filter".
	if(media_class == "Stream/Input/Audio" || (media_class.empty() && media_category == "Duplex"))
		return NodeKind::Recorder;
	return NodeKind::Other;
}

bool is_listening_app(const NodeProps& props) {
	// Whoever listens to a filter (echo cancellation, loopback) is linked to the filter's own source.
	return props.stream_monitor_ != "true" && props.link_group_.empty();
}

bool is_real_camera(const NodeProps& props) {
	if(props.device_api_ == "libcamera")
		return true;
	return props.device_api_ == "v4l2" && !props.v4l2_driver_.contains("loopback");
}

bool Graph::add_node(const uint32_t id, const NodeKind kind, const string_view name, const uint32_t client) {
	if(kind == NodeKind::Other || nodes_.size() >= k_max_nodes || find(id))
		return false;
	Node node{.id_ = id, .kind_ = kind, .client_ = client};
	if(kind == NodeKind::Source && name.size() <= k_max_name)
		node.name_ = name;
	nodes_.push_back(std::move(node));
	return true;
}

void Graph::set_running(const uint32_t id, const bool is_running) {
	if(Node* const node{find(id)})
		node->is_running_ = is_running;
}

void Graph::set_counted(const uint32_t id, const bool is_counted) {
	if(Node* const node{find(id)})
		node->is_counted_ = is_counted;
}

void Graph::add_link(const uint32_t id, const uint32_t output_node, const uint32_t input_node) {
	if(links_.size() < k_max_links)
		links_.push_back({id, output_node, input_node});
}

void Graph::add_own_client(const uint32_t id) {
	own_clients_.push_back(id);
}

void Graph::remove(const uint32_t id) {
	erase_if(nodes_, [id](const Node& n) { return n.id_ == id; });
	erase_if(links_, [id](const Link& l) { return l.id_ == id; });
	erase(own_clients_, id);
}

bool Graph::is_mic_in_use() const {
	return ranges::any_of(links_, [this](const Link& link) {
		const Node* const source{find(link.output_)};
		const Node* const app{find(link.input_)};
		return source && source->kind_ == NodeKind::Source && app && app->kind_ == NodeKind::Recorder &&
			app->is_running_ && app->is_counted_ && !ranges::contains(own_clients_, app->client_);
	});
}

bool Graph::is_camera_in_use() const {
	return ranges::any_of(nodes_,
		[](const Node& n) { return n.kind_ == NodeKind::Camera && n.is_running_ && n.is_counted_; });
}

uint32_t Graph::find_source(const string_view name) const {
	const auto it{ranges::find_if(nodes_,
		[name](const Node& n) { return n.kind_ == NodeKind::Source && !name.empty() && n.name_ == name; })};
	return it == nodes_.end() ? k_no_id : it->id_;
}

const Graph::Node* Graph::find(const uint32_t id) const {
	const auto it{ranges::find(nodes_, id, &Node::id_)};
	return it == nodes_.end() ? nullptr : &*it;
}

Graph::Node* Graph::find(const uint32_t id) {
	const auto it{ranges::find(nodes_, id, &Node::id_)};
	return it == nodes_.end() ? nullptr : &*it;
}

void Debounce::feed(const bool value, const Clock::time_point now) {
	if(value == is_shown_)
		deadline_.reset();
	else if(!deadline_)
		deadline_ = now + (value ? on_delay_ : off_delay_);
}

void Debounce::commit(const Clock::time_point now) {
	if(!deadline_ || *deadline_ > now)
		return;
	deadline_.reset();
	is_shown_ = !is_shown_;
}

void ProbeFilter::add(const int device, const bool is_open) {
	// One more than can be learned marks the burst as too long.
	if(burst_.size() <= k_max_events)
		burst_.push_back({device, is_open});
}

bool ProbeFilter::is_known() const {
	return !burst_.empty() && ranges::contains(known_, burst_);
}

void ProbeFilter::examine() {
	examined_ = exchange(burst_, {});
}

void ProbeFilter::learn(const bool has_changed) {
	const Burst burst{exchange(examined_, {})};
	if(has_changed) {
		known_ = {};
	} else if(is_balanced(burst) && !ranges::contains(known_, burst)) {
		known_[next_known_] = burst;
		next_known_         = (next_known_ + 1) % k_max_known;
	}
}

bool ProbeFilter::is_balanced(const Burst& burst) {
	if(burst.empty() || burst.size() > k_max_events)
		return false;
	for(size_t i{}; i < burst.size(); ++i) {
		const auto same_device = [&](const Event& e) { return e.device_ == burst[i].device_; };
		const auto before{ranges::count_if(burst.begin(), burst.begin() + static_cast<ptrdiff_t>(i), same_device)};
		// Per device: open, close, open, close ...
		if(burst[i].is_open_ != (before % 2 == 0))
			return false;
		if(burst[i].is_open_ &&
			ranges::none_of(burst.begin() + static_cast<ptrdiff_t>(i) + 1, burst.end(), same_device))
			return false;
	}
	return true;
}

bool is_video_name(const string_view name) {
	constexpr string_view k_prefix{"video"};
	return name.starts_with(k_prefix) && name.size() > k_prefix.size() && name.size() <= k_prefix.size() + 5 &&
		ranges::all_of(name.substr(k_prefix.size()), [](char c) { return c >= '0' && c <= '9'; });
}

bool is_capture_device(const string_view udev_data, const string_view sys_link) {
	constexpr string_view k_key{"E:ID_V4L_CAPABILITIES="};
	if(sys_link.contains("/virtual/"))
		return false;
	const size_t start{udev_data.find(k_key)};
	if(start == string_view::npos)
		return true; // unknown: a false sign is better than a hidden camera
	const string_view value{udev_data.substr(start + k_key.size())};
	return value.substr(0, value.find('\n')).contains(":capture:");
}

bool is_media_daemon(const string_view exe, const uint32_t owner_uid) {
	constexpr array<string_view, 3> k_daemons{"pipewire", "wireplumber", "pipewire-media-session"};
	return owner_uid == 0 && ranges::contains(k_daemons, exe.substr(exe.rfind('/') + 1));
}

}
