#pragma once

#include "command_catalog.h"

#include "audio_timing_edit.h"
#include "timing_processor_settings.h"
#include "color_pick_result.h"
#include "subtitle_document.h"
#include "subtitle_loader.h"
#include "translation_assistant_dialog.h"
#include "subtitle_edit_box_color_click.h"
#include "subtitle_timing_ops.h"
#include "subtitle_edit_ops.h"
#include "time_display_mode.h"
#include "thesaurus.h"
#include "ui_dispatch.h"
#include "ui_timer.h"

#include <GacUI.h>

#include <libaegisub/signal.h>
#include <libaegisub/vfr.h>

#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace agi {
class FileDialogService;
class InteractionSink;
class NotificationSink;
class BackgroundRunnerFactory;
class SpellChecker;
namespace hotkey {
class Hotkey;
}
}

namespace aegisub::gacui {

namespace generated {
class CommandsBarView;
class NumericSpinner;
}

class AssCalltipContent;
namespace smoke {
class BodyTextDragProbe;
}

enum class BodyTextDragPhase { Idle,
							   Armed,
							   Preview,
							   Pending };
struct BodyTextDragState {
	BodyTextDragPhase phase = BodyTextDragPhase::Idle;
	bool dragged = false;
	bool copy = false;
	bool target_valid = false;
	int target_utf16 = -1;
	std::uint64_t interaction = 0;
	vl::presentation::Rect marker_bounds;
};

struct BodyCalltipState {
	bool enabled = false;
	bool visible = false;
	bool focused = false;
	std::string text;
	std::string source_text;
	std::size_t highlight_start_byte = 0;
	std::size_t highlight_end_byte = 0;
	std::size_t tag_byte = 0;
	std::size_t caret_byte = 0;
	int highlight_start_utf16 = 0;
	int highlight_end_utf16 = 0;
	int tag_utf16 = 0;
	int caret_utf16 = 0;
	int line_id = 0;
	vl::presentation::TextPos tag_caret;
	vl::presentation::TextPos caret;
	vl::presentation::Rect anchor_bounds;
	presentation::Revision revision = 0;
	AssFile const *source = nullptr;
};

// One visible piece of a colour value; wrapping can produce several pieces.
struct BodyColorSwatch {
	int start_byte = 0;
	int length_byte = 0;
	int slot = 0;
	int target_utf16 = 0;
	agi::Color color;
	vl::presentation::Rect bounds;
	bool operator==(BodyColorSwatch const&) const = default;
};

struct BodyColorState {
	bool enabled = false;
	bool layout_ready = false;
	std::string source_text;
	presentation::Revision revision = 0;
	AssFile const *source = nullptr;
	int line_id = 0;
	std::vector<BodyColorSwatch> swatches;
};

struct BodySpellingRange {
	std::size_t start_byte = 0;
	std::size_t length_byte = 0;
	int start_utf16 = 0;
	int end_utf16 = 0;
	vl::presentation::TextPos start_caret;
	vl::presentation::TextPos end_caret;
};

struct BodySpellingState {
	bool provider_present = false;
	bool enabled = false;
	bool available = false;
	bool syntax_enabled = false;
	std::string language;
	std::string source_text;
	agi::SpellChecker const *checker = nullptr;
	AssFile const *source = nullptr;
	presentation::Revision revision = 0;
	int line_id = 0;
	std::vector<BodySpellingRange> misspellings;
};

struct BodyThesaurusState {
	bool provider_present = false;
	std::string language;
	Thesaurus::State state = Thesaurus::State::Unavailable;
};

struct BodySpellingMenuState {
	bool visible = false;
	bool keyboard = false;
	std::uint64_t interaction = 0;
	std::string language;
	std::string source_text;
	std::string word;
	std::size_t start_byte = 0;
	std::size_t length_byte = 0;
	int start_utf16 = 0;
	int end_utf16 = 0;
	vl::presentation::TextPos hit_caret;
	AssFile const *source = nullptr;
	presentation::Revision revision = 0;
	int line_id = 0;
	std::vector<std::string> suggestions;
	std::vector<std::string> languages;
	std::string thesaurus_language;
	Thesaurus::State thesaurus_state = Thesaurus::State::Unavailable;
	std::vector<Thesaurus::Entry> thesaurus_entries;
	std::vector<std::string> thesaurus_languages;
};

class SubtitleGrid;
class SubtitleLoader;
class TimingTextInput;
class RowClipboard;
class PasteOverDialog;

class ColorPickerDialog;
class FontPickerDialog;
class StyleEditorDialog;
class StyleManagerDialog;
class TextImportOptionsDialog;
class SingleChoiceDialog;
class AutosaveRecoveryDialog;
class SubtitlePropertiesDialog;
class ExportDialog;
struct AutomationExportContext;
class ResampleDialog;
class FontCollectorDialog;
class FontUsageInventoryDialog;
class FontPortabilityAuditDialog;
class ShiftTimesDialog;
class SelectLinesDialog;
class KaraokeCopierDialog;
class TimingProcessorDialog;
class StylingAssistantDialog;
struct StylingAssistantMedia;
class AttachmentManagerDialog;
class SpellCheckerDialog;
class PreferencesDialog;
class SearchReplaceDialog;
class LogViewerDialog;
class KeyboardShortcuts;

enum class SubtitleAdoptionPolicy : std::uint8_t { OrdinaryOpen,
												   ExternalReload,
												   CurrentVideo };

enum class SubtitleInputDestination : std::uint8_t { Main,
													 Secondary };
enum class SubtitleInputOutcome : std::uint8_t { Completed,
												 Cancelled,
												 Failed,
												 Stale };
using SubtitleInputCompletion = std::function<void(SubtitleInputOutcome, std::shared_ptr<SubtitleDocument>)>;

enum class EditorAction : std::uint8_t { Open,
										 Save,
										 SaveAs,
										 Undo,
										 Redo,
										 Apply,
										 Discard,
										 CancelLoad,
										 SnapStart,
										 SnapEnd,
										 New,
										 InsertBefore,
										 InsertAfter,
										 Delete,
										 Rows,
										 Duplicate,
										 MoveUp,
										 MoveDown,
										 CopyLines,
										 CutLines,
										 PasteLines,
										 PasteOver,
										 CheckFonts,
										 Bold,
										 Italic,
										 Underline,
										 Strikeout,
										 Font,
										 ColorPrimary,
										 ColorSecondary,
										 ColorOutline,
										 ColorShadow,
										 NextLine,
										 Revert,
										 Clear,
										 ClearText,
										 InsertOriginal };

// Borrowed only for the synchronous snap operation on the UI thread.
struct DisplayedVideoFrame {
	int frame;
	agi::vfr::Framerate const *timecodes;
	bool opening = false;
	int frame_count = 0;
	std::vector<int> const *keyframes = nullptr;
	bool presented = false;
};

struct VideoResolution {
	std::uint64_t source_generation = 0;
	int width = 0;
	int height = 0;
	std::string source_matrix;
	bool operator==(VideoResolution const&) const = default;
};

struct WorkspaceCommandSource {
	std::function<std::string()> key_context;
	std::function<bool(vl::presentation::NativeWindowKeyInfo const&)> raw_key;
	std::function<std::optional<CommandDescriptor>(std::string_view)> describe;
	std::function<CommandCatalog()> catalog;
	std::function<EditorCommandState(std::string_view)> query;
	std::function<bool(std::string const&, bool)> execute;
};

struct CommandWork {
	std::uint64_t catalog_reads = 0;
	std::uint64_t publications = 0;
	std::uint64_t bar_rebuilds = 0;
};

struct EditorPanelView {
	vl::presentation::controls::GuiDocumentViewer *body = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *start = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *end = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *duration = nullptr;
	vl::presentation::controls::GuiSelectableButton *comment = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *style = nullptr;
	vl::presentation::controls::GuiTextList *style_items = nullptr;
	vl::presentation::controls::GuiButton *style_edit = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *actor_combo = nullptr;
	vl::presentation::controls::GuiTextList *actor_items = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *actor = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *effect_combo = nullptr;
	vl::presentation::controls::GuiTextList *effect_items = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *effect = nullptr;
	generated::NumericSpinner *layer = nullptr;
	std::array<generated::NumericSpinner *, 3> margins{};
	vl::presentation::controls::GuiLabel *char_count = nullptr;
	std::array<vl::presentation::elements::GuiImageFrameElement *, 10> button_images{};
	std::array<vl::presentation::controls::GuiSelectableButton *, 3> modes{};
	vl::presentation::controls::GuiSelectableButton *show_original = nullptr;
	vl::presentation::controls::GuiMultilineTextBox *original = nullptr;
	vl::presentation::compositions::GuiFlowComposition *original_row = nullptr;
	vl::presentation::compositions::GuiTableComposition *table = nullptr;
};

struct EditorStatusView {
	std::array<vl::presentation::controls::GuiLabel *, 4> labels{};
	vl::presentation::compositions::GuiTableComposition *table = nullptr;
};

// A host can supply its panel and workspace command controls. Standalone hosts mount the shared panel themselves.
struct EditorMounts {
	EditorPanelView panel;
	EditorStatusView status_panel;
	vl::presentation::controls::GuiControl *grid = nullptr;
	vl::presentation::controls::GuiControl *toolbar = nullptr;
	vl::presentation::compositions::GuiFlowComposition *toolbar_flow = nullptr;
	vl::presentation::compositions::GuiTableComposition *workspace_table = nullptr;
	vl::presentation::controls::GuiControl *status = nullptr;
	std::array<vl::presentation::controls::GuiButton *, 37> buttons{};
	std::array<vl::presentation::controls::GuiButton *, 29> toolbar_buttons{};
	std::array<vl::presentation::elements::GuiImageFrameElement *, 29> toolbar_images{};
	std::array<vl::presentation::controls::GuiToolstripButton *, 5> navigation_buttons{};
	std::array<vl::presentation::controls::GuiToolstripButton *, 2> sort_menus{};
	std::array<std::array<vl::presentation::controls::GuiToolstripButton *, 10>, 2> sort_buttons{};
	vl::presentation::controls::GuiToolstripButton *edit_menu = nullptr;
	std::array<vl::presentation::controls::GuiToolstripButton *, 3> text_command_buttons{};
	std::array<vl::presentation::controls::GuiToolstripButton *, 2> block_move_buttons{};
	std::vector<vl::presentation::controls::GuiDocumentViewer *> additional_text_editors;
};

// A single-window editor adapter. The native window owns its controls; the
// controller must be destroyed before the window and after loader shutdown.
class EditorWindow {
	friend class smoke::BodyTextDragProbe;
	class TextDrag;
	std::unique_ptr<TextDrag> body_drag;
	struct BodyTextDragTicket {
		std::weak_ptr<int> lifetime;
		std::uint64_t interaction;
	};
	void SetOwnedBodyTextInput(bool enabled);
	BodyTextDragTicket PrepareBodyTextRelease();
	bool AcknowledgeBodyTextRelease(BodyTextDragTicket const& ticket);
	vl::presentation::controls::GuiWindow& window;
	vl::presentation::controls::GuiControl& container;
	SubtitleDocument& document;
	SubtitleLoader& loader;
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::InteractionSink> interactions;
	std::shared_ptr<RowClipboard> clipboard;
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	std::shared_ptr<agi::BackgroundRunnerFactory> background_runners;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::vector<std::unique_ptr<TimingTextInput>> timing_inputs;
	WorkspaceCommandSource workspace_commands;
	CommandWork command_work;
	struct CommandEntry {
		vl::presentation::controls::GuiButton *button;
		std::function<void()> execute;
		std::function<bool()> enabled;
		std::function<bool()> checked;
		bool grid_only;
		CommandDescriptor descriptor;
	};
	std::map<std::string, CommandEntry, std::less<>> commands;
	std::function<void()> command_changed;
	unsigned command_update_depth = 0;
	bool command_update_pending = false;
	bool publishing_command_state = false;
	vl::presentation::controls::GuiDocumentViewer *published_text_focus = nullptr;
	bool command_focus_update_queued = false;
	std::function<void()> before_save;
	std::function<void()> before_command;
	std::function<void(SubtitleDocument&&, SubtitleAdoptionPolicy)> document_adopt;
	std::function<void(agi::fs::path const&)> save_as_callback;
	std::function<bool()> external_commands_blocked;
	std::function<void(std::exception_ptr)> report_error;
	agi::ui::UiActivationScope activation;
	std::vector<std::function<void()>> disconnect;
	std::vector<agi::signal::Connection> option_connections;
	struct BodyAnalysis;
	std::unique_ptr<BodyAnalysis> body_analysis;
	bool body_projection_dirty = true;
	bool body_projection_update_queued = false;
	vl::Ptr<vl::presentation::elements::GuiSolidBackgroundElement> body_background;
	std::unique_ptr<AssCalltipContent> body_calltip_content;
	std::unique_ptr<vl::presentation::controls::GuiTooltip> body_calltip;
	BodyCalltipState body_calltip_state;
	bool body_calltip_update_queued = false;
	bool body_calltip_update_requested = false;
	bool body_calltip_closing = false;
	// The body owns this non-text layer; NoLimit prevents overlays affecting its minimum.
	vl::presentation::compositions::GuiBoundsComposition *body_color_layer = nullptr;
	std::vector<vl::presentation::compositions::GuiBoundsComposition *> body_color_compositions;
	BodyColorState body_color_state;
	std::uint64_t body_color_generation = 0;
	std::uint64_t body_color_interaction = 0;
	bool body_color_editable = false;
	std::optional<std::size_t> body_color_armed;
	bool body_color_update_queued = false;
	std::unique_ptr<agi::SpellChecker> body_spellchecker;
	std::unique_ptr<Thesaurus> body_thesaurus;
	agi::signal::Connection body_thesaurus_connection;
	std::unique_ptr<vl::presentation::controls::GuiToolstripMenu> body_spelling_menu;
	BodySpellingState body_spelling_state;
	BodySpellingMenuState body_spelling_menu_state;
	std::uint64_t body_spelling_interaction = 0;
	bool body_spelling_update_queued = false;
	bool body_spelling_menu_closing = false;
	std::array<vl::presentation::controls::GuiButton *, 37> buttons{};
	std::vector<std::pair<std::string, vl::presentation::controls::GuiButton *>> main_toolbar_buttons;
	vl::presentation::controls::GuiControl *main_toolbar_mount = nullptr;
	vl::presentation::compositions::GuiFlowComposition *main_toolbar_flow = nullptr;
	vl::presentation::compositions::GuiTableComposition *workspace_table = nullptr;
	std::array<vl::presentation::elements::GuiImageFrameElement *, 29> main_toolbar_images{};
	void ApplyMainToolbarOptions(bool force_layout = true);
	generated::CommandsBarView *commands_bar = nullptr;
	std::uint64_t command_buttons_generation = 0;
	struct CommandButtonSpec {
		std::string command;
		std::string caption;
		std::string help;
		bool operator==(CommandButtonSpec const&) const = default;
	};
	std::vector<CommandButtonSpec> command_buttons_signature;
	std::vector<std::string> command_buttons_warning_entries;
	bool command_buttons_catalog_dirty = true;
	bool command_buttons_rebuild_queued = false;
	void RefreshCommandButtons();
	void ReplaceCommandButtons();
	void UpdateEditorHeightRequest();
	void ApplyCommandButtonState();
	std::unique_ptr<PasteOverDialog> paste_over_dialog;

