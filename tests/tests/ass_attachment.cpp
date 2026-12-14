#include "../../src/ass_attachment.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_io_core.h"
#include "../../src/ass_style.h"
#include "../../src/subtitle_format_ass.h"
#include "../../src/subtitle_format_ssa.h"
#include "../../src/subtitle_history.h"

#include <libaegisub/fs.h>
#include <libaegisub/vfr.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>

namespace {
class ass_attachment : public testing::Test {
	protected:
	agi::fs::path root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-attachments-%%%%%%%%");

	void SetUp() override { std::filesystem::create_directory(root); }
	void TearDown() override { std::filesystem::remove_all(root); }

	[[nodiscard]] agi::fs::path Write(std::string const& name, std::string const& data) const {
		auto path = root / name;
		std::ofstream stream(path, std::ios::binary);
		stream << data;
		stream.close();
		EXPECT_TRUE(stream.good());
		return path;
	}

	static std::string Read(agi::fs::path const& path) {
		std::ifstream stream(path, std::ios::binary);
		EXPECT_TRUE(stream.good());
		return {std::istreambuf_iterator<char>(stream), {}};
	}
};
}

TEST_F(ass_attachment, retains_full_width_final_row_with_or_without_a_newline) {
	for (auto name : {"input.ass", "input.ssa"}) {
		for (auto ending : {"", "\n", "\r\n"}) {
			SCOPED_TRACE(std::string(name) + " ending length " + std::to_string(std::string(ending).size()));
			auto path = Write(name, "[Fonts]\nfontname: first.ttf\n!!!!\nfontname: next.ttf\n" + std::string(80, '!') + "\n" + std::string(80, '!') + ending);
			auto file = ReadAssFileForCore(path, "UTF-8");
			ASSERT_EQ(2u, file.Attachments.size());
			EXPECT_EQ("first.ttf", file.Attachments.front().GetFileName());
			EXPECT_EQ("next.ttf", file.Attachments.back().GetFileName());
			file.Attachments.back().Extract(root / "out");
			EXPECT_EQ(std::string(120, '\0'), Read(root / "out"));
		}
	}
}

TEST_F(ass_attachment, preserves_attachment_order_across_full_rows_and_section_changes) {
	auto path = Write("sections.ass", "[Fonts]\nfontname: one.ttf\n" + std::string(80, '!') + "\nfontname: two.ttf\n" + std::string(80, '!') + "\n[Graphics]\nfilename: three.bmp\n!!!!\n[Events]\nDialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,text");
	auto file = ReadAssFileForCore(path, "UTF-8");
	ASSERT_EQ(3u, file.Attachments.size());
	EXPECT_EQ("one.ttf", file.Attachments[0].GetFileName());
	EXPECT_EQ("two.ttf", file.Attachments[1].GetFileName());
	EXPECT_EQ(AssEntryGroup::GRAPHIC, file.Attachments[2].Group());
	EXPECT_EQ(1u, file.Events.size());
}

TEST_F(ass_attachment, background_writers_keep_their_snapshot_after_live_removal) {
	for (auto name : {"out.ass", "out.ssa"}) {
		SCOPED_TRACE(name);
		auto file = ReadAssFileForCore(Write("input.ass", "[Fonts]\nfontname: Mixed_0.TTF\n" + std::string(80, '!') +
			"\nfontname: Empty.otf\n[Graphics]\nfilename: Pic.bmp\n!!!!"), "UTF-8");
		ASSERT_EQ(3u, file.Attachments.size());
		auto snapshot = std::make_unique<AssFile>(file);
		EXPECT_EQ(&file.Attachments.front().GetEntryData(), &snapshot->Attachments.front().GetEntryData());
		auto path = root / name;
		auto save = std::async(std::launch::async, [path, copy = std::move(snapshot)] {
			if (path.extension() == ".ssa")
				SsaSubtitleFormat().WriteFile(copy.get(), path, {}, "UTF-8", {});
			else
				AssSubtitleFormat().WriteFile(copy.get(), path, {}, "UTF-8", {});
		});
		file.Attachments.clear();
		save.get();
		auto loaded = ReadAssFileForCore(path, "UTF-8");
		ASSERT_EQ(3u, loaded.Attachments.size());
		EXPECT_EQ(AssEntryGroup::FONT, loaded.Attachments[0].Group());
		EXPECT_EQ("fontname: Mixed_0.TTF\r\n" + std::string(80, '!') + "\r\n", loaded.Attachments[0].GetEntryData());
		EXPECT_EQ("fontname: Empty.otf\r\n", loaded.Attachments[1].GetEntryData());
		EXPECT_EQ(AssEntryGroup::GRAPHIC, loaded.Attachments[2].Group());
		EXPECT_EQ("filename: Pic.bmp\r\n!!!!\r\n", loaded.Attachments[2].GetEntryData());
		for (size_t i = 0; i < 3; ++i) {
			loaded.Attachments[i].Extract(root / "bytes");
			EXPECT_EQ(std::string(i == 0 ? 60 : i == 1 ? 0 : 3, '\0'), Read(root / "bytes"));
		}
	}
}

