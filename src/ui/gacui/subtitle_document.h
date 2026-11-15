#pragma once

#include "paste_over_policy.h"
#include "font_face_dialog_types.h"
#include "font_portability_audit.h"
#include "font_family_selection_model.h"
#include "presentation/presentation_contract.h"
#include "presentation/subtitle_grid_display.h"
#include "subtitle_clipboard.h"
#include "subtitle_edit_ops.h"
#include "subtitle_grid_folding.h"
#include "subtitle_grid_selection_policy.h"
#include "subtitle_history.h"
#include "subtitle_format_txt.h"
#include "subtitle_format_microdvd.h"
#include "subtitle_format_mkv.h"
#include "selection_anchor.h"
#include "selection_navigation_history.h"
#include "subtitle_timing_ops.h"
#include "search_replace_types.h"
#include "visual_text_edit.h"
#include "motion_track_workflow.h"
#include "motion_track/apply_source.h"

#include <libaegisub/color.h>
#include <libaegisub/fs_fwd.h>
#include <libaegisub/signal.h>

#include <chrono>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <map>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class AssDialogue;
class AssDialogueBlock;
class AssFile;
class AssStyle;
struct ResampleSettings;
struct VideoPropertyUpdateInput;
struct VideoPropertyUpdatePlan;
struct SearchReplaceSettings;
namespace agi::vfr {
class Framerate;
}

namespace aegisub::gacui {

struct SubtitleImportSettings {
	std::optional<TXTImportSettings> text;
	std::optional<MicroDVDImportSettings> microdvd;
	std::optional<MKVImportSettings> matroska;
	void ValidateFor(agi::fs::path const& path) const;
};

class SaveEveryChange;
class ExternalFileChanges;
class SecondarySubtitleWatch;

struct TimingProcessorSettings;
struct TimingProcessorReference;

enum class SelectLinesAction { Set,
							   Add,
							   Subtract,
							   Intersect };

enum class SubtitleCursorSplitMode { Estimate,
									 Preserve,
									 Video };

enum class SubtitleSortKey { Start,
							 End,
							 Style,
							 Actor,
							 Effect,
							 Layer,
							 Text,
							 TextStripped,
							 TextLength,
							 TextStrippedLength };

enum class SubtitleFoldAction { Create,
								Toggle,
								Expand,
								Collapse,
								Clear,
								ExpandAll,
								CollapseAll,
								ClearAll };

// Offsets in the committed editor text, measured in UTF-16 code units (GacUI
// wchar positions), not UTF-8 bytes. ASS line breaks are the two characters \N.
struct SubtitleTextSelection {
	int insertion_point = 0;
	int selection_start = 0;
	int selection_end = 0;
};

struct SubtitleTimingEdit {
	int row = -1;
	std::int64_t start_ms = 0;
	std::int64_t end_ms = 0;
};

// A nullable per-field metadata change. A null optional leaves that field
// untouched; margins mirror the dialogue array order (left, right, vertical).
struct SubtitleMetadataEdit {
	std::optional<bool> comment;
	std::optional<int> layer;
	std::optional<std::string> style;
	std::optional<std::string> actor;
	std::optional<std::string> effect;
	std::optional<std::array<int, 3>> margins;
};

// A boolean ASS override carried by an edit-box toggle button. The flag names
// the style field the current state is read from, so an event style or a \r
// reset decides what the next press writes.
enum class StyleOverride { Bold,
						   Italic,
						   Underline,
						   Strikeout };

// An edit-box colour button, in wx's order. Each names the style field holding
// the default colour and the override tags that carry it.
enum class ColorSlot { Primary,
					   Secondary,
					   Outline,
					   Shadow };

struct MediaFileReferences {
	agi::fs::path audio;
	agi::fs::path video;
	agi::fs::path secondary_subtitles;
};

struct SecondarySubtitleAssociation {
	enum class Kind { CurrentScript,
					  External,
					  Embedded };
	Kind kind = Kind::CurrentScript;
	// Embedded selections use the associated video rather than a separate path.
	agi::fs::path path;
	std::optional<std::uint64_t> track_number;
	std::string codec_id;
	std::string file_identity;
};

struct TimelineFileReferences {
	agi::fs::path timecodes;
	agi::fs::path keyframes;
};

using SubtitleScriptProperties = std::vector<std::pair<std::string, std::string>>;

// Owns the ASS document and host-local selection. All edits use the same
// SubtitleHistory implementation as the wx document controller.
struct ShiftTimesSettings;
struct ShiftTimesResult;
class SubtitleDocument {
	friend class SaveEveryChange;
	friend class ExternalFileChanges;
	friend class SecondarySubtitleWatch;
	friend class SecondarySubtitleLoader;
	std::unique_ptr<SaveEveryChange> save_every_change;
	std::function<void()> before_automatic_save;
	std::function<void(std::string const&)> automatic_save_status;
	void InvalidateAutomaticSave();
	struct FileFingerprint {
		bool exists = false;
		std::int64_t modified_time = 0;
		std::uint64_t size = 0;
		std::uint64_t hash = 0;
		bool operator==(FileFingerprint const&) const = default;
	};