	std::unique_ptr<ColorPickerDialog> color_picker_dialog;
	std::unique_ptr<FontPickerDialog> font_picker_dialog;
	std::unique_ptr<StyleEditorDialog> style_editor_dialog;
	std::unique_ptr<StyleManagerDialog> style_manager_dialog;
	std::unique_ptr<TextImportOptionsDialog> text_import_options;
	std::unique_ptr<SingleChoiceDialog> load_choice;
	std::unique_ptr<SingleChoiceDialog> input_choice;
	std::unique_ptr<AutosaveRecoveryDialog> autosave_recovery_dialog;
	std::unique_ptr<SubtitlePropertiesDialog> subtitle_properties_dialog;
	std::unique_ptr<ExportDialog> export_dialog;
	std::function<agi::vfr::Framerate()> export_video_fps;
	std::function<AutomationExportContext()> automation_export;
	std::function<std::optional<VideoResolution>()> video_resolution;
	std::unique_ptr<SpellCheckerDialog> spell_checker_dialog;
	std::unique_ptr<PreferencesDialog> preferences_dialog;
	void ShowPreferences();
	std::unique_ptr<SingleChoiceDialog> language_dialog;
	void ShowLanguage();
	void ShowSpellChecker();
	std::unique_ptr<StylingAssistantDialog> styling_assistant_dialog;
	std::function<StylingAssistantMedia()> styling_media;
	void ShowStylingAssistant();
	std::unique_ptr<SelectLinesDialog> select_lines_dialog;
	std::unique_ptr<LogViewerDialog> log_viewer_dialog;
	void ShowSelectLines();
	void SelectVisibleLines();
	void CycleTagHiding();
	std::unique_ptr<KaraokeCopierDialog> karaoke_copier_dialog;
	void ShowKaraokeCopier();
	std::unique_ptr<TimingProcessorDialog> timing_processor_dialog;
	std::function<TimingProcessorReference()> timing_processor_reference;
	void ShowTimingProcessor();
	std::unique_ptr<TranslationAssistantDialog> translation_assistant;
	TranslationPlayback translation_playback;
	void ShowTranslationAssistant();
	bool ExecuteTranslationHostCommand(std::string const& name, bool repeat);
	std::unique_ptr<AttachmentManagerDialog> attachment_manager_dialog;
	void ShowAttachmentManager();
	std::unique_ptr<SearchReplaceDialog> search_replace_dialog;
	void ShowSearchReplace(bool replace);
	void SearchLast(bool all);
	void ShowSubtitleProperties();
	void ShowExport();
	std::unique_ptr<ResampleDialog> resample_dialog;
	void ShowResample();
	std::unique_ptr<FontCollectorDialog> font_collector_dialog;
	std::unique_ptr<FontUsageInventoryDialog> font_usage_inventory_dialog;
	void ShowFontCollector();
	void ShowFontUsageInventory();
	std::unique_ptr<FontPortabilityAuditDialog> font_portability_audit_dialog;
	void ShowFontPortabilityAudit(int filter);
	std::unique_ptr<ShiftTimesDialog> shift_times_dialog;
	void ShowShiftTimes();
	// The video pane samples the colour and the edit box owns the rows it lands on,
	// so neither learns the other's types: the workspace wires the two together.
	// Arming answers false when the pane has no frame to sample; cancelling gives up
	// a pick that is still waiting.
	std::function<bool(VideoColorPickCallback)> video_pick;
	std::function<void()> video_pick_cancel;
	// Everything an armed video pick has to still find unchanged. The pick waits
	// for a click on another pane, so the row, the selected set and the caret must
	// still be where the button was when the colour goes in. A pick whose video was
	// replaced is ended by the pane itself; the document half is checked here.
	struct ColorPickTarget {
		ColorSlot slot;
		presentation::Revision revision = 0;
		int active_row = -1;
		std::vector<int> selected_rows;
		SubtitleTextSelection selection;
	};
	// The click a colour button reported, waiting out the double-click window in
	// which a second press reroutes it to a video pick. The sequencer remembers
	// which, so a rerouted click never also opens the dialog.
	std::optional<ColorSlot> deferred_color_open;
	subtitle_edit_box_color_click::ColorClickSequencer color_click;
	std::optional<ColorPickTarget> color_pick_target;
	std::vector<agi::signal::Connection> document_connections;
	vl::presentation::controls::GuiToolstripButton *rows_menu = nullptr;
	std::array<vl::presentation::controls::GuiToolstripButton *, 2> sort_menus{};
	std::array<std::array<vl::presentation::controls::GuiToolstripButton *, 10>, 2> sort_buttons{};
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiLabel *summary = nullptr;
	vl::presentation::controls::GuiDocumentViewer *editor = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *start_editor = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *end_editor = nullptr;
	// Derived from the pair above, but writable: entering a duration moves the end
	// while every selected row keeps its own start, as in the wx edit box.
	vl::presentation::controls::GuiSinglelineTextBox *duration_editor = nullptr;
	// Dialogue metadata controls mirroring the wx edit box. Style is a fixed
	// choice list; actor, effect, layer and the three margins are free text that
	// commits through the shared metadata transaction.
	vl::presentation::controls::GuiSelectableButton *comment_check = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *style_combo = nullptr;
	vl::presentation::controls::GuiTextList *style_items = nullptr;
	vl::presentation::controls::GuiButton *style_edit = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *actor_combo = nullptr;
	vl::presentation::controls::GuiTextList *actor_items = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *actor_editor = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *effect_combo = nullptr;
	vl::presentation::controls::GuiTextList *effect_items = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *effect_editor = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *layer_editor = nullptr;
	std::array<vl::presentation::controls::GuiSinglelineTextBox *, 3> margin_editors{};
	generated::NumericSpinner *layer_spinner = nullptr;
	std::array<generated::NumericSpinner *, 3> margin_spinners{};
	vl::presentation::controls::GuiLabel *char_count_label = nullptr;
	vl::Ptr<vl::presentation::elements::GuiSolidBackgroundElement> char_count_background;
	std::vector<std::string> style_names;
	bool updating_metadata = false;
	std::function<std::optional<DisplayedVideoFrame>()> displayed_video;
	std::function<void()> align_to_video;
	std::function<bool()> can_align_to_video;
	std::function<void()> stop_video;
	std::function<void(vl::vint)> editor_height_request;
	vl::vint editor_requested_extra_height = -1;
	std::function<void()> timing_state_changed;
	SubtitleGrid *grid = nullptr;
	SubtitleTextSelection before_selection;
	struct BodyDoubleClickSelection {
		int line_id;
		std::string text;
		std::pair<int, int> name_bounds;
	};
	std::optional<BodyDoubleClickSelection> body_double_click_selection;
	bool updating_editor = false;
	bool native_edit_in_progress = false;
	bool body_input_incomplete = false;
	bool timing_draft = false;
	// The milliseconds the time fields stand for, kept beside their text: a display
	// mode that cannot name a stored value must not lose it.
	std::optional<std::pair<std::int64_t, std::int64_t>> field_range;
	std::map<int, std::pair<std::int64_t, std::int64_t>> audio_timing_drafts;
	std::map<int, std::pair<std::int64_t, std::int64_t>> audio_drag_originals;
	// The time fields and the grid's Start/End columns share one display mode.
	// Frame mode needs loaded timecodes and keeps the mode it replaced, so losing
	// the media returns to that rather than to a fixed default.
	SubtitleTimeDisplayMode time_display_mode = SubtitleTimeDisplayMode::Ass;
	SubtitleTimeDisplayMode non_frame_display_mode = SubtitleTimeDisplayMode::Ass;
	SubtitleTimeDisplayMode file_default_display_mode = SubtitleTimeDisplayMode::Ass;
	std::function<agi::vfr::Framerate const *()> timecodes;
	std::array<vl::presentation::controls::GuiSelectableButton *, 3> mode_buttons{};
	// The text the active line had when it was first selected. wx keeps it per line
	// id, so returning to a line shows the same original rather than the edit that
	// is currently on screen.
	int initial_line_id = 0;
	std::string initial_text;
	vl::presentation::controls::GuiSelectableButton *show_original_check = nullptr;
	vl::presentation::controls::GuiMultilineTextBox *original_editor = nullptr;
	// Hosts the four original-text commands. It is a bottom-anchored row in the
	// standalone pane and a table row in the workspace.
	vl::presentation::compositions::GuiFlowComposition *original_row = nullptr;
	vl::presentation::compositions::GuiTableComposition *edit_table = nullptr;
	bool show_original = false;
	bool refreshing_rows = false;
	bool cancel_requested = false;
	bool suppress_command_char = false;
	vl::WString activity;
	EditorStatusView status_panel;
	std::unique_ptr<UiTimer> activity_timer;
	std::function<std::string()> discord_status_provider;
	bool const uses_skia_audio;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}

