#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <list>
#include <optional>
#include <string>
#include <string_view>

#include <pipewire/device.h>
#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>
#include <spa/param/props.h>
#include <spa/param/route.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <spa/utils/json.h>
#include <unistd.h>

#include "backend/privacy/detect.hpp"
#include "backend/privacy/source.hpp"
#include "backend/sysinfo/source.hpp"

using namespace std;

namespace {

using namespace Privacy::Detail;

template<typename T>
struct Bound {
	uint32_t id_{SPA_ID_INVALID};
	T*       proxy_{};
	spa_hook hook_{};
};

// Muting a sound card goes through its active route, like wpctl does it; the session manager then remembers it.
// The card is bound only while a mute is on its way.
struct Card {
	Bound<pw_device> device_{};
	int              sync_{};
	optional<int>    route_{};
};

pw_core*           core{};
pw_registry*       registry{};
Bound<pw_metadata> metadata{};
spa_hook           core_hook{};
spa_hook           registry_hook{};

Graph                graph{};
list<Bound<pw_node>> nodes{}; // recorders and cameras; a list, because hooks must not move

string         default_source{};
Bound<pw_node> source{}; // the default microphone
uint32_t       source_card{SPA_ID_INVALID};
int            source_profile{-1};
bool           is_muted{};
optional<bool> wanted_mute{}; // asked for, not confirmed yet
Card           card{};

template<typename T>
void unbind(Bound<T>& bound) {
	if(bound.proxy_) {
		spa_hook_remove(&bound.hook_);
		pw_proxy_destroy(reinterpret_cast<pw_proxy*>(bound.proxy_));
	}
	bound = {};
}

string_view get_text(const spa_dict* props, const char* key) {
	const char* const value{props ? spa_dict_lookup(props, key) : nullptr};
	return value ? string_view{value, strnlen(value, k_max_name + 1)} : string_view{};
}

template<typename T>
T get_number(const spa_dict* props, const char* key, T fallback) {
	const string_view text{get_text(props, key)};
	from_chars(text.data(), text.data() + text.size(), fallback);
	return fallback;
}

void on_node_info(void* data, const pw_node_info* info) {
	const uint32_t id{static_cast<const Bound<pw_node>*>(data)->id_};
	if(info->change_mask & PW_NODE_CHANGE_MASK_PROPS) {
		const NodeProps props{
			.stream_monitor_ = get_text(info->props, PW_KEY_STREAM_MONITOR),
			.link_group_     = get_text(info->props, PW_KEY_NODE_LINK_GROUP),
			.device_api_     = get_text(info->props, PW_KEY_DEVICE_API),
			.v4l2_driver_    = get_text(info->props, "api.v4l2.cap.driver"),
		};
		const bool is_camera{get_text(info->props, PW_KEY_MEDIA_CLASS) == "Video/Source"};
		graph.set_counted(id, is_camera ? is_real_camera(props) : is_listening_app(props));
	}
	if(info->change_mask & PW_NODE_CHANGE_MASK_STATE)
		graph.set_running(id, info->state == PW_NODE_STATE_RUNNING);
	request_update();
}

const pw_node_events k_node_events{
	.version = PW_VERSION_NODE_EVENTS,
	.info    = on_node_info,
	.param   = nullptr,
};

void on_source_info(void*, const pw_node_info* info) {
	if(!(info->change_mask & PW_NODE_CHANGE_MASK_PROPS))
		return;
	source_card    = get_number(info->props, PW_KEY_DEVICE_ID, uint32_t{SPA_ID_INVALID});
	source_profile = get_number(info->props, "card.profile.device", -1);
}

void on_source_param(void*, int, uint32_t id, uint32_t, uint32_t, const spa_pod* param) {
	if(id != SPA_PARAM_Props || !param || !spa_pod_is_object_type(param, SPA_TYPE_OBJECT_Props))
		return;
	const spa_pod_prop* const prop{spa_pod_find_prop(param, nullptr, SPA_PROP_mute)};
	if(!prop || spa_pod_get_bool(&prop->value, &is_muted) < 0)
		return;
	if(!card.device_.proxy_)
		wanted_mute.reset();
	request_update();
}

const pw_node_events k_source_events{
	.version = PW_VERSION_NODE_EVENTS,
	.info    = on_source_info,
	.param   = on_source_param,
};

void bind_source() {
	const uint32_t id{graph.find_source(default_source)};
	if(id == source.id_)
		return;
	unbind(card.device_);
	card = {};
	unbind(source);
	source_card    = SPA_ID_INVALID;
	source_profile = -1;
	wanted_mute.reset();
	if(id != SPA_ID_INVALID)
		source.proxy_ =
			static_cast<pw_node*>(pw_registry_bind(registry, id, PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, 0));
	if(!source.proxy_) {
		is_muted = false;
		request_update();
		return;
	}
	// The old mute state stands until the new microphone tells its own, so the sign does not blink.
	source.id_ = id;
	pw_node_add_listener(source.proxy_, &source.hook_, &k_source_events, nullptr);
	array<uint32_t, 1> ids{SPA_PARAM_Props};
	pw_node_subscribe_params(source.proxy_, ids.data(), ids.size());
}

int on_metadata_property(void*, uint32_t subject, const char* key, const char*, const char* value) {
	if(subject != PW_ID_CORE || (key && strcmp(key, "default.audio.source") != 0))
		return 0;
	// value is JSON: { "name": "alsa_input..." }
	array<char, k_max_name + 1> name{};
	if(!key || !value || spa_json_str_object_find(value, strlen(value), "name", name.data(), name.size()) <= 0)
		name[0] = '\0';
	default_source = name.data();
	bind_source();
	return 0;
}

const pw_metadata_events k_metadata_events{
	.version  = PW_VERSION_METADATA_EVENTS,
	.property = on_metadata_property,
};

void add_node(uint32_t id, const spa_dict* props) {
	const NodeKind    kind{classify_node(get_text(props, PW_KEY_MEDIA_CLASS), get_text(props, PW_KEY_MEDIA_CATEGORY))};
	const string_view name{get_text(props, PW_KEY_NODE_NAME)};
	if(!graph.add_node(id, kind, name, get_number(props, PW_KEY_CLIENT_ID, k_no_id)))
		return;
	if(kind == NodeKind::Source) {
		if(name == default_source)
			bind_source();
		return;
	}
	Bound<pw_node>& node{nodes.emplace_back()};
	node.proxy_ = static_cast<pw_node*>(pw_registry_bind(registry, id, PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, 0));
	if(!node.proxy_) {
		nodes.pop_back();
		return;
	}
	node.id_ = id;
	pw_node_add_listener(node.proxy_, &node.hook_, &k_node_events, &node);
}

void on_global(void*, uint32_t id, uint32_t, const char* type, uint32_t, const spa_dict* props) {
	if(!props)
		return;
	if(strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
		add_node(id, props);
	} else if(strcmp(type, PW_TYPE_INTERFACE_Link) == 0) {
		graph.add_link(id,
			get_number(props, PW_KEY_LINK_OUTPUT_NODE, k_no_id),
			get_number(props, PW_KEY_LINK_INPUT_NODE, k_no_id));
		request_update();
	} else if(strcmp(type, PW_TYPE_INTERFACE_Client) == 0) {
		if(get_number(props, PW_KEY_SEC_PID, 0) == getpid())
			graph.add_own_client(id);
	} else if(strcmp(type, PW_TYPE_INTERFACE_Metadata) == 0 && !metadata.proxy_) {
		if(get_text(props, PW_KEY_METADATA_NAME) != "default")
			return;
		metadata.proxy_ = static_cast<pw_metadata*>(
			pw_registry_bind(registry, id, PW_TYPE_INTERFACE_Metadata, PW_VERSION_METADATA, 0));
		if(!metadata.proxy_)
			return;
		metadata.id_ = id;
		pw_metadata_add_listener(metadata.proxy_, &metadata.hook_, &k_metadata_events, nullptr);
	}
}

void on_global_remove(void*, uint32_t id) {
	graph.remove(id);
	if(const auto it{ranges::find(nodes, id, &Bound<pw_node>::id_)}; it != nodes.end()) {
		unbind(*it);
		nodes.erase(it);
	}
	if(id == card.device_.id_) {
		unbind(card.device_);
		card = {};
		wanted_mute.reset();
	}
	if(id == metadata.id_)
		unbind(metadata);
	if(id == source.id_)
		bind_source();
	request_update();
}

const pw_registry_events k_registry_events{
	.version       = PW_VERSION_REGISTRY_EVENTS,
	.global        = on_global,
	.global_remove = on_global_remove,
};

void add_mute(spa_pod_builder& b, bool value) {
	spa_pod_frame frame{};
	spa_pod_builder_push_object(&b, &frame, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props);
	spa_pod_builder_prop(&b, SPA_PROP_mute, 0);
	spa_pod_builder_bool(&b, value);
	spa_pod_builder_pop(&b, &frame);
}

void write_mute(bool value) {
	alignas(8) array<uint8_t, 512> buf{};
	const auto* const              pod{reinterpret_cast<const spa_pod*>(buf.data())};
	spa_pod_builder                b{};
	spa_pod_builder_init(&b, buf.data(), buf.size());
	if(!card.route_) {
		add_mute(b, value);
		pw_node_set_param(source.proxy_, SPA_PARAM_Props, 0, pod);
		return;
	}
	spa_pod_frame frame{};
	spa_pod_builder_push_object(&b, &frame, SPA_TYPE_OBJECT_ParamRoute, SPA_PARAM_Route);
	spa_pod_builder_prop(&b, SPA_PARAM_ROUTE_index, 0);
	spa_pod_builder_int(&b, *card.route_);
	spa_pod_builder_prop(&b, SPA_PARAM_ROUTE_device, 0);
	spa_pod_builder_int(&b, source_profile);
	spa_pod_builder_prop(&b, SPA_PARAM_ROUTE_props, 0);
	add_mute(b, value);
	spa_pod_builder_prop(&b, SPA_PARAM_ROUTE_save, 0);
	spa_pod_builder_bool(&b, true);
	spa_pod_builder_pop(&b, &frame);
	pw_device_set_param(card.device_.proxy_, SPA_PARAM_Route, 0, pod);
}

void on_card_param(void*, int, uint32_t id, uint32_t, uint32_t, const spa_pod* param) {
	if(id != SPA_PARAM_Route || !param || !spa_pod_is_object_type(param, SPA_TYPE_OBJECT_ParamRoute))
		return;
	const auto get_int = [param](uint32_t key) {
		int                       value{-1};
		const spa_pod_prop* const prop{spa_pod_find_prop(param, nullptr, key)};
		if(prop)
			spa_pod_get_int(&prop->value, &value);
		return value;
	};
	if(const int index{get_int(SPA_PARAM_ROUTE_index)}; index >= 0 && get_int(SPA_PARAM_ROUTE_device) == source_profile)
		card.route_ = index;
}

const pw_device_events k_card_events{
	.version = PW_VERSION_DEVICE_EVENTS,
	.info    = nullptr,
	.param   = on_card_param,
};

void on_core_done(void*, uint32_t id, int seq) {
	if(id != PW_ID_CORE || !card.device_.proxy_ || seq != card.sync_)
		return;
	if(wanted_mute && source.proxy_)
		write_mute(*wanted_mute);
	unbind(card.device_);
	card = {};
}

const pw_core_events k_core_events{[] {
	pw_core_events e{};
	e.version = PW_VERSION_CORE_EVENTS;
	e.done    = on_core_done;
	return e;
}()};

void disconnect() {
	if(!core)
		return;
	unbind(card.device_);
	card = {};
	unbind(source);
	unbind(metadata);
	for(Bound<pw_node>& node : nodes)
		unbind(node);
	nodes.clear();
	if(registry) {
		spa_hook_remove(&registry_hook);
		pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
		registry = nullptr;
	}
	spa_hook_remove(&core_hook);
	core  = nullptr;
	graph = {};
	default_source.clear();
	wanted_mute.reset();
	is_muted = false;
}

// A registry of our own on SysInfo's connection: it needs neither a second socket nor a second loop.
void on_core_changed(pw_core* new_core) {
	disconnect();
	request_update();
	if(!new_core)
		return;
	core = new_core;
	pw_core_add_listener(core, &core_hook, &k_core_events, nullptr);
	registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
	if(registry)
		pw_registry_add_listener(registry, &registry_hook, &k_registry_events, nullptr);
}

}

