#include "subtitle_document.h"
#include "translation_service.h"
#include "save_every_change.h"
#include "staged_subtitle_write.h"
#include "text_offsets.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_file_app.h"
#include "ass_font_state.h"
#include "font_face_selection.h"
#include "font_variant_policy.h"
#include "font_variant_resolver.h"
#include "ass_io_core.h"
#include "charset_detect.h"
#include "subtitle_format.h"
#include "ass_style.h"
#include "ass_style_resolution.h"
#include "ass_time_projection.h"
#include "options.h"
#include "presentation/subtitle_grid_projection.h"
#include "subtitle_editor_ops.h"
#include "subtitle_edit_ops.h"
#include "subtitle_grid_ops.h"
#include "subtitle_timing_ops.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/format.h>
#include <libaegisub/path.h>
#include <libaegisub/vfr.h>

#include <unicode/utf8.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#undef GetMessage

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <iterator>
#include <limits>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace aegisub::gacui {

std::string SubtitleDocument::BoundGridField(std::string_view value) {
	if (value.size() <= MaxFieldBytes)
		return std::string(value);

	constexpr auto ellipsis = "\xE2\x80\xA6";
	std::size_t length = MaxFieldBytes - 3;
	while (length > 0 && (static_cast<unsigned char>(value[length]) & 0xC0) == 0x80)
		--length;
	std::string bounded(value.data(), length);
	bounded.append(ellipsis);
	return bounded;
}

namespace {

void BoundField(std::string& value) {
	if (value.size() > SubtitleDocument::MaxFieldBytes)
		value = SubtitleDocument::BoundGridField(value);
}

void ValidateUtf8(std::string_view text) {
	std::size_t offset = 0;
	while (offset < text.size()) {
		UChar32 character;
		U8_NEXT(text.data(), offset, text.size(), character);
		if (character <= 0)
			throw agi::InvalidInputException(_("Subtitle text must be valid UTF-8 without NUL characters"));
	}
}

std::string NormalizeDialogueText(std::string_view text) {
	ValidateUtf8(text);
	std::string normalized;
	normalized.reserve(text.size());
	for (std::size_t index = 0; index < text.size(); ++index) {
		char const character = text[index];
		if (character == '\r' || character == '\n') {
			normalized += "\\N";
			if (character == '\r' && index + 1 < text.size() && text[index + 1] == '\n')
				++index;
		}
		else
			normalized += character;
	}
	return normalized;
}

struct StyleOverrideInfo {
	char const *tag;
	bool AssStyle::*field;
	std::string description;
};

// The four edit-box toggles: the tag written, the style field whose value is
// the state to invert, and the undo message the wx commands register.
StyleOverrideInfo StyleOverrideDetails(StyleOverride style_override) {
	switch (style_override) {
		case StyleOverride::Bold: return {"\\b", &AssStyle::bold, _("toggle bold")};
		case StyleOverride::Italic: return {"\\i", &AssStyle::italic, _("toggle italic")};
		case StyleOverride::Underline: return {"\\u", &AssStyle::underline, _("toggle underline")};
		case StyleOverride::Strikeout: return {"\\s", &AssStyle::strikeout, _("toggle strikeout")};
	}
	throw agi::InvalidInputException("Unknown subtitle style override");
}

// The face and point size in effect at one raw caret position of one parsed line.
// The shared font-state evaluator owns the reset and face/size tag resolution, so
// the seed the dialog shows is the value the renderer would use.
ass::AssFontRequest EffectiveFontRequestAt(AssFile const& file, subtitle_edit_ops::ParsedLine const& parsed, int raw_pos, AssStyle const& event_style) {
	ass::AssFontStateEvaluator evaluator(ass::MakeAssFontStyleBaseline(event_style));
	ass::AssFontResetStyleResolver const resolve_reset = [&file](std::string_view name) -> std::optional<ass::AssFontStyleBaseline> {
		auto const *reset = ass_style_resolution::ResolveResetStyle(file, std::string(name));
		if (!reset)
			return std::nullopt;
		return ass::MakeAssFontStyleBaseline(*reset);
	};
	int const blockn = parsed.block_for_read(raw_pos);
	for (int index = 0; index <= blockn && index < static_cast<int>(parsed.blocks.size()); ++index)
		if (auto const *override_block = dynamic_cast<AssDialogueBlockOverride const *>(parsed.blocks[index].get()))
			evaluator.ApplyBlock(*override_block, resolve_reset);
	return evaluator.Request();
}

std::pair<std::string, int> EffectiveFontAt(AssFile const& file, subtitle_edit_ops::ParsedLine const& parsed, int raw_pos, AssStyle const& event_style) {
	auto request = EffectiveFontRequestAt(file, parsed, raw_pos, event_style);
	return {request.family, static_cast<int>(std::lround(request.height))};
}

struct ColorSlotDetails {
	subtitle_edit_ops::ColorEditTarget target;
	std::string description;
};

// The four edit-box colour buttons. Primary keeps \c as its written name and
// \1c as the alternate spelling it also replaces, matching what the renderer
// accepts; the other slots have no alternate.
ColorSlotDetails ColorSlotInfo(ColorSlot slot) {
	switch (slot) {
		case ColorSlot::Primary: return {{&AssStyle::primary, "\\c", "\\1c", "\\1a"}, _("set subtitle primary color")};
		case ColorSlot::Secondary: return {{&AssStyle::secondary, "\\2c", "", "\\2a"}, _("set subtitle secondary color")};
		case ColorSlot::Outline: return {{&AssStyle::outline, "\\3c", "", "\\3a"}, _("set subtitle outline color")};
		case ColorSlot::Shadow: return {{&AssStyle::shadow, "\\4c", "", "\\4a"}, _("set subtitle shadow color")};
	}
	throw agi::InvalidInputException("Unknown subtitle colour slot");
}

void ValidateTimingRange(std::int64_t start_ms, std::int64_t end_ms) {
	if (start_ms < 0 || end_ms < start_ms || end_ms > std::numeric_limits<int>::max())
		throw agi::InvalidInputException(_("Subtitle timing must be a nonnegative, ordered range of 32-bit milliseconds"));
}

AssFile::CompFunc SortComparator(SubtitleSortKey key) {
	switch (key) {
		case SubtitleSortKey::Start: return AssFile::CompStart;
		case SubtitleSortKey::End: return AssFile::CompEnd;
		case SubtitleSortKey::Style: return AssFile::CompStyle;
		case SubtitleSortKey::Actor: return AssFile::CompActor;
		case SubtitleSortKey::Effect: return AssFile::CompEffect;
		case SubtitleSortKey::Layer: return AssFile::CompLayer;
		case SubtitleSortKey::Text: return AssFile::CompText;
		case SubtitleSortKey::TextStripped: return AssFile::CompTextStripped;
		case SubtitleSortKey::TextLength: return AssFile::CompTextLength;
		case SubtitleSortKey::TextStrippedLength: return AssFile::CompTextStrippedLength;
	}
	throw agi::InvalidInputException("Unknown subtitle sort key");
}

agi::Path ScriptPaths(agi::fs::path const& filename) {
	auto paths = config::path ? *config::path : agi::Path();
	paths.SetToken("?script", filename.empty() ? agi::fs::path() : std::filesystem::absolute(filename).parent_path());
	return paths;
}

agi::fs::path ResolveTimelinePath(agi::Path const& paths, std::string const& value) {
	auto resolved = paths.MakeAbsolute(paths.Decode(value), "?script");
	return resolved.is_absolute() ? resolved.lexically_normal() : resolved;
}

std::string StoreTimelinePath(agi::Path const& paths, agi::fs::path const& value) {
	auto resolved = ResolveTimelinePath(paths, agi::fs::PathToString(value));
	return agi::fs::PathToGenericString(resolved.is_absolute() ? paths.MakeRelative(resolved, "?script") : resolved);
}

SecondarySubtitleAssociation ParseSecondaryAssociation(ProjectProperties const& properties, agi::Path const& paths) {
	auto invalid = [] { throw agi::InvalidInputException(_("Invalid secondary subtitle association metadata")); };
	SecondarySubtitleAssociation association;
	if (properties.secondary_subtitles_source.empty()) {
		if (!properties.secondary_subtitles_track.empty() || !properties.secondary_subtitles_codec.empty() || !properties.secondary_subtitles_file_identity.empty())
			invalid();
		if (!properties.secondary_subtitles_file.empty()) {
			association.kind = SecondarySubtitleAssociation::Kind::External;
			association.path = ResolveTimelinePath(paths, properties.secondary_subtitles_file);
		}
		return association;
	}
	if (properties.secondary_subtitles_source == "external") {
		if (properties.secondary_subtitles_file.empty())
			invalid();
		association.kind = SecondarySubtitleAssociation::Kind::External;
		association.path = ResolveTimelinePath(paths, properties.secondary_subtitles_file);
	}
	else if (properties.secondary_subtitles_source == "embedded") {
		if (properties.video_file.empty())
			invalid();
		association.kind = SecondarySubtitleAssociation::Kind::Embedded;
	}
	else
		invalid();
	auto const& track = properties.secondary_subtitles_track;
	if (!track.empty() || association.kind == SecondarySubtitleAssociation::Kind::Embedded) {
		std::uint64_t number = 0;
		auto const [end, error] = std::from_chars(track.data(), track.data() + track.size(), number);
		if (error != std::errc{} || end != track.data() + track.size() || number == 0 ||
			properties.secondary_subtitles_codec.empty() || properties.secondary_subtitles_file_identity.empty())
			invalid();
		association.track_number = number;
		association.codec_id = properties.secondary_subtitles_codec;
		association.file_identity = properties.secondary_subtitles_file_identity;
	}
	else if (!properties.secondary_subtitles_codec.empty() || !properties.secondary_subtitles_file_identity.empty())
		invalid();
	return association;
}

struct ProjectReferencesUpdate {
	ProjectProperties& properties;
	std::string timecodes;
	std::string keyframes;
	std::string audio;
	std::string video;
	std::string secondary;
	bool committed = false;

	ProjectReferencesUpdate(ProjectProperties& properties, agi::Path const& paths, TimelineFileReferences const& references, MediaFileReferences const& media)
		: properties(properties), timecodes(StoreTimelinePath(paths, references.timecodes)), keyframes(StoreTimelinePath(paths, references.keyframes)),
		  audio(StoreTimelinePath(paths, media.audio)), video(StoreTimelinePath(paths, media.video)), secondary(StoreTimelinePath(paths, media.secondary_subtitles)) {
		properties.timecodes_file.swap(timecodes);
		properties.keyframes_file.swap(keyframes);
		properties.audio_file.swap(audio);
		properties.video_file.swap(video);
		properties.secondary_subtitles_file.swap(secondary);
	}

	~ProjectReferencesUpdate() {
		if (!committed) {
			properties.timecodes_file.swap(timecodes);
			properties.keyframes_file.swap(keyframes);
			properties.audio_file.swap(audio);
			properties.video_file.swap(video);
			properties.secondary_subtitles_file.swap(secondary);
		}
	}
};

bool SameFile(agi::fs::path const& left, agi::fs::path const& right) {
	if (std::filesystem::absolute(left).lexically_normal() == std::filesystem::absolute(right).lexically_normal())
		return true;
	if (!agi::fs::FileExists(left) || !agi::fs::FileExists(right))
		return false;
	return std::filesystem::equivalent(left, right);
}
}

std::string SubtitleDocument::NormalizeBodyText(std::string_view text) { return NormalizeDialogueText(text); }

SubtitleDocument::SubtitleDocument() = default;
SubtitleDocument::~SubtitleDocument() { save_every_change.reset(); }

void SubtitleDocument::InvalidateAutomaticSave() {
	automatic_save_deferred = false;
	if (save_every_change)
		save_every_change->BeginRevision();
}

void SubtitleDocument::SetSaveEveryChangeCallbacks(std::function<void()> before_save, std::function<void(std::string const&)> status) {
	before_automatic_save = std::move(before_save);
	automatic_save_status = std::move(status);
}

void SubtitleDocument::New() {
	SubtitleDocument prepared;
	prepared.file = std::make_unique<AssFile>();
	LoadDefaultAssFileWithAppOptions(*prepared.file, true, GetSubtitleFormatDefaultStyleCatalog("ASS"));
	prepared.RebuildRows();
	Adopt(std::move(prepared));
}

