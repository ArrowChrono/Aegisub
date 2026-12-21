#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_info_service.h"
#include "../../src/ass_parse_error.h"
#include "../../src/ass_style.h"
#include "../../src/subtitle_format_ebu3264.h"
#include "../../src/ui_services.h"

#include <libaegisub/charset_conv.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>

#include <clocale>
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

class StlWriter final : public Ebu3264SubtitleFormat {
	public:
	EbuExportSettings settings{"Subtitle Format/EBU STL"};
	[[nodiscard]] std::optional<EbuExportSettings> GetExportSettings() const override { return settings; }
};

TEST_F(SubtitleOutput, StlDecodesEachEscapeBeforeSplittingWordsAndRows) {
	StlWriter writer;
	auto path = dir / "escapes.stl";
	auto& row = Add(0, 1000, R"(A\hB C\hD\NE \NF)");
	writer.WriteFile(&file, path, {}, {}, {});
	auto data = Read(path);
	ASSERT_EQ(1024 + 128, data.size());
	std::string expected = "A B C D\x8a" "E \x8a" "F\x8f";
	EXPECT_EQ(expected, data.substr(1040, expected.size()));
	EXPECT_EQ(R"(A\hB C\hD\NE \NF)", row.Text.get());
}

TEST_F(SubtitleOutput, StlComposedRowsStartAtEachSourcesScriptWrapMode) {
	StlWriter writer;
	auto path = dir / "overlap.stl";
	file.SetScriptInfo("WrapStyle", "0");
	Add(0, 2000, R"(A\nB)");
	Add(1000, 3000, R"({\q2}C\nD)");
	writer.WriteFile(&file, path, {}, {}, {});
	auto data = Read(path);
	ASSERT_EQ(1024 + 3 * 128, data.size());
	EXPECT_EQ("C\x8a" "D\x8a" "A B\x8f", data.substr(1040 + 128, 8));
}

TEST_F(SubtitleOutput, StlSoftBreakUsesScriptAndInlineWrapModeAtTheEscape) {
	StlWriter writer;
	auto path = dir / "wrap.stl";
	Add(0, 1000, R"(A\nB{\q2}C\nD{\q1}E\nF{\q}G\nH)");
	for (int wrap : {1, 2}) {
		SCOPED_TRACE(wrap);
		file.SetScriptInfo("WrapStyle", std::to_string(wrap));
		writer.WriteFile(&file, path, {}, {}, {});
		char separator = wrap == 2 ? '\x8a' : ' ';
		std::string expected = std::string("A") + separator + "BC\x8a" "DE FG" + separator + "H\x8f";
		EXPECT_EQ(expected, Read(path).substr(1040, expected.size()));
	}
}

TEST_F(SubtitleOutput, StlSoftBreakUsesPaddedAndParenthesizedWrapCommands) {
	StlWriter writer;
	auto path = dir / "wrap-commands.stl";
	file.SetScriptInfo("WrapStyle", "0");
	Add(0, 1000, R"({\ q2}A\nB{\q2(0)}C\nD{\q(,2)}E\nF)");
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ("A\x8a" "BC DE\x8a" "F\x8f", Read(path).substr(1040, 10));
}

TEST_F(SubtitleOutput, StlIgnoresWrapInsideTransformAfterNestedClip) {
	StlWriter writer;
	auto path = dir / "wrap-transform.stl";
	file.SetScriptInfo("WrapStyle", "0");
	Add(0, 1000, R"({\t(0,100,\clip(0,0,10,10)\q2)}A\nB{\q2}C\nD)");
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ("A BC\x8a" "D\x8f", Read(path).substr(1040, 7));
}

TEST_F(SubtitleOutput, StlCountsOnlyEncodableSubtitles) {
	StlWriter writer;
	auto path = dir / "out.stl";
	Add(0, 1000, "{comment}");
	Add(1000, 2000, "{\\an7}");
	Add(2000, 3000, "{\\p1}m 0 0 l 1 1");
	Add(3000, 4000, "Visible");
	writer.WriteFile(&file, path, {}, {}, {});
	auto data = Read(path);
	ASSERT_EQ(1024 + 128, data.size());
	EXPECT_EQ("    1    1", data.substr(238, 10));
	EXPECT_EQ(0, data[1025]);
	EXPECT_EQ("Visible", data.substr(1040, 7));
}

