#include "syntax_tree.h"

#include "command_scan.h"

#include <libaegisub/ass/text.h>
#include <libaegisub/icu.h>
#include <libaegisub/util.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace aegisub::ass {
namespace {
enum class OffsetUnit : std::uint8_t { Byte, Utf16 };
std::optional<size_t> ConvertOffset(std::string_view text, size_t offset, OffsetUnit from) {
	size_t byte = 0;
	size_t utf16 = 0;
	auto const& position = from == OffsetUnit::Byte ? byte : utf16;
	while (position < offset && byte < text.size()) {
		auto const cp = agi::unicode::next(text, byte);
		if (cp < 0) {
			return {};
		}
		utf16 += U16_LENGTH(cp);
	}
	if (position != offset) {
		return {};
	}
	return from == OffsetUnit::Byte ? utf16 : byte;
}

std::string_view Trim(std::string_view text) {
	auto start = text.find_first_not_of(" \t");
	if (start == text.npos) return {};
	return text.substr(start, text.find_last_not_of(" \t") + 1 - start);
}

bool TransformPrefix(std::string_view raw) {
	auto text = Trim(raw);
	if (text.empty()) return false;
	double n = 0;
	auto end = text.data() + text.size();
	auto result = agi::util::try_parse(text.data(), end, n, std::chars_format::fixed);
	return result.ec == std::errc{} && result.ptr == end && std::isfinite(n);
}
}

SourceBlock TakeSourceBlock(std::string_view& remaining, int *drawing_level) {
	auto [open, close] = agi::ass::NextBraceBlock(remaining, 0, agi::ass::BraceMode::Source);
	if (open == 0 && close != std::string_view::npos) {
		auto body = remaining.substr(1, close - 1);
		remaining.remove_prefix(close + 1);
		if (!body.empty() && body.find('\\') == std::string_view::npos) {
			return {.kind = BlockKind::Comment, .body = body};
		}
		if (drawing_level != nullptr && body.find('p') != std::string_view::npos) {
			auto tags = body;
			while (!tags.empty()) {
				(void)TakeSourceTag(tags, *drawing_level);
			}
		}
		return {.kind = BlockKind::Override, .body = body};
	}
	// Preserve caret boundaries between unmatched openings in an unfinished tail.
	if (open == 0) {
		open = agi::ass::NextBraceBlock(remaining, 1, agi::ass::BraceMode::Source).open;
	}
	auto body = remaining.substr(0, open);
	remaining.remove_prefix(body.size());
	return {.kind = drawing_level != nullptr && *drawing_level != 0 ? BlockKind::Drawing : BlockKind::Text, .body = body};
}

class SyntaxTree::Parser {
	SyntaxTree& tree;
	std::string_view text;
	BlockKind mode = BlockKind::Text;

	[[nodiscard]] bool Escaped(size_t i) const {
		if (tree.text_syntax == TextSyntax::VSFilter) return false;
		if (tree.text_syntax == TextSyntax::Libass) {
			return agi::ass::LibassEscapesOpening(text, i);
		}
		return agi::ass::IsEscapedOpening(text, i);
	}
	void IssueAt(std::string_view code, TextSpan span, std::optional<TextSpan> related = {}) {
		tree.issues.push_back({.code = code, .span = span, .related = related});
	}
	void Emit(LeafKind kind, size_t start, size_t end) {
		if (tree.leaf_mode == LeafMode::Omit) return;
		if (end > start || kind == LeafKind::Missing) tree.leaves.push_back({.kind = kind, .span = {.start = start, .length = end - start}});
	}
	void Argument(size_t begin, size_t end) {
		if (tree.leaf_mode == LeafMode::Omit) return;
		for (size_t i = begin; i < end;) {
			auto start = i;
			if (text[i] == '(' || text[i] == ')' || text[i] == ',') {
				Emit(LeafKind::Punctuation, i, i + 1);
				++i;
				continue;
			}
			bool space = text[i] == ' ' || text[i] == '\t';
			do {
				++i;
			} while (i < end && text[i] != '(' && text[i] != ')' && text[i] != ',' && (text[i] == ' ' || text[i] == '\t') == space);
			Emit(space ? LeafKind::Whitespace : LeafKind::Argument, start, i);
		}
	}
	void Drawing(Tag const& tag) {
		auto raw = Trim(tree.Slice(tag.argument));
		int level = 0;
		if (raw.empty()) {
			mode = BlockKind::Text;
			return;
		}
		auto result = std::from_chars(raw.data(), raw.data() + raw.size(), level);
		if (result.ec == std::errc{} && result.ptr == raw.data() + raw.size() && level >= 0) {
			mode = level > 0 ? BlockKind::Drawing : BlockKind::Text;
			return;
		}
		if (auto recovered = agi::ass::DrawingLevel(raw)) {
			mode = *recovered > 0 ? BlockKind::Drawing : BlockKind::Text;
			IssueAt("noncanonical_drawing_mode", tag.argument);
		}
		else {
			mode = BlockKind::Error;
			IssueAt("unknown_drawing_mode", tag.argument);
		}
	}

