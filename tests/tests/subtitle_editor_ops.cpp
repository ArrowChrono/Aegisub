#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/subtitle_editor_ops.h"
#include "../../src/subtitle_grid_folding.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct subtitle_editor_fixture {
	EntryList<AssDialogue> events;
	std::vector<std::unique_ptr<AssDialogue>> storage;

	AssDialogue *AddLine(int start, int end, std::string text = "", std::string style = "Default") {
		storage.push_back(std::make_unique<AssDialogue>());
		auto *line = storage.back().get();
		line->Start = start;
		line->End = end;
		line->Text = std::move(text);
		line->Style = std::move(style);
		events.push_back(*line);
		return line;
	}
};

struct DeleteFixture {
	AssFile file;

	AssDialogue *AddLine(std::string text, int start, int end) {
		auto line = std::make_unique<AssDialogue>();
		line->Text = std::move(text);
		line->Start = start;
		line->End = end;
		file.Events.push_back(*line);
		return line.release();
	}

	[[nodiscard]] std::vector<AssDialogue *> Rows() {
		std::vector<AssDialogue *> rows;
		for (auto& line : file.Events)
			rows.push_back(&line);
		return rows;
	}

	[[nodiscard]] std::vector<std::string> Values(AssDialogue const& line, std::string const& key) const {
		std::vector<std::string> values;
		for (auto const& entry : file.GetExtradata(line.ExtradataIds.get())) {
			if (entry.key == key)
				values.push_back(entry.value);
		}
		return values;
	}
};
}

TEST(subtitle_editor_ops, create_line_at_video_time_copies_style_and_uses_default_duration) {
	AssDialogue active;
	active.Style = "Alt";

	auto created = aegisub::subtitle_editor_ops::CreateLineAtVideoTime(active, 2500, 700);

	ASSERT_TRUE(created);
	EXPECT_EQ(2500, static_cast<int>(created->Start));
	EXPECT_EQ(3200, static_cast<int>(created->End));
	EXPECT_EQ("Alt", created->Style.get());
}

TEST(subtitle_editor_ops, create_line_after_active_clamps_to_next_available_start) {
	subtitle_editor_fixture fixture;
	auto *previous = fixture.AddLine(0, 500);
	auto *active = fixture.AddLine(1000, 2000, "", "Main");
	auto *next = fixture.AddLine(2300, 2600);
	(void)previous;
	(void)next;

	auto created = aegisub::subtitle_editor_ops::CreateLineAfterActive(*active, fixture.events, 800);

	ASSERT_TRUE(created);
	EXPECT_EQ(2000, static_cast<int>(created->Start));
	EXPECT_EQ(2300, static_cast<int>(created->End));
	EXPECT_EQ("Main", created->Style.get());
}

TEST(subtitle_editor_ops, create_line_before_active_clamps_to_previous_available_end) {
	subtitle_editor_fixture fixture;
	auto *previous = fixture.AddLine(700, 1500);
	auto *active = fixture.AddLine(2000, 2600, "", "Alt");
	auto *later = fixture.AddLine(4000, 4500);
	(void)previous;
	(void)later;

	auto created = aegisub::subtitle_editor_ops::CreateLineBeforeActive(*active, fixture.events, 800);

	ASSERT_TRUE(created);
	EXPECT_EQ(1500, static_cast<int>(created->Start));
	EXPECT_EQ(2000, static_cast<int>(created->End));
	EXPECT_EQ("Alt", created->Style.get());
}

TEST(subtitle_editor_ops, select_matching_lines_preserves_event_order_and_first_match_as_active) {
	subtitle_editor_fixture fixture;
	auto *first = fixture.AddLine(0, 500, "hidden");
	auto *second = fixture.AddLine(500, 1000, "show one");
	auto *third = fixture.AddLine(1000, 1500, "show two");

	auto result = aegisub::subtitle_editor_ops::SelectMatchingLines(fixture.events, [](AssDialogue const& line) {
		return line.Text.get().find("show") != std::string::npos;
	});

	ASSERT_EQ(2u, result.ordered_lines.size());
	EXPECT_EQ(second, result.active_line);
	EXPECT_EQ(second, result.ordered_lines[0]);
	EXPECT_EQ(third, result.ordered_lines[1]);
	EXPECT_NE(first, result.active_line);
}

