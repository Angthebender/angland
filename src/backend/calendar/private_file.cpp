#include "backend/calendar/private_file.hpp"

#include <array>
#include <cerrno>
#include <cstdlib>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace std;

namespace {

constexpr size_t k_max_file{size_t{1} << 20};

struct Descriptor {
	int fd_{-1};

	explicit Descriptor(int fd) :
		fd_{fd} {}

	Descriptor(const Descriptor&)            = delete;
	Descriptor& operator=(const Descriptor&) = delete;

	~Descriptor() {
		if(fd_ != -1)
			close(fd_);
	}
};

}

namespace PrivateFile {

expected<optional<string>, Error> read(const filesystem::path& path) {
	const Descriptor file{open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)};
	if(file.fd_ == -1) {
		if(errno == ENOENT)
			return nullopt;
		return unexpected(errno == ELOOP ? Error::Link : Error::Unreadable);
	}
	struct stat info{};
	if(fstat(file.fd_, &info) == -1 || !S_ISREG(info.st_mode) || info.st_size > static_cast<off_t>(k_max_file))
		return unexpected(Error::Unreadable);
	// Copied or made by hand: nobody else has any business with it.
	if((info.st_mode & 077) != 0)
		static_cast<void>(fchmod(file.fd_, 0600));
	string            text{};
	array<char, 4096> buffer{};
	for(ssize_t n; (n = ::read(file.fd_, buffer.data(), buffer.size())) != 0;) {
		if(n == -1 && errno == EINTR)
			continue;
		if(n == -1 || text.size() > k_max_file)
			return unexpected(Error::Unreadable);
		text.append(buffer.data(), static_cast<size_t>(n));
	}
	return text;
}

bool replace(const filesystem::path& path, string_view text) {
	error_code error{};
	filesystem::create_directories(path.parent_path(), error);
	if(error)
		return false;
	string           temp{path.string() + ".XXXXXX"};
	const Descriptor file{mkostemp(temp.data(), O_CLOEXEC)}; // 0600 from the start
	if(file.fd_ == -1)
		return false;
	bool is_good{true};
	while(is_good && !text.empty()) {
		if(const ssize_t n{::write(file.fd_, text.data(), text.size())}; n >= 0)
			text.remove_prefix(static_cast<size_t>(n));
		else
			is_good = errno == EINTR;
	}
	is_good = is_good && fsync(file.fd_) == 0 && rename(temp.c_str(), path.c_str()) == 0;
	if(!is_good)
		unlink(temp.c_str());
	return is_good;
}

}