TEST_F(ass_attachment, reports_original_byte_size_across_line_wraps_and_reload) {
	for (size_t n : {0, 1, 2, 3, 59, 60, 61, 119, 120, 121}) {
		SCOPED_TRACE(n);
		std::string bytes(n, '\x93');
		AssFile file;
		file.Attachments.emplace_back(Write("source.bmp", bytes), AssEntryGroup::GRAPHIC);
		EXPECT_EQ(n, file.Attachments.front().GetSize());
		auto path = root / "round.ass";
		WriteAssFileForCore(&file, path, {}, "UTF-8", {});
		auto loaded = ReadAssFileForCore(path, "UTF-8");
		ASSERT_EQ(1u, loaded.Attachments.size());
		EXPECT_EQ(n, loaded.Attachments.front().GetSize());
		loaded.Attachments.front().Extract(root / "result");
		EXPECT_EQ(bytes, Read(root / "result"));
	}
}

TEST_F(ass_attachment, ignores_line_breaks_nulls_and_incomplete_single_values) {
	AssAttachment attachment(std::string("filename: data\r\n") + std::string("!\0!\r!\n!!", 8) + "\r\n", AssEntryGroup::GRAPHIC);
	EXPECT_EQ(3u, attachment.GetSize());
	attachment.Extract(root / "result");
	EXPECT_EQ(std::string(3, '\0'), Read(root / "result"));
}

TEST_F(ass_attachment, removes_only_generated_ttf_suffix) {
	for (auto name : {"Family_Bold.ttf", "Family_1.ttf", "Family_Light.TTF"}) {
		AssAttachment a(std::string("fontname: ") + name + "\r\n", AssEntryGroup::FONT);
		EXPECT_EQ(name, a.GetFileName());
	}
	AssAttachment a(std::string("fontname: Family_Bold_0.TTF\r\n"), AssEntryGroup::FONT);
	EXPECT_EQ("Family_Bold.TTF", a.GetFileName());
	EXPECT_EQ("Family_Bold_0.TTF", a.GetFileName(true));
}

TEST_F(ass_attachment, reports_failed_replace_cleans_temporary_and_allows_retry) {
	auto target = root / "busy.ttf";
	std::filesystem::create_directory(target);
	AssAttachment a(std::string("fontname: a.ttf\r\n!!!!\r\n"), AssEntryGroup::FONT);
	EXPECT_THROW(a.Extract(target), agi::fs::FileSystemError);
	EXPECT_EQ(1, std::ranges::distance(std::filesystem::directory_iterator(root)));
	ASSERT_TRUE(std::filesystem::remove(target));
	a.Extract(target);
	EXPECT_EQ(std::string(3, '\0'), Read(target));
	AssAttachment empty(std::string("filename: empty.bmp\r\n"), AssEntryGroup::GRAPHIC);
	empty.Extract(target);
	EXPECT_TRUE(Read(target).empty());
}

TEST_F(ass_attachment, confines_batch_names_and_never_replaces_another_winner) {
	auto old = Write("Family.ttf", "existing");
	std::vector<std::string> names = {"../Family.ttf", "C:\\fonts\\family.TTF", "雪.ttf", "雪.ttf", "..", "CON.txt", "a:stream"};
	auto targets = PlanAttachmentExtraction(root, names);
	ASSERT_EQ(names.size(), targets.size());
	for (auto const& target : targets) EXPECT_EQ(root, target.parent_path());
	EXPECT_EQ(root / "Family-2.ttf", targets[0]);
	EXPECT_EQ(root / "family-3.TTF", targets[1]);
	EXPECT_EQ("雪.ttf", agi::fs::PathToString(targets[2].filename()));
	EXPECT_EQ("雪-2.ttf", agi::fs::PathToString(targets[3].filename()));
	EXPECT_NE("..", targets[4].filename());
	EXPECT_NE("CON.txt", targets[5].filename());
	EXPECT_EQ(std::string::npos, agi::fs::PathToString(targets[6].filename()).find(':'));
	AssAttachment a(std::string("fontname: Family.ttf\r\n!!!!\r\n"), AssEntryGroup::FONT);
	ASSERT_EQ(targets[0], Write("Family-2.ttf", "winner"));
	EXPECT_THROW(a.ExtractNew(targets[0]), agi::fs::FileSystemError);
	EXPECT_EQ("winner", Read(targets[0]));
	EXPECT_EQ("existing", Read(old));
	a.ExtractNew(targets[2]);
	a.ExtractNew(targets[3]);
	EXPECT_EQ(std::string(3, '\0'), Read(targets[2]));
	EXPECT_EQ(Read(targets[2]), Read(targets[3]));
	EXPECT_EQ(4, std::ranges::distance(std::filesystem::directory_iterator(root)));
}