	struct InputRequest;
	static void CompleteInput(std::shared_ptr<InputRequest> const& input, SubtitleInputOutcome outcome, std::shared_ptr<SubtitleDocument> secondary = {});
	void RunAction(std::function<void()> const& action, std::shared_ptr<InputRequest> const& input = {});
	void RefreshHistoryState();
	void RefreshState(bool refresh_metadata = true, bool timecodes_changed = false);
	void RefreshVideoDisplayState(bool timecodes_changed);
	void RefreshVideoCommandState();
	void SetActivity(vl::WString text);
	// The edit-box font options are a point size and an optional face; an empty
	// face means the platform's own GUI font.
	void ApplyEditorFont();
	void RefreshBodySyntax();
	BodyAnalysis const *CurrentBodyAnalysis() const;
	void QueueBodyProjectionUpdate();
	void QueueBodySpellingUpdate();
	void QueueBodySpellingFocusCheck();
	bool BodySpellingOwnsFocus() const;
	void HideBodySpellingMenu();
	bool ShowBodySpellingMenu(vl::presentation::TextPos caret, vl::presentation::Point anchor, bool keyboard);
	bool IsBodyWordTargetCurrent(BodySpellingMenuState const& target) const;
	enum class BodySuggestionKind { Spelling,
									Thesaurus };
	void ApplyBodyWordSuggestion(BodySpellingMenuState const& target, std::string const& replacement, BodySuggestionKind kind);
	void QueueBodyCalltipUpdate();
	void RefreshBodyCalltip();
	void HideBodyCalltip();
	void QueueBodyColorSwatches();
	void RefreshBodyColorSwatches();
	void RebuildBodyColorLayer(vl::presentation::Rect const& layer_bounds, std::vector<BodyColorSwatch> const& swatches, bool editable);
	void ClearBodyColorSwatches();
	bool IsBodyColorTargetCurrent(std::uint64_t generation) const;
	vl::presentation::compositions::GuiGraphicsComposition *BodyDocumentComposition() const;
	bool CanUseBodySemantics() const;
	bool OnBodyKey(vl::presentation::NativeWindowKeyInfo const& info);
	bool OnBodyChar(vl::presentation::compositions::GuiCharEventArgs const& args);
	bool ApplyBodyAutoClose(subtitle_edit_ops::AutoCloseKey key);
	void MoveBodyBlock(subtitle_edit_ops::BlockMoveDirection direction);
	void OnBodyMouseDown(vl::presentation::compositions::GuiGraphicsComposition *sender, vl::presentation::compositions::GuiMouseEventArgs& args);
	bool OnBodyDoubleClick(vl::presentation::compositions::GuiGraphicsComposition *sender, vl::presentation::compositions::GuiMouseEventArgs const& args);
	void ApplyGridFont();
	void RefreshGridFrameHighlight();
	void LoadEditor();
	// The three time fields are authoritative only as a set: the duration is
	// derived from the range, so a load that moved start or end has to move it too.
	void LoadTimingFields(std::optional<std::pair<std::int64_t, std::int64_t>> const& range);
	// Field text follows the display mode: ASS storage centiseconds, exact
	// milliseconds, or a frame number read from the loaded timecodes.
	[[nodiscard]] vl::WString FormatTimingValue(std::int64_t ms, bool is_end) const;
	[[nodiscard]] vl::WString FormatDurationValue(std::int64_t start_ms, std::int64_t end_ms) const;
	[[nodiscard]] std::int64_t ParseTimingValue(vl::WString const& text, bool is_end) const;
	// The duration field holds a frame count in frame mode and a time otherwise.
	[[nodiscard]] std::int64_t ParseDurationValue(vl::WString const& text) const;
	// The end a displayed duration selects under the current mode.
	[[nodiscard]] std::int64_t EndForDisplayedDuration(std::int64_t start_ms, std::int64_t current_end_ms, std::int64_t displayed_duration) const;
	// The frame rate the display may use, or null when the media has none.
	[[nodiscard]] agi::vfr::Framerate const *TimingFramerate() const;
	void ApplyTimeDisplayMode(SubtitleTimeDisplayMode mode);
	bool SetTimeDisplayMode(SubtitleTimeDisplayMode mode);
	void SyncTimeDisplayModeFromFile(bool force);
	void RefreshTimeModeControls(bool timecodes_changed = false);
	void UpdateDraft(bool clear_audio_ranges = true);
	void UpdateBody();
	bool HasUncommittableInput() const;
	bool HasPendingEdits() const;
	bool CanEditAtPresentedVideoFrame() const;
	[[nodiscard]] bool CanNavigateSelection() const;
	[[nodiscard]] bool CanToggleSelectionAnchor() const;
	void RefreshSelectionNavigationState();
	bool NavigateSelectionHistory(bool forward);
	bool MoveActiveLine(bool forward);
	bool ToggleSelectionAnchor();
	void SelectionChanged();
	void RefreshRows(bool ensure_active_visible);
	int BodyBookmarkOffset(vl::presentation::TextPos position) const;
	vl::presentation::TextPos BodyCaretPosition(int bookmark_offset) const;
	SubtitleTextSelection CaptureTextSelection() const;
	void RestoreTextSelection(SubtitleTextSelection const& selection);
	bool ConfirmDiscardChanges(bool allow_save_while_loading = false);
	void OpenPathRequest(agi::fs::path path, bool choose_encoding, std::shared_ptr<InputRequest> input = {});
	void ShowTextImportOptions(agi::fs::path path, std::string selected_encoding = {}, std::shared_ptr<InputRequest> input = {});
	void BeginOpenPath(agi::fs::path path, std::optional<TXTImportSettings> text_import = {}, SubtitleLoader::EncodingMode encoding_mode = SubtitleLoader::EncodingMode::FormatDefault, std::string selected_encoding = {}, SubtitleAdoptionPolicy policy = SubtitleAdoptionPolicy::OrdinaryOpen, std::function<bool()> source_current = {}, std::shared_ptr<InputRequest> input = {});
	void AdoptLoadedDocument(SubtitleDocument&& loaded, SubtitleAdoptionPolicy policy);
	SubtitleLoader::ChoiceSinkFactory LoadChoices();
	SubtitleLoader::RunnerFactory LoadRunners();
	bool SaveDocument(bool save_as);
	bool ApplyDraft(bool coalesce = false);
	void BindCommand(std::string name, vl::presentation::controls::GuiButton *button,
					 std::function<void()> action, bool grid_only = false);
	// Registers a command for menus, hotkeys and direct dispatch without touching the
	// button's click. A button that resolves its own gesture owns the click instead.
	void RegisterCommand(std::string name, vl::presentation::controls::GuiButton *button,
						 std::function<void()> action, bool grid_only = false);
	enum class ActiveTextCommand { Undo,
								   Redo,
								   SelectAll };
	bool CanExecuteActiveTextCommand(ActiveTextCommand command, vl::presentation::controls::GuiDocumentViewer *target) const;
	void ExecuteActiveTextCommand(ActiveTextCommand command);
	void NotifyCommandChanged();
	void PublishCommandState();
	bool OnKey(vl::presentation::NativeWindowKeyInfo const& info);
	std::optional<bool> OnTimingClipboardKey(vl::presentation::NativeWindowKeyInfo const& info);
	bool OnTimingKey(vl::presentation::NativeWindowKeyInfo const& info);
	void BuildMetadataControls(EditorMounts const& mounts);
	// The read-only original text and the four commands that act on it. wx reveals
	// both together with its Show Original checkbox.
	void BuildOriginalControls(EditorMounts const& mounts);
	void SetShowOriginal(bool show);
	void ApplyOriginalTextEdit(EditorAction action);
	void RefreshMetadata(bool refresh_values = true);
	void RefreshCharacterCount();
	enum class MetadataRefresh { AllFields,
								 PreserveDrafts };
	void CommitMetadataField(SubtitleMetadataEdit const& edit, MetadataRefresh refresh = MetadataRefresh::AllFields);
	void RefreshStyleChoices();
	void RefreshStyleMetadata();
	void RefreshMetadataChoices();