TEST_F(SubtitleOutput, StlEmptyOutputUsesOneBlankSubtitle) {
	StlWriter writer;
	auto path = dir / "blank.stl";
	auto check = [&] {
		writer.WriteFile(&file, path, {}, {}, {});
		auto data = Read(path);
		ASSERT_EQ(1024 + 128, data.size());
		EXPECT_EQ("    1    1", data.substr(238, 10));
		EXPECT_EQ(' ', data[1040]);
	};
	check();
	Add(0, 1000, "hidden").Comment = true;
	check();
	Add(1000, 2000, "{\\i1}");
	Add(2000, 3000, "{comment}");
	check();
}

TEST_F(SubtitleOutput, StlCountsExtensionBlocksSeparately) {
	StlWriter writer;
	writer.settings.max_line_length = 150;
	auto path = dir / "long.stl";
	Add(0, 1000, std::string(120, 'x'));
	writer.WriteFile(&file, path, {}, {}, {});
	auto data = Read(path);
	ASSERT_EQ(1024 + 2 * 128, data.size());
	EXPECT_EQ("    2    1", data.substr(238, 10));
	EXPECT_EQ(std::string(8, 'x'), data.substr(1040 + 128, 8));
}

TEST_F(SubtitleOutput, StlFullTextBlockNeedsSeparateTerminator) {
	StlWriter writer;
	writer.settings.max_line_length = 112;
	auto path = dir / "full.stl";
	Add(0, 1000, std::string(112, 'x'));
	writer.WriteFile(&file, path, {}, {}, {});
	auto const data = Read(path);
	ASSERT_EQ(1024 + 2 * 128, data.size());
	EXPECT_EQ(0, data[1024 + 3]);
	EXPECT_EQ(255, static_cast<unsigned char>(data[1024 + 128 + 3]));
	EXPECT_EQ(std::string(112, '\x8f'), data.substr(1040 + 128));
}

TEST_F(SubtitleOutput, StlReservesFinalBlockNumberForTerminator) {
	StlWriter writer;
	writer.settings.text_encoding = EbuExportSettings::utf8;
	writer.settings.max_line_length = 28672;
	auto path = dir / "limit.stl";
	Add(0, 1000, std::string(28671, 'x'));
	writer.WriteFile(&file, path, {}, {}, {});
	auto const data = Read(path);
	ASSERT_EQ(1024 + 256 * 128, data.size());
	for (int i = 0; i < 256; ++i)
		EXPECT_EQ(i, static_cast<unsigned char>(data[1024 + i * 128 + 3]));
	EXPECT_EQ("x\x8f", data.substr(data.size() - 2));
}

TEST_F(SubtitleOutput, StlRejectsUnnumberableBlockBeforeReplacingFile) {
	StlWriter writer;
	writer.settings.text_encoding = EbuExportSettings::utf8;
	writer.settings.max_line_length = 28672;
	auto path = dir / "existing.stl";
	std::ofstream(path) << "original";
	// The last UTF-8 character fills byte 28672 despite the lower character count.
	Add(0, 1000, std::string(28670, 'x') + "\xc3\xa9");
	EXPECT_THROW(writer.WriteFile(&file, path, {}, {}, {}), Ebu3264SubtitleFormat::ConversionFailed);
	EXPECT_EQ("original", Read(path));
}

