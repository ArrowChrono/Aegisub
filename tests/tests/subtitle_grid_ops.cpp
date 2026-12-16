#include <main.h>

#include "../../src/subtitle_grid_ops.h"

#include <memory>
#include <vector>

namespace {

struct grid_fixture {
	EntryList<AssDialogue> events;
	std::vector<std::unique_ptr<AssDialogue>> storage;

	AssDialogue *AddLine(int row, int start, int end) {
		storage.push_back(std::make_unique<AssDialogue>());
		auto *line = storage.back().get();
		line->Row = row;
		line->Start = start;
		line->End = end;
		events.push_back(*line);
		return line;
	}

	std::vector<AssDialogue *> Ordered() const {
		std::vector<AssDialogue *> ordered;
		for (auto& line : events)
			ordered.push_back(const_cast<AssDialogue *>(&line));
		return ordered;
	}
};

}

namespace ops = aegisub::subtitle_grid_ops;
using ops::FindJumpTarget;
using ops::JumpDirection;
using ops::JumpField;
using ops::JumpStatus;

TEST(subtitle_grid_ops, jump_bounds_follow_current_rows) {
	grid_fixture fixture;
	auto *a = fixture.AddLine(0, 0, 10);
	auto *b = fixture.AddLine(1, 0, 10);
	auto *c = fixture.AddLine(2, 0, 10);
	EXPECT_FALSE(ops::SelectionBounds({}));
	auto single = ops::SelectionBounds({b});
	ASSERT_TRUE(single);
	EXPECT_EQ(b, single->first);
	EXPECT_EQ(b, single->last);
	Selection selected{a, c};
	ASSERT_TRUE(ops::SwapSelection(selected));
	std::swap(a->Row, c->Row);
	auto bounds = ops::SelectionBounds(selected);
	ASSERT_TRUE(bounds);
	EXPECT_EQ(c, bounds->first);
	EXPECT_EQ(a, bounds->last);
	EXPECT_EQ((std::vector<AssDialogue *>{c, b, a}), fixture.Ordered());
}

TEST(subtitle_grid_ops, jump_skips_gaps_and_all_selected_keys_in_both_directions) {
	grid_fixture fixture;
	for (int i = 0; i < 11; ++i) {
		bool match = i <= 1 || i == 5 || i >= 9;
		auto *line = fixture.AddLine(i, i == 2 || i == 8 ? 1002 : 1001, 2000);
		char const *value = i % 2 ? "A" : "";
		line->Comment = match;
		line->Layer = match ? 3 : i % 2;
		line->Style = match ? "a" : value;
		line->Actor = match ? "A " : value;
		line->Effect = match ? " " : value;
		line->Text = match ? "a" : value;
	}
	auto rows = fixture.Ordered();
	rows[2]->Text = R"({\p1}m 0 0 l 1 1)";
	rows[8]->Text = R"({\b1})";
	rows[3]->Text = R"({\i1}A)";
	Selection selected{rows[3], rows[4], rows[6], rows[7]};
	for (auto field : {JumpField::Text, JumpField::Style, JumpField::Actor, JumpField::Effect,
					   JumpField::Layer, JumpField::SameStart, JumpField::Comment}) {
		SCOPED_TRACE(static_cast<int>(field));
		auto next = FindJumpTarget(fixture.events, selected, JumpDirection::Next, field);
		auto prev = FindJumpTarget(fixture.events, selected, JumpDirection::Previous, field);
		EXPECT_EQ(JumpStatus::Found, next.status);
		EXPECT_EQ(rows[9], next.target);
		EXPECT_EQ(JumpStatus::Found, prev.status);
		EXPECT_EQ(rows[1], prev.target);
	}
	EXPECT_EQ(rows, fixture.Ordered());
	EXPECT_EQ((Selection{rows[3], rows[4], rows[6], rows[7]}), selected);
}

