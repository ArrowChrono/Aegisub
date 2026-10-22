#include <main.h>

#include "../../src/project_input_plan.h"

#include <libaegisub/fs.h>
#include <libaegisub/io.h>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace project_input_test {

namespace input = aegisub::project_input;

class Files {
	public:
	agi::fs::path root = agi::fs::UniquePath(std::filesystem::current_path() / "artifacts" / "project-input-%%%%%%%%");

	Files() { std::filesystem::create_directories(root); }
	~Files() {
		std::error_code error;
		std::filesystem::remove_all(root, error);
	}

	agi::fs::path Write(std::string const& name, std::string const& bytes) const {
		auto path = root / agi::fs::PathFromString(name);
		std::filesystem::create_directories(path.parent_path());
		auto stream = agi::io::OpenOutputFileStream(path, std::ios::binary);
		stream.exceptions(std::ios::failbit | std::ios::badbit);
		stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		stream.close();
		return path;
	}
};

agi::fs::path Absolute(agi::fs::path const& path) {
	return std::filesystem::absolute(path).lexically_normal();
}

void ExpectNoMedia(input::Plan const& plan) {
	EXPECT_FALSE(plan.video);
	EXPECT_FALSE(plan.audio);
	EXPECT_FALSE(plan.timecodes);
	EXPECT_FALSE(plan.keyframes);
}

}

using namespace project_input_test;

TEST(project_input_plan, EmptyListIsEmptyAndEmptyElementsAreRejected) {
	auto const empty = input::Build({});
	EXPECT_TRUE(empty.subtitles.empty());
	ExpectNoMedia(empty);
	EXPECT_THROW(input::Build({agi::fs::path{}}), std::invalid_argument);
	EXPECT_THROW(input::Build({"first.ass", agi::fs::path{}, "video.mkv"}), std::invalid_argument);
}

TEST(project_input_plan, NormalizesOwnedSubtitleCandidatesWithoutFilteringOrDeduplication) {
	Files files;
	auto const plain = files.Write("plain.TXT", "Actor: subtitle text\n");
	auto const directory = files.root / "directory.log";
	std::filesystem::create_directories(directory);
	std::vector<agi::fs::path> paths{"relative/../first.ass", plain, "missing.unknown", "missing.txt", "missing.LOG", "relative/../first.ass", directory};
	auto const plan = input::Build(paths);
	paths.assign(3, "changed.mkv");
	EXPECT_EQ((std::vector<agi::fs::path>{Absolute("first.ass"), Absolute(plain), Absolute("missing.unknown"), Absolute("missing.txt"), Absolute("missing.LOG"), Absolute("first.ass"), Absolute(directory)}), plan.subtitles);
	ExpectNoMedia(plan);
}

TEST(project_input_plan, RecognizesAllWxMediaExtensionsIncludingIndependentWebmAndWmv) {
	std::array const videos{".asf", ".avi", ".avs", ".d2v", ".h264", ".hevc", ".m2ts", ".m4v", ".mkv", ".mov", ".mp4", ".mpeg", ".mpg", ".ogm", ".rm", ".rmvb", ".ts", ".webm", ".wmv", ".y4m", ".yuv"};
	for (auto extension : videos) {
		auto const path = agi::fs::PathFromString(std::string("missing-video") + extension);
		auto const plan = input::Build({path});
		EXPECT_EQ(std::optional<agi::fs::path>{Absolute(path)}, plan.video);
		EXPECT_FALSE(plan.audio);
		EXPECT_TRUE(plan.subtitles.empty());
	}
	std::array const audios{".aac", ".ac3", ".ape", ".dts", ".eac3", ".flac", ".m4a", ".mka", ".mp3", ".ogg", ".opus", ".w64", ".wav", ".wma"};
	for (auto extension : audios) {
		auto const path = agi::fs::PathFromString(std::string("missing-audio") + extension);
		auto const plan = input::Build({path});
		EXPECT_EQ(std::optional<agi::fs::path>{Absolute(path)}, plan.audio);
		EXPECT_FALSE(plan.video);
		EXPECT_TRUE(plan.subtitles.empty());
	}
}

TEST(project_input_plan, KeepsFirstMediaOfEachKindAndOrderedIndependentSubtitleCandidates) {
	auto const plan = input::Build({"first.ASS", "first.MKV", "first.MKA", "next.mp4", "second.srt", "next.wav", "first.ASS", "last.mkv", "last.mka"});
	EXPECT_EQ(std::optional<agi::fs::path>{Absolute("first.MKV")}, plan.video);
	EXPECT_EQ(std::optional<agi::fs::path>{Absolute("first.MKA")}, plan.audio);
	EXPECT_EQ((std::vector<agi::fs::path>{Absolute("first.ASS"), Absolute("second.srt"), Absolute("first.ASS")}), plan.subtitles);
	EXPECT_FALSE(plan.timecodes);
	EXPECT_FALSE(plan.keyframes);
}

