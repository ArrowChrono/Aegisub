#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/auto4_lua.h"
#include "../../src/automation/automation_host.h"
#include "../../src/automation/automation_lua_runtime.h"
#include "../../src/automation/automation_mutation_journal.h"
#include "../../src/subtitle_grid_folding.h"

#include <lua.hpp>

#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace Automation4;

class JournalHost final : public AutomationHost {
	std::shared_ptr<AutomationMutationJournal> journal = std::make_shared<AutomationMutationJournal>();

	public:
	[[nodiscard]] std::shared_ptr<AutomationMutationJournal> GetMutationJournal() const override { return journal; }
	[[nodiscard]] bool HasProjectContext() const override { return false; }
	[[nodiscard]] void const *ProjectContextIdentity() const override { return nullptr; }
	[[nodiscard]] AutomationProjectSnapshot CaptureProjectSnapshot() const override { return {}; }
	[[nodiscard]] AutomationMediaState const& Media() const override { throw std::logic_error("Unexpected media access"); }
	[[nodiscard]] AutomationUiProxy& Ui() override { throw std::logic_error("Unexpected UI access"); }
	[[nodiscard]] AutomationUiProxy const& Ui() const override { throw std::logic_error("Unexpected UI access"); }
	[[nodiscard]] std::optional<agi::fs::path> TryGetFileName() const override { return std::nullopt; }
	[[nodiscard]] agi::fs::path DecodePath(std::string const&) const override { throw std::logic_error("Unexpected path lookup"); }
	[[nodiscard]] std::optional<AutomationProjectPropertiesView> TryGetProjectProperties() const override { return std::nullopt; }

	void ExpectDelete(std::vector<int> const& indices, std::vector<std::string> const& before) const {
		auto const records = journal->GetRecords();
		ASSERT_EQ(1U, records.size());
		auto const& deletion = records.front();
		EXPECT_EQ(AutomationMutationRecordKind::Delete, deletion.kind);
		EXPECT_EQ(indices, deletion.indices);
		ASSERT_EQ(before.size(), deletion.before_lines.size());
		for (size_t i = 0; i < before.size(); ++i) {
			EXPECT_EQ(before[i], deletion.before_lines[i].raw);
		}
	}
};

class lua_assfile : public ::testing::Test {
	protected:
	AssFile file;
	std::unique_ptr<lua_State, decltype(&lua_close)> state{luaL_newstate(), lua_close};
	std::shared_ptr<Automation4::LuaAssFile> subtitles;

	void SetUp() override {
		ASSERT_NE(nullptr, state);
		luaL_openlibs(state.get());
		lua_newtable(state.get());
		lua_setglobal(state.get(), "aegisub");
		for (int row = 0; row < 4; ++row) {
			auto *line = new AssDialogue;
			line->Text = "line " + std::to_string(row);
			file.Events.push_back(*line);
		}
		file.Commit("initial lines", AssFile::COMMIT_DIAG_ADDREM);
	}

	void BeginScript() {
		subtitles = Automation4::LuaAssFile::Create(state.get(), &file, true, true);
		lua_setglobal(state.get(), "subs");
	}

	void CheckDelete(char const *script, std::vector<int> const& indices, std::vector<std::string> const& expected) {
		std::vector<std::string> before;
		before.reserve(indices.size());
		for (int index : indices) {
			before.push_back(std::next(file.Events.begin(), index - 1)->GetEntryData());
		}

		auto host = std::make_shared<JournalHost>();
		LuaSetAutomationHost(state.get(), host);
		BeginScript();
		ASSERT_EQ(0, luaL_dostring(state.get(), script)) << lua_tostring(state.get(), -1);
		host->ExpectDelete(indices, before);
		subtitles->ProcessingComplete("delete");

		std::vector<std::string> remaining;
		for (auto const& line : file.Events) {
			remaining.push_back(line.Text.get());
		}
		EXPECT_EQ(expected, remaining);
	}
};
}

TEST_F(lua_assfile, replacing_fold_boundaries_preserves_identity_and_group) {
	auto& folding = file.Folding();
	ASSERT_TRUE(folding.Create(file, 0, 2));
	file.Commit("fold lines", AssFile::COMMIT_FOLD);
	auto const group_id = folding.Groups().front().id;
	std::vector<int> original_ids;
	for (auto const& line : file.Events)
		original_ids.push_back(line.Id);

	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		for _, index in ipairs({1, 3}) do
			local line = subs[index]
			line.text = "edited boundary " .. index
			subs[index] = line
		end
	)")) << lua_tostring(state.get(), -1);
	subtitles->ProcessingComplete("edit boundaries");

	std::vector<AssDialogue const *> lines;
	for (auto const& line : file.Events)
		lines.push_back(&line);
	ASSERT_EQ(4u, lines.size());
	for (size_t row = 0; row < lines.size(); ++row)
		EXPECT_EQ(original_ids[row], lines[row]->Id);
	EXPECT_EQ("edited boundary 1", lines[0]->Text.get());
	EXPECT_EQ("edited boundary 3", lines[2]->Text.get());
	ASSERT_EQ(1u, folding.Groups().size());
	EXPECT_EQ(group_id, folding.Groups().front().id);
	EXPECT_EQ(0, folding.Groups().front().start);
	EXPECT_EQ(2, folding.Groups().front().end);
	EXPECT_TRUE(folding.IsCollapsed(folding.Groups().front()));
	EXPECT_EQ(-1, folding.SourceToDisplay(2));
	EXPECT_EQ(1, folding.SourceToDisplay(3));
}