namespace Privacy::Pipewire {

void init() {
	SysInfo::Pipewire::add_core_listener(on_core_changed);
}

void shutdown() {
	SysInfo::Pipewire::remove_core_listener(on_core_changed);
	disconnect();
}

bool is_mic_in_use() {
	return graph.is_mic_in_use();
}

bool is_mic_muted() {
	return is_muted;
}

bool is_camera_in_use() {
	return graph.is_camera_in_use();
}

void toggle_mute() {
	if(!source.proxy_)
		return;
	wanted_mute = !wanted_mute.value_or(is_muted);
	if(card.device_.proxy_)
		return; // written when the routes are known
	if(source_card != SPA_ID_INVALID && source_profile >= 0)
		card.device_.proxy_ = static_cast<pw_device*>(
			pw_registry_bind(registry, source_card, PW_TYPE_INTERFACE_Device, PW_VERSION_DEVICE, 0));
	if(!card.device_.proxy_) {
		write_mute(*wanted_mute);
		return;
	}
	card.device_.id_ = source_card;
	pw_device_add_listener(card.device_.proxy_, &card.device_.hook_, &k_card_events, nullptr);
	pw_device_enum_params(card.device_.proxy_, 0, SPA_PARAM_Route, 0, UINT32_MAX, nullptr);
	card.sync_ = pw_core_sync(core, PW_ID_CORE, 0);
}

}