		// Only a balanced transform's final argument can introduce a nested list.
		// A malformed function consumes its own tail so inner tags cannot leak out.
	void Commands(size_t begin, size_t end, std::optional<size_t> parent = {}, size_t depth = 0, bool read_only = false) {
		std::optional<TextSpan> inner_close;
		bool scope_diverged = false;
		size_t i = begin;
		while (i < end) {
			auto start = i;
			while (i < end && text[i] != '\\') ++i;
			Emit(LeafKind::Comment, start, i);
			if (i == end) break;
			start = i++;
			Emit(LeafKind::Punctuation, start, i);
			auto padding = CommandPadding(text.substr(i, end - i));
			if (padding != 0) {
				Emit(LeafKind::Whitespace, i, i + padding);
				IssueAt("command_padding", {.start = i, .length = padding});
				i += padding;
			}
			auto recognized = Recognize(text.substr(i, end - i));
			auto name = recognized.name;
			Tag tag{.span = {.start = start, .length = 0}, .name = {.start = i, .length = name.size()}, .argument = {.start = i + name.size(), .length = 0}, .block = tree.blocks.size() - 1, .parent = parent};
			Emit(LeafKind::Name, i, tag.argument.start);
			if (recognized.ambiguous) IssueAt("ambiguous_name", tag.name);
			if (name.empty()) IssueAt("missing_tag_name", tag.name);
			i = tag.argument.start;
			size_t slot = 0;
			std::optional<size_t> open, close;
			bool damaged = false;
			auto def = Lookup(name);
			auto syntax = name == "t" ? CommandScan::Syntax::Modifiers : CommandScan::Syntax::Parameters;
			if (def != nullptr && def->shape == Shape::String) {
				syntax = CommandScan::Syntax::Literal;
			}
			CommandScan scan(syntax);
			using Event = CommandScan::Event;
			for (; i < end; ++i) {
				auto event = scan.Read(text[i]);
				if (event == Event::Next) {
					break;
				}
				if (event == Event::Open) {
					if (scan.Depth() == 1) {
						if (close) {
							damaged = true;
							IssueAt("extra_argument_group", {.start = i, .length = 1});
						}
						open = i;
						slot = i + 1;
					}
					if (scan.Depth() + depth == 33) {
						damaged = true;
						IssueAt("depth_limit", {.start = i, .length = 1});
					}
				}
				else if (event == Event::UnexpectedClose) {
					damaged = true;
					IssueAt("unexpected_close_paren", {.start = i, .length = 1});
				}
				else if (event == Event::Close && scan.Depth() == 0 && !close) {
					close = i;
					tag.slots.push_back({.start = slot, .length = i - slot});
				}
				else if (event == Event::Separator && !close) {
					tag.slots.push_back({.start = slot, .length = i - slot});
					slot = i + 1;
				}
			}
			tag.span.length = i - start;
			tag.argument.length = i - tag.argument.start;
			if (scan.Depth() != 0) {
				damaged = true;
				IssueAt("missing_close_paren", {.start = i, .length = 0}, TextSpan{.start = *open, .length = 1});
			}
			if (parent && inner_close) {
				IssueAt("transform_scope_divergence", *inner_close, tag.span);
				inner_close.reset();
				scope_diverged = true;
			}
			if (parent) {
				// A first-close scanner can stop even inside an opaque font family.
				auto first_close = tree.Slice(tag.argument).find(')');
				if (first_close != std::string_view::npos) inner_close = TextSpan{.start = tag.argument.start + first_close, .length = 1};
			}
			tag.value = ParseValue(name, tree.Slice(tag.argument));
			if (tag.value.issue) {
				tag.value.issue->span.start += tag.argument.start;
				tree.issues.push_back(*tag.value.issue);
			}
			if (tag.value.number) tag.value.digits.start += tag.argument.start;
			tag.editable = def != nullptr && def->Writable() && !read_only && padding == 0 && !damaged && tag.value.status == ValueStatus::Valid && !(parent && (scope_diverged || tree.tags[*parent].parent));
			if (!parent && name == "p") Drawing(tag);
			auto index = tree.tags.size();
			tree.tags.push_back(std::move(tag));
			auto const& current = tree.tags[index];
			auto argument = current.argument;
			if (name == "t" && !damaged) {
				auto const& slots = current.slots;
				bool valid = open && close && !slots.empty() &&
							 Trim(text.substr(argument.start, *open - argument.start)).empty() && Trim(text.substr(*close + 1, i - *close - 1)).empty();
				size_t parameters = 0;
				bool empty_slot = false;
				for (size_t k = 0; valid && k + 1 < slots.size(); ++k) {
					auto parameter = tree.Slice(slots[k]);
					if (Trim(parameter).empty())
						empty_slot = true;
					else
						valid = ++parameters < TransformArguments::max_slots && TransformPrefix(parameter);
				}
				if (valid && Trim(tree.Slice(slots.back())).starts_with('\\')) {
					auto children = slots.back();
					Argument(argument.start, children.start);
					if (empty_slot) IssueAt("empty_transform_parameter", argument);
					Commands(children.start, children.End(), index, depth + 1, read_only || padding != 0 || empty_slot);
					Argument(children.End(), i);
					continue;
				}
				IssueAt("invalid_transform", argument);
				// The standard targets resume after the first close even when the
				// modifier list is rejected. Keep only that tail for target binding.
				if (parameters >= TransformArguments::max_slots) {
					auto const body = slots.back();
					auto const first_close = tree.Slice(body).find(')');
					if (first_close != std::string_view::npos && first_close + 1 < body.length) {
						auto const tail = body.start + first_close + 1;
						Argument(argument.start, tail);
						Commands(tail, body.End(), index, depth + 1, true);
						Argument(body.End(), i);
						continue;
					}
				}
			}
			Argument(argument.start, i);
			if (scan.Depth() != 0) {
				Emit(LeafKind::Missing, i, i);
			}
		}
	}
	// Keep the text leaf intact for literal renderers. Inline candidates share
	// source indices with override tags but never become editable overrides.
	void InlineTags(size_t start, size_t end) {
		auto block = text.substr(start, end - start);
		for (size_t pos = 0; (pos = block.find('<', pos)) != block.npos;) {
			auto close = block.substr(pos).starts_with("<!--") ? block.find('>', pos + 1) : block.find_first_of("<>", pos + 1);
			if (close == block.npos) break;
			if (block[close] == '<') {
				pos = close;
				continue;
			}
			TextSpan span{.start = start + pos, .length = close + 1 - pos};
			tree.tags.push_back({.span = span, .name = span, .argument = {.start = span.End(), .length = 0}, .block = tree.blocks.size() - 1});
			pos = close + 1;
		}
	}
	void BlockAt(size_t begin, size_t end) {
		auto body = text.substr(begin + 1, end - begin - 2);
		auto kind = body.empty() || body.find('\\') != body.npos ? BlockKind::Override : BlockKind::Comment;
		for (size_t i = begin + 1; i < end - 1; ++i) {
			if (text[i] == '{' && !Escaped(i)) {
				kind = BlockKind::Error;
				IssueAt("nested_open_brace", {.start = i, .length = 1}, TextSpan{.start = begin, .length = 1});
				break;
			}
		}
		tree.blocks.push_back({.kind = kind, .span = {.start = begin, .length = end - begin}});
		Emit(LeafKind::Punctuation, begin, begin + 1);
		if (kind == BlockKind::Override)
			Commands(begin + 1, end - 1);
		else
			Emit(kind == BlockKind::Error ? LeafKind::Error : LeafKind::Comment, begin + 1, end - 1);
		Emit(LeafKind::Punctuation, end - 1, end);
	}

