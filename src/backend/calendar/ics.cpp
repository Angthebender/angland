#include "backend/calendar/ics.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <iterator>
#include <ranges>
#include <span>
#include <system_error>
#include <unordered_map>
#include <utility>

using namespace std;
using namespace std::chrono;

namespace {

constexpr size_t k_max_events{20'000};
constexpr size_t k_max_line{size_t{64} * 1024}; // longer ones are attachments; what is beyond is not read
constexpr size_t k_max_dates{4'000};            // of one event's EXDATE or RDATE
constexpr size_t k_max_zones{500};
constexpr size_t k_max_changes{64}; // observances of one time zone
constexpr size_t k_max_depth{16};
constexpr size_t k_max_occurrences{10'000};
constexpr size_t k_budget{8'000'000}; // steps for one calendar; about half a second at worst, on a worker thread
constexpr size_t k_zone_budget{20'000};
constexpr auto   k_max_duration{days{3660}};

constexpr size_t k_max_title{300}; // bytes
constexpr size_t k_max_name{100};
constexpr size_t k_max_id{512};
constexpr size_t k_max_link{2048};

constexpr char to_lower(char c) {
	return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

bool is_equal(string_view a, string_view b) {
	return ranges::equal(a, b, {}, to_lower, to_lower);
}

string_view trim(string_view text) {
	const auto first{text.find_first_not_of(" \t\r\n")};
	return first == string_view::npos ? string_view{}
									  : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

/// @brief Reads one character; returns U+FFFD and one byte for anything that is not UTF-8.
pair<char32_t, size_t> decode(string_view text) {
	constexpr pair k_broken{U'\uFFFD', size_t{1}};
	const auto     byte{[&](size_t i) { return static_cast<uint8_t>(text[i]); }};
	const uint8_t  lead{byte(0)};
	const size_t   size{lead < 0x80       ? 1u
			: lead >= 0xC2 && lead < 0xE0 ? 2u
			: lead >= 0xE0 && lead < 0xF0 ? 3u
			: lead >= 0xF0 && lead < 0xF5 ? 4u
										  : 0u};
	if(size == 0 || size > text.size())
		return k_broken;
	if(size == 1)
		return {lead, 1};
	char32_t c{static_cast<char32_t>(lead & (0x7F >> size))};
	for(size_t i{1}; i < size; ++i) {
		if((byte(i) & 0xC0) != 0x80)
			return k_broken;
		c = c << 6 | (byte(i) & 0x3F);
	}
	const bool is_overlong{(size == 3 && c < 0x800) || (size == 4 && c < 0x10000)};
	if(is_overlong || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
		return k_broken;
	return {c, size};
}

bool is_space(char32_t c) {
	return c == ' ' || (c >= '\t' && c <= '\r') || c == 0x85 || c == 0x2028 || c == 0x2029;
}

/// @brief Marks that change how the text around them reads: a title could dress up as something else with them.
bool is_hidden(char32_t c) {
	return c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E) ||
		(c >= 0x2060 && c <= 0x2069) || c == 0xFEFF;
}

/// @brief Undoes the escapes of a TEXT value.
string unescape(string_view text) {
	string out{};
	out.reserve(text.size());
	for(size_t i{}; i < text.size(); ++i) {
		if(text[i] != '\\' || i + 1 == text.size()) {
			out += text[i];
			continue;
		}
		const char next{text[++i]};
		out += next == 'n' || next == 'N' ? '\n' : next;
	}
	return out;
}

/// @brief One property: NAME;PARAM=VALUE:VALUE.
struct Property {
	string_view name_{};
	string_view parameters_{};
	string_view value_{};

	/// @brief Returns a parameter without its quotes; empty if it is not there.
	[[nodiscard]] string_view find(string_view name) const {
		string_view rest{parameters_};
		while(!rest.empty()) {
			bool   is_quoted{};
			size_t end{};
			for(; end < rest.size() && (is_quoted || rest[end] != ';'); ++end)
				is_quoted ^= rest[end] == '"';
			string_view part{rest.substr(0, end)};
			rest.remove_prefix(min(end + 1, rest.size()));
			const auto equals{part.find('=')};
			if(equals == string_view::npos || !is_equal(part.substr(0, equals), name))
				continue;
			part.remove_prefix(equals + 1);
			if(part.size() >= 2 && part.front() == '"' && part.back() == '"')
				part = part.substr(1, part.size() - 2);
			return part;
		}
		return {};
	}
};

optional<Property> split(string_view line) {
	bool   is_quoted{};
	size_t name_end{string_view::npos};
	for(size_t i{}; i < line.size(); ++i) {
		const char c{line[i]};
		if(c == '"') {
			is_quoted = !is_quoted;
		} else if(!is_quoted && c == ';' && name_end == string_view::npos) {
			name_end = i;
		} else if(!is_quoted && c == ':') {
			const size_t name{min(name_end, i)};
			return Property{
				.name_       = line.substr(0, name),
				.parameters_ = name < i ? line.substr(name + 1, i - name - 1) : string_view{},
				.value_      = line.substr(i + 1),
			};
		}
	}
	return nullopt;
}

/// @brief Hands out lines with folded ones joined again.
class Lines {
public:
	explicit Lines(string_view text) :
		rest_{text} {}

	/// @brief Returns the next line, valid until the next call.
	[[nodiscard]] optional<string_view> next() {
		if(rest_.empty())
			return nullopt;
		const string_view line{take()};
		if(!is_folded())
			return line.substr(0, k_max_line);
		joined_ = line.substr(0, k_max_line);
		while(is_folded()) {
			rest_.remove_prefix(1);
			joined_ += take().substr(0, k_max_line - joined_.size());
		}
		return joined_;
	}

private:
	string_view rest_{};
	string      joined_{};

	[[nodiscard]] bool is_folded() const { return !rest_.empty() && (rest_.front() == ' ' || rest_.front() == '\t'); }

	string_view take() {
		const auto  end{rest_.find('\n')};
		string_view line{rest_.substr(0, end)};
		rest_.remove_prefix(end == string_view::npos ? rest_.size() : end + 1);
		if(line.ends_with('\r'))
			line.remove_suffix(1);
		return line;
	}
};

constexpr int k_no_zone{-1};

/// @brief A date or time as it is written; its zone may be described further down in the file.
struct Moment {
	local_seconds time_{};
	int           zone_{k_no_zone}; // index into Reader::zone_names_
	bool          is_date_{};
	bool          is_utc_{};
};

struct Draft {
	Ics::Event        event_{};
	string            id_{};
	optional<Moment>  start_{};
	optional<Moment>  end_{};
	optional<seconds> duration_{};
	optional<Moment>  replaces_{}; // RECURRENCE-ID
	string            rule_{};
	vector<Moment>    removed_{};
	vector<Moment>    added_{};
	string            conference_{};
	string            meeting_{};
	string            page_{};
	bool              is_cancelled_{};
};

struct Observance {
	optional<local_seconds> start_{};
	optional<seconds>       from_{};
	optional<seconds>       to_{};
	string                  rule_{};
	vector<Moment>          added_{};
};

struct ZoneDraft {
	string             id_{};
	string             location_{};
	vector<Observance> observances_{};
};

optional<seconds> parse_duration(string_view text) {
	const bool is_negative{text.starts_with('-')};
	if(is_negative || text.starts_with('+'))
		text.remove_prefix(1);
	if(!text.starts_with('P'))
		return nullopt;
	text.remove_prefix(1);
	seconds total{};
	bool    is_time{};
	bool    has_part{};
	while(!text.empty()) {
		if(text.front() == 'T') {
			is_time = true;
			text.remove_prefix(1);
			continue;
		}
		uint32_t value{};
		const auto [end, error]{from_chars(text.data(), text.data() + text.size(), value)};
		if(error != errc{} || end == text.data() + text.size())
			return nullopt;
		text.remove_prefix(static_cast<size_t>(end - text.data()));
		if(value > 1'000'000'000)
			return nullopt;
		switch(text.front()) {
			case 'W':
				total += weeks{value};
				break;
			case 'D':
				total += days{value};
				break;
			case 'H':
				total += hours{value};
				break;
			case 'M':
				if(!is_time)
					return nullopt;
				total += minutes{value};
				break;
			case 'S':
				total += seconds{value};
				break;
			default:
				return nullopt;
		}
		has_part = true;
		text.remove_prefix(1);
	}
	if(!has_part)
		return nullopt;
	return is_negative ? -total : total;
}

/// @brief Reads "+0530" or "-080000".
optional<seconds> parse_offset(string_view text) {
	if(text.size() != 5 && text.size() != 7)
		return nullopt;
	const auto pair_at{[&](size_t at) {
		int value{-1};
		const auto [end, error]{from_chars(text.data() + at, text.data() + at + 2, value)};
		return error == errc{} && end == text.data() + at + 2 ? value : -1;
	}};
	const int  h{pair_at(1)}, m{pair_at(3)}, s{text.size() == 7 ? pair_at(5) : 0};
	if((text[0] != '+' && text[0] != '-') || h < 0 || h > 15 || m < 0 || m > 59 || s < 0 || s > 59)
		return nullopt;
	const seconds offset{hours{h} + minutes{m} + seconds{s}};
	return text[0] == '-' ? -offset : offset;
}

string_view get_host(string_view link) {
	string_view host{link.substr(string_view{"https://"}.size())};
	host = host.substr(0, host.find_first_of("/?#"));
	return host.substr(0, host.find(':'));
}

/// @brief Returns the name people know a meeting service by; empty if this is none.
string_view find_service(string_view host) {
	constexpr array k_services{
		pair{string_view{"meet.google.com"}, string_view{"Google Meet"}},
		pair{string_view{"zoom.us"}, string_view{"Zoom"}},
		pair{string_view{"zoomgov.com"}, string_view{"Zoom"}},
		pair{string_view{"teams.microsoft.com"}, string_view{"Microsoft Teams"}},
		pair{string_view{"teams.live.com"}, string_view{"Microsoft Teams"}},
		pair{string_view{"webex.com"}, string_view{"Webex"}},
		pair{string_view{"facetime.apple.com"}, string_view{"FaceTime"}},
		pair{string_view{"meet.jit.si"}, string_view{"Jitsi Meet"}},
		pair{string_view{"whereby.com"}, string_view{"Whereby"}},
		pair{string_view{"meet.goto.com"}, string_view{"GoTo Meeting"}},
	};
	for(const auto& [domain, name] : k_services) {
		if(!host.ends_with(domain) && !(host.size() == domain.size() && is_equal(host, domain)))
			continue;
		if(host.size() == domain.size() || host[host.size() - domain.size() - 1] == '.')
			return name;
	}
	return {};
}

/// @brief A place that is only a web address reads better as the name of what it opens.
string make_location(string_view text) {
	string            line{Ics::clean_line(text, k_max_link)};
	const string_view link{line};
	if(!Ics::is_safe_link(link)) {
		line = Ics::clean_line(line, k_max_title);
		return line;
	}
	string_view host{get_host(link)};
	if(const string_view service{find_service(host)}; !service.empty())
		return string{service};
	if(host.starts_with("www."))
		host.remove_prefix(4);
	return string{host};
}

/// @brief Collects what a file says; build() puts it together once everything is known.
class Reader {
public:
	/// @brief Reads the file; false if it is no calendar or the work was stopped.
	[[nodiscard]] expected<void, Ics::ParseError> read(string_view text, const stop_token& stop) {
		if(text.starts_with("\xEF\xBB\xBF"))
			text.remove_prefix(3);
		Lines  lines{text};
		size_t count{};
		while(const auto line{lines.next()}) {
			if((++count & 0xFFF) == 0 && stop.stop_requested())
				return unexpected(Ics::ParseError::Cancelled);
			const auto property{split(*line)};
			if(!property)
				continue;
			if(is_equal(property->name_, "BEGIN"))
				begin(trim(property->value_));
			else if(is_equal(property->name_, "END"))
				end(trim(property->value_));
			else if(has_calendar_)
				take(*property);
			// A web page or a picture would otherwise be read to its end.
			if(!has_calendar_ && count > 50)
				break;
		}
		while(!stack_.empty()) // the file broke off
			leave();
		if(!has_calendar_)
			return unexpected(Ics::ParseError::NotCalendar);
		return {};
	}

	[[nodiscard]] Ics::Calendar build() {
		resolve_zones();
		unordered_map<string_view, size_t> series{};
		vector<size_t>                     replacing{};
		for(Draft& draft : drafts_) {
			if(!draft.start_ || (draft.is_cancelled_ && !draft.replaces_))
				continue;
			if(draft.replaces_)
				replacing.push_back(static_cast<size_t>(&draft - drafts_.data()));
			else
				finish(draft);
			if(draft.event_.repeat_ && !draft.id_.empty())
				series.emplace(draft.id_, calendar_.events_.size());
			if(!draft.replaces_)
				calendar_.events_.push_back(std::move(draft.event_));
		}
		// One date of a series that was moved, changed or called off.
		for(const size_t i : replacing) {
			Draft& draft{drafts_[i]};
			if(const auto it{series.find(draft.id_)}; it != series.end())
				remove(calendar_.events_[it->second], *draft.replaces_);
			if(draft.is_cancelled_)
				continue;
			draft.rule_.clear();
			draft.added_.clear();
			finish(draft);
			calendar_.events_.push_back(std::move(draft.event_));
		}
		for(Ics::Event& event : calendar_.events_)
			if(event.repeat_) {
				ranges::sort(event.repeat_->removed_);
				ranges::sort(event.repeat_->removed_days_);
			}
		calendar_.events_.shrink_to_fit();
		return std::move(calendar_);
	}

private:
	enum class Part : uint8_t {
		Calendar,
		Event,
		Zone,
		Change, // STANDARD or DAYLIGHT inside a zone
		Other,
	};

	Ics::Calendar       calendar_{};
	vector<Part>        stack_{};
	vector<string>      names_{}; // of the open parts
	vector<Draft>       drafts_{};
	vector<ZoneDraft>   zone_drafts_{};
	vector<string>      zone_names_{};
	vector<Zones::Zone> zones_{};
	size_t              skipped_{}; // parts deeper than anyone nests them
	bool                has_calendar_{};

	[[nodiscard]] Part top() const { return stack_.empty() ? Part::Other : stack_.back(); }

	void begin(string_view name) {
		if(stack_.size() == k_max_depth) {
			++skipped_;
			return;
		}
		Part part{Part::Other};
		if(is_equal(name, "VCALENDAR")) {
			part          = Part::Calendar;
			has_calendar_ = true;
		} else if(is_equal(name, "VEVENT") && has_calendar_) {
			// An event without its END: it is over when the next one begins.
			if(ranges::contains(stack_, Part::Event))
				while(top() != Part::Calendar && !stack_.empty())
					leave();
			if(drafts_.size() == k_max_events) {
				calendar_.is_cut_ = true;
			} else {
				part = Part::Event;
				drafts_.emplace_back();
			}
		} else if(is_equal(name, "VTIMEZONE") && zone_drafts_.size() < k_max_zones) {
			part = Part::Zone;
			zone_drafts_.emplace_back();
		} else if(top() == Part::Zone && (is_equal(name, "STANDARD") || is_equal(name, "DAYLIGHT")) &&
			zone_drafts_.back().observances_.size() < k_max_changes) {
			part = Part::Change;
			zone_drafts_.back().observances_.emplace_back();
		}
		stack_.push_back(part);
		names_.emplace_back(name.substr(0, 64));
	}

	void end(string_view name) {
		if(skipped_ > 0) {
			--skipped_;
			return;
		}
		const auto is_it{[&](const string& open) { return is_equal(open, name); }};
		if(ranges::none_of(names_, is_it))
			return;
		while(!is_it(names_.back()))
			leave();
		leave();
	}

	void leave() {
		stack_.pop_back();
		names_.pop_back();
	}

	void take(const Property& p) {
		if(skipped_ > 0)
			return;
		switch(top()) {
			case Part::Calendar:
				if(is_equal(p.name_, "X-WR-CALNAME") || (is_equal(p.name_, "NAME") && calendar_.name_.empty()))
					calendar_.name_ = Ics::clean_line(unescape(p.value_), k_max_name);
				break;
			case Part::Event:
				take_event(p, drafts_.back());
				break;
			case Part::Zone:
				if(is_equal(p.name_, "TZID"))
					zone_drafts_.back().id_ = trim(p.value_).substr(0, k_max_id);
				else if(is_equal(p.name_, "X-LIC-LOCATION"))
					zone_drafts_.back().location_ = trim(p.value_).substr(0, k_max_id);
				break;
			case Part::Change:
				take_change(p, zone_drafts_.back().observances_.back());
				break;
			case Part::Other:
				break;
		}
	}

	void take_event(const Property& p, Draft& draft) {
		const auto is{[&](string_view name) { return is_equal(p.name_, name); }};
		if(is("SUMMARY"))
			draft.event_.title_ = Ics::clean_line(unescape(p.value_), k_max_title);
		else if(is("DTSTART"))
			draft.start_ = parse_moment(p.value_, p);
		else if(is("DTEND"))
			draft.end_ = parse_moment(p.value_, p);
		else if(is("DURATION"))
			draft.duration_ = parse_duration(trim(p.value_));
		else if(is("RRULE"))
			draft.rule_ = trim(p.value_).substr(0, 4096);
		else if(is("EXDATE"))
			parse_moments(p, draft.removed_);
		else if(is("RDATE"))
			parse_moments(p, draft.added_);
		else if(is("RECURRENCE-ID"))
			draft.replaces_ = parse_moment(p.value_, p);
		else if(is("UID"))
			draft.id_ = trim(p.value_).substr(0, k_max_id);
		else if(is("STATUS"))
			draft.is_cancelled_ = is_equal(trim(p.value_), "CANCELLED");
		else if(is("LOCATION"))
			take_location(unescape(p.value_), draft);
		else if(is("DESCRIPTION") && draft.meeting_.empty())
			draft.meeting_ = Ics::find_meeting_link(unescape(p.value_));
		else if(is("URL"))
			take_link(p.value_, draft.page_);
		else if(is("CONFERENCE") || is("X-GOOGLE-CONFERENCE") || is("X-MICROSOFT-SKYPETEAMSMEETINGURL") ||
			is("X-MICROSOFT-ONLINEMEETINGEXTERNALLINK"))
			take_link(p.value_, draft.conference_);
	}

	static void take_link(string_view value, string& out) {
		if(const string_view link{trim(value)}; out.empty() && Ics::is_safe_link(link))
			out = link;
	}

	static void take_location(const string& text, Draft& draft) {
		draft.event_.location_ = make_location(text);
		if(string link{Ics::find_meeting_link(text)}; !link.empty())
			draft.meeting_ = std::move(link);
		else
			take_link(text, draft.page_);
	}

	void take_change(const Property& p, Observance& change) {
		if(is_equal(p.name_, "DTSTART")) {
			if(const auto moment{parse_moment(p.value_, p)})
				change.start_ = moment->time_;
		} else if(is_equal(p.name_, "TZOFFSETFROM")) {
			change.from_ = parse_offset(trim(p.value_));
		} else if(is_equal(p.name_, "TZOFFSETTO")) {
			change.to_ = parse_offset(trim(p.value_));
		} else if(is_equal(p.name_, "RRULE")) {
			change.rule_ = trim(p.value_).substr(0, 4096);
		} else if(is_equal(p.name_, "RDATE")) {
			parse_moments(p, change.added_);
		}
	}

	[[nodiscard]] optional<Moment> parse_moment(string_view text, const Property& p) {
		text = trim(text);
		Moment moment{.is_utc_ = text.ends_with('Z')};
		if(moment.is_utc_)
			text.remove_suffix(1);
		const auto time{Recurrence::parse_time(text)};
		if(!time)
			return nullopt;
		moment.time_    = *time;
		moment.is_date_ = text.size() == 8;
		if(!moment.is_date_ && !moment.is_utc_)
			if(const string_view zone{p.find("TZID")}; !zone.empty())
				moment.zone_ = find_zone(zone);
		return moment;
	}

	void parse_moments(const Property& p, vector<Moment>& out) {
		for(const auto part : p.value_ | views::split(',')) {
			if(out.size() == k_max_dates)
				return;
			const string_view text{part};
			// A PERIOD gives start and end; the end is that of the event.
			if(const auto moment{parse_moment(text.substr(0, text.find('/')), p)})
				out.push_back(*moment);
		}
	}

	[[nodiscard]] int find_zone(string_view name) {
		name = name.substr(0, k_max_id);
		if(const auto it{ranges::find(zone_names_, name)}; it != zone_names_.end())
			return static_cast<int>(it - zone_names_.begin());
		if(zone_names_.size() == k_max_zones)
			return k_no_zone;
		zone_names_.emplace_back(name);
		return static_cast<int>(zone_names_.size()) - 1;
	}

	void resolve_zones() {
		zones_.resize(zone_names_.size());
		for(size_t i{}; i < zone_names_.size(); ++i) {
			zones_[i].known_ = Zones::find(zone_names_[i]);
			const auto draft{ranges::find(zone_drafts_, zone_names_[i], &ZoneDraft::id_)};
			if(zones_[i].known_ || draft == zone_drafts_.end())
				continue;
			if((zones_[i].known_ = Zones::find(draft->location_)))
				continue;
			if(auto custom{make_zone(*draft)}) {
				zones_[i].custom_ = custom.get();
				calendar_.zones_.push_back(std::move(custom));
			}
		}
	}

	[[nodiscard]] static unique_ptr<Zones::Custom> make_zone(const ZoneDraft& draft) {
		auto                          zone{make_unique<Zones::Custom>()};
		vector<pair<seconds, size_t>> from{}; // the offset before each change, with its place
		Recurrence::Budget            budget{.left_ = k_zone_budget};
		for(const Observance& o : draft.observances_) {
			if(!o.start_ || !o.to_)
				continue;
			const auto add{[&](local_seconds at) {
				from.emplace_back(o.from_.value_or(*o.to_), zone->changes_.size());
				zone->changes_.push_back({.at_ = at, .offset_ = *o.to_});
			}};
			if(const auto rule{Recurrence::parse(o.rule_)}) {
				const seconds offset{o.from_.value_or(0s)};
				Recurrence::walk(*rule,
					*o.start_,
					local_days{1970y / 1 / 1},
					local_days{2100y / 1 / 1},
					budget,
					[&](local_seconds at) {
						if(rule->is_until_utc_ && at - offset > *rule->until_)
							return false;
						add(at);
						return true;
					});
			} else {
				add(*o.start_);
			}
			for(const Moment& moment : o.added_)
				add(moment.time_);
		}
		if(zone->changes_.empty())
			return nullptr;
		const auto first{ranges::min_element(zone->changes_, {}, &Zones::Custom::Change::at_)};
		zone->before_ = from[static_cast<size_t>(first - zone->changes_.begin())].first;
		ranges::stable_sort(zone->changes_, {}, &Zones::Custom::Change::at_);
		return zone;
	}

	[[nodiscard]] Zones::Zone zone_of(const Moment& moment) const {
		if(moment.is_utc_)
			return {.known_ = Zones::get_utc()};
		return moment.zone_ == k_no_zone ? Zones::Zone{} : zones_[static_cast<size_t>(moment.zone_)];
	}

	void remove(Ics::Event& event, const Moment& moment) const {
		Ics::Repeat& repeat{*event.repeat_};
		if(moment.is_date_ || event.is_all_day_)
			repeat.removed_days_.push_back(floor<days>(moment.time_));
		else
			repeat.removed_.push_back(instant_of(event, moment));
	}

	// A time without a zone in an event that has one means the event's.
	[[nodiscard]] sys_seconds instant_of(const Ics::Event& event, const Moment& moment) const {
		const Zones::Zone zone{zone_of(moment)};
		return (zone.known_ || zone.custom_ ? zone : event.zone_).to_sys(moment.time_);
	}

	void finish(Draft& draft) const {
		Ics::Event&   event{draft.event_};
		const Moment& start{*draft.start_};
		event.start_       = start.time_;
		event.is_all_day_  = start.is_date_;
		event.zone_        = start.is_date_ ? Zones::Zone{} : zone_of(start);
		event.is_floating_ = !event.zone_.known_ && !event.zone_.custom_;

		seconds duration{draft.duration_.value_or(0s)};
		if(draft.end_)
			duration = event.is_all_day_ ? floor<days>(draft.end_->time_) - event.start_
										 : instant_of(event, *draft.end_) - event.zone_.to_sys(event.start_);
		if(event.is_all_day_)
			duration = max<seconds>(ceil<days>(duration), days{1});
		event.duration_ = clamp<seconds>(duration, 0s, k_max_duration);

		event.link_ = !draft.conference_.empty() ? std::move(draft.conference_)
			: !draft.meeting_.empty()            ? std::move(draft.meeting_)
												 : std::move(draft.page_);

		auto rule{draft.rule_.empty() ? nullopt : Recurrence::parse(draft.rule_)};
		if(!rule && draft.added_.empty())
			return;
		event.repeat_        = make_unique<Ics::Repeat>();
		event.repeat_->rule_ = std::move(rule);
		for(const Moment& moment : draft.added_)
			event.repeat_->added_.push_back(event.is_all_day_
					? sys_seconds{floor<days>(moment.time_).time_since_epoch()}
					: instant_of(event, moment));
		for(const Moment& moment : draft.removed_)
			remove(event, moment);
	}
};

}

namespace Ics {

string clean_line(string_view text, size_t max_bytes) {
	string out{};
	bool   is_space_pending{};
	while(!text.empty()) {
		const auto [c, size]{decode(text)};
		const string_view bytes{c == U'\uFFFD' ? string_view{"\uFFFD"} : text.substr(0, size)};
		text.remove_prefix(size);
		if(is_space(c)) {
			is_space_pending = !out.empty();
			continue;
		}
		if(is_hidden(c))
			continue;
		if(out.size() + bytes.size() + (is_space_pending ? 1 : 0) > max_bytes)
			break;
		if(exchange(is_space_pending, false))
			out += ' ';
		out += bytes;
	}
	out.shrink_to_fit();
	return out;
}

bool is_safe_link(string_view link) {
	constexpr string_view k_scheme{"https://"};
	if(link.size() > k_max_link || link.size() <= k_scheme.size() ||
		!is_equal(link.substr(0, k_scheme.size()), k_scheme))
		return false;
	if(ranges::any_of(link, [](char c) { return c <= ' ' || c > '~' || string_view{"\"<>\\^`{|}"}.contains(c); }))
		return false;
	string_view host{link.substr(k_scheme.size())};
	host = host.substr(0, host.find_first_of("/?#"));
	// "https://bank.com@evil.com" is not what it looks like.
	if(host.contains('@'))
		return false;
	const auto  colon{host.find(':')};
	string_view port{colon == string_view::npos ? string_view{} : host.substr(colon + 1)};
	host = host.substr(0, colon);
	return !host.empty() && !host.starts_with('-') && !host.starts_with('.') &&
		ranges::all_of(host,
			[](char c) {
				return to_lower(c) != c || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
			}) &&
		port.size() <= 5 && ranges::all_of(port, [](char c) { return c >= '0' && c <= '9'; });
}

string_view get_service(string_view link) {
	return is_safe_link(link) ? find_service(get_host(link)) : string_view{};
}

string find_meeting_link(string_view text) {
	constexpr string_view k_scheme{"https://"};
	for(size_t at{}; (at = text.find(k_scheme, at)) != string_view::npos; at += k_scheme.size()) {
		string_view link{text.substr(at)};
		link = link.substr(0, link.find_first_of(" \t\r\n\"'<>\\^`{|}"));
		while(!link.empty() && string_view{".,;:!?)]*_"}.contains(link.back()))
			link.remove_suffix(1);
		string plain{link};
		// Descriptions are often HTML.
		for(size_t entity{}; (entity = plain.find("&amp;", entity)) != string::npos; ++entity)
			plain.erase(entity + 1, 4);
		if(is_safe_link(plain) && !find_service(get_host(plain)).empty())
			return plain;
	}
	return {};
}

expected<Calendar, ParseError> parse(string_view text, stop_token stop) {
	Reader reader{};
	if(const auto result{reader.read(text, stop)}; !result)
		return unexpected(result.error());
	return reader.build();
}

vector<Occurrence>
expand(const Calendar& calendar, local_days first, local_days last, const time_zone& reader, stop_token stop) {
	vector<Occurrence>  out{};
	vector<sys_seconds> times{};
	Recurrence::Budget  budget{.left_ = k_budget, .stop_ = std::move(stop)};
	for(const Event& event : calendar.events_) {
		if(out.size() >= k_max_occurrences || !budget.take())
			break;
		// Generous by a day on both ends: the reader may live on the other side of the date line.
		const local_days from{first - ceil<days>(event.duration_) - days{1}};
		const local_days to{last + days{1}};
		times.clear();
		const auto          add{[&](local_seconds start) {
			if(start >= from && start < to + days{1})
				times.push_back(event.zone_.to_sys(start));
		}};
		const Repeat* const repeat{event.repeat_.get()};
		if(!repeat || !repeat->rule_) {
			add(event.start_);
		} else {
			const auto& rule{*repeat->rule_};
			Recurrence::walk(rule, event.start_, from, to, budget, [&](local_seconds start) {
				if(rule.is_until_utc_ && event.zone_.to_sys(start).time_since_epoch() > rule.until_->time_since_epoch())
					return false;
				add(start);
				return start < to + days{1} && times.size() < k_max_occurrences;
			});
		}
		if(repeat) {
			ranges::copy_if(repeat->added_, back_inserter(times), [&](sys_seconds t) {
				return t.time_since_epoch() >= from.time_since_epoch() &&
					t.time_since_epoch() < (to + days{1}).time_since_epoch();
			});
			ranges::sort(times);
			times.erase(ranges::unique(times).begin(), times.end());
		}

		for(const sys_seconds time : times) {
			// Taken out: either this very moment, or whatever begins on that day where the event lives.
			if(repeat && ranges::binary_search(repeat->removed_, time))
				continue;
			const auto localize{[&](sys_seconds t) {
				return event.is_all_day_ || event.is_floating_ ? local_seconds{t.time_since_epoch()}
															   : reader.to_local(t);
			}};
			if(repeat && !repeat->removed_days_.empty()) {
				const local_seconds there{event.zone_.known_ ? event.zone_.known_->to_local(time) : localize(time)};
				if(ranges::binary_search(repeat->removed_days_, floor<days>(there)))
					continue;
			}
			Occurrence o{.event_ = static_cast<uint32_t>(&event - calendar.events_.data()), .start_ = localize(time)};
			o.end_       = event.is_all_day_ ? o.start_ + event.duration_ : localize(time + event.duration_);
			o.first_day_ = floor<days>(o.start_);
			// Midnight belongs to the day before: a party until 0:00 is not on the next page.
			o.last_day_ = max(o.first_day_, floor<days>(o.end_ - seconds{1}));
			if(o.last_day_ >= first && o.first_day_ <= last && out.size() < k_max_occurrences)
				out.push_back(o);
		}
	}
	return out;
}

}
