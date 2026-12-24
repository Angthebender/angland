#include "backend/calendar/zones.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <stdexcept>
#include <utility>

using namespace std;
using namespace std::chrono;

namespace {

// Outlook and Exchange write Windows names. After Unicode's windowsZones.xml, with the zone of the main territory.
constexpr array k_windows_names{
	pair{string_view{"Alaskan Standard Time"}, string_view{"America/Anchorage"}},
	pair{string_view{"Arab Standard Time"}, string_view{"Asia/Riyadh"}},
	pair{string_view{"Arabian Standard Time"}, string_view{"Asia/Dubai"}},
	pair{string_view{"Arabic Standard Time"}, string_view{"Asia/Baghdad"}},
	pair{string_view{"Argentina Standard Time"}, string_view{"America/Argentina/Buenos_Aires"}},
	pair{string_view{"Atlantic Standard Time"}, string_view{"America/Halifax"}},
	pair{string_view{"AUS Central Standard Time"}, string_view{"Australia/Darwin"}},
	pair{string_view{"AUS Eastern Standard Time"}, string_view{"Australia/Sydney"}},
	pair{string_view{"Bangladesh Standard Time"}, string_view{"Asia/Dhaka"}},
	pair{string_view{"Canada Central Standard Time"}, string_view{"America/Regina"}},
	pair{string_view{"Cen. Australia Standard Time"}, string_view{"Australia/Adelaide"}},
	pair{string_view{"Central America Standard Time"}, string_view{"America/Guatemala"}},
	pair{string_view{"Central Europe Standard Time"}, string_view{"Europe/Budapest"}},
	pair{string_view{"Central European Standard Time"}, string_view{"Europe/Warsaw"}},
	pair{string_view{"Central Standard Time"}, string_view{"America/Chicago"}},
	pair{string_view{"Central Standard Time (Mexico)"}, string_view{"America/Mexico_City"}},
	pair{string_view{"China Standard Time"}, string_view{"Asia/Shanghai"}},
	pair{string_view{"Coordinated Universal Time"}, string_view{"Etc/UTC"}},
	pair{string_view{"E. Africa Standard Time"}, string_view{"Africa/Nairobi"}},
	pair{string_view{"E. Australia Standard Time"}, string_view{"Australia/Brisbane"}},
	pair{string_view{"E. Europe Standard Time"}, string_view{"Europe/Chisinau"}},
	pair{string_view{"E. South America Standard Time"}, string_view{"America/Sao_Paulo"}},
	pair{string_view{"Eastern Standard Time"}, string_view{"America/New_York"}},
	pair{string_view{"Egypt Standard Time"}, string_view{"Africa/Cairo"}},
	pair{string_view{"Fiji Standard Time"}, string_view{"Pacific/Fiji"}},
	pair{string_view{"FLE Standard Time"}, string_view{"Europe/Kiev"}},
	pair{string_view{"GMT Standard Time"}, string_view{"Europe/London"}},
	pair{string_view{"Greenwich Standard Time"}, string_view{"Atlantic/Reykjavik"}},
	pair{string_view{"GTB Standard Time"}, string_view{"Europe/Bucharest"}},
	pair{string_view{"Hawaiian Standard Time"}, string_view{"Pacific/Honolulu"}},
	pair{string_view{"India Standard Time"}, string_view{"Asia/Kolkata"}},
	pair{string_view{"Iran Standard Time"}, string_view{"Asia/Tehran"}},
	pair{string_view{"Israel Standard Time"}, string_view{"Asia/Jerusalem"}},
	pair{string_view{"Korea Standard Time"}, string_view{"Asia/Seoul"}},
	pair{string_view{"Morocco Standard Time"}, string_view{"Africa/Casablanca"}},
	pair{string_view{"Mountain Standard Time"}, string_view{"America/Denver"}},
	pair{string_view{"Myanmar Standard Time"}, string_view{"Asia/Yangon"}},
	pair{string_view{"Nepal Standard Time"}, string_view{"Asia/Kathmandu"}},
	pair{string_view{"New Zealand Standard Time"}, string_view{"Pacific/Auckland"}},
	pair{string_view{"Newfoundland Standard Time"}, string_view{"America/St_Johns"}},
	pair{string_view{"Pacific SA Standard Time"}, string_view{"America/Santiago"}},
	pair{string_view{"Pacific Standard Time"}, string_view{"America/Los_Angeles"}},
	pair{string_view{"Pakistan Standard Time"}, string_view{"Asia/Karachi"}},
	pair{string_view{"Romance Standard Time"}, string_view{"Europe/Paris"}},
	pair{string_view{"Russian Standard Time"}, string_view{"Europe/Moscow"}},
	pair{string_view{"SA Eastern Standard Time"}, string_view{"America/Cayenne"}},
	pair{string_view{"SA Pacific Standard Time"}, string_view{"America/Bogota"}},
	pair{string_view{"SA Western Standard Time"}, string_view{"America/La_Paz"}},
	pair{string_view{"SE Asia Standard Time"}, string_view{"Asia/Bangkok"}},
	pair{string_view{"Singapore Standard Time"}, string_view{"Asia/Singapore"}},
	pair{string_view{"South Africa Standard Time"}, string_view{"Africa/Johannesburg"}},
	pair{string_view{"Sri Lanka Standard Time"}, string_view{"Asia/Colombo"}},
	pair{string_view{"Taipei Standard Time"}, string_view{"Asia/Taipei"}},
	pair{string_view{"Tasmania Standard Time"}, string_view{"Australia/Hobart"}},
	pair{string_view{"Tokyo Standard Time"}, string_view{"Asia/Tokyo"}},
	pair{string_view{"Turkey Standard Time"}, string_view{"Europe/Istanbul"}},
	pair{string_view{"US Eastern Standard Time"}, string_view{"America/Indiana/Indianapolis"}},
	pair{string_view{"US Mountain Standard Time"}, string_view{"America/Phoenix"}},
	pair{string_view{"UTC"}, string_view{"Etc/UTC"}},
	pair{string_view{"Venezuela Standard Time"}, string_view{"America/Caracas"}},
	pair{string_view{"W. Australia Standard Time"}, string_view{"Australia/Perth"}},
	pair{string_view{"W. Central Africa Standard Time"}, string_view{"Africa/Lagos"}},
	pair{string_view{"W. Europe Standard Time"}, string_view{"Europe/Berlin"}},
	pair{string_view{"West Asia Standard Time"}, string_view{"Asia/Tashkent"}},
	pair{string_view{"tzone://Microsoft/Utc"}, string_view{"Etc/UTC"}},
};

const time_zone* locate(string_view name) {
	try {
		return locate_zone(name);
	} catch(const runtime_error&) {
		return nullptr;
	}
}

}