	public:
	explicit Parser(SyntaxTree& tree) : tree(tree), text(tree.source) {}
	void Parse() {
		for (size_t i = 0; i < text.size();) {
			auto start = i;
			auto cp = agi::unicode::next(text, i);
			if (cp <= 0) IssueAt(cp == 0 ? "embedded_nul" : "invalid_utf8", {.start = start, .length = i - start});
		}
		auto last_close = tree.text_syntax == TextSyntax::VSFilter ? text.rfind('>') : 0;
		if (last_close == text.npos) last_close = 0;
		for (size_t i = 0; i < text.size();) {
			auto start = i;
			size_t close = std::string_view::npos;
			if (tree.text_syntax == TextSyntax::Literal) {
				auto block = agi::ass::NextBraceBlock(text, start, agi::ass::BraceMode::Source);
				i = std::min(block.open, text.size());
				close = block.close;
			}
			else {
				while (i < text.size() && (text[i] != '{' || Escaped(i))) {
					// A VSFilter HTML comment can hide an entire override block.
					if (i < last_close && text.substr(i).starts_with("<!--")) {
						auto end = text.find('>', i + 4);
						if (end != std::string_view::npos) {
							i = end + 1;
							continue;
						}
					}
					++i;
				}
				close = text.find('}', i + 1);
			}
			if (i > start) {
				tree.blocks.push_back({.kind = mode, .span = {.start = start, .length = i - start}});
				// VSFilter reads markup before choosing polygon or text output.
				if (mode != BlockKind::Error && tree.text_syntax == TextSyntax::VSFilter) {
					InlineTags(start, i);
				}
				Emit(mode == BlockKind::Error ? LeafKind::Error : LeafKind::Text, start, i);
			}
			if (i == text.size()) break;
			if (close == text.npos) {
				tree.blocks.push_back({.kind = BlockKind::Error, .span = {.start = i, .length = text.size() - i}});
				IssueAt("missing_close_brace", {.start = text.size(), .length = 0}, TextSpan{.start = i, .length = 1});
				Emit(LeafKind::Error, i, text.size());
				Emit(LeafKind::Missing, text.size(), text.size());
				break;
			}
			BlockAt(i, close + 1);
			i = close + 1;
		}
		std::ranges::stable_sort(tree.issues, [](auto const& a, auto const& b) { return a.span.start < b.span.start; });
	}
};

SyntaxTree::SyntaxTree(std::string text, TextSyntax syntax, LeafMode mode)
: source(std::move(text)), text_syntax(syntax), leaf_mode(mode) {
	Parser(*this).Parse();
}
std::vector<Leaf> const& SyntaxTree::Leaves() const {
	if (leaf_mode == LeafMode::Omit) throw std::logic_error("ASS leaves were not requested");
	return leaves;
}
std::string_view SyntaxTree::Slice(TextSpan span) const {
	if (span.start > source.size() || span.length > source.size() - span.start) throw std::out_of_range("ASS byte range");
	return std::string_view(source).substr(span.start, span.length);
}
std::optional<size_t> SyntaxTree::Utf16Offset(size_t byte) const {
	return ConvertOffset(source, byte, OffsetUnit::Byte);
}
std::optional<size_t> SyntaxTree::ByteOffset(size_t utf16) const {
	return ConvertOffset(source, utf16, OffsetUnit::Utf16);
}
Snapshot ParseDialogueText(std::string text, LeafMode mode) {
	return std::make_shared<SyntaxTree const>(std::move(text), TextSyntax::Literal, mode);
}
}