	// The style toggles rewrite the body through the shared tag editor, so the
	// control is reloaded afterwards: the document, not the control, produced the
	// new text.
	void ToggleStyleOverride(StyleOverride style_override);

	// Opens the colour entry with the value in effect at the caret, then writes it
	// through the shared colour path when a colour is accepted.
	void PickColor(ColorSlot slot, std::optional<int> position = {});
	// A colour button resolves wx's single-versus-double press gesture: the click
	// a lone press reports stays deferred for one double-click window, and a
	// paired second press reroutes to sampling the video instead.
	// `pick_command` is the literal naming the rerouted command and identifies the
	// button whose click is deferred, exactly as it does under wx.
	void BindColorButton(std::string open_command, char const *pick_command, ColorSlot slot,
						 vl::presentation::controls::GuiButton *button);
	// Ends the deferred window. Without a second press the dialog opens after all.
	void ConfirmPendingColorClick();
	// Arms a pick on the host's video pane for the slot's colour, remembering the
	// row, selection and caret the colour belongs to.
	void ArmVideoColorPick(ColorSlot slot);
	// Writes a sampled colour over the remembered target, or explains why the pick
	// ended without one.
	void FinishVideoColorPick(ColorSlot slot, VideoColorPickResult const& result);
	// Gives up a waiting pick because the document it was armed against changed.
	// Ending the pick reports it, so this only hands the video pane back.
	void CancelVideoColorPick();
	// Opens the font entry with the face and size in effect at the caret, then
	// writes whichever of the face and size tags actually changed.
	void PickFont();
	void ReloadBodyText();
	// Every edit-box command returns the caret to the body, as wx's CallCommand does.
	void FocusBody();
	[[nodiscard]] static std::optional<int> ParseMetadataInteger(vl::WString const& text, int minimum, int maximum);
	void MountWorkspaceControls(EditorMounts const& mounts);