TEST(subtitle_editor_ops, delete_selected_lines_chooses_successor_of_contiguous_run) {
	DeleteFixture fixture;
	auto *before = fixture.AddLine("before", 0, 1000);
	auto *first = fixture.AddLine("remove first", 1000, 2000);
	auto *second = fixture.AddLine("remove second", 2000, 3000);
	auto *after = fixture.AddLine("after", 3000, 4000);

	auto result = aegisub::subtitle_editor_ops::DeleteSelectedLines(fixture.file.Events, {first, second});

	EXPECT_EQ(after, result.active_line);
	EXPECT_EQ((std::vector<AssDialogue *>{before, after}), fixture.Rows());
	ASSERT_EQ(2U, result.removed_lines.size());
	EXPECT_EQ(first, result.removed_lines[0].get());
	EXPECT_EQ(second, result.removed_lines[1].get());
	EXPECT_FALSE(first->is_linked());
	EXPECT_FALSE(second->is_linked());
	EXPECT_EQ("after", after->Text.get());
	EXPECT_EQ(3000, after->Start.GetMillisecond());
}

TEST(subtitle_editor_ops, delete_discontiguous_lines_uses_first_run_successor_not_last) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("remove at head", 0, 1000);
	auto *between = fixture.AddLine("keep between", 1000, 2000);
	auto *later = fixture.AddLine("remove later", 2000, 3000);
	auto *last = fixture.AddLine("keep last", 3000, 4000);

	auto result = aegisub::subtitle_editor_ops::DeleteSelectedLines(fixture.file.Events, {first, later});

	EXPECT_EQ(between, result.active_line);
	EXPECT_EQ((std::vector<AssDialogue *>{between, last}), fixture.Rows());
	ASSERT_EQ(2U, result.removed_lines.size());
	EXPECT_EQ(first, result.removed_lines[0].get());
	EXPECT_EQ(later, result.removed_lines[1].get());
	EXPECT_EQ("remove later", result.removed_lines[1]->Text.get());
}

TEST(subtitle_editor_ops, delete_trailing_lines_chooses_nearest_predecessor) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("keep first", 0, 1000);
	auto *previous = fixture.AddLine("keep nearest", 1000, 2000);
	auto *third = fixture.AddLine("remove third", 2000, 3000);
	auto *last = fixture.AddLine("remove last", 3000, 4000);

	auto result = aegisub::subtitle_editor_ops::DeleteSelectedLines(fixture.file.Events, {third, last});

	EXPECT_EQ(previous, result.active_line);
	EXPECT_EQ((std::vector<AssDialogue *>{first, previous}), fixture.Rows());
	ASSERT_EQ(2U, result.removed_lines.size());
	EXPECT_EQ(third, result.removed_lines[0].get());
	EXPECT_EQ(last, result.removed_lines[1].get());
}

TEST(subtitle_editor_ops, delete_all_lines_creates_one_default_event) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("first", 1200, 1900);
	auto *second = fixture.AddLine("second", 2500, 3800);
	first->Style = "Nondefault";
	first->Comment = true;

	auto result = aegisub::subtitle_editor_ops::DeleteSelectedLines(fixture.file.Events, {first, second});

	ASSERT_EQ(1U, fixture.file.Events.size());
	ASSERT_NE(nullptr, result.active_line);
	EXPECT_EQ(&fixture.file.Events.front(), result.active_line);
	EXPECT_NE(first, result.active_line);
	EXPECT_NE(second, result.active_line);
	EXPECT_EQ(0, result.active_line->Start.GetMillisecond());
	EXPECT_EQ(5000, result.active_line->End.GetMillisecond());
	EXPECT_EQ("Default", result.active_line->Style.get());
	EXPECT_TRUE(result.active_line->Text.get().empty());
	EXPECT_FALSE(result.active_line->Comment);
	ASSERT_EQ(2U, result.removed_lines.size());
	EXPECT_EQ(first, result.removed_lines[0].get());
	EXPECT_EQ(second, result.removed_lines[1].get());
}

