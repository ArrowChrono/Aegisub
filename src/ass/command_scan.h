#pragma once

#include <libaegisub/ass/command.h>
#include <string>
#include <vector>

namespace aegisub::ass {
using agi::ass::CommandPadding;
using agi::ass::ReadScalarArgument;
using agi::ass::ScalarArgument;
using agi::ass::TakeArgument;

// Source ranges balance parentheses. Target binding can consume a shorter
// range at the first close, even when that close belongs to a nested tag.
class CommandScan {
	public:
	enum class Syntax : unsigned char { Literal,
										Parameters,
										Modifiers };
	enum class Event : unsigned char { Text,
									   Next,
									   Open,
									   Close,
									   UnexpectedClose,
									   Separator };

	explicit CommandScan(Syntax syntax) : syntax(syntax) {}
	[[nodiscard]] std::size_t Depth() const noexcept { return depth; }

	[[nodiscard]] Event Read(char c) noexcept {
		if (c == '\\') {
			if (depth == 0) {
				return Event::Next;
			}
			if (depth == 1 && syntax == Syntax::Modifiers) {
				modifiers = true;
			}
		}
		if (syntax == Syntax::Literal) {
			return Event::Text;
		}
		if (c == '(') {
			++depth;
			return Event::Open;
		}
		if (c == ')') {
			if (depth == 0) {
				return Event::UnexpectedClose;
			}
			--depth;
			return Event::Close;
		}
		if (c == ',' && depth == 1 && !modifiers) {
			return Event::Separator;
		}
		return Event::Text;
	}

	private:
	Syntax syntax;
	std::size_t depth = 0;
	bool modifiers = false;
};

inline std::string_view TakeOverrideTag(std::string_view& remaining) {
	CommandScan scan(CommandScan::Syntax::Parameters);
	for (size_t i = 1; i < remaining.size(); ++i) {
		if (scan.Read(remaining[i]) == CommandScan::Event::Next) {
			auto tag = remaining.substr(0, i);
			remaining.remove_prefix(i);
			return tag;
		}
	}
	auto last = remaining;
	remaining = {};
	return last;
}

struct TagDefinition;
// The list starts at the opening parenthesis. Preserve empty slots and the modifier tail.
[[nodiscard]] std::vector<std::string> EditorArgumentList(std::string_view text);
// Keep mutable slots, including empty fade arguments, separate from timing roles.
[[nodiscard]] std::vector<std::string> EditorArguments(std::string_view command, TagDefinition const& def, std::string_view *suffix = nullptr);

// Update the editor drawing level from the original bytes before binding parameters.
[[nodiscard]] std::string_view TakeSourceTag(std::string_view& remaining, int& drawing_level);

enum class ArgumentBoundary : unsigned char { FirstClose, Balanced };

// Start immediately after the opening parenthesis. Missing closes leave
// the argument region open through the end of the block.
inline size_t FindArgumentClose(std::string_view body, size_t start, ArgumentBoundary boundary) {
	if (boundary == ArgumentBoundary::FirstClose) {
		return body.find(')', start);
	}
	CommandScan scan(CommandScan::Syntax::Parameters);
	for (size_t i = start; i < body.size(); ++i) {
		if (scan.Read(body[i]) == CommandScan::Event::UnexpectedClose) {
			return i;
		}
	}
	return std::string_view::npos;
}

/// By default a raw override tag ends where libass's ass_parse_tags stops
/// consuming: the backslash, any spaces after it, the name up to '(' / '\'
/// / end, then the parenthesized argument region through its terminator.
/// A '\' inside the region swallows everything through the next ')'
/// (memchr semantics), so "\t(\pos(1,2)\frz30)" scans as the \t tag with
/// args "\pos(1,2" followed by a separate top-level "\frz30)" -- the
/// trailing ')' is part of that name span because names only end at '(',
/// '\' or the end of the body.
struct RawTag {
	std::string_view bytes; // the consumed span, '\' included
	std::string_view name;  // the tag name as written, the '\' not included
	std::string_view args;  // inside the parens; empty when has_paren is false
	bool has_paren = false; // an argument region was opened

	[[nodiscard]] std::string_view Command() const { return bytes.substr(name.data() - bytes.data()); }
};

/// Scans one brace-free override-block body and visits every raw tag in
/// textual order; non-tag bytes are skipped. Does not recurse: for a tag
/// libass parses as a nested tag list (\t), re-invoke the scan on
/// raw.args. Depth capping stays with the caller -- 32 levels is the
/// established practice (perspective_ass_state.cpp, motion_track).
/// Static consumers can instead preserve source nesting with Balanced.
template <ArgumentBoundary boundary = ArgumentBoundary::FirstClose, typename Visitor>
void ScanRawTags(std::string_view body, Visitor&& visit) {
	size_t i = 0;
	while (i < body.size()) {
		if (body[i] != '\\') {
			++i;
			continue;
		}
		size_t const begin = i;
		++i; // consume the backslash
		i += CommandPadding(body.substr(i));
		size_t const name_start = i;
		while (i < body.size() && body[i] != '(' && body[i] != '\\')
			++i;
		if (i == name_start)
			continue; // no name: '\' before '(' / '\' / end-of-body
		RawTag tag;
		tag.name = body.substr(name_start, i - name_start);
		size_t end = i;
		if (i < body.size() && body[i] == '(') {
			tag.has_paren = true;
			size_t const close = FindArgumentClose(body, i + 1, boundary);
			tag.args = close == std::string_view::npos
				? body.substr(i + 1)
				: body.substr(i + 1, close - i - 1);
			end = close == std::string_view::npos ? body.size() : close + 1;
		}
		tag.bytes = body.substr(begin, end - begin);
		visit(tag);
		i = end;
	}
}

// Reject a following letter when matching a short name, e.g. a before alpha.
[[nodiscard]] bool NameIs(std::string_view name, std::string_view token);
// Borrow nonempty arguments. A backslash consumes the rest as one modifier list.
void VisitLibassArgs(std::string_view region, auto const& visit) {
	while (!region.empty()) {
		auto const part = TakeArgument(region);
		if (!part.empty()) visit(part);
	}
}
[[nodiscard]] std::vector<std::string_view> SplitLibassArgs(std::string_view region);
// Borrow the modifier list if it fits in the effective transform slots.
[[nodiscard]] std::string_view TransformBody(std::string_view region);

// Follow the standard targets' first-close boundary. A rejected list is
// reported intact so placement can protect a move hidden inside it.
bool ScanStandardTags(std::string_view body, auto const& visit, auto const& rejected, unsigned depth = 0) {
	if (depth >= 32) {
		return false;
	}
	bool complete = true;
	ScanRawTags(body, [&](RawTag const& tag) {
		if (tag.has_paren && tag.name.starts_with('t')) {
			auto const modifiers = TransformBody(tag.args);
			if (modifiers.empty()) {
				rejected(tag.args);
			}
			if (!ScanStandardTags(modifiers, visit, rejected, depth + 1)) {
				complete = false;
			}
		}
		else {
			visit(tag);
		}
	});
	return complete;
}

// Write protection includes commands in rejected transform lists.
[[nodiscard]] bool ContainsAuthoredMove(std::string_view modifiers);
// Target previews recover zero on failed floating-point conversion.
[[nodiscard]] double ArgToDouble(std::string_view value);
}
