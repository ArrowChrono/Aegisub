#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/selection_controller.h"

#include <string>
#include <vector>

namespace {
class selection_controller_test : public ::testing::Test {
	protected:
	AssFile file;
	SelectionController controller{&file};
	std::vector<AssDialogue *> lines;

	void SetUp() override {
		for (int i = 0; i < 3; ++i) {
			auto *line = new AssDialogue;
			line->Text = "line " + std::to_string(i);
			file.Events.push_back(*line);
			lines.push_back(line);
		}
		file.Commit("initial lines", AssFile::COMMIT_DIAG_ADDREM);
	}
};
} // namespace

TEST_F(selection_controller_test, set_selection_and_active_after_deleting_active_line_uses_cached_id) {
	controller.SetSelectionAndActive({lines[0]}, lines[0]);
	controller.SetSelectionAndActive({lines[1]}, lines[1]);

	int selection_events = 0;
	AssDialogue *announced_active = nullptr;
	int active_events = 0;
	agi::signal::Connection sel_conn = controller.AddSelectionListener([&] { ++selection_events; });
	agi::signal::Connection active_conn = controller.AddActiveLineListener([&](AssDialogue *line) {
		++active_events;
		announced_active = line;
	});

	file.Events.erase(file.iterator_to(*lines[1]));
	delete lines[1];
	lines[1] = nullptr;
	file.Commit("delete active line", AssFile::COMMIT_DIAG_ADDREM);

	controller.SetSelectionAndActive({lines[2]}, lines[2]);

	EXPECT_EQ(1, selection_events);
	EXPECT_EQ(1, active_events);
	EXPECT_EQ(lines[2], announced_active);
	EXPECT_EQ(lines[2], controller.GetActiveLine());
	EXPECT_EQ(Selection{lines[2]}, controller.GetSelectedSet());
	EXPECT_EQ(lines[2]->Row, file.Properties.active_row);
	ASSERT_TRUE(controller.CanNavigateSelectionBack());
	EXPECT_TRUE(controller.NavigateSelectionBack());
	EXPECT_EQ(lines[0], controller.GetActiveLine());
}

TEST_F(selection_controller_test, set_active_line_and_prepare_after_deleting_active_line_do_not_dereference_old_line) {
	controller.SetSelectionAndActive({lines[0]}, lines[0]);
	controller.SetSelectionAndActive({lines[1]}, lines[1]);

	file.Events.erase(file.iterator_to(*lines[1]));
	delete lines[1];
	lines[1] = nullptr;
	file.Commit("delete line 1", AssFile::COMMIT_DIAG_ADDREM);

	controller.SetActiveLine(lines[2]);
	EXPECT_EQ(lines[2], controller.GetActiveLine());
	EXPECT_EQ(lines[2]->Row, file.Properties.active_row);

	file.Events.erase(file.iterator_to(*lines[2]));
	delete lines[2];
	lines[2] = nullptr;
	file.Commit("delete line 2", AssFile::COMMIT_DIAG_ADDREM);

	auto prepared = controller.PrepareSelectionAndActive({lines[0]}, lines[0]);
	EXPECT_TRUE(prepared.active_changed);
	controller.InstallSelection(prepared);
	controller.PublishSelection(prepared);

	EXPECT_EQ(lines[0], controller.GetActiveLine());
	EXPECT_EQ(Selection{lines[0]}, controller.GetSelectedSet());
	EXPECT_FALSE(controller.CanNavigateSelectionBack());
}

TEST_F(selection_controller_test, replacing_active_line_with_same_id_announces_change_without_polluting_history) {
	controller.SetSelectionAndActive({lines[0]}, lines[0]);
	controller.SetSelectionAndActive({lines[1]}, lines[1]);

	auto *replacement = new AssDialogue;
	replacement->Id = lines[1]->Id;
	replacement->Text = "replaced line 1";
	auto pos = file.iterator_to(*lines[1]);
	file.Events.insert(pos, *replacement);
	file.Events.erase(pos);
	delete lines[1];
	lines[1] = replacement;
	file.Commit("replace line 1", AssFile::COMMIT_DIAG_ADDREM);

	int active_events = 0;
	AssDialogue *announced_active = nullptr;
	agi::signal::Connection active_conn = controller.AddActiveLineListener([&](AssDialogue *line) {
		++active_events;
		announced_active = line;
	});

	controller.SetSelectionAndActive({replacement}, replacement);

	EXPECT_EQ(1, active_events);
	EXPECT_EQ(replacement, announced_active);
	EXPECT_EQ(replacement, controller.GetActiveLine());
	ASSERT_TRUE(controller.CanNavigateSelectionBack());
	EXPECT_TRUE(controller.NavigateSelectionBack());
	EXPECT_EQ(lines[0], controller.GetActiveLine());
}

TEST_F(selection_controller_test, clearing_selection_after_deleting_last_line_sets_null_active_line) {
	controller.SetSelectionAndActive({lines[0]}, lines[0]);

	file.Events.clear_and_dispose([](AssDialogue *line) { delete line; });
	lines.clear();
	file.Commit("delete all lines", AssFile::COMMIT_DIAG_ADDREM);

	AssDialogue *announced_active = reinterpret_cast<AssDialogue *>(1);
	agi::signal::Connection active_conn = controller.AddActiveLineListener([&](AssDialogue *line) {
		announced_active = line;
	});

	controller.SetSelectionAndActive({}, nullptr);

	EXPECT_EQ(nullptr, announced_active);
	EXPECT_EQ(nullptr, controller.GetActiveLine());
	EXPECT_TRUE(controller.GetSelectedSet().empty());
}