TEST(subtitle_editor_ops, delete_no_matching_lines_is_nonmutating_even_for_empty_file) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("first", 0, 1000);
	auto *second = fixture.AddLine("second", 1000, 2000);
	AssDialogue unrelated;
	for (auto const& selected : {std::set<AssDialogue *>{}, std::set<AssDialogue *>{&unrelated}}) {
		auto result = aegisub::subtitle_editor_ops::DeleteSelectedLines(fixture.file.Events, selected);
		EXPECT_TRUE(result.removed_lines.empty());
		EXPECT_EQ(nullptr, result.active_line);
		EXPECT_EQ((std::vector<AssDialogue *>{first, second}), fixture.Rows());
	}
	AssFile empty;
	auto result = aegisub::subtitle_editor_ops::DeleteSelectedLines(empty.Events, {});
	EXPECT_TRUE(empty.Events.empty());
	EXPECT_TRUE(result.removed_lines.empty());
	EXPECT_EQ(nullptr, result.active_line);
}

TEST(subtitle_editor_ops, delete_retains_rows_through_commit_and_selection_callbacks) {
	DeleteFixture fixture;
	auto *old_active = fixture.AddLine("old selected text", 1234, 2345);
	std::vector<std::string> callbacks;
	auto observer = agi::signal::Connection(fixture.file.AddCommitListener([&](int type, AssDialogue const *) {
		EXPECT_EQ(AssFile::COMMIT_DIAG_ADDREM, type);
		EXPECT_EQ("old selected text", old_active->Text.get());
		EXPECT_EQ(1234, old_active->Start.GetMillisecond());
		EXPECT_FALSE(old_active->is_linked());
		EXPECT_NE(old_active, &fixture.file.Events.front());
		callbacks.emplace_back("commit");
	}));
	auto result = aegisub::subtitle_editor_ops::DeleteSelectedLines(fixture.file.Events, {old_active});
	EXPECT_TRUE(callbacks.empty()); // The helper does not own commit or history.
	ASSERT_EQ(1U, result.removed_lines.size());
	ASSERT_EQ(old_active, result.removed_lines.front().get());
	fixture.file.Commit("delete selected lines", AssFile::COMMIT_DIAG_ADDREM);

	std::function<void(AssDialogue *)> selection_changed = [&](AssDialogue *new_active) {
		EXPECT_EQ((std::vector<std::string>{"commit"}), callbacks);
		EXPECT_EQ("old selected text", old_active->Text.get());
		EXPECT_EQ(2345, old_active->End.GetMillisecond());
		EXPECT_EQ(&fixture.file.Events.front(), new_active);
		EXPECT_EQ(0, new_active->Row);
		callbacks.emplace_back("selection");
	};
	selection_changed(result.active_line);
	EXPECT_EQ((std::vector<std::string>{"commit", "selection"}), callbacks);
}

TEST(subtitle_editor_ops, duplicate_inserts_copies_after_each_selected_run_in_event_order) {
	DeleteFixture fixture;
	auto *a = fixture.AddLine("A", 0, 1000);
	auto *b = fixture.AddLine("B", 1000, 2000);
	auto *c = fixture.AddLine("C", 2000, 3000);
	auto *d = fixture.AddLine("D", 3000, 4000);
	auto *e = fixture.AddLine("E", 4000, 5000);
	auto *f = fixture.AddLine("F", 5000, 6000);
	int commits = 0;
	auto observer = agi::signal::Connection(fixture.file.AddCommitListener([&](int, AssDialogue const *) { ++commits; }));

	auto result = aegisub::subtitle_editor_ops::DuplicateLines(fixture.file, {e, c, b});

	ASSERT_EQ(3U, result.ordered_lines.size());
	auto const& copies = result.ordered_lines;
	EXPECT_EQ((std::vector<AssDialogue *>{a, b, c, copies[0], copies[1], d, e, copies[2], f}), fixture.Rows());
	EXPECT_EQ(copies[0], result.active_line);
	EXPECT_EQ("B", copies[0]->Text.get());
	EXPECT_EQ("C", copies[1]->Text.get());
	EXPECT_EQ("E", copies[2]->Text.get());
	std::set<int> ids;
	for (auto const& line : fixture.file.Events)
		EXPECT_TRUE(ids.insert(line.Id).second) << "duplicate line ID " << line.Id;
	EXPECT_EQ(9U, ids.size());
	EXPECT_EQ(0, commits);
}