TEST(subtitle_grid_ops, jump_checks_milliseconds_before_boundaries_and_never_wraps) {
	grid_fixture fixture;
	auto *a = fixture.AddLine(0, 1001, 2000);
	auto *b = fixture.AddLine(1, 1002, 2000);
	auto *c = fixture.AddLine(2, 1001, 2000);
	a->Comment = c->Comment = true;
	for (auto direction : {JumpDirection::Next, JumpDirection::Previous}) {
		bool forward = direction == JumpDirection::Next;
		auto *end = forward ? c : a;
		EXPECT_EQ(end, FindJumpTarget(fixture.events, {forward ? a : c}, direction, JumpField::SameStart).target);
		EXPECT_EQ(end, FindJumpTarget(fixture.events, {forward ? a : c}, direction, JumpField::Comment).target);
		Selection all{a, b, c};
		auto mixed = FindJumpTarget(fixture.events, all, direction, JumpField::SameStart);
		EXPECT_EQ(JumpStatus::MixedStarts, mixed.status);
		EXPECT_EQ(nullptr, mixed.target);
		for (auto const& selection : {Selection{}, Selection{end}, all}) {
			auto result = FindJumpTarget(fixture.events, selection, direction, JumpField::Comment);
			EXPECT_EQ(JumpStatus::NotFound, result.status);
			EXPECT_EQ(nullptr, result.target);
		}
	}
}

TEST(subtitle_grid_ops, jump_uses_event_order_over_long_repeated_run) {
	grid_fixture fixture;
	auto *first = fixture.AddLine(0, 5000, 6000);
	for (int i = 1; i <= 1000; ++i)
		fixture.AddLine(i, i, i + 1);
	auto *last = fixture.AddLine(1001, 0, 1);
	last->Style = "Other";
	EXPECT_EQ(last, FindJumpTarget(fixture.events, {first}, JumpDirection::Next, JumpField::Style).target);
}

TEST(subtitle_grid_ops, create_line_after_uses_previous_end_and_style) {
	AssDialogue current;
	current.End = 2500;
	current.Style = "Alt";

	auto created = aegisub::subtitle_grid_ops::CreateLineAfter(current, 700);

	ASSERT_TRUE(created);
	EXPECT_EQ(2500, static_cast<int>(created->Start));
	EXPECT_EQ(3200, static_cast<int>(created->End));
	EXPECT_EQ(current.Style.get(), created->Style.get());
}

TEST(subtitle_grid_ops, move_selection_up_swaps_with_previous_unselected_line) {
	grid_fixture fixture;
	auto *first = fixture.AddLine(0, 0, 100);
	auto *second = fixture.AddLine(1, 100, 200);
	auto *third = fixture.AddLine(2, 200, 300);

	Selection selection = {second};

	ASSERT_TRUE(aegisub::subtitle_grid_ops::MoveSelectionUp(fixture.events, selection));

	auto ordered = fixture.Ordered();
	ASSERT_EQ(3u, ordered.size());
	EXPECT_EQ(second, ordered[0]);
	EXPECT_EQ(first, ordered[1]);
	EXPECT_EQ(third, ordered[2]);
}

TEST(subtitle_grid_ops, move_selection_down_keeps_selected_block_contiguous) {
	grid_fixture fixture;
	auto *first = fixture.AddLine(0, 0, 100);
	auto *second = fixture.AddLine(1, 100, 200);
	auto *third = fixture.AddLine(2, 200, 300);
	auto *fourth = fixture.AddLine(3, 300, 400);

	Selection selection = {second, third};

	ASSERT_TRUE(aegisub::subtitle_grid_ops::MoveSelectionDown(fixture.events, selection));

	auto ordered = fixture.Ordered();
	ASSERT_EQ(4u, ordered.size());
	EXPECT_EQ(first, ordered[0]);
	EXPECT_EQ(fourth, ordered[1]);
	EXPECT_EQ(second, ordered[2]);
	EXPECT_EQ(third, ordered[3]);
}

TEST(subtitle_grid_ops, swap_selection_requires_exactly_two_lines) {
	grid_fixture fixture;
	auto *first = fixture.AddLine(0, 0, 100);
	auto *second = fixture.AddLine(1, 100, 200);
	auto *third = fixture.AddLine(2, 200, 300);

	EXPECT_FALSE(aegisub::subtitle_grid_ops::SwapSelection({first}));
	EXPECT_TRUE(aegisub::subtitle_grid_ops::SwapSelection({first, third}));

	auto ordered = fixture.Ordered();
	ASSERT_EQ(3u, ordered.size());
	EXPECT_EQ(third, ordered[0]);
	EXPECT_EQ(second, ordered[1]);
	EXPECT_EQ(first, ordered[2]);
}