TEST_F(lua_assfile, appending_copy_keeps_distinct_identity_after_indexed_update) {
	auto const original_id = file.Events.front().Id;
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "edited original"
		subs[1] = line
		subs.append(line)
	)")) << lua_tostring(state.get(), -1);
	subtitles->ProcessingComplete("edit and copy");

	EXPECT_EQ(original_id, file.Events.front().Id);
	EXPECT_NE(original_id, file.Events.back().Id);
	EXPECT_EQ("edited original", file.Events.front().Text.get());
	EXPECT_EQ("edited original", file.Events.back().Text.get());
}

TEST_F(lua_assfile, delete_removes_single_line) {
	CheckDelete("subs.delete(2)", {2}, {"line 0", "line 2", "line 3"});
}

TEST_F(lua_assfile, nil_assignment_deletes_indexed_line) {
	CheckDelete("subs[2] = nil", {2}, {"line 0", "line 2", "line 3"});
}

TEST_F(lua_assfile, nil_assignment_rejects_out_of_range_index) {
	auto host = std::make_shared<JournalHost>();
	LuaSetAutomationHost(state.get(), host);
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local ok, err = pcall(function() subs[5] = nil end)
		assert(not ok and err:find("Out of range line index", 1, true), err)
		assert(#subs == 4)
	)")) << lua_tostring(state.get(), -1);
	EXPECT_FALSE(subtitles->DebugHasPendingModifications());
	EXPECT_EQ(0U, host->GetMutationJournal()->RecordCount());
}

TEST_F(lua_assfile, delete_ignores_duplicate_arguments) {
	CheckDelete("subs.delete(1, 1, 3)", {1, 3}, {"line 1", "line 3"});
}

TEST_F(lua_assfile, delete_ignores_duplicate_table_indices) {
	CheckDelete("subs.delete({3, 1, 3, 1})", {1, 3}, {"line 1", "line 3"});
}

TEST_F(lua_assfile, delete_rejects_invalid_middle_argument_before_removing_lines) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		assert(not pcall(subs.delete, 1, 5, 3))
		assert(#subs == 4)
	)")) << lua_tostring(state.get(), -1);
	EXPECT_FALSE(subtitles->DebugHasPendingModifications());
}

TEST_F(lua_assfile, processing_complete_transfers_deleted_entries_when_deferred) {
	auto *original_first = &file.Events.front();
	auto const original_first_id = original_first->Id;

	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "replaced first"
		subs[1] = line
		subs.delete(2)
	)")) << lua_tostring(state.get(), -1);
	EXPECT_TRUE(subtitles->WillRetireRowBorrows("defer delete"));

	std::vector<std::string> order;
	int committed_first_row = -1;
	agi::signal::Connection commit_conn = file.AddCommitListener([&](int, AssDialogue const *) {
		order.emplace_back("commit");
		committed_first_row = file.Events.front().Row;
	});

	std::vector<std::unique_ptr<AssEntry>> deferred;
	subtitles->ProcessingComplete("defer delete", {
		.retire_row_borrows = [&] { order.emplace_back("retire"); },
		.install_selection = [&] {
			order.emplace_back("install");
			EXPECT_EQ(0, file.Events.front().Row);
		},
		.deferred_deletes = &deferred,
	});
	commit_conn.Disconnect();

	EXPECT_EQ((std::vector<std::string>{"retire", "install", "commit"}), order);
	EXPECT_EQ(0, committed_first_row);
	ASSERT_EQ(2u, deferred.size());
	bool found_original = false;
	for (auto const& entry : deferred) {
		if (entry.get() == original_first) {
			found_original = true;
			auto const *dialogue = static_cast<AssDialogue const *>(entry.get());
			EXPECT_EQ(original_first_id, dialogue->Id);
			EXPECT_EQ("line 0", dialogue->Text.get());
		}
	}
	EXPECT_TRUE(found_original);
	EXPECT_EQ(3u, file.Events.size());
	EXPECT_EQ("replaced first", file.Events.front().Text.get());
	EXPECT_EQ(original_first_id, file.Events.front().Id);

	deferred.clear();
}

