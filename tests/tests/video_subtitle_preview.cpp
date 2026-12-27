#include <main.h>

#include "../../src/ass/path_layout.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_io_core.h"
#include "../../src/subtitle_history.h"
#include "../../src/video_subtitle_preview.h"
#include <libaegisub/fs.h>
#include <libaegisub/vfr.h>
#include <filesystem>

namespace {
using Change = aegisub::path_layout::Change;
using Result = VideoSubtitlePreview::Result;

class video_subtitle_preview : public ::testing::Test {
	protected:
	AssFile document;
	AssFile const *current = &document;
	void const *interaction = nullptr;
	int path, panel;
	int loads = 0;
	std::vector<int> updates;
	std::vector<std::string> rendered;
	VideoSubtitlePreview preview;
	VideoSubtitlePreview::Request Request(void const *owner) const { return {.document = current, .owner = owner, .interaction = interaction}; }
	Result Record(VideoSubtitlePreview::Update update) {
		if (update.result == Result::Updated) {
			if (update.rows.empty()) ++loads;
			for (auto row : update.rows) updates.push_back(row->Row);
			rendered.clear();
			for (auto const& row : update.track->Events) rendered.push_back(row.Text.get());
		}
		else
			EXPECT_EQ(nullptr, update.track);
		return update.result;
	}
	void SetUp() override {
		document.LoadDefault(false);
		for (int i = 0; i < 2; ++i) {
			auto row = new AssDialogue;
			row->Row = i;
			row->Text = std::to_string(i);
			document.Events.push_back(*row);
		}
	}
};

TEST_F(video_subtitle_preview, release_matches_one_acquisition_even_for_same_tool) {
	auto& line = document.Events.front();
	EXPECT_EQ(Result::Updated, Record(preview.Line(Request(&path), line, "draft")));
	auto old = preview.Lease(&path);
	EXPECT_EQ(Result::Busy, Record(preview.Line(Request(&panel), line, "panel")));
	EXPECT_EQ(Result::Unavailable, Record(preview.Release(current, preview.Lease(&panel))));
	EXPECT_EQ(Result::Updated, Record(preview.Release(current, old)));
	EXPECT_EQ((std::vector<std::string>{"0", "1"}), rendered);
	EXPECT_EQ(Result::Unavailable, Record(preview.Release(current, old)));
	EXPECT_EQ(Result::Updated, Record(preview.Line(Request(&path), line, "next")));
	EXPECT_EQ(Result::Unavailable, Record(preview.Release(current, old)));
	EXPECT_EQ(3, loads);
	EXPECT_EQ("next", rendered.front());
	EXPECT_EQ("0", line.Text.get());
}

TEST_F(video_subtitle_preview, active_preview_is_excluded_from_save_and_history) {
	SubtitleHistory history;
	agi::signal::Connection commits = document.AddUndoManager([&](AssFileCommit commit) {
		history.Record(document, commit, [] { return SubtitleHistoryBookmark{}; }, 10);
	});
	document.Commit("initial", AssFile::COMMIT_NEW);
	auto revision = history.CurrentRevision();
	history.MarkSaved(revision);
	auto& line = document.Events.front();
	ASSERT_EQ(Result::Updated, Record(preview.Line(Request(&panel), line, "temporary")));
	auto saved = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "preview-%%%%%%%%.ass");
	WriteAssFileForCore(&document, saved, {}, "UTF-8", {});
	auto reopened = ReadAssFileForCore(saved, "UTF-8");
	std::filesystem::remove(saved);
	ASSERT_FALSE(reopened.Events.empty());
	EXPECT_EQ("0", reopened.Events.front().Text.get());
	EXPECT_FALSE(history.CanUndo());
	EXPECT_EQ(revision, history.CurrentRevision());
	EXPECT_FALSE(history.IsModified());
	auto lease = preview.Lease(&panel);
	preview.Invalidate();
	line.Text = "external";
	document.Commit("edit", AssFile::COMMIT_DIAG_TEXT);
	EXPECT_EQ(Result::Unavailable, Record(preview.Release(current, lease)));
	ASSERT_TRUE(history.Undo(document, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_EQ("0", document.Events.front().Text.get());
	ASSERT_TRUE(history.Redo(document, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_EQ("external", document.Events.front().Text.get());
}

TEST_F(video_subtitle_preview, unchanged_and_stale_rows_do_not_submit) {
	auto& line = document.Events.front();
	EXPECT_EQ(Result::Updated, Record(preview.Line(Request(&panel), line, "a")));
	EXPECT_EQ(Result::Unchanged, Record(preview.Line(Request(&panel), line, "a")));
	EXPECT_EQ(Result::Updated, Record(preview.Line(Request(&panel), line, "b")));
	auto stale = AssDialogue(line);
	stale.Row = line.Row;
	stale.Id = document.Events.back().Id;
	EXPECT_EQ(Result::Unavailable, Record(preview.Line(Request(&panel), stale, "wrong id")));
	stale.Id = line.Id;
	stale.Row = 1;
	EXPECT_EQ(Result::Unavailable, Record(preview.Line(Request(&panel), stale, "stale")));
	current = nullptr;
	EXPECT_EQ(Result::Unavailable, Record(preview.Line(Request(&panel), line, "late")));
	EXPECT_EQ(Result::Unavailable, Record(preview.Release(current, preview.Lease(&panel))));
	EXPECT_EQ(1, loads);
	EXPECT_EQ((std::vector<int>{0}), updates);
	EXPECT_EQ("b", rendered.front());
}

TEST_F(video_subtitle_preview, invalidation_cannot_release_the_replacement) {
	auto& line = document.Events.front();
	ASSERT_EQ(Result::Updated, Record(preview.Line(Request(&panel), line, "before")));
	auto previous = preview.Lease(&panel);
	preview.Invalidate();
	auto track = std::make_unique<AssFile>(document);
	track->Events.front().Text = "after";
	ASSERT_EQ(Result::Updated, Record(preview.Replace(Request(&path), std::move(track))));
	EXPECT_EQ(Result::Unavailable, Record(preview.Release(current, previous)));
	EXPECT_EQ(Result::Busy, Record(preview.Line(Request(&panel), line, "late")));
	EXPECT_EQ(2, loads);
	EXPECT_EQ("after", rendered.front());
	ASSERT_EQ(Result::Updated, Record(preview.Line(Request(&path), line, "new line")));
	ASSERT_EQ(Result::Updated, Record(preview.Line(Request(&path), document.Events.back(), "last")));
	EXPECT_EQ((std::vector<std::string>{"0", "last"}), rendered);
	EXPECT_EQ(4, loads);
}

TEST_F(video_subtitle_preview, only_interacting_clip_can_bypass) {
	auto& line = document.Events.front();
	Change clip{.id = line.Id, .texts = {"wire"}};
	EXPECT_EQ(Result::Updated, Record(preview.Line(Request(&panel), line, "draft")));
	EXPECT_EQ(Result::Updated, Record(preview.Interrupt(current, &path)));
	interaction = &path;
	EXPECT_EQ("0", rendered.front());
	EXPECT_EQ(Result::Busy, Record(preview.Line(Request(&panel), line, "panel")));
	EXPECT_EQ(Result::Busy, Record(preview.Layout(Request(&path), {&clip, 1}, false, false, false)));
	EXPECT_EQ(Result::Busy, Record(preview.Layout(Request(&panel), {&clip, 1}, false, false, true)));
	EXPECT_EQ(Result::Updated, Record(preview.Layout(Request(&path), {&clip, 1}, false, false, true)));
	interaction = nullptr;
	EXPECT_EQ(Result::Unchanged, Record(preview.Interrupt(current, &path)));
	EXPECT_EQ("wire", rendered.front());
}

TEST_F(video_subtitle_preview, layout_restores_skipped_rows_and_rebuilds_changed_layers) {
	Change both[] = {{.id = document.Events.front().Id, .texts = {"first"}}, {.id = document.Events.back().Id, .texts = {"last"}}};
	EXPECT_EQ(Result::Updated, Record(preview.Layout(Request(&path), both, false, false, false)));
	EXPECT_EQ(Result::Unchanged, Record(preview.Layout(Request(&path), both, false, false, false)));
	EXPECT_EQ(Result::Updated, Record(preview.Layout(Request(&path), {both + 1, 1}, false, false, false)));
	EXPECT_EQ((std::vector<int>{0}), updates);
	EXPECT_EQ((std::vector<std::string>{"0", "last"}), rendered);
	Change split{.id = both[0].id, .texts = {"a", "b"}, .stack_layers = true};
	EXPECT_EQ(Result::Updated, Record(preview.Layout(Request(&path), {&split, 1}, true, false, false)));
	EXPECT_TRUE(preview.Copy()->Events.front().Comment);
	EXPECT_EQ(Result::Unchanged, Record(preview.Layout(Request(&path), {&split, 1}, true, false, false)));
	split.stack_layers = false;
	EXPECT_EQ(Result::Updated, Record(preview.Layout(Request(&path), {&split, 1}, true, false, false)));
	EXPECT_EQ(Result::Updated, Record(preview.Layout(Request(&path), {&split, 1}, true, true, false)));
	EXPECT_FALSE(preview.Copy()->Events.front().Comment);
	EXPECT_EQ(4, loads);
}
}
