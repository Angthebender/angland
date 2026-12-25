#include "sound_view.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "levels.hpp"
#include "widgets.hpp"
#include "app/island.hpp"
#include "app/state_manager.hpp"
#include "backend/privacy/privacy.hpp"
#include "backend/sysinfo/sysinfo.hpp"

using namespace std;
using Object::Handle;
using SysInfo::AudioDevice;

namespace {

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

void (*on_back)(){};

size_t count(bool is_input) {
	return static_cast<size_t>(ranges::count(devices, is_input, &AudioDevice::is_input_));
}

float get_list_height() {
	const auto section = [](size_t n) { return k_label + static_cast<float>(max<size_t>(n, 1)) * k_row; };
	return section(count(false)) + Panel::k_gap_small + section(count(true));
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

void on_row(const Object::Event& e) {
	if(e.tag_ >= rows.size())
		return;
	// The circle answers at once; PipeWire's own answer follows and wins.
	const auto is_input = [](const Row& r) { return ranges::find(devices, r.id_, &AudioDevice::id_)->is_input_; };
	const Row& chosen{rows[e.tag_]};
	for(Row& r : rows)
		if(is_input(r) == is_input(chosen) && r.is_on_ != (&r == &chosen)) {
			r.is_on_ = &r == &chosen;
			Panel::set_on(*context, r.circle_, r.is_on_, true);
		}
	SysInfo::set_default_audio_device(chosen.id_);
	Island::request_redraw(true);
}

void build_label(Section& section, string_view text, bool has_device, Object::EventCallback on_mute) {
	const Handle box{context->create_group(list, {.height_ = k_label})};
	context->set_size_mode(box, Object::Axis::Horizontal, Object::SizeMode::Grow);
	context->set_layout(box, {.align_ = Object::Alignment::Center, .justify_ = Object::Justify::SpaceBetween});
	context->text(Widgets::make_text(*context, box, fonts.caption_font, Panel::k_secondary)).set_text(text);
	if(!has_device)
		return;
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

void build_section(Section& section, bool is_input) {
	const size_t n{count(is_input)};
	section = {};
	build_label(section, is_input ? "Microphone" : "Output", n > 0, [is_input]() -> Object::EventCallback {
		if(is_input)
			return [](const Object::Event&) { Privacy::toggle_mic_mute(); };
		return [](const Object::Event&) {
			if(const auto v{SysInfo::get_volume()})
				SysInfo::set_muted(!v->is_muted_);
		};
	}());
	for(const AudioDevice& d : devices)
		if(d.is_input_ == is_input)
			build_row(d);
	if(n > 0)
		return;
	const Handle empty{context->create_group(list, {.height_ = k_row})};
	context->set_layout(empty, {.align_ = Object::Alignment::Center});
	context->text(Widgets::make_text(*context, empty, fonts.label_font, Panel::k_secondary))
		.set_text(is_input ? "No microphone connected" : "No sound output connected");
}

void build_list() {
	if(list)
		context->destroy(list);
	rows.clear();
	rows.reserve(devices.size());
	list = context->create_group(viewport, {.width_ = Panel::k_content});
	context->set_layout(list, {.dir_ = Object::Direction::Column});
	context->set_size_mode(list, Object::Axis::Vertical, Object::SizeMode::Fit);
	build_section(outputs, false);
	context->create_group(list, {.width_ = Panel::k_content, .height_ = Panel::k_gap_small});
	build_section(inputs, true);
	refresh_output(false);
	show_muted(inputs, Privacy::get_state().is_mic_muted_, false);
	apply_scroll();
}

void refresh_devices() {
	vector<AudioDevice> now{SysInfo::get_audio_devices()};
	if(now == devices)
		return;
	const bool is_same_list{ranges::equal(now, devices, {}, &AudioDevice::id_, &AudioDevice::id_)};
	devices = std::move(now);
	if(!is_same_list) {
		build_list();
		StateManager::refresh_size();
		return;
	}
	for(Row& r : rows) {
		const bool is_on{ranges::find(devices, r.id_, &AudioDevice::id_)->is_default_};
		if(exchange(r.is_on_, is_on) != is_on)
			Panel::set_on(*context, r.circle_, is_on, true);
	}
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