TEST(subtitle_editor_ops, duplicate_preserves_exact_dialogue_fields_and_unrelated_extradata) {
	DeleteFixture fixture;
	auto *original = fixture.AddLine("{\\pos(12,34)}字幕\\N second line", 1234, 5678);
	original->Comment = true;
	original->Layer = 7;
	original->Margin = {11, 22, 33};
	original->Style = "Alt Style";
	original->Actor = "Speaker";
	original->Effect = "scroll up;20;30";
	auto first_id = fixture.file.AddExtradata("other", "one");
	auto second_id = fixture.file.AddExtradata("owner", "two");
	original->ExtradataIds = std::vector<uint32_t>{first_id, second_id};

	auto result = aegisub::subtitle_editor_ops::DuplicateLines(fixture.file, {original});

	ASSERT_EQ(1U, result.ordered_lines.size());
	auto *copy = result.ordered_lines.front();
	EXPECT_EQ((std::vector<AssDialogue *>{original, copy}), fixture.Rows());
	EXPECT_NE(original->Id, copy->Id);
	EXPECT_EQ(copy, result.active_line);
	for (auto const *line : {original, copy}) {
		EXPECT_TRUE(line->Comment);
		EXPECT_EQ(7, line->Layer);
		EXPECT_EQ((std::array<int, 3>{11, 22, 33}), line->Margin);
		EXPECT_EQ(1234, line->Start.GetMillisecond());
		EXPECT_EQ(5678, line->End.GetMillisecond());
		EXPECT_EQ("Alt Style", line->Style.get());
		EXPECT_EQ("Speaker", line->Actor.get());
		EXPECT_EQ("scroll up;20;30", line->Effect.get());
		EXPECT_EQ("{\\pos(12,34)}字幕\\N second line", line->Text.get());
		EXPECT_EQ((std::vector<uint32_t>{first_id, second_id}), line->ExtradataIds.get());
	}
}

