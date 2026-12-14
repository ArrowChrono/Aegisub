#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/subtitle_format_ebu3264.h"
#include "../../src/ui_services.h"

#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/vfr.h>

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace {
class SubtitleOutput : public testing::Test {
	protected:
	std::filesystem::path dir = agi::fs::UniquePath("data/subtitle_output_%%%%%%%%");
	AssFile file;

	void SetUp() override { ASSERT_TRUE(std::filesystem::create_directory(dir)); }
	void TearDown() override { std::filesystem::remove_all(dir); }

	AssDialogue& Add(int start, int end, std::string const& text) {
		auto line = std::make_unique<AssDialogue>();
		line->Start = start;
		line->End = end;
		line->Text = text;
		file.Events.push_back(*line);
		return *line.release();
	}

	std::string Read(std::filesystem::path const& path) {
		auto input = agi::io::Open(path, true);
		return {std::istreambuf_iterator<char>(*input), {}};
	}

	std::string Srt() {
		auto path = dir / "out.srt";
		SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8");
		auto text = Read(path);
		std::erase(text, '\r');
		return text;
	}
};

#ifdef _WIN32
TEST_F(SubtitleOutput, LockedStlDoesNotCommit) {
	auto path = dir / "locked.stl";
	std::ofstream(path) << "original";
	std::ifstream lock(path);
	ASSERT_TRUE(lock);
	Add(0, 1000, "A");
	EXPECT_THROW(SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}), agi::fs::FileSystemError);
	EXPECT_EQ("original", Read(path));
	EXPECT_EQ(1, std::distance(std::filesystem::directory_iterator(dir), std::filesystem::directory_iterator()));
}
#endif

} // namespace
