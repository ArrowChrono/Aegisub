#include <gtest/gtest.h>
#include "../../src/ass/binder.h"
#include "ass_language_cases.h"
#include <algorithm>
#include <random>
#include <stdexcept>

using namespace aegisub::ass;
namespace {
void CheckLine(std::string const& text) {
	auto tree = ParseDialogueText(text);
	EXPECT_EQ(text, tree->Source());
	auto const compact = ParseDialogueText(text, LeafMode::Omit);
	EXPECT_EQ(tree->Source(), compact->Source());
	EXPECT_EQ(tree->Blocks(), compact->Blocks());
	EXPECT_EQ(tree->Tags(), compact->Tags());
	EXPECT_EQ(tree->Diagnostics(), compact->Diagnostics());
	std::string joined;
	for (auto const& leaf : tree->Leaves()) {
		ASSERT_EQ(joined.size(), leaf.span.start);
		EXPECT_EQ(leaf.kind == LeafKind::Missing, leaf.span.length == 0);
		joined += tree->Slice(leaf.span);
	}
	ASSERT_EQ(text, joined);
	size_t end = 0;
	for (auto const& block : tree->Blocks()) {
		EXPECT_EQ(end, block.span.start);
		end = block.span.End();
	}
	EXPECT_EQ(text.size(), end);
	size_t previous = 0;
	for (auto const& tag : tree->Tags()) {
		auto parent = tag.parent ? tree->Tags().at(*tag.parent).span : tree->Blocks().at(tag.block).span;
		EXPECT_GE(tag.span.start, previous);
		EXPECT_GE(tag.span.start, parent.start);
		EXPECT_LE(tag.span.End(), parent.End());
		EXPECT_EQ(tag.name.End(), tag.argument.start);
		EXPECT_EQ(tag.argument.End(), tag.span.End());
		previous = tag.span.start;
	}
	for (auto const& issue : tree->Diagnostics()) {
		EXPECT_LE(issue.span.End(), text.size());
		if (issue.related) EXPECT_LE(issue.related->End(), text.size());
	}
}
}

TEST(ass_syntax_tree, offsets_map_utf8_and_utf16_without_splitting_scalars) {
	auto tree = ParseDialogueText("甲😀e\u0301");
	EXPECT_EQ(0U, tree->Utf16Offset(0));
	EXPECT_EQ(1U, tree->Utf16Offset(3));
	EXPECT_EQ(3U, tree->Utf16Offset(7));
	EXPECT_EQ(8U, tree->ByteOffset(4));
	EXPECT_EQ(10U, tree->ByteOffset(5));
	EXPECT_FALSE(tree->Utf16Offset(1));
	EXPECT_FALSE(tree->ByteOffset(2));
	EXPECT_FALSE(tree->Utf16Offset(std::string::npos));
	EXPECT_FALSE(tree->ByteOffset(std::string::npos));
	auto damaged = ParseDialogueText("A\xF0\x9F");
	EXPECT_EQ(1U, damaged->Utf16Offset(1));
	EXPECT_FALSE(damaged->Utf16Offset(3));
	EXPECT_FALSE(damaged->ByteOffset(2));
}

TEST(ass_syntax_tree, exact_utf8_spans_and_isolated_damage) {
	auto tree = ParseDialogueText(ass_cases::E13);
	ASSERT_EQ(2u, tree->Tags().size());
	EXPECT_EQ((TextSpan{4, 6}), tree->Tags()[0].span);
	EXPECT_EQ((TextSpan{9, 1}), tree->Tags()[0].argument);
	EXPECT_TRUE(tree->Tags()[0].editable);
	EXPECT_EQ((TextSpan{15, 8}), tree->Tags()[1].span);
	EXPECT_FALSE(tree->Tags()[1].editable);
	ASSERT_EQ(2u, tree->Diagnostics().size());
	EXPECT_EQ((TextSpan{21, 2}), tree->Diagnostics()[0].span);
	EXPECT_EQ("trailing_characters", tree->Diagnostics()[0].code);
	EXPECT_EQ((TextSpan{34, 0}), tree->Diagnostics()[1].span);
	EXPECT_EQ("missing_close_brace", tree->Diagnostics()[1].code);
	EXPECT_EQ((TextSpan{27, 7}), tree->Blocks().back().span);
	EXPECT_EQ(BlockKind::Error, tree->Blocks().back().kind);
	auto complete = ParseDialogueText(tree->Source() + "}");
	ASSERT_EQ(3u, complete->Tags().size());
	EXPECT_EQ(2, complete->Tags().back().value.number);
	EXPECT_EQ(1u, complete->Diagnostics().size());
	EXPECT_EQ(2u, tree->Diagnostics().size());
	EXPECT_THROW((void)tree->Slice({1, std::string::npos}), std::out_of_range);
}