TEST(project_input_plan, RecognizesSupportedTimelineHeadersWithoutParsingTheirBodies) {
	Files files;
	std::array const timecodes{"# timecode format v1\nAssume invalid\n", "# timecode format v2\r\nnot-a-timestamp\r\n", "Assume 23.976\ninvalid-range\n"};
	for (std::size_t index = 0; index < timecodes.size(); ++index) {
		auto const path = files.Write("timecodes-" + std::to_string(index) + ".TXT", timecodes[index]);
		auto const plan = input::Build({path});
		EXPECT_EQ(std::optional<agi::fs::path>{Absolute(path)}, plan.timecodes);
		EXPECT_FALSE(plan.keyframes);
		EXPECT_TRUE(plan.subtitles.empty());
	}
	std::array const keyframes{"# keyframe format v1\n", "# XviD 2pass stat file version 1\n", "# ffmpeg 2-pass log file, using xvid codec\n", "# avconv 2-pass log file, using xvid codec\n", "##map version 2\n", "#options: keyint=250\n"};
	for (std::size_t index = 0; index < keyframes.size(); ++index) {
		auto const path = files.Write("keyframes-" + std::to_string(index) + ".LOG", std::string(keyframes[index]) + "not-a-frame\n");
		auto const plan = input::Build({path});
		EXPECT_EQ(std::optional<agi::fs::path>{Absolute(path)}, plan.keyframes);
		EXPECT_FALSE(plan.timecodes);
		EXPECT_TRUE(plan.subtitles.empty());
	}
}

TEST(project_input_plan, KeepsFirstTimelineOfEachKindAndDoesNotDemoteAdditionalRecognizedFiles) {
	Files files;
	auto const first_timecodes = files.Write("first.txt", "# timecode format v2\n0\n40\n");
	auto const first_keyframes = files.Write("first.log", "# keyframe format v1\nfps 25\n0\n");
	auto const next_timecodes = files.Write("next.log", "Assume 25\n");
	auto const next_keyframes = files.Write("next.txt", "#options: something\n");
	auto const ordinary = files.Write("subtitle.txt", "Actor: normal subtitle text\n");
	auto const plan = input::Build({first_timecodes, first_keyframes, next_timecodes, next_keyframes, first_timecodes, ordinary});
	EXPECT_EQ(std::optional<agi::fs::path>{Absolute(first_timecodes)}, plan.timecodes);
	EXPECT_EQ(std::optional<agi::fs::path>{Absolute(first_keyframes)}, plan.keyframes);
	EXPECT_EQ((std::vector<agi::fs::path>{Absolute(ordinary)}), plan.subtitles);
	EXPECT_FALSE(plan.video);
	EXPECT_FALSE(plan.audio);
}

TEST(project_input_plan, PreservesUnrecognizedLookalikesOtherExtensionsAndBoundedNonheadersAsSubtitles) {
	Files files;
	std::vector<agi::fs::path> paths;
	std::array const nonheaders{"", "# timecode format v3\n", "# timecode format v2 trailing\n", " # timecode format v2\n", "# keyframe format v1 trailing\n", "Subtitle\n# timecode format v2\n", "Assum 25\n"};
	for (std::size_t index = 0; index < nonheaders.size(); ++index)
		paths.push_back(files.Write("nonheader-" + std::to_string(index) + ".txt", nonheaders[index]));
	paths.push_back(files.Write("long.log", std::string(65536, 'x') + "\n# timecode format v2\n"));
	paths.push_back(files.Write("not-timeline.ass", "# timecode format v2\n"));
	auto const expected = paths;
	auto const plan = input::Build(std::move(paths));
	EXPECT_EQ(expected, plan.subtitles);
	ExpectNoMedia(plan);
}

