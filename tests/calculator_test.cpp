#include <array>
#include <print>
#include <string_view>

#include "app/calculator.hpp"

using namespace std;

int main() {
	struct Case {
		string_view text_{};
		string_view answer_{}; // empty: none
	};
	constexpr array k_cases{
		Case{"10+12", "22"}, Case{"12 + 2", "14"}, Case{"2+3*4", "14"}, Case{"(2+3)*4", "20"}, Case{"0.1+0.2", "0.3"}, Case{"10/4", "2.5"},
		Case{"10 ÷ 4", "2.5"}, Case{"3 × 4", "12"}, Case{"3x4", "12"}, Case{"2^10", "1024"}, Case{"2^3^2", "512"}, Case{"-2^2", "-4"},
		Case{"2*-3", "-6"}, Case{"5-8", "-3"}, Case{"5−8", "-3"}, Case{"1/3", "0.333333333333"}, Case{"10 % 3", "1"}, Case{"50%", "0.5"},
		Case{"200+10%", "220"}, Case{"200-10%", "180"}, Case{"200*10%", "20"}, Case{"1,000+1", "1001"}, Case{"1,5*2", "3"}, Case{"1,000,000/2", "500000"},
		Case{"sqrt(16)", "4"}, Case{"√16+1", "5"}, Case{"2(3+4)", "14"}, Case{"2pi", "6.28318530718"}, Case{"99999*99999", "9999800001"},
		Case{"10^20*2", "2e+20"}, Case{"2e+20/2", "1e+20"}, Case{"10+12 = 22*2", "44"}, Case{"1-1", "0"}, Case{"-1*0", "0"}, Case{".5+.5", "1"},
		// No answer: a number alone, unfinished, impossible, or no sum at all.
		Case{"", ""}, Case{"12", ""}, Case{"-5", ""}, Case{"10+12 = 22", ""}, Case{"10+", ""}, Case{"(1+2", ""}, Case{"1+2)", ""}, Case{"5/0", ""},
		Case{"0/0", ""}, Case{"sqrt(-1)", ""}, Case{"1..2+1", ""}, Case{"firefox", ""}, Case{"7zip", ""}, Case{"=", ""}, Case{"+", ""}, Case{"2 3", ""},
		Case{"10%0", ""}, Case{"xterm", ""},
	};
	int failures{};
	for(const Case& c : k_cases)
		if(const string answer{Calculator::get_answer(c.text_)}; answer != c.answer_) {
			++failures;
			println(stderr, "\"{}\" gives \"{}\", not \"{}\"", c.text_, answer, c.answer_);
		}
	for(const char open : {'(', '-'})
		if(!Calculator::get_answer(string(5000, open)).empty())
			++failures;
	if(!Calculator::is_sum(" 10+") || Calculator::is_sum("fire") || Calculator::is_sum(" "))
		++failures;
	return failures;
}