TEST_F(SubtitleOutput, StlAlignmentRows) {
	StlWriter writer;
	writer.settings.translate_alignments = true;
	auto path = dir / "rows.stl";
	for (int i = 1; i <= 9; ++i)
		Add(i * 1000, (i + 1) * 1000, "{\\an" + std::to_string(i) + "}X");
	for (auto standard : {EbuExportSettings::DSC_Open, EbuExportSettings::DSC_Level1}) {
		writer.settings.display_standard = standard;
		writer.WriteFile(&file, path, {}, {}, {});
		auto data = Read(path);
		ASSERT_EQ(1024 + 9 * 128, data.size());
		int top = standard == EbuExportSettings::DSC_Open ? 0 : 1;
		int bottom = standard == EbuExportSettings::DSC_Open ? 99 : 23;
		for (int col = 0; col < 3; ++col) {
			auto vp = [&](int row) { return data[1024 + 128 * (row * 3 + col) + 13]; };
			EXPECT_EQ(bottom, vp(0));
			EXPECT_GT(vp(1), top);
			EXPECT_LT(vp(1), bottom);
			EXPECT_EQ(top, vp(2));
		}
	}
}

TEST_F(SubtitleOutput, StlUsesOneAlignmentSlotPerSourceEvent) {
	StlWriter writer;
	writer.settings.translate_alignments = true;
	writer.settings.display_standard = EbuExportSettings::DSC_Open;
	auto path = dir / "alignment.stl";
	Add(0, 2000, R"({\an7}A{\a3}B)");
	Add(1000, 3000, R"({\a3\an7}C)");
	Add(3000, 4000, R"({\alpha&H00&\an(,9)\an1}D)");
	writer.WriteFile(&file, path, {}, {}, {});
	auto data = Read(path);
	ASSERT_EQ(1024 + (4 * 128), data.size());
	// Each TTI record stores the vertical row and justification at offsets 13 and 14.
	auto check = [&](size_t record, int row, int justification) {
		SCOPED_TRACE(record);
		auto const offset = 1024 + (record * 128);
		EXPECT_EQ(row, data[offset + 13]);
		EXPECT_EQ(justification, data[offset + 14]);
	};
	check(0, 0, 1);
	check(1, 0, 1); // The earlier source follows C in the composed cue and supplies its own slot.
	check(2, 99, 3);
	check(3, 0, 3);
}

TEST_F(SubtitleOutput, StlCentersMultilineCaptionsWithinTheDisplay) {
	StlWriter writer;
	auto path = dir / "multiline.stl";
	Add(0, 1000, R"({\an5}one\Ntwo\Nthree)");
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ(49, Read(path).at(1024 + 13));
	writer.settings.display_standard = EbuExportSettings::DSC_Level1;
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ(11, Read(path).at(1024 + 13));
}

std::string SrtCueBytes(std::string const& body) {
#ifdef _WIN32
	return "1\r\n00:00:00,000 --> 00:00:01,000\r\n" + body + "\r\n\r\n";
#else
	return "1\n00:00:00,000 --> 00:00:01,000\n" + body + "\n\n";
#endif
}

TEST_F(SubtitleOutput, SrtUtf8NamesPreserveExactBytes) {
	auto path = dir / "out.srt";
	auto const *text = "\xe4\xb8\xad\xe6\x96\x87\xf0\x9f\x98\x80";
	Add(0, 1000, text);
	for (auto const *encoding : {"UTF-8", "utf-8", "Unicode (UTF-8)"}) {
		SCOPED_TRACE(encoding);
		std::ofstream(path) << "original";
		SubtitleFormat::GetWriter(path)->ExportFile(&file, path, {}, encoding);
		EXPECT_EQ("\xef\xbb\xbf" + SrtCueBytes(text), Read(path));
	}
}

#ifdef _MSC_VER
TEST_F(SubtitleOutput, SrtLocalUsesTheLocaleCodePage) {
	// A UTF-8 system locale would hide a mistaken fallback to the default encoding.
	std::string const previous = std::setlocale(LC_CTYPE, nullptr);
	auto const mode = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
	ASSERT_NE(-1, mode);
	auto restore = agi::make_scope_exit([&] {
		std::setlocale(LC_CTYPE, previous.c_str());
		_configthreadlocale(mode);
	});
	ASSERT_NE(nullptr, std::setlocale(LC_CTYPE, ".1252"));

	auto path = dir / "out.srt";
	Add(0, 1000, "caf\xc3\xa9");
	SubtitleFormat::GetWriter(path)->ExportFile(&file, path, {}, "Local");
	EXPECT_EQ(SrtCueBytes("caf\xe9"), Read(path));
}
#endif