TEST_F(ass_attachment, batch_publication_cleans_up_after_conflict_and_retries_empty_file) {
	auto target = root / "empty.bmp";
	AssAttachment empty(std::string("filename: empty.bmp\r\n"), AssEntryGroup::GRAPHIC);
	std::filesystem::create_directory(target);
	EXPECT_THROW(empty.ExtractNew(target), agi::fs::FileSystemError);
	ASSERT_TRUE(std::filesystem::remove(target));
	EXPECT_TRUE(std::filesystem::is_empty(root));
	empty.ExtractNew(target);
	EXPECT_TRUE(Read(target).empty());
	EXPECT_EQ(1, std::ranges::distance(std::filesystem::directory_iterator(root)));
}

TEST_F(ass_attachment, stages_all_inputs_and_records_one_undoable_change) {
	AssFile file;
	SubtitleHistory history;
	auto undo = file.AddUndoManager([&](AssFileCommit commit) { history.Record(file, commit, {}, 10); });
	file.Commit("", AssFile::COMMIT_NEW);
	int commits = 0;
	auto listener = file.AddCommitListener([&](int type, AssDialogue const *) {
		if (type == AssFile::COMMIT_ATTACHMENT) ++commits;
	});
	std::vector<agi::fs::path> paths = {Write("one.ttf", "one"), Write("two.bmp", "two"), Write("three.ttf", "three")};
	for (size_t i = 0; i < paths.size(); ++i) {
		auto bad = paths;
		bad[i] = root / "missing.ttf";
		EXPECT_THROW(file.InsertAttachments(bad, "add", AssEntryGroup::FONT), agi::Exception);
		EXPECT_TRUE(file.Attachments.empty());
		EXPECT_EQ(0, commits);
		EXPECT_EQ(1u, history.UndoDepth());
	}
	file.InsertAttachments(paths, "add", AssEntryGroup::FONT);
	ASSERT_EQ(3u, file.Attachments.size());
	EXPECT_EQ(1, commits);
	EXPECT_EQ(2u, history.UndoDepth());
	file.RemoveAttachments({0, 2}, "remove");
	ASSERT_EQ(1u, file.Attachments.size());
	EXPECT_EQ("two.bmp", file.Attachments.front().GetFileName());
	EXPECT_EQ(2, commits);
	ASSERT_TRUE(history.Undo(file, [](auto const&) {}));
	ASSERT_EQ(3u, file.Attachments.size());
	ASSERT_TRUE(history.Undo(file, [](auto const&) {}));
	EXPECT_TRUE(file.Attachments.empty());
	ASSERT_TRUE(history.Redo(file, [](auto const&) {}));
	ASSERT_EQ(3u, file.Attachments.size());
	ASSERT_TRUE(history.Redo(file, [](auto const&) {}));
	ASSERT_EQ(1u, file.Attachments.size());
	EXPECT_EQ("two.bmp", file.Attachments.front().GetFileName());
}

TEST_F(ass_attachment, removes_selected_rows_stably_and_ignores_empty_edits) {
	AssFile file;
	int commits = 0;
	auto listener = file.AddCommitListener([&](int, AssDialogue const *) { ++commits; });
	file.InsertAttachments({}, "add", AssEntryGroup::FONT);
	file.RemoveAttachments({}, "remove");
	EXPECT_EQ(0, commits);
	for (auto name : {"a", "b", "c", "d", "e"}) file.Attachments.emplace_back(std::string("filename: ") + name + "\r\n", AssEntryGroup::GRAPHIC);
	file.RemoveAttachments({1, 2}, "remove");
	ASSERT_EQ(3u, file.Attachments.size());
	EXPECT_EQ("a", file.Attachments[0].GetFileName());
	EXPECT_EQ("d", file.Attachments[1].GetFileName());
	EXPECT_EQ("e", file.Attachments[2].GetFileName());
	file.RemoveAttachments({0, 1, 2}, "remove");
	EXPECT_TRUE(file.Attachments.empty());
	EXPECT_EQ(2, commits);
}

