#include <main.h>

#include "../../src/subtitle_clipboard.h"
#include "../../src/subtitle_grid_folding.h"

#include <libaegisub/vfr.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
namespace clipboard = aegisub::subtitle_clipboard;

class subtitle_clipboard : public ::testing::Test {
	protected:
	AssFile file;
	agi::vfr::Framerate fps = agi::vfr::Framerate(25.0);

	AssDialogue *AddLine(std::string text, int start = 1234, int end = 5678) {
		auto line = std::make_unique<AssDialogue>();
		line->Row = static_cast<int>(file.Events.size());
		line->Text = std::move(text);
		line->Start = start;
		line->End = end;
		file.Events.push_back(*line);
		return line.release();
	}

	static std::vector<std::string> Values(AssFile const& source, AssDialogue const& line, std::string const& key) {
		std::vector<std::string> values;
		for (auto const& entry : source.GetExtradata(line.ExtradataIds.get())) {
			if (entry.key == key)
				values.push_back(entry.value);
		}
		return values;
	}
};
}

TEST_F(subtitle_clipboard, copy_keeps_v1_formats_exact_milliseconds_and_legacy_text_without_mutating_source) {
	auto *first = AddLine("{\\b1}字幕", 1234, 5678);
	first->Layer = 2;
	first->Style = "Alt";
	first->Actor = "Speaker";
	first->Margin = {1, 2, 3};
	first->Effect = "effect";
	auto *second = AddLine("second", 18, 19);
	second->Comment = true;
	int commits = 0;
	auto observer = agi::signal::Connection(file.AddCommitListener([&](int, AssDialogue const *) { ++commits; }));

	auto data = clipboard::Copy(file, {first, second}, fps);

	EXPECT_STREQ("AegisubInternalDialogueExactMsV1", clipboard::ExactFormat);
	EXPECT_STREQ("AegisubInternalDialogueFoldingV1", clipboard::FoldingFormat);
	EXPECT_EQ("Dialogue: 2,0:00:01.23,0:00:05.68,Alt,Speaker,1,2,3,effect,{\\b1}字幕\r\nComment: 0,0:00:00.02,0:00:00.02,Default,,0,0,0,,second", data.text);
	EXPECT_EQ("Dialogue: 2,0:00:01.234,0:00:05.678,Alt,Speaker,1,2,3,effect,{\\b1}字幕\r\nComment: 0,0:00:00.018,0:00:00.019,Default,,0,0,0,,second", data.exact);
	EXPECT_TRUE(data.folds.empty());
	EXPECT_EQ(2U, file.Events.size());
	EXPECT_EQ(first, &file.Events.front());
	EXPECT_EQ(second, &file.Events.back());
	EXPECT_EQ(1234, first->Start.GetMillisecond());
	EXPECT_EQ(19, second->End.GetMillisecond());
	EXPECT_EQ(0, commits);

	auto pasted = clipboard::PreparePaste(file, data);
	ASSERT_EQ(2U, pasted.lines.size());
	EXPECT_EQ(1234, pasted.lines[0]->Start.GetMillisecond());
	EXPECT_EQ(5678, pasted.lines[0]->End.GetMillisecond());
	EXPECT_EQ(18, pasted.lines[1]->Start.GetMillisecond());
	EXPECT_EQ(19, pasted.lines[1]->End.GetMillisecond());
	EXPECT_TRUE(pasted.lines[1]->Comment);
	EXPECT_NE(first->Id, pasted.lines[0]->Id);
	EXPECT_NE(second->Id, pasted.lines[1]->Id);
	EXPECT_FALSE(pasted.lines[0]->is_linked());
	EXPECT_EQ(2U, clipboard::CountPasteLines(data));

	data.exact.clear();
	auto legacy = clipboard::PreparePaste(file, data);
	ASSERT_EQ(2U, legacy.lines.size());
	EXPECT_EQ(1230, legacy.lines[0]->Start.GetMillisecond());
	EXPECT_EQ(5680, legacy.lines[0]->End.GetMillisecond());
	EXPECT_EQ(20, legacy.lines[1]->Start.GetMillisecond());
	EXPECT_EQ(20, legacy.lines[1]->End.GetMillisecond());
}

