#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/paste_over_policy.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace {
namespace policy = aegisub::paste_over_policy;

struct DialoguePair {
	AssDialogue destination;
	AssDialogue source;
	int destination_id = destination.Id;

	DialoguePair() {
		destination.Row = 5;
		destination.Comment = false;
		destination.Layer = 7;
		destination.Start = 1231;
		destination.End = 5671;
		destination.Style = "Old Style";
		destination.Actor = "Old Actor";
		destination.Margin = {11, 22, 33};
		destination.Effect = "Old Effect";
		destination.Text = "{\\i1}old";
		destination.ExtradataIds = std::vector<uint32_t>{1, 9};
		source.Row = 9;
		source.Comment = true;
		source.Layer = 42;
		source.Start = 1234;
		source.End = 5674;
		source.Style = "New Style";
		source.Actor = "New Actor";
		source.Margin = {44, 55, 66};
		source.Effect = "New Effect";
		source.Text = "{\\b1}新字幕\\Nline";
		source.ExtradataIds = std::vector<uint32_t>{4, 8};
	}
};

void ExpectDestination(DialoguePair const& pair, std::array<bool, 11> const& changed) {
	auto const& line = pair.destination;
	EXPECT_EQ(changed[0], line.Comment);
	EXPECT_EQ(changed[1] ? 42 : 7, line.Layer);
	EXPECT_EQ(changed[2] ? 1234 : 1231, line.Start.GetMillisecond());
	EXPECT_EQ(changed[3] ? 5674 : 5671, line.End.GetMillisecond());
	EXPECT_EQ(changed[4] ? "New Style" : "Old Style", line.Style.get());
	EXPECT_EQ(changed[5] ? "New Actor" : "Old Actor", line.Actor.get());
	EXPECT_EQ(changed[6] ? 44 : 11, line.Margin[0]);
	EXPECT_EQ(changed[7] ? 55 : 22, line.Margin[1]);
	EXPECT_EQ(changed[8] ? 66 : 33, line.Margin[2]);
	EXPECT_EQ(changed[9] ? "New Effect" : "Old Effect", line.Effect.get());
	EXPECT_EQ(changed[10] ? "{\\b1}新字幕\\Nline" : "{\\i1}old", line.Text.get());
	EXPECT_EQ(pair.destination_id, line.Id);
	EXPECT_EQ(5, line.Row);
	EXPECT_EQ((std::vector<uint32_t>{1, 9}), line.ExtradataIds.get());
}
}

TEST(paste_over_policy, normalize_inserts_missing_legacy_comment_field) {
	std::vector<bool> legacy = {true, false, true, false, true, false, true, false, true, false};

	auto fields = aegisub::paste_over_policy::NormalizeFields(legacy);

	ASSERT_EQ(aegisub::paste_over_policy::FieldCount, fields.size());
	EXPECT_FALSE(fields[aegisub::paste_over_policy::Comment]);
	EXPECT_TRUE(fields[aegisub::paste_over_policy::Layer]);
	EXPECT_FALSE(fields[aegisub::paste_over_policy::StartTime]);
	EXPECT_FALSE(fields[aegisub::paste_over_policy::Text]);
}

TEST(paste_over_policy, normalize_pads_short_vectors_and_trims_long_vectors) {
	auto short_fields = aegisub::paste_over_policy::NormalizeFields({true, true});
	auto long_fields = aegisub::paste_over_policy::NormalizeFields(std::vector<bool>(20, true));

	ASSERT_EQ(aegisub::paste_over_policy::FieldCount, short_fields.size());
	EXPECT_TRUE(short_fields[0]);
	EXPECT_TRUE(short_fields[1]);
	EXPECT_FALSE(short_fields.back());

	ASSERT_EQ(aegisub::paste_over_policy::FieldCount, long_fields.size());
	EXPECT_TRUE(long_fields.back());
}