SubtitleDocument::FileFingerprint SubtitleDocument::Fingerprint(agi::fs::path const& path, std::stop_token const& stop, bool include_hash) {
	if (stop.stop_requested())
		throw agi::UserCancelException("Subtitle loading cancelled");
	auto native = path.native();
	if (!native.starts_with(LR"(\\?\)") && !native.starts_with(LR"(\\.\)")) {
		native = std::filesystem::absolute(path).lexically_normal().native();
		native = native.starts_with(LR"(\\)") ? LR"(\\?\UNC\)" + native.substr(2) : LR"(\\?\)" + native;
	}
	auto const handle = CreateFileW(native.c_str(), include_hash ? GENERIC_READ : FILE_READ_ATTRIBUTES,
									FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
									FILE_FLAG_BACKUP_SEMANTICS | (include_hash ? FILE_FLAG_SEQUENTIAL_SCAN : FILE_ATTRIBUTE_NORMAL), nullptr);
	if (handle == INVALID_HANDLE_VALUE) {
		auto const error = GetLastError();
		if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND || error == ERROR_DELETE_PENDING)
			return {};
		throw agi::fs::FileSystemUnknownError(agi::format(_("Opening the subtitle fingerprint failed (Win32 error %u): %s").c_str(), error, std::error_code(static_cast<int>(error), std::system_category()).message()));
	}
	std::unique_ptr<void, decltype(&CloseHandle)> input(handle, CloseHandle);
	BY_HANDLE_FILE_INFORMATION metadata;
	if (!GetFileInformationByHandle(input.get(), &metadata)) {
		auto const error = GetLastError();
		throw agi::fs::FileSystemUnknownError(agi::format(_("Reading subtitle fingerprint metadata failed (Win32 error %u): %s").c_str(), error, std::error_code(static_cast<int>(error), std::system_category()).message()));
	}
	if (metadata.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		return {};
	auto const write_time = (static_cast<std::uint64_t>(metadata.ftLastWriteTime.dwHighDateTime) << 32) | metadata.ftLastWriteTime.dwLowDateTime;
	FileFingerprint result{
		.exists = true,
		.modified_time = write_time < 116444736000000000ULL ? 0 : static_cast<std::int64_t>((write_time - 116444736000000000ULL) / 10000000ULL),
		.size = (static_cast<std::uint64_t>(metadata.nFileSizeHigh) << 32) | metadata.nFileSizeLow};
	if (!include_hash)
		return result;
	result.hash = 14695981039346656037ULL;
	result.size = 0;
	std::array<char, 32768> buffer;
	for (;;) {
		if (stop.stop_requested())
			throw agi::UserCancelException("Subtitle loading cancelled");
		DWORD count = 0;
		if (!ReadFile(input.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) {
			auto const error = GetLastError();
			throw agi::fs::FileSystemUnknownError(agi::format(_("Reading the subtitle fingerprint failed (Win32 error %u): %s").c_str(), error, std::error_code(static_cast<int>(error), std::system_category()).message()));
		}
		if (count == 0)
			break;
		result.size += count;
		for (unsigned char byte : std::string_view(buffer.data(), count)) {
			result.hash ^= byte;
			result.hash *= 1099511628211ULL;
		}
	}
	return result;
}

void SubtitleImportSettings::ValidateFor(agi::fs::path const& path) const {
	if ((text && !agi::fs::HasExtension(path, "txt")) || (microdvd && !agi::fs::HasExtension(path, "sub")) || (matroska && !IsMatroskaSubtitlePath(path)))
		throw std::logic_error("Subtitle import settings do not match the input format");
}

void SubtitleDocument::Load(agi::fs::path const& source_path, std::string const& encoding, std::stop_token const& stop, SubtitleImportSettings const& settings, std::shared_ptr<agi::SingleChoiceInteractionSink> choices, std::shared_ptr<agi::BackgroundRunnerFactory> runners) {
	settings.ValidateFor(source_path);
	bool const is_microdvd = agi::fs::HasExtension(source_path, "sub");
	bool const is_text = agi::fs::HasExtension(source_path, "txt");
	bool const is_matroska = IsMatroskaSubtitlePath(source_path);
	InvalidateAutomaticSave();
	auto loaded_path = source_path;
	auto const loaded_fingerprint = Fingerprint(source_path, stop);
	auto loaded = std::make_unique<AssFile>();
	if (!agi::fs::HasExtension(source_path, "ass") && !agi::fs::HasExtension(source_path, "ssa") && !agi::fs::HasExtension(source_path, "srt") && !agi::fs::HasExtension(source_path, "ttxt") && !is_text && !is_microdvd && !is_matroska)
		throw agi::InvalidInputException(_("Choose an ASS, SSA, SRT, TTXT, TXT, MicroDVD SUB or Matroska subtitle file"));
	auto const detected_encoding = encoding.empty() && !is_matroska ? CharSetDetect::GetEncoding(source_path, is_microdvd ? choices : nullptr) : encoding;
	if (stop.stop_requested())
		throw agi::UserCancelException("Subtitle loading cancelled");
	if (is_matroska)
		MKVSubtitleFormat().ReadFile(loaded.get(), source_path, detected_encoding, settings.matroska ? *settings.matroska : CaptureMKVImportSettings(), std::move(choices), std::move(runners));
	else if (is_microdvd) {
		MicroDVDSubtitleFormat reader;
		if (!reader.CanReadFile(source_path, detected_encoding))
			throw agi::InvalidInputException(_("The selected SUB file is not a MicroDVD subtitle file"));
		if (!reader.ReadFile(loaded.get(), source_path, detected_encoding, settings.microdvd ? *settings.microdvd : CaptureMicroDVDImportSettings(), std::move(choices), stop))
			throw agi::UserCancelException("MicroDVD FPS selection cancelled");
	}
	else if (is_text)
		TXTSubtitleFormat().ReadFile(loaded.get(), source_path, detected_encoding, settings.text ? *settings.text : CaptureTXTImportSettings(), stop);
	else if (agi::fs::HasExtension(source_path, "srt") || agi::fs::HasExtension(source_path, "ttxt"))
		SubtitleFormat::GetReader(source_path, detected_encoding)->ReadFile(loaded.get(), source_path, {}, detected_encoding, {});
	else
		ReadAssFileForCore(loaded.get(), source_path, detected_encoding, stop);

	std::vector<AssDialogue const *> indexed_rows;
	for (auto& line : loaded->Events) {
		if (stop.stop_requested())
			throw agi::UserCancelException("Subtitle loading cancelled");
		if (indexed_rows.size() == static_cast<std::size_t>(std::numeric_limits<int>::max()))
			throw std::length_error(_("Subtitle document has too many rows"));
		line.Row = static_cast<int>(indexed_rows.size());
		indexed_rows.push_back(&line);
	}

	std::vector<int> initial_selection;
	if (!indexed_rows.empty())
		initial_selection.push_back(0);
	if (loaded_fingerprint != Fingerprint(source_path, stop))
		throw agi::InvalidInputException(_("The subtitle file changed while it was being loaded"));
	if (stop.stop_requested())
		throw agi::UserCancelException("Subtitle loading cancelled");

	font_preview_lines.clear();
	file = std::move(loaded);
	history.reset();
	EndTextEdit();
	EndTimingEdit();
	EndMetadataEdit();
	rows.swap(indexed_rows);
	selected_rows.swap(initial_selection);
	filename.swap(loaded_path);
	saved_file = loaded_fingerprint;
	external_file_baseline = external_detection_enabled ? std::optional{saved_file} : std::nullopt;
	text_selection = {};
	active_row = rows.empty() ? -1 : 0;
	anchor_row = active_row;
	ResetSelectionNavigation();
	EnsureActiveVisible();
	++revision;
	NotifyContentChanged(AssFile::COMMIT_NEW);
	active_line_changed();
}

void SubtitleDocument::Adopt(SubtitleDocument&& loaded, bool restore_ui_state) {
	InvalidateAutomaticSave();
	loaded.InvalidateAutomaticSave();
	auto const initial_row = restore_ui_state && !loaded.rows.empty()
								 ? std::clamp(loaded.file->Properties.active_row, 0, loaded.RowCount() - 1)
								 : 0;
	std::vector<int> initial_selection;
	if (!loaded.rows.empty())
		initial_selection.push_back(initial_row);

	font_preview_lines.clear();
	file.swap(loaded.file);
	history.swap(loaded.history);
	rows.swap(loaded.rows);
	selected_rows.swap(loaded.selected_rows);
	filename.swap(loaded.filename);
	std::swap(saved_file, loaded.saved_file);
	external_file_baseline = external_detection_enabled && !filename.empty() ? std::optional{saved_file} : std::nullopt;
	std::swap(text_selection, loaded.text_selection);
	std::swap(active_row, loaded.active_row);
	std::swap(anchor_row, loaded.anchor_row);
	history.reset();
	EndTextEdit();
	EndTimingEdit();
	EndMetadataEdit();
	selected_rows.swap(initial_selection);
	text_selection = {};
	active_row = rows.empty() ? -1 : initial_row;
	anchor_row = active_row;
	ResetSelectionNavigation();
	if (restore_ui_state) {
		file->Properties.active_row = std::max(0, active_row);
		file->Properties.scroll_position = std::clamp(file->Properties.scroll_position, 0, std::max(0, RowCount() - 1));
		EnsureHistory();
	}
	EnsureActiveVisible();
	++revision;
	++loaded.revision;
	NotifyContentChanged(AssFile::COMMIT_NEW);
	active_line_changed();
}

std::unique_ptr<AssFile> SubtitleDocument::CreateSaveSnapshot() const {
	if (!file)
		throw agi::InvalidInputException(_("No subtitle document is open"));
	auto snapshot = std::make_unique<AssFile>(*file);
	if (font_preview_lines.empty())
		return snapshot;
	std::unordered_map<AssDialogue const *, FontPreviewLine const *> previews;
	for (auto const& preview : font_preview_lines)
		previews.emplace(preview.line, &preview);
	auto copy = snapshot->Events.begin();
	for (auto const& original : file->Events) {
		if (auto found = previews.find(&original); found != previews.end()) {
			auto const& preview = *found->second;
			if (original.Id == preview.line_id && original.Text.get() == preview.rendered)
				copy->Text = preview.pristine;
		}
		++copy;
	}
	return snapshot;
}

bool SubtitleDocument::IsModified() const { return history && history->IsModified(); }
bool SubtitleDocument::CanSave() const {
	if (!file || (!agi::fs::HasExtension(filename, "ass") && !agi::fs::HasExtension(filename, "srt")))
		return false;
	auto *writer = SubtitleFormat::GetWriter(filename);
	if (!writer)
		return false;
	if (agi::fs::HasExtension(filename, "srt") && !font_preview_lines.empty())
		return writer->CanSave(CreateSaveSnapshot().get());
	return writer->CanSave(file.get());
}
bool SubtitleDocument::CanUndo() const { return history && history->CanUndo(); }
bool SubtitleDocument::CanRedo() const { return history && history->CanRedo(); }

int SubtitleDocument::DisplayRowCount() const {
	return file ? static_cast<int>(file->Folding().DisplayRows().size()) : 0;
}

int SubtitleDocument::DisplayToSourceRow(int display_row) const {
	return file ? file->Folding().DisplayToSource(display_row) : -1;
}

int SubtitleDocument::SourceToDisplayRow(int source_row) const {
	return file ? file->Folding().SourceToDisplay(source_row) : -1;
}

SubtitleGridDisplayRow SubtitleDocument::DisplayRow(int display_row) const {
	if (!file || display_row < 0 || display_row >= DisplayRowCount())
		return {};
	return file->Folding().DisplayRows()[static_cast<std::size_t>(display_row)];
}

std::vector<SubtitleGridFolding::Group> SubtitleDocument::FoldGroups() const {
	return file ? file->Folding().Groups() : std::vector<SubtitleGridFolding::Group>{};
}

bool SubtitleDocument::CanFold(SubtitleFoldAction action, std::optional<int> source_row) const {
	if (!file)
		return false;
	auto const& folding = file->Folding();
	int const source = source_row.value_or(active_row);
	auto has_marker = [this](AssDialogue const *line) {
		return std::ranges::any_of(file->GetExtradata(line->ExtradataIds), [](auto const& entry) {
			return entry.key == "_aegi_folddata";
		});
	};
	switch (action) {
		case SubtitleFoldAction::Create:
			return selected_rows.size() >= 2 && folding.CanCreate(selected_rows.front(), selected_rows.back());
		case SubtitleFoldAction::Toggle:
		case SubtitleFoldAction::Expand:
		case SubtitleFoldAction::Collapse:
			return folding.GroupAt(source) != nullptr;
		case SubtitleFoldAction::Clear:
			return source >= 0 && source < RowCount() && (folding.GroupAt(source) || has_marker(rows[static_cast<std::size_t>(source)]));
		case SubtitleFoldAction::ExpandAll:
		case SubtitleFoldAction::CollapseAll:
			return !folding.Groups().empty();
		case SubtitleFoldAction::ClearAll:
			return std::ranges::any_of(rows, has_marker);
	}
	throw std::invalid_argument("Unknown subtitle fold action");
}

bool SubtitleDocument::ApplyFold(SubtitleFoldAction action, std::optional<int> source_row) {
	if (!CanFold(action, source_row))
		return false;
	auto& folding = file->Folding();
	int const source = source_row.value_or(active_row);
	auto const *group = folding.GroupAt(action == SubtitleFoldAction::CollapseAll ? active_row : source);
	int first = group ? group->start : -1;
	int last = group ? group->end : -1;
	bool changes = true;
	bool collapsing = false;
	std::string description;
	auto needs_state = [&folding](SubtitleGridFolding::Group const& candidate, bool collapsed) {
		return candidate.collapsed != collapsed || folding.IsCollapsed(candidate) != collapsed;
	};
	switch (action) {
		case SubtitleFoldAction::Create:
			first = selected_rows.front();
			last = selected_rows.back();
			collapsing = true;
			description = _("create fold group");
			break;
		case SubtitleFoldAction::Toggle:
			collapsing = !folding.IsCollapsed(*group);
			description = _("toggle fold group");
			break;
		case SubtitleFoldAction::Expand:
			changes = needs_state(*group, false);
			description = _("expand fold group");
			break;
		case SubtitleFoldAction::Collapse:
			changes = needs_state(*group, true);
			collapsing = true;
			description = _("collapse fold group");
			break;
		case SubtitleFoldAction::Clear:
			description = _("clear fold group");
			break;
		case SubtitleFoldAction::ExpandAll:
			changes = std::ranges::any_of(folding.Groups(), [&](auto const& candidate) { return needs_state(candidate, false); });
			description = _("expand all fold groups");
			break;
		case SubtitleFoldAction::CollapseAll:
			changes = std::ranges::any_of(folding.Groups(), [&](auto const& candidate) { return needs_state(candidate, true); });
			collapsing = true;
			description = _("collapse all fold groups");
			break;
		case SubtitleFoldAction::ClearAll:
			description = _("clear all fold groups");
			break;
	}
	if (!changes)
		return false;
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	bool changed = false;
	switch (action) {
		case SubtitleFoldAction::Create: changed = folding.Create(*file, first, last); break;
		case SubtitleFoldAction::Toggle: changed = folding.Toggle(*file, source); break;
		case SubtitleFoldAction::Expand: changed = folding.SetCollapsed(*file, source, false); break;
		case SubtitleFoldAction::Collapse: changed = folding.SetCollapsed(*file, source, true); break;
		case SubtitleFoldAction::Clear: changed = folding.Remove(*file, source); break;
		case SubtitleFoldAction::ExpandAll: changed = folding.SetAllCollapsed(*file, false); break;
		case SubtitleFoldAction::CollapseAll: changed = folding.SetAllCollapsed(*file, true); break;
		case SubtitleFoldAction::ClearAll: changed = folding.Clear(*file); break;
	}
	if (!changed)
		throw std::logic_error("Subtitle fold action changed after validation");
	bool const active_changed = collapsing && first >= 0 && active_row > first && active_row <= last;
	if (active_changed) {
		active_row = first;
		anchor_row = first;
		text_selection = {};
	}
	RecordChange({}, AssFile::COMMIT_FOLD, description);
	if (active_changed)
		active_line_changed();
	return true;
}

bool SubtitleDocument::EnsureActiveVisible() {
	if (!file || active_row < 0 || file->Folding().SourceToDisplay(active_row) >= 0)
		return false;
	EnsureHistory();
	return file->Folding().EnsureVisible(active_row);
}

AssDialogue const *SubtitleDocument::ActiveLine() const {
	return active_row < 0 ? nullptr : rows[static_cast<std::size_t>(active_row)];
}

std::string const& SubtitleDocument::ActiveText() const {
	static std::string const empty;
	return active_row < 0 ? empty : rows[static_cast<std::size_t>(active_row)]->Text.get();
}

SubtitleHistoryBookmark SubtitleDocument::CaptureBookmark() const {
	SubtitleHistoryBookmark bookmark;
	if (active_row >= 0)
		bookmark.active_line_id = rows[static_cast<std::size_t>(active_row)]->Id;
	bookmark.selected_line_ids.reserve(selected_rows.size());
	for (int row : selected_rows)
		bookmark.selected_line_ids.push_back(rows[static_cast<std::size_t>(row)]->Id);
	bookmark.insertion_point = text_selection.insertion_point;
	bookmark.selection_start = text_selection.selection_start;
	bookmark.selection_end = text_selection.selection_end;
	return bookmark;
}

void SubtitleDocument::UpdateHistoryBookmark() {
	RetireFontPreview();
	SyncSelectionNavigation();
	if (!history)
		return;
	auto bookmark = CaptureBookmark();
	history->UpdateActiveLine(bookmark.active_line_id);
	history->UpdateSelection(std::move(bookmark.selected_line_ids));
	history->UpdateTextSelection(bookmark.insertion_point, bookmark.selection_start, bookmark.selection_end);
}

void SubtitleDocument::SetTextSelection(SubtitleTextSelection const& selection) {
	bool const changed = selection.insertion_point != text_selection.insertion_point || selection.selection_start != text_selection.selection_start || selection.selection_end != text_selection.selection_end;
	if (changed)
		RetireFontPreview();
	text_selection = selection;
	if (history)
		history->UpdateTextSelection(selection.insertion_point, selection.selection_start, selection.selection_end);
	if (changed)
		text_selection_changed();
}

int SubtitleDocument::HistoryLimit() const {
	return std::clamp(config::GetIntOptionOrDefault("Limits/Undo Levels", 100), 2, 10000);
}

void SubtitleDocument::EnsureHistory() {
	if (history)
		return;
	auto prepared = std::make_unique<SubtitleHistory>();
	file->Commit("", AssFile::COMMIT_NEW);
	int commit = -1;
	prepared->Record(*file, {.message = "", .commit_id = &commit, .single_line = nullptr, .type = AssFile::COMMIT_NEW, .changed_lines = {}}, [this] { return CaptureBookmark(); }, HistoryLimit(), SubtitleHistory::EmptyDialoguePolicy::Preserve, SubtitleHistory::EmptyStylePolicy::Preserve);
	prepared->MarkSaved(prepared->CurrentRevision());
	history = std::move(prepared);
}

bool SubtitleDocument::ApplyText(std::string const& text, SubtitleTextSelection const& before, SubtitleTextSelection const& after) {
	return ApplyEdit(text, before, after);
}

bool SubtitleDocument::ReplaceSelectionWithText(std::string const& replacement) {
	auto const *active = ActiveLine();
	if (!active)
		return false;
	RetireFontPreview();
	auto const text = active->Text.get();
	auto const first = std::min(text_selection.selection_start, text_selection.selection_end);
	auto const last = std::max(text_selection.selection_start, text_selection.selection_end);
	// The shared splicer addresses raw UTF-8 bytes, while the bookmark and the
	// callers address UTF-16 units, so both ends of the result are converted back.
	auto const byte_first = ByteOffsetOf(text, first);
	auto const byte_last = ByteOffsetOf(text, last);
	auto const next = subtitle_edit_ops::ReplaceRangeWithText(text, byte_first, byte_last, replacement);
	SubtitleTextSelection after;
	after.selection_start = TextOffsetOf(next, byte_first);
	after.selection_end = TextOffsetOf(next, byte_first + static_cast<int>(replacement.size()));
	after.insertion_point = after.selection_end;
	return ApplyText(next, text_selection, after);
}

bool SubtitleDocument::UpdateText(std::string const& text, SubtitleTextSelection const& before, SubtitleTextSelection const& after) {
	if (!ActiveLine())
		return false;
	auto normalized = NormalizeDialogueText(text);
	auto const bookmark_before = RetireFontPreview(before);
	std::vector<AssDialogue const *> changed;
	for (int row : selected_rows) {
		auto const *line = rows[static_cast<std::size_t>(row)];
		if (line->Text.get() != normalized)
			changed.push_back(line);
	}
	// An active row can be outside a Ctrl-selection. The body being edited must
	// still be written back rather than displaying text absent from the model.
	if (ActiveText() != normalized && std::ranges::find(changed, ActiveLine()) == changed.end())
		changed.push_back(ActiveLine());
	if (changed.empty()) {
		SetTextSelection(after);
		return false;
	}
	auto const now = std::chrono::steady_clock::now();
	if (now - last_text_edit >= std::chrono::seconds(30))
		EndTextEdit();
	EndTimingEdit();
	EndMetadataEdit();
	text_selection = bookmark_before;
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto const *line : changed)
		const_cast<AssDialogue *>(line)->Text = normalized;
	text_selection = after;
	RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, _("edit subtitle text"), &text_commit_id);
	// Keep the final caret bookmark current across coalesced updates.
	UpdateHistoryBookmark();
	last_text_edit = now;
	return true;
}