TEST_F(SubtitleOutput, SrtSubstitutesUnrepresentableCharacters) {
	auto path = dir / "out.srt";
	auto const *writer = SubtitleFormat::GetWriter(path);
	auto& line = Add(0, 1000, "\xe4\xb8\xad\xe6\x96\x87");
	writer->ExportFile(&file, path, {}, "ISO-8859-1");
	EXPECT_EQ(SrtCueBytes("??"), Read(path));

	line.Text = "A\\B\xe2\x98\x83";
	writer->ExportFile(&file, path, {}, "Japanese (Shift_JIS)");
	EXPECT_EQ(SrtCueBytes("A\\B?"), Read(path));
}

TEST_F(SubtitleOutput, SrtRejectsMalformedUtf8BeforePublishing) {
	auto path = dir / "out.srt";
	auto const *writer = SubtitleFormat::GetWriter(path);
	auto& line = Add(0, 1000, "");
	for (auto const *text : {"bad\xff", "bad\xe2\x82"}) {
		line.Text = text;
		std::ofstream(path) << "original";
		EXPECT_THROW(writer->ExportFile(&file, path, {}, "Unicode (UTF-8)"), agi::charset::BadInput);
		EXPECT_EQ("original", Read(path));
		writer->ExportFile(&file, path, {}, "UTF-8");
		EXPECT_EQ("\xef\xbb\xbf" + SrtCueBytes(text), Read(path));
	}
}

TEST_F(SubtitleOutput, SrtPreservesMillisecondGapsAndOverlaps) {
	Add(1004, 2000, "A");
	Add(0, 1001, "A");
	Add(2000, 3000, "A");
	Add(3004, 4000, "B");
	Add(3001, 3008, "C");
	auto text = Srt();
	EXPECT_NE(std::string::npos, text.find("00:00:00,000 --> 00:00:01,001\nA"));
	EXPECT_NE(std::string::npos, text.find("00:00:01,004 --> 00:00:03,000\nA"));
	EXPECT_NE(std::string::npos, text.find("00:00:03,001 --> 00:00:03,004\nC"));
	EXPECT_NE(std::string::npos, text.find("00:00:03,004 --> 00:00:03,008\nB\nC"));
}

TEST_F(SubtitleOutput, SrtClosesFormattingAtSourceBoundaries) {
	Add(0, 2000, "A");
	Add(1000, 3000, "{\\i1}B");
	Add(1500, 1700, "{\\b1}C");
	auto text = Srt();
	EXPECT_NE(std::string::npos, text.find("<i>B</i>\nA"));
	EXPECT_NE(std::string::npos, text.find("<b>C</b>\n<i>B</i>\nA"));
	EXPECT_NE(std::string::npos, text.find("00:00:02,000 --> 00:00:03,000\n<i>B</i>"));
}

TEST_F(SubtitleOutput, UnsharedTailKeepsItsStyle) {
	Add(0, 2000, "A").Style = "First";
	Add(1000, 3000, "B").Style = "Second";
	SubtitleFormat::RecombineOverlaps(file);
	ASSERT_EQ(3u, file.Events.size());
	EXPECT_EQ("Second", file.Events.back().Style.get());
}

TEST_F(SubtitleOutput, DrawingProjectionOmitsOnlyTheRenderedDrawing) {
	file.LoadDefault(false);
	Add(0, 1000, R"(A{\p0(1)}m 1 2 l 3 4{\p2(0)}B)");
	EXPECT_NE(std::string::npos, Srt().find("00:00:00,000 --> 00:00:01,000\nAB"));
	StlWriter writer;
	auto path = dir / "drawing.stl";
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ("AB\x8f", Read(path).substr(1040, 3));
}