	std::unique_ptr<AssFile> file;
	std::unique_ptr<SubtitleHistory> history;
	motion_track::MotionTrackApplySource motion_track_source;
	std::uint64_t motion_track_identity = 0;
	std::uint64_t next_motion_track_identity = 0;
	std::vector<std::vector<int>> motion_track_current_groups;
	bool motion_track_applying = false;
	bool motion_track_clear_pending = false;
	std::vector<AssDialogue const *> rows;
	std::vector<int> selected_rows;
	agi::fs::path filename;
	FileFingerprint saved_file;
	std::optional<FileFingerprint> external_file_baseline;
	std::function<bool()> external_prompt_ready;
	std::function<bool(bool)> confirm_external_overwrite;
	bool external_detection_enabled = false;
	bool external_file_changed = false;
	bool automatic_save_deferred = false;
	bool PrepareCurrentFileWrite(std::optional<FileFingerprint>& expected, bool automatic);
	void ResumeAutomaticSave();
	agi::signal::Signal<> file_saved;
	SubtitleTextSelection text_selection;
	presentation::Revision revision = 0;
	presentation::Revision committed_revision = 0;
	int active_row = -1;
	int anchor_row = -1;
	selection_navigation_history::History selection_navigation;
	selection_anchor::Anchor pinned_selection_anchor;
	int navigation_active_id = 0;
	bool restoring_selection_navigation = false;
	void SyncSelectionNavigation();
	void ResetSelectionNavigation();
	[[nodiscard]] std::optional<int> SelectionRowById(int line_id) const;
	bool NavigateSelectionHistory(bool forward);
	int text_commit_id = -1;
	int timing_commit_id = -1;
	int metadata_commit_id = -1;
	std::chrono::steady_clock::time_point last_text_edit;
	agi::signal::Signal<> content_changed;
	agi::signal::Signal<AssFileCommitDetails> commit_details;
	void NotifyContentChanged(int type, AssDialogueCommitSpan changed = {}, bool committed = true);
	agi::signal::Signal<> active_line_changed;
	agi::signal::Signal<> text_selection_changed;
	agi::signal::Signal<> selected_set_changed;

