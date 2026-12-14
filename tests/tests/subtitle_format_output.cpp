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

class FpsChoice final : public agi::SingleChoiceInteractionSink {
	public:
	std::optional<int> choice;
	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const&) override { return choice; }
};

TEST_F(SubtitleOutput, FpsCancellationAndSelection) {
	auto sink = std::make_shared<FpsChoice>();
	Add(0, 1000, "Hello");
	for (auto name : {"out.sub", "out.encore.txt", "out.transtation.txt"}) {
		auto path = dir / name;
		auto writer = SubtitleFormat::GetWriter(path);
		for (auto choice : {std::optional<int>{}, std::optional<int>{-1}, std::optional<int>{999}}) {
			sink->choice = choice;
			EXPECT_THROW(writer->WriteFile(&file, path, {}, "UTF-8", sink), agi::UserCancelException);
			EXPECT_FALSE(std::filesystem::exists(path));
		}
		sink->choice = 3;
		writer->WriteFile(&file, path, {}, "UTF-8", sink);
		EXPECT_NE(std::string::npos, Read(path).find("Hello"));
	}
	auto path = dir / "in.sub";
	std::ofstream(path) << "{10}{30}Hello\n";
	auto reader = SubtitleFormat::GetReader(path, "UTF-8");
	sink->choice.reset();
	AssFile imported;
	EXPECT_THROW(reader->ReadFile(&imported, path, {}, "UTF-8", sink), agi::UserCancelException);
	sink->choice = 3;
	reader->ReadFile(&imported, path, {}, "UTF-8", sink);
	ASSERT_EQ(1u, imported.Events.size());
	EXPECT_EQ("Hello", imported.Events.front().Text.get());
}

} // namespace