TEST_F(SubtitleOutput, EmphasisKeepsTheFirstNonemptySlotBeforeTrailingText) {
	file.LoadDefault(false);
	Add(0, 1000, R"({\b(,1)\i0(,1)note\s(,1)\u0(,1)note}A{\r}B)");
	EXPECT_NE(std::string::npos, Srt().find("<b><i><s><u>A</u></s></i></b>B"));
	StlWriter writer;
	auto path = dir / "slots.stl";
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ("\x82\x80" "A\x83\x81" "B\x8f", Read(path).substr(1040, 7));
}

TEST_F(SubtitleOutput, ParenthesizedEmphasisUsesTheRenderedArgument) {
	file.LoadDefault(false);
	Add(0, 1000, R"({\b0(1)\i0(1)\s0(1)\u0(1)}A{\r}B)");
	EXPECT_NE(std::string::npos, Srt().find("<b><i><s><u>A</u></s></i></b>B"));
	StlWriter writer;
	auto path = dir / "parentheses.stl";
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ("\x82\x80" "A\x83\x81" "B\x8f", Read(path).substr(1040, 7));
}

TEST_F(SubtitleOutput, StaticFormattingFollowsNamedAndBareResets) {
	file.LoadDefault(false);
	auto style = std::make_unique<AssStyle>();
	style->name = "Alt";
	style->italic = true;
	style->underline = true;
	file.Styles.push_back(*style.release());
	auto& line = Add(0, 1000, R"(A{\ rAlt}B{\i0}C{\r}D)");
	EXPECT_NE(std::string::npos, Srt().find("A<i><u>B</u></i><u>C</u>D"));
	StlWriter writer;
	auto path = dir / "emphasis.stl";
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ("A\x82\x80" "B\x81" "C\x83" "D\x8f", Read(path).substr(1040, 9));
	EXPECT_EQ(R"(A{\ rAlt}B{\i0}C{\r}D)", line.Text.get());
}

TEST_F(SubtitleOutput, TranStationUsesVisibleItalicsBeforeStrippingCommands) {
	auto sink = std::make_shared<FpsChoice>();
	sink->choice = 3;
	auto path = dir / "formatted.transtation.txt";
	Add(0, 1000, R"(A{\i1}B{\i0}C)");
	Add(1000, 2000, R"(literal\i1)");
	Add(2000, 3000, R"({\i1\p1}m 0 0{\p0\i0}D)");
	Add(4000, 5000, R"(E{\i1}\N\h{\i0}F)");
	SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8", sink);
	auto text = Read(path);
	std::erase(text, '\r');
	EXPECT_NE(std::string::npos, text.find("SUB[0 I 00:00:00:00>00:00:00:23]\nABC"));
	EXPECT_NE(std::string::npos, text.find("SUB[0 N 00:00:01:00>00:00:01:23]\nliteral\\i1"));
	EXPECT_NE(std::string::npos, text.find("SUB[0 N 00:00:02:00>00:00:03:00]\nD"));
	EXPECT_NE(std::string::npos, text.find("SUB[0 N 00:00:04:00>00:00:05:00]\nE\n F"));
}

TEST_F(SubtitleOutput, ComposedFormattingResetsToTheSourceEventStyle) {
	file.LoadDefault(false);
	auto style = std::make_unique<AssStyle>();
	style->name = "Alt";
	style->italic = true;
	file.Styles.push_back(*style.release());
	Add(0, 2000, "A");
	Add(1000, 3000, R"({\i0}B{\r}C)").Style = "Alt";
	EXPECT_NE(std::string::npos, Srt().find("B<i>C</i>\nA"));
	StlWriter writer;
	auto path = dir / "composed.stl";
	writer.WriteFile(&file, path, {}, {}, {});
	EXPECT_EQ("B\x80" "C\x8a" "A\x8f", Read(path).substr(1040 + 128, 6));
	auto sink = std::make_shared<FpsChoice>();
	sink->choice = 3;
	path = dir / "composed.transtation.txt";
	SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8", sink);
	auto text = Read(path);
	std::erase(text, '\r');
	EXPECT_NE(std::string::npos, text.find("SUB[0 I 00:00:01:00>00:00:01:23]\nBC\nA"));
}