	struct FontPreviewLine {
		AssDialogue *line;
		int line_id;
		std::string pristine;
		std::string rendered;
	};
	std::vector<FontPreviewLine> font_preview_lines;
	SubtitleTextSelection font_preview_selection;
	SubtitleTextSelection font_preview_rendered_selection;
	std::vector<int> font_preview_rows;
	int font_preview_active = -1;
	presentation::Revision font_preview_revision = 0;
	bool ValidateFontPreview();
	void RetireFontPreview();
	[[nodiscard]] SubtitleTextSelection RetireFontPreview(SubtitleTextSelection const& before);
	bool ApplyFontSelection(FontFaceDialogSelection const& selection, FontFamilySelectionModel const& model, bool permanent);
	static FileFingerprint Fingerprint(agi::fs::path const& path, std::stop_token const& stop = {}, bool include_hash = true);
	void ApplySelection(subtitle_grid_selection_policy::SelectionPlan const& plan);
	[[nodiscard]] SubtitleHistoryBookmark CaptureBookmark() const;
	void UpdateHistoryBookmark();
	void EnsureHistory();
	[[nodiscard]] int HistoryLimit() const;
	void RebuildRows();
	void RestoreBookmark(SubtitleHistoryBookmark const& bookmark);
	bool RestoreHistory(bool redo);
	void RecordChange(std::vector<AssDialogue const *> const& changed, int type, std::string const& description, int *amend_id = nullptr);
	bool PublishResolutionChange(AssFile& prepared, int type, std::string const& description);
	void RecordStructuralChange(AssDialogue const& active, int previous_active_id, std::string const& description);
	bool InsertLine(bool before, std::optional<int> video_ms);
	bool DuplicateSelectedLines(std::function<void(AssDialogue&, AssDialogue&)> const& adjust_timing, std::string const& description);
	bool ApplyStyleEntry(AssStyle *original, AssStyle const& edited, bool rename_references);

	public:
	static constexpr int MaxWindowRows = 512;
	static constexpr std::size_t MaxFieldBytes = 4096;
	static std::string BoundGridField(std::string_view value);

	SubtitleDocument();
	~SubtitleDocument();
	SubtitleDocument(SubtitleDocument const&) = delete;
	SubtitleDocument& operator=(SubtitleDocument const&) = delete;

	// Replace with an untitled default ASS document and a fresh history baseline.
	void New();

	// Parsing and indexing finish before replacing the current document. Errors
	// and cancellation leave the current file, history and selection unchanged.
	void Load(agi::fs::path const& source_path, std::string const& encoding = "UTF-8", std::stop_token const& stop = {}, SubtitleImportSettings const& settings = {}, std::shared_ptr<agi::SingleChoiceInteractionSink> choices = {}, std::shared_ptr<agi::BackgroundRunnerFactory> runners = {});

	// Publish a worker-prepared document with fresh selection and a local revision.
	// The source receives the previous document and remains valid for destruction.
	void Adopt(SubtitleDocument&& loaded, bool restore_ui_state = false);

