#include "backend/calendar/accounts.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <format>
#include <optional>
#include <ranges>
#include <system_error>

#include <fcntl.h>
#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#include "backend/calendar/ics.hpp"
#include "config/config.hpp"
#include "utils/color.hpp"

using namespace std;

namespace {

using Accounts::Account;
using Accounts::FileError;
using Accounts::LinkError;

using Entries = vector<pair<string, glz::raw_json>>;

constexpr size_t                k_max_file{size_t{1} << 20};
constexpr size_t                k_max_link{2048};
constexpr string_view           k_list_key{"calendars"};
constexpr string_view           k_default_color{"#0A84FF"};
constexpr array<string_view, 5> k_keys{"id", "name", "link", "color", "enabled"};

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

/// @brief Reads the whole file; nullopt if there is none.
expected<optional<string>, FileError> read_file(const filesystem::path& path) {
	const Descriptor file{open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)};
	if(file.fd_ == -1) {
		if(errno == ENOENT)
			return nullopt;
		return unexpected(errno == ELOOP ? FileError::Link : FileError::Unreadable);
	}
	struct stat info{};
	if(fstat(file.fd_, &info) == -1 || !S_ISREG(info.st_mode) || info.st_size > static_cast<off_t>(k_max_file))
		return unexpected(FileError::Unreadable);
	// Copied or made by hand: nobody else has any business with it.
	if((info.st_mode & 077) != 0)
		static_cast<void>(fchmod(file.fd_, 0600));
	string            text{};
	array<char, 4096> buffer{};
	for(ssize_t n; (n = read(file.fd_, buffer.data(), buffer.size())) != 0;) {
		if(n == -1 && errno == EINTR)
			continue;
		if(n == -1 || text.size() > k_max_file)
			return unexpected(FileError::Unreadable);
		text.append(buffer.data(), static_cast<size_t>(n));
	}
	return text;
}

bool replace_file(const filesystem::path& path, string_view text) {
	string           temp{path.string() + ".XXXXXX"};
	const Descriptor file{mkostemp(temp.data(), O_CLOEXEC)}; // 0600 from the start
	if(file.fd_ == -1)
		return false;
	bool is_good{true};
	while(is_good && !text.empty()) {
		if(const ssize_t n{write(file.fd_, text.data(), text.size())}; n >= 0)
			text.remove_prefix(static_cast<size_t>(n));
		else
			is_good = errno == EINTR;
	}
	is_good = is_good && fsync(file.fd_) == 0 && rename(temp.c_str(), path.c_str()) == 0;
	if(!is_good)
		unlink(temp.c_str());
	return is_good;
}

/// @brief Reads the entries of an object; an unreadable error message could quote the link, so none is passed on.
template<typename T>
bool read_value(T& out, const string& text) {
	return !glz::read<glz::opts{.error_on_unknown_keys = false}>(out, text);
}

/// @brief A raw value keeps the whitespace around it, e.g. the newline before a closing brace.
string trim(string_view text) {
	const auto first{text.find_first_not_of(" \t\r\n")};
	return first == string_view::npos ? string{}
									  : string{text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1)};
}

optional<Account> read_account(const string& json) {
	Entries entries{};
	if(!read_value(entries, json))
		return nullopt;
	Account account{};
	for(const auto& [key, value] : entries) {
		bool is_good{true};
		if(key == "id")
			is_good = read_value(account.id_, value.str);
		else if(key == "name")
			is_good = read_value(account.name_, value.str);
		else if(key == "link")
			is_good = read_value(account.link_, value.str);
		else if(key == "color")
			is_good = read_value(account.color_, value.str);
		else if(key == "enabled")
			is_good = read_value(account.is_enabled_, value.str);
		else
			account.other_.emplace_back(key, trim(value.str));
		if(!is_good)
			return nullopt;
	}
	if(account.link_.empty())
		return nullopt;
	account.name_ = Ics::clean_line(account.name_, 100);
	if(account.color_.size() != 7 || !Color::parse(account.color_))
		account.color_ = k_default_color;
	return account;
}

string write_account(const Account& account) {
	Entries    entries{};
	const auto add{[&](string_view key, const auto& value) {
		string json{};
		if(!glz::write_json(value, json))
			entries.emplace_back(key, std::move(json));
	}};
	add("id", account.id_);
	add("name", account.name_);
	add("link", account.link_);
	add("color", account.color_);
	add("enabled", account.is_enabled_);
	for(const auto& [key, json] : account.other_)
		if(!ranges::contains(k_keys, key))
			entries.emplace_back(key, json);
	string out{};
	return glz::write_json(entries, out) ? string{} : out;
}