TEST(subtitle_editor_ops, duplicate_complete_fold_groups_have_fresh_ids_and_original_collapsed_states) {
	DeleteFixture fixture;
	for (int row = 0; row < 8; ++row)
		fixture.AddLine("row " + std::to_string(row), row * 1000, (row + 1) * 1000);
	fixture.file.Commit("setup", AssFile::COMMIT_DIAG_ADDREM);
	auto rows = fixture.Rows();
	rows[0]->ExtradataIds = std::vector<uint32_t>{fixture.file.AddExtradata("other", "retained")};
	auto& folding = fixture.file.Folding();
	ASSERT_TRUE(folding.Create(fixture.file, 0, 2, true));
	ASSERT_TRUE(folding.Create(fixture.file, 5, 6, false));
	ASSERT_EQ(2U, folding.Groups().size());
	auto first_id = folding.Groups()[0].id;
	auto second_id = folding.Groups()[1].id;

	auto groups = aegisub::subtitle_editor_ops::CaptureCopiedFoldGroups(fixture.file, {rows[0], rows[1], rows[2], rows[5], rows[6]});
	ASSERT_EQ(2U, groups.size());
	EXPECT_EQ(0U, groups[0].start);
	EXPECT_EQ(2U, groups[0].end);
	EXPECT_TRUE(groups[0].collapsed);
	EXPECT_EQ(3U, groups[1].start);
	EXPECT_EQ(4U, groups[1].end);
	EXPECT_FALSE(groups[1].collapsed);

	auto result = aegisub::subtitle_editor_ops::DuplicateLines(fixture.file, {rows[0], rows[1], rows[2], rows[5], rows[6]});
	ASSERT_EQ(5U, result.ordered_lines.size());
	fixture.file.Commit("duplicate fold groups", AssFile::COMMIT_DIAG_ADDREM);

	auto const& duplicated = folding.Groups();
	ASSERT_EQ(4U, duplicated.size());
	EXPECT_EQ(first_id, duplicated[0].id);
	EXPECT_EQ(0, duplicated[0].start);
	EXPECT_EQ(2, duplicated[0].end);
	EXPECT_EQ(3, duplicated[1].start);
	EXPECT_EQ(5, duplicated[1].end);
	EXPECT_TRUE(duplicated[0].collapsed);
	EXPECT_TRUE(duplicated[1].collapsed);
	EXPECT_EQ(second_id, duplicated[2].id);
	EXPECT_EQ(8, duplicated[2].start);
	EXPECT_EQ(9, duplicated[2].end);
	EXPECT_EQ(10, duplicated[3].start);
	EXPECT_EQ(11, duplicated[3].end);
	EXPECT_FALSE(duplicated[2].collapsed);
	EXPECT_FALSE(duplicated[3].collapsed);
	EXPECT_EQ(4U, (std::set<uint64_t>{duplicated[0].id, duplicated[1].id, duplicated[2].id, duplicated[3].id}).size());
	EXPECT_EQ(std::vector<std::string>{"retained"}, fixture.Values(*result.ordered_lines[0], "other"));
	EXPECT_EQ(-1, folding.SourceToDisplay(result.ordered_lines[1]->Row));
	EXPECT_GE(folding.SourceToDisplay(result.ordered_lines[4]->Row), 0);
}

TEST(subtitle_editor_ops, duplicate_partial_fold_selection_strips_boundaries_but_keeps_other_data) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("first", 0, 1000);
	fixture.AddLine("middle", 1000, 2000);
	auto *last = fixture.AddLine("last", 2000, 3000);
	fixture.file.Commit("setup", AssFile::COMMIT_DIAG_ADDREM);
	first->ExtradataIds = std::vector<uint32_t>{fixture.file.AddExtradata("other", "retained")};
	ASSERT_TRUE(fixture.file.Folding().Create(fixture.file, 0, 2));
	EXPECT_TRUE(aegisub::subtitle_editor_ops::CaptureCopiedFoldGroups(fixture.file, {first, last}).empty());

	auto result = aegisub::subtitle_editor_ops::DuplicateLines(fixture.file, {first, last});

	ASSERT_EQ(2U, result.ordered_lines.size());
	EXPECT_TRUE(fixture.Values(*result.ordered_lines[0], "_aegi_folddata").empty());
	EXPECT_TRUE(fixture.Values(*result.ordered_lines[1], "_aegi_folddata").empty());
	EXPECT_EQ(std::vector<std::string>{"retained"}, fixture.Values(*result.ordered_lines[0], "other"));
	fixture.file.Commit("duplicate partial fold", AssFile::COMMIT_DIAG_ADDREM);
	ASSERT_EQ(1U, fixture.file.Folding().Groups().size());
}

TEST(subtitle_editor_ops, duplicate_no_matching_lines_does_not_mutate_or_call_timing_adjustment) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("first", 1234, 2345);
	auto *second = fixture.AddLine("second", 3456, 4567);
	first->ExtradataIds = std::vector<uint32_t>{fixture.file.AddExtradata("other", "retained")};
	AssDialogue unrelated;
	int callbacks = 0;
	auto adjust_timing = [&](AssDialogue&, AssDialogue&) { ++callbacks; };
	for (auto const& selected : {std::set<AssDialogue *>{}, std::set<AssDialogue *>{&unrelated}}) {
		auto result = aegisub::subtitle_editor_ops::DuplicateLines(fixture.file, selected, adjust_timing);
		EXPECT_TRUE(result.ordered_lines.empty());
		EXPECT_EQ(nullptr, result.active_line);
		EXPECT_EQ((std::vector<AssDialogue *>{first, second}), fixture.Rows());
		EXPECT_EQ(1234, first->Start.GetMillisecond());
		EXPECT_EQ(4567, second->End.GetMillisecond());
		EXPECT_EQ(std::vector<std::string>{"retained"}, fixture.Values(*first, "other"));
		EXPECT_EQ(1U, fixture.file.Extradata.size());
	}
	AssFile empty;
	auto result = aegisub::subtitle_editor_ops::DuplicateLines(empty, {}, adjust_timing);
	EXPECT_TRUE(empty.Events.empty());
	EXPECT_TRUE(result.ordered_lines.empty());
	EXPECT_EQ(nullptr, result.active_line);
	EXPECT_EQ(0, callbacks);
}