bool SubtitleDocument::ApplyEdit(std::string const& text, SubtitleTextSelection const& before,
								 SubtitleTextSelection const& after, std::optional<std::pair<std::int64_t, std::int64_t>> timing) {
	if (timing)
		ValidateTimingRange(timing->first, timing->second);
	if (active_row < 0)
		return false;
	auto normalized = NormalizeDialogueText(text);
	auto const bookmark_before = RetireFontPreview(before);
	bool const text_changed = normalized != ActiveText();
	std::set<AssDialogue *> selection;
	std::vector<AssDialogue const *> changed;
	if (timing) {
		for (int row : selected_rows) {
			auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
			selection.insert(line);
			if (line->Start.GetMillisecond() != timing->first || line->End.GetMillisecond() != timing->second)
				changed.push_back(line);
		}
	}
	bool const time_changed = !changed.empty();
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (text_changed && std::ranges::find(changed, active) == changed.end())
		changed.push_back(active);
	if (changed.empty()) {
		SetTextSelection(after);
		return false;
	}

	text_selection = bookmark_before;
	EnsureHistory();
	UpdateHistoryBookmark();
	if (text_changed)
		active->Text = std::move(normalized);
	if (time_changed)
		subtitle_timing_ops::ApplyTimeRangeToSelection(selection, static_cast<int>(timing->first), static_cast<int>(timing->second));
	text_selection = after;
	int const type = (text_changed ? AssFile::COMMIT_DIAG_TEXT : 0) | (time_changed ? AssFile::COMMIT_DIAG_TIME : 0);
	RecordChange(changed, type, text_changed ? (time_changed ? _("edit subtitle text and timing") : _("edit subtitle text")) : _("edit subtitle timing"));
	return true;
}

void SubtitleDocument::NotifyContentChanged(int type, AssDialogueCommitSpan changed, bool committed) {
	SyncSelectionNavigation();
	if (committed && type != AssFile::COMMIT_NEW && changed.size() == 1)
		selection_navigation.RecordVisit(changed.front()->Id);
	if (committed)
		InvalidateAutomaticSave();
	if (committed)
		++committed_revision;
	content_changed();
	commit_details({type, changed.size() == 1 ? const_cast<AssDialogue *>(changed.front()) : nullptr, changed});
	if (committed && type != AssFile::COMMIT_NEW && CanSave() && config::opt && OPT_GET("App/Auto/Save on Every Change")->GetBool()) {
		if (!save_every_change)
			save_every_change = std::make_unique<SaveEveryChange>(*this);
		save_every_change->Queue();
	}
}
void SubtitleDocument::RecordChange(std::vector<AssDialogue const *> const& changed, int type, std::string const& description, int *amend_id) {
	InvalidateAutomaticSave();
	RetireFontPreview();
	// Keep only the amended edit kind open; a different edit kind or a one-shot
	// change breaks coalescing for the rest.
	if (amend_id != &text_commit_id)
		text_commit_id = -1;
	if (amend_id != &timing_commit_id)
		timing_commit_id = -1;
	if (amend_id != &metadata_commit_id)
		metadata_commit_id = -1;
	auto *single = changed.size() == 1 ? const_cast<AssDialogue *>(changed.front()) : nullptr;
	file->Commit(description, type, -1, single, changed);
	if (type & (AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_ORDER))
		EnsureActiveVisible();
	int commit = amend_id ? *amend_id : -1;
	// Use the existing full-snapshot path for coalesced input. The exact-
	// dialogue fast path currently retains the first entry revision, which loses
	// a saved checkpoint after an amended run is restored by Undo. Keep this
	// host adapter correct without changing shared history in the UI probe.
	AssDialogueCommitSpan history_lines = amend_id ? AssDialogueCommitSpan{} : AssDialogueCommitSpan{changed};
	history->Record(*file, {.message = description, .commit_id = &commit, .single_line = single, .type = type, .changed_lines = history_lines}, [this] { return CaptureBookmark(); }, HistoryLimit(), SubtitleHistory::EmptyDialoguePolicy::Preserve);
	if (amend_id)
		*amend_id = commit;
	++revision;
	NotifyContentChanged(type, changed);
}

bool SubtitleDocument::ApplyTiming(std::int64_t start_ms, std::int64_t end_ms) {
	ValidateTimingRange(start_ms, end_ms);

	std::set<AssDialogue *> selection;
	std::vector<AssDialogue const *> changed;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		selection.insert(line);
		if (line->Start.GetMillisecond() != start_ms || line->End.GetMillisecond() != end_ms)
			changed.push_back(line);
	}
	if (changed.empty())
		return false;

	EnsureHistory();
	UpdateHistoryBookmark();
	subtitle_timing_ops::ApplyTimeRangeToSelection(selection, static_cast<int>(start_ms), static_cast<int>(end_ms));
	RecordChange(changed, AssFile::COMMIT_DIAG_TIME, _("edit subtitle timing"));
	return true;
}

std::optional<std::pair<std::int64_t, std::int64_t>> SubtitleDocument::TimingRange(int row) const {
	if (row < 0 || row >= RowCount())
		return std::nullopt;
	auto const *line = rows[static_cast<std::size_t>(row)];
	return std::pair<std::int64_t, std::int64_t>{line->Start.GetMillisecond(), line->End.GetMillisecond()};
}