TEST_F(SubtitleOutput, ComposedCuesKeepDistinctSourcesAcrossTouchingIntervals) {
	Add(0, 3000, "A");
	Add(0, 1001, "B").Style = "Alt";
	Add(1001, 3000, "B");
	Add(1500, 2000, "C");
	auto cues = SubtitleFormat::FormattedCues(file);
	ASSERT_EQ(4U, cues.size());
	auto it = cues.begin();
	EXPECT_EQ(1001, it->end);
	EXPECT_EQ("Alt", it->sources.front()->Style.get());
	++it;
	EXPECT_EQ(1001, it->start);
	EXPECT_EQ("Default", it->sources.front()->Style.get());
	++it;
	EXPECT_EQ(R"(C\NB\NA)", it->Text());
	EXPECT_EQ(R"(B\NA)", cues.back().Text());
}

TEST_F(SubtitleOutput, OverlapHonorsSourceStyles) {
	file.LoadDefault(false);
	auto style = std::make_unique<AssStyle>();
	style->name = "Emphasis";
	style->underline = true;
	file.Styles.push_back(*style.release());
	Add(0, 2000, "A");
	Add(1000, 3000, "B").Style = "Emphasis";
	EXPECT_NE(std::string::npos, Srt().find("<u>B</u>\nA"));
	StlWriter writer;
	auto path = dir / "styles.stl";
	writer.WriteFile(&file, path, {}, {}, {});
	auto data = Read(path);
	ASSERT_EQ(1024 + 3 * 128, data.size());
	// Underline on, B, row break, A with default formatting.
	EXPECT_EQ("\x82"
			  "B"
			  "\x8a"
			  "A",
			  data.substr(1040 + 128, 4));
	EXPECT_EQ("\x82"
			  "B",
			  data.substr(1040 + 256, 2));
}

TEST_F(SubtitleOutput, MillisecondBoundariesAndMergeConditions) {
	SubtitleFormat::RecombineOverlaps(file);
	SubtitleFormat::MergeIdentical(file);
	EXPECT_TRUE(file.Events.empty());
	Add(1000, 2000, "B");
	Add(0, 1001, "A");
	Add(2001, 3000, "B");
	Add(3005, 4000, "B");
	Add(4000, 5000, "B").Style = "Second";
	Add(5000, 6000, "B").Style = "Second";
	SubtitleFormat::RecombineOverlaps(file);
	SubtitleFormat::MergeIdentical(file);
	ASSERT_EQ(6u, file.Events.size());
	auto it = std::next(file.Events.begin());
	EXPECT_EQ(1000, it->Start.GetMillisecond());
	EXPECT_EQ(1001, it->End.GetMillisecond());
	EXPECT_EQ("B\\NA", it->Text.get());
	EXPECT_EQ(4000, file.Events.back().Start.GetMillisecond());
	EXPECT_EQ(6000, file.Events.back().End.GetMillisecond());
}

TEST_F(SubtitleOutput, PlainTextWriterBoundaries) {
	auto sink = std::make_shared<FpsChoice>();
	sink->choice = 3; // 25 fps
	Add(0, 1000, "A\\n\\NB");
	Add(0, 1000, "C");
	Add(1000, 2000, "D");
	auto write = [&](char const *name) {
		auto path = dir / name;
		SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8", sink);
		auto text = Read(path);
		std::erase(text, '\r');
		return text;
	};
	EXPECT_NE(std::string::npos, write("out.srt").find("C\nA\n\nB"));
	EXPECT_NE(std::string::npos, write("out.sub").find("{0}{24}C|A|B\n{25}{49}D"));
	EXPECT_NE(std::string::npos, write("out.encore.txt").find("1 00:00:00:00 00:00:01:00 C\nA\nB"));
	// The inclusive end is projected from the preceding frame's midpoint.
	EXPECT_NE(std::string::npos, write("out.transtation.txt").find("SUB[0 N 00:00:00:00>00:00:00:23]\nC\nA\nB"));
	EXPECT_NE(std::string::npos, write("out.ttxt").find("sampleTime=\"00:00:02.000\""));
	auto style = std::make_unique<AssStyle>();
	style->name = "Top";
	style->italic = true;
	style->alignment = 7;
	file.Styles.push_back(*style.release());
	file.Events.front().Style = "Top";
	EXPECT_NE(std::string::npos, write("styled.transtation.txt").find("SUB[9LI 00:00:00:00>00:00:00:23]"));
}

