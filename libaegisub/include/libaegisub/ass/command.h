#pragma once

#include <charconv>
#include <cstddef>
#include <optional>
#include <string_view>

namespace agi::ass {
// Only padding between the backslash and command name is skipped.
[[nodiscard]] constexpr std::size_t CommandPadding(std::string_view command) noexcept {
	std::size_t n = 0;
	while (n < command.size() && (command[n] == ' ' || command[n] == '\t')) {
		++n;
	}
	return n;
}

// Target readers skip empty arguments. A backslash consumes the remaining
// region as a modifier list, including any commas inside it.
[[nodiscard]] inline std::string_view TakeArgument(std::string_view& region) {
	while (!region.empty()) {
		auto end = region.find_first_of(",\\");
		bool separator = end != std::string_view::npos && region[end] == ',';
		auto arg = separator ? region.substr(0, end) : region;
		region.remove_prefix(separator ? end + 1 : region.size());
		auto first = arg.find_first_not_of(" \t");
		if (first != std::string_view::npos) {
			return arg.substr(first, arg.find_last_not_of(" \t") - first + 1);
		}
	}
	return {};
}

[[nodiscard]] inline std::string_view ScalarArgument(std::string_view suffix, std::string_view region) {
	auto first = TakeArgument(region);
	return first.empty() ? suffix : first;
}

// Preserve the full spelling for writeback. This read projection only
// handles a single complete argument list without nested commands.
[[nodiscard]] inline std::string_view ReadScalarArgument(std::string_view raw) {
	auto open = raw.find('(');
	if (open == std::string_view::npos || !raw.ends_with(')') || raw.find_first_of("()\\", open + 1) != raw.size() - 1) {
		return raw;
	}
	auto suffix = raw.substr(0, open);
	auto last = suffix.find_last_not_of(" \t");
	suffix = suffix.substr(0, last == std::string_view::npos ? 0 : last + 1);
	return ScalarArgument(suffix, raw.substr(open + 1, raw.size() - open - 2));
}

// A flat numeric list can override a leading value even when text follows
// the closing parenthesis. Return a view into the original spelling.
[[nodiscard]] inline std::optional<std::string_view> NumericListArgument(std::string_view raw) {
	auto const open = raw.find('(');
	auto const close = raw.find(')');
	if (open >= close || close == std::string_view::npos || raw.find_first_of("(\\", open + 1) != std::string_view::npos) {
		return {};
	}
	return ScalarArgument(raw.substr(0, open), raw.substr(open + 1, close - open - 1));
}

// All three renderers read the integer prefix and turn drawing off for
// negative levels. Keep unsupported values separate from an empty reset.
struct DrawingLevelValue {
	int authored;
	[[nodiscard]] constexpr int Effective() const { return authored > 0 ? authored : 0; }
};
[[nodiscard]] inline std::optional<DrawingLevelValue> ReadDrawingLevel(std::string_view raw) {
	auto value = NumericListArgument(raw).value_or(raw);
	value.remove_prefix(CommandPadding(value));
	if (value.empty()) {
		return DrawingLevelValue{.authored = 0};
	}
	if (value.front() == '+') {
		value.remove_prefix(1);
		if (value.starts_with('-')) {
			return {};
		}
	}
	int level = 0;
	auto result = std::from_chars(value.data(), value.data() + value.size(), level);
	if (result.ec != std::errc{}) {
		return {};
	}
	return DrawingLevelValue{.authored = level};
}

[[nodiscard]] inline std::optional<int> DrawingLevel(std::string_view raw) {
	if (auto level = ReadDrawingLevel(raw)) {
		return level->Effective();
	}
	return {};
}
}