TEST_F(ass_attachment, rolls_back_failed_history_capture_but_keeps_published_edits) {
	AssFile file;
	auto paths = std::vector<agi::fs::path>{Write("a.ttf", "data")};
	SubtitleHistory history;
	bool fail = false;
	auto undo = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, [&] {
			if (fail) throw std::bad_alloc();
			return SubtitleHistoryBookmark{};
		}, 10);
	});
	file.Commit("", AssFile::COMMIT_NEW);
	fail = true;
	EXPECT_THROW(file.InsertAttachments(paths, "add", AssEntryGroup::FONT), std::bad_alloc);
	EXPECT_TRUE(file.Attachments.empty());
	fail = false;
	file.InsertAttachments(paths, "add", AssEntryGroup::FONT);
	fail = true;
	EXPECT_THROW(file.RemoveAttachments({0}, "remove"), std::bad_alloc);
	ASSERT_EQ(1u, file.Attachments.size());
	fail = false;
	agi::signal::Connection listener = file.AddCommitListener([](int, AssDialogue const *) { throw std::runtime_error("observer"); });
	auto retained = file.Attachments.front();
	EXPECT_THROW(file.RemoveAttachments({0}, "remove"), std::runtime_error);
	EXPECT_TRUE(file.Attachments.empty());
	listener.Disconnect();
	ASSERT_TRUE(history.Undo(file, [](auto const&) {}));
	ASSERT_EQ(1u, file.Attachments.size());
	EXPECT_EQ(&retained.GetEntryData(), &file.Attachments.front().GetEntryData());
	ASSERT_TRUE(history.Redo(file, [](auto const&) {}));
	EXPECT_TRUE(file.Attachments.empty());
	ASSERT_TRUE(history.Undo(file, [](auto const&) {}));
	file.InsertAttachments({Write("other.ttf", "other")}, "branch", AssEntryGroup::FONT);
	EXPECT_FALSE(history.Redo(file, [](auto const&) {}));
	ASSERT_EQ(2u, file.Attachments.size());
	EXPECT_EQ(&retained.GetEntryData(), &file.Attachments.front().GetEntryData());
	retained.Extract(root / "original");
	EXPECT_EQ("data", Read(root / "original"));
}

TEST_F(ass_attachment, retains_document_if_save_fails_after_recording_history) {
	AssFile file;
	SubtitleHistory history;
	auto undo = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, {}, 10);
		if (commit.type == AssFile::COMMIT_ATTACHMENT) throw std::runtime_error("save");
	});
	file.Commit("", AssFile::COMMIT_NEW);
	EXPECT_THROW(file.InsertAttachments({Write("test.ttf", "data")}, "add", AssEntryGroup::FONT), std::runtime_error);
	ASSERT_EQ(1u, file.Attachments.size());
	ASSERT_TRUE(history.Undo(file, [](auto const&) {}));
	EXPECT_TRUE(file.Attachments.empty());
}

TEST_F(ass_attachment, imports_opentype_with_fonts_and_keeps_the_original_name) {
	AssFile file;
	auto path = Write("Mixed_Name.OTF", "otf payload");
	file.InsertAttachments({path}, "add", AssEntryGroup::FONT);
	ASSERT_EQ(1u, file.Attachments.size());
	EXPECT_EQ(AssEntryGroup::FONT, file.Attachments.front().Group());
	EXPECT_EQ("Mixed_Name.OTF", file.Attachments.front().GetFileName());
	EXPECT_TRUE(file.Attachments.front().GetEntryData().starts_with("fontname: Mixed_Name.OTF\r\n"));
}

TEST_F(ass_attachment, respects_explicit_group_and_preserves_parsed_headers) {
	for (auto group : {AssEntryGroup::FONT, AssEntryGroup::GRAPHIC}) {
		AssFile file;
		std::vector<agi::fs::path> paths;
		for (auto name : {"Mixed_Name.OTF", "a.TTF", "b.TtC", "c.PFB", "d.bmp", "unknown"}) paths.push_back(Write(name, "bytes"));
		file.InsertAttachments(paths, "add", group);
		auto path = root / "round.ass";
		WriteAssFileForCore(&file, path, {}, "UTF-8", {});
		auto loaded = ReadAssFileForCore(path, "UTF-8");
		ASSERT_EQ(paths.size(), loaded.Attachments.size());
		for (size_t i = 0; i < paths.size(); ++i) {
			auto const& item = loaded.Attachments[i];
			EXPECT_EQ(group, item.Group());
			EXPECT_EQ(agi::fs::PathToString(paths[i].filename()), item.GetFileName());
			EXPECT_EQ(file.Attachments[i].GetFileName(true), item.GetFileName(true));
		}
	}
	auto parsed = ReadAssFileForCore(Write("legacy.ass", "[Graphics]\nfilename: Existing.OTF\n!!!!"), "UTF-8");
	ASSERT_EQ(1u, parsed.Attachments.size());
	EXPECT_EQ(AssEntryGroup::GRAPHIC, parsed.Attachments[0].Group());
}