TEST(ass_syntax_tree, transform_boundaries_and_opaque_functions) {
	auto tree = ParseDialogueText(ass_cases::O12);
	ASSERT_EQ(3u, tree->Tags().size());
	EXPECT_EQ(0u, tree->Tags()[1].parent);
	EXPECT_EQ(0u, tree->Tags()[2].parent);
	ASSERT_EQ(1u, tree->Diagnostics().size());
	auto issue = tree->Diagnostics().front();
	EXPECT_EQ("transform_scope_divergence", issue.code);
	EXPECT_EQ(")", tree->Slice(issue.span));
	ASSERT_TRUE(issue.related);
	EXPECT_EQ(R"(\fscx200)", tree->Slice(*issue.related));
	auto other = ParseDialogueText(R"({\pos(,2)\vendor(\blur9)\t(2,\blur1\clip(1,2,3,4))\blur2})");
	ASSERT_EQ(6u, other->Tags().size());
	ASSERT_EQ(2u, other->Tags()[0].slots.size());
	EXPECT_EQ((TextSpan{6, 0}), other->Tags()[0].slots.front());
	EXPECT_EQ(2u, other->Tags()[3].parent);
	EXPECT_FALSE(other->Tags().back().parent);
	EXPECT_EQ(2, other->Tags().back().value.number);
	EXPECT_TRUE(other->Diagnostics().empty());
	auto compatible = ParseDialogueText(R"({\t(,\blur3)}{\blur4})");
	ASSERT_EQ(3u, compatible->Tags().size());
	EXPECT_FALSE(compatible->Diagnostics().empty());
	EXPECT_EQ(0u, compatible->Tags()[1].parent);
	EXPECT_FALSE(compatible->Tags()[1].editable);
	EXPECT_TRUE(compatible->Tags().back().editable);
	for (auto malformed : {R"({\t(\blur3})", R"({\t(1,2,3,4,\blur3)})", R"({\oops(\blur3})"}) {
		auto line = ParseDialogueText(std::string(malformed) + R"({\blur4})");
		ASSERT_FALSE(line->Diagnostics().empty());
		ASSERT_EQ(2u, line->Tags().size());
		EXPECT_TRUE(line->Tags().back().editable);
	}
}

TEST(ass_syntax_tree, commas_inside_transform_list_are_source_text) {
	auto line = ParseDialogueText(R"({\t(0,500,\fnA,B\bord3)}X)");
	ASSERT_EQ(3u, line->Tags().size());
	EXPECT_EQ(3u, line->Tags()[0].slots.size());
	EXPECT_EQ("A,B", line->Slice(line->Tags()[1].argument));
	EXPECT_EQ(0u, line->Tags()[2].parent);
}
TEST(ass_syntax_tree, depth_limit_recovers_at_next_tag) {
	for (int depth : {32, 33}) {
		std::string line = "{";
		for (int i = 0; i < depth; ++i) line += R"(\t()";
		line += R"(\blur1)" + std::string(depth, ')') + R"(\blur2})";
		auto tree = ParseDialogueText(line);
		CheckLine(line);
		ASSERT_FALSE(tree->Tags().empty());
		EXPECT_EQ(2, tree->Tags().back().value.number);
		EXPECT_FALSE(tree->Tags().back().parent);
		if (depth == 32) {
			EXPECT_TRUE(tree->Diagnostics().empty());
			EXPECT_EQ(34u, tree->Tags().size());
		}
		else {
			ASSERT_FALSE(tree->Diagnostics().empty());
			EXPECT_EQ("depth_limit", tree->Diagnostics()[0].code);
			for (auto const& tag : tree->Tags()) EXPECT_NE(1, tag.value.number);
		}
	}
}

