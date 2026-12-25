#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <csignal>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "backend/sysinfo/processes.hpp"

using namespace std;
using namespace SysInfo;

static int failures{};

#define CHECK(x)                                             \
	do {                                                     \
		if(!(x)) {                                           \
			printf("line %d: %s\n", __LINE__, #x);           \
			++failures;                                      \
		}                                                    \
	} while(false)

int main() {
	// A name may hold brackets, spaces and numbers.
	const auto stat{parse_stat("42 (a) b (1 2) S 7 1 1 0 -1 4 1 0 0 0 30 12 0 0 20 0 1 0 9000 1 1 1")};
	CHECK(stat && stat->name_ == "a) b (1 2" && stat->parent_ == 7 && stat->ticks_ == 42 && stat->started_ == 9000);
	for(const char* broken : {"", "42", "42 (a", "42 (a)", "42 (a) S", "42 (a) S 1 2 3", ") ("})
		CHECK(!parse_stat(broken));

	CHECK(name_program("/usr/lib/firefox/firefox", "", "x") == "firefox");
	CHECK(name_program("/usr/bin/kitty (deleted)", "", "x") == "kitty");
	CHECK(name_program("", "", "dnsmasq") == "dnsmasq");
	CHECK(name_program("/home/me/claude/versions/2.1.358", "", "claude") == "claude");
	CHECK(name_program("/usr/bin/python3.13", string{"python\0-u\0/home/me/tool.py\0--all\0", 33}, "x") == "tool.py");
	CHECK(name_program("/usr/bin/python3", string{"python3\0-c\0print()\0", 19}, "x") == "python3");
	CHECK(name_program("/usr/bin/bash", string{"-bash\0", 6}, "x") == "bash");
	CHECK(name_program("/usr/bin/shotcut", "", "x") == "shotcut");
	CHECK(is_essential("Hyprland") && is_essential("bash") && is_essential("systemd-logind") && !is_essential("firefox"));

	// A child that uses the processor and 64 MB of its own.
	constexpr size_t k_size{64u << 20};
	const pid_t      child{fork()};
	if(child == 0) {
		auto* const memory{static_cast<volatile char*>(mmap(nullptr, k_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0))};
		for(size_t i{}; i < k_size; i += 4096)
			memory[i] = 1;
		for(;;)
			memory[0] = static_cast<char>(memory[0] + 1);
	}
	this_thread::sleep_for(200ms);
	ActivityReader reader{};
	const Activity before{reader.read()};
	CHECK(!before.cpu_ && before.memory_.total_ > k_size && before.memory_.used_ < before.memory_.total_);
	this_thread::sleep_for(600ms);
	const Activity after{reader.read()};
	CHECK(after.cpu_ && *after.cpu_ > 0.f && *after.cpu_ <= 100.f);
	bool is_found{};
	for(const Program& p : after.programs_)
		for(const Process& q : p.processes_)
			if(q.pid_ == child) {
				is_found = true;
				const float one_core{100.f / static_cast<float>(sysconf(_SC_NPROCESSORS_ONLN))};
				printf("child: %.2f %% of the computer (a core is %.2f), %.1f MB, %s\n", static_cast<double>(p.cpu_),
					static_cast<double>(one_core), static_cast<double>(p.memory_) / 1048576., p.name_.c_str());
				CHECK(p.cpu_ > one_core * .6f && p.cpu_ < one_core * 1.4f);
				CHECK(p.memory_ >= k_size && p.memory_ < k_size + (8u << 20));
				CHECK(p.can_quit_);
				// One whose number now belongs to another process is left alone.
				quit({.name_ = p.name_, .processes_ = {{.pid_ = child, .started_ = q.started_ + 1}}, .can_quit_ = true});
				this_thread::sleep_for(50ms);
				CHECK(waitpid(child, nullptr, WNOHANG) == 0);
				quit({.name_ = p.name_, .processes_ = {q}, .can_quit_ = false});
				this_thread::sleep_for(50ms);
				CHECK(waitpid(child, nullptr, WNOHANG) == 0);
				quit({.name_ = p.name_, .processes_ = {q}, .can_quit_ = true});
				int status{};
				waitpid(child, &status, 0);
				CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);
			}
	CHECK(is_found);
	if(!is_found)
		kill(child, SIGKILL);

	CHECK(Usage::format_bytes(0) == "0 MB");
	CHECK(Usage::format_bytes(412u << 20) == "412 MB");
	CHECK(Usage::format_bytes(1023u << 20) == "1.0 GB");
	CHECK(Usage::format_bytes(uint64_t{14848} << 20) == "14.5 GB");
	puts(failures == 0 ? "processes: ok" : "processes: failed");
	return failures == 0 ? 0 : 1;
}