bool SubtitleDocument::ApplyTiming(std::vector<SubtitleTimingEdit> const& edits, bool coalesce) {
	std::set<int> unique_rows;
	std::vector<AssDialogue const *> changed;
	for (auto const& edit : edits) {
		ValidateTimingRange(edit.start_ms, edit.end_ms);
		if (edit.row < 0 || edit.row >= RowCount() || !unique_rows.insert(edit.row).second)
			throw agi::InvalidInputException(_("Audio timing edits require distinct existing rows"));
		auto const *line = rows[static_cast<std::size_t>(edit.row)];
		if (line->Start.GetMillisecond() != edit.start_ms || line->End.GetMillisecond() != edit.end_ms)
			changed.push_back(line);
	}
	if (changed.empty())
		return false;
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto const& edit : edits) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(edit.row)]);
		line->Start = static_cast<int>(edit.start_ms);
		line->End = static_cast<int>(edit.end_ms);
	}
	RecordChange(changed, AssFile::COMMIT_DIAG_TIME, _("edit subtitle timing"), coalesce ? &timing_commit_id : nullptr);
	return true;
}

bool SubtitleDocument::ApplyMetadata(SubtitleMetadataEdit const& edit, bool coalesce) {
	if (selected_rows.empty())
		return false;

	// Match the wx spin-control bounds: layer is unsigned, margins signed.
	auto clamp_layer = [](int value) { return std::clamp(value, 0, 0x7fffffff); };
	auto clamp_margin = [](int value) { return std::clamp(value, -10000, 10000); };

	auto style = edit.style;
	auto actor = edit.actor;
	auto effect = edit.effect;
	for (auto *value : {&style, &actor, &effect})
		if (*value)
			BoundField(**value);

	std::vector<AssDialogue const *> changed;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		bool row_changed = false;
		if (edit.comment && line->Comment != *edit.comment)
			row_changed = true;
		if (edit.layer && line->Layer != clamp_layer(*edit.layer))
			row_changed = true;
		if (style && line->Style != *style)
			row_changed = true;
		if (actor && line->Actor != *actor)
			row_changed = true;
		if (effect && line->Effect != *effect)
			row_changed = true;
		if (edit.margins) {
			for (std::size_t index = 0; index < 3; ++index)
				if (line->Margin[index] != clamp_margin(edit.margins->at(index)))
					row_changed = true;
		}
		if (row_changed)
			changed.push_back(line);
	}
	if (changed.empty())
		return false;

	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto const *const_item : changed) {
		auto *line = const_cast<AssDialogue *>(const_item);
		if (edit.comment)
			line->Comment = *edit.comment;
		if (edit.layer)
			line->Layer = clamp_layer(*edit.layer);
		if (style)
			line->Style = *style;
		if (actor)
			line->Actor = *actor;
		if (effect)
			line->Effect = *effect;
		if (edit.margins)
			for (std::size_t index = 0; index < 3; ++index)
				line->Margin[index] = clamp_margin(edit.margins->at(index));
	}
	RecordChange(changed, AssFile::COMMIT_DIAG_META, _("edit subtitle metadata"), coalesce ? &metadata_commit_id : nullptr);
	return true;
}

std::optional<std::pair<std::string, int>> SubtitleDocument::EffectiveFontAtCaret() const {
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (!active || selected_rows.empty())
		return std::nullopt;
	AssStyle const fallback_style;
	AssStyle const *style = file->GetStyle(active->Style);
	subtitle_edit_ops::ParsedLine parsed(active);
	int const raw_start = ByteOffsetOf(active->Text.get(), text_selection.selection_start);
	return EffectiveFontAt(*file, parsed, raw_start, style ? *style : fallback_style);
}

std::optional<FontFaceDialogSelection> SubtitleDocument::EffectiveFontSelectionAtCaret(FontFamilySelectionModel const&) const {
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (!active || selected_rows.empty())
		return std::nullopt;
	AssStyle const fallback;
	auto const *style = ass_style_resolution::ResolveEventStyle(*file, active->Style);
	subtitle_edit_ops::ParsedLine parsed(active);
	int const raw = ByteOffsetOf(active->Text.get(), text_selection.selection_start);
	auto request = EffectiveFontRequestAt(*file, parsed, raw, style ? *style : fallback);
	FontFaceDialogSelection result;
	result.face_name = request.family;
	result.point_size = static_cast<int>(std::lround(request.height));
	result.charset = request.charset;
	result.effective_weight = request.effective_weight;
	result.bold = request.effective_weight == 700;
	result.italic = request.italic;
	result.has_explicit_weight = request.has_explicit_bold;
	result.has_explicit_italic = request.has_explicit_italic;
	auto reset = [this](std::string_view name) { return ass_style_resolution::ResolveResetStyle(*file, std::string(name)); };
	result.underline = parsed.get_value_with_reset(parsed.block_for_read(raw), &AssStyle::underline, "\\u", style ? *style : fallback, reset);
	return result;
}

bool SubtitleDocument::BeginFontPreview() {
	if (!font_preview_lines.empty() || !ActiveLine() || selected_rows.empty())
		return false;
	EnsureHistory();
	UpdateHistoryBookmark();
	font_preview_selection = text_selection;
	font_preview_rendered_selection = text_selection;
	font_preview_rows = selected_rows;
	font_preview_active = active_row;
	font_preview_revision = revision;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[row]);
		font_preview_lines.push_back({.line = line, .line_id = line->Id, .pristine = line->Text.get(), .rendered = line->Text.get()});
	}
	return true;
}

bool SubtitleDocument::ValidateFontPreview() {
	bool valid = !font_preview_lines.empty() && revision == font_preview_revision && active_row == font_preview_active && selected_rows == font_preview_rows && text_selection.insertion_point == font_preview_rendered_selection.insertion_point && text_selection.selection_start == font_preview_rendered_selection.selection_start && text_selection.selection_end == font_preview_rendered_selection.selection_end;
	if (valid)
		for (auto const& snapshot : font_preview_lines) {
			if (std::ranges::find(rows, snapshot.line) == rows.end() || snapshot.line->Id != snapshot.line_id || snapshot.line->Text.get() != snapshot.rendered) {
				valid = false;
				break;
			}
		}
	if (!valid)
		RetireFontPreview();
	return valid;
}

void SubtitleDocument::CancelFontPreview() {
	RetireFontPreview();
}

void SubtitleDocument::RetireFontPreview() {
	if (font_preview_lines.empty())
		return;
	std::vector<AssDialogue const *> changed;
	bool restore_selection = false;
	for (auto const& snapshot : font_preview_lines) {
		if (std::ranges::find(rows, snapshot.line) == rows.end() || snapshot.line->Id != snapshot.line_id || snapshot.line->Text.get() != snapshot.rendered)
			continue;
		if (snapshot.line == ActiveLine())
			restore_selection = true;
		if (snapshot.line->Text.get() != snapshot.pristine)
			changed.push_back(snapshot.line);
		snapshot.line->Text = snapshot.pristine;
	}
	if (restore_selection && text_selection.insertion_point == font_preview_rendered_selection.insertion_point && text_selection.selection_start == font_preview_rendered_selection.selection_start && text_selection.selection_end == font_preview_rendered_selection.selection_end)
		text_selection = font_preview_selection;
	font_preview_lines.clear();
	if (!changed.empty()) {
		file->Commit("", AssFile::COMMIT_DIAG_TEXT, -1, changed.size() == 1 ? const_cast<AssDialogue *>(changed.front()) : nullptr, changed);
		++revision;
		NotifyContentChanged(AssFile::COMMIT_DIAG_TEXT, changed, false);
	}
}

SubtitleTextSelection SubtitleDocument::RetireFontPreview(SubtitleTextSelection const& before) {
	auto bookmark = before;
	if (!font_preview_lines.empty() && before.insertion_point == font_preview_rendered_selection.insertion_point && before.selection_start == font_preview_rendered_selection.selection_start && before.selection_end == font_preview_rendered_selection.selection_end)
		bookmark = font_preview_selection;
	RetireFontPreview();
	return bookmark;
}

bool SubtitleDocument::PreviewFontSelection(FontFaceDialogSelection const& selection, FontFamilySelectionModel const& model) {
	return ApplyFontSelection(selection, model, false);
}
bool SubtitleDocument::CommitFontSelection(FontFaceDialogSelection const& selection, FontFamilySelectionModel const& model) {
	return ApplyFontSelection(selection, model, true);
}

bool SubtitleDocument::ApplyFontSelection(FontFaceDialogSelection const& selection, FontFamilySelectionModel const& model, bool permanent) {
	if (selection.face_name.empty() || selection.point_size < 0 || selection.point_size > 10000 || !ValidateFontPreview())
		return false;
	for (auto const& snapshot : font_preview_lines)
		snapshot.line->Text = snapshot.pristine;
	text_selection = font_preview_selection;
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	int const raw_start = ByteOffsetOf(active->Text.get(), font_preview_selection.selection_start);
	int const raw_end = ByteOffsetOf(active->Text.get(), font_preview_selection.selection_end);
	auto const chars_start = subtitle_edit_ops::CharacterPos(active->Text.get(), raw_start);
	std::vector<AssDialogue const *> changed, refresh;
	int active_shift = 0;
	AssStyle const fallback;
	std::unique_ptr<FontVariantResolver> resolver;
	auto const *record = selection.selected_family_id ? model.ResolveChoice(*selection.selected_family_id) : model.ResolveRecord(selection.face_name);
	if (selection.implicit_variant_pinned && !selection.variant_modified && record)
		resolver = CreatePlatformFontVariantResolver();
	for (auto& snapshot : font_preview_lines) {
		auto *line = snapshot.line;
		auto position = line == active ? subtitle_edit_ops::SelectionPos{.raw = raw_start, .plain = subtitle_edit_ops::NormalizePos(snapshot.pristine, raw_start)} : subtitle_edit_ops::RemapPosForLine(line, chars_start);
		auto const *style = ass_style_resolution::ResolveEventStyle(*file, line->Style);
		auto const& baseline = style ? *style : fallback;
		subtitle_edit_ops::ParsedLine parsed(line);
		auto request = EffectiveFontRequestAt(*file, parsed, position.raw, baseline);
		auto reset = [this](std::string_view name) { return ass_style_resolution::ResolveResetStyle(*file, std::string(name)); };
		bool const current_underline = parsed.get_value_with_reset(parsed.block_for_read(position.raw), &AssStyle::underline, "\\u", baseline, reset);
		int weight = selection.effective_weight;
		bool italic = selection.italic;
		bool reliable = true;
		if (selection.implicit_variant_pinned && !selection.variant_modified) {
			auto profile = request.valid && record && resolver ? BuildFontVariantProfileForFamily(*resolver, *record, request.charset, selection.point_size) : std::nullopt;
			reliable = profile && profile->automatic_pinning_reliable;
			if (reliable) {
				auto adjusted = AdjustFamilySelection({.weight = request.effective_weight, .italic = request.italic, .has_explicit_bold = request.has_explicit_bold, .has_explicit_italic = request.has_explicit_italic}, *profile, {.family_changed = true, .allow_replace_explicit = selection.allow_replace_explicit});
				if (adjusted.applied_implicit_selection) {
					weight = adjusted.selection.weight;
					italic = adjusted.selection.italic;
				}
				else {
					weight = request.effective_weight;
					italic = request.italic;
				}
			}
		}
		int shift = 0;
		auto tag = [&](char const *name, std::string const& value) { shift += parsed.set_tag(name, value, position.plain, position.raw + shift); };
		if (ShouldWriteFontFace(request.family, selection.face_name, selection.face_modified))
			tag("\\fn", selection.face_name);
		if (static_cast<int>(std::lround(request.height)) != selection.point_size)
			tag("\\fs", std::to_string(selection.point_size));
		if (reliable && (!request.has_explicit_bold || selection.allow_replace_explicit || selection.weight_modified) && weight != request.effective_weight)
			tag("\\b", weight == 400 ? "0" : weight == 700 ? "1"
														   : std::to_string(weight));
		if (reliable && (!request.has_explicit_italic || selection.allow_replace_explicit || selection.italic_modified) && italic != request.italic)
			tag("\\i", std::to_string(italic));
		if (current_underline != selection.underline)
			tag("\\u", std::to_string(selection.underline));
		if (line == active)
			active_shift = shift;
		if (line->Text.get() != snapshot.pristine)
			changed.push_back(line);
		if (line->Text.get() != snapshot.rendered)
			refresh.push_back(line);
		snapshot.rendered = line->Text.get();
	}
	int const new_start = TextOffsetOf(active->Text.get(), raw_start + active_shift);
	int const new_end = TextOffsetOf(active->Text.get(), raw_end + active_shift);
	text_selection = {.insertion_point = new_end, .selection_start = new_start, .selection_end = new_end};
	font_preview_rendered_selection = text_selection;
	if (permanent) {
		font_preview_lines.clear();
		if (!changed.empty()) {
			RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, _("set subtitle font"));
			UpdateHistoryBookmark();
		}
		else if (!refresh.empty()) {
			file->Commit("", AssFile::COMMIT_DIAG_TEXT, -1, refresh.size() == 1 ? const_cast<AssDialogue *>(refresh.front()) : nullptr, refresh);
			++revision;
			NotifyContentChanged(AssFile::COMMIT_DIAG_TEXT, refresh, false);
		}
		return !changed.empty();
	}
	if (!refresh.empty()) {
		file->Commit("", AssFile::COMMIT_DIAG_TEXT, -1, refresh.size() == 1 ? const_cast<AssDialogue *>(refresh.front()) : nullptr, refresh);
		++revision;
		font_preview_revision = revision;
		NotifyContentChanged(AssFile::COMMIT_DIAG_TEXT, refresh, false);
	}
	return !refresh.empty();
}
bool SubtitleDocument::ApplyFontOverride(std::string const& face, int point_size) {
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (!active || selected_rows.empty() || face.empty() || point_size <= 0)
		return false;
	RetireFontPreview();
	AssStyle const fallback_style;

	std::string const source = active->Text.get();
	int const raw_start = ByteOffsetOf(source, text_selection.selection_start);
	int const raw_end = ByteOffsetOf(source, text_selection.selection_end);
	int const norm_start = subtitle_edit_ops::NormalizePos(source, raw_start);
	auto const chars_start = subtitle_edit_ops::CharacterPos(source, raw_start);

	EnsureHistory();
	UpdateHistoryBookmark();

	std::vector<AssDialogue const *> changed;
	int active_shift = 0;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		int line_raw_start = raw_start;
		int line_norm_start = norm_start;
		if (line != active) {
			auto const start = subtitle_edit_ops::RemapPosForLine(line, chars_start);
			line_raw_start = start.raw;
			line_norm_start = start.plain;
		}
		AssStyle const *style = file->GetStyle(line->Style);
		AssStyle const& event_style = style ? *style : fallback_style;
		std::string const before = line->Text.get();
		subtitle_edit_ops::ParsedLine parsed(line);
		auto const [current_face, current_size] = EffectiveFontAt(*file, parsed, line_raw_start, event_style);
		int shift = 0;
		if (current_face != face)
			shift += parsed.set_tag("\\fn", face, line_norm_start, line_raw_start + shift);
		if (current_size != point_size)
			shift += parsed.set_tag("\\fs", std::to_string(point_size), line_norm_start, line_raw_start + shift);
		if (line->Text.get() != before)
			changed.push_back(line);
		if (line == active)
			active_shift = shift;
	}
	if (changed.empty())
		return false;

	std::string const final_text = active->Text.get();
	int const new_start = TextOffsetOf(final_text, raw_start + active_shift);
	int const new_end = TextOffsetOf(final_text, raw_end + active_shift);
	text_selection = {.insertion_point = new_end, .selection_start = new_start, .selection_end = new_end};
	RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, _("set subtitle font"));
	UpdateHistoryBookmark();
	return true;
}