TEST(ass_syntax_tree, extra_argument_group_is_diagnosed_at_its_opening) {
	auto tree = ParseDialogueText(R"({\fad(100,100)(foo,bar)\blur1}X)");
	ASSERT_EQ(2U, tree->Tags().size());
	ASSERT_EQ(1U, tree->Diagnostics().size());
	EXPECT_EQ("extra_argument_group", tree->Diagnostics().front().code);
	EXPECT_EQ((TextSpan{14, 1}), tree->Diagnostics().front().span);
	EXPECT_EQ(2U, tree->Tags().front().slots.size());
	EXPECT_TRUE(tree->Tags().back().editable);
}

TEST(ass_syntax_tree, parenthesized_drawing_levels_preserve_source_boundaries) {
	auto tree = ParseDialogueText(R"({\p0(1)}m{\p(,2,1)}n{\p2(0)}A)");
	ASSERT_EQ(6U, tree->Blocks().size());
	EXPECT_EQ(BlockKind::Drawing, tree->Blocks()[1].kind);
	EXPECT_EQ(BlockKind::Drawing, tree->Blocks()[3].kind);
	EXPECT_EQ(BlockKind::Text, tree->Blocks()[5].kind);
	EXPECT_EQ("(,2,1)", tree->Slice(tree->Tags()[1].argument));
}

TEST(ass_syntax_tree, cursor_escapes_and_dialect) {
	auto tree = ParseDialogueText(ass_cases::R09);
	ASSERT_EQ(4u, tree->Blocks().size());
	EXPECT_EQ(BlockKind::Drawing, tree->Blocks()[1].kind);
	EXPECT_EQ(BlockKind::Text, tree->Blocks().back().kind);
	auto negative = ParseDialogueText(R"({\p1\pbo0}m{\p-1}x{\p0}y)");
	ASSERT_EQ(6U, negative->Blocks().size());
	EXPECT_EQ(BlockKind::Drawing, negative->Blocks()[1].kind);
	EXPECT_EQ(BlockKind::Text, negative->Blocks()[3].kind);
	EXPECT_EQ(BlockKind::Text, negative->Blocks()[5].kind);
	ASSERT_EQ(1U, negative->Diagnostics().size());
	EXPECT_EQ("noncanonical_drawing_mode", negative->Diagnostics()[0].code);
	EXPECT_EQ("compatibility", negative->Diagnostics()[0].Category());
	auto unknown = ParseDialogueText(R"({\p1\pbo0}m{\p999999999999}x{\p0}y)");
	ASSERT_EQ(6u, unknown->Blocks().size());
	EXPECT_EQ(BlockKind::Drawing, unknown->Blocks()[1].kind);
	EXPECT_EQ(BlockKind::Error, unknown->Blocks()[3].kind);
	EXPECT_EQ(BlockKind::Text, unknown->Blocks()[5].kind);
	EXPECT_FALSE(unknown->Diagnostics().empty());
	auto braces = ParseDialogueText(R"(\{\blur3}\\{\blur1}{broken{\blur2}{\blur4})");
	ASSERT_EQ(2u, braces->Tags().size());
	EXPECT_EQ(1, braces->Tags()[0].value.number);
	EXPECT_EQ(4, braces->Tags()[1].value.number);
	for (auto line : {ass_cases::E14, ass_cases::E15, ass_cases::E16}) {
		auto dialect = ParseDialogueText(line);
		ASSERT_EQ(1u, dialect->Tags().size());
		EXPECT_FALSE(dialect->Tags()[0].editable);
		ASSERT_EQ(1u, dialect->Diagnostics().size());
		EXPECT_EQ("ambiguous_name", dialect->Diagnostics()[0].code);
	}
}