TEST_F(subtitle_clipboard, plain_text_trims_rows_skips_crlf_tokens_and_retains_whitespace_row) {
	clipboard::Data data{.text = "\r\n  first  \r\n\r\n \t \rsecond\n字幕\r\n"};

	auto pasted = clipboard::PreparePaste(file, data);

	ASSERT_EQ(4U, pasted.lines.size());
	EXPECT_EQ("first", pasted.lines[0]->Text.get());
	EXPECT_EQ("", pasted.lines[1]->Text.get());
	EXPECT_EQ("second", pasted.lines[2]->Text.get());
	EXPECT_EQ("字幕", pasted.lines[3]->Text.get());
	for (auto const& line : pasted.lines) {
		EXPECT_EQ(0, line->Start.GetMillisecond());
		EXPECT_EQ(0, line->End.GetMillisecond());
		EXPECT_EQ("Default", line->Style.get());
		EXPECT_FALSE(line->Comment);
		EXPECT_FALSE(line->is_linked());
	}
	EXPECT_EQ(4U, clipboard::CountPasteLines(data));
	EXPECT_TRUE(file.Events.empty());
	EXPECT_TRUE(file.Extradata.empty());
}

TEST_F(subtitle_clipboard, malformed_exact_payload_discards_partial_parse_and_uses_text_rows) {
	clipboard::Data data{
		.text = " plain \r\nDialogue: 3,0:00:01.20,0:00:02.30,Alt,Actor,1,2,3,Effect,legacy\r\nDialogue: broken",
		.exact = "Dialogue: 0,0:00:01.234,0:00:02.345,Default,,0,0,0,,must not survive\r\nnot ASS",
		.folds = "0 1 1\n"};

	auto pasted = clipboard::PreparePaste(file, data);

	ASSERT_EQ(3U, pasted.lines.size());
	EXPECT_EQ("plain", pasted.lines[0]->Text.get());
	EXPECT_EQ("legacy", pasted.lines[1]->Text.get());
	EXPECT_EQ(1200, pasted.lines[1]->Start.GetMillisecond());
	EXPECT_EQ(2300, pasted.lines[1]->End.GetMillisecond());
	EXPECT_EQ(3, pasted.lines[1]->Layer);
	EXPECT_EQ("Actor", pasted.lines[1]->Actor.get());
	EXPECT_EQ("Dialogue: broken", pasted.lines[2]->Text.get());
	EXPECT_EQ(0, pasted.lines[2]->End.GetMillisecond());
	EXPECT_TRUE(pasted.folds.empty());
	EXPECT_EQ(3U, clipboard::CountPasteLines(data));
	EXPECT_TRUE(file.Extradata.empty());
}

TEST_F(subtitle_clipboard, exact_payload_skips_whitespace_rows_and_takes_precedence_over_text) {
	clipboard::Data data{
		.text = "ignored\ntext\nrows",
		.exact = " \r\nDialogue: 0,0:00:01.234,0:00:02.345,Default,,0,0,0,,exact\r\n \t \r\nComment: 1,0:00:03.456,0:00:04.567,Alt,,0,0,0,,comment \r\n"};

	auto pasted = clipboard::PreparePaste(file, data, true, true);

	ASSERT_EQ(2U, pasted.lines.size());
	EXPECT_EQ("exact", pasted.lines[0]->Text.get());
	EXPECT_EQ(2345, pasted.lines[0]->End.GetMillisecond());
	EXPECT_EQ("comment", pasted.lines[1]->Text.get());
	EXPECT_TRUE(pasted.lines[1]->Comment);
	EXPECT_EQ(3456, pasted.lines[1]->Start.GetMillisecond());
	EXPECT_EQ(2U, clipboard::CountPasteLines(data));
}

TEST_F(subtitle_clipboard, dialogue_only_mode_preserves_textbox_fallback_and_accepts_complete_ass) {
	for (auto const& text : {"plain text", "Dialogue: broken", "Dialogue: 0,0:00:01.20,0:00:02.30,Default,,0,0,0,,valid\nplain"}) {
		SCOPED_TRACE(text);
		auto pasted = clipboard::PreparePaste(file, {.text = text}, true, true);
		EXPECT_TRUE(pasted.lines.empty());
		EXPECT_TRUE(pasted.folds.empty());
	}
	clipboard::Data data{
		.text = "Dialogue: 0,0:00:01.20,0:00:02.30,Default,,0,0,0,,valid\nComment: 0,0:00:03.40,0:00:04.50,Default,,0,0,0,,also valid",
		.exact = "malformed exact",
		.folds = "0 1 1\n"};
	auto pasted = clipboard::PreparePaste(file, data, true, true);
	ASSERT_EQ(2U, pasted.lines.size());
	EXPECT_EQ("valid", pasted.lines[0]->Text.get());
	EXPECT_EQ("also valid", pasted.lines[1]->Text.get());
	EXPECT_TRUE(pasted.lines[1]->Comment);
	EXPECT_TRUE(pasted.folds.empty());
}

