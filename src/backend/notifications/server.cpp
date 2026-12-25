#include "backend/notifications/server.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <string>
#include <utility>

#include <systemd/sd-bus.h>

#include "backend/dbus.hpp"
#include "utils/log.hpp"

using namespace std;

namespace {

using namespace Notifications;

constexpr const char* k_name{"org.freedesktop.Notifications"};
constexpr const char* k_path{"/org/freedesktop/Notifications"};

sd_bus*   bus{};
Callbacks callbacks{};
uint32_t  last_id{};

int read_picture(sd_bus_message* m, optional<Picture>& out) {
	Picture picture{};
	int     has_alpha{};
	int     bits{};
	int     r{sd_bus_message_enter_container(m, SD_BUS_TYPE_VARIANT, "(iiibiiay)")};
	if(r <= 0)
		return r < 0 ? r : sd_bus_message_skip(m, "v");
	const void* data{};
	size_t      size{};
	if((r = sd_bus_message_enter_container(m, SD_BUS_TYPE_STRUCT, "iiibiiay")) < 0 ||
		(r = sd_bus_message_read(m, "iiibii", &picture.width_, &picture.height_, &picture.stride_, &has_alpha, &bits, &picture.channels_)) < 0 ||
		(r = sd_bus_message_read_array(m, 'y', &data, &size)) < 0 || (r = sd_bus_message_exit_container(m)) < 0 ||
		(r = sd_bus_message_exit_container(m)) < 0)
		return r;
	constexpr size_t k_most{size_t{k_max_picture} * k_max_picture * 4};
	const auto* const bytes{static_cast<const uint8_t*>(data)};
	picture.data_.assign(bytes, bytes + min(size, k_most));
	if(is_sound(picture, bits))
		out = std::move(picture);
	return r;
}

// A hint of another type than the specification says is no reason to refuse the message.
template<typename F>
int read_if(sd_bus_message* m, const char* type, F&& read) {
	const char* contents{};
	char        kind{};
	const int   r{sd_bus_message_peek_type(m, &kind, &contents)};
	if(r < 0)
		return r;
	return kind == SD_BUS_TYPE_VARIANT && contents && strcmp(contents, type) == 0 ? read() : sd_bus_message_skip(m, "v");
}

int read_hints(sd_bus_message* m, Message& message) {
	return DBus::read_dict(m, [&message](string_view key, sd_bus_message* m) -> optional<int> {
		if(key == "urgency")
			return read_if(m, "y", [&] {
				uint8_t   value{};
				const int r{sd_bus_message_read(m, "v", "y", &value)};
				if(value <= to_underlying(Urgency::Critical))
					message.urgency_ = static_cast<Urgency>(value);
				return r;
			});
		if(key == "image-data" || key == "image_data" || key == "icon_data") {
			optional<Picture> picture{};
			const int         r{read_if(m, "(iiibiiay)", [&] { return read_picture(m, picture); })};
			if(picture && (!message.picture_ || key != "icon_data"))
				message.picture_ = std::move(picture);
			return r;
		}
		string* const text{key == "desktop-entry" ? &message.app_id_
				: key == "image-path" || key == "image_path" ? &message.image_
				: key == "x-canonical-private-synchronous" || key == "x-dunst-stack-tag" ? &message.tag_
																						  : nullptr};
		if(!text)
			return nullopt;
		return read_if(m, "s", [&] {
			string_view value{};
			const int   r{DBus::read_string(m, 's', value)};
			*text = text == &message.image_ ? to_path(value) : to_plain_text(value, k_max_name);
			return r;
		});
	});
}

int read_actions(sd_bus_message* m, Message& message) {
	int r{sd_bus_message_enter_container(m, SD_BUS_TYPE_ARRAY, "s")};
	while(r >= 0) {
		const char* key{};
		const char* label{};
		r = sd_bus_message_read(m, "s", &key);
		if(r <= 0)
			break;
		r = sd_bus_message_read(m, "s", &label);
		if(r <= 0)
			break;
		if(key == k_default_action)
			message.has_default_ = true;
		else if(string text{to_plain_text(label, k_max_name)};
			!text.empty() && strlen(key) <= k_max_name && message.actions_.size() < k_max_actions)
			message.actions_.push_back({.key_ = key, .label_ = std::move(text)});
	}
	return r < 0 ? r : sd_bus_message_exit_container(m);
}

int on_notify(sd_bus_message* m, void*, sd_bus_error*) {
	const char *app{}, *icon{}, *title{}, *body{};
	uint32_t    replaced{};
	int32_t     timeout{-1};
	Message     message{};
	int         r{sd_bus_message_read(m, "susss", &app, &replaced, &icon, &title, &body)};
	if(r < 0 || (r = read_actions(m, message)) < 0 || (r = read_hints(m, message)) < 0 || (r = sd_bus_message_read(m, "i", &timeout)) < 0)
		return r;
	message.app_     = to_plain_text(app, k_max_name);
	message.icon_    = to_path(icon);
	message.title_   = to_plain_text(title, k_max_title);
	message.body_    = to_plain_text(body, k_max_body);
	message.timeout_ = chrono::milliseconds{timeout};
	if(replaced == 0 && ++last_id == 0)
		++last_id;
	message.id_ = replaced != 0 ? replaced : last_id;
	r           = sd_bus_reply_method_return(m, "u", message.id_);
	if(message.title_.empty() && message.body_.empty())
		close(message.id_, Reason::Expired); // nothing to show
	else
		callbacks.on_message_(std::move(message));
	return r < 0 ? r : 1;
}

int on_close(sd_bus_message* m, void*, sd_bus_error*) {
	uint32_t  id{};
	const int r{sd_bus_message_read(m, "u", &id)};
	if(r < 0)
		return r;
	callbacks.on_withdrawn_(id);
	return sd_bus_reply_method_return(m, "");
}

int on_capabilities(sd_bus_message* m, void*, sd_bus_error*) {
	return sd_bus_reply_method_return(m, "as", 3, "body", "actions", "icon-static");
}

int on_information(sd_bus_message* m, void*, sd_bus_error*) {
	return sd_bus_reply_method_return(m, "ssss", "Angland", "Angland", "1", "1.2");
}

const array k_vtable{
	sd_bus_vtable SD_BUS_VTABLE_START(0),
	sd_bus_vtable SD_BUS_METHOD("Notify", "susssasa{sv}i", "u", on_notify, SD_BUS_VTABLE_UNPRIVILEGED),
	sd_bus_vtable SD_BUS_METHOD("CloseNotification", "u", "", on_close, SD_BUS_VTABLE_UNPRIVILEGED),
	sd_bus_vtable SD_BUS_METHOD("GetCapabilities", "", "as", on_capabilities, SD_BUS_VTABLE_UNPRIVILEGED),
	sd_bus_vtable SD_BUS_METHOD("GetServerInformation", "", "ssss", on_information, SD_BUS_VTABLE_UNPRIVILEGED),
	sd_bus_vtable SD_BUS_SIGNAL("NotificationClosed", "uu", 0),
	sd_bus_vtable SD_BUS_SIGNAL("ActionInvoked", "us", 0),
	sd_bus_vtable SD_BUS_VTABLE_END,
};

int on_name(sd_bus_message* m, void*, sd_bus_error*) {
	constexpr uint32_t k_in_queue{2};
	uint32_t           answer{};
	if(const sd_bus_error* const error{sd_bus_message_get_error(m)})
		Log::logger(Log::LogLevel::Warning, "Notifications: no name on the bus: {}", error->message ? error->message : "?");
	else if(sd_bus_message_read(m, "u", &answer) >= 0 && answer == k_in_queue)
		Log::logger(Log::LogLevel::Warning, "Notifications: another service shows them; Angland waits until it ends");
	return 0;
}

void fail(int error) {
	Log::logger(Log::LogLevel::Warning, "Notifications: no session bus: {}", strerror(-error));
	Notifications::stop();
}

}

