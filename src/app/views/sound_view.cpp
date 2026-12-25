#include "sound_view.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "levels.hpp"
#include "widgets.hpp"
#include "app/API.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "backend/privacy/privacy.hpp"
#include "backend/sysinfo/sysinfo.hpp"
#include "backend/timer.hpp"

using namespace std;
using Object::Handle;
using SysInfo::AudioDevice;
using SysInfo::DeviceRole;

namespace {

constexpr auto  k_answer{2s}; // how long PipeWire may take to change the device
constexpr float k_row{44.f};
constexpr float k_row_radius{14.f};
constexpr float k_row_padding{6.f};
constexpr float k_circle{32.f};
constexpr float k_icon{18.f};
constexpr float k_label{28.f};
constexpr float k_mute_width{76.f};
constexpr float k_note_max{120.f};
constexpr float k_text{Panel::k_content - 2.f * k_row_padding - k_circle - 2.f * Panel::k_gap};
constexpr float k_top{2.f * (Panel::k_button + Panel::k_gap) + Panel::k_padding};
constexpr float k_list_max{480.f - k_top - Panel::k_padding}; // more devices than that scroll

struct Row {
	uint32_t id_{};
	Handle   box_{}, circle_{};
	bool     is_on_{};
};

/// @brief The outputs or the microphones.
struct Section {
	Handle mute_{}, mute_text_{};
	bool   is_muted_{};
};

ControlCenter::Fonts fonts{};
Object::Context*     context{};
Handle               root{}, content{}, viewport{}, list{};
vector<AudioDevice>  devices{}; // what the list was built from
vector<Row>          rows{};
Section              outputs{}, inputs{};
float                scroll_y{};
Timer::EventHandle   answer_timer{};

void (*on_back)(){};

size_t count(DeviceRole role) {
	return static_cast<size_t>(ranges::count(devices, role, &AudioDevice::role_));
}

float get_list_height() {
	const auto section = [](size_t n) { return k_label + static_cast<float>(max<size_t>(n, 1)) * k_row; };
	const size_t cameras{count(DeviceRole::Camera)};
	return section(count(DeviceRole::Output)) + Panel::k_gap_small + section(count(DeviceRole::Microphone)) +
		(cameras > 0 ? Panel::k_gap_small + section(cameras) : 0.f);
}

void apply_scroll() {
	scroll_y = clamp(scroll_y, 0.f, max(0.f, get_list_height() - min(get_list_height(), k_list_max)));
	context->set_pos(list, 0.f, -scroll_y);
}

void on_scroll(const Object::Event& e) {
	scroll_y += e.dy_;
	apply_scroll();
	Island::request_redraw(true);
}

void show_muted(Section& section, bool is_muted, bool should_animate) {
	if(!section.mute_ || (should_animate && section.is_muted_ == is_muted))
		return;
	section.is_muted_ = is_muted;
	Panel::set_on(*context, section.mute_, is_muted, should_animate);
	context->text(section.mute_text_).set_text(is_muted ? "Muted" : "Mute");
}

void refresh_output(bool should_animate) {
	const auto v{SysInfo::get_volume()};
	show_muted(outputs, v && v->is_muted_, should_animate);
}

// The circles as PipeWire has them.
void show_chosen() {
	for(Row& r : rows) {
		const bool is_on{ranges::find(devices, r.id_, &AudioDevice::id_)->is_default_};
		if(exchange(r.is_on_, is_on) != is_on)
			Panel::set_on(*context, r.circle_, is_on, true);
	}
}

void on_answer_due() {
	answer_timer = {};
	show_chosen();
	Island::request_redraw(true);
}

void on_row(const Object::Event& e) {
	if(e.tag_ >= rows.size())
		return;
	// The circle answers at once; PipeWire's own answer follows and wins.
	const auto role_of = [](const Row& r) { return ranges::find(devices, r.id_, &AudioDevice::id_)->role_; };
	const Row& chosen{rows[e.tag_]};
	for(Row& r : rows)
		if(role_of(r) == role_of(chosen) && r.is_on_ != (&r == &chosen)) {
			r.is_on_ = &r == &chosen;
			Panel::set_on(*context, r.circle_, r.is_on_, true);
		}
	SysInfo::set_default_audio_device(chosen.id_);
	Api::cancel_event(answer_timer);
	answer_timer = Api::push_event(k_answer, on_answer_due, 0.f); // nothing changed: it goes back
	Island::request_redraw(true);
}

Handle build_label(string_view text) {
	const Handle box{context->create_group(list, {.height_ = k_label})};
	context->set_size_mode(box, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_layout(box, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	context->text(Widgets::make_text(*context, box, fonts.caption_font, Panel::k_secondary)).set_text(text);
	return box;
}

void build_mute(Section& section, Handle box, Object::EventCallback on_mute) {
	section.mute_ = Panel::make_button(
		*context, box, {.width_ = k_mute_width, .height_ = k_label}, k_label / 2.f, Panel::Style::Filled, on_mute);
	section.mute_text_ = Widgets::make_text(*context, section.mute_, fonts.caption_font, Panel::k_primary);
}

void build_row(const AudioDevice& d) {
	Row& r{rows.emplace_back(Row{.id_ = d.id_, .is_on_ = d.is_default_})};
	r.box_ = Panel::make_button(*context,
		list,
		{.height_ = k_row},
		k_row_radius,
		Panel::Style::Plain,
		on_row,
		static_cast<uint32_t>(rows.size() - 1));
	context->set_layout(r.box_,
		{.padding_ = Object::Insets::xy(k_row_padding, 0.f), .spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center});
	context->set_size_mode(r.box_, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_size_mode(r.box_, Object::Axis::Vertical, Object::SizeMode::Fixed);

	r.circle_ = context->create_rect(r.box_, {.frame_ = {.width_ = k_circle, .height_ = k_circle}, .radius_ = k_circle / 2.f});
	context->set_layout(r.circle_, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::Center});
	Panel::set_on(*context, r.circle_, r.is_on_, false);
	const Handle icon{Panel::make_image(*context, r.circle_, k_icon)};
	context->image(icon).set_tint(Panel::k_primary);
	Panel::upload(*context, icon, SoundView::get_icon(d.label_.kind_), k_icon);

	const string note{Widgets::elide(d.label_.note_, fonts.caption_font, k_note_max)};
	const Handle name_box{Panel::make_box(*context, r.box_, {})};
	context->set_size_mode(name_box, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->text(Widgets::make_text(*context, name_box, fonts.label_font, Panel::k_primary))
		.set_text(Widgets::elide(d.label_.name_, fonts.label_font, note.empty() ? k_text : k_text - k_note_max - Panel::k_gap));
	if(!note.empty())
		context->text(Widgets::make_text(*context, r.box_, fonts.caption_font, Panel::k_secondary)).set_text(note);
}

void build_rows(DeviceRole role, string_view empty_text) {
	for(const AudioDevice& d : devices)
		if(d.role_ == role)
			build_row(d);
	if(count(role) > 0)
		return;
	const Handle empty{context->create_group(list, {.height_ = k_row})};
	context->set_layout(empty, {.align_ = Object::Alignment::Center});
	context->text(Widgets::make_text(*context, empty, fonts.label_font, Panel::k_secondary)).set_text(empty_text);
}

void build_gap() {
	context->create_group(list, {.width_ = Panel::k_content, .height_ = Panel::k_gap_small});
}

void build_list() {
	if(list)
		context->destroy(list);
	rows.clear();
	rows.reserve(devices.size());
	list = context->create_group(viewport, {.width_ = Panel::k_content});
	context->set_layout(list, {.dir_ = Object::Direction::Column});
	context->set_size_mode(list, Object::Axis::Vertical, Object::SizeMode::Fit);
	outputs = inputs = {};
	const Handle output{build_label("Output")};
	if(count(DeviceRole::Output) > 0)
		build_mute(outputs, output, [](const Object::Event&) {
			if(const auto v{SysInfo::get_volume()})
				SysInfo::set_muted(!v->is_muted_);
		});
	build_rows(DeviceRole::Output, "No sound output connected");
	build_gap();
	const Handle input{build_label("Microphone")};
	if(count(DeviceRole::Microphone) > 0)
		build_mute(inputs, input, [](const Object::Event&) { Privacy::toggle_mic_mute(); });
	build_rows(DeviceRole::Microphone, "No microphone connected");
	if(count(DeviceRole::Camera) > 0) {
		build_gap();
		context->text(Widgets::make_text(*context, build_label("Camera"), fonts.caption_font, Panel::k_tertiary))
			.set_text("if the app supports it");
		build_rows(DeviceRole::Camera, {});
	}
	refresh_output(false);
	show_muted(inputs, Privacy::get_state().is_mic_muted_, false);
	apply_scroll();
}

void refresh_devices() {
	vector<AudioDevice> now{SysInfo::get_audio_devices()};
	if(now == devices)
		return;
	// All but which one is in use.
	const auto is_same = [](AudioDevice a, const AudioDevice& b) {
		a.is_default_ = b.is_default_;
		return a == b;
	};
	const bool is_same_list{ranges::equal(now, devices, is_same)};
	devices = std::move(now);
	if(!is_same_list) {
		build_list();
		StateManager::refresh_size();
		return;
	}
	show_chosen();
}

void on_sysinfo(SysInfo::Update u) {
	if(SysInfo::has_flag(u, SysInfo::Update::Devices))
		refresh_devices();
	if(SysInfo::has_flag(u, SysInfo::Update::Volume)) {
		Levels::sync(Levels::Id::Sound, true);
		refresh_output(true);
	}
	Island::request_redraw(true);
}

}

namespace SoundView {

float get_height() {
	if(!content)
		devices = SysInfo::get_audio_devices();
	return k_top + min(get_list_height(), k_list_max) + Panel::k_padding;
}

string_view get_icon(SysInfo::AudioKind kind) {
	switch(kind) {
		case SysInfo::AudioKind::Speaker: return "glyph-icons/speaker";
		case SysInfo::AudioKind::Headphones: return "glyph-icons/headphones";
		case SysInfo::AudioKind::Display: return "glyph-icons/computer";
		case SysInfo::AudioKind::Microphone: return "glyph-icons/mic";
		case SysInfo::AudioKind::Camera: return "glyph-icons/camera";
	}
	return "glyph-icons/speaker";
}

void start(Object::Context& ctx, Handle page, const ControlCenter::Fonts& arg_fonts, void (*arg_on_back)()) {
	context = &ctx;
	root    = page;
	fonts   = arg_fonts;
	on_back = arg_on_back;
	devices = SysInfo::get_audio_devices();
	SysInfo::add_listener(on_sysinfo);

	content = ctx.create_group(page);
	ctx.set_layout(page, {});
	ctx.set_layout(content,
		{.padding_ = {.left_ = Panel::k_padding, .top_ = Panel::k_padding, .right_ = Panel::k_padding, .bottom_ = 0.f},
		 .spacing_ = Panel::k_gap,
		 .dir_     = Object::Direction::Column});
	ctx.set_size_mode(content, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(content, Object::Axis::Vertical, Object::SizeMode::Grow);
	// A near miss between the rows must not reach the island and close the page.
	ctx.set_clickable(content, true);

	const Handle header{Panel::make_box(ctx, content, {.spacing_ = Panel::k_gap, .align_ = Object::Alignment::Center})};
	Panel::make_back(ctx, header, [](const Object::Event&) { on_back(); });
	ctx.text(Widgets::make_text(ctx, header, fonts.major_font, Panel::k_primary)).set_text("Sound");

	Levels::start(ctx, content, Levels::Id::Sound, Panel::k_content);

	// No layout on the viewport: it would put the list back at the top each time it runs.
	viewport = ctx.create_group(content);
	ctx.set_size_mode(viewport, Object::Axis::Horizontal, Object::SizeMode::Grow);
	ctx.set_size_mode(viewport, Object::Axis::Vertical, Object::SizeMode::Grow);
	ctx.set_clip(viewport, true);
	ctx.on(viewport, Object::EventType::Scroll, on_scroll);
	build_list();
}

void refresh_mic() {
	if(!content)
		return;
	show_muted(inputs, Privacy::get_state().is_mic_muted_, true);
	Island::request_redraw(true);
}

void stop() {
	if(!content)
		return;
	SysInfo::remove_listener(on_sysinfo);
	Api::cancel_event(answer_timer);
	answer_timer = {};
	SysInfo::release_controls();
	Levels::stop();
	context->destroy(content);
	context->clear_layout(root);
	content = viewport = list = {};
	outputs = inputs = {};
	rows     = {};
	devices  = {};
	scroll_y = 0.f;
}

}