	[[nodiscard]] bool HasDocument() const { return static_cast<bool>(file); }
	[[nodiscard]] int RowCount() const { return static_cast<int>(rows.size()); }
	[[nodiscard]] int DisplayRowCount() const;
	[[nodiscard]] int DisplayToSourceRow(int display_row) const;
	[[nodiscard]] int SourceToDisplayRow(int source_row) const;
	[[nodiscard]] SubtitleGridDisplayRow DisplayRow(int display_row) const;
	[[nodiscard]] std::vector<SubtitleGridFolding::Group> FoldGroups() const;
	[[nodiscard]] bool CanFold(SubtitleFoldAction action, std::optional<int> source_row = {}) const;
	bool ApplyFold(SubtitleFoldAction action, std::optional<int> source_row = {});
	bool EnsureActiveVisible();
	[[nodiscard]] presentation::Revision Revision() const { return revision; }
	[[nodiscard]] presentation::Revision CommittedRevision() const { return committed_revision; }
	[[nodiscard]] std::unique_ptr<AssFile> CreateSaveSnapshot() const;
	[[nodiscard]] int ActiveRow() const { return active_row; }
	[[nodiscard]] int AnchorRow() const { return anchor_row; }
	[[nodiscard]] std::vector<int> const& SelectedRows() const { return selected_rows; }
	enum class AnchorAction { None,
							  Pinned,
							  Returned,
							  Cleared,
							  Missing };
	struct AnchorResult {
		AnchorAction action = AnchorAction::None;
		int row = -1;
	};
	[[nodiscard]] bool CanNavigateSelectionBack() const;
	[[nodiscard]] bool CanNavigateSelectionForward() const;
	bool NavigateSelectionBack();
	bool NavigateSelectionForward();
	[[nodiscard]] std::optional<selection_anchor::Snapshot> GetSelectionAnchor() const;
	AnchorResult ToggleSelectionAnchor();
	bool MoveActiveLine(bool forward);
	[[nodiscard]] agi::fs::path const& Path() const { return filename; }
	[[nodiscard]] MediaFileReferences GetMediaFileReferences() const;
	void SetMediaFileReferences(MediaFileReferences const& references);
	// Legacy file-only associations are external; malformed selections throw.
	[[nodiscard]] SecondarySubtitleAssociation GetSecondarySubtitleAssociation() const;
	// Metadata only: preserves history, dirty state and the primary selection.
	void SetSecondarySubtitleAssociation(SecondarySubtitleAssociation const& association);
	void SetVideoViewState(int position, int aspect_mode, double aspect_ratio, double zoom);
	void SetGridViewState(int scroll_position);
	[[nodiscard]] TimelineFileReferences GetTimelineFileReferences() const;
	void SetTimelineFileReferences(TimelineFileReferences const& references);
	[[nodiscard]] bool IsModified() const;
	[[nodiscard]] bool CanSave() const;
	[[nodiscard]] bool CanUndo() const;
	[[nodiscard]] bool CanRedo() const;
	// Borrowed until the next document mutation. Media consumers copy into their
	// existing worker-owned snapshots; they never mutate this document.
	[[nodiscard]] AssFile const *ReadOnlyFile() const { return file.get(); }
	bool ApplyVisualEdit(presentation::Revision expected_revision, std::span<VisualTextEdit const> edits, std::string const& description);
	bool ApplyVisualSelection(std::vector<int> selected, int active);
	[[nodiscard]] std::optional<MotionTrackDocumentCapture> PrepareMotionTrackSource(agi::vfr::Framerate const& timecodes, int frame_count) const;
	[[nodiscard]] std::optional<MotionTrackDocumentCapture> CaptureMotionTrackSource(agi::vfr::Framerate const& timecodes, int frame_count, bool keep_existing);
	[[nodiscard]] bool IsApplyingMotionTrack() const { return motion_track_applying; }
	void ClearMotionTrackSource();
	[[nodiscard]] bool MotionTrackSourceCurrent(std::uint64_t identity, agi::vfr::Framerate const& timecodes) const;
	[[nodiscard]] motion_track::MotionTrackApplyPlan BuildMotionTrackPlan(std::uint64_t identity, motion_track::ApplyPlanInput const& input) const;
	bool ApplyMotionTrackPlan(std::uint64_t identity, presentation::Revision expected_revision,
							  motion_track::MotionTrackApplyPlan const& plan, agi::vfr::Framerate const& timecodes,
							  std::string& message);
	void ExportMotionTrackDebug(std::ostream& output, std::uint64_t identity,
								motion_track::ApplyPlanInput const& input, motion_track::MotionTrackApplyPlan const& plan,
								motion_track::MotionTrackSnapshot const *snapshot, std::string const& version) const;
	bool RunAutomation(presentation::Revision expected_revision, std::function<void(AssFile&)> const& run);
	bool ApplyAutomationSelection(std::vector<int> selected, int active);
	[[nodiscard]] std::string AutomationScriptReferences() const;
	void SetAutomationScriptReferences(std::string references);
	[[nodiscard]] std::map<std::string, std::string> AutomationSettings() const;
	void SetAutomationSettings(std::map<std::string, std::string> settings);
	[[nodiscard]] AssDialogue const *ActiveLine() const;
	DEFINE_SIGNAL_ADDERS(content_changed, AddContentChangedListener)
	DEFINE_SIGNAL_ADDERS(file_saved, AddFileSavedListener)
	DEFINE_SIGNAL_ADDERS(commit_details, AddCommitDetailsListener)
	DEFINE_SIGNAL_ADDERS(active_line_changed, AddActiveLineChangedListener)
	DEFINE_SIGNAL_ADDERS(text_selection_changed, AddTextSelectionChangedListener)
	DEFINE_SIGNAL_ADDERS(selected_set_changed, AddSelectedSetChangedListener)