bool SubtitleDocument::ToggleStyleOverride(StyleOverride style_override) {
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (!active || selected_rows.empty())
		return false;
	RetireFontPreview();

	auto const details = StyleOverrideDetails(style_override);
	std::string const tag(details.tag);
	AssStyle const fallback_style;
	subtitle_edit_ops::ResetStyleResolver const resolve_reset = [this](std::string_view name) -> AssStyle const * {
		return ass_style_resolution::ResolveResetStyle(*file, std::string(name));
	};

	std::string const source = active->Text.get();
	int const raw_start = ByteOffsetOf(source, text_selection.selection_start);
	int const raw_end = ByteOffsetOf(source, text_selection.selection_end);
	auto const start = subtitle_edit_ops::CaptureOverridePosition(source, raw_start);
	auto const end = subtitle_edit_ops::CaptureOverridePosition(source, raw_end);

	// The bookmark describes the pre-edit state, so history is prepared before
	// any row is touched.
	EnsureHistory();
	UpdateHistoryBookmark();

	std::vector<AssDialogue const *> changed;
	int active_shift = 0;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		auto const line_start = start.ForLine(*line, line == active);
		auto const line_end = end.ForLine(*line, line == active);
		AssStyle const *style = file->GetStyle(line->Style);
		AssStyle const& event_style = style ? *style : fallback_style;
		std::string const before = line->Text.get();
		int const shift = subtitle_edit_ops::ToggleStyleTag(*line, event_style, resolve_reset, details.field, tag, line_start.raw, line_end.raw, line_start.plain, line_end.plain);
		if (line->Text.get() != before)
			changed.push_back(line);
		if (line == active)
			active_shift = shift;
	}
	if (changed.empty())
		return false;

	// Only the tag written before the span moves it; the closing tag lands on the
	// end itself, which is also how the shared command shifts a wx selection.
	int const new_start = TextOffsetOf(active->Text.get(), raw_start + active_shift);
	int const new_end = TextOffsetOf(active->Text.get(), raw_end + active_shift);
	text_selection = {.insertion_point = new_end, .selection_start = new_start, .selection_end = new_end};
	RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, details.description);
	UpdateHistoryBookmark();
	return true;
}

std::optional<agi::Color> SubtitleDocument::EffectiveColorAtCaret(ColorSlot slot) const {
	return EffectiveColorAtPosition(slot, text_selection.selection_start);
}

std::optional<agi::Color> SubtitleDocument::EffectiveColorAtPosition(ColorSlot slot, int position) const {
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (!active || selected_rows.empty())
		return std::nullopt;
	auto const details = ColorSlotInfo(slot);
	AssStyle const fallback_style;
	subtitle_edit_ops::ResetStyleResolver const resolve_reset = [this](std::string_view name) -> AssStyle const * {
		return ass_style_resolution::ResolveResetStyle(*file, std::string(name));
	};
	auto const *style = file->GetStyle(active->Style);
	subtitle_edit_ops::ParsedLine parsed(active);
	int const raw_start = ByteOffsetOf(active->Text.get(), position);
	return subtitle_edit_ops::ReadEffectiveColor(parsed, parsed.block_for_read(raw_start), details.target, style ? *style : fallback_style, resolve_reset);
}

bool SubtitleDocument::ApplyColorOverride(ColorSlot slot, agi::Color color) {
	return ApplyColorOverrideAtPosition(slot, color, text_selection.selection_start);
}

bool SubtitleDocument::ApplyColorOverrideAtPosition(ColorSlot slot, agi::Color color, int position) {
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (!active || selected_rows.empty())
		return false;
	RetireFontPreview();
	auto const details = ColorSlotInfo(slot);
	AssStyle const fallback_style;
	subtitle_edit_ops::ResetStyleResolver const resolve_reset = [this](std::string_view name) -> AssStyle const * {
		return ass_style_resolution::ResolveResetStyle(*file, std::string(name));
	};

	std::string const source = active->Text.get();
	int const raw_start = ByteOffsetOf(source, position);
	auto const start = subtitle_edit_ops::CaptureOverridePosition(source, raw_start);

	EnsureHistory();
	UpdateHistoryBookmark();

	std::vector<AssDialogue const *> changed;
	std::optional<int> written_block;
	int active_shift = 0;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		auto const line_start = start.ForLine(*line, line == active);
		AssStyle const *style = file->GetStyle(line->Style);
		AssStyle const& event_style = style ? *style : fallback_style;
		std::string const before = line->Text.get();
		subtitle_edit_ops::ParsedLine parsed(line);
		// The alpha is written only when it changes, so the value in effect at this
		// row's caret has to be read before the colour write replaces it.
		agi::Color const previous = subtitle_edit_ops::ReadEffectiveColor(parsed, parsed.block_for_read(line_start.raw), details.target, event_style, resolve_reset);
		auto const write = subtitle_edit_ops::ApplyColorTag(parsed, details.target, color, previous, line_start.plain, line_start.raw);
		if (line->Text.get() != before)
			changed.push_back(line);
		if (line == active) {
			active_shift = write.shift;
			written_block = write.written_block;
		}
	}
	if (changed.empty())
		return false;

	// Park just past the written tag on the final text. An in-place value
	// replacement has a zero length delta and re-serialization can move positions
	// by more than that, so the block the write reported wins over the caret.
	std::string const final_text = active->Text.get();
	auto const blocks = active->ParseTags();
	auto caret = written_block && *written_block >= 0
					 ? subtitle_edit_ops::GetTagEndInWrittenBlock(blocks, *written_block, details.target.tag, details.target.alt)
					 : std::nullopt;
	if (!caret)
		caret = subtitle_edit_ops::GetTagEndInBlock(blocks, raw_start + active_shift, details.target.tag, details.target.alt);
	int const caret_offset = TextOffsetOf(final_text, caret ? *caret : raw_start + active_shift);
	text_selection = {.insertion_point = caret_offset, .selection_start = caret_offset, .selection_end = caret_offset};
	RecordChange(changed, AssFile::COMMIT_DIAG_TEXT, details.description);
	UpdateHistoryBookmark();
	return true;
}

bool SubtitleDocument::SnapTimingToVideo(int frame, agi::vfr::Framerate const& fps, bool set_start) {
	if (frame < 0 || frame == std::numeric_limits<int>::max() || !fps.IsLoaded())
		throw agi::InvalidInputException(_("Snapping subtitle timing requires a valid video frame and timecodes"));
	int const start = ProjectAssTimeForStorage(fps.TimeAtFrame(frame, agi::vfr::START), AssStorageTimeBoundary::Start, &fps);
	int const end = ProjectAssTimeForStorage(fps.TimeAtFrame(frame, agi::vfr::END), AssStorageTimeBoundary::End, &fps);

	std::set<AssDialogue *> selection;
	std::vector<AssDialogue const *> changed;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		selection.insert(line);
		// Match the shared operation's opposite-boundary adjustment when the
		// chosen frame lies outside the line, but avoid recording a no-op.
		bool const changes_start = (set_start || line->Start > start) && line->Start.GetMillisecond() != start;
		bool const changes_end = (!set_start || line->End < end) && line->End.GetMillisecond() != end;
		if (changes_start || changes_end)
			changed.push_back(line);
	}
	if (changed.empty())
		return false;

	EnsureHistory();
	UpdateHistoryBookmark();
	subtitle_timing_ops::SnapSelectionToVideoRange(selection, start, end, set_start);
	RecordChange(changed, AssFile::COMMIT_DIAG_TIME, _("edit subtitle timing"));
	return true;
}

bool SubtitleDocument::SnapTimingToScene(int frame, int frame_count, std::vector<int> const& keyframes, agi::vfr::Framerate const& fps) {
	if (frame < 0 || frame >= frame_count || !fps.IsLoaded())
		throw agi::InvalidInputException(_("Snapping to a scene requires a valid video frame and timecodes"));
	auto const range = subtitle_timing_ops::ComputeSceneSnapFrameRange(keyframes, frame, frame_count);
	if (!range)
		return false;
	int const start = ProjectAssTimeForStorage(fps.TimeAtFrame(range->start_frame, agi::vfr::START), AssStorageTimeBoundary::Start, &fps);
	int const end = ProjectAssTimeForStorage(fps.TimeAtFrame(range->one_past_end_frame - 1, agi::vfr::END), AssStorageTimeBoundary::End, &fps);
	std::set<AssDialogue *> selection;
	std::vector<AssDialogue const *> changed;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		selection.insert(line);
		if (line->Start.GetMillisecond() != start || line->End.GetMillisecond() != end)
			changed.push_back(line);
	}
	if (changed.empty())
		return false;
	EnsureHistory();
	UpdateHistoryBookmark();
	subtitle_timing_ops::ApplyTimeRangeToSelection(selection, start, end);
	RecordChange(changed, AssFile::COMMIT_DIAG_TIME, _("snap to scene"));
	return true;
}

bool SubtitleDocument::ShiftTimingToCurrentFrame(int frame, agi::vfr::Framerate const& fps) {
	if (frame < 0 || frame == std::numeric_limits<int>::max() || !fps.IsLoaded())
		throw agi::InvalidInputException(_("Shifting subtitle timing requires a valid video frame and timecodes"));
	if (!ActiveLine() || selected_rows.empty())
		return false;
	std::vector<AssDialogue> prepared;
	prepared.reserve(selected_rows.size());
	std::set<AssDialogue *> selection;
	for (int row : selected_rows) {
		prepared.emplace_back(static_cast<AssDialogueBase const&>(*rows[static_cast<std::size_t>(row)]));
		selection.insert(&prepared.back());
	}
	if (!subtitle_timing_ops::ShiftSelectionToStartFrame(selection, ActiveLine(), frame, fps))
		return false;
	std::vector<AssDialogue const *> changed;
	for (std::size_t i = 0; i < selected_rows.size(); ++i) {
		auto const *line = rows[static_cast<std::size_t>(selected_rows[i])];
		if (line->Start.GetMillisecond() != prepared[i].Start.GetMillisecond() || line->End.GetMillisecond() != prepared[i].End.GetMillisecond())
			changed.push_back(line);
	}
	if (changed.empty())
		return false;
	EnsureHistory();
	UpdateHistoryBookmark();
	for (std::size_t i = 0; i < selected_rows.size(); ++i) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(selected_rows[i])]);
		line->Start = prepared[i].Start;
		line->End = prepared[i].End;
	}
	RecordChange(changed, AssFile::COMMIT_DIAG_TIME, _("shift to frame"));
	return true;
}