TEST_F(SubtitleOutput, MissingReferenceDoesNotResolveToNextDefinition) {
	auto& line = Add(0, 1000, "caption");
	file.Extradata.push_back({.id = 2, .key = "lua", .value = "unrelated"});
	line.ExtradataIds = std::vector<uint32_t>{1};
	EXPECT_TRUE(file.GetExtradata(line.ExtradataIds).empty());
	file.CleanExtradata();
	EXPECT_TRUE(line.ExtradataIds.get().empty());
	EXPECT_TRUE(file.Extradata.empty());
}

#ifdef _MSC_VER
TEST_F(SubtitleOutput, AssRoundTripPreservesDecimalFieldsUnderCommaLocale) {
	auto const mode = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
	ASSERT_NE(-1, mode);
	std::string const previous = std::setlocale(LC_NUMERIC, nullptr);
	auto restore = agi::make_scope_exit([&] {
		std::setlocale(LC_NUMERIC, previous.c_str());
		_configthreadlocale(mode);
	});
	ASSERT_NE(nullptr, std::setlocale(LC_NUMERIC, "de-DE"));
	ASSERT_STREQ(",", std::localeconv()->decimal_point);

	auto const path = dir / agi::fs::PathFromString("字幕-Ä.ass");
	file.SetScriptInfo("ScriptType", "v4.00+");
	auto style = std::make_unique<AssStyle>();
	style->fontsize = 24.5;
	style->UpdateData();
	file.Styles.push_back(*style.release());
	Add(1230, 4560, "字幕 Straße");
	SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8");
	EXPECT_NE(std::string::npos, Read(path).find(",24.5,"));

	AssFile parsed;
	SubtitleFormat::GetReader(path, "UTF-8")->ReadFile(&parsed, path, {}, "UTF-8", {});
	ASSERT_EQ(1u, parsed.Styles.size());
	EXPECT_DOUBLE_EQ(24.5, parsed.Styles.front().fontsize);
	ASSERT_EQ(1u, parsed.Events.size());
	EXPECT_EQ(1230, parsed.Events.front().Start.GetMillisecond());
	EXPECT_EQ(4560, parsed.Events.front().End.GetMillisecond());
	EXPECT_EQ("字幕 Straße", parsed.Events.front().Text.get());
}
#endif

TEST_F(SubtitleOutput, AssExportOmitsOnlyStructuredReferences) {
	auto& line = Add(0, 1000, "filtered {=42}");
	line.ExtradataIds = std::vector<uint32_t>{file.AddExtradata("lua", "value")};
	auto path = dir / "delivery.ass";
	SubtitleFormat::GetWriter(path)->ExportFile(&file, path, {}, "UTF-8");
	auto text = Read(path);
	EXPECT_EQ(std::string::npos, text.find("[Aegisub Extradata]"));
	EXPECT_NE(std::string::npos, text.find(",filtered {=42}"));
	EXPECT_EQ(&line, &file.Events.front());
	EXPECT_EQ(1u, line.ExtradataIds.get().size());
}

TEST_F(SubtitleOutput, InspectReportsLookupAndReadFailures) {
	std::ofstream(dir / "bad.srt") << "invalid\n";
	std::ofstream(dir / "fps.sub") << "{10}{30}Hello\n";
	for (auto name : {"unknown.xyz", "missing.sub", "bad.srt", "fps.sub"}) {
		SCOPED_TRACE(name);
		auto result = aegisub::ass_info_service::Inspect({.subtitle_path = dir / name, .encoding = "UTF-8"});
		EXPECT_FALSE(result.snapshot);
		EXPECT_FALSE(result.error.empty());
	}
}