	public:
	EditorWindow(vl::presentation::controls::GuiWindow& window, SubtitleDocument& document,
				 SubtitleLoader& loader, std::shared_ptr<agi::FileDialogService> files,
				 std::shared_ptr<agi::InteractionSink> interactions,
				 std::function<void(std::exception_ptr)> report_error,
				 vl::presentation::controls::GuiControl *container = nullptr,
				 std::shared_ptr<RowClipboard> clipboard = {},
				 std::shared_ptr<agi::hotkey::Hotkey> hotkeys = {},
				 std::shared_ptr<agi::BackgroundRunnerFactory> background_runners = {},
				 EditorMounts mounts = {}, bool uses_skia_audio = false);
	~EditorWindow();
	EditorWindow(EditorWindow const&) = delete;
	EditorWindow& operator=(EditorWindow const&) = delete;

	void Open(bool choose_encoding = false);
	void OpenAutosave();
	void OpenPath(agi::fs::path path, bool choose_encoding = false);
	void OpenPaths(std::vector<agi::fs::path> paths);
	void ChooseInputPath(std::vector<agi::fs::path> paths, std::function<void(std::optional<agi::fs::path>)> completed, std::optional<std::string> message = {});
	void OpenInputPath(agi::fs::path path, SubtitleInputDestination destination, SubtitleInputCompletion completed);
	void OpenSubtitlesFromVideo(agi::fs::path path, std::function<bool()> source_current);
	[[nodiscard]] TextImportOptionsDialog *GetTextImportOptionsDialog() const { return text_import_options.get(); }
	[[nodiscard]] SingleChoiceDialog *GetLoadChoiceDialog() const { return load_choice.get(); }
	[[nodiscard]] SingleChoiceDialog *GetInputChoiceDialog() const { return input_choice.get(); }
	[[nodiscard]] AutosaveRecoveryDialog *GetAutosaveRecoveryDialog() const { return autosave_recovery_dialog.get(); }
	void ShowAutosaveStatus(std::string const& message);
	void SetDiscordStatusProvider(std::function<std::string()> provider);
	bool New();
	// Body edits are already live; structural edits reset uncommitted audio timing.
	bool InsertLine(bool before);
	[[nodiscard]] bool CanInsertLineAtVideoTime() const;
	bool InsertLineAtVideoTime(bool before);
	bool DeleteSelectedLines();
	bool DuplicateSelectedLines();
	bool JoinSelectedLines(subtitle_edit_ops::JoinMode mode);
	bool RecombineSelectedLines();
	[[nodiscard]] bool CanAdjoinSelection() const;
	bool AdjoinSelection(bool set_start);
	bool SwapSelectedLines();
	bool SplitSelectedLinesByWhitespace();
	[[nodiscard]] bool CanSplitSelectedLinesByKaraoke() const;
	bool SplitSelectedLinesByKaraoke();
	[[nodiscard]] bool CanSplitLineAtCursor(SubtitleCursorSplitMode mode) const;
	bool SplitLineAtCursor(SubtitleCursorSplitMode mode);
	[[nodiscard]] bool CanSplitSelectedLinesAtFrame() const;
	bool SplitSelectedLinesAtFrame(subtitle_timing_ops::FrameSplitMode mode);
	bool SelectAllLines();
	bool CopyLines();
	bool CutLines();
	bool PasteLines();
	// Opens the field chooser; mutation happens only after its accepted result
	// passes the captured document/selection/draft authority checks again.
	bool PasteOverLines();
	bool MoveSelectedLines(bool up);
	bool SortLines(SubtitleSortKey key, bool selected_only);
	bool ApplyFold(SubtitleFoldAction action, std::optional<int> source_row = {});
	// Inspect a detached snapshot; no subtitle mutation or font collection.
	bool CheckFonts();
	bool OpenStyleManager(FontFamilySelectionModel model);
	[[nodiscard]] StyleManagerDialog *GetStyleManagerDialog() const { return style_manager_dialog.get(); }
	bool OpenStyleEditor(FontFamilySelectionModel const& model, std::shared_ptr<agi::NotificationSink> const& notifications = {});
	[[nodiscard]] StyleEditorDialog *GetStyleEditorDialog() const { return style_editor_dialog.get(); }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetStyleEditButton() const { return style_edit; }
	bool Save(bool save_as = false);
	void SetExportVideoFramerate(std::function<agi::vfr::Framerate()> callback) { export_video_fps = std::move(callback); }
	void SetAutomationExport(std::function<AutomationExportContext()> callback) { automation_export = std::move(callback); }
	[[nodiscard]] ExportDialog *GetExportDialog() const { return export_dialog.get(); }
	// Compatibility command for committing only the audio timing draft.
	bool ApplyText();
	bool CommitTiming(bool next_line = false, bool coalesce = false);
	// Applies an entered duration as end = start + duration per selected row.
	bool CommitDuration();
	void DiscardTiming();
	bool NavigateTiming(int direction, bool reset_default = false, bool create = false);
	// Stage audio timing without changing the committed body or its caret.
	// CommitTiming (or audio auto-commit) writes it into shared history.
	bool SetTimingDraft(std::int64_t start_ms, std::int64_t end_ms);
	bool SetAudioTimingDraft(AudioTimingEdit const& edit, std::vector<int> const& displayed_rows = {});
	[[nodiscard]] std::optional<std::pair<std::int64_t, std::int64_t>> GetTimingRange(int row) const;
	[[nodiscard]] std::optional<std::pair<std::int64_t, std::int64_t>> GetTimingRange() const;
	void SetTimingStateChangedCallback(std::function<void()> callback);
	bool SnapTiming(bool set_start);
	bool SnapTimingToScene();
	bool ShiftTimingToCurrentFrame();
	void SetTranslationPlayback(TranslationPlayback callbacks) {
		translation_playback = std::move(callbacks);
		if (translation_assistant)
			translation_assistant->SetPlayback(translation_playback);
	}
	void RefreshTranslationPlayback() {
		if (translation_assistant)
			translation_assistant->RefreshPlayback();
	}
	[[nodiscard]] TranslationAssistantDialog *GetTranslationAssistant() const { return translation_assistant.get(); }
	void SetVideoResolutionCallback(std::function<std::optional<VideoResolution>()> callback) { video_resolution = std::move(callback); }
	[[nodiscard]] SpellCheckerDialog *GetSpellCheckerDialog() const { return spell_checker_dialog.get(); }
	[[nodiscard]] PreferencesDialog *GetPreferencesDialog() const { return preferences_dialog.get(); }
	[[nodiscard]] SingleChoiceDialog *GetLanguageDialog() const { return language_dialog.get(); }
	void SetTimingProcessorReferenceCallback(std::function<TimingProcessorReference()> callback) {
		timing_processor_reference = std::move(callback);
		RefreshVideoState();
	}
	[[nodiscard]] TimingProcessorDialog *GetTimingProcessorDialog() const { return timing_processor_dialog.get(); }
	void SetStylingAssistantMedia(std::function<StylingAssistantMedia()> factory);
	[[nodiscard]] StylingAssistantDialog* GetStylingAssistantDialog() const { return styling_assistant_dialog.get(); }
	[[nodiscard]] AttachmentManagerDialog *GetAttachmentManagerDialog() const { return attachment_manager_dialog.get(); }
	[[nodiscard]] SearchReplaceDialog *GetSearchReplaceDialog() const { return search_replace_dialog.get(); }
	void ShowLogViewer();
	[[nodiscard]] LogViewerDialog *GetLogViewerDialog() const { return log_viewer_dialog.get(); }
	[[nodiscard]] SelectLinesDialog *GetSelectLinesDialog() const { return select_lines_dialog.get(); }
	[[nodiscard]] KaraokeCopierDialog *GetKaraokeCopierDialog() const { return karaoke_copier_dialog.get(); }
	[[nodiscard]] SubtitlePropertiesDialog *GetSubtitlePropertiesDialog() const { return subtitle_properties_dialog.get(); }
	[[nodiscard]] ResampleDialog *GetResampleDialog() const { return resample_dialog.get(); }
	[[nodiscard]] FontCollectorDialog *GetFontCollectorDialog() const { return font_collector_dialog.get(); }
	[[nodiscard]] FontUsageInventoryDialog *GetFontUsageInventoryDialog() const { return font_usage_inventory_dialog.get(); }
	[[nodiscard]] FontPortabilityAuditDialog *GetFontPortabilityAuditDialog() const { return font_portability_audit_dialog.get(); }
	[[nodiscard]] ShiftTimesDialog *GetShiftTimesDialog() const { return shift_times_dialog.get(); }
	void SetDisplayedVideoCallback(std::function<std::optional<DisplayedVideoFrame>()> callback);
	void SetAlignToVideoCallbacks(std::function<void()> execute, std::function<bool()> enabled);
	[[nodiscard]] bool CanAlignToVideoInput() const;
	[[nodiscard]] bool CanVisualEditInput() const;
	void RefreshAfterVideoAlignment(bool selection_changed = false);
	void SetStopVideoCallback(std::function<void()> callback) { stop_video = std::move(callback); }
	// Mounts the video pane's pick operations for a double-clicked colour button.
	// The standalone edit box has none, and its buttons say so instead of going
	// quiet. Arming returns false when the pane cannot sample; cancelling gives up a
	// pick that is still waiting.
	void SetVideoColorPick(std::function<bool(VideoColorPickCallback)> arm, std::function<void()> cancel);
	// Frame timing is available only while the media supplies timecodes.
	void SetTimecodesCallback(std::function<agi::vfr::Framerate const *()> callback);
	// Asks the workspace for extra pane height while the original-text row is shown.
	void SetEditorHeightRequestCallback(std::function<void(vl::vint)> callback);
	void RefreshVideoState();
	void RefreshTimingSource(std::optional<std::pair<std::int64_t, std::int64_t>> const& range);
	void DiscardDraft();
	void Undo();
	void Redo();
	void CancelLoad();
	bool RequestClose();
	// Menu and keyboard actions share this guarded dispatcher. Unknown commands
	// return false; recognized but disabled commands are consumed without mutation.
	bool ExecuteCommand(std::string const& name, bool repeat = false);
	bool ExecuteShortcutCommand(std::string const& name, vl::presentation::NativeWindowKeyInfo const& info,
								vl::presentation::controls::GuiWindow& key_owner);
	// Resolve the shared hotkey map once, then delegate commands not owned by
	// this editor. The workspace unregisters these callbacks before teardown.
	void SetWorkspaceCommands(WorkspaceCommandSource source);
	[[nodiscard]] CommandCatalog GetCommandCatalog() const;
	[[nodiscard]] std::optional<CommandDescriptor> DescribeCommand(std::string_view name) const;
	[[nodiscard]] CommandWork DebugCommandWork() const { return command_work; }
	void InvalidateCommandCatalog() { command_buttons_catalog_dirty = true; }
	void RefreshCommandPresentation() { NotifyCommandChanged(); }
	[[nodiscard]] bool CommandsBlocked() const;
	[[nodiscard]] bool HasBlockingInteraction() const;
	[[nodiscard]] bool ReadyForExternalFilePrompt() const;
	void ApplyVideoProperties(VideoPropertyUpdateInput const& input, VideoPropertyUpdatePlan const& plan, presentation::Revision expected_revision);
	[[nodiscard]] bool HasExternalReloadEdits() const;
	void ReloadExternalFile();
	void SetDocumentAdoptCallback(std::function<void(SubtitleDocument&&, SubtitleAdoptionPolicy)> callback) { document_adopt = std::move(callback); }
	// Per-command state for menu mirroring. Unknown commands report
	// exists=false; checked is only meaningful when exists.
	[[nodiscard]] EditorCommandState QueryCommand(std::string_view name) const;
	[[nodiscard]] vl::presentation::controls::GuiButton *GetCommandButton(std::string_view name) const;
	// The workspace subscribes once; RefreshState and command execution both
	// re-publish through this callback while it is set.
	void SetCommandChangedCallback(std::function<void()> callback);
	void SetBeforeSaveCallback(std::function<void()> callback) { before_save = std::move(callback); }
	void SetBeforeCommandCallback(std::function<void()> callback) { before_command = std::move(callback); }
	void SetSaveAsCallback(std::function<void(agi::fs::path const&)> callback) { save_as_callback = std::move(callback); }
	void SetExternalCommandsBlocked(std::function<bool()> callback) { external_commands_blocked = std::move(callback); }
	[[nodiscard]] bool CanRunAutomation() const;
	[[nodiscard]] bool CanStartAutomationExport() const;
	void RefreshAfterAutomation();
	bool SetAutomationSelection(int start, int stop);
	[[nodiscard]] std::pair<int, int> GetAutomationSelection() const;