bool SubtitleDocument::ApplyVideoAlignment(presentation::Revision expected_revision, int expected_line_id, int start_ms, int end_ms, std::string const& text) {
	auto *line = const_cast<AssDialogue *>(ActiveLine());
	if (!line || revision != expected_revision || line->Id != expected_line_id)
		throw agi::InvalidInputException(_("The active subtitle has changed. Reopen the align tool and select the key point again."));
	auto const start = agi::Time(start_ms);
	auto const end = agi::Time(end_ms);
	ValidateTimingRange(start.GetMillisecond(), end.GetMillisecond());
	bool const text_changed = line->Text.get() != text;
	if (!text_changed && line->Start.GetMillisecond() == start.GetMillisecond() && line->End.GetMillisecond() == end.GetMillisecond())
		return false;
	auto prepared_text = line->Text;
	if (text_changed)
		prepared_text = text;
	EnsureHistory();
	UpdateHistoryBookmark();
	line->Start = start;
	line->End = end;
	if (text_changed) {
		line->Text = prepared_text;
		text_selection = {};
	}
	RecordChange({line}, AssFile::COMMIT_DIAG_TIME | (text_changed ? AssFile::COMMIT_DIAG_TEXT : 0), _("Align to video by key point"));
	return true;
}

bool SubtitleDocument::InsertLine(bool before) {
	return InsertLine(before, {});
}

bool SubtitleDocument::InsertLineAtVideoTime(bool before, int video_ms) {
	return InsertLine(before, video_ms);
}

bool SubtitleDocument::InsertLine(bool before, std::optional<int> video_ms) {
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	if (!active)
		return false;
	if (rows.size() == static_cast<std::size_t>(std::numeric_limits<int>::max()))
		throw std::length_error(_("Subtitle document has too many rows"));

	int const duration = config::GetIntOptionOrDefault("Timing/Default Duration", 3000);
	auto inserted = video_ms ? subtitle_editor_ops::CreateLineAtVideoTime(*active, *video_ms, duration)
					: before ? subtitle_editor_ops::CreateLineBeforeActive(*active, file->Events, duration)
							 : subtitle_editor_ops::CreateLineAfterActive(*active, file->Events, duration);
	rows.reserve(rows.size() + 1);
	selected_rows.reserve(1);
	EnsureHistory();
	UpdateHistoryBookmark();
	auto position = file->Events.iterator_to(*active);
	if (!before)
		++position;
	file->Events.insert(position, *inserted);
	auto *line = inserted.release();
	RecordStructuralChange(*line, active->Id, _("line insertion"));
	return true;
}

bool SubtitleDocument::DeleteSelectedLines() {
	if (selected_rows.empty())
		return false;
	std::set<AssDialogue *> selection;
	for (int row : selected_rows)
		selection.insert(const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]));
	int const previous_active_id = ActiveLine() ? ActiveLine()->Id : -1;
	EnsureHistory();
	UpdateHistoryBookmark();
	// Removed rows remain alive through commit, history and host notifications.
	auto deleted = subtitle_editor_ops::DeleteSelectedLines(file->Events, selection);
	RecordStructuralChange(*deleted.active_line, previous_active_id, _("delete lines"));
	return true;
}

bool SubtitleDocument::DuplicateSelectedLines() {
	return DuplicateSelectedLines({}, _("duplicate lines"));
}

bool SubtitleDocument::SplitSelectedLinesAtFrame(int frame, agi::vfr::Framerate const& fps, subtitle_timing_ops::FrameSplitMode mode) {
	if (!file || selected_rows.empty())
		return false;
	if (frame < 0 || frame == std::numeric_limits<int>::max() || !fps.IsLoaded())
		throw agi::InvalidInputException(_("Splitting subtitle timing requires a valid video frame and timecodes"));
	if (mode != subtitle_timing_ops::FrameSplitMode::Before && mode != subtitle_timing_ops::FrameSplitMode::After)
		throw std::invalid_argument("Invalid frame split mode");
	return DuplicateSelectedLines([frame, &fps, mode](AssDialogue& original, AssDialogue& copy) {
		subtitle_timing_ops::ApplyFrameSplit(original, copy, frame, fps, mode);
	},
								  _("split"));
}

bool SubtitleDocument::DuplicateSelectedLines(std::function<void(AssDialogue&, AssDialogue&)> const& adjust_timing, std::string const& description) {
	if (!file || selected_rows.empty())
		return false;
	if (selected_rows.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) - rows.size())
		throw std::length_error(_("Subtitle document has too many rows"));
	std::set<AssDialogue *> selection;
	for (int row : selected_rows)
		selection.insert(const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]));
	rows.reserve(rows.size() + selected_rows.size());
	int const previous_active_id = ActiveLine() ? ActiveLine()->Id : -1;
	EnsureHistory();
	UpdateHistoryBookmark();
	auto duplicated = subtitle_editor_ops::DuplicateLines(*file, selection, adjust_timing);
	RebuildRows();
	selected_rows.clear();
	for (auto const *line : duplicated.ordered_lines)
		selected_rows.push_back(line->Row);
	active_row = duplicated.active_line->Row;
	anchor_row = active_row;
	text_selection = {};
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM, description);
	if (previous_active_id != duplicated.active_line->Id)
		active_line_changed();
	return true;
}

bool SubtitleDocument::JoinSelectedLines(subtitle_edit_ops::JoinMode mode) {
	if (selected_rows.size() < 2)
		return false;
	RetireFontPreview();
	auto *first = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(selected_rows.front())]);
	AssDialogue prepared(static_cast<AssDialogueBase const&>(*first));
	std::vector<AssDialogue *> selection{&prepared};
	selection.reserve(selected_rows.size());
	std::set<AssDialogue *> removed;
	for (std::size_t index = 1; index < selected_rows.size(); ++index) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(selected_rows[index])]);
		selection.push_back(line);
		removed.insert(line);
	}
	subtitle_edit_ops::JoinSelectionIntoFirst(selection, mode);
	int const previous_active_id = ActiveLine() ? ActiveLine()->Id : -1;
	EnsureHistory();
	UpdateHistoryBookmark();
	auto deleted = subtitle_editor_ops::DeleteSelectedLines(file->Events, removed);
	first->Text = prepared.Text;
	first->End = prepared.End;
	RebuildRows();
	active_row = first->Row;
	anchor_row = active_row;
	selected_rows.assign(1, active_row);
	text_selection = {};
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL,
				 mode == subtitle_edit_ops::JoinMode::Karaoke ? _("join as karaoke") : _("join lines"));
	if (previous_active_id != first->Id)
		active_line_changed();
	return true;
}

bool SubtitleDocument::SplitLineAtCursor(SubtitleCursorSplitMode mode, std::optional<int> video_split_ms) {
	if (!file || !ActiveLine() || selected_rows.empty() || (mode == SubtitleCursorSplitMode::Video && !video_split_ms))
		return false;
	if (rows.size() == static_cast<std::size_t>(std::numeric_limits<int>::max()))
		throw std::length_error(_("Subtitle document has too many rows"));
	RetireFontPreview();
	auto *line = const_cast<AssDialogue *>(ActiveLine());
	auto const position = ByteOffsetOf(line->Text.get(), std::min(text_selection.selection_start, text_selection.selection_end));
	auto parts = subtitle_edit_ops::SplitTextAtPosition(line->Text.get(), position);
	AssDialogueBase first = static_cast<AssDialogueBase const&>(*line);
	auto second = std::make_unique<AssDialogue>(*line);
	SubtitleGridFolding::StripMarkers(*file, *second);
	first.Text = std::move(parts.first);
	second->Text = std::move(parts.second);
	std::optional<int> split_ms;
	switch (mode) {
		case SubtitleCursorSplitMode::Estimate:
			split_ms = subtitle_edit_ops::EstimateSplitTime(first.Start.GetMillisecond(), first.End.GetMillisecond(), first.Text.get(), second->Text.get());
			break;
		case SubtitleCursorSplitMode::Preserve: break;
		case SubtitleCursorSplitMode::Video: split_ms = video_split_ms; break;
		default: throw std::invalid_argument("Invalid subtitle cursor split mode");
	}
	if (split_ms) {
		first.End = *split_ms;
		second->Start = *split_ms;
	}
	rows.reserve(rows.size() + 1);
	auto bookmark = CaptureBookmark();
	auto const length = TextOffsetOf(first.Text.get(), static_cast<int>(first.Text.get().size()));
	bookmark.insertion_point = std::clamp(bookmark.insertion_point, 0, length);
	bookmark.selection_start = std::clamp(bookmark.selection_start, 0, length);
	bookmark.selection_end = std::clamp(bookmark.selection_end, 0, length);
	auto const *anchor = anchor_row < 0 ? nullptr : rows[static_cast<std::size_t>(anchor_row)];
	EnsureHistory();
	UpdateHistoryBookmark();
	file->Events.insert(std::next(file->Events.iterator_to(*line)), *second);
	second.release();
	static_cast<AssDialogueBase&>(*line) = std::move(first);
	RestoreBookmark(bookmark);
	anchor_row = anchor ? anchor->Row : -1;
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL, _("split"));
	return true;
}

bool SubtitleDocument::SplitSelectedLinesByWhitespace() {
	if (selected_rows.empty())
		return false;
	RetireFontPreview();
	struct PreparedSplit {
		AssDialogue *line;
		AssDialogueBase first;
		std::vector<std::unique_ptr<AssDialogue>> fragments;
	};
	std::vector<PreparedSplit> prepared;
	prepared.reserve(selected_rows.size());
	std::size_t fragment_count = 0;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		auto parts = subtitle_edit_ops::SplitTextByWhitespace(line->Text.get());
		if (parts.size() < 2)
			continue;
		if (parts.size() - 1 > static_cast<std::size_t>(std::numeric_limits<int>::max()) - rows.size() - fragment_count)
			throw std::length_error(_("Subtitle document has too many rows"));
		fragment_count += parts.size() - 1;
		auto& split = prepared.emplace_back(PreparedSplit{.line = line, .first = static_cast<AssDialogueBase const&>(*line)});
		split.first.Text = std::move(parts.front());
		split.fragments.reserve(parts.size() - 1);
		for (std::size_t index = 1; index < parts.size(); ++index) {
			auto fragment = std::make_unique<AssDialogue>(*line);
			SubtitleGridFolding::StripMarkers(*file, *fragment);
			fragment->Text = std::move(parts[index]);
			split.fragments.push_back(std::move(fragment));
		}
	}
	if (prepared.empty())
		return false;
	rows.reserve(rows.size() + fragment_count);
	selected_rows.reserve(selected_rows.size() + fragment_count);
	auto bookmark = CaptureBookmark();
	bookmark.selected_line_ids.reserve(bookmark.selected_line_ids.size() + fragment_count);
	auto const *anchor = anchor_row < 0 ? nullptr : rows[static_cast<std::size_t>(anchor_row)];
	for (auto const& split : prepared) {
		for (auto const& fragment : split.fragments)
			bookmark.selected_line_ids.push_back(fragment->Id);
		if (split.line->Id == bookmark.active_line_id)
			bookmark.insertion_point = bookmark.selection_start = bookmark.selection_end = 0;
	}
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto& split : prepared) {
		auto position = std::next(file->Events.iterator_to(*split.line));
		for (auto& fragment : split.fragments) {
			file->Events.insert(position, *fragment);
			fragment.release();
		}
		static_cast<AssDialogueBase&>(*split.line) = std::move(split.first);
	}
	RestoreBookmark(bookmark);
	anchor_row = anchor ? anchor->Row : -1;
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL, _("split lines by whitespace"));
	return true;
}

bool SubtitleDocument::SplitSelectedLinesByKaraoke() {
	if (!file || selected_rows.empty())
		return false;
	struct PreparedSplit {
		AssDialogue *line;
		std::vector<std::unique_ptr<AssDialogue>> fragments;
	};
	std::vector<PreparedSplit> prepared;
	prepared.reserve(selected_rows.size());
	std::size_t added_rows = 0, fragment_count = 0;
	for (int row : selected_rows) {
		auto *line = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]);
		auto fragments = [&] {
			if (auto preview = std::ranges::find(font_preview_lines, line, &FontPreviewLine::line);
				preview != font_preview_lines.end() && line->Id == preview->line_id && line->Text.get() == preview->rendered) {
				AssDialogue source(static_cast<AssDialogueBase const&>(*line));
				source.Text = preview->pristine;
				return subtitle_editor_ops::CreateKaraokeSplitLines(*file, source);
			}
			return subtitle_editor_ops::CreateKaraokeSplitLines(*file, *line);
		}();
		if (fragments.empty())
			continue;
		if (fragments.size() - 1 > static_cast<std::size_t>(std::numeric_limits<int>::max()) - rows.size() - added_rows)
			throw std::length_error(_("Subtitle document has too many rows"));
		added_rows += fragments.size() - 1;
		fragment_count += fragments.size();
		prepared.push_back({.line = line, .fragments = std::move(fragments)});
	}
	if (prepared.empty())
		return false;
	rows.reserve(rows.size() + added_rows);
	selected_rows.reserve(fragment_count);
	std::vector<AssDialogue *> generated;
	generated.reserve(fragment_count);
	std::vector<std::unique_ptr<AssDialogue>> removed;
	removed.reserve(prepared.size());
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto& split : prepared) {
		auto const position = file->Events.iterator_to(*split.line);
		for (auto& fragment : split.fragments) {
			file->Events.insert(position, *fragment);
			generated.push_back(fragment.release());
		}
		file->Events.erase(position);
		removed.emplace_back(split.line);
	}
	RebuildRows();
	selected_rows.clear();
	for (auto const *line : generated)
		selected_rows.push_back(line->Row);
	active_row = generated.front()->Row;
	anchor_row = active_row;
	text_selection = {};
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL, _("splitting"));
	active_line_changed();
	return true;
}

