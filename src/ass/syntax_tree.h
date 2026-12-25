#pragma once

#include "tag_definition.h"
#include <memory>
#include <vector>

namespace aegisub::ass {
enum class BlockKind : std::uint8_t {
	Text,
	Override,
	Comment,
	Drawing,
	Error
};
// Borrow one editor block from a nonempty remainder. Braces are excluded.
// Without a drawing level, all visible content is returned as Text.
struct SourceBlock {
	BlockKind kind;
	std::string_view body;
};
[[nodiscard]] SourceBlock TakeSourceBlock(std::string_view& remaining, int *drawing_level = nullptr);

struct Block {
	BlockKind kind;
	TextSpan span;
	bool operator==(Block const&) const = default;
};
enum class LeafKind : std::uint8_t {
	Text,
	Comment,
	Punctuation,
	Name,
	Argument,
	Whitespace,
	Missing,
	Error
};
struct Leaf {
	LeafKind kind;
	TextSpan span;
	bool operator==(Leaf const&) const = default;
};
struct Tag {
	TextSpan span, name, argument;
	std::size_t block;
	std::optional<std::size_t> parent;
	Value value;
	std::vector<TextSpan> slots;
	bool editable = false;
	bool operator==(Tag const&) const = default;
};

enum class TextSyntax : std::uint8_t { Literal, Libass, VSFilter };

enum class LeafMode : std::uint8_t { Collect, Omit };

// All views and node indices belong to this immutable line snapshot.
class SyntaxTree {
	std::string source;
	std::vector<Block> blocks;
	std::vector<Tag> tags;
	std::vector<Leaf> leaves;
	std::vector<Issue> issues;
	class Parser;

	public:
	TextSyntax const text_syntax;
	LeafMode const leaf_mode;
	explicit SyntaxTree(std::string text, TextSyntax syntax = TextSyntax::Literal, LeafMode mode = LeafMode::Collect);
	[[nodiscard]] std::string const& Source() const { return source; }
	[[nodiscard]] std::string_view Slice(TextSpan span) const;
	// Zero-based scalar boundaries including EOF. Reject malformed prefixes and split scalars.
	[[nodiscard]] std::optional<size_t> Utf16Offset(size_t byte) const;
	[[nodiscard]] std::optional<size_t> ByteOffset(size_t utf16) const;
	[[nodiscard]] auto const& Blocks() const { return blocks; }
	[[nodiscard]] auto const& Tags() const { return tags; }
	// Only complete snapshots expose the lossless source partition.
	[[nodiscard]] std::vector<Leaf> const& Leaves() const;
	[[nodiscard]] auto const& Diagnostics() const { return issues; }
};
using Snapshot = std::shared_ptr<SyntaxTree const>;
Snapshot ParseDialogueText(std::string text, LeafMode mode = LeafMode::Collect);
}