	[[nodiscard]] std::shared_ptr<agi::hotkey::Hotkey> GetHotkeys() const { return hotkeys; }
	[[nodiscard]] bool HasDraft() const { return timing_draft; }
	[[nodiscard]] PasteOverDialog *GetPasteOverDialog() const { return paste_over_dialog.get(); }
	[[nodiscard]] BodyColorState GetBodyColorState() const;
	[[nodiscard]] BodyTextDragState GetBodyTextDragState() const;
	[[nodiscard]] ColorPickerDialog *GetColorPickerDialog() const { return color_picker_dialog.get(); }
	[[nodiscard]] FontPickerDialog *GetFontPickerDialog() const { return font_picker_dialog.get(); }
	[[nodiscard]] SubtitleGrid *GetGrid() const { return grid; }
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetStatusLabel() const { return status; }
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetSummaryLabel() const { return summary; }
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetStatusLabel(std::size_t index) const { return status_panel.labels.at(index); }
	void SetLastCommand(vl::WString const& caption);
	void SetCommandDisplayName(std::string const& name, vl::WString const& caption);
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetRowsMenuButton() const { return rows_menu; }
	[[nodiscard]] vl::presentation::controls::GuiToolstripButton *GetSortButton(SubtitleSortKey key, bool selected_only) const {
		return sort_buttons.at(selected_only ? 1 : 0).at(static_cast<std::size_t>(key));
	}
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetStartEditor() const { return start_editor; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetEndEditor() const { return end_editor; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetCommentCheck() const { return comment_check; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetStyleCombo() const { return style_combo; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetActorCombo() const { return actor_combo; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetEffectCombo() const { return effect_combo; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetActorEditor() const { return actor_editor; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetEffectEditor() const { return effect_editor; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetLayerEditor() const { return layer_editor; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetMarginEditor(int index) const { return margin_editors.at(static_cast<std::size_t>(index)); }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetDurationEditor() const { return duration_editor; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetTimeModeButton(SubtitleTimeDisplayMode mode) const { return mode_buttons[static_cast<std::size_t>(mode)]; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetShowOriginalCheck() const { return show_original_check; }
	[[nodiscard]] vl::presentation::controls::GuiMultilineTextBox *GetOriginalEditor() const { return original_editor; }
	[[nodiscard]] std::string const& GetInitialText() const { return initial_text; }
	[[nodiscard]] SubtitleTimeDisplayMode GetTimeDisplayMode() const { return time_display_mode; }
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetCharCountLabel() const { return char_count_label; }
	[[nodiscard]] vl::presentation::controls::GuiDocumentViewer *GetTextEditor() const { return editor; }
	[[nodiscard]] vl::presentation::controls::GuiDocumentViewer *GetActiveTextEditor() const;
	[[nodiscard]] BodyCalltipState GetBodyCalltipState() const;
	[[nodiscard]] BodySpellingState const& GetBodySpellingState() const { return body_spelling_state; }
	[[nodiscard]] BodyThesaurusState GetBodyThesaurusState() const;
	[[nodiscard]] BodySpellingMenuState GetBodySpellingMenuState() const;
	[[nodiscard]] vl::presentation::controls::GuiToolstripMenu *GetBodySpellingMenu() const { return body_spelling_menu.get(); }
	[[nodiscard]] vl::presentation::controls::GuiTooltip *GetBodyCalltipWindow() const { return body_calltip.get(); }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetBodyCalltipContent() const;
	bool ReplaceBodySelection(std::string const& text);
	[[nodiscard]] auto const& GetMainToolbarButtons() const { return main_toolbar_buttons; }
	[[nodiscard]] std::vector<std::pair<std::string, vl::presentation::controls::GuiButton *>> GetCommandButtons() const;
	[[nodiscard]] vl::presentation::compositions::GuiFlowComposition *GetCommandButtonsRow() const;
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(EditorAction action) const {
		return buttons.at(static_cast<std::size_t>(action));
	}
};

}