subtitle_clipboard::Data SubtitleDocument::CopySelectedLines(agi::vfr::Framerate const& fps) {
	if (selected_rows.empty())
		return {};
	std::vector<AssDialogue *> selection;
	selection.reserve(selected_rows.size());
	for (int row : selected_rows)
		selection.push_back(const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]));
	return subtitle_clipboard::Copy(*file, selection, fps);
}

bool SubtitleDocument::PasteLines(subtitle_clipboard::Data const& data) {
	if (!file)
		return false;
	auto prepared = subtitle_clipboard::PreparePaste(*file, data);
	if (prepared.lines.empty())
		return false;
	if (prepared.lines.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) - rows.size())
		throw std::length_error(_("Subtitle document has too many rows"));
	rows.reserve(rows.size() + prepared.lines.size());
	selected_rows.reserve(prepared.lines.size());
	auto *active = const_cast<AssDialogue *>(ActiveLine());
	int const previous_active_id = active ? active->Id : -1;
	auto *first = prepared.lines.front().get();
	EnsureHistory();
	UpdateHistoryBookmark();
	subtitle_clipboard::RestoreFoldGroups(*file, prepared);
	auto position = active ? file->Events.iterator_to(*active) : file->Events.end();
	for (auto& line : prepared.lines) {
		file->Events.insert(position, *line);
		line.release();
	}
	RebuildRows();
	active_row = first->Row;
	anchor_row = active_row;
	selected_rows.clear();
	for (std::size_t index = 0; index < prepared.lines.size(); ++index)
		selected_rows.push_back(active_row + static_cast<int>(index));
	text_selection = {};
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM, _("paste lines"));
	if (previous_active_id != first->Id)
		active_line_changed();
	return true;
}

paste_over_policy::Plan SubtitleDocument::PreviewPasteOver(std::size_t source_count) const {
	return paste_over_policy::BuildPlan(RowCount(), active_row, selected_rows, source_count);
}

bool SubtitleDocument::PasteOverLines(subtitle_clipboard::Data const& data, std::vector<bool> const& fields) {
	if (!file || selected_rows.empty())
		return false;
	auto enabled = paste_over_policy::NormalizeFields(fields);
	if (std::ranges::none_of(enabled, [](bool value) { return value; }))
		return false;
	RetireFontPreview();
	auto source = subtitle_clipboard::PreparePaste(*file, data, false);
	auto plan = PreviewPasteOver(source.lines.size());
	std::vector<std::pair<AssDialogue *, AssDialogueBase>> prepared;
	std::vector<AssDialogue const *> changed;
	prepared.reserve(plan.targets.size());
	changed.reserve(plan.targets.size());
	bool active_text_changed = false;
	for (std::size_t index = 0; index < plan.targets.size(); ++index) {
		auto *target = const_cast<AssDialogue *>(rows[static_cast<std::size_t>(plan.targets[index])]);
		AssDialogue replacement(static_cast<AssDialogueBase const&>(*target));
		if (!paste_over_policy::ApplyFields(replacement, *source.lines[index], enabled))
			continue;
		active_text_changed |= target == ActiveLine() && target->Text != replacement.Text;
		prepared.emplace_back(target, static_cast<AssDialogueBase const&>(replacement));
		changed.push_back(target);
	}
	if (changed.empty())
		return false;

	EnsureHistory();
	UpdateHistoryBookmark();
	// Staged values retain the target identity and extradata. Assign only that
	// value payload, never the intrusive hook or incoming clipboard metadata.
	for (auto& [target, replacement] : prepared)
		static_cast<AssDialogueBase&>(*target) = std::move(replacement);
	if (active_text_changed)
		text_selection = {};
	RecordChange(changed, AssFile::COMMIT_DIAG_FULL, _("paste over lines"));
	return true;
}

bool SubtitleDocument::MoveSelectedLines(bool up) {
	if (selected_rows.empty())
		return false;
	// A complete selected prefix/suffix has no unselected neighbor to cross.
	// Check before EnsureHistory so boundary no-ops do not create a baseline.
	int const selected_count = static_cast<int>(selected_rows.size());
	if (up ? selected_rows.back() == selected_count - 1 : selected_rows.front() == RowCount() - selected_count)
		return false;
	std::set<AssDialogue *> selection;
	for (int row : selected_rows)
		selection.insert(const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]));
	auto const bookmark = CaptureBookmark();
	auto const *anchor = anchor_row < 0 ? nullptr : rows[static_cast<std::size_t>(anchor_row)];
	EnsureHistory();
	UpdateHistoryBookmark();
	bool const changed = up ? subtitle_grid_ops::MoveSelectionUp(file->Events, selection)
							: subtitle_grid_ops::MoveSelectionDown(file->Events, selection);
	if (!changed)
		return false;
	RestoreBookmark(bookmark);
	anchor_row = anchor ? anchor->Row : -1;
	RecordChange({}, AssFile::COMMIT_ORDER, _("move lines"));
	return true;
}

bool SubtitleDocument::SwapSelectedLines() {
	if (selected_rows.size() != 2)
		return false;
	RetireFontPreview();
	std::set<AssDialogue *> selection;
	for (int row : selected_rows)
		selection.insert(const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]));
	auto const bookmark = CaptureBookmark();
	auto const *anchor = anchor_row < 0 ? nullptr : rows[static_cast<std::size_t>(anchor_row)];
	EnsureHistory();
	UpdateHistoryBookmark();
	subtitle_grid_ops::SwapSelection(selection);
	RestoreBookmark(bookmark);
	anchor_row = anchor ? anchor->Row : -1;
	RecordChange({}, AssFile::COMMIT_ORDER, _("swap lines"));
	return true;
}

bool SubtitleDocument::SortLines(SubtitleSortKey key, bool selected_only) {
	if (rows.size() < 2 || (selected_only && selected_rows.size() < 2))
		return false;
	auto compare = SortComparator(key);
	bool changes_order = false;
	if (selected_only) {
		// AssFile::Sort treats an empty limit as sort-all and sorts each selected
		// contiguous run separately. Test only adjacent pairs inside those runs.
		for (std::size_t index = 1; index < selected_rows.size(); ++index) {
			int const previous = selected_rows[index - 1];
			int const current = selected_rows[index];
			if (current == previous + 1 && compare(*rows[static_cast<std::size_t>(current)], *rows[static_cast<std::size_t>(previous)])) {
				changes_order = true;
				break;
			}
		}
	}
	else
		changes_order = !std::ranges::is_sorted(rows, [compare](auto const *left, auto const *right) { return compare(*left, *right); });
	if (!changes_order)
		return false;

	std::set<AssDialogue *> selection;
	if (selected_only) {
		for (int row : selected_rows)
			selection.insert(const_cast<AssDialogue *>(rows[static_cast<std::size_t>(row)]));
	}
	auto const bookmark = CaptureBookmark();
	auto const *anchor = anchor_row < 0 ? nullptr : rows[static_cast<std::size_t>(anchor_row)];
	EnsureHistory();
	UpdateHistoryBookmark();
	file->Sort(compare, selection);
	RestoreBookmark(bookmark);
	anchor_row = anchor ? anchor->Row : -1;
	RecordChange({}, AssFile::COMMIT_ORDER, _("sort lines"));
	return true;
}

void SubtitleDocument::RecordStructuralChange(AssDialogue const& active, int previous_active_id, std::string const& description) {
	// Publish the new borrowed rows and selection before synchronous observers
	// run, and capture the new bookmark rather than the pre-edit row positions.
	RebuildRows();
	active_row = active.Row;
	anchor_row = active_row;
	selected_rows.assign(1, active_row);
	text_selection = {};
	RecordChange({}, AssFile::COMMIT_DIAG_ADDREM, description);
	if (previous_active_id != active.Id)
		active_line_changed();
}

void SubtitleDocument::RebuildRows() {
	rows.clear();
	int index = 0;
	for (auto& line : file->Events) {
		line.Row = index++;
		rows.push_back(&line);
	}
}

void SubtitleDocument::RestoreBookmark(SubtitleHistoryBookmark const& bookmark) {
	RebuildRows();
	auto selected_ids = bookmark.selected_line_ids;
	std::ranges::sort(selected_ids);
	selected_rows.clear();
	active_row = -1;
	for (auto const *line : rows) {
		if (line->Id == bookmark.active_line_id)
			active_row = line->Row;
		if (std::ranges::binary_search(selected_ids, line->Id))
			selected_rows.push_back(line->Row);
	}
	anchor_row = active_row;
	text_selection = {.insertion_point = bookmark.insertion_point,
					  .selection_start = bookmark.selection_start,
					  .selection_end = bookmark.selection_end};
}

bool SubtitleDocument::RestoreHistory(bool redo) {
	InvalidateAutomaticSave();
	EndTextEdit();
	EndTimingEdit();
	EndMetadataEdit();
	if (redo ? !CanRedo() : !CanUndo())
		return false;
	RetireFontPreview();
	UpdateHistoryBookmark();
	auto const previous = CaptureBookmark();
	// No borrowed row pointers remain while AssFile emits its reset notification.
	rows.clear();
	selected_rows.clear();
	active_row = -1;
	anchor_row = -1;
	try {
		auto restore = [this](SubtitleHistoryBookmark const& bookmark) { RestoreBookmark(bookmark); };
		if (redo)
			history->Redo(*file, restore);
		else
			history->Undo(*file, restore);
	}
	catch (...) {
		RestoreBookmark(previous);
		throw;
	}
	EnsureActiveVisible();
	++revision;
	NotifyContentChanged(AssFile::COMMIT_NEW);
	if (previous.active_line_id != (ActiveLine() ? ActiveLine()->Id : -1))
		active_line_changed();
	return true;
}

bool SubtitleDocument::ApplyScriptProperties(SubtitleScriptProperties const& properties) {
	if (!file)
		return false;
	bool changed = std::ranges::any_of(properties, [this](auto const& property) {
		return file->GetScriptInfo(property.first) != property.second;
	});
	if (!changed)
		return false;
	EnsureHistory();
	for (auto const& [key, value] : properties)
		file->SetScriptInfo(key, value);
	RecordChange({}, AssFile::COMMIT_SCRIPTINFO, _("property changes"));
	return true;
}

bool SubtitleDocument::Undo() { return RestoreHistory(false); }
bool SubtitleDocument::Redo() { return RestoreHistory(true); }

MediaFileReferences SubtitleDocument::GetMediaFileReferences() const {
	if (!file)
		return {};
	auto const paths = ScriptPaths(filename);
	return {.audio = ResolveTimelinePath(paths, file->Properties.audio_file), .video = ResolveTimelinePath(paths, file->Properties.video_file), .secondary_subtitles = ResolveTimelinePath(paths, file->Properties.secondary_subtitles_file)};
}

void SubtitleDocument::SetMediaFileReferences(MediaFileReferences const& references) {
	if (!file)
		return;
	ProjectReferencesUpdate update(file->Properties, ScriptPaths(filename), GetTimelineFileReferences(), references);
	update.committed = true;
}

SecondarySubtitleAssociation SubtitleDocument::GetSecondarySubtitleAssociation() const {
	return file ? ParseSecondaryAssociation(file->Properties, ScriptPaths(filename)) : SecondarySubtitleAssociation{};
}

void SubtitleDocument::SetSecondarySubtitleAssociation(SecondarySubtitleAssociation const& association) {
	if (!file)
		return;
	auto const paths = ScriptPaths(filename);
	ProjectProperties selection;
	selection.video_file = file->Properties.video_file;
	if (association.kind != SecondarySubtitleAssociation::Kind::External && !association.path.empty())
		throw agi::InvalidInputException(_("Only external secondary subtitles may specify a separate file"));
	switch (association.kind) {
		case SecondarySubtitleAssociation::Kind::CurrentScript:
			break;
		case SecondarySubtitleAssociation::Kind::External:
			selection.secondary_subtitles_source = "external";
			selection.secondary_subtitles_file = StoreTimelinePath(paths, association.path);
			break;
		case SecondarySubtitleAssociation::Kind::Embedded:
			selection.secondary_subtitles_source = "embedded";
			break;
		default:
			throw agi::InvalidInputException(_("Invalid secondary subtitle source kind"));
	}
	if (association.track_number)
		selection.secondary_subtitles_track = std::to_string(*association.track_number);
	selection.secondary_subtitles_codec = association.codec_id;
	selection.secondary_subtitles_file_identity = association.file_identity;
	(void)ParseSecondaryAssociation(selection, paths);
	auto& properties = file->Properties;
	properties.secondary_subtitles_file.swap(selection.secondary_subtitles_file);
	properties.secondary_subtitles_source.swap(selection.secondary_subtitles_source);
	properties.secondary_subtitles_track.swap(selection.secondary_subtitles_track);
	properties.secondary_subtitles_codec.swap(selection.secondary_subtitles_codec);
	properties.secondary_subtitles_file_identity.swap(selection.secondary_subtitles_file_identity);
}

void SubtitleDocument::SetGridViewState(int scroll_position) {
	if (!file)
		return;
	file->Properties.active_row = std::clamp(active_row, 0, std::max(0, RowCount() - 1));
	file->Properties.scroll_position = std::clamp(scroll_position, 0, std::max(0, RowCount() - 1));
}

