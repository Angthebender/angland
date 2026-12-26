#include "app/calculator.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <numbers>
#include <utility>

using namespace std;

namespace {

bool is_digit(char c) {
	return c >= '0' && c <= '9';
}

struct Term {
	double value_{};
	bool   is_percent_{}; // nothing but "10%", which means a part of what stands before it
};

class Parser {
public:
	explicit Parser(string_view text) : rest_{text} {}

	optional<double> run() {
		const double value{sum()};
		skip();
		if(is_bad_ || !rest_.empty() || !has_done_something_ || !isfinite(value))
			return {};
		return value;
	}

private:
	string_view rest_{};
	bool        is_bad_{};
	bool        has_done_something_{}; // a number alone is no sum
	int         depth_{};

	void skip() {
		while(rest_.starts_with(' '))
			rest_.remove_prefix(1);
	}

	bool take(string_view token) {
		skip();
		if(!rest_.starts_with(token))
			return false;
		rest_.remove_prefix(token.size());
		return true;
	}

	bool take_any(initializer_list<string_view> tokens) {
		return ranges::any_of(tokens, [this](string_view token) { return take(token); });
	}

	double fail() {
		is_bad_ = true;
		return 0.;
	}

	double sum() {
		double value{product().value_};
		while(!is_bad_) {
			const bool is_plus{take("+")};
			if(!is_plus && !take_any({"-", "−", "–"}))
				break;
			Term next{product()};
			if(next.is_percent_)
				next.value_ *= value; // 200 + 10% is 220
			value += is_plus ? next.value_ : -next.value_;
			has_done_something_ = true;
		}
		return value;
	}

	Term product() {
		Term left{signed_power()};
		while(!is_bad_) {
			if(take_any({"*", "×", "·", "x", "X"}))
				left = {.value_ = left.value_ * signed_power().value_};
			else if(take_any({"/", "÷"}))
				left = {.value_ = left.value_ / signed_power().value_};
			else if(!left.is_percent_ && take("%")) // with a number behind it: what is left of a division
				left = {.value_ = fmod(left.value_, signed_power().value_)};
			else if(skip(); rest_.starts_with('(') || rest_.starts_with("pi") || rest_.starts_with("π") || rest_.starts_with("sqrt") || rest_.starts_with("√"))
				left = {.value_ = left.value_ * signed_power().value_};
			else
				break;
			has_done_something_ = true;
		}
		return left;
	}

	// -2^2 is -4, as on paper.
	Term signed_power() {
		if(++depth_ > 64)
			return {.value_ = fail()};
		Term out{};
		if(take_any({"-", "−", "–"})) {
			out        = signed_power();
			out.value_ = -out.value_;
		} else if(take("+")) {
			out = signed_power();
		} else {
			out.value_ = atom();
			if(take("^")) {
				out.value_          = pow(out.value_, signed_power().value_);
				has_done_something_ = true;
			}
			if(is_percent_sign()) {
				take("%");
				out                 = {.value_ = out.value_ / 100., .is_percent_ = true};
				has_done_something_ = true;
			}
		}
		--depth_;
		return out;
	}

	// "10%" and "10% + 1", but not "10 % 3".
	bool is_percent_sign() {
		skip();
		if(!rest_.starts_with('%'))
			return false;
		const auto next{rest_.find_first_not_of(' ', 1)};
		return next == string_view::npos || !(is_digit(rest_[next]) || rest_[next] == '(' || rest_[next] == '.');
	}

	double atom() {
		if(is_bad_)
			return 0.;
		if(take("(")) {
			if(++depth_ > 64)
				return fail();
			const double value{sum()};
			--depth_;
			return take(")") ? value : fail();
		}
		if(take_any({"sqrt", "√"})) {
			has_done_something_ = true;
			if(++depth_ > 64)
				return fail();
			const double value{atom()};
			--depth_;
			return sqrt(value);
		}
		if(take_any({"pi", "π"}))
			return numbers::pi;
		return number();
	}

	double number() {
		skip();
		// "1,000" is a thousand and "1,5" is one and a half.
		string digits{};
		while(!rest_.empty() && (is_digit(rest_[0]) || rest_[0] == '.' || rest_[0] == ',')) {
			if(rest_[0] == ',') {
				const auto end{min(rest_.find_first_not_of("0123456789", 1), rest_.size())};
				if(end != 4)
					digits += '.';
			} else {
				digits += rest_[0];
			}
			rest_.remove_prefix(1);
		}
		// Our own answers may read "1e+20".
		if(rest_.size() > 2 && rest_[0] == 'e' && (rest_[1] == '+' || rest_[1] == '-') && is_digit(rest_[2])) {
			const auto end{min(rest_.find_first_not_of("0123456789", 2), rest_.size())};
			digits += rest_.substr(0, end);
			rest_.remove_prefix(end);
		}
		double value{};
		const auto [end, error]{from_chars(digits.data(), digits.data() + digits.size(), value)};
		return error == errc{} && end == digits.data() + digits.size() ? value : fail();
	}
};

}

namespace Calculator {

optional<double> evaluate(string_view text) {
	if(const auto at{text.rfind('=')}; at != string_view::npos)
		text.remove_prefix(at + 1);
	return Parser{text}.run();
}

string get_answer(string_view text) {
	const auto value{evaluate(text)};
	if(!value)
		return {};
	// Twelve digits hide what binary fractions get wrong: 0.1 + 0.2 is 0.3.
	const bool is_whole{abs(*value) < 1e15 && *value == round(*value)};
	string     out{is_whole ? format("{:.0f}", *value) : format("{:.12g}", *value)};
	return out == "-0" ? "0" : out;
}

bool is_sum(string_view text) {
	const auto at{text.find_first_not_of(' ')};
	if(at == string_view::npos)
		return false;
	text.remove_prefix(at);
	return is_digit(text[0]) || text[0] == '(' || text[0] == '.' || text[0] == '-' || text.starts_with("√") || text.starts_with("sqrt");
}

}