TEST_F(subtitle_clipboard, copy_serializes_only_full_fold_groups_and_strips_source_markers) {
	std::vector<AssDialogue *> rows;
	rows.reserve(5);
	for (int index = 0; index < 5; ++index)
		rows.push_back(AddLine("row " + std::to_string(index)));
	auto other = file.AddExtradata("other", "retained");
	rows[0]->ExtradataIds = std::vector<uint32_t>{other};
	ASSERT_TRUE(file.Folding().Create(file, 0, 1, true));
	ASSERT_TRUE(file.Folding().Create(file, 3, 4, false));
	auto original_ids = rows[0]->ExtradataIds.get();
	auto last_original_ids = rows[4]->ExtradataIds.get();

	auto data = clipboard::Copy(file, {rows[0], rows[1], rows[3], rows[4]}, fps);

	EXPECT_EQ("0 1 1\n2 3 0\n", data.folds);
	AssDialogue first(data.exact.substr(0, data.exact.find("\r\n")));
	EXPECT_EQ(std::vector<uint32_t>{other}, first.ExtradataIds.get());
	EXPECT_EQ(original_ids, rows[0]->ExtradataIds.get());
	EXPECT_EQ(std::vector<std::string>{"retained"}, Values(file, first, "other"));
	auto partial = clipboard::Copy(file, {rows[0], rows[4]}, fps);
	EXPECT_TRUE(partial.folds.empty());
	for (auto const *payload : {&partial.text, &partial.exact}) {
		auto separator = payload->find("\r\n");
		ASSERT_NE(std::string::npos, separator);
		AssDialogue partial_first(payload->substr(0, separator));
		AssDialogue partial_last(payload->substr(separator + 2));
		EXPECT_EQ(std::vector<uint32_t>{other}, partial_first.ExtradataIds.get());
		EXPECT_TRUE(partial_last.ExtradataIds.get().empty());
		EXPECT_EQ("row 0", partial_first.Text.get());
		EXPECT_EQ("row 4", partial_last.Text.get());
	}
	EXPECT_EQ(original_ids, rows[0]->ExtradataIds.get());
	EXPECT_EQ(last_original_ids, rows[4]->ExtradataIds.get());
}

TEST_F(subtitle_clipboard, preparation_is_nonmutating_and_restoration_allocates_fresh_destination_groups) {
	auto *first = AddLine("first");
	auto *second = AddLine("second");
	auto *third = AddLine("third");
	auto *fourth = AddLine("fourth");
	ASSERT_TRUE(file.Folding().Create(file, 0, 1, true));
	ASSERT_TRUE(file.Folding().Create(file, 2, 3, false));
	auto data = clipboard::Copy(file, {first, second, third, fourth}, fps);
	auto original_groups = file.Folding().Groups();
	ASSERT_EQ(2U, original_groups.size());
	auto original_extra_count = file.Extradata.size();
	auto original_next_id = file.next_extradata_id;

	auto prepared = clipboard::PreparePaste(file, data);

	ASSERT_EQ(4U, prepared.lines.size());
	ASSERT_EQ(2U, prepared.folds.size());
	EXPECT_EQ(4U, file.Events.size());
	EXPECT_EQ(original_extra_count, file.Extradata.size());
	EXPECT_EQ(original_next_id, file.next_extradata_id);
	for (auto const& line : prepared.lines)
		EXPECT_TRUE(Values(file, *line, "_aegi_folddata").empty());
	clipboard::RestoreFoldGroups(file, prepared);
	EXPECT_EQ(original_extra_count + 4, file.Extradata.size());
	for (auto& line : prepared.lines) {
		file.Events.push_back(*line);
		line.release();
	}
	file.Commit("paste groups", AssFile::COMMIT_DIAG_ADDREM);
	auto const& groups = file.Folding().Groups();
	ASSERT_EQ(4U, groups.size());
	EXPECT_EQ(original_groups[0].id, groups[0].id);
	EXPECT_EQ(original_groups[1].id, groups[1].id);
	EXPECT_NE(groups[0].id, groups[2].id);
	EXPECT_NE(groups[1].id, groups[2].id);
	EXPECT_NE(groups[2].id, groups[3].id);
	EXPECT_EQ(4, groups[2].start);
	EXPECT_EQ(5, groups[2].end);
	EXPECT_TRUE(groups[2].collapsed);
	EXPECT_EQ(6, groups[3].start);
	EXPECT_EQ(7, groups[3].end);
	EXPECT_FALSE(groups[3].collapsed);
}