namespace Zones {

sys_seconds Zone::to_sys(local_seconds time) const {
	if(custom_) {
		const auto next{ranges::upper_bound(custom_->changes_, time, {}, &Custom::Change::at_)};
		return sys_seconds{
			time.time_since_epoch() - (next == custom_->changes_.begin() ? custom_->before_ : prev(next)->offset_)};
	}
	if(!known_)
		return sys_seconds{time.time_since_epoch()};
	// For a skipped time `first` is the offset before the change, for a repeated one the earlier of the two.
	return sys_seconds{time.time_since_epoch() - known_->get_info(time).first.offset};
}

const time_zone* find(string_view name) {
	if(name.empty() || name.size() > 256)
		return nullptr;
	if(const auto it{ranges::find(k_windows_names, name, &pair<string_view, string_view>::first)};
		it != k_windows_names.end())
		return locate(it->second);
	if(const time_zone* const zone{locate(name)})
		return zone;
	// "/citadel.org/20250101_1/Europe/Berlin": the last three, two or one parts are the name.
	size_t           cut{name.size()};
	const time_zone* found{};
	for(int parts{}; parts < 3 && cut > 0; ++parts) {
		cut = name.rfind('/', cut - 1);
		if(cut == string_view::npos)
			break;
		// A longer match wins: "Indianapolis" alone is no zone, "Indiana/Indianapolis" neither.
		if(const time_zone* const zone{locate(name.substr(cut + 1))})
			found = zone;
	}
	return found;
}

const time_zone* get_utc() {
	return locate("Etc/UTC");
}

}