TEST(paste_over_policy, all_preset_sets_every_field) {
	auto all = aegisub::paste_over_policy::BuildAllFields(true);
	auto none = aegisub::paste_over_policy::BuildAllFields(false);

	ASSERT_EQ(aegisub::paste_over_policy::FieldCount, all.size());
	ASSERT_EQ(aegisub::paste_over_policy::FieldCount, none.size());
	EXPECT_TRUE(std::all_of(all.begin(), all.end(), [](bool value) { return value; }));
	EXPECT_TRUE(std::none_of(none.begin(), none.end(), [](bool value) { return value; }));
}

TEST(paste_over_policy, times_preset_selects_start_and_end_only) {
	auto fields = aegisub::paste_over_policy::BuildTimesFields();

	ASSERT_EQ(aegisub::paste_over_policy::FieldCount, fields.size());
	for (std::size_t i = 0; i < fields.size(); ++i) {
		bool const expected = i == aegisub::paste_over_policy::StartTime
			|| i == aegisub::paste_over_policy::EndTime;
		EXPECT_EQ(expected, fields[i]) << i;
	}
}

TEST(paste_over_policy, text_preset_selects_text_only) {
	auto fields = aegisub::paste_over_policy::BuildTextFields();

	ASSERT_EQ(aegisub::paste_over_policy::FieldCount, fields.size());
	for (std::size_t i = 0; i < fields.size(); ++i)
		EXPECT_EQ(i == aegisub::paste_over_policy::Text, fields[i]) << i;
}

TEST(paste_over_policy, single_selection_uses_active_row_and_confirms_only_source_overflow) {
	struct Case {
		std::size_t source_count;
		std::vector<int> targets;
		bool confirmation;
	};
	for (auto const& test : {
			 Case{.source_count = 2, .targets = {3, 4}, .confirmation = false},
			 Case{.source_count = 3, .targets = {3, 4, 5}, .confirmation = false},
			 Case{.source_count = 4, .targets = {3, 4, 5}, .confirmation = true}}) {
		SCOPED_TRACE(test.source_count);
		auto plan = policy::BuildPlan(6, 3, {1}, test.source_count);
		EXPECT_EQ(test.targets, plan.targets);
		EXPECT_EQ(3U, plan.available_count);
		EXPECT_EQ(test.confirmation, plan.requires_confirmation);
	}
	auto head = policy::BuildPlan(6, 0, {4}, 2);
	EXPECT_EQ((std::vector<int>{0, 1}), head.targets);
	EXPECT_EQ(6U, head.available_count);
	EXPECT_FALSE(head.requires_confirmation);
}

TEST(paste_over_policy, single_selection_falls_back_when_active_row_is_unavailable) {
	for (int active : {-1, 8}) {
		SCOPED_TRACE(active);
		auto plan = policy::BuildPlan(8, active, {5}, 2);
		EXPECT_EQ((std::vector<int>{5, 6}), plan.targets);
		EXPECT_EQ(3U, plan.available_count);
		EXPECT_FALSE(plan.requires_confirmation);
	}
	auto tail = policy::BuildPlan(8, 7, {7}, 2);
	EXPECT_EQ(std::vector<int>{7}, tail.targets);
	EXPECT_EQ(1U, tail.available_count);
	EXPECT_TRUE(tail.requires_confirmation);
}

TEST(paste_over_policy, multiple_selection_maps_in_order_and_confirms_shortage_or_overflow) {
	struct Case {
		std::size_t source_count;
		std::vector<int> targets;
		bool confirmation;
	};
	for (auto const& test : {
			 Case{.source_count = 2, .targets = {0, 3}, .confirmation = true},
			 Case{.source_count = 3, .targets = {0, 3, 6}, .confirmation = false},
			 Case{.source_count = 4, .targets = {0, 3, 6}, .confirmation = true}}) {
		SCOPED_TRACE(test.source_count);
		auto plan = policy::BuildPlan(8, 2, {0, 3, 6}, test.source_count);
		EXPECT_EQ(test.targets, plan.targets);
		EXPECT_EQ(3U, plan.available_count);
		EXPECT_EQ(test.confirmation, plan.requires_confirmation);
	}
}

