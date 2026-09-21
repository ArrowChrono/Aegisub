#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/subtitle_editor_ops.h"

#include <functional>
#include <memory>
#include <set>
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