TEST(ass_syntax_tree, command_padding_is_lossless_and_does_not_authorize_nested_edits) {
	auto const *text = R"({\ t(0,1000,\blur3)\blur2}A)";
	CheckLine(text);
	auto tree = ParseDialogueText(text);
	ASSERT_EQ(3U, tree->Tags().size());
	EXPECT_EQ(0U, tree->Tags()[1].parent);
	EXPECT_FALSE(tree->Tags()[1].editable);
	EXPECT_TRUE(tree->Tags()[2].editable);
	ASSERT_EQ(1U, tree->Diagnostics().size());
	EXPECT_EQ("compatibility", tree->Diagnostics().front().Category());
	EXPECT_EQ(" ", tree->Slice(tree->Diagnostics().front().span));
}

TEST(ass_syntax_tree, complete_leaf_coverage) {
	for (auto line : {"", "{}{}", R"({ foo \blur 1 \K10\k20}A\N\h)", ass_cases::E07, ass_cases::E13, ass_cases::E14, ass_cases::E15, ass_cases::E16, ass_cases::O02, ass_cases::O12, ass_cases::R09, ass_cases::S08}) CheckLine(line);
	std::string bytes("a\0\xff"
					  "b",
					  4);
	CheckLine(bytes);
	auto tree = ParseDialogueText(bytes);
	ASSERT_EQ(2u, tree->Diagnostics().size());
	EXPECT_EQ("embedded_nul", tree->Diagnostics()[0].code);
	EXPECT_EQ((TextSpan{2, 1}), tree->Diagnostics()[1].span);
	CheckLine(R"({\t()" + std::string(100000, '('));
	std::mt19937 gen(0xA551);
	for (int i = 0; i < 400; ++i) {
		std::string line;
		constexpr std::string_view alphabet = "{}()\\,t0123\t \xff";
		for (int j = 0; j < i % 97; ++j) line += alphabet[gen() % alphabet.size()];
		CheckLine(line);
		if (HasFailure()) return;
	}
}

TEST(ass_syntax_tree, target_views_preserve_requested_leaf_coverage) {
	auto const *text = R"(<b>A</b>\\{\pos(1,2)\t(0,100,\clip(2,m 1 2 l 3 4))}B{\blur)";
	auto const full = ParseDialogueText(text);
	auto const compact = ParseDialogueText(text, LeafMode::Omit);
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto const expected = TargetView(full, target);
		auto const actual = TargetView(compact, target);
		EXPECT_EQ(expected->text_syntax, actual->text_syntax);
		EXPECT_EQ(expected->Blocks(), actual->Blocks());
		EXPECT_EQ(expected->Tags(), actual->Tags());
		EXPECT_EQ(expected->Diagnostics(), actual->Diagnostics());
		EXPECT_FALSE(expected->Leaves().empty());
		try {
			(void)actual->Leaves();
			FAIL() << "An omitted partition must not look like an empty one";
		}
		catch (std::logic_error const&) {
			EXPECT_EQ(LeafMode::Omit, actual->leaf_mode);
		}
	}
}

TEST(ass_syntax_tree, per_line_updates_match_full_reparse) {
	std::vector<Snapshot> rows{ParseDialogueText(ass_cases::E07), ParseDialogueText("")};
	auto first = rows.front();
	auto check = [&] {
		for (auto const& row : rows) {
			auto full = ParseDialogueText(row->Source());
			EXPECT_NE(row, full);
			EXPECT_EQ(row->Blocks(), full->Blocks());
			EXPECT_EQ(row->Tags(), full->Tags());
			EXPECT_EQ(row->Diagnostics(), full->Diagnostics());
			EXPECT_EQ(row->Leaves(), full->Leaves());
		}
	};
	for (char ch : std::string(ass_cases::O12)) {
		rows[1] = ParseDialogueText(rows[1]->Source() + ch);
		check();
	}
	auto correct = rows[1];
	auto damaged = correct->Source();
	damaged.erase(damaged.rfind(')'), 1);
	rows[1] = ParseDialogueText(damaged);
	ASSERT_FALSE(rows[1]->Diagnostics().empty());
	check();
	rows.push_back(ParseDialogueText(ass_cases::S08));
	std::swap(rows[0], rows[2]);
	check();
	rows.erase(rows.begin());
	check();
	auto previous = rows[0];
	rows[0] = correct;
	check();
	rows[0] = previous;
	check();
	EXPECT_EQ(first, rows[1]);
	EXPECT_EQ(ass_cases::O12, correct->Source());
}
