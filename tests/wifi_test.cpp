#include <cstdio>
#include <string_view>

#include "backend/wifi/wifi.hpp"

using namespace std;

namespace {

int failures{};

void expect(string_view user, string_view domain) {
	if(const string_view got{Wifi::get_login_domain(user)}; got != domain) {
		printf("%.*s gives \"%.*s\", not \"%.*s\"\n", static_cast<int>(user.size()), user.data(), static_cast<int>(got.size()), got.data(),
			static_cast<int>(domain.size()), domain.data());
		++failures;
	}
}

}

int main() {
	expect("first.last99@login.college.edu", "college.edu");
	expect("me@stanford.edu", "stanford.edu");
	expect("me@cs.ox.ac.uk", "ox.ac.uk");
	expect("me@york.ac.uk", "york.ac.uk"); // never all of ac.uk
	expect("me@unsw.edu.au", "unsw.edu.au");
	expect("CAMPUS\\me", "");
	expect("me", "");
	expect("me@", "");
	expect("me@localhost", "");
	expect("me@evil.com;x.edu", "");
	expect("a@b@login.college.edu", "college.edu");
	printf(failures ? "wifi: %d failed\n" : "wifi: ok\n", failures);
	return failures != 0;
}
