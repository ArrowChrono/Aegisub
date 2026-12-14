#include "../../src/ass_attachment.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_io_core.h"
#include "../../src/ass_style.h"

#include <libaegisub/fs.h>
#include <libaegisub/vfr.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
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
	AssAttachment attachment(std::string("filename: data"), AssEntryGroup::GRAPHIC);
	attachment.AddData(std::string("!\0!\r!\n!!", 8));
	EXPECT_EQ(3u, attachment.GetSize());
	attachment.Extract(root / "result");
	EXPECT_EQ(std::string(3, '\0'), Read(root / "result"));
}

TEST_F(ass_attachment, removes_only_generated_ttf_suffix) {
	for (auto name : {"Family_Bold.ttf", "Family_1.ttf", "Family_Light.TTF"}) {
		AssAttachment a(std::string("fontname: ") + name, AssEntryGroup::FONT);
		EXPECT_EQ(name, a.GetFileName());
	}
	AssAttachment a(std::string("fontname: Family_Bold_0.TTF"), AssEntryGroup::FONT);
	EXPECT_EQ("Family_Bold.TTF", a.GetFileName());
	EXPECT_EQ("Family_Bold_0.TTF", a.GetFileName(true));
}

TEST_F(ass_attachment, reports_failed_replace_cleans_temporary_and_allows_retry) {
	auto target = root / "busy.ttf";
	std::filesystem::create_directory(target);
	AssAttachment a(std::string("fontname: a.ttf"), AssEntryGroup::FONT);
	a.AddData("!!!!");
	EXPECT_THROW(a.Extract(target), agi::fs::FileSystemError);
	EXPECT_EQ(1, std::ranges::distance(std::filesystem::directory_iterator(root)));
	ASSERT_TRUE(std::filesystem::remove(target));
	a.Extract(target);
	EXPECT_EQ(std::string(3, '\0'), Read(target));
	AssAttachment empty(std::string("filename: empty.bmp"), AssEntryGroup::GRAPHIC);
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
	AssAttachment a(std::string("fontname: Family.ttf"), AssEntryGroup::FONT);
	a.AddData("!!!!");
	ASSERT_EQ(targets[0], Write("Family-2.ttf", "winner"));
	EXPECT_THROW(a.ExtractNew(targets[0]), agi::fs::FileSystemError);
	EXPECT_EQ("winner", Read(targets[0]));
	EXPECT_EQ("existing", Read(old));
	a.ExtractNew(targets[2]);
	EXPECT_EQ(std::string(3, '\0'), Read(targets[2]));
}
