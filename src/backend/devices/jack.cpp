#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <list>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include <pipewire/device.h>
#include <pipewire/pipewire.h>
#include <spa/param/route.h>
#include <spa/pod/iter.h>

#include "backend/devices/source.hpp"
#include "backend/sysinfo/source.hpp"

using namespace std;

namespace {

using Devices::Kind;

// A sound card. The ones of headphones on a cable tell whether something is plugged in; those of Bluetooth and USB
// devices do not, or are devices of their own.
struct Card {
	uint32_t           id_{};
	pw_device*         proxy_{};
	spa_hook           hook_{};
	map<int, uint32_t> jacks_{}; // by route: whether something is plugged in, as last heard
};

pw_core*     core{};
pw_registry* registry{};
spa_hook     registry_hook{};
list<Card>   cards{}; // a list, because hooks must not move

string make_id(const Card& card, int route) {
	return format("jack:{}:{}", card.id_, route);
}

// The keys and values of a route stand in one struct: their number, then all of them in turn.
string_view find_info(const spa_pod& info, string_view key) {
	if(!spa_pod_is_struct(&info))
		return {};
	const spa_pod* item{};
	bool           is_next{};
	SPA_POD_FOREACH(static_cast<const spa_pod*>(SPA_POD_BODY_CONST(&info)), SPA_POD_BODY_SIZE(&info), item) {
		const char* text{};
		if(spa_pod_get_string(item, &text) < 0 || !text)
			continue;
		if(is_next)
			return text;
		is_next = text == key;
	}
	return {};
}

void on_card_param(void* data, int, uint32_t id, uint32_t, uint32_t, const spa_pod* param) {
	if(id != SPA_PARAM_EnumRoute || !param || !spa_pod_is_object_type(param, SPA_TYPE_OBJECT_ParamRoute))
		return;
	int            route{-1};
	uint32_t       direction{SPA_ID_INVALID};
	uint32_t       available{SPA_PARAM_AVAILABILITY_unknown};
	string_view    type{};
	const auto*    object{reinterpret_cast<const spa_pod_object*>(param)};
	const spa_pod_prop* prop{};
	SPA_POD_OBJECT_FOREACH(object, prop) {
		if(prop->key == SPA_PARAM_ROUTE_index)
			spa_pod_get_int(&prop->value, &route);
		else if(prop->key == SPA_PARAM_ROUTE_direction)
			spa_pod_get_id(&prop->value, &direction);
		else if(prop->key == SPA_PARAM_ROUTE_available)
			spa_pod_get_id(&prop->value, &available);
		else if(prop->key == SPA_PARAM_ROUTE_info)
			type = find_info(prop->value, "port.type");
	}
	const optional<Kind> kind{type == "headphones" ? optional{Kind::Headphones}
			: type == "headset"                    ? optional{Kind::Headset}
												   : nullopt};
	if(route < 0 || direction != SPA_DIRECTION_OUTPUT || !kind)
		return;
	Card&      card{*static_cast<Card*>(data)};
	const auto known{card.jacks_.find(route)};
	const bool is_first{known == card.jacks_.end()};
	const bool was_in{!is_first && known->second == SPA_PARAM_AVAILABILITY_yes};
	const bool is_in{available == SPA_PARAM_AVAILABILITY_yes};
	card.jacks_[route] = available;
	if(is_in == was_in)
		return;
	if(!is_in) {
		Devices::Detail::on_removed(make_id(card, route));
		return;
	}
	Devices::Detail::on_added(
		{
			.id_      = make_id(card, route),
			.bus_     = Devices::Bus::Jack,
			.traits_  = {.name_ = string{Devices::get_label(*kind)}, .reported_ = kind},
			.group_   = {},
			.battery_ = {},
		},
		is_first);
}

const pw_device_events k_card_events{
	.version = PW_VERSION_DEVICE_EVENTS,
	.info    = nullptr,
	.param   = on_card_param,
};

void unbind(Card& card) {
	for(const auto& [route, available] : card.jacks_)
		Devices::Detail::on_forgotten(make_id(card, route));
	spa_hook_remove(&card.hook_);
	pw_proxy_destroy(reinterpret_cast<pw_proxy*>(card.proxy_));
}

void on_global(void*, uint32_t id, uint32_t, const char* type, uint32_t, const spa_dict* props) {
	if(!props || strcmp(type, PW_TYPE_INTERFACE_Device) != 0)
		return;
	const char* const api{spa_dict_lookup(props, PW_KEY_DEVICE_API)};
	if(!api || strcmp(api, "alsa") != 0)
		return;
	Card& card{cards.emplace_back()};
	card.id_    = id;
	card.proxy_ = static_cast<pw_device*>(
		pw_registry_bind(registry, id, PW_TYPE_INTERFACE_Device, PW_VERSION_DEVICE, 0));
	if(!card.proxy_) {
		cards.pop_back();
		return;
	}
	pw_device_add_listener(card.proxy_, &card.hook_, &k_card_events, &card);
	array<uint32_t, 1> ids{SPA_PARAM_EnumRoute};
	pw_device_subscribe_params(card.proxy_, ids.data(), ids.size());
}

void on_global_remove(void*, uint32_t id) {
	if(const auto it{ranges::find(cards, id, &Card::id_)}; it != cards.end()) {
		unbind(*it);
		cards.erase(it);
	}
}

const pw_registry_events k_registry_events{
	.version       = PW_VERSION_REGISTRY_EVENTS,
	.global        = on_global,
	.global_remove = on_global_remove,
};

void disconnect() {
	for(Card& card : cards)
		unbind(card);
	cards.clear();
	if(registry) {
		spa_hook_remove(&registry_hook);
		pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry));
		registry = nullptr;
	}
	core = nullptr;
}

void on_core_changed(pw_core* new_core) {
	disconnect();
	core = new_core;
	if(!core)
		return;
	registry = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
	if(registry)
		pw_registry_add_listener(registry, &registry_hook, &k_registry_events, nullptr);
}

}

namespace Devices::Jack {

void init() {
	SysInfo::Pipewire::add_core_listener(on_core_changed);
}

void shutdown() {
	SysInfo::Pipewire::remove_core_listener(on_core_changed);
	disconnect();
}

}
