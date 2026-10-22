#include "autosave_recovery.h"

#include <libaegisub/fs.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace aegisub::autosave_recovery {
namespace {

char FoldAscii(char value) {
	return value >= 'A' && value <= 'Z' ? static_cast<char>(value + ('a' - 'A')) : value;
}

bool MatchesSuffix(std::string_view filename, std::string_view suffix) {
	if (filename.size() < suffix.size()) return false;
	filename.remove_prefix(filename.size() - suffix.size());
	return std::ranges::equal(filename, suffix,
							  [](char left, char right) { return FoldAscii(left) == FoldAscii(right); });
}

std::optional<std::time_t> ParseTimestamp(std::string_view value) {
	if (value.size() != 19) return {};
	std::array<int, 6> fields{};
	constexpr std::array widths = {4, 2, 2, 2, 2, 2};
	std::size_t offset = 0;
	for (std::size_t index = 0; index < fields.size(); ++index) {
		for (int digit = 0; digit < widths[index]; ++digit) {
			char character = value[offset++];
			if (character < '0' || character > '9') return {};
			fields[index] = fields[index] * 10 + character - '0';
		}
		if (index + 1 < fields.size() && value[offset++] != '-') return {};
	}
	std::chrono::year_month_day date{std::chrono::year(fields[0]),
									 std::chrono::month(static_cast<unsigned>(fields[1])), std::chrono::day(static_cast<unsigned>(fields[2]))};
	if (!date.ok() || fields[3] > 23 || fields[4] > 59 || fields[5] > 59) return {};
	std::tm local{};
	local.tm_year = fields[0] - 1900;
	local.tm_mon = fields[1] - 1;
	local.tm_mday = fields[2];
	local.tm_hour = fields[3];
	local.tm_min = fields[4];
	local.tm_sec = fields[5];
	local.tm_isdst = -1;
	auto time = std::mktime(&local);
	if (time == static_cast<std::time_t>(-1) || local.tm_year != fields[0] - 1900 || local.tm_mon != fields[1] - 1 ||
		local.tm_mday != fields[2] || local.tm_hour != fields[3] || local.tm_min != fields[4] || local.tm_sec != fields[5])
		return {};
	return time;
}

}

std::vector<File> Discover(std::span<Directory const> sources) {
	std::map<std::string, std::vector<Version>> groups;
	std::set<std::pair<agi::fs::path, Kind>> seen;
	for (auto const& source : sources) {
		if (source.path.empty() || source.suffix.empty())
			throw std::invalid_argument("Recovery discovery requires a directory and suffix");
		switch (source.kind) {
			case Kind::Autosave:
			case Kind::OriginalBackup:
			case Kind::Recovered: break;
			default: throw std::invalid_argument("Unknown recovery source kind");
		}
		auto directory = std::filesystem::absolute(source.path).lexically_normal();
		if (!std::filesystem::exists(directory)) continue;
		for (auto const& entry : std::filesystem::directory_iterator(directory)) {
			if (!entry.is_regular_file()) continue;
			auto filename = agi::fs::PathToString(entry.path().filename());
			if (!MatchesSuffix(filename, source.suffix)) continue;
			auto path = entry.path().lexically_normal();
			if (!seen.emplace(path, source.kind).second) continue;
			std::string name = filename.substr(0, filename.size() - source.suffix.size());
			std::optional<std::time_t> timestamp;
			auto separator = name.rfind('.');
			if (separator != std::string::npos && separator > 0) {
				timestamp = ParseTimestamp(std::string_view(name).substr(separator + 1));
				if (timestamp) name.resize(separator);
			}
			auto time = timestamp ? *timestamp : agi::fs::ModifiedTime(path);
			groups[name].push_back({.path = std::move(path), .time = time, .kind = source.kind});
		}
	}
	std::vector<File> result;
	result.reserve(groups.size());
	for (auto& [name, versions] : groups) {
		std::ranges::sort(versions, [](Version const& left, Version const& right) {
			if (left.time != right.time) return left.time > right.time;
			return std::tie(left.path, left.kind) < std::tie(right.path, right.kind);
		});
		result.push_back({.name = name, .versions = std::move(versions)});
	}
	std::ranges::sort(result, [](File const& left, File const& right) {
		if (left.versions.front().time != right.versions.front().time)
			return left.versions.front().time > right.versions.front().time;
		return left.name < right.name;
	});
	return result;
}

}