	// Unlike QueryRows, this is the complete editable UTF-8 text. The reference
	// is borrowed until the next edit, undo/redo, load, or document adoption.
	[[nodiscard]] std::string const& ActiveText() const;
	[[nodiscard]] SubtitleTextSelection TextSelection() const { return text_selection; }
	void SetTextSelection(SubtitleTextSelection const& selection);
	// Before/after offsets refer to committed, normalized text (physical line
	// breaks in the draft count as two UTF-16 units after conversion to ASS \N).
	bool ApplyText(std::string const& text, SubtitleTextSelection const& before = {}, SubtitleTextSelection const& after = {});
	// Splices text over the current selection and leaves the selection covering the
	// inserted text, as the insert-original command does.
	bool ReplaceSelectionWithText(std::string const& replacement);
	// Live body updates follow the selected rows and coalesce until navigation,
	// another edit kind, Save, or 30 seconds without typing.
	[[nodiscard]] static std::string NormalizeBodyText(std::string_view text);
	bool UpdateText(std::string const& text, SubtitleTextSelection const& before, SubtitleTextSelection const& after);
	void EndTextEdit() { text_commit_id = -1; }
	void EndTimingEdit() { timing_commit_id = -1; }
	void EndMetadataEdit() { metadata_commit_id = -1; }
	// One transaction for the active text draft and an optional selected-row
	// timing draft. Validation of both precedes any document mutation.
	bool ApplyEdit(std::string const& text, SubtitleTextSelection const& before,
				   SubtitleTextSelection const& after,
				   std::optional<std::pair<std::int64_t, std::int64_t>> timing = {});
	// Timing applies to the selected rows, even when the active row is outside
	// that selection. Invalid inputs throw before changing history or content;
	// an empty selection or unchanged timing returns false.
	bool ApplyTiming(std::int64_t start_ms, std::int64_t end_ms);
	bool ApplyTiming(std::vector<SubtitleTimingEdit> const& edits, bool coalesce = false);
	// Metadata applies to the selected rows. Layer is clamped to [0, 0x7fffffff]
	// and margins to [-10000, 10000] to match the wx spin controls; style, actor
	// and effect are bounded to MaxFieldBytes. An empty selection or an edit
	// whose effective values all match returns false without touching history.
	bool ApplyMetadata(SubtitleMetadataEdit const& edit, bool coalesce = false);
	bool ApplyStylingAssistantStyle(std::string const& name);
	// Toggle a boolean override over the selected rows, addressing them from the
	// active row's caret like the wx command: the state read honours \r resets, a
	// nonempty selection flips only the selected span, and one undo entry covers
	// every row. The active row's selection moves past the tags written before it.
	bool ToggleStyleOverride(StyleOverride style_override);
	// The colour a slot's button offers: the value in effect at the active row's
	// caret including its alpha, so a preceding \r reset decides the seed.
	[[nodiscard]] std::optional<agi::Color> EffectiveColorAtCaret(ColorSlot slot) const;
	// Explicit UTF-16 target for a non-text colour swatch; reading it leaves the
	// current bookmark intact, including when its dialog is cancelled.
	[[nodiscard]] std::optional<agi::Color> EffectiveColorAtPosition(ColorSlot slot, int position) const;
	// Write a colour at the caret of every selected row, with its alpha tag only
	// when the alpha changes. The active row's selection parks just past the
	// written tag, as it does under wx, and one Undo reverses the whole set.
	bool ApplyColorOverride(ColorSlot slot, agi::Color color);
	// Like the caret command, but addresses the tag from an explicit UTF-16
	// position while retaining the current bookmark as the transaction before-state.
	bool ApplyColorOverrideAtPosition(ColorSlot slot, agi::Color color, int position);
	// The face and point size in effect at the active row's caret, resolved with
	// reset tags and the face/size overrides, to seed the font dialog.
	[[nodiscard]] std::optional<std::pair<std::string, int>> EffectiveFontAtCaret() const;
	// Write the chosen face and size at the caret of every selected row, tagging
	// only the part that actually differs so a selection that keeps the style's own
	// font gains no redundant override.
	std::vector<AssStyle> StyleManagerStyles() const;
	bool ApplyStyleManagerStyles(std::vector<AssStyle> styles, std::string const& description);
	bool AttachFiles(std::vector<agi::fs::path> const& paths, std::string const& description);
	bool DeleteAttachments(std::vector<int> indices);
	ShiftTimesResult ShiftTimes(ShiftTimesSettings const& settings, agi::vfr::Framerate const& fps);
	bool ProcessTiming(TimingProcessorSettings const& settings, TimingProcessorReference const& reference, presentation::Revision expected_revision);
	bool ResampleResolution(ResampleSettings const& settings, presentation::Revision expected_revision);
	bool ApplyVideoProperties(VideoPropertyUpdateInput const& input, VideoPropertyUpdatePlan const& plan, presentation::Revision expected_revision);
	FontPortabilityAuditApplyResult ApplyFontPortabilityAudit(FontPortabilityAuditPlan const& plan, std::span<std::size_t const> names, std::span<std::size_t const> variants, FontPortabilityAuditOptions options, FontVariantAuditProfileProvider const& profile_provider, presentation::Revision expected_revision);
	bool ApplyKaraokeCopier(std::vector<std::pair<int, std::string>> const& edits, presentation::Revision expected_revision);
	[[nodiscard]] std::string StyleManagerCleanPreview() const;
	bool CleanStyleManagerStyles(presentation::Revision expected_revision);
	[[nodiscard]] std::string StyleManagerCatalog() const;
	void SetStyleManagerCatalog(std::string catalog);
	bool ApplyFontOverride(std::string const& face, int point_size);
	[[nodiscard]] std::unique_ptr<AssStyle> ActiveStyle() const;
	[[nodiscard]] bool HasStyleReferences(std::string const& name) const;
	bool ApplyStyle(std::string const& original_name, AssStyle const& edited, bool rename_references);
	bool ApplyManagedStyle(int index, AssStyle const& edited, bool rename_references);
	[[nodiscard]] std::optional<FontFaceDialogSelection> EffectiveFontSelectionAtCaret(FontFamilySelectionModel const& model) const;
	bool BeginFontPreview();
	bool PreviewFontSelection(FontFaceDialogSelection const& selection, FontFamilySelectionModel const& model);
	bool CommitFontSelection(FontFaceDialogSelection const& selection, FontFamilySelectionModel const& model);
	void CancelFontPreview();
	[[nodiscard]] std::optional<std::pair<std::int64_t, std::int64_t>> TimingRange(int row) const;
	bool SnapTimingToVideo(int frame, agi::vfr::Framerate const& fps, bool set_start);
	bool SnapTimingToScene(int frame, int frame_count, std::vector<int> const& keyframes, agi::vfr::Framerate const& fps);
	bool ShiftTimingToCurrentFrame(int frame, agi::vfr::Framerate const& fps);
	bool ApplyVideoAlignment(presentation::Revision expected_revision, int expected_line_id, int start_ms, int end_ms, std::string const& text);
	// Structural edits share wx timing and survivor-selection policies. Insert
	// requires an active row; delete requires a nonempty row selection.
	bool InsertLine(bool before);
	bool InsertLineAtVideoTime(bool before, int video_ms);
	bool DeleteSelectedLines();
	bool DuplicateSelectedLines();
	bool SplitSelectedLinesAtFrame(int frame, agi::vfr::Framerate const& fps, subtitle_timing_ops::FrameSplitMode mode);
	bool JoinSelectedLines(subtitle_edit_ops::JoinMode mode);
	bool RecombineSelectedLines();
	[[nodiscard]] bool CanAdjoinSelection() const;
	bool AdjoinSelection(bool set_start);
	bool SplitSelectedLinesByWhitespace();
	bool SplitSelectedLinesByKaraoke();
	bool SplitLineAtCursor(SubtitleCursorSplitMode mode, std::optional<int> video_split_ms = {});
	// Clipboard transport belongs to the host. Copy has no history/content
	// effects; Paste inserts before active, or at end of a loaded empty file.
	[[nodiscard]] subtitle_clipboard::Data CopySelectedLines(agi::vfr::Framerate const& fps);
	bool PasteLines(subtitle_clipboard::Data const& data);
	[[nodiscard]] paste_over_policy::Plan PreviewPasteOver(std::size_t source_count) const;
	// Replaces only enabled fields of existing rows, preserving IDs, metadata,
	// order and selection. A changed active body clears its text caret; other
	// field changes preserve it. No targets/fields/changed values is a no-op.
	bool PasteOverLines(subtitle_clipboard::Data const& data, std::vector<bool> const& fields);
	// Reorders preserve active/selected identities and the text bookmark. A
	// selected-only sort sorts each contiguous selected block independently.
	// Live reorders also preserve the Shift-selection anchor. Undo/Redo retain
	// the existing history bookmark's active-row anchor fallback.
	// No-op reorders leave history, dirty state and revision unchanged.
	bool MoveSelectedLines(bool up);
	bool SwapSelectedLines();
	bool SortLines(SubtitleSortKey key, bool selected_only);
	bool ApplyScriptProperties(SubtitleScriptProperties const& properties);
	std::size_t SelectLines(SearchReplaceSettings const& settings, bool invert, bool dialogue, bool comments, SelectLinesAction action);
	void SelectVisibleLines(int frame, agi::vfr::Framerate const& fps);
	void SelectAllLines();
	[[nodiscard]] AssDialogue const *SpellCheckLine(int row) const;
	bool ApplySpellCheckReplacement(presentation::Revision expected_revision, int expected_line_id,
		std::string const& expected_text, std::size_t start, std::size_t length, std::string const& replacement,
		SubtitleTextSelection const& after, int *automatic_commit = nullptr);
	bool ApplyTranslationBlocks(std::vector<std::unique_ptr<AssDialogueBlock>>& blocks, presentation::Revision expected_revision, int expected_line_id);
	[[nodiscard]] std::string SelectedText() const;
	SearchResult SearchReplace(SearchReplaceSettings const& settings, SearchOperation operation, SearchCursor& cursor);
	bool Undo();
	bool Redo();
	// Writes UTF-8 ASS only. SSA input requires SaveAs to an .ass destination.
	// An externally changed/deleted current file must be reloaded or saved elsewhere.
	void SetExportPreferences(std::string filters, std::optional<std::string> encoding = {});
	void SetSaveEveryChangeCallbacks(std::function<void()> before_save, std::function<void(std::string const&)> status);
	void Save();
	void SaveAs(agi::fs::path const& path);

	// Returns at most MaxWindowRows and MaxFieldBytes UTF-8 bytes per string.
	// Truncation adds an ellipsis; the underlying ASS text is never changed.
	[[nodiscard]] presentation::SubtitleGridWindow QueryRows(int first_row, int row_count) const;
	[[nodiscard]] double CalculateGridCps(int row, presentation::SubtitleGridDisplayOptions const& options) const;

	subtitle_grid_selection_policy::SelectionPlan SelectMouse(
		int target_row,
		subtitle_grid_selection_policy::ModifierState modifiers = {},
		bool dragging = false,
		bool double_click = false);
	subtitle_grid_selection_policy::SelectionPlan SelectKeyboard(
		int target_row,
		subtitle_grid_selection_policy::ModifierState modifiers = {});
};
}