TEST(subtitle_editor_ops, duplicate_timing_callback_receives_inserted_copy_and_original_in_event_order) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("first", 1234, 2234);
	auto *middle = fixture.AddLine("middle", 3000, 4000);
	auto *last = fixture.AddLine("last", 5234, 6234);
	std::vector<AssDialogue *> visited_originals;
	std::vector<AssDialogue *> visited_copies;

	auto result = aegisub::subtitle_editor_ops::DuplicateLines(fixture.file, {last, first}, [&](AssDialogue& original, AssDialogue& copy) {
		EXPECT_TRUE(original.is_linked());
		EXPECT_TRUE(copy.is_linked());
		EXPECT_NE(original.Id, copy.Id);
		EXPECT_EQ(original.Start, copy.Start);
		EXPECT_EQ(original.End, copy.End);
		visited_originals.push_back(&original);
		visited_copies.push_back(&copy);
		original.End = original.Start.GetMillisecond() + 250;
		copy.Start = original.End;
	});

	ASSERT_EQ(2U, result.ordered_lines.size());
	EXPECT_EQ((std::vector<AssDialogue *>{first, last}), visited_originals);
	EXPECT_EQ(result.ordered_lines, visited_copies);
	ASSERT_EQ(2U, visited_copies.size());
	EXPECT_EQ((std::vector<AssDialogue *>{first, visited_copies[0], middle, last, visited_copies[1]}), fixture.Rows());
	EXPECT_EQ(1484, first->End.GetMillisecond());
	EXPECT_EQ(1484, visited_copies[0]->Start.GetMillisecond());
	EXPECT_EQ(2234, visited_copies[0]->End.GetMillisecond());
	EXPECT_EQ(5484, last->End.GetMillisecond());
	EXPECT_EQ(5484, visited_copies[1]->Start.GetMillisecond());
	EXPECT_EQ(6234, visited_copies[1]->End.GetMillisecond());
	EXPECT_EQ(3000, middle->Start.GetMillisecond());
	EXPECT_EQ(4000, middle->End.GetMillisecond());
}

TEST(subtitle_editor_ops, duplicate_propagates_callback_failure_with_inserted_copy_still_owned) {
	DeleteFixture fixture;
	auto *first = fixture.AddLine("first", 0, 1000);
	auto *second = fixture.AddLine("second", 1000, 2000);
	auto *after = fixture.AddLine("after", 2000, 3000);
	AssDialogue *inserted = nullptr;
	int callbacks = 0;

	EXPECT_THROW(static_cast<void>(aegisub::subtitle_editor_ops::DuplicateLines(fixture.file, {first, second}, [&](AssDialogue&, AssDialogue& copy) {
					 ++callbacks;
					 inserted = &copy;
					 throw std::runtime_error("timing adjustment failed");
				 })),
				 std::runtime_error);

	ASSERT_NE(nullptr, inserted);
	EXPECT_EQ(1, callbacks);
	EXPECT_EQ((std::vector<AssDialogue *>{first, second, inserted, after}), fixture.Rows());
	EXPECT_TRUE(inserted->is_linked());
	EXPECT_EQ("first", inserted->Text.get());
	EXPECT_EQ(1000, inserted->End.GetMillisecond());
}