void SubtitleDocument::SetVideoViewState(int position, int aspect_mode, double aspect_ratio, double zoom) {
	if (!file)
		return;
	file->Properties.video_position = position;
	file->Properties.ar_mode = aspect_mode;
	file->Properties.ar_value = aspect_ratio;
	file->Properties.video_zoom = zoom;
}

TimelineFileReferences SubtitleDocument::GetTimelineFileReferences() const {
	if (!file)
		return {};
	auto const paths = ScriptPaths(filename);
	return {.timecodes = ResolveTimelinePath(paths, file->Properties.timecodes_file), .keyframes = ResolveTimelinePath(paths, file->Properties.keyframes_file)};
}

void SubtitleDocument::SetTimelineFileReferences(TimelineFileReferences const& references) {
	if (!file)
		return;
	ProjectReferencesUpdate update(file->Properties, ScriptPaths(filename), references, GetMediaFileReferences());
	update.committed = true;
}

bool SubtitleDocument::PrepareCurrentFileWrite(std::optional<FileFingerprint>& expected, bool automatic) {
	if (confirm_external_overwrite && !external_detection_enabled) {
		expected.reset();
		return true;
	}
	expected = external_file_baseline.value_or(saved_file);
	bool const include_hash = !automatic || external_file_changed;
	auto current = Fingerprint(filename, {}, include_hash);
	bool const unchanged = !include_hash
							   ? current.exists == expected->exists && current.modified_time == expected->modified_time && current.size == expected->size
							   : current == *expected;
	if (unchanged)
		return true;
	if (!confirm_external_overwrite)
		throw agi::InvalidInputException(_("The subtitle file changed on disk; reload it or Save As another file"));
	if (automatic && external_prompt_ready && !external_prompt_ready()) {
		automatic_save_deferred = true;
		return false;
	}
	if (!include_hash)
		current = Fingerprint(filename);
	auto const path = filename;
	auto const version = revision;
	if (!confirm_external_overwrite(current.exists))
		return false;
	if (filename != path || revision != version)
		throw agi::InvalidInputException(_("The subtitle document changed while confirming the save; no file was written"));
	if (Fingerprint(filename) != current)
		throw agi::InvalidInputException(_("The subtitle file changed while the save was pending; no file was written"));
	expected = current;
	return true;
}

void SubtitleDocument::ResumeAutomaticSave() {
	if (!automatic_save_deferred || !external_prompt_ready || !external_prompt_ready())
		return;
	automatic_save_deferred = false;
	if (save_every_change && CanSave() && IsModified() && config::GetBoolOptionOrDefault("App/Auto/Save on Every Change", false))
		save_every_change->Queue();
}

void SubtitleDocument::Save() {
	if (!CanSave())
		throw agi::InvalidInputException(_("Save As an .ass file is required for this document"));
	SaveAs(filename);
}

void SubtitleDocument::SaveAs(agi::fs::path const& path) {
	InvalidateAutomaticSave();
	EndTextEdit();
	EndTimingEdit();
	EndMetadataEdit();
	if (!file)
		throw agi::InvalidInputException(_("No subtitle document is open"));
	if (!agi::fs::HasExtension(path, "ass") && !agi::fs::HasExtension(path, "srt"))
		throw agi::InvalidInputException(_("Choose an ASS or SRT destination"));
	auto destination = path;
	bool const overwrites_current = !filename.empty() && SameFile(destination, filename);
	std::optional<FileFingerprint> expected;
	if (overwrites_current && !PrepareCurrentFileWrite(expected, false))
		throw agi::UserCancelException("Subtitle save cancelled");
	auto verify_current_file = [&] {
		if (expected && *expected != Fingerprint(filename))
			throw agi::InvalidInputException(_("The subtitle file changed while the save was pending; no file was written"));
	};
	verify_current_file();
	RetireFontPreview();
	ProjectReferencesUpdate references(file->Properties, ScriptPaths(destination), GetTimelineFileReferences(), GetMediaFileReferences());
	StagedSubtitleWrite staging{agi::fs::UniquePath(destination.parent_path() / (agi::fs::HasExtension(destination, "srt") ? ".aegisub-gac-save-%%%%%%%%.srt" : ".aegisub-gac-save-%%%%%%%%.ass"))};
	staging.Write(*file, destination, "", config::GetBoolOptionOrDefault("App/Save UI State", true));
	auto const written_fingerprint = Fingerprint(staging.path);
	verify_current_file();
	agi::fs::Rename(staging.path, destination);
	references.committed = true;
	filename.swap(destination);
	saved_file = written_fingerprint;
	external_file_changed = false;
	if (external_detection_enabled)
		external_file_baseline = saved_file;
	if (history)
		history->MarkSaved(history->CurrentRevision());
	++revision;
	file_saved();
}

double SubtitleDocument::CalculateGridCps(int row, presentation::SubtitleGridDisplayOptions const& options) const {
	auto projected = presentation::ProjectSubtitleGridRow(*rows.at(static_cast<std::size_t>(row)), row, {}, {presentation::SubtitleGridColumnIdCps});
	return presentation::CalculateSubtitleGridCps(projected, options);
}

presentation::SubtitleGridWindow SubtitleDocument::QueryRows(int first_row, int row_count) const {
	if (!file)
		return {.revision = revision};
	presentation::VisibleSubtitleRowsRequest request;
	request.first_row = std::clamp(first_row, 0, DisplayRowCount());
	request.row_count = std::clamp(row_count, 0, std::min(MaxWindowRows, DisplayRowCount() - request.first_row));
	auto const *active = active_row >= 0 ? rows[static_cast<std::size_t>(active_row)] : nullptr;

	auto window = presentation::BuildFoldedSubtitleGridWindow(file->Folding().DisplayRows(), request, revision, [&](AssDialogue const& line) {
		presentation::SubtitleGridRowState state;
		state.active = &line == active;
		state.selected = std::ranges::binary_search(selected_rows, line.Row);
		state.collides_with_active = active && !state.active && line.CollidesWith(active);
		return state;
	});
	// The shared projection first copies the requested rows' full strings; this
	// bounds retained display data, not transient memory for a very long line.
	for (auto& row : window.rows) {
		BoundField(row.style);
		BoundField(row.actor);
		BoundField(row.effect);
		BoundField(row.text);
	}
	return window;
}

void SubtitleDocument::ApplySelection(subtitle_grid_selection_policy::SelectionPlan const& plan) {
	if (!plan.handled)
		return;

	bool const selection_changed = plan.set_selection && selected_rows != plan.selected_rows;
	bool const active_changed = plan.set_active && active_row != plan.active_row;
	bool const changed = active_changed || (plan.set_selection && selected_rows != plan.selected_rows) || anchor_row != plan.anchor_row;
	if (changed)
		RetireFontPreview();
	if (plan.set_selection)
		selected_rows = plan.selected_rows;
	if (plan.set_active)
		active_row = plan.active_row;
	anchor_row = plan.anchor_row;
	if (active_changed)
		text_selection = {};
	EnsureActiveVisible();
	if (changed) {
		EndTextEdit();
		EndTimingEdit();
		EndMetadataEdit();
		UpdateHistoryBookmark();
		++revision;
		if (selection_changed)
			selected_set_changed();
		if (active_changed)
			active_line_changed();
	}
}

void SubtitleDocument::SelectAllLines() {
	if (!file)
		return;
	std::vector<int> selection;
	selection.reserve(rows.size());
	for (int row = 0; row < RowCount(); ++row)
		selection.push_back(row);
	ApplySelection({.handled = true, .set_selection = true, .anchor_row = anchor_row, .selected_rows = std::move(selection)});
}

subtitle_grid_selection_policy::SelectionPlan SubtitleDocument::SelectMouse(
	int target_row,
	subtitle_grid_selection_policy::ModifierState modifiers,
	bool dragging,
	bool double_click) {
	subtitle_grid_selection_policy::MouseSelectionInput input;
	input.row_count = RowCount();
	input.target_row = target_row;
	input.anchor_row = anchor_row;
	input.selected_rows = selected_rows;
	input.click = !dragging && !double_click;
	input.double_click = double_click;
	input.dragging = dragging;
	input.modifiers = modifiers;
	auto plan = subtitle_grid_selection_policy::PlanMouseSelection(std::move(input));
	ApplySelection(plan);
	return plan;
}

subtitle_grid_selection_policy::SelectionPlan SubtitleDocument::SelectKeyboard(
	int target_row,
	subtitle_grid_selection_policy::ModifierState modifiers) {
	subtitle_grid_selection_policy::KeyboardSelectionInput input;
	input.row_count = RowCount();
	input.target_row = target_row;
	input.active_row = active_row;
	input.anchor_row = anchor_row;
	input.selected_rows = selected_rows;
	input.modifiers = modifiers;
	auto plan = subtitle_grid_selection_policy::PlanKeyboardSelection(std::move(input));
	ApplySelection(plan);
	return plan;
}

}

namespace aegisub::gacui {
namespace {
struct StyleReferenceEdit {
	std::string const& source;
	std::string const& replacement;
	bool replace;
	bool found = false;
	static void Visit(std::string const& tag, AssOverrideParameter *parameter, void *context) {
		auto& edit = *static_cast<StyleReferenceEdit *>(context);
		if (tag != "\\r" || parameter->GetType() != VariableDataType::TEXT || parameter->Get<std::string>() != edit.source)
			return;
		edit.found = true;
		if (edit.replace)
			parameter->Set(edit.replacement);
	}
};
bool EditStyleReferences(AssDialogue& line, std::string const& source, std::string const& replacement, bool replace) {
	StyleReferenceEdit edit{.source = source, .replacement = replacement, .replace = replace};
	if (line.Style == source) {
		edit.found = true;
		if (replace)
			line.Style = replacement;
	}
	auto blocks = line.ParseTags();
	for (auto const& block : blocks)
		if (auto *overrides = dynamic_cast<AssDialogueBlockOverride *>(block.get()))
			overrides->ProcessParameters(&StyleReferenceEdit::Visit, &edit);
	if (replace && edit.found)
		line.UpdateText(blocks);
	return edit.found;
}
}

std::unique_ptr<AssStyle> SubtitleDocument::ActiveStyle() const {
	if (!file)
		return {};
	auto const *active = ActiveLine();
	auto *style = active ? file->GetStyle(active->Style) : nullptr;
	if (!style)
		style = file->GetStyle("Default");
	if (!style && !file->Styles.empty())
		style = &file->Styles.front();
	return style ? std::make_unique<AssStyle>(*style) : nullptr;
}

bool SubtitleDocument::HasStyleReferences(std::string const& name) const {
	if (!file)
		return false;
	for (auto const& line : file->Events) {
		AssDialogue staged(static_cast<AssDialogueBase const&>(line));
		if (EditStyleReferences(staged, name, name, false))
			return true;
	}
	return false;
}

bool SubtitleDocument::ApplyStyle(std::string const& original_name, AssStyle const& edited, bool rename_references) {
	if (!file)
		return false;
	auto *original = file->GetStyle(original_name);
	if (!original)
		throw std::runtime_error(_("The style being edited no longer exists."));
	return ApplyStyleEntry(original, edited, rename_references);
}

bool SubtitleDocument::ApplyManagedStyle(int index, AssStyle const& edited, bool rename_references) {
	if (!file)
		return false;
	if (index == -1)
		return ApplyStyleEntry(nullptr, edited, false);
	if (index < 0 || std::cmp_greater_equal(index, file->Styles.size()))
		throw std::runtime_error(_("The style being edited no longer exists."));
	auto position = file->Styles.begin();
	std::advance(position, index);
	return ApplyStyleEntry(&*position, edited, rename_references);
}

bool SubtitleDocument::ApplyStyleEntry(AssStyle *original, AssStyle const& edited, bool rename_references) {
	RetireFontPreview();
	AssStyle staged(edited);
	std::ranges::replace(staged.name, ',', ';');
	auto *conflict = file->GetStyle(staged.name);
	if (conflict && conflict != original)
		throw std::runtime_error(_("There is already a style with this name. Please choose another name."));
	staged.UpdateData();
	if (original && staged.GetEntryData() == original->GetEntryData())
		return false;
	auto original_name = original ? original->name : std::string();
	auto insertion = original ? std::unique_ptr<AssStyle>() : std::make_unique<AssStyle>(staged);
	std::vector<std::pair<AssDialogue *, AssDialogueBase>> references;
	if (original && rename_references && staged.name != original_name) {
		for (auto& line : file->Events) {
			AssDialogue changed(static_cast<AssDialogueBase const&>(line));
			if (EditStyleReferences(changed, original_name, staged.name, true))
				references.emplace_back(&line, static_cast<AssDialogueBase const&>(changed));
		}
	}
	EnsureHistory();
	UpdateHistoryBookmark();
	if (original)
		*original = staged;
	else
		file->Styles.push_back(*insertion.release());
	for (auto& [line, changed] : references)
		static_cast<AssDialogueBase&>(*line) = changed;
	RecordChange({}, AssFile::COMMIT_STYLES | (references.empty() ? 0 : AssFile::COMMIT_DIAG_FULL), _("style change"));
	return true;
}
}
