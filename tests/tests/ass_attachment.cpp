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

	agi::fs::path Write(std::string const& name, std::string const& data) const {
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