TEST_F(lua_assfile, processing_complete_releases_script_reference_and_keeps_deferred_deletes_on_commit_throw) {
	auto *original_first = &file.Events.front();
	auto const original_first_id = original_first->Id;

	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "replaced before throw"
		subs[1] = line
	)")) << lua_tostring(state.get(), -1);

	struct CommitFault {};
	agi::signal::Connection fault_conn = file.AddCommitListener([](int, AssDialogue const *) {
		throw CommitFault{};
	});

	std::vector<std::unique_ptr<AssEntry>> deferred;
	bool retired = false;
	bool installed = false;
	EXPECT_THROW(
		subtitles->ProcessingComplete("throw on commit", {
			.retire_row_borrows = [&] { retired = true; },
			.install_selection = [&] { installed = true; },
			.deferred_deletes = &deferred,
		}),
		CommitFault);
	fault_conn.Disconnect();

	EXPECT_TRUE(retired);
	EXPECT_TRUE(installed);
	ASSERT_EQ(1u, deferred.size());
	EXPECT_EQ(original_first, deferred.front().get());
	EXPECT_EQ(original_first_id, static_cast<AssDialogue const *>(deferred.front().get())->Id);
	EXPECT_NE(0, luaL_dostring(state.get(), "return subs[1]"));

	deferred.clear();
}

TEST_F(lua_assfile, failed_first_checkpoint_keeps_later_deletions_in_the_document) {
	auto *first = &file.Events.front();
	auto *second = &*std::next(file.Events.begin());
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		line.text = "first checkpoint"
		subs[1] = line
		aegisub.set_undo_point("replace")
		subs.delete(2)
		subs.append(line)
		aegisub.set_undo_point("delete and append")
	)")) << lua_tostring(state.get(), -1);

	struct CommitFault {};
	int installs = 0;
	agi::signal::Connection fault = file.AddCommitListener([] { throw CommitFault{}; });
	std::vector<std::unique_ptr<AssEntry>> deferred;
	EXPECT_THROW(subtitles->ProcessingComplete("macro", {
		.install_selection = [&] { ++installs; },
		.deferred_deletes = &deferred,
	}), CommitFault);
	fault.Disconnect();
	EXPECT_EQ(1, installs);
	EXPECT_NE(0, luaL_dostring(state.get(), "return subs[1]"));
	subtitles.reset();
	state.reset(); // Dispose the Lua userdata before inspecting the surviving document.
	ASSERT_EQ(4U, file.Events.size());
	EXPECT_EQ("first checkpoint", file.Events.front().Text.get());
	EXPECT_EQ(second, &*std::next(file.Events.begin()));
	ASSERT_EQ(1U, deferred.size());
	EXPECT_EQ(first, deferred.front().get());
}

TEST_F(lua_assfile, rejected_undo_point_does_not_publish_an_empty_snapshot) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		subs.delete(2)
		assert(not pcall(aegisub.set_undo_point, {}))
	)")) << lua_tostring(state.get(), -1);
	ASSERT_EQ(0U, subtitles->DebugPendingCommitCount());
	subtitles->ProcessingComplete("delete");
	EXPECT_EQ(3U, file.Events.size());
}

TEST_F(lua_assfile, rejected_batch_insert_does_not_stage_unlinked_rows) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		assert(not pcall(subs.insert, 2, line, {}))
		assert(#subs == 4)
		aegisub.set_undo_point("rejected insertion")
		subs.insert(2, line)
	)")) << lua_tostring(state.get(), -1);
	int commits = 0;
	agi::signal::Connection observer = file.AddCommitListener([&] { ++commits; });
	subtitles->ProcessingComplete("valid insertion");
	EXPECT_EQ(1, commits);
	ASSERT_EQ(5U, file.Events.size());
	EXPECT_EQ("line 0", std::next(file.Events.begin())->Text.get());
}

TEST_F(lua_assfile, editable_host_reuses_default_until_script_supplies_dialogue) {
	BeginScript();
	ASSERT_EQ(0, luaL_dostring(state.get(), R"(
		local line = subs[1]
		subs.deleterange(1, #subs)
		aegisub.set_undo_point("delete all")
		subs.append({class = "info", key = "Title", value = "empty"})
		aegisub.set_undo_point("still empty")
		subs.append(line)
	)")) << lua_tostring(state.get(), -1);
	std::vector<int> ids;
	agi::signal::Connection observer = file.AddCommitListener([&] {
		ASSERT_EQ(1U, file.Events.size());
		ASSERT_EQ(1U, file.Styles.size());
		ids.push_back(file.Events.front().Id);
	});
	subtitles->ProcessingComplete("restore", {.add_default_rows = true});
	ASSERT_EQ(3U, ids.size());
	EXPECT_EQ(ids[0], ids[1]);
	EXPECT_NE(ids[1], ids[2]);
	EXPECT_EQ("line 0", file.Events.front().Text.get());
	EXPECT_EQ("empty", file.GetScriptInfo("Title"));
}