namespace Notifications {

void start(const Callbacks& arg_callbacks) {
	if(bus)
		return;
	callbacks = arg_callbacks;
	int r{sd_bus_open_user(&bus)};
	if(r >= 0)
		r = sd_bus_add_object_vtable(bus, nullptr, k_path, k_name, k_vtable.data(), nullptr);
	if(r >= 0)
		r = sd_bus_request_name_async(bus, nullptr, k_name, SD_BUS_NAME_ALLOW_REPLACEMENT | SD_BUS_NAME_QUEUE, on_name, nullptr);
	if(r < 0)
		fail(r);
}

void stop() {
	bus = sd_bus_flush_close_unref(bus);
}

void close(uint32_t id, Reason reason) {
	if(bus && id != k_own_id)
		sd_bus_emit_signal(bus, k_path, k_name, "NotificationClosed", "uu", id, to_underlying(reason));
}

void invoke(uint32_t id, string_view action) {
	if(bus)
		sd_bus_emit_signal(bus, k_path, k_name, "ActionInvoked", "us", id, string{action}.c_str());
}

pollfd get_poll_fd() {
	if(!bus)
		return {.fd = -1, .events = 0, .revents = 0};
	const int events{sd_bus_get_events(bus)};
	return {.fd = sd_bus_get_fd(bus), .events = static_cast<short>(events > 0 ? events : POLLIN), .revents = 0};
}

void process() {
	int r{};
	while(bus && (r = sd_bus_process(bus, nullptr)) > 0) {
	}
	if(r < 0)
		fail(r);
}

}