TEST(project_input_plan, RecognizesBomTextAndRetainsMalformedOrBinaryPrefixesForTheSelectedReader) {
	Files files;
	auto const utf8 = files.Write("utf8.txt", std::string("\xEF\xBB\xBF") + "# timecode format v2\n0\n40\n");
	std::string utf16("\xFF\xFE", 2);
	for (char byte : std::string("# keyframe format v1\r\nfps 25\r\n0\r\n")) {
		utf16.push_back(byte);
		utf16.push_back('\0');
	}
	auto const wide = files.Write("utf16.log", utf16);
	auto const bad_utf8 = files.Write("invalid.txt", std::string("#options: ") + char(0xFF) + "\n");
	auto const bad_utf16 = files.Write("invalid.log", std::string("\xFF\xFE\x23", 3));
	auto const binary = files.Write("binary.txt", std::string("#options:", 9) + std::string(20, '\0'));
	auto const plan = input::Build({bad_utf8, utf8, binary, wide, bad_utf16});
	EXPECT_EQ(std::optional<agi::fs::path>{Absolute(utf8)}, plan.timecodes);
	EXPECT_EQ(std::optional<agi::fs::path>{Absolute(wide)}, plan.keyframes);
	EXPECT_EQ((std::vector<agi::fs::path>{Absolute(bad_utf8), Absolute(binary), Absolute(bad_utf16)}), plan.subtitles);
	EXPECT_FALSE(plan.video);
	EXPECT_FALSE(plan.audio);
}

TEST(project_input_plan, StandaloneStartupRoutesUnambiguousMediaThroughTheSameResourceSlots) {
	std::array const videos{"clip.Y4M", "clip.MP4", "clip.webm", "clip.WMV", "relative/../clip.avi"};
	for (auto name : videos) {
		EXPECT_TRUE(input::IsStandaloneMediaStartup(name));
		auto const plan = input::Build({name});
		EXPECT_EQ(std::optional<agi::fs::path>{Absolute(name)}, plan.video);
		EXPECT_FALSE(plan.audio);
		EXPECT_TRUE(plan.subtitles.empty());
	}
	std::array const audios{"sound.WAV", "sound.flac", "sound.OPUS", "relative/../sound.mp3"};
	for (auto name : audios) {
		EXPECT_TRUE(input::IsStandaloneMediaStartup(name));
		auto const plan = input::Build({name});
		EXPECT_EQ(std::optional<agi::fs::path>{Absolute(name)}, plan.audio);
		EXPECT_FALSE(plan.video);
		EXPECT_TRUE(plan.subtitles.empty());
	}
}

TEST(project_input_plan, StandaloneStartupPreservesMatroskaSubtitleAndOrdinaryReaderCompatibility) {
	std::array const subtitles{"track.MKV", "track.MKA", "track.MKS", "plain.ASS", "plain.srt", "plain.TXT", "plain.sub", "plain.ttxt", "missing.unknown", "almost.mp4.ass", "", "directory"};
	for (auto name : subtitles)
		EXPECT_FALSE(input::IsStandaloneMediaStartup(name)) << name;
	Files files;
	EXPECT_FALSE(input::IsStandaloneMediaStartup(files.Write("timing.txt", "# timecode format v2\n0\n40\n")));
	EXPECT_FALSE(input::IsStandaloneMediaStartup(files.Write("keys.log", "# keyframe format v1\nfps 25\n0\n")));
	EXPECT_FALSE(input::IsStandaloneMediaStartup(files.Write("disguised.ass", "RIFF invalid media")));
}

TEST(project_input_plan, ExplicitMediaStartupOptsMatroskaIntoExistingSlotsWithoutChangingTheDefault) {
	for (auto name : {"clip.MKV", "relative/../clip.mkv"}) {
		EXPECT_FALSE(input::IsStandaloneMediaStartup(name));
		EXPECT_TRUE(input::IsStandaloneMediaStartup(name, true));
		auto const plan = input::Build({name});
		EXPECT_EQ(std::optional<agi::fs::path>{Absolute(name)}, plan.video);
		EXPECT_FALSE(plan.audio);
		EXPECT_TRUE(plan.subtitles.empty());
	}
	EXPECT_FALSE(input::IsStandaloneMediaStartup("sound.MKA"));
	EXPECT_TRUE(input::IsStandaloneMediaStartup("sound.MKA", true));
	auto const audio = input::Build({"sound.MKA"});
	EXPECT_EQ(std::optional<agi::fs::path>{Absolute("sound.MKA")}, audio.audio);
	EXPECT_FALSE(audio.video);
	EXPECT_TRUE(audio.subtitles.empty());
	for (auto name : {"clip.mp4", "sound.wav"})
		EXPECT_TRUE(input::IsStandaloneMediaStartup(name, true));
	for (auto name : {"track.mks", "plain.ass", "plain.txt", "timing.log", "unknown", "lookalike.mkv.ass", ""})
		EXPECT_FALSE(input::IsStandaloneMediaStartup(name, true)) << name;
}