bool starts_with(string_view text, string_view prefix) {
	return text.size() >= prefix.size() && ranges::equal(text.substr(0, prefix.size()), prefix, {}, [](char c) {
		return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
	});
}

/// @brief Test hook: lets debug builds load from a server on this machine without a certificate.
bool is_test_link([[maybe_unused]] string_view link) {
#ifndef NDEBUG
	return getenv("ANGLAND_TEST_HTTP") &&
		(link.starts_with("http://127.0.0.1:") || link.starts_with("http://localhost:"));
#else
	return false;
#endif
}

}

namespace Accounts {

filesystem::path get_path() {
	return Config::get_path().parent_path() / k_file_name;
}

expected<vector<Account>, FileError> load() {
	const auto text{read_file(get_path())};
	if(!text)
		return unexpected(text.error());
	if(!*text || trim(**text).empty())
		return {};
	Entries               file{};
	vector<glz::raw_json> list{};
	if(!read_value(file, **text))
		return unexpected(FileError::Broken);
	if(const auto it{ranges::find(file, k_list_key, &pair<string, glz::raw_json>::first)};
		it != file.end() && !read_value(list, it->second.str))
		return unexpected(FileError::Broken);

	vector<Account> accounts{};
	for(const auto& json : list) {
		auto account{read_account(json.str)};
		if(!account)
			return unexpected(FileError::Broken); // leaving it out would lose it with the next save
		// Written by hand without an id, or copied with one that is taken.
		if(account->id_.empty() || account->id_.size() > 64 || ranges::contains(accounts, account->id_, &Account::id_))
			account->id_ = format("n{}", accounts.size());
		accounts.push_back(std::move(*account));
	}
	return accounts;
}

expected<void, FileError> save(span<const Account> accounts) {
	const auto path{get_path()};
	const auto text{read_file(path)};
	if(!text)
		return unexpected(text.error());
	Entries file{};
	if(*text && !trim(**text).empty() && !read_value(file, **text))
		return unexpected(FileError::Broken);
	for(auto& value : file | views::values)
		value.str = trim(value.str);

	vector<glz::raw_json> list{};
	for(const Account& account : accounts)
		list.emplace_back(write_account(account));
	string json{};
	if(glz::write_json(list, json))
		return unexpected(FileError::Unwritable);
	if(const auto it{ranges::find(file, k_list_key, &pair<string, glz::raw_json>::first)}; it != file.end())
		it->second = std::move(json);
	else
		file.emplace_back(k_list_key, std::move(json));

	string     out{};
	error_code error{};
	filesystem::create_directories(path.parent_path(), error);
	if(error || glz::write<glz::opts{.prettify = true}>(file, out) || !replace_file(path, out))
		return unexpected(FileError::Unwritable);
	return {};
}

expected<string, LinkError> normalize_link(string_view text) {
	const string link{trim(text)};
	if(link.empty())
		return unexpected(LinkError::Empty);
	if(is_test_link(link))
		return link;
	string_view rest{link};
	for(const string_view scheme : {"webcal://", "webcals://", "https://"}) {
		if(!starts_with(rest, scheme))
			continue;
		rest.remove_prefix(scheme.size());
		// A password in front of the host is normal for a calendar server of one's own.
		string       https{"https://"};
		const auto   host_end{rest.find_first_of("/?#")};
		const auto   at{rest.substr(0, host_end).rfind('@')};
		const string plain{https + string{at == string_view::npos ? rest : rest.substr(at + 1)}};
		const bool   is_clean{ranges::all_of(rest, [](char c) { return c > ' ' && c <= '~'; })};
		if(!is_clean || rest.size() > k_max_link || !Ics::is_safe_link(plain))
			return unexpected(LinkError::NotLink);
		return https += rest;
	}
	return unexpected(starts_with(rest, "http://") ? LinkError::NotSecure : LinkError::NotLink);
}

string make_id() {
	array<uint8_t, 8> bytes{};
	static_cast<void>(getrandom(bytes.data(), bytes.size(), 0));
	string id{};
	for(const uint8_t byte : bytes)
		id += format("{:02x}", byte);
	return id;
}

}