TEST_F(subtitle_clipboard, invalid_fold_payload_is_rejected_as_a_whole_without_losing_lines) {
	auto *first = AddLine("first");
	auto *second = AddLine("second");
	auto *third = AddLine("third");
	auto *fourth = AddLine("fourth");
	auto data = clipboard::Copy(file, {first, second, third, fourth}, fps);
	for (auto const& folds : {"0 0 1", "2 1 1", "0 4 1", "0 1 2", "-1 1 1", "0 1 1\n1 2 0", "2 3 0\n0 1 1", "0 1 1\nbroken", "0 1"}) {
		SCOPED_TRACE(folds);
		data.folds = folds;
		auto prepared = clipboard::PreparePaste(file, data);
		ASSERT_EQ(4U, prepared.lines.size());
		EXPECT_EQ("first", prepared.lines[0]->Text.get());
		EXPECT_EQ("fourth", prepared.lines[3]->Text.get());
		EXPECT_TRUE(prepared.folds.empty());
		clipboard::RestoreFoldGroups(file, prepared);
		EXPECT_TRUE(file.Extradata.empty());
	}
}

TEST_F(subtitle_clipboard, paste_over_suppresses_fold_restoration_and_keeps_destination_unchanged) {
	auto *first = AddLine("first");
	auto *second = AddLine("second");
	ASSERT_TRUE(file.Folding().Create(file, 0, 1));
	auto data = clipboard::Copy(file, {first, second}, fps);
	auto original_extra_count = file.Extradata.size();

	auto prepared = clipboard::PreparePaste(file, data, false);

	ASSERT_EQ(2U, prepared.lines.size());
	EXPECT_EQ("first", prepared.lines[0]->Text.get());
	EXPECT_EQ("second", prepared.lines[1]->Text.get());
	EXPECT_TRUE(prepared.folds.empty());
	clipboard::RestoreFoldGroups(file, prepared);
	EXPECT_EQ(original_extra_count, file.Extradata.size());
	EXPECT_EQ(2U, file.Events.size());
}

TEST_F(subtitle_clipboard, v1_numeric_extradata_ids_use_destination_definitions_without_importing_source_metadata) {
	auto *line = AddLine("text");
	auto first_id = file.AddExtradata("source-only", "source value");
	auto second_id = file.AddExtradata("shared-owner", "source second value");
	line->ExtradataIds = std::vector<uint32_t>{first_id, second_id, 999};
	auto data = clipboard::Copy(file, {line}, fps);
	AssFile destination;
	ASSERT_EQ(first_id, destination.AddExtradata("_aegi_folddata", "0;1;7"));
	ASSERT_EQ(second_id, destination.AddExtradata("destination-owner", "destination value"));

	auto prepared = clipboard::PreparePaste(destination, data);

	ASSERT_EQ(1U, prepared.lines.size());
	EXPECT_EQ((std::vector<uint32_t>{second_id, 999}), prepared.lines[0]->ExtradataIds.get());
	EXPECT_TRUE(Values(destination, *prepared.lines[0], "_aegi_folddata").empty());
	EXPECT_EQ(std::vector<std::string>{"destination value"}, Values(destination, *prepared.lines[0], "destination-owner"));
	EXPECT_TRUE(Values(destination, *prepared.lines[0], "source-only").empty());
	EXPECT_EQ(2U, destination.Extradata.size());
	EXPECT_TRUE(destination.Events.empty());
}

TEST_F(subtitle_clipboard, empty_clipboard_and_empty_copy_are_nonmutating) {
	auto data = clipboard::Copy(file, {}, fps);
	EXPECT_TRUE(data.text.empty());
	EXPECT_TRUE(data.exact.empty());
	EXPECT_TRUE(data.folds.empty());
	for (auto const& empty : {data, clipboard::Data{.text = "\r\n\n", .exact = "not ASS", .folds = "0 1 1"}}) {
		auto prepared = clipboard::PreparePaste(file, empty);
		EXPECT_TRUE(prepared.lines.empty());
		EXPECT_TRUE(prepared.folds.empty());
		EXPECT_EQ(0U, clipboard::CountPasteLines(empty));
		clipboard::RestoreFoldGroups(file, prepared);
	}
	EXPECT_TRUE(file.Events.empty());
	EXPECT_TRUE(file.Extradata.empty());
}
