#pragma once

#include <string_view>

namespace agi::ass {
enum class TextEscape : unsigned char { Unrecognized,
										HardBreak,
										SoftBreak,
										HardSpace };

/// Classify the code point after a backslash. Soft breaks depend on the consumer's wrap mode.
[[nodiscard]] constexpr TextEscape ClassifyTextEscape(int suffix) noexcept {
	switch (suffix) {
		case 'N': return TextEscape::HardBreak;
		case 'n': return TextEscape::SoftBreak;
		case 'h': return TextEscape::HardSpace;
		default: return TextEscape::Unrecognized;
	}
}

[[nodiscard]] constexpr bool IsLineBreak(TextEscape escape, int wrap_mode) noexcept {
	return escape == TextEscape::HardBreak || (escape == TextEscape::SoftBreak && wrap_mode == 2);
}

[[nodiscard]] constexpr bool IsWrapMode(int value) noexcept {
	return value >= 0 && value <= 3;
}

[[nodiscard]] constexpr int ResolveWrapMode(int value, int script_wrap) noexcept {
	return IsWrapMode(value) ? value : script_wrap;
}

// Raw editor ranges include every opening brace. Source blocks skip escaped openings.
enum class BraceMode : unsigned char { Raw,
									   Source,
									   Template };

template <class ReadByte>
[[nodiscard]] constexpr bool EscapedOpening(size_t position, ReadByte read) {
	auto end = position;
	while (position != 0 && read(position - 1) == '\\') {
		--position;
	}
	return (end - position) % 2 != 0;
}

[[nodiscard]] constexpr bool IsEscapedOpening(std::string_view text, size_t position) {
	return EscapedOpening(position, [text](size_t i) { return text[i]; });
}

// Libass consumes the backslash immediately before a brace, even after
// another backslash. VSFilter still opens a block at that position.
[[nodiscard]] constexpr bool LibassEscapesOpening(std::string_view text, size_t open) {
	return open != 0 && text[open - 1] == '\\';
}

struct BraceBlock {
	size_t open;
	size_t close;
};

// Matched Templater expressions are opaque, including braces inside Lua strings.
[[nodiscard]] inline size_t FindTemplateDelimiter(std::string_view text, size_t start, char delimiter) {
	for (auto i = start; i < text.size(); ++i) {
		if (text[i] == delimiter) {
			return i;
		}
		if (text[i] == '!') {
			auto close = text.find('!', i + 1);
			if (close != std::string_view::npos) {
				i = close;
			}
		}
	}
	return std::string_view::npos;
}

// An unfinished block has a valid opening and no closing byte. Consumers decide how to display it.
[[nodiscard]] inline BraceBlock NextBraceBlock(std::string_view text, size_t start, BraceMode mode) {
	if (mode == BraceMode::Template) {
		auto open = FindTemplateDelimiter(text, start, '{');
		return {.open = open, .close = open == std::string_view::npos ? open : FindTemplateDelimiter(text, open + 1, '}')};
	}
	auto open = text.find('{', start);
	while (open != std::string_view::npos && mode == BraceMode::Source && IsEscapedOpening(text, open)) {
		open = text.find('{', open + 1);
	}
	return {.open = open, .close = open == std::string_view::npos ? open : text.find('}', open + 1)};
}

[[nodiscard]] inline bool HasDisputedBraceBlock(std::string_view text) {
	if (text.find("\\{") == std::string_view::npos) {
		return false;
	}
	for (size_t offset = 0;;) {
		auto const [open, close] = NextBraceBlock(text, offset, BraceMode::Raw);
		if (close == std::string_view::npos) {
			return false;
		}
		if (LibassEscapesOpening(text, open)) {
			return true;
		}
		offset = close + 1;
	}
}
}