TEST_F(SubtitleOutput, MissingFormatImplementationFailsClosed) {
	SubtitleFormat format("Incomplete");
	auto path = dir / "out.fake";
	EXPECT_THROW(format.ReadFile(&file, path, {}, "UTF-8", {}), UnknownSubtitleFormatError);
	EXPECT_THROW(format.WriteFile(&file, path, {}), UnknownSubtitleFormatError);
	EXPECT_FALSE(std::filesystem::exists(path));
	std::ofstream(path) << "original";
	EXPECT_THROW(format.ExportFile(&file, path, {}, "UTF-8"), UnknownSubtitleFormatError);
	EXPECT_EQ("original", Read(path));
}

TEST_F(SubtitleOutput, InPlaceSaveProtectsEventFields) {
	auto& line = Add(0, 1000, "caption");
	for (auto name : {"out.srt", "out.sub", "out.ttxt", "out.stl", "out.encore.txt", "out.transtation.txt", "out.ssa"}) {
		SCOPED_TRACE(name);
		auto writer = SubtitleFormat::GetWriter(name);
		bool ssa = std::string_view(name) == "out.ssa";
		EXPECT_TRUE(writer->CanSaveInPlace(&file));
		line.Actor = "Actor";
		EXPECT_EQ(ssa, writer->CanSaveInPlace(&file));
		line.Actor = "";
		line.Effect = "effect";
		EXPECT_EQ(ssa, writer->CanSaveInPlace(&file));
		line.Effect = "";
		line.Margin[2] = 10;
		EXPECT_EQ(ssa, writer->CanSaveInPlace(&file));
		line.Margin[2] = 0;
		line.Text = "";
		EXPECT_EQ(ssa, writer->CanSaveInPlace(&file));
		line.Text = "caption";
		line.Layer = 1;
		EXPECT_FALSE(writer->CanSaveInPlace(&file));
		line.Layer = 0;
		line.ExtradataIds = std::vector<uint32_t>{file.AddExtradata("lua", "value")};
		EXPECT_FALSE(writer->CanSaveInPlace(&file));
		EXPECT_TRUE(SubtitleFormat::GetWriter("out.ass")->CanSaveInPlace(&file));
		line.ExtradataIds = std::vector<uint32_t>{};
	}
}

TEST_F(SubtitleOutput, TimingAndWriterCapabilitiesAreIndependent) {
	Add(0, 1001, "same");
	Add(1000, 2000, "same");
	Add(2000, 3003, "same");
	for (auto name : {"out.ass", "out.ssa", "out.srt", "out.sub", "out.ttxt", "out.stl", "out.encore.txt", "out.transtation.txt"}) {
		SCOPED_TRACE(name);
		auto writer = SubtitleFormat::GetWriter(name);
		EXPECT_TRUE(writer->CanSaveInPlace(&file));
		auto ext = std::filesystem::path(name).extension();
		EXPECT_EQ(ext == ".ass" || ext == ".ssa" || ext == ".srt", writer->SupportsBackgroundWriting());
	}
	EXPECT_FALSE(SubtitleFormat::GetWriter("out.txt")->CanSaveInPlace(&file));
	for (auto name : {"in.mkv", "in.mka", "in.mks"})
		EXPECT_THROW(SubtitleFormat::GetWriter(name), UnknownSubtitleFormatError);
}

TEST_F(SubtitleOutput, CommentRequiresExplicitLossyExport) {
	auto& line = Add(0, 1000, "hidden");
	Add(1000, 2000, "visible");
	for (auto name : {"out.srt", "out.sub", "out.ttxt", "out.stl"}) {
		auto writer = SubtitleFormat::GetWriter(name);
		line.Comment = false;
		EXPECT_TRUE(writer->CanSaveInPlace(&file));
		line.Comment = true;
		EXPECT_FALSE(writer->CanSaveInPlace(&file));
	}
	auto text = Srt();
	EXPECT_EQ(std::string::npos, text.find("hidden"));
	EXPECT_NE(std::string::npos, text.find("visible"));
}
} // namespace
