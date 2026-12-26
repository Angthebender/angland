#include <algorithm>
#include <array>
#include <optional>
#include <ranges>

#include "backend/apps/apps.hpp"

using namespace std;

namespace {

// How well a word fits. The steps leave room for what usage adds, so that a habit decides only between equals.
constexpr double k_whole{110.};
constexpr double k_start{100.};
constexpr double k_word_start{80.};
constexpr double k_initials{70.};
constexpr double k_inside{60.};
constexpr double k_program{45.};
constexpr double k_other_words{35.};
constexpr double k_scattered{15.};
constexpr double k_most_usage{9.};

bool is_separator(char c) {
	return string_view{" -_.;,:/()+&"}.contains(c);
}

bool starts_word(string_view text, string_view word) {
	for(size_t at{text.find(word)}; at != string_view::npos; at = text.find(word, at + 1))
		if(at == 0 || is_separator(text[at - 1]))
			return true;
	return false;
}

string get_initials(string_view text) {
	string out{};
	for(size_t i{}; i < text.size(); ++i)
		if(!is_separator(text[i]) && (i == 0 || is_separator(text[i - 1])))
			out += text[i];
	return out;
}

// All letters in order, beginning with the first: "frfx" is Firefox.
bool is_scattered(string_view text, string_view word) {
	if(word.size() < 3 || text.empty() || text.front() != word.front())
		return false;
	size_t at{};
	for(const char c : text)
		if(at < word.size() && c == word[at])
			++at;
	return at == word.size();
}

double rate(const Apps::App& app, string_view word) {
	const string_view name{app.folded_name_};
	if(name == word)
		return k_whole;
	if(name.starts_with(word))
		return k_start;
	if(starts_word(name, word))
		return k_word_start;
	if(word.size() > 1 && get_initials(name).starts_with(word))
		return k_initials;
	if(word.size() > 2 && name.contains(word))
		return k_inside;
	if(app.folded_program_.starts_with(word))
		return k_program;
	if(word.size() > 1 && starts_word(app.folded_words_, word))
		return k_other_words;
	return is_scattered(name, word) ? k_scattered : 0.;
}

}

namespace Apps {

string fold(string_view text) {
	// U+00C0 to U+00FF without their accents; the two signs among them stay as they are.
	constexpr string_view k_plain{"aaaaaaaceeeeiiiidnooooo*ouuuuypsaaaaaaaceeeeiiiidnooooo/ouuuuypy"};
	string                out{};
	out.reserve(text.size());
	for(size_t i{}; i < text.size(); ++i) {
		const auto c{static_cast<unsigned char>(text[i])};
		if(c == 0xC3 && i + 1 < text.size() && (text[i + 1] & 0xC0) == 0x80)
			out += k_plain[static_cast<unsigned char>(text[++i]) & 0x3F];
		else
			out += c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : text[i];
	}
	return out;
}

vector<size_t> find(span<const App> apps, const Uses& uses, int64_t now, string_view query) {
	struct Hit {
		size_t index_{};
		double score_{};
	};
	const string   folded{fold(query)};
	vector<string> words{};
	for(const auto part : views::split(folded, ' '))
		if(!part.empty())
			words.emplace_back(string_view{part});

	vector<Hit> hits{};
	for(size_t i{}; i < apps.size(); ++i) {
		const auto use{uses.find(apps[i].id_)};
		double     score{use == uses.end() ? 0. : use->second.get_weight(now)};
		if(!words.empty()) {
			score = min(score, k_most_usage);
			// The whole of it first: "visual st" is one name. Else each word has to be somewhere.
			double fit{rate(apps[i], string_view{folded}.substr(0, folded.find_last_not_of(' ') + 1))};
			if(fit == 0. && words.size() > 1)
				fit = ranges::min(words | views::transform([&app = apps[i]](const string& word) { return rate(app, word); }));
			if(fit == 0.)
				continue;
			score += fit;
		}
		hits.push_back({.index_ = i, .score_ = score});
	}
	ranges::stable_sort(hits, ranges::greater{}, &Hit::score_); // they come sorted by name
	return hits | views::transform(&Hit::index_) | ranges::to<vector>();
}

}