TEST(paste_over_policy, empty_document_selection_or_clipboard_has_no_targets_or_confirmation) {
	for (auto const& plan : {
			 policy::BuildPlan(0, -1, {}, 3),
			 policy::BuildPlan(8, 2, {}, 3),
			 policy::BuildPlan(8, 2, {2}, 0),
			 policy::BuildPlan(8, 2, {2, 6}, 0)}) {
		EXPECT_TRUE(plan.targets.empty());
		EXPECT_EQ(0U, plan.available_count);
		EXPECT_FALSE(plan.requires_confirmation);
	}
}

TEST(paste_over_policy, apply_fields_updates_each_selected_field_only_and_preserves_identity) {
	for (std::size_t index = 0; index < 11; ++index) {
		SCOPED_TRACE(index);
		DialoguePair pair;
		std::array<bool, 11> expected{};
		expected[index] = true;
		std::vector<bool> fields(expected.begin(), expected.end());

		EXPECT_TRUE(policy::ApplyFields(pair.destination, pair.source, fields));

		ExpectDestination(pair, expected);
		EXPECT_FALSE(policy::ApplyFields(pair.destination, pair.source, fields));
		ExpectDestination(pair, expected);
		EXPECT_EQ("{\\b1}新字幕\\Nline", pair.source.Text.get());
		EXPECT_EQ(1234, pair.source.Start.GetMillisecond());
		EXPECT_EQ(5674, pair.source.End.GetMillisecond());
		EXPECT_EQ(9, pair.source.Row);
		EXPECT_EQ((std::vector<uint32_t>{4, 8}), pair.source.ExtradataIds.get());
		if (index != 0) {
			DialoguePair legacy;
			std::vector<bool> legacy_fields(10, false);
			legacy_fields[index - 1] = true;
			EXPECT_TRUE(policy::ApplyFields(legacy.destination, legacy.source, legacy_fields));
			ExpectDestination(legacy, expected);
		}
	}
}

TEST(paste_over_policy, apply_fields_normalizes_legacy_short_and_oversized_masks) {
	DialoguePair legacy;
	EXPECT_TRUE(policy::ApplyFields(legacy.destination, legacy.source,
									{true, false, false, false, false, false, false, false, false, true}));
	ExpectDestination(legacy, {false, true, false, false, false, false, false, false, false, false, true});

	DialoguePair short_mask;
	EXPECT_TRUE(policy::ApplyFields(short_mask.destination, short_mask.source, {true, true}));
	ExpectDestination(short_mask, {true, true, false, false, false, false, false, false, false, false, false});

	DialoguePair oversized;
	EXPECT_TRUE(policy::ApplyFields(oversized.destination, oversized.source, std::vector<bool>(20, true)));
	ExpectDestination(oversized, {true, true, true, true, true, true, true, true, true, true, true});
}

TEST(paste_over_policy, apply_fields_reports_no_change_for_disabled_or_equal_values) {
	DialoguePair pair;
	for (auto const& fields : {std::vector<bool>{}, policy::BuildAllFields(false)}) {
		EXPECT_FALSE(policy::ApplyFields(pair.destination, pair.source, fields));
		ExpectDestination(pair, {});
	}
	AssDialogue equal_values(pair.destination);
	equal_values.Row = 99;
	equal_values.ExtradataIds = std::vector<uint32_t>{99};
	EXPECT_FALSE(policy::ApplyFields(pair.destination, equal_values, policy::BuildAllFields(true)));
	ExpectDestination(pair, {});
	EXPECT_FALSE(policy::ApplyFields(pair.destination, pair.destination, policy::BuildAllFields(true)));
	ExpectDestination(pair, {});
}
