#include "editor_window.h"
#include "editor_text_drag.h"
#include "ass_syntax_style.h"
#include "AegisubAssCalltip.h"
#include "AegisubIntegerSpinner.h"
#include "numeric_spinner.h"
#include "text_offsets.h"
#include "localization.h"
#include "translation_service.h"

#include "color_picker_dialog.h"
#include "font_picker_dialog.h"
#include "style_editor_dialog.h"
#include "style_manager_dialog.h"
#include "text_import_options_dialog.h"
#include "single_choice_dialog.h"
#include "autosave_recovery_dialog.h"
#include "attachment_manager_dialog.h"
#include "ass_style_resolution.h"
#include "subtitle_properties_dialog.h"
#include "export_dialog.h"
#include "resample_dialog.h"
#include "video_property_update.h"
#include "font_collector_dialog.h"
#include "font_usage_inventory_dialog.h"
#include "font_portability_audit_dialog.h"
#include "shift_times_dialog.h"
#include "select_lines_dialog.h"
#include "log_viewer_dialog.h"
#include "karaoke_copier_dialog.h"
#include "timing_processor_dialog.h"
#include "styling_assistant_dialog.h"
#include "spell_checker_dialog.h"
#include "preferences_dialog.h"
#include "preferences_options.h"
#include "search_replace_dialog.h"
#include "native_bitmaps.h"

#include "libresrc/bitmap.h"

#include "ass_compat.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "charset_choice.h"
#include "font_check.h"
#include "keyboard_shortcuts.h"
#include "options.h"
#include "command_help.generated.h"
#include "include/aegisub/toolbar.h"
#include "include/aegisub/spellchecker.h"
#include "paste_over_dialog.h"
#include "progress_dialog.h"
#include "row_clipboard.h"
#include "subtitle_edit_ops.h"
#include "subtitle_timing_ops.h"
#include "subtitle_format.h"
#include "subtitle_grid.h"
#include "subtitle_loader.h"
#include "time_display_mode.h"
#include "timing_text_input.h"
#include "tooltip_label.h"
#include "ui_services.h"

#include <libaegisub/calltip_provider.h>
#include <libaegisub/character_count.h>
#include <libaegisub/charset_conv.h>
#include <libaegisub/fs.h>
#include <libaegisub/format.h>
#include <libaegisub/exception.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/spellchecker.h>
#include <libaegisub/vfr.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#undef GetMessage

#include <algorithm>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <tuple>
#include <unordered_set>

namespace aegisub::gacui {
class AssCalltipContent final : public generated::AssCalltipContent {
	public:
	AssCalltipContent();
	void SetTip(std::string const& text, std::size_t highlight_start, std::size_t highlight_end);
};

AssCalltipContent::AssCalltipContent() {
	auto font = calltipParameter->GetDisplayFont();
	font.bold = true;
	calltipParameter->SetFont(font);
	std::vector<vl::presentation::compositions::GuiGraphicsComposition *> pending{GetBoundsComposition()};
	while (!pending.empty()) {
		auto *node = pending.back();
		pending.pop_back();
		node->SetTransparentToMouse(true);
		for (auto *child : node->Children()) pending.push_back(child);
	}
}

void AssCalltipContent::SetTip(std::string const& text, std::size_t highlight_start, std::size_t highlight_end) {
	auto wide = [](std::string const& bytes) {
		return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(bytes.data()), static_cast<vl::vint>(bytes.size())));
	};
	calltipPrefix->SetText(wide(text.substr(0, highlight_start)));
	calltipParameter->SetText(wide(text.substr(highlight_start, highlight_end - highlight_start)));
	calltipSuffix->SetText(wide(text.substr(highlight_end)));
}

namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

constexpr std::array<char const *, agi::ass::SyntaxStyle::KARAOKE_VARIABLE + 1> BodySyntaxColorNames{
	"Normal", "Comment", "Drawing Command", "Drawing X", "Drawing Y", "Drawing X", "Drawing Y",
	"Brackets", "Slashes", "Tags", "Error", "Parameters", "Line Break", "Karaoke Template", "Karaoke Variable"};

struct FoldCommandSpec {
	char const *name;
	SubtitleFoldAction action;
	char const *label;
};

constexpr std::array FoldCommands{
	FoldCommandSpec{.name = "grid/fold/create", .action = SubtitleFoldAction::Create, .label = N_("Create Fold Group")},
	FoldCommandSpec{.name = "grid/fold/toggle", .action = SubtitleFoldAction::Toggle, .label = N_("Toggle Fold Group")},
	FoldCommandSpec{.name = "grid/fold/expand", .action = SubtitleFoldAction::Expand, .label = N_("Expand Fold Group")},
	FoldCommandSpec{.name = "grid/fold/collapse", .action = SubtitleFoldAction::Collapse, .label = N_("Collapse Fold Group")},
	FoldCommandSpec{.name = "grid/fold/clear", .action = SubtitleFoldAction::Clear, .label = N_("Clear Fold Group")},
	FoldCommandSpec{.name = "grid/fold/expand/all", .action = SubtitleFoldAction::ExpandAll, .label = N_("Expand All Fold Groups")},
	FoldCommandSpec{.name = "grid/fold/collapse/all", .action = SubtitleFoldAction::CollapseAll, .label = N_("Collapse All Fold Groups")},
	FoldCommandSpec{.name = "grid/fold/clear/all", .action = SubtitleFoldAction::ClearAll, .label = N_("Clear All Fold Groups")}};

struct CursorSplitCommandSpec {
	char const *name;
	SubtitleCursorSplitMode mode;
	char const *label;
};

constexpr std::array CursorSplitCommands{
	CursorSplitCommandSpec{.name = "edit/line/split/estimate", .mode = SubtitleCursorSplitMode::Estimate, .label = N_("Split at cursor (estimate times)")},
	CursorSplitCommandSpec{.name = "edit/line/split/preserve", .mode = SubtitleCursorSplitMode::Preserve, .label = N_("Split at cursor (preserve times)")},
	CursorSplitCommandSpec{.name = "edit/line/split/video", .mode = SubtitleCursorSplitMode::Video, .label = N_("Split at cursor (at video frame)")}};

struct FrameSplitCommandSpec {
	char const *name;
	subtitle_timing_ops::FrameSplitMode mode;
	char const *label;
};

constexpr std::array FrameSplitCommands{
	FrameSplitCommandSpec{.name = "edit/line/split/before", .mode = subtitle_timing_ops::FrameSplitMode::Before, .label = N_("Split lines before current frame")},
	FrameSplitCommandSpec{.name = "edit/line/split/after", .mode = subtitle_timing_ops::FrameSplitMode::After, .label = N_("Split lines after current frame")}};

struct VideoTimeInsertCommandSpec {
	char const *name;
	bool before;
	char const *label;
};

constexpr std::array VideoTimeInsertCommands{
	VideoTimeInsertCommandSpec{.name = "subtitle/insert/before/videotime", .before = true, .label = N_("Before Current, at Video Time")},
	VideoTimeInsertCommandSpec{.name = "subtitle/insert/after/videotime", .before = false, .label = N_("After Current, at Video Time")}};

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::string ToUtf8(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

void BackupLoadedSubtitles(SubtitleDocument const& loaded) {
	if (!config::opt || !OPT_GET("App/Auto/Backup")->GetBool() || loaded.Path().empty())
		return;
	auto const& source = loaded.Path();
	if (agi::fs::HasExtension(source, "ssa") || IsMatroskaSubtitlePath(source))
		return;
	if (!SubtitleFormat::GetWriter(source)->CanSave(loaded.ReadOnlyFile()))
		return;
	auto const configured = OPT_GET("Path/Auto/Backup")->GetString();
	agi::Path paths = *config::path;
	paths.SetToken("?script", std::filesystem::absolute(source).parent_path());
	auto const directory = configured.empty() ? source.parent_path() : paths.Decode(configured);
	auto const name = agi::fs::PathFromString(agi::fs::PathToString(source.stem()) + ".ORIGINAL" + agi::fs::PathToString(source.extension()));
	auto const destination = directory / name;
	try {
		agi::fs::Copy(source, destination);
	}
	catch (agi::Exception const& error) {
		throw agi::EnvironmentError(FormatTr("Could not back up subtitles to {}: {}", agi::fs::PathToString(destination), error.GetMessage()));
	}
}

// wx names the command the pick runs in its armed hint, which also tells the user
// that hovering magnifies. The host's magnifier answers to the same description.
vl::WString ColorPickModeName(ColorSlot slot) {
	switch (slot) {
		case ColorSlot::Primary: return Tr("Primary Color from Video");
		case ColorSlot::Secondary: return Tr("Secondary Color from Video");
		case ColorSlot::Outline: return Tr("Outline Color from Video");
		case ColorSlot::Shadow: return Tr("Shadow Color from Video");
	}
	return Tr("Color from Video");
}

// One status line for a sampled colour: what went in, where it came from and how
// steady the picker judged it.
vl::WString DescribeColorPick(VideoColorSample const& sample) {
	std::wostringstream confidence;
	confidence << std::fixed << std::setprecision(2) << sample.confidence;
	auto text = ToGac(FormatTr("{} @ {},{} - video color pick: region {} px ({}x{}), confidence {}",
							   sample.color.GetHexFormatted(), sample.x, sample.y, sample.pixels,
							   sample.region_width, sample.region_height, ToUtf8(vl::WString(confidence.str().c_str()))));
	if (sample.edge_snapped)
		text += Tr(", edge snapped");
	if (sample.fallback)
		text += Tr(", region unstable, using local median");
	if (sample.capped)
		text += Tr(", capped at size limit");
	return text;
}

GuiDocumentConfig BodyBehavior() {
	return {.pasteAsPlainText = true,
			.wrapLine = true,
			.paragraphMode = GuiDocumentParagraphMode::Singleline,
			.paragraphPadding = false,
			.doubleLineBreaksBetweenParagraph = false,
			.spaceForFlattenedLineBreak = true,
			.paragraphRecycle = true};
}
enum class BodyTextState : std::uint8_t { Ready,
										  PendingSurrogate,
										  Invalid };

// The SDK holds a high surrogate before publishing text. This value is only
// exposed to derived classes in the pinned SDK.
class NativeBodyInputState : public GuiDocumentCommonInterface {
	public:
	[[nodiscard]] static bool HasPendingScalar(GuiDocumentCommonInterface const& body) {
		return body.*(&NativeBodyInputState::pendingHighSurrogate) != 0;
	}
};

BodyTextState InspectBodyText(vl::WString const& text) {
	bool pending = false;
	for (vl::vint i = 0; i < text.Length(); ++i) {
		auto const code = static_cast<std::uint32_t>(text[i]);
		if (code == 0)
			return BodyTextState::Invalid;
		if (code >= 0xD800 && code <= 0xDBFF) {
			if (i + 1 < text.Length() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
				++i;
			else
				pending = true;
		}
		else if (code >= 0xDC00 && code <= 0xDFFF)
			return BodyTextState::Invalid;
	}
	return pending ? BodyTextState::PendingSurrogate : BodyTextState::Ready;
}

BodyTextState InspectBodyInput(GuiDocumentViewer& body, vl::WString const& text) {
	auto const state = InspectBodyText(text);
	return state == BodyTextState::Ready && NativeBodyInputState::HasPendingScalar(body) ? BodyTextState::PendingSurrogate : state;
}

// What the original-text row demands while it is shown: the read-only editor's
// floor, the button row and the cell padding between them.
constexpr vl::vint OriginalRowHeight = 100 + 28 + 6;

GuiTableComposition *MakeEditorTable(GuiGraphicsComposition *parent, int rows, int columns) {
	auto *table = new GuiTableComposition;
	table->SetAlignmentToParent(Margin(6, 6, 6, 6));
	table->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
	table->SetBorderVisible(false);
	table->SetCellPadding(6);
	table->SetRowsAndColumns(rows, columns);
	for (int row = 0; row < rows; ++row)
		table->SetRowOption(row, GuiCellOption::MinSizeOption());
	for (int column = 0; column < columns; ++column)
		table->SetColumnOption(column, GuiCellOption::PercentageOption(1));
	parent->AddChild(table);
	return table;
}

GuiCellComposition *AddEditorCell(GuiTableComposition *table, int row, int column) {
	auto *cell = new GuiCellComposition;
	cell->SetSite(row, column, 1, 1);
	table->AddChild(cell);
	return cell;
}

void MoveEditorControl(GuiControl *control, GuiGraphicsComposition *parent) {
	auto *bounds = control->GetBoundsComposition();
	bounds->GetParent()->RemoveChild(bounds);
	bounds->SetExpectedBounds({});
	bounds->SetAlignmentToParent(Margin(0, 0, 0, 0));
	parent->AddChild(bounds);
}

auto const& MainToolbarCommands() {
	static const std::array toolbar_commands{
		std::pair{"subtitle/new", AEGISUB_NATIVE_BITMAP(new_toolbutton)},
		std::pair{"subtitle/open", AEGISUB_NATIVE_BITMAP(open_toolbutton)},
		std::pair{"subtitle/save", AEGISUB_NATIVE_BITMAP(save_toolbutton)},
		std::pair{"video/jump", AEGISUB_NATIVE_BITMAP(jumpto_button)},
		std::pair{"video/zoom/in", AEGISUB_NATIVE_BITMAP(zoom_in_button)},
		std::pair{"video/zoom/out", AEGISUB_NATIVE_BITMAP(zoom_out_button)},
		std::pair{"video/jump/start", AEGISUB_NATIVE_BITMAP(video_to_substart)},
		std::pair{"video/jump/end", AEGISUB_NATIVE_BITMAP(video_to_subend)},
		std::pair{"time/snap/start_video", AEGISUB_NATIVE_BITMAP(substart_to_video)},
		std::pair{"time/snap/end_video", AEGISUB_NATIVE_BITMAP(subend_to_video)},
		std::pair{"subtitle/select/visible", AEGISUB_NATIVE_BITMAP(select_visible_button)},
		std::pair{"time/snap/scene", AEGISUB_NATIVE_BITMAP(snap_subs_to_scene)},
		std::pair{"time/frame/current", AEGISUB_NATIVE_BITMAP(shift_to_frame)},
		std::pair{"time/align", AEGISUB_NATIVE_BITMAP(button_align)},
		std::pair{"tool/style/manager", AEGISUB_NATIVE_BITMAP(style_toolbutton)},
		std::pair{"subtitle/properties", AEGISUB_NATIVE_BITMAP(properties_toolbutton)},
		std::pair{"subtitle/attachment", AEGISUB_NATIVE_BITMAP(attach_button)},
		std::pair{"tool/font_collector", AEGISUB_NATIVE_BITMAP(font_collector_button)},
		std::pair{"am/meta", AEGISUB_NATIVE_BITMAP(automation_toolbutton)},
		std::pair{"tool/assdraw", AEGISUB_NATIVE_BITMAP(assdraw)},
		std::pair{"time/shift", AEGISUB_NATIVE_BITMAP(shift_times_toolbutton)},
		std::pair{"tool/style/assistant", AEGISUB_NATIVE_BITMAP(styling_toolbutton)},
		std::pair{"tool/translation_assistant", AEGISUB_NATIVE_BITMAP(translation_toolbutton)},
		std::pair{"tool/resampleres", AEGISUB_NATIVE_BITMAP(resample_toolbutton)},
		std::pair{"tool/time/postprocess", AEGISUB_NATIVE_BITMAP(timing_processor_toolbutton)},
		std::pair{"tool/time/kanji", AEGISUB_NATIVE_BITMAP(kara_timing_copier)},
		std::pair{"subtitle/spellcheck", AEGISUB_NATIVE_BITMAP(spellcheck_toolbutton)},
		std::pair{"app/options", AEGISUB_NATIVE_BITMAP(options_button)},
		std::pair{"grid/tag/cycle_hiding", AEGISUB_NATIVE_BITMAP(toggle_tag_hiding)}};
	return toolbar_commands;
}
}

struct EditorWindow::BodyAnalysis {
	AssBodyAnalysis ass;
	AssFile const *source = nullptr;
	int line_id = 0;
	std::optional<std::vector<subtitle_edit_ops::ColorSpan>> colors;
};

EditorWindow::EditorWindow(GuiWindow& window, SubtitleDocument& document, SubtitleLoader& loader,
						   std::shared_ptr<agi::FileDialogService> files, std::shared_ptr<agi::InteractionSink> interactions,
						   std::function<void(std::exception_ptr)> report_error, GuiControl *container,
						   std::shared_ptr<RowClipboard> clipboard, std::shared_ptr<agi::hotkey::Hotkey> hotkeys,
						   std::shared_ptr<agi::BackgroundRunnerFactory> background_runners, EditorMounts mounts, bool uses_skia_audio)
	: window(window), container(container ? *container : window), document(document), loader(loader), files(std::move(files)),
	  interactions(std::move(interactions)), clipboard(std::move(clipboard)), hotkeys(std::move(hotkeys)),
	  background_runners(std::move(background_runners)), report_error(std::move(report_error)), uses_skia_audio(uses_skia_audio) {
	if (!this->hotkeys) {
		if (!config::path || !config::opt)
			throw std::logic_error(_("The editor needs runtime configuration or an injected hotkey map"));
		this->hotkeys = LoadEditorHotkeys(config::path->Decode("?user/hotkey.json"), *config::opt);
	}
	if (!this->clipboard)
		this->clipboard = CreateRowClipboard(window, activation.GetLifetime());
	if (!this->background_runners)
		this->background_runners = CreateBackgroundRunnerFactory(window, activation.GetLifetime());
	struct ButtonSpec {
		EditorAction action;
		vl::WString text;
		int x;
		int width;
	};
	for (auto const& spec : std::array{
			 ButtonSpec{.action = EditorAction::Open, .text = Tr("Open..."), .x = 12, .width = 90},
			 ButtonSpec{.action = EditorAction::Save, .text = Tr("Save"), .x = 110, .width = 70},
			 ButtonSpec{.action = EditorAction::SaveAs, .text = Tr("Save As..."), .x = 188, .width = 95},
			 ButtonSpec{.action = EditorAction::Undo, .text = Tr("Undo"), .x = 291, .width = 75},
			 ButtonSpec{.action = EditorAction::Redo, .text = Tr("Redo"), .x = 374, .width = 75},
			 ButtonSpec{.action = EditorAction::CancelLoad, .text = Tr("Cancel load"), .x = 457, .width = 115},
			 ButtonSpec{.action = EditorAction::New, .text = Tr("New"), .x = 580, .width = 70},
			 ButtonSpec{.action = EditorAction::Apply, .text = Tr("Apply text + timing"), .x = 12, .width = 160},
			 ButtonSpec{.action = EditorAction::Discard, .text = Tr("Discard timing"), .x = 180, .width = 125},
			 ButtonSpec{.action = EditorAction::SnapStart, .text = Tr("Start = displayed frame"), .x = 313, .width = 190},
			 ButtonSpec{.action = EditorAction::SnapEnd, .text = Tr("End = displayed frame"), .x = 511, .width = 185},
			 ButtonSpec{.action = EditorAction::InsertBefore, .text = Tr("Insert before"), .x = 430, .width = 110},
			 ButtonSpec{.action = EditorAction::InsertAfter, .text = Tr("Insert after"), .x = 548, .width = 110},
			 ButtonSpec{.action = EditorAction::Delete, .text = Tr("Delete lines"), .x = 666, .width = 124}}) {
		if (auto *mounted = mounts.buttons.at(static_cast<std::size_t>(spec.action))) {
			buttons.at(static_cast<std::size_t>(spec.action)) = mounted;
			continue;
		}
		auto button = new GuiButton(theme::ThemeName::Button);
		button->SetText(spec.text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, 12), Size(spec.width, 32)));
		if (spec.action == EditorAction::Apply || spec.action == EditorAction::Discard ||
			spec.action == EditorAction::SnapStart || spec.action == EditorAction::SnapEnd)
			button->GetBoundsComposition()->SetAlignmentToParent(Margin(spec.x, -1, -1, 174));
		if (spec.action == EditorAction::InsertBefore || spec.action == EditorAction::InsertAfter || spec.action == EditorAction::Delete) {
			button->GetBoundsComposition()->SetAlignmentToParent(Margin(spec.x, -1, -1, 212));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, 12), Size(spec.width, 28)));
		}
		this->container.AddChild(button);
		buttons.at(static_cast<std::size_t>(spec.action)) = button;
		if (spec.action == EditorAction::Apply || spec.action == EditorAction::Discard)
			button->SetVisible(false);
	}
	rows_menu = dynamic_cast<GuiToolstripButton *>(mounts.buttons.at(static_cast<std::size_t>(EditorAction::Rows)));
	buttons.at(static_cast<std::size_t>(EditorAction::Rows)) = rows_menu;
	auto row_items = [this] {
		if (!rows_menu) {
			rows_menu = new GuiToolstripButton(theme::ThemeName::MenuBarButton);
			rows_menu->SetText(Tr("Tools"));
			rows_menu->GetBoundsComposition()->SetExpectedBounds(Rect(Point(658, 12), Size(132, 32)));
			this->container.AddChild(rows_menu);
			rows_menu->CreateToolstripSubMenu({});
			buttons.at(static_cast<std::size_t>(EditorAction::Rows)) = rows_menu;
		}
		return rows_menu->GetToolstripSubMenu();
	};
	for (auto const& [action, label] : std::array{
			 std::pair{EditorAction::Duplicate, Tr("Duplicate selected lines")},
			 std::pair{EditorAction::MoveUp, Tr("Move selected lines up")},
			 std::pair{EditorAction::MoveDown, Tr("Move selected lines down")}}) {
		if (auto *mounted = mounts.buttons.at(static_cast<std::size_t>(action))) {
			buttons.at(static_cast<std::size_t>(action)) = mounted;
			continue;
		}
		auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		item->SetText(label);
		row_items()->GetToolstripItems().Add(item);
		buttons.at(static_cast<std::size_t>(action)) = item;
	}
	for (bool selected_only : {false, true}) {
		auto *sort_menu = mounts.sort_menus.at(selected_only ? 1 : 0);
		if (!sort_menu) {
			sort_menu = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
			sort_menu->SetText(selected_only ? Tr("Sort selected blocks") : Tr("Sort all lines"));
			row_items()->GetToolstripItems().Add(sort_menu);
			sort_menu->CreateToolstripSubMenu({});
		}
		sort_menus.at(selected_only ? 1 : 0) = sort_menu;
		for (auto const& [key, label] : std::array{
				 std::pair{SubtitleSortKey::Start, Tr("Start time")},
				 std::pair{SubtitleSortKey::End, Tr("End time")},
				 std::pair{SubtitleSortKey::Style, Tr("Style")},
				 std::pair{SubtitleSortKey::Actor, Tr("Actor")},
				 std::pair{SubtitleSortKey::Effect, Tr("Effect")},
				 std::pair{SubtitleSortKey::Layer, Tr("Layer")},
				 std::pair{SubtitleSortKey::Text, Tr("Text")},
				 std::pair{SubtitleSortKey::TextStripped, Tr("Stripped Text")},
				 std::pair{SubtitleSortKey::TextLength, Tr("Text by Length")},
				 std::pair{SubtitleSortKey::TextStrippedLength, Tr("Stripped Text by Length")}}) {
			auto *item = mounts.sort_buttons.at(selected_only ? 1 : 0).at(static_cast<std::size_t>(key));
			if (!item) {
				item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
				item->SetText(label);
				sort_menu->GetToolstripSubMenu()->GetToolstripItems().Add(item);
			}
			sort_buttons.at(selected_only ? 1 : 0).at(static_cast<std::size_t>(key)) = item;
			static constexpr std::array names{"start", "end", "style", "actor", "effect", "layer", "text", "text_stripped", "text_length", "text_stripped_length"};
			BindCommand(std::string("grid/sort/") + names.at(static_cast<std::size_t>(key)) + (selected_only ? "/selected" : ""), item, [this, key, selected_only] { SortLines(key, selected_only); }, true);
		}
	}
	for (auto const& [action, label] : std::array{
			 std::pair{EditorAction::CopyLines, Tr("Copy selected lines")},
			 std::pair{EditorAction::CutLines, Tr("Cut selected lines")},
			 std::pair{EditorAction::PasteLines, Tr("Paste lines")},
			 std::pair{EditorAction::PasteOver, Tr("Paste lines over...")},
			 std::pair{EditorAction::CheckFonts, Tr("Check fonts...")}}) {
		if (auto *mounted = mounts.buttons.at(static_cast<std::size_t>(action))) {
			buttons.at(static_cast<std::size_t>(action)) = mounted;
			continue;
		}
		auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		item->SetText(label);
		row_items()->GetToolstripItems().Add(item);
		buttons.at(static_cast<std::size_t>(action)) = item;
	}
	status_panel = mounts.status_panel;
	if (status_panel.table) {
		status = status_panel.labels[1];
		summary = status_panel.labels[3];
		for (auto *control : status_panel.labels) {
			if (auto *label = dynamic_cast<vl::presentation::elements::GuiSolidLabelElement *>(control->TypedControlTemplateObject(true)->GetOwnedElement().Obj()))
				label->SetEllipse(true);
		}
		auto timer_host = GetUiTimerHost();
		if (!timer_host)
			throw std::logic_error(_("Workspace status requires a UI timer host"));
		activity_timer = timer_host->CreateTimer([this, weak = activation.GetLifetime()] {
			if (!weak.expired()) {
				activity = {};
				RefreshState(false);
			}
		});
	}
	else {
		status = new GuiLabel(theme::ThemeName::Label);
		status->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 54, 12, -1));
		this->container.AddChild(status);
		summary = new GuiLabel(theme::ThemeName::Label);
		summary->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 12));
		this->container.AddChild(summary);
	}
	if (mounts.panel.body) {
		editor = mounts.panel.body;
		start_editor = mounts.panel.start;
		end_editor = mounts.panel.end;
		edit_table = mounts.panel.table;
	}
	else {
		editor = new GuiDocumentViewer(theme::ThemeName::DocumentViewer, BodyBehavior());
		editor->SetEditMode(GuiDocumentEditMode::Editable);
		// Both wx body editors navigate between controls on Tab. GacUI's text
		// controls accept literal tabs by default, even in a single-line time field.
		editor->SetAcceptTabInput(false);
		editor->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 40));
		editor->GetBoundsComposition()->SetPreferredMinSize(Size(0, 126));
		this->container.AddChild(editor);
		auto make_time_editor = [&](int x) {
			auto *control = new GuiSinglelineTextBox(theme::ThemeName::SinglelineTextBox);
			control->SetAcceptTabInput(false);
			control->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 116), Size(96, 24)));
			control->GetBoundsComposition()->SetPreferredMinSize(Size(96, 24));
			this->container.AddChild(control);
			return control;
		};
		start_editor = make_time_editor(134);
		end_editor = make_time_editor(236);
	}
	BuildMetadataControls(mounts);
	BuildOriginalControls(mounts);
	grid = new SubtitleGrid(document, [this, weak = activation.GetLifetime()] { if (!weak.expired()) SelectionChanged(); });
	grid->SetFoldToggleHandler([this, weak = activation.GetLifetime()](int source_row) {
		return !weak.expired() && ApplyFold(SubtitleFoldAction::Toggle, source_row);
	});
	grid->SetFrameVisibilityQuery([this, weak = activation.GetLifetime()](int start, int end) {
		if (weak.expired() || !displayed_video)
			return false;
		auto const frame = displayed_video();
		if (!frame || frame->opening || frame->frame < 0 || !frame->timecodes || !frame->timecodes->IsLoaded())
			return false;
		try {
			if (frame->timecodes->CheckedFrameAtTime(start, agi::vfr::START) > frame->frame)
				return false;
		}
		catch (std::overflow_error const&) {
			return false;
		}
		try {
			return frame->timecodes->CheckedFrameAtTime(end, agi::vfr::END) >= frame->frame;
		}
		catch (std::overflow_error const&) {
			return true;
		}
	});
	grid->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 180, 12, 250));
	this->container.AddChild(grid);
	if (mounts.grid)
		MountWorkspaceControls(mounts);

	BindCommand("subtitle/open", GetButton(EditorAction::Open), [this] { Open(); });
	RegisterCommand("subtitle/open/charset", nullptr, [this] { Open(true); });
	RegisterCommand("subtitle/open/autosave", nullptr, [this] { OpenAutosave(); });
	for (auto const *name : {"subtitle/close", "app/exit"}) {
		RegisterCommand(name, nullptr, [this] { this->window.Close(); });
		commands.at(name).enabled = [this] { return this->window.GetEnabled(); };
	}
	if (auto *button = mounts.toolbar_buttons[22])
		BindCommand("tool/translation_assistant", button, [this] { ShowTranslationAssistant(); });
	else
		RegisterCommand("tool/translation_assistant", nullptr, [this] { ShowTranslationAssistant(); });
	if (auto *button = mounts.toolbar_buttons[21])
		BindCommand("tool/style/assistant", button, [this] { ShowStylingAssistant(); });
	else
		RegisterCommand("tool/style/assistant", nullptr, [this] { ShowStylingAssistant(); });
	RegisterCommand("tool/line/select", nullptr, [this] { ShowSelectLines(); });
	if (auto *button = mounts.toolbar_buttons[10])
		BindCommand("subtitle/select/visible", button, [this] { SelectVisibleLines(); });
	else
		RegisterCommand("subtitle/select/visible", nullptr, [this] { SelectVisibleLines(); });
	commands.at("subtitle/select/visible").enabled = [this] {
		auto frame = displayed_video ? displayed_video() : std::nullopt;
		return this->document.HasDocument() && !this->loader.IsLoading() && !HasUncommittableInput() && !HasDraft() &&
			   frame && !frame->opening && frame->frame >= 0 && frame->timecodes && frame->timecodes->IsLoaded();
	};
	if (auto *button = mounts.toolbar_buttons[28])
		BindCommand("grid/tag/cycle_hiding", button, [this] { CycleTagHiding(); });
	else
		RegisterCommand("grid/tag/cycle_hiding", nullptr, [this] { CycleTagHiding(); });
	commands.at("grid/tag/cycle_hiding").enabled = [] { return config::opt != nullptr; };
	for (auto const& [name, mode] : {std::pair{"grid/tags/show", 0}, {"grid/tags/simplify", 1}, {"grid/tags/hide", 2}}) {
		RegisterCommand(name, nullptr, [mode] { OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(mode); });
		commands.at(name).enabled = [] { return config::opt != nullptr; };
		commands.at(name).checked = [mode] { return config::opt && OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == mode; };
	}
	SetCommandDisplayName("subtitle/select/visible", Tr("Select Visible"));
	SetCommandDisplayName("grid/tag/cycle_hiding", Tr("Cycle Tag Hiding Mode"));
	RegisterCommand("app/log", nullptr, [this] { ShowLogViewer(); });
	RegisterCommand("app/language", nullptr, [this] { ShowLanguage(); });
	commands.at("app/language").enabled = [] { return config::opt != nullptr; };
	SetCommandDisplayName("app/language", Tr("Language"));
	RegisterCommand("tool/font_portability_audit", nullptr, [this] { ShowFontPortabilityAudit(0); });
	RegisterCommand("tool/font_collector/normalize", nullptr, [this] { ShowFontPortabilityAudit(1); });
	RegisterCommand("tool/font_variant_audit", nullptr, [this] { ShowFontPortabilityAudit(2); });
	RegisterCommand("tool/font_usage_inventory", nullptr, [this] { ShowFontUsageInventory(); });
	if (auto *copier_button = mounts.toolbar_buttons[25])
		BindCommand("tool/time/kanji", copier_button, [this] { ShowKaraokeCopier(); });
	else
		RegisterCommand("tool/time/kanji", nullptr, [this] { ShowKaraokeCopier(); });
	if (auto *button = mounts.toolbar_buttons[26])
		BindCommand("subtitle/spellcheck", button, [this] { ShowSpellChecker(); });
	else
		RegisterCommand("subtitle/spellcheck", nullptr, [this] { ShowSpellChecker(); });
	if (auto *collector_button = mounts.toolbar_buttons[17])
		BindCommand("tool/font_collector", collector_button, [this] { ShowFontCollector(); });
	else
		RegisterCommand("tool/font_collector", nullptr, [this] { ShowFontCollector(); });
	if (auto *timing_button = mounts.toolbar_buttons[24])
		BindCommand("tool/time/postprocess", timing_button, [this] { ShowTimingProcessor(); });
	else
		RegisterCommand("tool/time/postprocess", nullptr, [this] { ShowTimingProcessor(); });
	if (auto *button = mounts.toolbar_buttons[27])
		BindCommand("app/options", button, [this] { ShowPreferences(); });
	else
		RegisterCommand("app/options", nullptr, [this] { ShowPreferences(); });
	RegisterCommand("subtitle/find", nullptr, [this] { ShowSearchReplace(false); });
	RegisterCommand("edit/find_replace", nullptr, [this] { ShowSearchReplace(true); });
	RegisterCommand("subtitle/find/next", nullptr, [this] { SearchLast(false); });
	RegisterCommand("subtitle/find/all", nullptr, [this] { SearchLast(true); });
	if (auto *button = mounts.toolbar_buttons[15])
		BindCommand("subtitle/properties", button, [this] { ShowSubtitleProperties(); });
	else
		RegisterCommand("subtitle/properties", nullptr, [this] { ShowSubtitleProperties(); });
	if (auto *button = mounts.toolbar_buttons[16])
		BindCommand("subtitle/attachment", button, [this] { ShowAttachmentManager(); });
	else
		RegisterCommand("subtitle/attachment", nullptr, [this] { ShowAttachmentManager(); });
	RegisterCommand("tool/export", nullptr, [this] { ShowExport(); });
	if (auto *resample_button = mounts.toolbar_buttons[23])
		BindCommand("tool/resampleres", resample_button, [this] { ShowResample(); });
	else
		RegisterCommand("tool/resampleres", nullptr, [this] { ShowResample(); });
	if (auto *manager_button = mounts.toolbar_buttons[14])
		BindCommand("tool/style/manager", manager_button, [this] { OpenStyleManager(BuildGacFontFamilySelectionModel()); });
	else
		RegisterCommand("tool/style/manager", nullptr, [this] { OpenStyleManager(BuildGacFontFamilySelectionModel()); });
	BindCommand("subtitle/new", GetButton(EditorAction::New), [this] { New(); });
	BindCommand("subtitle/insert/before", GetButton(EditorAction::InsertBefore), [this] { InsertLine(true); }, true);
	BindCommand("subtitle/insert/after", GetButton(EditorAction::InsertAfter), [this] { InsertLine(false); }, true);
	for (auto const& spec : VideoTimeInsertCommands) {
		if (!mounts.grid) {
			auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
			item->SetText(Tr(spec.label));
			auto& items = row_items()->GetToolstripItems();
			items.Insert(items.IndexOf(GetButton(EditorAction::Duplicate)), item);
			BindCommand(spec.name, item, [this, before = spec.before] { InsertLineAtVideoTime(before); }, true);
		}
		else
			RegisterCommand(spec.name, nullptr, [this, before = spec.before] { InsertLineAtVideoTime(before); }, true);
		SetCommandDisplayName(spec.name, Tr(spec.label));
		commands.at(spec.name).enabled = [this] { return CanInsertLineAtVideoTime(); };
	}
	BindCommand("edit/line/delete", GetButton(EditorAction::Delete), [this] { DeleteSelectedLines(); }, true);
	BindCommand("edit/line/duplicate", GetButton(EditorAction::Duplicate), [this] { DuplicateSelectedLines(); }, true);
	RegisterCommand("edit/line/join/concatenate", nullptr, [this] { JoinSelectedLines(subtitle_edit_ops::JoinMode::Concatenate); }, true);
	RegisterCommand("edit/line/join/keep_first", nullptr, [this] { JoinSelectedLines(subtitle_edit_ops::JoinMode::KeepFirst); }, true);
	RegisterCommand("edit/line/join/as_karaoke", nullptr, [this] { JoinSelectedLines(subtitle_edit_ops::JoinMode::Karaoke); }, true);
	RegisterCommand("edit/line/join/with_line_breaks", nullptr, [this] { JoinSelectedLines(subtitle_edit_ops::JoinMode::WithLineBreaks); }, true);
	RegisterCommand("time/continuous/start", nullptr, [this] { AdjoinSelection(true); }, true);
	RegisterCommand("time/continuous/end", nullptr, [this] { AdjoinSelection(false); }, true);
	RegisterCommand("edit/line/recombine", nullptr, [this] { RecombineSelectedLines(); }, true);
	RegisterCommand("grid/swap", nullptr, [this] { SwapSelectedLines(); }, true);
	RegisterCommand("edit/line/split/by_whitespace", nullptr, [this] { SplitSelectedLinesByWhitespace(); }, true);
	for (auto const& spec : CursorSplitCommands) {
		if (!mounts.grid) {
			auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
			item->SetText(Tr(spec.label));
			row_items()->GetToolstripItems().Add(item);
			BindCommand(spec.name, item, [this, mode = spec.mode] { SplitLineAtCursor(mode); });
		}
		else
			RegisterCommand(spec.name, nullptr, [this, mode = spec.mode] { SplitLineAtCursor(mode); });
		SetCommandDisplayName(spec.name, Tr(spec.label));
		commands.at(spec.name).enabled = [this, mode = spec.mode] { return CanSplitLineAtCursor(mode); };
	}
	if (!mounts.grid) {
		auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		item->SetText(Tr("Split Lines (by karaoke)"));
		row_items()->GetToolstripItems().Add(item);
		BindCommand("edit/line/split/by_karaoke", item, [this] { SplitSelectedLinesByKaraoke(); }, true);
	}
	else
		RegisterCommand("edit/line/split/by_karaoke", nullptr, [this] { SplitSelectedLinesByKaraoke(); }, true);
	SetCommandDisplayName("edit/line/split/by_karaoke", Tr("Split Lines (by karaoke)"));
	commands.at("edit/line/split/by_karaoke").enabled = [this] { return CanSplitSelectedLinesByKaraoke(); };
	auto *frame_split_predecessor = GetButton(EditorAction::Duplicate);
	for (auto const& spec : FrameSplitCommands) {
		if (!mounts.grid) {
			auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
			item->SetText(Tr(spec.label));
			auto& items = row_items()->GetToolstripItems();
			items.Insert(items.IndexOf(frame_split_predecessor) + 1, item);
			frame_split_predecessor = item;
			BindCommand(spec.name, item, [this, mode = spec.mode] { SplitSelectedLinesAtFrame(mode); }, true);
		}
		else
			RegisterCommand(spec.name, nullptr, [this, mode = spec.mode] { SplitSelectedLinesAtFrame(mode); }, true);
		SetCommandDisplayName(spec.name, Tr(spec.label));
		commands.at(spec.name).enabled = [this] { return CanSplitSelectedLinesAtFrame(); };
	}
	RegisterCommand("subtitle/select/all", nullptr, [this] { SelectAllLines(); }, true);
	SetCommandDisplayName("edit/line/join/concatenate", Tr("Concatenate"));
	SetCommandDisplayName("edit/line/join/keep_first", Tr("Keep First"));
	SetCommandDisplayName("edit/line/join/as_karaoke", Tr("As Karaoke"));
	SetCommandDisplayName("edit/line/join/with_line_breaks", Tr("Join with \\N"));
	SetCommandDisplayName("time/continuous/start", Tr("Change Start"));
	SetCommandDisplayName("time/continuous/end", Tr("Change End"));
	SetCommandDisplayName("edit/line/recombine", Tr("Recombine Lines"));
	SetCommandDisplayName("grid/swap", Tr("Swap Lines"));
	SetCommandDisplayName("edit/line/split/by_whitespace", Tr("Split lines by whitespace"));
	SetCommandDisplayName("subtitle/select/all", Tr("Select All"));
	BindCommand("grid/move/up", GetButton(EditorAction::MoveUp), [this] { MoveSelectedLines(true); }, true);
	BindCommand("grid/move/down", GetButton(EditorAction::MoveDown), [this] { MoveSelectedLines(false); }, true);
	for (auto const& spec : FoldCommands) {
		RegisterCommand(spec.name, nullptr, [this, action = spec.action] { ApplyFold(action); }, true);
		SetCommandDisplayName(spec.name, Tr(spec.label));
	}
	BindCommand("edit/line/copy", GetButton(EditorAction::CopyLines), [this] { CopyLines(); }, true);
	BindCommand("edit/line/cut", GetButton(EditorAction::CutLines), [this] { CutLines(); }, true);
	BindCommand("edit/line/paste", GetButton(EditorAction::PasteLines), [this] { PasteLines(); }, true);
	BindCommand("edit/line/paste/over", GetButton(EditorAction::PasteOver), [this] { PasteOverLines(); }, true);
	BindCommand("subtitle/save", GetButton(EditorAction::Save), [this] { Save(); });
	BindCommand("subtitle/save/as", GetButton(EditorAction::SaveAs), [this] { Save(true); });
	BindCommand("gacui/edit/apply", GetButton(EditorAction::Apply), [this] { ApplyText(); });
	std::array<std::function<void()>, 5> navigation_actions{
		[this] { NavigateSelectionHistory(false); },
		[this] { NavigateSelectionHistory(true); },
		[this] { ToggleSelectionAnchor(); },
		[this] { MoveActiveLine(false); },
		[this] { MoveActiveLine(true); }};
	static constexpr std::array navigation_names{"grid/selection/back", "grid/selection/forward", "grid/selection/anchor", "grid/line/prev", "grid/line/next"};
	std::array navigation_labels{Tr("Back in Selection History"), Tr("Forward in Selection History"), Tr("Anchor Current Line"), Tr("Previous Line"), Tr("Next Line")};
	for (std::size_t index = 0; index < navigation_names.size(); ++index) {
		auto *item = mounts.navigation_buttons[index];
		if (!item) {
			item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
			item->SetText(navigation_labels[index]);
			row_items()->GetToolstripItems().Add(item);
		}
		BindCommand(navigation_names[index], item, std::move(navigation_actions[index]));
		SetCommandDisplayName(navigation_names[index], navigation_labels[index]);
	}
	commands.at("grid/selection/back").enabled = [this] { return CanNavigateSelection() && this->document.CanNavigateSelectionBack(); };
	commands.at("grid/selection/forward").enabled = [this] { return CanNavigateSelection() && this->document.CanNavigateSelectionForward(); };
	commands.at("grid/selection/anchor").enabled = [this] { return CanToggleSelectionAnchor(); };
	commands.at("grid/line/prev").enabled = [this] { return CanNavigateSelection() && this->document.SourceToDisplayRow(this->document.ActiveRow()) > 0; };
	commands.at("grid/line/next").enabled = [this] {
		auto const display_row = this->document.SourceToDisplayRow(this->document.ActiveRow());
		return CanNavigateSelection() && display_row >= 0 && display_row + 1 < this->document.DisplayRowCount(); };
	BindCommand("grid/line/next/create", GetButton(EditorAction::NextLine), [this] {
		CommitTiming(true, false);
		FocusBody();
	});
	BindCommand("gacui/edit/discard", GetButton(EditorAction::Discard), [this] { DiscardDraft(); });
	BindCommand("edit/undo", GetButton(EditorAction::Undo), [this] { Undo(); });
	BindCommand("edit/redo", GetButton(EditorAction::Redo), [this] { Redo(); });
	struct TextCommandBinding {
		char const *name;
		ActiveTextCommand command;
		GuiToolstripButton *button;
		vl::WString caption;
	};
	std::array text_commands{
		TextCommandBinding{.name = "edit/text/undo", .command = ActiveTextCommand::Undo, .button = mounts.text_command_buttons[0], .caption = Tr("Undo Text Edit")},
		TextCommandBinding{.name = "edit/text/redo", .command = ActiveTextCommand::Redo, .button = mounts.text_command_buttons[1], .caption = Tr("Redo Text Edit")},
		TextCommandBinding{.name = "edit/text/select/all", .command = ActiveTextCommand::SelectAll, .button = mounts.text_command_buttons[2], .caption = Tr("Select All Text")}};
	for (auto const& binding : text_commands) {
		RegisterCommand(binding.name, nullptr, [this, command = binding.command] { ExecuteActiveTextCommand(command); });
		commands.at(binding.name).enabled = [this, command = binding.command] {
			return CanExecuteActiveTextCommand(command, GetActiveTextEditor());
		};
		SetCommandDisplayName(binding.name, binding.caption);
		if (binding.button)
			Listen(binding.button->Clicked, [this, name = std::string(binding.name)](GuiGraphicsComposition *, GuiEventArgs&) { ExecuteCommand(name); });
	}
	struct BlockMoveBinding {
		char const *name;
		subtitle_edit_ops::BlockMoveDirection direction;
		GuiToolstripButton *button;
		vl::WString caption;
	};
	std::array block_moves{
		BlockMoveBinding{.name = "gacui/edit/block/left", .direction = subtitle_edit_ops::BlockMoveDirection::Left, .button = mounts.block_move_buttons[0], .caption = Tr("Move ASS Block Left")},
		BlockMoveBinding{.name = "gacui/edit/block/right", .direction = subtitle_edit_ops::BlockMoveDirection::Right, .button = mounts.block_move_buttons[1], .caption = Tr("Move ASS Block Right")}};
	for (auto const& binding : block_moves) {
		RegisterCommand(binding.name, nullptr, [this, direction = binding.direction] { MoveBodyBlock(direction); });
		commands.at(binding.name).enabled = [this] { return CanUseBodySemantics() && editor->GetEditMode() == GuiDocumentEditMode::Editable; };
		SetCommandDisplayName(binding.name, binding.caption);
		if (binding.button)
			Listen(binding.button->Clicked, [this, name = std::string(binding.name)](GuiGraphicsComposition *, GuiEventArgs&) { ExecuteCommand(name); });
	}
	if (mounts.edit_menu)
		Listen(mounts.edit_menu->BeforeSubMenuOpening, [this, text_commands, block_moves](GuiGraphicsComposition *, GuiEventArgs&) {
			for (auto const& binding : text_commands)
				if (binding.button)
					binding.button->SetEnabled(QueryCommand(binding.name).enabled);
			for (auto const& binding : block_moves)
				if (binding.button)
					binding.button->SetEnabled(QueryCommand(binding.name).enabled);
		});
	mounts.additional_text_editors.push_back(editor);
	for (auto *text_editor : mounts.additional_text_editors) {
		if (text_editor != editor)
			Listen(text_editor->UndoRedoChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { NotifyCommandChanged(); });
		auto *events = text_editor->GetFocusableComposition()->GetEventReceiver();
		Listen(events->gotFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { NotifyCommandChanged(); });
		Listen(events->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { NotifyCommandChanged(); });
		});
	}
	BindCommand("gacui/subtitle/cancel-load", GetButton(EditorAction::CancelLoad), [this] { CancelLoad(); });
	if (auto *shift_button = mounts.toolbar_buttons[20])
		BindCommand("time/shift", shift_button, [this] { ShowShiftTimes(); });
	else
		RegisterCommand("time/shift", nullptr, [this] { ShowShiftTimes(); });
	if (auto *align_button = mounts.toolbar_buttons[13])
		BindCommand("time/align", align_button, [this] { if (align_to_video) align_to_video(); });
	else
		RegisterCommand("time/align", nullptr, [this] { if (align_to_video) align_to_video(); });
	BindCommand("time/snap/start_video", GetButton(EditorAction::SnapStart), [this] { SnapTiming(true); });
	BindCommand("time/snap/end_video", GetButton(EditorAction::SnapEnd), [this] { SnapTiming(false); });
	if (auto *button = mounts.toolbar_buttons[11])
		BindCommand("time/snap/scene", button, [this] { SnapTimingToScene(); });
	else
		RegisterCommand("time/snap/scene", nullptr, [this] { SnapTimingToScene(); });
	if (auto *button = mounts.toolbar_buttons[12])
		BindCommand("time/frame/current", button, [this] { ShiftTimingToCurrentFrame(); });
	else
		RegisterCommand("time/frame/current", nullptr, [this] { ShiftTimingToCurrentFrame(); });
	BindCommand("gacui/tool/check-fonts", GetButton(EditorAction::CheckFonts), [this] { CheckFonts(); });
	BindCommand("edit/style/bold", GetButton(EditorAction::Bold), [this] { ToggleStyleOverride(StyleOverride::Bold); });
	BindCommand("edit/style/italic", GetButton(EditorAction::Italic), [this] { ToggleStyleOverride(StyleOverride::Italic); });
	BindCommand("edit/style/underline", GetButton(EditorAction::Underline), [this] { ToggleStyleOverride(StyleOverride::Underline); });
	BindCommand("edit/style/strikeout", GetButton(EditorAction::Strikeout), [this] { ToggleStyleOverride(StyleOverride::Strikeout); });
	BindCommand("edit/font", GetButton(EditorAction::Font), [this] { PickFont(); });
	// The four colour buttons answer a double click with a video sample, so their
	// clicks belong to the gesture sequencer rather than to BindCommand.
	BindColorButton("edit/color/primary", "edit/color/primary/pick/video", ColorSlot::Primary, GetButton(EditorAction::ColorPrimary));
	BindColorButton("edit/color/secondary", "edit/color/secondary/pick/video", ColorSlot::Secondary, GetButton(EditorAction::ColorSecondary));
	BindColorButton("edit/color/outline", "edit/color/outline/pick/video", ColorSlot::Outline, GetButton(EditorAction::ColorOutline));
	BindColorButton("edit/color/shadow", "edit/color/shadow/pick/video", ColorSlot::Shadow, GetButton(EditorAction::ColorShadow));
	auto changed = [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_editor)
			field_range = std::nullopt;
		UpdateDraft();
	};
	Listen(editor->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		body_projection_dirty = true;
		QueueBodyColorSwatches();
		RunAction([this] { UpdateBody(); });
		if (!updating_editor)
			QueueBodyProjectionUpdate();
	});
	Listen(editor->GetFocusableComposition()->GetEventReceiver()->charInput,
		   [this](GuiGraphicsComposition *, GuiCharEventArgs&) {
			   // The SDK can hold a high surrogate without raising TextChanged.
			   if (!updating_editor && (body_input_incomplete || NativeBodyInputState::HasPendingScalar(*editor)) &&
				   body_input_incomplete != (InspectBodyInput(*editor, editor->GetText()) != BodyTextState::Ready)) {
				   QueueBodyCalltipUpdate();
				   QueueBodyColorSwatches();
				   RunAction([this] { RefreshState(false); });
			   }
		   });
	Listen(editor->GetFocusableComposition()->GetEventReceiver()->gotFocus,
		   [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyCalltipUpdate(); });
	Listen(editor->GetFocusableComposition()->GetEventReceiver()->lostFocus,
		   [this](GuiGraphicsComposition *, GuiEventArgs&) {
			   HideBodyCalltip();
			   HideBodySpellingMenu();
			   body_double_click_selection.reset();
			   RunAction([this] { RefreshState(false); });
		   });
	Listen(window.WindowLostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { HideBodyCalltip(); QueueBodySpellingFocusCheck(); body_double_click_selection.reset(); ++body_color_interaction; body_color_armed.reset(); });
	Listen(window.WindowGotFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyCalltipUpdate(); });
	Listen(window.BoundsChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyCalltipUpdate(); QueueBodyColorSwatches(); });
	Listen(editor->VisibleChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyColorSwatches(); });
	Listen(editor->GetBoundsComposition()->GetEventReceiver()->renderTargetChanged,
		   [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyColorSwatches(); });
	for (auto *composition = BodyDocumentComposition(); composition; composition = composition->GetParent())
		Listen(composition->CachedBoundsChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyCalltipUpdate(); QueueBodyColorSwatches(); });
	Listen(editor->GetHorizontalScroll()->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyCalltipUpdate(); QueueBodyColorSwatches(); });
	Listen(editor->GetVerticalScroll()->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueBodyCalltipUpdate(); QueueBodyColorSwatches(); });
	Listen(window.GetBoundsComposition()->GetEventReceiver()->mouseDown,
		   [this](GuiGraphicsComposition *sender, GuiMouseEventArgs& args) { OnBodyMouseDown(sender, args); });
	Listen(editor->GetBoundsComposition()->GetEventReceiver()->mouseDoubleClick,
		   [this](GuiGraphicsComposition *sender, GuiMouseEventArgs& args) {
			   if (!args.handled)
				   args.handled = OnBodyDoubleClick(sender, args);
		   });
	for (auto *control : {start_editor, end_editor, duration_editor})
		timing_inputs.push_back(std::make_unique<TimingTextInput>(*control, [this] { return time_display_mode; }, [this] { return !suppress_command_char; }));
	Listen(start_editor->TextChanged, changed);
	Listen(end_editor->TextChanged, changed);
	Listen(duration_editor->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_editor)
			NotifyCommandChanged();
	});
	for (auto *control : {start_editor, end_editor}) {
		Listen(control->GetFocusableComposition()->GetEventReceiver()->keyDown,
			   [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
				   if (args.code == VKEY::KEY_RETURN && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
					   args.handled = true;
					   RunAction([this] {
						   CommitTiming();
						   NotifyCommandChanged();
					   });
				   }
			   });
	}
	// The duration field takes the same Enter gesture but writes a relative edit:
	// it moves each selected row's end rather than its own value.
	Listen(duration_editor->GetFocusableComposition()->GetEventReceiver()->keyDown,
		   [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			   if (args.code == VKEY::KEY_RETURN && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				   args.handled = true;
				   RunAction([this] {
					   CommitDuration();
					   NotifyCommandChanged();
				   });
			   }
		   });
	Listen(editor->SelectionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		QueueBodyCalltipUpdate();
		if (!updating_editor && !this->loader.IsLoading() && !NativeBodyInputState::HasPendingScalar(*editor)) {
			if (!CurrentBodyAnalysis())
				return;
			auto const selection = CaptureTextSelection();
			if (selection.insertion_point != before_selection.insertion_point ||
				selection.selection_start != before_selection.selection_start || selection.selection_end != before_selection.selection_end) {
				this->document.EndTextEdit();
				++body_color_interaction;
				body_color_armed.reset();
			}
			before_selection = selection;
			this->document.SetTextSelection(before_selection);
			body_analysis->ass.UpdateBrackets(*editor);
		}
	});
	// GacUI records a local step after TextChanged. Clear it after PushStep's
	// notification instead; ClearUndoRedo itself does not raise this event.
	Listen(editor->UndoRedoChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		editor->ClearUndoRedo();
		if (!updating_editor && body_projection_dirty)
			RefreshBodySyntax();
	});
	Listen(start_editor->UndoRedoChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { start_editor->ClearUndoRedo(); });
	Listen(end_editor->UndoRedoChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { end_editor->ClearUndoRedo(); });
	Listen(duration_editor->UndoRedoChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { duration_editor->ClearUndoRedo(); });
	Listen(window.WindowClosing, [this](GuiGraphicsComposition *, GuiRequestEventArgs& args) {
		HideBodyCalltip();
		HideBodySpellingMenu();
		args.cancel = true;
		RunAction([&] { args.cancel = !RequestClose(); });
	});
	Listen(window.WindowClosed, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		ClearBodyColorSwatches();
		HideBodyCalltip();
		HideBodySpellingMenu();
		body_double_click_selection.reset();
		activation.Deactivate();
		body_thesaurus_connection.Disconnect();
		body_thesaurus.reset();
	});
	Listen(window.EnabledChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		QueueBodyCalltipUpdate();
		if (spell_checker_dialog && spell_checker_dialog->IsOpen())
			RefreshState(false);
		else
			NotifyCommandChanged();
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { NotifyCommandChanged(); });
	});
	// Deferred until every command is bound: applying the switch refreshes state. wx
	// persists it, so a session that left the original showing reopens that way.
	auto const show_initial = config::GetBoolOptionOrDefault("Subtitle/Show Original", false);
	show_original_check->SetSelected(show_initial);
	SetShowOriginal(show_initial);
	if (config::opt && config::path) {
		body_spellchecker = SpellCheckerFactory::GetSpellChecker();
		body_thesaurus = std::make_unique<Thesaurus>();
		body_thesaurus_connection = body_thesaurus->AddStateChangedListener([this] { HideBodySpellingMenu(); });
	}
	RefreshStyleChoices();
	RefreshMetadataChoices();
	LoadEditor();
	RefreshState();
	ApplyEditorFont();
	ApplyGridFont();
	// A pick writes into the row it was armed against, so a commit, a row change or
	// an undo while it waits ends the wait instead of tagging wherever the caret has
	// since wandered. wx invalidates its session through the same signals.
	document_connections.emplace_back(document.AddCommitDetailsListener([this](AssFileCommitDetails const& commit) {
		auto const flags = commit.type;
		constexpr int choice_changes = AssFile::COMMIT_ORDER | AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_META;
		constexpr int known_changes = choice_changes | AssFile::COMMIT_DIAG_TEXT | AssFile::COMMIT_DIAG_TIME |
		                              AssFile::COMMIT_STYLES | AssFile::COMMIT_SCRIPTINFO | AssFile::COMMIT_ATTACHMENT | AssFile::COMMIT_EXTRADATA;
		bool const reset = flags == AssFile::COMMIT_NEW || (flags & ~known_changes) != 0;
		if (reset) {
			body_analysis.reset();
			body_projection_dirty = true;
			QueueBodyProjectionUpdate();
		}
		if (reset || (flags & AssFile::COMMIT_STYLES))
			RefreshStyleChoices();
		if (reset || (flags & choice_changes))
			RefreshMetadataChoices();
		if (reset || (flags & (AssFile::COMMIT_DIAG_META | AssFile::COMMIT_STYLES)))
			RefreshStyleMetadata();
		if (CurrentBodyAnalysis())
			body_spelling_state.revision = this->document.Revision();
		else
			QueueBodyProjectionUpdate();
		QueueBodyCalltipUpdate();
		QueueBodyColorSwatches();
		HideBodySpellingMenu();
		body_double_click_selection.reset();
		if (shift_times_dialog && shift_times_dialog->IsOpen())
			shift_times_dialog->UpdateContext(!this->document.SelectedRows().empty(), TimingFramerate());
		CancelVideoColorPick();
		// Native edits refresh after the draft and grid agree with the commit.
		if (!native_edit_in_progress) {
			RefreshHistoryState();
			NotifyCommandChanged();
		}
	}));
	document_connections.emplace_back(document.AddFileSavedListener([this] { QueueBodySpellingUpdate(); QueueBodyColorSwatches(); }));
	document_connections.emplace_back(document.AddSelectedSetChangedListener([this] {
		QueueBodyColorSwatches();
		HideBodySpellingMenu();
		if (shift_times_dialog && shift_times_dialog->IsOpen())
			shift_times_dialog->UpdateContext(!this->document.SelectedRows().empty(), TimingFramerate());
	}));
	document_connections.emplace_back(document.AddActiveLineChangedListener([this] {
		QueueBodyProjectionUpdate();
		QueueBodyColorSwatches();
		HideBodyCalltip();
		HideBodySpellingMenu();
		body_double_click_selection.reset();
		CancelVideoColorPick();
		if (translation_assistant && translation_assistant->IsOpen())
			RefreshRows(true);
	}));
	if (config::opt) {
		option_connections.emplace_back(OPT_SUB("Tool/Spell Checker/Language", &EditorWindow::QueueBodySpellingUpdate, this));
		option_connections.emplace_back(OPT_SUB("Tool/Thesaurus/Language", &EditorWindow::HideBodySpellingMenu, this));
		option_connections.emplace_back(OPT_SUB("Path/Dictionary", &EditorWindow::QueueBodySpellingUpdate, this));
		option_connections.emplace_back(OPT_SUB("App/Call Tips", &EditorWindow::QueueBodyCalltipUpdate, this));
		for (auto const *option : {"Subtitle/Highlight/Color Swatches", "Subtitle/Highlight/Color Swatches Click to Edit"})
			option_connections.emplace_back(OPT_SUB(option, &EditorWindow::QueueBodyColorSwatches, this));
		option_connections.emplace_back(OPT_SUB("Subtitle/Highlight/Syntax", &EditorWindow::RefreshBodySyntax, this));
		option_connections.emplace_back(OPT_SUB("Colour/Subtitle/Syntax/Underline/Drawing Endpoint", &EditorWindow::RefreshBodySyntax, this));
		option_connections.emplace_back(OPT_SUB("Colour/Subtitle/Background", &EditorWindow::RefreshBodySyntax, this));
		for (std::size_t i = 0; i < BodySyntaxColorNames.size(); ++i) {
			if (i == agi::ass::SyntaxStyle::DRAWING_ENDPOINT_X || i == agi::ass::SyntaxStyle::DRAWING_ENDPOINT_Y)
				continue;
			option_connections.emplace_back(OPT_SUB(std::string("Colour/Subtitle/Syntax/") + BodySyntaxColorNames[i], &EditorWindow::RefreshBodySyntax, this));
			option_connections.emplace_back(OPT_SUB(std::string("Colour/Subtitle/Syntax/Bold/") + BodySyntaxColorNames[i], &EditorWindow::RefreshBodySyntax, this));
		}
		for (auto const *option : {"App/Show Toolbar", "App/Toolbar Icon Size"})
			option_connections.emplace_back(OPT_SUB(option, [this] { ApplyMainToolbarOptions(); }));
		for (auto const *option : {"Subtitle/Grid/Hide Overrides", "Subtitle/Grid/Hide Overrides Char"})
			option_connections.emplace_back(OPT_SUB(option, [this] { RefreshTimeModeControls(); NotifyCommandChanged(); }));
		for (auto const *option : {"Subtitle/Edit Box/Font Face", "Subtitle/Edit Box/Font Size"})
			option_connections.emplace_back(OPT_SUB(option, &EditorWindow::ApplyEditorFont, this));
		for (auto const *option : {"Subtitle/Grid/Font Face", "Subtitle/Grid/Font Size"})
			option_connections.emplace_back(OPT_SUB(option, &EditorWindow::ApplyGridFont, this));
		option_connections.emplace_back(OPT_SUB("Subtitle/Grid/Highlight Subtitles in Frame", &EditorWindow::RefreshGridFrameHighlight, this));
		for (auto const *option : GridColorKeys())
			option_connections.emplace_back(OPT_SUB(option, [this] { grid->RefreshPalette(); }));
		for (auto const *option : {"Subtitle/Character Counter/Ignore Whitespace", "Subtitle/Character Counter/Ignore Punctuation", "Subtitle/Character Counter/Show Decimal CPS"})
			option_connections.emplace_back(OPT_SUB(option, [this] { RefreshTimeModeControls(); }));
		for (auto const *option : {"Subtitle/Character Counter/CPS Warning Threshold", "Subtitle/Character Counter/CPS Error Threshold"})
			option_connections.emplace_back(OPT_SUB(option, &EditorWindow::RefreshGridFrameHighlight, this));
		for (auto const *option : {"Subtitle/Character Counter/Ignore Whitespace", "Subtitle/Character Counter/Ignore Punctuation", "Subtitle/Character Limit", "Colour/Subtitle/Syntax/Background/Error"})
			option_connections.emplace_back(OPT_SUB(option, &EditorWindow::RefreshCharacterCount, this));
		for (auto const *option : {"Subtitle/Edit Box/Command Buttons/Commands", "Subtitle/Edit Box/Command Buttons/Enabled"})
			option_connections.emplace_back(OPT_SUB(option, [this] { RefreshCommandButtons(); }));
	}
	// GacUI's previewKey also runs on key-up. Its shortcut manager is key-down
	// only, before text controls, so a physical gesture executes at most once.
	keyboard = std::make_unique<KeyboardShortcuts>(window, [this](NativeWindowKeyInfo const& info) { return OnKey(info); });
	Listen(window.GetBoundsComposition()->GetEventReceiver()->previewCharInput,
		   [this](GuiGraphicsComposition *, GuiCharEventArgs& args) {
			   // Native menus are non-activating. Their character phase must not
			   // leak into the text control that retained the owner's focus.
			   auto *popup = GetOwnedPopup(this->window);
			   if (suppress_command_char) {
				   suppress_command_char = false;
				   args.handled = true;
			   }
			   if (CommandsBlocked() || (popup && !IsFocusedComboPopup(this->window, popup)))
				   args.handled = true;
			   body_double_click_selection.reset();
			   if (!args.handled && GetActiveTextEditor() == editor)
				   args.handled = OnBodyChar(args);
		   });
	body_drag = std::make_unique<TextDrag>(*this);
}

// wx applies the edit-box font to the body and to the read-only original-text control.
void EditorWindow::ApplyEditorFont() {
	// Setting a font stops the control inheriting, so clearing the face has to fall
	// back to the controller's own default rather than to whatever was displayed last.
	auto font = editor->GetDisplayFont();
	if (auto const face = config::GetStringOptionOrDefault("Subtitle/Edit Box/Font Face", std::string{}); !face.empty())
		font.fontFamily = vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(face.data()), static_cast<vl::vint>(face.size())));
	else
		font.fontFamily = GetCurrentController()->ResourceService()->GetDefaultFont().fontFamily;
	// The option is a point size and GacUI measures fonts in 96-dpi pixels.
	auto const points = config::GetIntOptionOrDefault("Subtitle/Edit Box/Font Size", 10);
	font.size = std::max<vl::vint>(1, static_cast<vl::vint>((points * 96.0 / 72.0) + 0.5));
	editor->SetFont(font);
	original_editor->SetFont(font);
	QueueBodyColorSwatches();
}

EditorWindow::BodyAnalysis const *EditorWindow::CurrentBodyAnalysis() const {
	auto const *line = document.ActiveLine();
	if (body_projection_dirty || !body_analysis || body_analysis->source != document.ReadOnlyFile() ||
		body_analysis->line_id != (line ? line->Id : 0) || body_analysis->ass.Text() != document.ActiveText())
		return nullptr;
	return body_analysis.get();
}

void EditorWindow::QueueBodyProjectionUpdate() {
	if (!activation.IsActive() || std::exchange(body_projection_update_queued, true))
		return;
	// SetDocument raises TextChanged without recording a native undo step.
	// Normal typing can project sooner, from the UndoRedoChanged handler.
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
		body_projection_update_queued = false;
		if (!CurrentBodyAnalysis())
			RunAction([this] { RefreshBodySyntax(); });
	});
}

void EditorWindow::RefreshBodySyntax() {
	if (NativeBodyInputState::HasPendingScalar(*editor))
		return;
	if (!CurrentBodyAnalysis()) {
		if (InspectBodyInput(*editor, editor->GetText()) != BodyTextState::Ready)
			return;
		auto const *line = document.ActiveLine();
		auto const line_id = line ? line->Id : 0;
		auto const *source = document.ReadOnlyFile();
		if (!body_analysis || body_analysis->source != source || body_analysis->line_id != line_id ||
			body_analysis->ass.Text() != document.ActiveText())
			body_analysis = std::make_unique<BodyAnalysis>();
		body_projection_dirty = true;
		if (!body_analysis->ass.Read(*editor, &document.ActiveText()))
			return;
		body_analysis->source = source;
		body_analysis->line_id = line_id;
		body_projection_dirty = false;
	}
	if (!config::opt)
		return;

	auto const syntax_enabled = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
	auto const normal = OPT_GET("Colour/Subtitle/Syntax/Normal")->GetColor();
	AssSyntaxPalette palette;
	palette.fill(Color(normal.r, normal.g, normal.b));
	AssSyntaxEmphasis emphasis;
	emphasis.bold.fill(OPT_GET("Colour/Subtitle/Syntax/Bold/Normal")->GetBool());
	emphasis.highlight_brackets = syntax_enabled;
	if (syntax_enabled) {
		for (std::size_t i = 1; i < palette.size(); ++i) {
			auto const color = OPT_GET(std::string("Colour/Subtitle/Syntax/") + BodySyntaxColorNames[i])->GetColor();
			palette[i] = Color(color.r, color.g, color.b);
			emphasis.bold[i] = OPT_GET(std::string("Colour/Subtitle/Syntax/Bold/") + BodySyntaxColorNames[i])->GetBool();
		}
	}
	auto *control_template = dynamic_cast<templates::GuiDocumentViewerTemplate *>(editor->GetControlTemplateObject());
	if (!control_template)
		throw std::logic_error("ASS body requires a document viewer template");
	auto *document_element = dynamic_cast<elements::GuiDocumentElement *>(BodyDocumentComposition()->GetOwnedElement().Obj());
	if (!body_background)
		body_background = vl::Ptr<elements::GuiSolidBackgroundElement>(elements::GuiSolidBackgroundElement::Create());
	auto const background = OPT_GET("Colour/Subtitle/Background")->GetColor();
	body_background->SetColor(Color(background.r, background.g, background.b));
	control_template->SetOwnedElement(body_background);
	control_template->SetCaretColor(palette[agi::ass::SyntaxStyle::NORMAL]);
	document_element->SetCaretColor(palette[agi::ass::SyntaxStyle::NORMAL]);
	BodySpellingState spelling{
		.provider_present = static_cast<bool>(body_spellchecker),
		.enabled = !OPT_GET("Tool/Spell Checker/Language")->GetString().empty(),
		.available = body_spellchecker && body_spellchecker->IsAvailable(),
		.syntax_enabled = syntax_enabled,
		.language = OPT_GET("Tool/Spell Checker/Language")->GetString(),
		.source_text = body_analysis->ass.Text(),
		.checker = body_spellchecker.get(),
		.source = body_analysis->source,
		.revision = document.Revision(),
		.line_id = body_analysis->line_id};
	auto *checker = spelling.enabled && spelling.available && syntax_enabled && !body_spelling_update_queued
		? body_spellchecker.get() : nullptr;
	auto& ass = body_analysis->ass;
	ass.UpdateDiagnostics(checker);
	ass.Project(*editor, palette, syntax_enabled && OPT_GET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->GetBool(), emphasis);
	for (auto const& range : ass.Misspellings()) {
		auto const start = TextOffsetOf(spelling.source_text, static_cast<int>(range.start));
		auto const end = TextOffsetOf(spelling.source_text, static_cast<int>(range.start + range.length));
		spelling.misspellings.push_back({.start_byte = range.start, .length_byte = range.length, .start_utf16 = start,
			.end_utf16 = end, .start_caret = ass.CaretPosition(start), .end_caret = ass.CaretPosition(end)});
	}
	body_spelling_state = std::move(spelling);
	QueueBodyCalltipUpdate();
	QueueBodyColorSwatches();
}

void EditorWindow::QueueBodySpellingUpdate() {
	HideBodySpellingMenu();
	if (!activation.IsActive() || body_spelling_update_queued)
		return;
	body_spelling_update_queued = true;
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
		body_spelling_update_queued = false;
		if (body_analysis)
			body_analysis->ass.InvalidateDiagnostics();
		RunAction([this] { RefreshBodySyntax(); });
	});
}

bool EditorWindow::BodySpellingOwnsFocus() const {
	if (window.GetFocused())
		return true;
	auto *menu_native = body_spelling_menu ? body_spelling_menu->GetNativeWindow() : nullptr;
	if (!menu_native)
		return false;
	for (auto *candidate : GetApplication()->GetWindows()) {
		auto *native = candidate->GetNativeWindow();
		if (!native || !native->IsActivated())
			continue;
		for (auto *owner = native; owner; owner = owner->GetParent())
			if (owner == menu_native)
				return true;
	}
	return false;
}

void EditorWindow::QueueBodySpellingFocusCheck() {
	if (!activation.IsActive() || !body_spelling_menu)
		return;
	auto const interaction = body_spelling_interaction;
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this, interaction] {
		if (interaction == body_spelling_interaction && !BodySpellingOwnsFocus())
			HideBodySpellingMenu();
	});
}

void EditorWindow::HideBodySpellingMenu() {
	++body_spelling_interaction;
	body_spelling_menu_state = {};
	if (body_spelling_menu && body_spelling_menu->GetOpening() && !body_spelling_menu_closing) {
		body_spelling_menu_closing = true;
		body_spelling_menu->Hide();
	}
}

BodyThesaurusState EditorWindow::GetBodyThesaurusState() const {
	return {.provider_present = static_cast<bool>(body_thesaurus),
			.language = config::opt ? OPT_GET("Tool/Thesaurus/Language")->GetString() : std::string{},
			.state = body_thesaurus ? body_thesaurus->GetState() : Thesaurus::State::Unavailable};
}

BodySpellingMenuState EditorWindow::GetBodySpellingMenuState() const {
	auto state = body_spelling_menu_state;
	state.visible = body_spelling_menu && body_spelling_menu->GetOpening();
	return state;
}

bool EditorWindow::IsBodyWordTargetCurrent(BodySpellingMenuState const& target) const {
	return target.interaction == body_spelling_interaction && !body_spelling_menu_closing && !body_spelling_update_queued &&
		   BodySpellingOwnsFocus() && CanUseBodySemantics() &&
		   document.ReadOnlyFile() == target.source && document.Revision() == target.revision &&
		   document.ActiveLine()->Id == target.line_id && document.ActiveText() == target.source_text &&
		   SubtitleDocument::NormalizeBodyText(ToUtf8(editor->GetText())) == target.source_text &&
		   OPT_GET("Tool/Spell Checker/Language")->GetString() == target.language &&
		   OPT_GET("Tool/Thesaurus/Language")->GetString() == target.thesaurus_language &&
		   GetBodyThesaurusState().state == target.thesaurus_state;
}

void EditorWindow::ApplyBodyWordSuggestion(BodySpellingMenuState const& target, std::string const& replacement, BodySuggestionKind kind) {
	if (kind == BodySuggestionKind::Spelling && (target.language.empty() || !body_spellchecker || !body_spellchecker->IsAvailable()))
		return;
	if (kind == BodySuggestionKind::Thesaurus && (target.thesaurus_language.empty() || !body_thesaurus || body_thesaurus->GetState() != Thesaurus::State::Ready))
		return;
	auto const start = target.start_utf16;
	auto const end = start + TextOffsetOf(replacement, static_cast<int>(replacement.size()));
	SubtitleTextSelection const after{.insertion_point = end, .selection_start = start, .selection_end = end};
	auto const previous = native_edit_in_progress;
	native_edit_in_progress = true;
	auto restore_native_edit = agi::make_scope_exit([this, previous] { native_edit_in_progress = previous; });
	document.EndTextEdit();
	auto end_edit = agi::make_scope_exit([this] { document.EndTextEdit(); });
	if (kind == BodySuggestionKind::Spelling)
		document.ApplySpellCheckReplacement(target.revision, target.line_id, target.source_text, target.start_byte, target.length_byte, replacement, after);
	else {
		auto text = target.source_text;
		text.replace(target.start_byte, target.length_byte, replacement);
		document.ApplyText(text, document.TextSelection(), after);
	}
	HideBodySpellingMenu();
	ReloadBodyText();
	{
		refreshing_rows = true;
		auto reset = agi::make_scope_exit([this] { refreshing_rows = false; });
		grid->RefreshRows(false);
	}
	editor->EnsureCaretVisible();
	RefreshState(false);
}

bool EditorWindow::ShowBodySpellingMenu(TextPos caret, Point anchor, bool keyboard) {
	if (!config::opt || !CanUseBodySemantics() || body_spelling_update_queued || body_spelling_menu_closing)
		return false;
	if (body_spelling_menu && body_spelling_menu->GetOpening()) {
		HideBodySpellingMenu();
		return true;
	}
	auto const *analysis = CurrentBodyAnalysis();
	if (!analysis)
		return false;
	auto const& text = analysis->ass.Text();
	auto const position = static_cast<std::size_t>(ByteOffsetOf(text, analysis->ass.BookmarkOffset(caret)));
	auto tokens = analysis->ass.Tokens();
	agi::ass::SplitWords(text, tokens);
	std::size_t start = 0;
	std::size_t length = 0;
	for (auto const& token : tokens) {
		if (start + token.length > position) {
			if (token.type == agi::ass::DialogueTokenType::WORD)
				length = token.length;
			break;
		}
		start += token.length;
	}
	if (!length)
		return false;
	HideBodyCalltip();
	HideBodySpellingMenu();
	auto const interaction = body_spelling_interaction;
	BodySpellingMenuState target{
		.keyboard = keyboard,
		.interaction = interaction,
		.language = OPT_GET("Tool/Spell Checker/Language")->GetString(),
		.source_text = text,
		.word = text.substr(start, length),
		.start_byte = start,
		.length_byte = length,
		.start_utf16 = TextOffsetOf(text, static_cast<int>(start)),
		.end_utf16 = TextOffsetOf(text, static_cast<int>(start + length)),
		.hit_caret = caret,
		.source = document.ReadOnlyFile(),
		.revision = document.Revision(),
		.line_id = document.ActiveLine()->Id};
	auto const thesaurus = GetBodyThesaurusState();
	target.thesaurus_language = thesaurus.language;
	target.thesaurus_state = thesaurus.state;
	if (body_thesaurus) {
		target.thesaurus_languages = body_thesaurus->GetLanguageList();
		if (!target.thesaurus_language.empty() && target.thesaurus_state == Thesaurus::State::Ready)
			target.thesaurus_entries = body_thesaurus->Lookup(target.word);
	}
	bool const available = body_spellchecker && !target.language.empty() && body_spellchecker->IsAvailable();
	if (body_spellchecker) {
		target.languages = body_spellchecker->GetLanguageList();
		if (available)
			target.suggestions = body_spellchecker->GetSuggestions(target.word);
	}
	body_spelling_menu = std::make_unique<GuiToolstripMenu>(theme::ThemeName::Menu, editor);
	body_spelling_menu->SetText(Tr("Text suggestions"));
	body_spelling_menu->WindowLostFocus.AttachLambda([this, weak = activation.GetLifetime(), interaction](auto *, auto&) {
		if (!weak.expired() && interaction == body_spelling_interaction)
			QueueBodySpellingFocusCheck();
	});
	body_spelling_menu->WindowClosing.AttachLambda([this, weak = activation.GetLifetime()](auto *, auto&) {
		if (!weak.expired() && body_spelling_menu->GetOpening())
			body_spelling_menu_closing = true;
	});
	body_spelling_menu->WindowClosed.AttachLambda([this, weak = activation.GetLifetime(), interaction](auto *, auto&) {
		if (weak.expired()) return;
		body_spelling_menu_closing = false;
		agi::ui::MainAsyncIfAlive(weak, [this, interaction] {
			if (body_spelling_interaction == interaction) {
				++body_spelling_interaction;
				body_spelling_menu_state = {};
			}
			QueueBodyCalltipUpdate();
		});
	});
	auto add_item = [this, &target](GuiToolstripMenu& menu, vl::WString const& name, vl::WString const& label,
								   std::function<void(BodySpellingMenuState const&)> action = {}) {
		auto item = std::make_unique<GuiToolstripButton>(theme::ThemeName::MenuItemButton);
		// Attach before the template installs its BeforeClicked handler. That handler
		// closes the menu synchronously and can detach its native owner before Clicked.
		if (action) {
			item->BeforeClicked.AttachLambda([this, weak = activation.GetLifetime(), popup = &menu, target, action = std::move(action)](auto *, auto&) {
				if (weak.expired() || !popup->GetOpening())
					return;
				RunAction([&] {
					if (IsBodyWordTargetCurrent(target))
						action(target);
				});
			});
		}
		item->SetText(label);
		item->SetAlt(L"");
		item->SetAutoSelection(false);
		auto *result = item.get();
		menu.GetToolstripItems().Add(result);
		item.release();
		body_spelling_menu->SetNamedObject(name, vl::reflection::description::BoxValue(result));
		return result;
	};
	auto add_submenu = [this, interaction](GuiToolstripButton& item) {
		item.CreateToolstripSubMenu({});
		auto *menu = item.GetToolstripSubMenu();
		menu->WindowLostFocus.AttachLambda([this, weak = activation.GetLifetime(), interaction](auto *, auto&) {
			if (!weak.expired() && interaction == body_spelling_interaction)
				QueueBodySpellingFocusCheck();
		});
		return menu;
	};
	auto add_languages = [&](std::string const& prefix, vl::WString const& label, std::string const& option,
							 std::string const& current, std::vector<std::string> const& choices) {
		auto *languages = add_submenu(*add_item(*body_spelling_menu, ToGac(prefix + "Language"), label));
		auto add_language = [&](std::string const& code, vl::WString const& name, vl::WString const& caption) {
			auto *item = add_item(*languages, name, caption, [option, code](auto const&) { OPT_SET(option)->SetString(code); });
			item->SetSelected(code == current);
		};
		add_language({}, ToGac(prefix + "Disable"), Tr("Disable"));
		for (std::size_t i = 0; i < choices.size(); ++i)
			add_language(choices[i], ToGac(prefix + "Language" + std::to_string(i)), ToGac(choices[i]));
	};
	if (target.suggestions.empty()) {
		auto message = !body_spellchecker ? Tr("No spellchecker available.") : target.language.empty() ? Tr("Spell checking is disabled")
																		   : !available                ? Tr("The selected spellchecker dictionary is unavailable.")
																									   : Tr("No correction suggestions");
		add_item(*body_spelling_menu, L"bodySpellingStatus", message)->SetEnabled(false);
	}
	for (std::size_t i = 0; i < target.suggestions.size(); ++i) {
		add_item(*body_spelling_menu, ToGac("bodySpellingSuggestion" + std::to_string(i)), ToGac(target.suggestions[i]),
				 [this, replacement = target.suggestions[i]](BodySpellingMenuState const& selected) {
					 ApplyBodyWordSuggestion(selected, replacement, BodySuggestionKind::Spelling);
				 });
	}
	if (body_spellchecker)
		add_languages("bodySpelling", Tr("Spell checker language"), "Tool/Spell Checker/Language", target.language, target.languages);
	if (target.thesaurus_entries.empty()) {
		auto message = !body_thesaurus ? Tr("No thesaurus available.") : target.thesaurus_language.empty()                     ? Tr("Thesaurus is disabled")
																	 : target.thesaurus_state == Thesaurus::State::Loading     ? Tr("Loading thesaurus...")
																	 : target.thesaurus_state == Thesaurus::State::Unavailable ? Tr("The selected thesaurus dictionary is unavailable.")
																															   : Tr("No thesaurus suggestions");
		add_item(*body_spelling_menu, L"bodyThesaurusStatus", message)->SetEnabled(false);
	}
	else {
		auto *suggestions = add_submenu(*add_item(*body_spelling_menu, L"bodyThesaurusSuggestions", Tr("Thesaurus suggestions")));
		for (std::size_t group = 0; group < target.thesaurus_entries.size(); ++group) {
			auto const& entry = target.thesaurus_entries[group];
			auto *item = add_item(*suggestions, ToGac("bodyThesaurusGroup" + std::to_string(group)), ToGac(entry.first));
			if (entry.second.empty()) {
				item->SetEnabled(false);
				continue;
			}
			auto *candidates = add_submenu(*item);
			for (std::size_t candidate = 0; candidate < entry.second.size(); ++candidate) {
				add_item(*candidates, ToGac("bodyThesaurusSuggestion" + std::to_string(group) + "_" + std::to_string(candidate)), ToGac(entry.second[candidate]),
						 [this, replacement = entry.second[candidate]](BodySpellingMenuState const& selected) {
							 ApplyBodyWordSuggestion(selected, replacement, BodySuggestionKind::Thesaurus);
						 });
			}
		}
	}
	if (body_thesaurus)
		add_languages("bodyThesaurus", Tr("Thesaurus language"), "Tool/Thesaurus/Language", target.thesaurus_language, target.thesaurus_languages);
	body_spelling_menu_state = target;
	auto *root = body_spelling_menu->GetMainComposition();
	root->ForceCalculateSizeImmediately();
	body_spelling_menu->SetClientSize(root->GetCachedMinSize());
	body_spelling_menu->ShowPopup(editor, anchor);
	return true;
}

void EditorWindow::HideBodyCalltip() {
	body_calltip_update_requested = false;
	body_calltip_state = {};
	if (body_calltip) {
		body_calltip->SetTemporaryContentControl(nullptr);
		if (body_calltip->GetOpening() && !body_calltip_closing) {
			body_calltip_closing = true;
			body_calltip->Hide();
		}
	}
}

void EditorWindow::QueueBodyCalltipUpdate() {
	if (!activation.IsActive()) return;
	body_calltip_update_requested = true;
	if (body_calltip_closing || body_calltip_update_queued) return;
	body_calltip_update_queued = true;
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
		body_calltip_update_queued = false;
		if (!body_calltip_closing && std::exchange(body_calltip_update_requested, false))
			RefreshBodyCalltip();
	});
}

void EditorWindow::RefreshBodyCalltip() {
	if (!config::GetBoolOptionOrDefault("App/Call Tips", true) || !CanUseBodySemantics() ||
		(body_spelling_menu && body_spelling_menu->GetOpening()) ||
		!window.GetFocused() || GetActiveTextEditor() != editor || !editor->GetBoundsComposition()->GetEventuallyVisible()) {
		HideBodyCalltip();
		return;
	}
	auto const *analysis = CurrentBodyAnalysis();
	if (!analysis) {
		HideBodyCalltip();
		return;
	}
	auto const& text = analysis->ass.Text();
	auto const caret = editor->GetCaretEnd();
	auto const caret_utf16 = analysis->ass.BookmarkOffset(caret);
	auto const caret_byte = ByteOffsetOf(text, caret_utf16);
	auto const tip = agi::GetCalltip(analysis->ass.Tokens(), text, static_cast<std::size_t>(caret_byte));
	if (!tip.text) {
		HideBodyCalltip();
		return;
	}
	auto const tag_utf16 = TextOffsetOf(text, static_cast<int>(tip.tag_position));
	auto const tag_caret = BodyCaretPosition(tag_utf16);
	auto *composition = BodyDocumentComposition();
	auto const document_bounds = composition->GetGlobalBounds();
	auto anchor = editor->GetCaretBounds(tag_caret, false);
	anchor.x1 += document_bounds.x1;
	anchor.x2 += document_bounds.x1;
	anchor.y1 += document_bounds.y1;
	anchor.y2 += document_bounds.y1;
	if (anchor.Height() <= 0) {
		HideBodyCalltip();
		return;
	}
	for (auto *ancestor = composition; ancestor; ancestor = ancestor->GetParent()) {
		auto const bounds = ancestor->GetGlobalBounds();
		if (!ancestor->GetVisible() || anchor.x1 < bounds.x1 || anchor.x2 > bounds.x2 || anchor.y1 < bounds.y1 || anchor.y2 > bounds.y2) {
			HideBodyCalltip();
			return;
		}
	}
	auto const editor_bounds = editor->GetBoundsComposition()->GetGlobalBounds();
	anchor.x1 -= editor_bounds.x1;
	anchor.x2 -= editor_bounds.x1;
	anchor.y1 -= editor_bounds.y1;
	anchor.y2 -= editor_bounds.y1;
	if (!body_calltip) {
		body_calltip_content = std::make_unique<AssCalltipContent>();
		body_calltip = std::make_unique<GuiTooltip>(theme::ThemeName::Tooltip);
		body_calltip->WindowClosing.AttachLambda([this, weak = activation.GetLifetime()](GuiGraphicsComposition *, GuiRequestEventArgs&) {
			if (weak.expired()) return;
			if (!body_calltip_closing && body_calltip->GetOpening()) {
				body_calltip_update_requested = false;
				body_calltip_state = {};
				body_calltip_closing = true;
			}
		});
		body_calltip->WindowClosed.AttachLambda([this, weak = activation.GetLifetime()](GuiGraphicsComposition *, GuiEventArgs&) {
			if (weak.expired()) return;
			body_calltip_closing = false;
			body_calltip_state = {};
			if (body_calltip_update_requested) QueueBodyCalltipUpdate();
		});
	}
	std::string const display_text = tip.text;
	body_calltip_content->SetTip(display_text, tip.highlight_start, tip.highlight_end);
	body_calltip->SetTemporaryContentControl(body_calltip_content.get());
	auto *popup_root = body_calltip->GetMainComposition();
	popup_root->ForceCalculateSizeImmediately();
	body_calltip->SetClientSize(popup_root->GetCachedMinSize());
	body_calltip->ShowPopup(editor, anchor, true);
	body_calltip_state = {
		.text = display_text,
		.source_text = text,
		.highlight_start_byte = tip.highlight_start,
		.highlight_end_byte = tip.highlight_end,
		.tag_byte = tip.tag_position,
		.caret_byte = static_cast<std::size_t>(caret_byte),
		.highlight_start_utf16 = TextOffsetOf(display_text, static_cast<int>(tip.highlight_start)),
		.highlight_end_utf16 = TextOffsetOf(display_text, static_cast<int>(tip.highlight_end)),
		.tag_utf16 = tag_utf16,
		.caret_utf16 = caret_utf16,
		.line_id = document.ActiveLine()->Id,
		.tag_caret = tag_caret,
		.caret = caret,
		.anchor_bounds = anchor,
		.revision = document.Revision(),
		.source = document.ReadOnlyFile()};
}

void EditorWindow::ClearBodyColorSwatches() {
	++body_color_generation;
	++body_color_interaction;
	body_color_armed.reset();
	body_color_state = {};
	body_color_compositions.clear();
	if (auto *layer = std::exchange(body_color_layer, nullptr))
		SafeDeleteComposition(layer);
}

void EditorWindow::QueueBodyColorSwatches() {
	if (!activation.IsActive()) return;
	++body_color_interaction;
	body_color_armed.reset();
	body_color_state.layout_ready = false;
	if (std::exchange(body_color_update_queued, true)) return;
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
		auto *host = window.GetGraphicsHost();
		// Caret geometry needs the current document layout. Composition mutation
		// must then leave the rendering callback before changing the child tree.
		host->InvokeAfterRendering([this, weak = activation.GetLifetime()] {
			agi::ui::MainAsyncIfAlive(weak, [this] {
				body_color_update_queued = false;
				RunAction([this] { RefreshBodyColorSwatches(); });
			});
		});
		host->RequestRender();
	});
}

bool EditorWindow::IsBodyColorTargetCurrent(std::uint64_t generation) const {
	return generation == body_color_generation && body_color_state.layout_ready && CanUseBodySemantics() &&
		   config::GetBoolOptionOrDefault("Subtitle/Highlight/Color Swatches", true) &&
		   config::GetBoolOptionOrDefault("Subtitle/Highlight/Color Swatches Click to Edit", false) &&
		   document.ReadOnlyFile() == body_color_state.source && document.Revision() == body_color_state.revision &&
		   document.ActiveLine()->Id == body_color_state.line_id && document.ActiveText() == body_color_state.source_text &&
		   SubtitleDocument::NormalizeBodyText(ToUtf8(editor->GetText())) == body_color_state.source_text;
}

void EditorWindow::RefreshBodyColorSwatches() {
	auto const *analysis = CurrentBodyAnalysis();
	auto *native = window.GetNativeWindow();
	if (!analysis || !native || !document.ActiveLine() || loader.IsLoading() || NativeBodyInputState::HasPendingScalar(*editor) ||
		!config::GetBoolOptionOrDefault("Subtitle/Highlight/Color Swatches", true) || !editor->GetBoundsComposition()->GetEventuallyVisible()) {
		ClearBodyColorSwatches();
		return;
	}

	auto const& ass = analysis->ass;
	auto const& text = ass.Text();
	if (!body_analysis->colors)
		body_analysis->colors = subtitle_edit_ops::FindColorSpans(text, ass.Tokens());
	auto *parent = editor->GetBoundsComposition();
	// An aligned overlay fills the editor's cached client area. Verify the
	// actual allocation after layout before using it for input.
	auto const layer_bounds = parent->GetGlobalBounds();
	auto *document_composition = BodyDocumentComposition();
	auto const document_bounds = document_composition->GetGlobalBounds();
	auto const native_size = native->GetClientSize();
	auto clip = layer_bounds;
	for (auto *ancestor = document_composition; ancestor; ancestor = ancestor->GetParent()) {
		if (!ancestor->GetVisible()) {
			ClearBodyColorSwatches();
			return;
		}
		auto const bounds = ancestor->GetGlobalBounds();
		clip = Rect(std::max(clip.x1, bounds.x1), std::max(clip.y1, bounds.y1), std::min(clip.x2, bounds.x2), std::min(clip.y2, bounds.y2));
	}
	if (clip.Width() <= 0 || clip.Height() <= 0) {
		ClearBodyColorSwatches();
		return;
	}

	BodyColorState state{
		.enabled = true,
		.source_text = text,
		.revision = document.Revision(),
		.source = analysis->source,
		.line_id = analysis->line_id};
	for (auto const& span : *body_analysis->colors) {
		if (span.is_alpha || span.nested)
			continue;
		if (span.slot < 1 || span.slot > 4)
			throw std::logic_error("Invalid RGB colour slot");
		auto const [start_byte, length_byte] = subtitle_edit_ops::GetColorValueBounds(text, span);
		if (!length_byte)
			continue;
		auto const start = TextOffsetOf(text, start_byte), end = TextOffsetOf(text, start_byte + length_byte);
		auto const first = editor->GetCaretBounds(ass.CaretPosition(start), false);
		auto const last = editor->GetCaretBounds(ass.CaretPosition(end), true);
		std::vector<Rect> pieces;
		auto append_piece = [&](Rect const& begin, Rect const& finish) {
			if (begin.Height() <= 0 || finish.Height() <= 0)
				throw std::logic_error("RGB colour range has no laid-out caret geometry");
			if (begin.y1 != finish.y1 || begin.y2 != finish.y2)
				throw std::logic_error("A colour glyph crossed a visual line");
			Rect piece(std::min(begin.x1, finish.x1), begin.y1, std::max(begin.x1, finish.x1), begin.y2);
			if (!pieces.empty() && pieces.back().y1 == piece.y1 && pieces.back().y2 == piece.y2 && pieces.back().x2 == piece.x1)
				pieces.back().x2 = piece.x2;
			else
				pieces.push_back(piece);
		};
		if (first.y1 == last.y1 && first.y2 == last.y2)
			append_piece(first, last);
		else {
			// Hex digits are ASCII, but a single tag can cross soft-wrapped lines.
			for (int position = start; position < end; ++position)
				append_piece(editor->GetCaretBounds(ass.CaretPosition(position), false), editor->GetCaretBounds(ass.CaretPosition(position + 1), true));
		}
		for (auto const& piece : pieces) {
			Rect area(std::max(clip.x1, piece.x1 + document_bounds.x1),
					  std::max(clip.y1, piece.y2 + document_bounds.y1 - std::min<vl::vint>(4, piece.Height())),
					  std::min(clip.x2, piece.x2 + document_bounds.x1), std::min(clip.y2, piece.y2 + document_bounds.y1));
			if (area.Width() <= 2 || area.Height() < 3)
				continue;
			auto const native_first = native->Convert(area.LeftTop());
			auto const native_last = native->Convert(area.RightBottom());
			if (native_first.x.value < 0 || native_first.y.value < 0 || native_last.x.value > native_size.x.value || native_last.y.value > native_size.y.value)
				continue;
			state.swatches.push_back({.start_byte = start_byte, .length_byte = length_byte, .slot = span.slot,
				.target_utf16 = start, .color = span.rgb(), .bounds = area});
		}
	}

	auto const editable = config::GetBoolOptionOrDefault("Subtitle/Highlight/Color Swatches Click to Edit", false);
	bool reuse_layer = body_color_layer && body_color_layer->GetGlobalBounds() == layer_bounds &&
		state.swatches == body_color_state.swatches && editable == body_color_editable;
	for (std::size_t i = 0; reuse_layer && i < state.swatches.size(); ++i)
		reuse_layer = body_color_compositions[i]->GetGlobalBounds() == state.swatches[i].bounds;
	if (!reuse_layer && (body_color_layer || !state.swatches.empty()))
		RebuildBodyColorLayer(layer_bounds, state.swatches, editable);
	if (window.GetNativeWindow() != native || native->GetClientSize() != native_size ||
		document_composition->GetGlobalBounds() != document_bounds)
		throw std::logic_error("Colour overlays changed the native document allocation");
	state.layout_ready = true;
	body_color_state = std::move(state);
}

void EditorWindow::RebuildBodyColorLayer(Rect const& layer_bounds, std::vector<BodyColorSwatch> const& swatches, bool editable) {
	ClearBodyColorSwatches();
	if (swatches.empty())
		return;
	// This sibling of the stock template has zero minimum size. Local layout
	// uses the already-rendered editor allocation and cannot move its viewport.
	std::unique_ptr<GuiBoundsComposition, decltype(&SafeDeleteComposition)> layer(new GuiBoundsComposition, SafeDeleteComposition);
	layer->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
	layer->SetAlignmentToParent(Margin(0, 0, 0, 0));
	layer->SetTransparentToMouse(true);
	auto *parent = editor->GetBoundsComposition();
	if (!parent->AddChild(layer.get()))
		throw std::logic_error("Could not attach the body colour layer");
	auto detach = agi::make_scope_exit([&] {
		if (layer) parent->RemoveChild(layer.get());
	});
	std::vector<GuiBoundsComposition *> compositions;
	compositions.reserve(swatches.size());
	auto const generation = body_color_generation;
	for (std::size_t index = 0; index < swatches.size(); ++index) {
		auto const& swatch = swatches[index];
		auto const& area = swatch.bounds;
		auto composition = std::make_unique<GuiBoundsComposition>();
		composition->SetExpectedBounds(Rect(area.x1 - layer_bounds.x1, area.y1 - layer_bounds.y1, area.x2 - layer_bounds.x1, area.y2 - layer_bounds.y1));
		auto fill = vl::Ptr<elements::GuiSolidBackgroundElement>(elements::GuiSolidBackgroundElement::Create());
		auto const& rgb = swatch.color;
		fill->SetColor(Color(rgb.r, rgb.g, rgb.b));
		composition->SetOwnedElement(fill);
		composition->SetTransparentToMouse(!editable);
		auto *receiver = composition->GetEventReceiver();
		receiver->mouseDown.AttachLambda([this, weak = activation.GetLifetime(), generation, index](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
			if (weak.expired() || args.handled || args.button != NativeMouseButton::Left || args.ctrl || args.alt || args.shift || args.osSuper || !IsBodyColorTargetCurrent(generation)) return;
			body_color_armed = index;
			args.handled = true;
		});
		receiver->mouseMove.AttachLambda([this, weak = activation.GetLifetime(), generation, index](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
			if (!weak.expired() && generation == body_color_generation && body_color_armed == index) args.handled = true;
		});
		receiver->mouseLeave.AttachLambda([this, weak = activation.GetLifetime(), generation, index](GuiGraphicsComposition *, GuiEventArgs&) {
			if (!weak.expired() && generation == body_color_generation && body_color_armed == index) body_color_armed.reset();
		});
		receiver->mouseDoubleClick.AttachLambda([this, weak = activation.GetLifetime(), generation](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
			if (!weak.expired() && args.button == NativeMouseButton::Left && IsBodyColorTargetCurrent(generation)) args.handled = true;
		});
		receiver->mouseUp.AttachLambda([this, weak = activation.GetLifetime(), generation, index](GuiGraphicsComposition *sender, GuiMouseEventArgs& args) {
			if (weak.expired() || generation != body_color_generation || args.button != NativeMouseButton::Left || body_color_armed != index) return;
			body_color_armed.reset();
			args.handled = true;
			auto const bounds = sender->GetCachedBounds();
			if (args.ctrl || args.alt || args.shift || args.osSuper || args.x < 0 || args.y < 0 || args.x >= bounds.Width() || args.y >= bounds.Height() || !IsBodyColorTargetCurrent(generation)) return;
			// Showing a modal window must not change capture while the host is
			// still retiring this MouseUp. Recheck the immutable target afterward.
			auto const interaction = body_color_interaction;
			agi::ui::MainAsyncIfAlive(weak, [this, generation, index, interaction] {
				if (body_color_interaction != interaction || !IsBodyColorTargetCurrent(generation)) return;
				auto const& target = body_color_state.swatches.at(index);
				RunAction([&] { PickColor(static_cast<ColorSlot>(target.slot - 1), target.target_utf16); });
			});
		});
		if (!layer->AddChild(composition.get()))
			throw std::logic_error("Could not attach an RGB colour swatch");
		compositions.push_back(composition.release());
	}
	layer->ForceCalculateSizeImmediately();
	if (layer->GetGlobalBounds() != layer_bounds)
		throw std::logic_error("Colour layer allocation differs from its editor viewport");
	for (std::size_t index = 0; index < compositions.size(); ++index)
		if (compositions[index]->GetGlobalBounds() != swatches[index].bounds)
			throw std::logic_error("Colour swatch allocation differs from its live caret range");
	body_color_layer = layer.release();
	body_color_compositions = std::move(compositions);
	body_color_editable = editable;
}

BodyColorState EditorWindow::GetBodyColorState() const {
	auto state = body_color_state;
	if (state.swatches.size() != body_color_compositions.size())
		throw std::logic_error("Colour swatch state lost its owned compositions");
	for (std::size_t index = 0; index < state.swatches.size(); ++index)
		state.swatches[index].bounds = body_color_compositions[index]->GetGlobalBounds();
	return state;
}

BodyCalltipState EditorWindow::GetBodyCalltipState() const {
	auto state = body_calltip_state;
	state.enabled = config::GetBoolOptionOrDefault("App/Call Tips", true);
	state.visible = body_calltip && body_calltip->GetOpening();
	state.focused = window.GetFocused() && GetActiveTextEditor() == editor;
	return state;
}

GuiControl *EditorWindow::GetBodyCalltipContent() const { return body_calltip_content.get(); }

GuiGraphicsComposition *EditorWindow::BodyDocumentComposition() const {
	GuiGraphicsComposition *document_composition = nullptr;
	auto find_document = [&](auto const& self, GuiGraphicsComposition *composition) -> void {
		if (dynamic_cast<elements::GuiDocumentElement *>(composition->GetOwnedElement().Obj())) {
			if (document_composition)
				throw std::logic_error("ASS body contains multiple document elements");
			document_composition = composition;
		}
		for (auto *child : composition->Children())
			self(self, child);
	};
	find_document(find_document, editor->GetBoundsComposition());
	if (!document_composition)
		throw std::logic_error("ASS body has no document element");
	return document_composition;
}

bool EditorWindow::CanUseBodySemantics() const {
	return !CommandsBlocked() && !updating_editor && !loader.IsLoading() && document.ActiveLine() &&
		   editor->GetVisuallyEnabled() && editor->GetEditMode() != GuiDocumentEditMode::ViewOnly &&
		   (CurrentBodyAnalysis() ? !NativeBodyInputState::HasPendingScalar(*editor)
								  : InspectBodyInput(*editor, editor->GetText()) == BodyTextState::Ready);
}

bool EditorWindow::OnBodyKey(NativeWindowKeyInfo const& info) {
	// Body navigation must precede the host's Alt-menu routing, just as Home/End
	// precede ordinary document navigation. Other input owners keep their keys.
	if (info.alt && !info.ctrl && !info.shift && !info.osSuper && (info.code == VKEY::KEY_LEFT || info.code == VKEY::KEY_RIGHT))
		return ExecuteShortcutCommand(info.code == VKEY::KEY_LEFT ? "gacui/edit/block/left" : "gacui/edit/block/right", info, window);
	if (info.ctrl || info.alt || info.osSuper)
		return false;
	if ((info.code == VKEY::KEY_APPS && !info.shift) || (info.code == VKEY::KEY_F10 && info.shift)) {
		if (!CanUseBodySemantics()) return false;
		auto const caret = editor->GetCaretEnd();
		auto const bounds = editor->GetCaretBounds(caret, false);
		auto const offset = BodyDocumentComposition()->GetGlobalBounds().LeftTop() - editor->GetBoundsComposition()->GetGlobalBounds().LeftTop();
		bool shown = false;
		RunAction([&] { shown = ShowBodySpellingMenu(caret, Point(bounds.x1 + offset.x, bounds.y2 + offset.y), true); });
		return shown;
	}
	if (info.code == VKEY::KEY_BACK && !info.shift)
		return ApplyBodyAutoClose(subtitle_edit_ops::AutoCloseKey::Backspace);
	if ((info.code != VKEY::KEY_HOME && info.code != VKEY::KEY_END) || !CanUseBodySemantics())
		return false;

	auto const& text = document.ActiveText();
	auto const selection = CaptureTextSelection();
	auto const position = ByteOffsetOf(text, selection.insertion_point);
	auto const tokens = agi::ass::TokenizeDialogueBody(text);
	auto const target = TextOffsetOf(text, info.code == VKEY::KEY_HOME
											   ? subtitle_edit_ops::GetPreviousBlockStart(tokens, position)
											   : subtitle_edit_ops::GetNextBlockEnd(tokens, position));
	auto const anchor = info.shift ? (selection.insertion_point == selection.selection_start ? selection.selection_end : selection.selection_start) : target;
	editor->SetCaret(BodyCaretPosition(anchor), BodyCaretPosition(target));
	editor->EnsureCaretVisible();
	return true;
}

bool EditorWindow::OnBodyChar(GuiCharEventArgs const& args) {
	if (args.ctrl || args.alt || args.osSuper)
		return false;
	switch (args.code) {
		case L'{': return ApplyBodyAutoClose(subtitle_edit_ops::AutoCloseKey::OpenBrace);
		case L'}': return ApplyBodyAutoClose(subtitle_edit_ops::AutoCloseKey::CloseBrace);
		case L'(': return ApplyBodyAutoClose(subtitle_edit_ops::AutoCloseKey::OpenParen);
		case L')': return ApplyBodyAutoClose(subtitle_edit_ops::AutoCloseKey::CloseParen);
		default: return false;
	}
}

bool EditorWindow::ApplyBodyAutoClose(subtitle_edit_ops::AutoCloseKey key) {
	if (!CanUseBodySemantics() || editor->GetEditMode() != GuiDocumentEditMode::Editable)
		return false;
	auto const text = document.ActiveText();
	auto const before = CaptureTextSelection();
	auto const edit = subtitle_edit_ops::BuildAutoCloseEdit(text, ByteOffsetOf(text, before.selection_start), ByteOffsetOf(text, before.selection_end), key);
	if (!edit.handled)
		return false;

	auto const next = subtitle_edit_ops::ReplaceRangeWithText(text, edit.replace_start, edit.replace_end, edit.replacement);
	auto const caret = TextOffsetOf(next, edit.caret);
	SubtitleTextSelection const after{.insertion_point = caret, .selection_start = caret, .selection_end = caret};
	RunAction([&] {
		if (next == text) {
			RestoreTextSelection(after);
			editor->EnsureCaretVisible();
			return;
		}
		auto const previous = native_edit_in_progress;
		native_edit_in_progress = true;
		auto restore_native_edit = agi::make_scope_exit([this, previous] { native_edit_in_progress = previous; });
		document.EndTextEdit();
		auto end_edit = agi::make_scope_exit([this] { document.EndTextEdit(); });
		document.UpdateText(next, before, after);
		ReloadBodyText();
		{
			refreshing_rows = true;
			auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
			grid->RefreshRows(false);
		}
		editor->EnsureCaretVisible();
		SetActivity({});
		RefreshState();
	});
	return true;
}

void EditorWindow::MoveBodyBlock(subtitle_edit_ops::BlockMoveDirection direction) {
	if (!CanUseBodySemantics() || editor->GetEditMode() != GuiDocumentEditMode::Editable)
		return;
	auto const text = document.ActiveText();
	auto const before = CaptureTextSelection();
	auto const tokens = agi::ass::TokenizeDialogueBody(text);
	auto const caret = ByteOffsetOf(text, before.insertion_point);
	auto const anchor = ByteOffsetOf(text, before.insertion_point == before.selection_start ? before.selection_end : before.selection_start);
	auto const edit = subtitle_edit_ops::MoveBlockAtPosition(text, tokens, caret, direction);
	if (!edit.handled)
		return;

	auto const in_block = [&](int position) { return position >= edit.block_start && position <= edit.block_end; };
	auto const next = subtitle_edit_ops::ReplaceRangeWithText(text, edit.replace_start, edit.replace_end, edit.replacement);
	auto const next_caret = in_block(caret) ? caret + edit.delta : caret;
	auto const next_anchor = in_block(anchor) && in_block(caret) ? anchor + edit.delta : next_caret;
	SubtitleTextSelection const after{
		.insertion_point = TextOffsetOf(next, next_caret),
		.selection_start = TextOffsetOf(next, std::min(next_anchor, next_caret)),
		.selection_end = TextOffsetOf(next, std::max(next_anchor, next_caret))};
	if (next == text) {
		RestoreTextSelection(after);
		FocusBody();
		editor->EnsureCaretVisible();
		return;
	}

	auto const previous = native_edit_in_progress;
	native_edit_in_progress = true;
	auto restore_native_edit = agi::make_scope_exit([this, previous] { native_edit_in_progress = previous; });
	document.EndTextEdit();
	auto end_edit = agi::make_scope_exit([this] { document.EndTextEdit(); });
	document.UpdateText(next, before, after);
	ReloadBodyText();
	{
		refreshing_rows = true;
		auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
		grid->RefreshRows(false);
	}
	FocusBody();
	editor->EnsureCaretVisible();
	SetActivity({});
	RefreshState(false);
}

void EditorWindow::OnBodyMouseDown(GuiGraphicsComposition *sender, GuiMouseEventArgs& args) {
	if (body_spelling_menu && body_spelling_menu->GetOpening())
		HideBodySpellingMenu();
	bool inside_body = false;
	for (auto *composition = args.compositionSource; composition; composition = composition->GetParent())
		if (composition == editor->GetBoundsComposition()) {
			inside_body = true;
			break;
		}
	if (inside_body && args.button == NativeMouseButton::Right && !args.ctrl && !args.alt && !args.shift && !args.osSuper && CanUseBodySemantics()) {
		auto const sender_bounds = sender->GetGlobalBounds();
		auto const point = Point(args.x + sender_bounds.x1, args.y + sender_bounds.y1);
		auto const bounds = BodyDocumentComposition()->GetGlobalBounds();
		if (bounds.Contains(point)) {
			auto const caret = editor->CalculateCaretFromPoint(Point(point.x - bounds.x1, point.y - bounds.y1));
			auto const editor_bounds = editor->GetBoundsComposition()->GetGlobalBounds();
			RunAction([&] { args.handled = ShowBodySpellingMenu(caret, Point(point.x - editor_bounds.x1, point.y - editor_bounds.y1), false); });
		}
	}
	if (!body_double_click_selection)
		return;
	if (!inside_body || args.button != NativeMouseButton::Left || args.ctrl || args.alt || args.shift || args.osSuper || !CanUseBodySemantics()) {
		body_double_click_selection.reset();
		return;
	}
	auto const& text = document.ActiveText();
	auto const& repeat = *body_double_click_selection;
	auto const mouse_bounds = sender->GetGlobalBounds();
	auto const document_bounds = BodyDocumentComposition()->GetGlobalBounds();
	auto const caret = editor->CalculateCaretFromPoint(Point(args.x + mouse_bounds.x1 - document_bounds.x1, args.y + mouse_bounds.y1 - document_bounds.y1));
	auto const position = ByteOffsetOf(text, BodyBookmarkOffset(caret));
	if (repeat.line_id != document.ActiveLine()->Id || repeat.text != text ||
		position < repeat.name_bounds.first || position >= repeat.name_bounds.first + repeat.name_bounds.second)
		body_double_click_selection.reset();
}

bool EditorWindow::OnBodyDoubleClick(GuiGraphicsComposition *sender, GuiMouseEventArgs const& args) {
	auto repeat = std::move(body_double_click_selection);
	body_double_click_selection.reset();
	if (args.button != NativeMouseButton::Left || args.ctrl || args.alt || args.shift || args.osSuper || !CanUseBodySemantics())
		return false;
	auto const& text = document.ActiveText();
	auto const mouse_bounds = sender->GetGlobalBounds();
	auto const document_bounds = BodyDocumentComposition()->GetGlobalBounds();
	auto const caret = editor->CalculateCaretFromPoint(Point(args.x + mouse_bounds.x1 - document_bounds.x1, args.y + mouse_bounds.y1 - document_bounds.y1));
	auto const position = ByteOffsetOf(text, BodyBookmarkOffset(caret));
	auto tokens = agi::ass::TokenizeDialogueBody(text);
	auto bounds = subtitle_edit_ops::GetBoundsOfEscapeAtPosition(tokens, position);
	std::pair<int, int> repeat_bounds{-1, 0};
	if (bounds.second == 0) {
		auto const previous_bounds = repeat && repeat->line_id == document.ActiveLine()->Id && repeat->text == text ? repeat->name_bounds : std::pair{-1, 0};
		auto const plan = subtitle_edit_ops::PlanTagDoubleClick(text, tokens, position, previous_bounds);
		bounds = plan.selection;
		repeat_bounds = plan.repeat_tag_name_bounds;
	}
	if (bounds.second == 0) {
		agi::ass::SplitWords(text, tokens);
		int begin = 0;
		for (auto const& token : tokens) {
			auto const end = begin + static_cast<int>(token.length);
			if (position < end) {
				if (token.type == agi::ass::DialogueTokenType::WORD)
					bounds = {begin, static_cast<int>(token.length)};
				break;
			}
			begin = end;
		}
	}
	if (bounds.second == 0)
		return false;
	auto const begin = TextOffsetOf(text, bounds.first);
	auto const end = TextOffsetOf(text, bounds.first + bounds.second);
	RestoreTextSelection({.insertion_point = end, .selection_start = begin, .selection_end = end});
	editor->EnsureCaretVisible();
	if (repeat_bounds.second != 0)
		body_double_click_selection = BodyDoubleClickSelection{.line_id = document.ActiveLine()->Id, .text = text, .name_bounds = repeat_bounds};
	return true;
}

void EditorWindow::ApplyGridFont() {
	auto font = grid->GetDisplayFont();
	auto face = config::GetStringOptionOrDefault("Subtitle/Grid/Font Face", std::string{});
	if (face.empty())
		face = "Tahoma";
	font.fontFamily = vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(face.data()), static_cast<vl::vint>(face.size())));
	auto points = config::opt ? config::opt->Get("Subtitle/Grid/Font Size")->GetInt() : std::int64_t{8};
	if (points < 1 || points > 10000)
		points = 8;
	font.size = static_cast<vl::vint>((points * 4 + 1) / 3);
	font.bold = false;
	grid->ApplyDisplayFont(font);
}

void EditorWindow::BuildMetadataControls(EditorMounts const& mounts) {
	if (mounts.panel.body) {
		comment_check = mounts.panel.comment;
		style_items = mounts.panel.style_items;
		style_combo = mounts.panel.style;
		style_edit = mounts.panel.style_edit;
		if (style_edit)
			Listen(style_edit->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { RunAction([this] { OpenStyleEditor(BuildGacFontFamilySelectionModel()); }); });
		actor_combo = mounts.panel.actor_combo;
		actor_items = mounts.panel.actor_items;
		actor_editor = mounts.panel.actor;
		effect_combo = mounts.panel.effect_combo;
		effect_items = mounts.panel.effect_items;
		effect_editor = mounts.panel.effect;
		char_count_label = mounts.panel.char_count;
		layer_spinner = mounts.panel.layer;
		duration_editor = mounts.panel.duration;
		margin_spinners = mounts.panel.margins;
	}
	else {
		auto make_text_field = [this](int x, int width, int y) {
			auto *control = new GuiSinglelineTextBox(theme::ThemeName::SinglelineTextBox);
			control->SetAcceptTabInput(false);
			control->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, y), Size(width, 24)));
			control->GetBoundsComposition()->SetPreferredMinSize(Size(width, 24));
			this->container.AddChild(control);
			return control;
		};

		comment_check = new GuiSelectableButton(theme::ThemeName::CheckBox);
		comment_check->SetText(Tr("Comment"));
		comment_check->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 84), Size(112, 24)));
		this->container.AddChild(comment_check);

		style_items = new GuiTextList(theme::ThemeName::TextList);
		style_combo = new GuiComboBoxListControl(theme::ThemeName::ComboBox, style_items);
		style_combo->GetBoundsComposition()->SetExpectedBounds(Rect(Point(130, 84), Size(150, 24)));
		this->container.AddChild(style_combo);

		auto make_choice_field = [this](int x, GuiComboBoxListControl *& combo, GuiTextList *& items, GuiSinglelineTextBox *& text) {
			items = new GuiTextList(theme::ThemeName::TextList);
			combo = new GuiComboBoxListControl(theme::ThemeName::ComboBox, items);
			combo->SetIgnoreChildControlMouseEvents(true);
			combo->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 84), Size(150, 24)));
			combo->GetBoundsComposition()->SetPreferredMinSize(Size(150, 24));
			this->container.AddChild(combo);
			text = new GuiSinglelineTextBox(theme::ThemeName::SinglelineTextBox);
			text->SetAcceptTabInput(false);
			text->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
			combo->AddChild(text);
		};
		make_choice_field(286, actor_combo, actor_items, actor_editor);
		make_choice_field(442, effect_combo, effect_items, effect_editor);

		char_count_label = new GuiLabel(theme::ThemeName::Label);
		char_count_label->GetBoundsComposition()->SetExpectedBounds(Rect(Point(600, 84), Size(60, 24)));
		this->container.AddChild(char_count_label);

		auto make_spinner = [this](int x, int width) {
			auto *control = new generated::NumericSpinner;
			control->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 116), Size(width, 26)));
			control->GetBoundsComposition()->SetPreferredMinSize(Size(width, 26));
			this->container.AddChild(control);
			return control;
		};
		layer_spinner = make_spinner(12, 116);
		duration_editor = make_text_field(338, 96, 116);
		margin_spinners[0] = make_spinner(440, 86);
		margin_spinners[1] = make_spinner(532, 86);
		margin_spinners[2] = make_spinner(624, 86);
	}
	layer_editor = layer_spinner->GetTextEditor();
	for (std::size_t index = 0; index < margin_editors.size(); ++index)
		margin_editors[index] = margin_spinners[index]->GetTextEditor();

	char_count_background = vl::Ptr<elements::GuiSolidBackgroundElement>(elements::GuiSolidBackgroundElement::Create());
	char_count_label->GetBoundsComposition()->SetOwnedElement(char_count_background);

	// wx keeps the style toggles in a button bar beside the middle-left row. The
	// pane has no width for a bar beside two numeric rows, so they take a row of
	// their own below them, in the same order and with the same help texts.
	struct StyleButtonSpec {
		EditorAction action;
		NativeBitmapFrames icon;
		vl::WString help;
		// The colour buttons answer a second press with a video sample, and wx says
		// so in their tooltip.
		bool video_pick = false;
	};
	int style_x = 12;
	std::size_t style_index = 0;
	for (auto const& spec : std::array{
			 StyleButtonSpec{.action = EditorAction::Bold, .icon = AEGISUB_NATIVE_BITMAP(button_bold), .help = Tr("Toggle bold (\\b) for the current selection or at the current cursor position")},
			 StyleButtonSpec{.action = EditorAction::Italic, .icon = AEGISUB_NATIVE_BITMAP(button_italics), .help = Tr("Toggle italics (\\i) for the current selection or at the current cursor position")},
			 StyleButtonSpec{.action = EditorAction::Underline, .icon = AEGISUB_NATIVE_BITMAP(button_underline), .help = Tr("Toggle underline (\\u) for the current selection or at the current cursor position")},
			 StyleButtonSpec{.action = EditorAction::Strikeout, .icon = AEGISUB_NATIVE_BITMAP(button_strikeout), .help = Tr("Toggle strikeout (\\s) for the current selection or at the current cursor position")},
			 StyleButtonSpec{.action = EditorAction::Font, .icon = AEGISUB_NATIVE_BITMAP(button_fontname), .help = Tr("Select a font face and size")},
			 StyleButtonSpec{.action = EditorAction::ColorPrimary, .icon = AEGISUB_NATIVE_BITMAP(button_color_one), .help = Tr("Set the primary fill color (\\c) at the cursor position"), .video_pick = true},
			 StyleButtonSpec{.action = EditorAction::ColorSecondary, .icon = AEGISUB_NATIVE_BITMAP(button_color_two), .help = Tr("Set the secondary (karaoke) fill color (\\2c) at the cursor position"), .video_pick = true},
			 StyleButtonSpec{.action = EditorAction::ColorOutline, .icon = AEGISUB_NATIVE_BITMAP(button_color_three), .help = Tr("Set the outline color (\\3c) at the cursor position"), .video_pick = true},
			 StyleButtonSpec{.action = EditorAction::ColorShadow, .icon = AEGISUB_NATIVE_BITMAP(button_color_four), .help = Tr("Set the shadow color (\\4c) at the cursor position"), .video_pick = true},
			 StyleButtonSpec{.action = EditorAction::NextLine, .icon = AEGISUB_NATIVE_BITMAP(button_audio_commit), .help = Tr("Move to the next subtitle line, creating a new one if needed")}}) {
		auto *button = mounts.buttons.at(static_cast<std::size_t>(spec.action));
		if (mounts.panel.body) {
			SetBitmapImage(*mounts.panel.button_images[style_index], spec.icon, 24);
			InstallTooltip(button, button->GetTooltipControl());
		}
		else {
			button = new GuiButton(theme::ThemeName::Button);
			auto *help = new GuiLabel(theme::ThemeName::Label);
			auto text = vl::WString(spec.help);
			if (spec.video_pick)
				text += Tr("\nDouble-click to pick this color straight from the video.");
			help->SetText(text);
			InstallTooltip(button, help);
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(style_x, 148), Size(28, 28)));
			button->GetBoundsComposition()->SetPreferredMinSize(Size(28, 28));
			SetControlBitmap(*button, spec.icon, 2);
			this->container.AddChild(button);
			style_x += 38;
		}
		buttons.at(static_cast<std::size_t>(spec.action)) = button;
		++style_index;
	}

	// wx ends the same bar with the three time display modes. GacUI's radio group
	// controller is a separate object the framework expects to outlive the control,
	// so the buttons do not toggle themselves and only the mode setter moves the
	// selection; that also keeps a click on the selected radio from clearing it.
	int mode_x = 392;
	for (auto const& spec : std::array{
			 std::pair{SubtitleTimeDisplayMode::Ass, std::pair{Tr("ASS"), Tr("Display ASS storage timestamps (h:mm:ss.cs)")}},
			 std::pair{SubtitleTimeDisplayMode::Exact, std::pair{Tr("Exact"), Tr("Display exact timestamps (h:mm:ss.mmm)")}},
			 std::pair{SubtitleTimeDisplayMode::Frame, std::pair{Tr("Frame"), Tr("Time by frame number")}}}) {
		auto *button = mounts.panel.modes[static_cast<std::size_t>(spec.first)];
		auto const width = spec.first == SubtitleTimeDisplayMode::Ass ? 52 : 58;
		if (!button) {
			button = new GuiSelectableButton(theme::ThemeName::RadioButton);
			button->SetText(spec.second.first);
			button->SetAutoSelection(false);
			auto *help = new GuiLabel(theme::ThemeName::Label);
			help->SetText(spec.second.second);
			InstallTooltip(button, help);
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(mode_x, 150), Size(width, 24)));
			button->GetBoundsComposition()->SetPreferredMinSize(Size(width, 24));
			this->container.AddChild(button);
		}
		if (mounts.panel.body)
			InstallTooltip(button, button->GetTooltipControl());
		mode_buttons[static_cast<std::size_t>(spec.first)] = button;
		Listen(button->Clicked, [this, mode = spec.first](GuiGraphicsComposition *, GuiEventArgs&) {
			RunAction([this, mode] { ApplyTimeDisplayMode(mode); });
		});
		mode_x += width + 6;
	}

	// wx closes the bar with the switch that reveals the original text and the four
	// commands built on it.
	show_original_check = mounts.panel.show_original;
	if (!show_original_check) {
		show_original_check = new GuiSelectableButton(theme::ThemeName::CheckBox);
		show_original_check->SetText(Tr("Show Original"));
		auto *show_help = new GuiLabel(theme::ThemeName::Label);
		show_help->SetText(Tr("Show the contents of the subtitle line when it was first selected above the edit box. This is sometimes useful when editing subtitles or translating subtitles into another language."));
		InstallTooltip(show_original_check, show_help);
		show_original_check->GetBoundsComposition()->SetExpectedBounds(Rect(Point(mode_x, 150), Size(124, 24)));
		show_original_check->GetBoundsComposition()->SetPreferredMinSize(Size(124, 24));
		this->container.AddChild(show_original_check);
	}

	if (mounts.panel.body)
		InstallTooltip(show_original_check, show_original_check->GetTooltipControl());

	for (auto const& [combo, text, items] : std::array{std::tuple{actor_combo, actor_editor, actor_items}, std::tuple{effect_combo, effect_editor, effect_items}}) {
		Listen(combo->TextChanged, [this, combo, text](auto *, auto&) {
			if (!updating_metadata)
				text->SetText(combo->GetText());
		});
		Listen(combo->AfterSubMenuOpening, [text, items](auto *, auto&) {
			items->ClearSelection();
			for (vl::vint index = 0; index < items->GetItems().Count(); ++index)
				if (items->GetItems().Get(index)->GetText() == text->GetText()) {
					items->SetSelected(index, true);
					items->EnsureItemVisible(index);
					break;
				}
		});
		Listen(items->ItemLeftButtonDown, [this, combo, text, items](auto *, auto& args) {
			if (updating_metadata)
				return;
			text->SetText(items->GetItems().Get(args.itemIndex)->GetText());
			combo->SetSubMenuOpening(false);
			text->SetFocused();
		});
		Listen(text->TextChanged, [this, combo, text](auto *, auto&) {
			if (updating_metadata)
				return;
			updating_metadata = true;
			auto reset = agi::make_scope_exit([this] { updating_metadata = false; });
			combo->SetText(text->GetText());
		});
	}

	Listen(comment_check->SelectedChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (updating_metadata)
			return;
		CommitMetadataField(SubtitleMetadataEdit{.comment = comment_check->GetSelected()});
	});
	Listen(style_combo->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (updating_metadata)
			return;
		auto const index = static_cast<std::size_t>(style_combo->GetSelectedIndex());
		if (index < style_names.size())
			CommitMetadataField(SubtitleMetadataEdit{.style = style_names[index]});
	});
	auto commit_text = [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.code != VKEY::KEY_RETURN || args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		args.handled = true;
		RunAction([this] {
			auto const line = document.ActiveLine();
			if (!line) {
				return;
			}
			SubtitleMetadataEdit edit;
			if (auto layer = ParseMetadataInteger(layer_editor->GetText(), 0, 0x7fffffff))
				edit.layer = *layer;
			std::array<int, 3> margins = line->Margin;
			bool margins_set = false;
			for (std::size_t index = 0; index < margin_editors.size(); ++index)
				if (auto margin = ParseMetadataInteger(margin_editors[index]->GetText(), -10000, 10000)) {
					margins[index] = *margin;
					margins_set = margins[index] != line->Margin[index] || margins_set;
				}
			if (margins_set)
				edit.margins = margins;
			// Free-text fields always carry their visible value; an unchanged
			// value is filtered by ApplyMetadata and does not create history.
			edit.actor = ToUtf8(actor_editor->GetText());
			edit.effect = ToUtf8(effect_editor->GetText());
			CommitMetadataField(edit);
		});
	};
	for (auto *control : {actor_editor, effect_editor, layer_editor, margin_editors[0], margin_editors[1], margin_editors[2]}) {
		Listen(control->GetFocusableComposition()->GetEventReceiver()->keyDown, commit_text);
		Listen(control->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			if (!updating_metadata)
				NotifyCommandChanged();
		});
	}

	auto configure_numeric_field = [this](generated::NumericSpinner *spinner, int minimum, int maximum, std::function<int()> step,
										  std::function<int()> committed, std::function<void(int, MetadataRefresh)> write) {
		ConfigureNumericSpinner(*spinner);
		spinner->SetMinimum(minimum);
		spinner->SetMaximum(maximum);
		spinner->SetNormalizeStep([minimum, maximum](double, double, double candidate) {
			return std::clamp(candidate, static_cast<double>(minimum), static_cast<double>(maximum));
		});
		auto *control = spinner->GetTextEditor();
		spinner->SetHostStepRequest(vl::Ptr(new generated::NumericSpinnerStepRequest([this, weak = activation.GetLifetime(), spinner, control, minimum, maximum, step = std::move(step), committed = std::move(committed), write](bool increase) {
			if (weak.expired() || updating_metadata || loader.IsLoading() || CommandsBlocked() || !document.ActiveLine())
				return;
			int const from = ParseMetadataInteger(control->GetText(), minimum, maximum).value_or(committed());
			spinner->SetStepValue(step());
			write(static_cast<int>(spinner->CalculateStep(from, increase)), MetadataRefresh::AllFields);
		})));
		disconnect.emplace_back([spinner] { spinner->SetHostStepRequest({}); });
		Listen(control->TextChanged, [this, control, minimum, maximum, write = std::move(write)](GuiGraphicsComposition *, GuiEventArgs&) {
			if (updating_metadata || loader.IsLoading() || CommandsBlocked() || !document.ActiveLine())
				return;
			if (auto value = ParseMetadataInteger(control->GetText(), minimum, maximum))
				write(*value, MetadataRefresh::PreserveDrafts);
		});
	};
	configure_numeric_field(layer_spinner, 0, 0x7fffffff, [] { return 1; }, [this] {
				   auto const *line = document.ActiveLine();
				   return line->Layer; }, [this](int value, MetadataRefresh refresh) { CommitMetadataField(SubtitleMetadataEdit{.layer = value}, refresh); });
	for (std::size_t index = 0; index < margin_editors.size(); ++index)
		configure_numeric_field(margin_spinners[index], -10000, 10000, [] { return std::clamp(config::GetIntOptionOrDefault("Subtitle/Edit Box/Margin Spin Step", 1), 1, 10000); }, [this, index] {
					   auto const *line = document.ActiveLine();
					   return line->Margin[index]; }, [this, index](int value, MetadataRefresh refresh) {
					   auto const *line = document.ActiveLine();
					   auto margins = line->Margin;
					   margins[index] = value;
					   CommitMetadataField(SubtitleMetadataEdit{.margins = margins}, refresh); });
}

void EditorWindow::BuildOriginalControls(EditorMounts const& mounts) {
	if (mounts.panel.body) {
		original_editor = mounts.panel.original;
		original_row = mounts.panel.original_row;
	}
	else {
		// wx keeps the original text in a second, read-only editor and the four commands
		// that act on it in a row under that. Both start hidden and appear together.
		original_editor = new GuiMultilineTextBox(theme::ThemeName::MultilineTextBox);
		// Selectable, not ViewOnly: the original is there to be read and copied.
		original_editor->SetEditMode(GuiDocumentEditMode::Selectable);
		original_editor->SetAcceptTabInput(false);
		original_editor->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 74));
		original_editor->GetBoundsComposition()->SetPreferredMinSize(Size(0, 100));
		this->container.AddChild(original_editor);

		original_row = new GuiFlowComposition;
		original_row->SetAlignmentToParent(Margin(12, -1, 12, 40));
		original_row->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
		original_row->SetRowPadding(6);
		original_row->SetColumnPadding(6);
		this->container.GetContainerComposition()->AddChild(original_row);
	}

	struct OriginalSpec {
		EditorAction action;
		vl::WString text;
		char const *command;
		vl::WString help;
	};
	for (auto const& spec : std::array{
			 OriginalSpec{.action = EditorAction::Revert, .text = Tr("Revert"), .command = "edit/revert", .help = Tr("Revert the active line to its initial state (shown in the upper editor)")},
			 OriginalSpec{.action = EditorAction::Clear, .text = Tr("Clear"), .command = "edit/clear", .help = Tr("Clear the current line's text")},
			 OriginalSpec{.action = EditorAction::ClearText, .text = Tr("Clear Text"), .command = "edit/clear/text", .help = Tr("Clear the current line's text, leaving override tags")},
			 OriginalSpec{.action = EditorAction::InsertOriginal, .text = Tr("Insert Original"), .command = "edit/insert_original", .help = Tr("Insert the original line text at the cursor")}}) {
		auto *button = mounts.buttons.at(static_cast<std::size_t>(spec.action));
		if (!button) {
			button = new GuiButton(theme::ThemeName::Button);
			button->SetText(spec.text);
			auto *help = new GuiLabel(theme::ThemeName::Label);
			help->SetText(spec.help);
			InstallTooltip(button, help);
			button->GetBoundsComposition()->SetPreferredMinSize(Size(0, 28));
			this->container.AddChild(button);
			auto *item = new GuiFlowItemComposition;
			item->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
			original_row->AddChild(item);
			MoveEditorControl(button, item);
		}
		if (mounts.panel.body)
			InstallTooltip(button, button->GetTooltipControl());
		buttons.at(static_cast<std::size_t>(spec.action)) = button;
		BindCommand(spec.command, button, [this, action = spec.action] { ApplyOriginalTextEdit(action); }, true);
	}

	// The row starts hidden; the ctor applies that once the grid exists to refresh.
	Listen(show_original_check->SelectedChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		RunAction([this] {
			bool const show = show_original_check->GetSelected();
			// The switch is a preference in wx, not just a view state.
			config::SetBoolOptionOrDefault("Subtitle/Show Original", show);
			SetShowOriginal(show);
		});
	});
}

void EditorWindow::SetShowOriginal(bool show) {
	show_original = show;
	// Hidden controls must also leave the tab chain, or Tab from the body lands on a
	// widget the user cannot see.
	original_editor->SetEnabled(show);
	original_editor->SetVisible(show);
	original_row->SetVisible(show);
	UpdateEditorHeightRequest();
	if (edit_table) {
		// Hiding the controls is not enough: an invisible child still contributes its
		// preferred minimum to the table's minimum, which left the body editor pinned
		// at its own floor for the rest of the session. A hidden row is pinned to zero
		// instead, and only the shown state asks for space.
		edit_table->SetRowOption(3, show ? GuiCellOption::PercentageOption(1) : GuiCellOption::AbsoluteOption(0));
		edit_table->SetRowOption(4, show ? GuiCellOption::MinSizeOption() : GuiCellOption::AbsoluteOption(0));
	}
	else
		editor->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, show ? 180 : 40));
	RefreshState();
}

void EditorWindow::ApplyOriginalTextEdit(EditorAction action) {
	if (loader.IsLoading() || !document.ActiveLine())
		return;
	RunAction([this, action] {
		// The commands address the caret the control actually shows, not whatever
		// the document last recorded.
		document.SetTextSelection(CaptureTextSelection());
		auto const *line = document.ActiveLine();
		std::string text;
		switch (action) {
			case EditorAction::Revert: text = initial_text; break;
			case EditorAction::Clear: break;
			case EditorAction::ClearText: text = subtitle_edit_ops::BuildTagOnlyText(*line); break;
			default: break;
		}
		bool const changed = action == EditorAction::InsertOriginal ? document.ReplaceSelectionWithText(initial_text)
																	: document.ApplyText(text);
		if (!changed)
			return;
		SetActivity(Tr("Dialogue text updated from its original."));
		RefreshRows(false);
		FocusBody();
	});
}

std::optional<int> EditorWindow::ParseMetadataInteger(vl::WString const& text, int minimum, int maximum) {
	auto bytes = ToUtf8(text);
	auto begin = bytes.find_first_not_of(" \t");
	if (begin == std::string::npos)
		return std::nullopt;
	auto end = bytes.find_last_not_of(" \t");
	auto value = bytes.substr(begin, end - begin + 1);
	std::size_t consumed = 0;
	int parsed = 0;
	try {
		parsed = std::stoi(value, &consumed);
	}
	catch (std::exception const&) {
		return std::nullopt;
	}
	if (consumed != value.size())
		return std::nullopt;
	return std::clamp(parsed, minimum, maximum);
}

void EditorWindow::RefreshStyleMetadata() {
	if (!style_combo || !style_items)
		return;
	auto previous = updating_metadata;
	updating_metadata = true;
	auto reset = agi::make_scope_exit([this, previous] { updating_metadata = previous; });
	auto const *line = document.ActiveLine();
	auto const *file = document.ReadOnlyFile();
	auto found = line ? std::ranges::find(style_names, line->Style.get()) : style_names.end();
	auto index = found == style_names.end() ? -1 : static_cast<vl::vint>(std::distance(style_names.begin(), found));
	style_combo->SetSelectedIndex(index);
	if (index < 0)
		style_combo->SetText(line ? ToGac(line->Style.get()) : vl::WString());
	style_combo->SetEnabled(!loader.IsLoading() && line && !style_names.empty());
	if (style_edit)
		style_edit->SetEnabled(!loader.IsLoading() && line && file && ass_style_resolution::ResolveEventStyle(*file, line->Style));
}

void EditorWindow::RefreshStyleChoices() {
	std::vector<std::string> styles;
	if (auto const *file = document.ReadOnlyFile())
		styles = file->GetStyles();
	if (styles == style_names)
		return;
	style_names = styles;
	style_items->GetItems().Clear();
	for (auto const& style : style_names)
		style_items->GetItems().Add(vl::Ptr(new list::TextItem(ToGac(style))));
}

void EditorWindow::RefreshMetadataChoices() {
	auto const previous = updating_metadata;
	updating_metadata = true;
	auto reset = agi::make_scope_exit([this, previous] { updating_metadata = previous; });
	std::unordered_set<std::string_view> seen_actors, seen_effects;
	std::vector<vl::WString> actors, effects;
	if (auto const *file = document.ReadOnlyFile()) {
		for (auto const& line : file->Events) {
			auto const& actor = line.Actor.get();
			auto const& effect = line.Effect.get();
			if (!actor.empty() && seen_actors.insert(actor).second)
				actors.push_back(ToGac(actor));
			if (!effect.empty() && seen_effects.insert(effect).second)
				effects.push_back(ToGac(effect));
		}
	}
	auto update = [](auto *combo, auto *items, auto *editor, auto const& values) {
		auto& choices = items->GetItems();
		bool unchanged = std::cmp_equal(choices.Count(), values.size());
		for (vl::vint index = 0; unchanged && index < choices.Count(); ++index)
			unchanged = choices.Get(index)->GetText() == values[index];
		if (unchanged)
			return;
		auto const text = editor->GetText();
		choices.Clear();
		for (auto const& value : values)
			choices.Add(vl::Ptr(new list::TextItem(value)));
		combo->SetText(text);
	};
	update(actor_combo, actor_items, actor_editor, actors);
	update(effect_combo, effect_items, effect_editor, effects);
}

void EditorWindow::RefreshMetadata(bool refresh_values) {
	if (!comment_check)
		return;
	auto const line = document.ActiveLine();
	auto const enabled = !loader.IsLoading() && line != nullptr;
	comment_check->SetEnabled(enabled);
	actor_combo->SetEnabled(enabled);
	effect_combo->SetEnabled(enabled);
	for (auto *control : {actor_editor, effect_editor, layer_editor, margin_editors[0], margin_editors[1], margin_editors[2]})
		control->SetEnabled(enabled);
	if (!refresh_values) {
		if (style_combo)
			style_combo->SetEnabled(enabled && !style_names.empty());
		if (style_edit) {
			auto const *file = document.ReadOnlyFile();
			style_edit->SetEnabled(enabled && file && ass_style_resolution::ResolveEventStyle(*file, line->Style));
		}
		return;
	}
	updating_metadata = true;
	auto reset = agi::make_scope_exit([this] { updating_metadata = false; });
	RefreshStyleMetadata();
	comment_check->SetSelected(line && line->Comment);
	auto set_text = [](GuiSinglelineTextBox *control, vl::WString const& text) {
		if (control->GetText() != text)
			control->LoadTextAndClearUndoRedo(text);
	};
	set_text(actor_editor, line ? ToGac(line->Actor.get()) : vl::WString{});
	set_text(effect_editor, line ? ToGac(line->Effect.get()) : vl::WString{});
	actor_combo->SetText(actor_editor->GetText());
	effect_combo->SetText(effect_editor->GetText());
	set_text(layer_editor, line ? vl::itow(line->Layer) : vl::WString{});
	for (std::size_t index = 0; index < margin_editors.size(); ++index)
		set_text(margin_editors[index], line ? vl::itow(line->Margin[index]) : vl::WString{});
	RefreshCharacterCount();
}

void EditorWindow::RefreshCharacterCount() {
	auto const text = ToUtf8(editor->GetText());
	// The safe config wrappers tolerate a host without an initialized options
	// store, unlike OPT_GET, which the standalone editor must not require.
	int ignore = agi::IGNORE_BLOCKS;
	if (config::GetBoolOptionOrDefault("Subtitle/Character Counter/Ignore Whitespace", false))
		ignore |= agi::IGNORE_WHITESPACE;
	if (config::GetBoolOptionOrDefault("Subtitle/Character Counter/Ignore Punctuation", false))
		ignore |= agi::IGNORE_PUNCTUATION;
	auto const length = agi::MaxLineLength(text, ignore);
	char_count_label->SetText(vl::itow(static_cast<vl::vint>(length)));
	auto const limit = config::GetIntOptionOrDefault("Subtitle/Character Limit", 0);
	Color background(0, 0, 0, 0);
	if (limit > 0 && std::cmp_greater(length, limit) && config::opt != nullptr) {
		auto const error = OPT_GET("Colour/Subtitle/Syntax/Background/Error")->GetColor();
		background = Color(error.r, error.g, error.b);
	}
	char_count_background->SetColor(background);
}

void EditorWindow::CommitMetadataField(SubtitleMetadataEdit const& edit, MetadataRefresh refresh) {
	auto const previous = native_edit_in_progress;
	native_edit_in_progress = true;
	auto restore_native_edit = agi::make_scope_exit([this, previous] { native_edit_in_progress = previous; });
	if (updating_metadata || loader.IsLoading() || CommandsBlocked() || !document.ActiveLine())
		return;
	RunAction([this, edit, refresh] {
		if (document.ApplyMetadata(edit, true)) {
			SetActivity(Tr("Dialogue metadata updated."));
			if (refresh == MetadataRefresh::PreserveDrafts) {
				refreshing_rows = true;
				auto reset = agi::make_scope_exit([this] { refreshing_rows = false; });
				grid->RefreshRows(false);
				RefreshState(false);
			}
			else {
				RefreshRows(false);
				RefreshState();
			}
		}
		else if (refresh == MetadataRefresh::AllFields) {
			RefreshMetadata();
		}
	});
}

GuiDocumentViewer *EditorWindow::GetActiveTextEditor() const { return GetFocusedDocumentViewer(window); }

bool EditorWindow::CanExecuteActiveTextCommand(ActiveTextCommand command, GuiDocumentViewer *target) const {
	if (CommandsBlocked() || !target || !target->GetVisuallyEnabled() || !target->GetFocusableComposition()->GetEventuallyVisible())
		return false;
	if (command == ActiveTextCommand::SelectAll)
		return target->GetEditMode() == GuiDocumentEditMode::Editable || target->GetEditMode() == GuiDocumentEditMode::Selectable;
	if (target->GetEditMode() != GuiDocumentEditMode::Editable)
		return false;
	if (target == editor)
		return !loader.IsLoading() && (command == ActiveTextCommand::Undo ? document.CanUndo() : document.CanRedo());
	return command == ActiveTextCommand::Undo ? target->CanUndo() : target->CanRedo();
}

void EditorWindow::ExecuteActiveTextCommand(ActiveTextCommand command) {
	auto *target = GetActiveTextEditor();
	if (!CanExecuteActiveTextCommand(command, target))
		return;
	switch (command) {
		case ActiveTextCommand::Undo:
			if (target == editor)
				Undo();
			else
				target->Undo();
			break;
		case ActiveTextCommand::Redo:
			if (target == editor)
				Redo();
			else
				target->Redo();
			break;
		case ActiveTextCommand::SelectAll:
			target->SelectAll();
			break;
	}
}

bool EditorWindow::ReplaceBodySelection(std::string const& text) {
	if (CommandsBlocked() || updating_editor || loader.IsLoading() || !document.ActiveLine() ||
		!editor->GetVisuallyEnabled() || editor->GetEditMode() != GuiDocumentEditMode::Editable ||
		InspectBodyInput(*editor, editor->GetText()) != BodyTextState::Ready)
		return false;
	auto const normalized = SubtitleDocument::NormalizeBodyText(text);
	document.EndTextEdit();
	auto end_edit = agi::make_scope_exit([this] { document.EndTextEdit(); });
	editor->SetSelectionText(ToGac(normalized));
	return true;
}
void EditorWindow::FocusBody() {
	if (auto *focus = editor->GetFocusableComposition())
		if (auto *host = focus->GetRelatedGraphicsHost())
			host->SetFocus(focus);
}

void EditorWindow::ReloadBodyText() {
	HideBodyCalltip();
	HideBodySpellingMenu();
	body_double_click_selection.reset();
	updating_editor = true;
	auto reset = agi::make_scope_exit([&] { updating_editor = false; });
	editor->LoadTextAndClearUndoRedo(ToGac(document.ActiveText()));
	before_selection = document.TextSelection();
	RestoreTextSelection(before_selection);
	RefreshBodySyntax();
}

void EditorWindow::ToggleStyleOverride(StyleOverride style_override) {
	if (loader.IsLoading() || !document.ActiveLine())
		return;
	RunAction([this, style_override] {
		if (!document.ToggleStyleOverride(style_override))
			return;
		// The shared tag editor rewrote the row, so the control now shows text the
		// user never typed. Reload it and return focus, as the wx edit box does
		// after a button command runs.
		ReloadBodyText();
		FocusBody();
		SetActivity(Tr("Style override updated."));
		RefreshRows(false);
		RefreshState();
	});
}

void EditorWindow::PickColor(ColorSlot slot, std::optional<int> position) {
	if (loader.IsLoading() || !document.ActiveLine() || (color_picker_dialog && color_picker_dialog->IsOpen()))
		return;
	// The entry starts from the colour in effect at the caret, so a preceding
	// reset decides the seed instead of a shadowed earlier tag.
	auto const seed = position ? document.EffectiveColorAtPosition(slot, *position) : document.EffectiveColorAtCaret(slot);
	if (!seed)
		return;
	const std::array titles{std::pair{ColorSlot::Primary, Tr("Primary Color")}, std::pair{ColorSlot::Secondary, Tr("Secondary Color")},
							std::pair{ColorSlot::Outline, Tr("Outline Color")}, std::pair{ColorSlot::Shadow, Tr("Shadow Color")}};
	auto const source = document.ReadOnlyFile();
	auto const revision = document.Revision();
	auto const line_id = document.ActiveLine()->Id;
	auto const text = document.ActiveText();
	auto const selected = document.SelectedRows();
	auto const selection = document.TextSelection();
	color_picker_dialog = std::make_unique<ColorPickerDialog>(titles[static_cast<std::size_t>(slot)].second, *seed,
															  [this, weak = activation.GetLifetime(), slot, position, source, revision, line_id, text, selected, selection](std::optional<agi::Color> const& color) {
																  if (weak.expired() || !color)
																	  return;
																  if (position && (loader.IsLoading() || document.ReadOnlyFile() != source || document.Revision() != revision ||
																				   !document.ActiveLine() || document.ActiveLine()->Id != line_id || document.ActiveText() != text || document.SelectedRows() != selected ||
																				   document.TextSelection().insertion_point != selection.insertion_point || document.TextSelection().selection_start != selection.selection_start ||
																				   document.TextSelection().selection_end != selection.selection_end)) return;
																  RunAction([this, slot, color, position] {
																	  if (!(position ? document.ApplyColorOverrideAtPosition(slot, *color, *position) : document.ApplyColorOverride(slot, *color)))
																		  return;
																	  ReloadBodyText();
																	  FocusBody();
																	  SetActivity(Tr("Dialogue colour updated."));
																	  if (position) {
																		  refreshing_rows = true;
																		  auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
																		  grid->RefreshRows(false);
																	  }
																	  else
																		  RefreshRows(false);
																	  RefreshState(false);
																  });
															  });
	color_picker_dialog->Show(window);
}

void EditorWindow::PickFont() {
	if (loader.IsLoading() || !document.ActiveLine() || (font_picker_dialog && font_picker_dialog->IsOpen()))
		return;
	auto model = BuildGacFontFamilySelectionModel();
	auto seed = document.EffectiveFontSelectionAtCaret(model);
	if (!seed || !document.BeginFontPreview())
		return;
	auto update = [this] {
		ReloadBodyText();
		refreshing_rows = true;
		auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
		grid->RefreshRows(false);
		RefreshState(false);
	};
	FontPickerHooks hooks;
	hooks.on_preview = [this, weak = activation.GetLifetime(), update](FontFaceDialogSelection const& selected, FontFamilySelectionModel const& current_model) {
		if (weak.expired())
			return;
		auto const changed = document.PreviewFontSelection(selected, current_model);
		if (weak.expired())
			return;
		if (changed)
			update();
	};
	hooks.on_commit = [this, weak = activation.GetLifetime(), update](FontFaceDialogSelection const& selected, FontFamilySelectionModel const& current_model) {
		if (weak.expired())
			return;
		auto const changed = document.CommitFontSelection(selected, current_model);
		if (weak.expired())
			return;
		if (changed) {
			update();
			SetActivity(Tr("Dialogue font updated."));
		}
	};
	hooks.on_revert = [this, weak = activation.GetLifetime(), update] { document.CancelFontPreview(); if(!weak.expired()) update(); };
	font_picker_dialog = std::make_unique<FontPickerDialog>(*seed, std::move(model), std::move(hooks), [this, weak = activation.GetLifetime(), update](std::optional<FontFaceDialogSelection> const&) {
																if (weak.expired())
																	return;
																document.CancelFontPreview();
																update();
																FocusBody(); }, FontCatalogMode::FollowReady);
	font_picker_dialog->Show(window);
}
void EditorWindow::MountWorkspaceControls(EditorMounts const& mounts) {
	int const grid_row = mounts.toolbar ? 0 : 1;
	auto *grid_table = MakeEditorTable(mounts.grid->GetContainerComposition(), grid_row + (mounts.status ? 1 : 3), 1);

	if (mounts.status) {
		grid_table->SetRowOption(grid_row, GuiCellOption::PercentageOption(1));
		MoveEditorControl(grid, AddEditorCell(grid_table, grid_row, 0));
	}
	else {
		grid_table->SetRowOption(grid_row + 1, GuiCellOption::PercentageOption(1));
		MoveEditorControl(status, AddEditorCell(grid_table, grid_row, 0));
		MoveEditorControl(grid, AddEditorCell(grid_table, grid_row + 1, 0));
		MoveEditorControl(summary, AddEditorCell(grid_table, grid_row + 2, 0));
	}

	auto const& toolbar_commands = MainToolbarCommands();
	for (std::size_t index = 0; index < toolbar_commands.size(); ++index) {
		auto const& command = toolbar_commands[index].first;
		auto *button = mounts.toolbar_buttons[index];
		if (!button || !mounts.toolbar_images[index])
			throw std::logic_error(_("The workspace XML must supply the complete main toolbar"));
		// The button's themed container already has padding. Put the existing
		// four-DIP image inset directly inside its hit bounds, as native bitmap
		// controls do, rather than applying the theme's padding a second time.
		auto *image_bounds = mounts.toolbar_images[index]->GetOwnerComposition();
		auto *button_bounds = button->GetBoundsComposition();
		// Icon-only buttons must also shrink below the theme's text-button
		// minimum at small sizes, including the valid zero-icon boundary.
		button_bounds->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
		if (image_bounds->GetParent() != button_bounds) {
			image_bounds->GetParent()->RemoveChild(image_bounds);
			button_bounds->AddChild(image_bounds);
		}
		InstallTooltip(button, button->GetTooltipControl());
		main_toolbar_buttons.emplace_back(command, button);
	}
	main_toolbar_mount = mounts.toolbar;
	main_toolbar_flow = mounts.toolbar_flow;
	workspace_table = mounts.workspace_table;
	main_toolbar_images = mounts.toolbar_images;
	ApplyMainToolbarOptions(false);
}

void EditorWindow::ApplyMainToolbarOptions(bool force_layout) {
	if (!main_toolbar_mount || !main_toolbar_flow || !workspace_table)
		return;
	// Match wx's integer spinner contract; invalid external config is displayed
	// safely without rewriting the user's stored value. Images retain the exact
	// requested logical size, not just one of the resource pack's five widths.
	auto const icon_size = ToolbarIconSize();
	auto const button_size = icon_size + 8;
	auto const& commands = MainToolbarCommands();
	for (std::size_t index = 0; index < main_toolbar_buttons.size(); ++index) {
		auto *bounds = main_toolbar_buttons[index].second->GetBoundsComposition();
		bounds->GetParent()->SetPreferredMinSize(Size(button_size, button_size));
		ApplyToolbarBitmap(*main_toolbar_buttons[index].second, *main_toolbar_images[index], commands[index].second);
	}
	// Separators participate in the same flow measurement as buttons, including
	// wrapped rows after resize. Their original horizontal width is unchanged.
	for (auto *item : main_toolbar_flow->GetFlowItems()) {
		auto size = item->GetPreferredMinSize();
		size.y = button_size;
		item->SetPreferredMinSize(size);
	}
	auto const show = config::GetBoolOptionOrDefault("App/Show Toolbar", true);
	if (!show) {
		// A modal dialog does not clear its owner's logical focus in GacUI.
		// Keep Enter/Space from dispatching a now-invisible toolbar button;
		// leave all non-toolbar (editor, grid, media) focus exactly as it was.
		auto *bounds = main_toolbar_mount->GetBoundsComposition();
		if (auto *host = bounds->GetRelatedGraphicsHost())
			for (auto *focus = host->GetFocusedComposition(); focus; focus = focus->GetParent())
				if (focus == bounds) {
					FocusBody();
					break;
				}
	}
	main_toolbar_mount->SetVisible(show);
	workspace_table->SetRowOption(1, show ? GuiCellOption::MinSizeOption() : GuiCellOption::AbsoluteOption(0));
	// Initial mounting waits for host layout so intermediate widths cannot
	// clamp the media splits. Live changes still refresh cached bounds before
	// rendering, including images re-shown after their zero-size state.
	if (force_layout)
		workspace_table->ForceCalculateSizeImmediately();
}

EditorWindow::~EditorWindow() {
	body_drag.reset();
	ClearBodyColorSwatches();
	HideBodyCalltip();
	HideBodySpellingMenu();
	body_calltip.reset();
	body_calltip_content.reset();
	body_double_click_selection.reset();
	loader.Cancel();
	activation.Deactivate();
	body_spelling_menu.reset();
	body_spellchecker.reset();
	body_thesaurus_connection.Disconnect();
	body_thesaurus.reset();
	input_choice.reset();
	autosave_recovery_dialog.reset();
	load_choice.reset();
	text_import_options.reset();
	SetWorkspaceCommands({}, {});
	style_editor_dialog.reset();
	font_picker_dialog.reset();
	document.CancelFontPreview();
	keyboard.reset();
	timing_inputs.clear();
	translation_assistant.reset();
	spell_checker_dialog.reset();
	preferences_dialog.reset();
	language_dialog.reset();
	styling_assistant_dialog.reset();
	select_lines_dialog.reset();
	log_viewer_dialog.reset();
	karaoke_copier_dialog.reset();
	timing_processor_dialog.reset();
	attachment_manager_dialog.reset();
	search_replace_dialog.reset();
	export_dialog.reset();
	subtitle_properties_dialog.reset();
	resample_dialog.reset();
	font_collector_dialog.reset();
	font_usage_inventory_dialog.reset();
	font_portability_audit_dialog.reset();
	shift_times_dialog.reset();
	paste_over_dialog.reset();
	if (rows_menu)
		rows_menu->SetSubMenuOpening(false);
	for (auto& detach : disconnect)
		detach();
}

void EditorWindow::SetActivity(vl::WString text) {
	activity = std::move(text);
	if (activity_timer) {
		if (activity.Length())
			activity_timer->StartOnce(10000);
		else
			activity_timer->Stop();
	}
}

void EditorWindow::ShowAutosaveStatus(std::string const& message) {
	SetActivity(ToGac(message));
	if (status)
		status->SetText(activity);
}

void EditorWindow::SetLastCommand(vl::WString const& caption) {
	if (!status_panel.table)
		return;
	std::wstring text;
	for (vl::vint i = 0; i < caption.Length() && caption[i] != L'\t'; ++i) {
		if (caption[i] == L'&') {
			if (i + 1 < caption.Length() && caption[i + 1] == L'&')
				++i;
			else
				continue;
		}
		text += caption[i];
	}
	status_panel.labels[2]->SetText(vl::WString(text.c_str()));
}

void EditorWindow::SetCommandDisplayName(std::string const& name, vl::WString const& caption) {
	if (auto found = commands.find(name); found != commands.end())
		found->second.display_name = caption;
}

struct EditorWindow::InputRequest {
	SubtitleInputDestination destination;
	SubtitleInputCompletion completed;
	presentation::Revision revision = 0;
	agi::fs::path previous_path;
	bool settled = false;
};

void EditorWindow::CompleteInput(std::shared_ptr<InputRequest> const& input, SubtitleInputOutcome outcome, std::shared_ptr<SubtitleDocument> secondary) {
	if (!input || input->settled)
		return;
	input->settled = true;
	auto completed = std::move(input->completed);
	if (completed)
		completed(outcome, std::move(secondary));
}

void EditorWindow::RunAction(std::function<void()> const& action, std::shared_ptr<InputRequest> const& input) {
	try {
		{
			++command_update_depth;
			auto unwind = agi::make_scope_exit([this] { --command_update_depth; });
			action();
		}
		if (!command_update_depth && command_update_pending)
			PublishCommandState();
	}
	catch (...) {
		SetActivity(Tr("Operation failed; unsaved text and timing are retained."));
		RefreshState(false);
		report_error(std::current_exception());
		CompleteInput(input, SubtitleInputOutcome::Failed);
	}
}

void EditorWindow::RefreshHistoryState() {
	auto const undo_enabled = !loader.IsLoading() && document.CanUndo();
	auto const redo_enabled = !loader.IsLoading() && document.CanRedo();
	commands.at("edit/undo").enabled = [undo_enabled] { return undo_enabled; };
	commands.at("edit/redo").enabled = [redo_enabled] { return redo_enabled; };
	GetButton(EditorAction::Undo)->SetEnabled(undo_enabled);
	GetButton(EditorAction::Redo)->SetEnabled(redo_enabled);
	auto name = document.Path().empty() ? vl::WString(document.HasDocument() ? Tr("Untitled") : Tr("No document")) : vl::WString(document.Path().filename().c_str());
	auto const incomplete_body = InspectBodyInput(*editor, editor->GetText()) != BodyTextState::Ready;
	window.SetText(L"AegisubGac | " + name + ((timing_draft || incomplete_body || document.IsModified()) ? L" *" : L""));
}

void EditorWindow::RefreshState(bool refresh_metadata, bool timecodes_changed) {
	RefreshVideoDisplayState(timecodes_changed);
	bool loading = loader.IsLoading();
	bool loaded = document.HasDocument();
	bool const invalid_timing = HasUncommittableInput();
	if (spell_checker_dialog)
		spell_checker_dialog->SetOwnerReady(window.GetEnabled() && !loading && document.ActiveLine() && !CommandsBlocked() && !invalid_timing);
	if (styling_assistant_dialog)
		styling_assistant_dialog->UpdateInputState();
	bool const incomplete_body = InspectBodyInput(*editor, editor->GetText()) != BodyTextState::Ready;
	body_input_incomplete = incomplete_body;
	GetButton(EditorAction::Open)->SetEnabled(!loading);
	GetButton(EditorAction::New)->SetEnabled(!loading);
	GetButton(EditorAction::InsertBefore)->SetEnabled(!loading && !invalid_timing && document.ActiveLine());
	GetButton(EditorAction::InsertAfter)->SetEnabled(!loading && !invalid_timing && document.ActiveLine());
	GetButton(EditorAction::NextLine)->SetEnabled(!loading && !invalid_timing && document.ActiveLine());
	GetButton(EditorAction::Delete)->SetEnabled(!loading && !invalid_timing && !document.SelectedRows().empty());
	// A toggle rewrites the body text, so it needs an active row, a selected set
	// to write, and a control whose text the document already mirrors. Staged
	// timing is untouched, so an uncommitted timing draft does not block it.
	bool const style_toggle = loaded && !loading && !incomplete_body && document.ActiveLine() && !document.SelectedRows().empty();
	for (auto const action : {
			 EditorAction::Bold, EditorAction::Italic, EditorAction::Underline, EditorAction::Strikeout, EditorAction::Font,
			 EditorAction::ColorPrimary, EditorAction::ColorSecondary, EditorAction::ColorOutline, EditorAction::ColorShadow})
		GetButton(action)->SetEnabled(style_toggle);
	// The original-text commands rewrite the active line through the same text
	// transaction, so they need the same authority over the body control.
	for (auto const action : {EditorAction::Revert, EditorAction::Clear, EditorAction::ClearText, EditorAction::InsertOriginal})
		GetButton(action)->SetEnabled(style_toggle && show_original);
	show_original_check->SetEnabled(loaded && !loading && document.ActiveLine());
	bool const row_operations = loaded && !loading && !invalid_timing;
	auto const& selected = document.SelectedRows();
	auto const flag = [](bool value) { return [value] { return value; }; };
	commands.at("tool/translation_assistant").enabled = flag(loaded && !loading && document.ActiveLine());
	if (auto *button = commands.at("tool/translation_assistant").button)
		button->SetEnabled(loaded && !loading && document.ActiveLine() && !CommandsBlocked());
	commands.at("tool/style/assistant").enabled = flag(loaded && !loading);
	if (auto *button = commands.at("tool/style/assistant").button)
		button->SetEnabled(loaded && !loading);
	if (auto *button = commands.at("app/options").button)
		button->SetEnabled(true);
	commands.at("tool/line/select").enabled = flag(loaded && !loading);
	if (auto *button = commands.at("grid/tag/cycle_hiding").button)
		button->SetEnabled(config::opt != nullptr && !CommandsBlocked());
	commands.at("tool/time/kanji").enabled = flag(row_operations);
	if (auto *copier_button = commands.at("tool/time/kanji").button)
		copier_button->SetEnabled(row_operations && !CommandsBlocked());
	commands.at("subtitle/spellcheck").enabled = flag(loaded && !loading && document.ActiveLine());
	if (auto *button = commands.at("subtitle/spellcheck").button)
		button->SetEnabled(loaded && !loading && document.ActiveLine() && !CommandsBlocked());
	for (auto const *name : {"subtitle/find", "edit/find_replace", "subtitle/find/next", "subtitle/find/all"})
		commands.at(name).enabled = flag(loaded && !loading && !invalid_timing && !incomplete_body);
	commands.at("subtitle/properties").enabled = flag(loaded && !loading);
	if (auto *button = commands.at("subtitle/properties").button)
		button->SetEnabled(loaded && !loading);
	commands.at("tool/time/postprocess").enabled = flag(row_operations);
	if (auto *timing_button = commands.at("tool/time/postprocess").button)
		timing_button->SetEnabled(row_operations && !CommandsBlocked());
	commands.at("tool/export").enabled = flag(loaded && !loading && !HasUncommittableInput());
	commands.at("tool/resampleres").enabled = flag(loaded && !loading);
	for (auto const *name : {"tool/font_portability_audit", "tool/font_variant_audit", "tool/font_collector/normalize"})
		commands.at(name).enabled = flag(loaded && !loading && !invalid_timing && !HasDraft());
	commands.at("tool/font_collector").enabled = flag(loaded && !loading);
	commands.at("tool/font_usage_inventory").enabled = flag(!loading);
	if (auto *collector_button = commands.at("tool/font_collector").button)
		collector_button->SetEnabled(loaded && !loading && !CommandsBlocked());
	if (auto *resample_button = commands.at("tool/resampleres").button)
		resample_button->SetEnabled(loaded && !loading && !CommandsBlocked());
	commands.at("tool/style/manager").enabled = flag(loaded && !loading);
	if (auto *manager_button = commands.at("tool/style/manager").button)
		manager_button->SetEnabled(loaded && !loading && !CommandsBlocked());
	commands.at("subtitle/new").enabled = flag(!loading);
	commands.at("subtitle/open").enabled = flag(!loading);
	commands.at("subtitle/open/charset").enabled = flag(!loading);
	commands.at("subtitle/open/autosave").enabled = flag(!loading);
	commands.at("subtitle/save").enabled = flag(loaded && !loading);
	commands.at("subtitle/save/as").enabled = flag(loaded && !loading);
	commands.at("gacui/subtitle/cancel-load").enabled = flag(loading && !cancel_requested);
	commands.at("subtitle/insert/before").enabled = flag(!loading && !invalid_timing && document.ActiveLine());
	commands.at("subtitle/insert/after").enabled = flag(!loading && !invalid_timing && document.ActiveLine());
	commands.at("edit/line/delete").enabled = flag(!loading && !invalid_timing && !selected.empty());
	commands.at("edit/line/duplicate").enabled = flag(row_operations && !selected.empty());
	for (auto const *name : {"edit/line/join/concatenate", "edit/line/join/keep_first", "edit/line/join/as_karaoke", "edit/line/join/with_line_breaks"})
		commands.at(name).enabled = flag(row_operations && selected.size() > 1);
	for (auto const *name : {"time/continuous/start", "time/continuous/end"})
		commands.at(name).enabled = flag(row_operations && document.CanAdjoinSelection());
	commands.at("edit/line/recombine").enabled = flag(row_operations && selected.size() > 1);
	commands.at("grid/swap").enabled = flag(row_operations && selected.size() == 2);
	commands.at("edit/line/split/by_whitespace").enabled = flag(row_operations && !selected.empty());
	commands.at("subtitle/select/all").enabled = flag(row_operations && document.RowCount() > 0);
	commands.at("grid/move/up").enabled = flag(row_operations && !selected.empty() && std::cmp_greater_equal(selected.back(), selected.size()));
	commands.at("grid/move/down").enabled = flag(row_operations && !selected.empty() && selected.front() < document.RowCount() - static_cast<int>(selected.size()));
	for (auto const& spec : FoldCommands)
		commands.at(spec.name).enabled = flag(row_operations && document.CanFold(spec.action));
	commands.at("edit/line/copy").enabled = flag(row_operations && !selected.empty());
	commands.at("edit/line/cut").enabled = flag(row_operations && !selected.empty());
	commands.at("time/shift").enabled = flag(row_operations);
	if (auto *shift_button = commands.at("time/shift").button)
		shift_button->SetEnabled(row_operations && !CommandsBlocked());
	commands.at("edit/line/paste").enabled = flag(row_operations);
	commands.at("edit/line/paste/over").enabled = flag(row_operations && !selected.empty());
	commands.at("gacui/tool/check-fonts").enabled = flag(row_operations);
	commands.at("subtitle/attachment").enabled = flag(loaded && !loading && !invalid_timing);
	if (auto *button = commands.at("subtitle/attachment").button)
		button->SetEnabled(loaded && !loading && !invalid_timing);
	commands.at("edit/style/bold").enabled = flag(style_toggle);
	commands.at("edit/style/italic").enabled = flag(style_toggle);
	commands.at("edit/style/underline").enabled = flag(style_toggle);
	commands.at("edit/style/strikeout").enabled = flag(style_toggle);
	commands.at("edit/font").enabled = flag(style_toggle);
	commands.at("edit/color/primary").enabled = flag(style_toggle);
	commands.at("edit/color/secondary").enabled = flag(style_toggle);
	commands.at("edit/color/outline").enabled = flag(style_toggle);
	commands.at("edit/color/shadow").enabled = flag(style_toggle);
	commands.at("gacui/edit/apply").enabled = flag(timing_draft && !loading);
	commands.at("gacui/edit/discard").enabled = flag(timing_draft && !loading);
	for (auto& [name, entry] : commands)
		if (name.starts_with("grid/sort/")) {
			bool const selected_only = name.ends_with("/selected");
			bool const sort_enabled = row_operations && !HasDraft() && (selected_only ? selected.size() > 1 : document.RowCount() > 1);
			entry.enabled = flag(sort_enabled);
		}
	RefreshHistoryState();
	if (rows_menu) {
		rows_menu->SetEnabled(row_operations);
		if (!row_operations)
			rows_menu->SetSubMenuOpening(false);
	}
	GetButton(EditorAction::Duplicate)->SetEnabled(row_operations && !selected.empty());
	GetButton(EditorAction::CopyLines)->SetEnabled(row_operations && !selected.empty());
	GetButton(EditorAction::CutLines)->SetEnabled(row_operations && !selected.empty());
	// Do not read the clipboard on refresh. The actual command handles an empty
	// or unavailable clipboard without modifying the document.
	GetButton(EditorAction::PasteLines)->SetEnabled(row_operations);
	GetButton(EditorAction::PasteOver)->SetEnabled(row_operations && !selected.empty());
	GetButton(EditorAction::CheckFonts)->SetEnabled(row_operations);
	// A selection filling the leading/trailing edge cannot move past that edge.
	GetButton(EditorAction::MoveUp)->SetEnabled(row_operations && !selected.empty() && std::cmp_greater_equal(selected.back(), selected.size()));
	GetButton(EditorAction::MoveDown)->SetEnabled(row_operations && !selected.empty() && selected.front() < document.RowCount() - static_cast<int>(selected.size()));
	for (bool selected_only : {false, true}) {
		bool const enabled = row_operations && !HasDraft() && (selected_only ? selected.size() > 1 : document.RowCount() > 1);
		auto const index = selected_only ? 1 : 0;
		sort_menus.at(index)->SetEnabled(enabled);
		for (auto *item : sort_buttons.at(index))
			item->SetEnabled(enabled);
	}
	GetButton(EditorAction::Save)->SetEnabled(loaded && !loading);
	GetButton(EditorAction::SaveAs)->SetEnabled(loaded && !loading);
	GetButton(EditorAction::Apply)->SetEnabled(timing_draft && !loading);
	GetButton(EditorAction::Discard)->SetEnabled(timing_draft && !loading);
	GetButton(EditorAction::CancelLoad)->SetEnabled(loading && !cancel_requested);
	GetButton(EditorAction::CancelLoad)->SetVisible(loading);
	grid->SetEnabled(!loading && !invalid_timing);
	editor->SetEnabled(!loading && document.ActiveRow() >= 0);
	start_editor->SetEnabled(!loading && document.ActiveRow() >= 0);
	end_editor->SetEnabled(!loading && document.ActiveRow() >= 0);
	duration_editor->SetEnabled(!loading && document.ActiveRow() >= 0);
	RefreshMetadata(refresh_metadata);
	if (loading)
		status->SetText(cancel_requested ? Tr("Cancelling load; previous document and draft are retained.") : Tr("Loading... editing is disabled until the result is published."));
	else if (incomplete_body)
		status->SetText(Tr("Waiting for complete Unicode text; the subtitle document has not changed."));
	else if (color_pick_target)
		status->SetText(ToGac(FormatTr("{}: click the video to sample, hover to magnify; Escape or right-click cancels.", ToUtf8(ColorPickModeName(color_pick_target->slot)))));
	else if (timing_draft)
		status->SetText(Tr("Timing is staged. Press Enter in a time field or use the Timing menu to commit."));
	else
		status->SetText(activity);
	if (status_panel.table) {
		// Loading is cancellable even when the optional main toolbar is hidden.
		if (status_panel.table->GetColumns() > 4)
			status_panel.table->SetColumnOption(4, GuiCellOption::AbsoluteOption(loading ? 100 : 0));
		auto const selected = static_cast<vl::vint>(document.SelectedRows().size());
		summary->SetText(selected > 1 ? ToGac(FormatTr("{} lines selected", selected)) : vl::WString());
	}
	else {
		auto save_state = document.IsModified() ? Tr(" | Modified") : loaded && document.Path().empty() ? Tr(" | Untitled")
																  : loaded                              ? Tr(" | Saved")
																										: Tr(" | No document");
		summary->SetText(ToGac(FormatTr("Rows: {} | Active: {} | Selected: {}{}{}", document.RowCount(), document.ActiveRow() + 1, document.SelectedRows().size(), ToUtf8(save_state), timing_draft ? _(" + timing draft") : "")));
	}
	if (timing_state_changed)
		timing_state_changed();
	NotifyCommandChanged();
}

int EditorWindow::BodyBookmarkOffset(TextPos position) const {
	if (auto const *analysis = CurrentBodyAnalysis())
		return analysis->ass.BookmarkOffset(position);
	auto const& paragraphs = editor->GetDocument()->paragraphs;
	std::string prefix;
	for (vl::vint row = 0; row < position.row; ++row) {
		prefix += ToUtf8(paragraphs[row]->ConvertToText(true));
		prefix += "\\N";
	}
	prefix += ToUtf8(paragraphs[position.row]->ConvertToText(true).Left(position.column));
	return TextOffsetOf(prefix, static_cast<int>(prefix.size()));
}

TextPos EditorWindow::BodyCaretPosition(int bookmark_offset) const {
	if (auto const *analysis = CurrentBodyAnalysis())
		return analysis->ass.CaretPosition(bookmark_offset);
	auto const& paragraphs = editor->GetDocument()->paragraphs;
	for (vl::vint row = 0; row < paragraphs.Count(); ++row) {
		auto const text = ToUtf8(paragraphs[row]->ConvertToText(true));
		auto const length = TextOffsetOf(text, static_cast<int>(text.size()));
		if (bookmark_offset <= length || row + 1 == paragraphs.Count()) {
			auto const byte = ByteOffsetOf(text, std::clamp(bookmark_offset, 0, length));
			return TextPos(row, ToGac(text.substr(0, byte)).Length());
		}
		bookmark_offset -= length + 2;
		if (bookmark_offset < 0)
			return TextPos(row + 1, 0);
	}
	throw std::logic_error("ASS body has no paragraph for its caret");
}

SubtitleTextSelection EditorWindow::CaptureTextSelection() const {
	auto const begin = BodyBookmarkOffset(editor->GetCaretBegin());
	auto const end = BodyBookmarkOffset(editor->GetCaretEnd());
	return {.insertion_point = end, .selection_start = std::min(begin, end), .selection_end = std::max(begin, end)};
}

void EditorWindow::RestoreTextSelection(SubtitleTextSelection const& selection) {
	auto const text = SubtitleDocument::NormalizeBodyText(ToUtf8(editor->GetText()));
	auto const length = TextOffsetOf(text, static_cast<int>(text.size()));
	auto const first = std::clamp(selection.selection_start, 0, length);
	auto const last = std::clamp(selection.selection_end, 0, length);
	auto const insertion = std::clamp(selection.insertion_point, first, last);
	auto const anchor = insertion == first ? last : first;
	editor->SetCaret(BodyCaretPosition(anchor), BodyCaretPosition(insertion));
}

void EditorWindow::LoadEditor() {
	HideBodyCalltip();
	HideBodySpellingMenu();
	body_double_click_selection.reset();
	updating_editor = true;
	auto reset = agi::make_scope_exit([&] { updating_editor = false; });
	// Grid projection strings are bounded; the editor must never use them.
	editor->LoadTextAndClearUndoRedo(ToGac(document.ActiveText()));
	auto const *line = document.ActiveLine();
	// The original is captured once per line, as in wx: returning to a line keeps the
	// text it had when it was first selected, not the edit it now holds.
	if (!line)
		initial_text.clear();
	else if (line->Id != initial_line_id) {
		initial_line_id = line->Id;
		initial_text = line->Text.get();
	}
	original_editor->LoadTextAndClearUndoRedo(ToGac(initial_text));
	LoadTimingFields(line ? std::optional{std::pair<std::int64_t, std::int64_t>{line->Start.GetMillisecond(), line->End.GetMillisecond()}}
						  : std::optional<std::pair<std::int64_t, std::int64_t>>{});
	timing_draft = false;
	audio_timing_drafts.clear();
	audio_drag_originals.clear();
	document.EndTimingEdit();
	before_selection = document.TextSelection();
	RestoreTextSelection(before_selection);
	RefreshBodySyntax();
}

void EditorWindow::LoadTimingFields(std::optional<std::pair<std::int64_t, std::int64_t>> const& range) {
	field_range = range;
	start_editor->LoadTextAndClearUndoRedo(range ? FormatTimingValue(range->first, false) : vl::WString{});
	end_editor->LoadTextAndClearUndoRedo(range ? FormatTimingValue(range->second, true) : vl::WString{});
	duration_editor->LoadTextAndClearUndoRedo(range ? FormatDurationValue(range->first, range->second) : vl::WString{});
}

std::optional<bool> EditorWindow::OnTimingClipboardKey(NativeWindowKeyInfo const& info) {
	for (auto const& input : timing_inputs)
		if (IsBodyEditorFocused(window, &input->GetControl()))
			return input->HandleClipboardKey(info);
	return std::nullopt;
}
bool EditorWindow::OnTimingKey(NativeWindowKeyInfo const& info) {
	for (auto const& input : timing_inputs)
		if (IsBodyEditorFocused(window, &input->GetControl()))
			return input->HandleDeleteKey(info);
	return false;
}
agi::vfr::Framerate const *EditorWindow::TimingFramerate() const {
	auto const *fps = timecodes ? timecodes() : nullptr;
	return fps && fps->IsLoaded() ? fps : nullptr;
}

vl::WString EditorWindow::FormatTimingValue(std::int64_t ms, bool is_end) const {
	if (auto const *fps = TimingFramerate(); fps && time_display_mode == SubtitleTimeDisplayMode::Frame)
		return vl::itow(fps->FrameAtTime(static_cast<int>(ms), is_end ? agi::vfr::END : agi::vfr::START));
	return ToGac(FormatTimeForDisplay(static_cast<int>(ms), time_display_mode));
}

vl::WString EditorWindow::FormatDurationValue(std::int64_t start_ms, std::int64_t end_ms) const {
	if (auto const *fps = TimingFramerate(); fps && time_display_mode == SubtitleTimeDisplayMode::Frame) {
		// A line shown from frame f to frame g occupies g - f + 1 frames, so the
		// count the field holds is one more than the difference of the boundaries.
		auto const first = fps->FrameAtTime(static_cast<int>(start_ms), agi::vfr::START);
		auto const last = fps->FrameAtTime(static_cast<int>(end_ms), agi::vfr::END);
		return vl::itow(std::max(1, last - first + 1));
	}
	return ToGac(FormatTimeForDisplay(GetDurationForDisplay(agi::Time(static_cast<int>(start_ms)), agi::Time(static_cast<int>(end_ms)), time_display_mode, TimingFramerate()),
									  time_display_mode));
}

std::int64_t EditorWindow::ParseTimingValue(vl::WString const& text, bool is_end) const {
	if (auto const *fps = TimingFramerate(); fps && time_display_mode == SubtitleTimeDisplayMode::Frame) {
		auto const frame = ParseMetadataInteger(text, 0, std::numeric_limits<int>::max());
		if (!frame)
			throw agi::InvalidInputException(_("Use a frame number from the loaded timecodes"));
		return fps->TimeAtFrame(*frame, is_end ? agi::vfr::END : agi::vfr::START);
	}
	return ParseTimingText(text, time_display_mode != SubtitleTimeDisplayMode::Ass);
}

std::int64_t EditorWindow::ParseDurationValue(vl::WString const& text) const {
	if (auto const *fps = TimingFramerate(); fps && time_display_mode == SubtitleTimeDisplayMode::Frame) {
		auto const frames = ParseMetadataInteger(text, 1, std::numeric_limits<int>::max());
		if (!frames)
			throw agi::InvalidInputException(_("Use a frame count of at least one"));
		return *frames;
	}
	return ParseTimingText(text, time_display_mode != SubtitleTimeDisplayMode::Ass);
}

std::int64_t EditorWindow::EndForDisplayedDuration(std::int64_t start_ms, std::int64_t current_end_ms, std::int64_t displayed) const {
	if (auto const *fps = TimingFramerate(); fps && time_display_mode == SubtitleTimeDisplayMode::Frame) {
		// The entered count includes the start frame, matching the display.
		auto const first = fps->FrameAtTime(static_cast<int>(start_ms), agi::vfr::START);
		auto const target = static_cast<std::int64_t>(first) + displayed - 1;
		auto const end = fps->TimeAtFrame(static_cast<int>(std::min<std::int64_t>(target, std::numeric_limits<int>::max())), agi::vfr::END);
		// A count past the end of the 32-bit millisecond range wraps; saturate it
		// rather than writing an end that precedes the start.
		return std::max(start_ms, static_cast<std::int64_t>(end));
	}
	// The shared helper keeps the current end when the entered length displays the
	// same value, so a centisecond mode never truncates a stored millisecond.
	return GetEndTimeForDisplayedDuration(agi::Time(static_cast<int>(start_ms)), agi::Time(static_cast<int>(current_end_ms)),
										  agi::Time(static_cast<int>(displayed)), time_display_mode, TimingFramerate())
		.GetMillisecond();
}

void EditorWindow::ApplyTimeDisplayMode(SubtitleTimeDisplayMode mode) {
	if (SetTimeDisplayMode(mode))
		RefreshState(false);
}

bool EditorWindow::SetTimeDisplayMode(SubtitleTimeDisplayMode mode) {
	if (mode == SubtitleTimeDisplayMode::Frame && !TimingFramerate())
		mode = non_frame_display_mode;
	if (mode == time_display_mode)
		return false;
	// Without a pending edit the fields mirror the document, so re-render from the
	// stored milliseconds: reading the previous mode's text back would lose whatever
	// that mode cannot name. A draft is the user's own input, so it is read under the
	// mode it was typed in, and an entry that is not yet valid keeps its text.
	auto const range = timing_draft ? GetTimingRange(document.ActiveRow()) : document.TimingRange(document.ActiveRow());
	if (mode != SubtitleTimeDisplayMode::Frame)
		non_frame_display_mode = mode;
	time_display_mode = mode;
	if (range) {
		updating_editor = true;
		auto reset = agi::make_scope_exit([&] { updating_editor = false; });
		LoadTimingFields(range);
	}
	return true;
}

void EditorWindow::SyncTimeDisplayModeFromFile(bool force) {
	auto const default_mode = DefaultTimeDisplayModeForFile(document.Path());
	auto const follow_default = time_display_mode == file_default_display_mode;
	auto const follow_frame = time_display_mode == SubtitleTimeDisplayMode::Frame && non_frame_display_mode == file_default_display_mode;
	file_default_display_mode = default_mode;
	if (time_display_mode == SubtitleTimeDisplayMode::Frame) {
		if (force || follow_frame)
			non_frame_display_mode = default_mode;
		return;
	}
	if (force || follow_default)
		ApplyTimeDisplayMode(default_mode);
}

void EditorWindow::RefreshTimeModeControls(bool timecodes_changed) {
	auto const *fps = TimingFramerate();
	for (std::size_t index = 0; index < mode_buttons.size(); ++index) {
		auto const mode = static_cast<SubtitleTimeDisplayMode>(index);
		mode_buttons[index]->SetSelected(mode == time_display_mode);
		mode_buttons[index]->SetEnabled(mode != SubtitleTimeDisplayMode::Frame || fps != nullptr);
	}
	auto const override_mode = config::opt ? OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() : 0;
	grid->SetDisplayOptions({.time_display_mode = time_display_mode,
							 .timecodes = fps,
							 .ignore_whitespace = config::opt && OPT_GET("Subtitle/Character Counter/Ignore Whitespace")->GetBool(),
							 .ignore_punctuation = config::opt && OPT_GET("Subtitle/Character Counter/Ignore Punctuation")->GetBool(),
							 .show_decimal_cps = config::opt && OPT_GET("Subtitle/Character Counter/Show Decimal CPS")->GetBool(),
							 .override_mode = static_cast<presentation::SubtitleGridOverrideMode>(override_mode),
							 .override_replacement = config::opt ? OPT_GET("Subtitle/Grid/Hide Overrides Char")->GetString() : ""},
							timecodes_changed);
}

void EditorWindow::UpdateDraft(bool clear_audio_ranges) {
	if (updating_editor)
		return;
	if (clear_audio_ranges) {
		audio_timing_drafts.clear();
		audio_drag_originals.clear();
		document.EndTimingEdit();
	}
	auto const *line = document.ActiveLine();
	timing_draft = line && (start_editor->GetText() != FormatTimingValue(line->Start.GetMillisecond(), false) ||
							end_editor->GetText() != FormatTimingValue(line->End.GetMillisecond(), true));
	timing_draft = timing_draft || !audio_timing_drafts.empty();
	SetActivity({});
	RefreshState(false);
}

bool EditorWindow::HasUncommittableInput() const {
	return (timing_draft && !GetTimingRange()) || InspectBodyInput(*editor, editor->GetText()) != BodyTextState::Ready;
}

void EditorWindow::UpdateBody() {
	QueueBodyCalltipUpdate();
	body_double_click_selection.reset();
	auto const previous = native_edit_in_progress;
	native_edit_in_progress = true;
	auto restore_native_edit = agi::make_scope_exit([this, previous] { native_edit_in_progress = previous; });
	if (updating_editor || loader.IsLoading())
		return;
	auto const text = editor->GetText();
	auto const state = InspectBodyInput(*editor, text);
	if (state == BodyTextState::Invalid)
		throw agi::InvalidInputException(_("Subtitle text must contain valid Unicode without NUL characters"));
	if (state == BodyTextState::PendingSurrogate) {
		// Windows delivers a supplementary character as two native Char events.
		// Preserve the pre-pair bookmark and complete document until its low
		// surrogate arrives; never round-trip the half-pair through UTF-8.
		RefreshState(false);
		return;
	}
	auto const selection = CaptureTextSelection();
	if (document.UpdateText(ToUtf8(text), before_selection, selection)) {
		// TextChanged is inside GacUI's native edit transaction. Reloading text
		// here invalidates its composition/caret/undo bookkeeping. Refresh only
		// the grid projection and leave the control's physical newlines intact.
		refreshing_rows = true;
		auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
		grid->RefreshRows(false);
	}
	else {
		document.EndTextEdit();
		document.SetTextSelection(selection);
	}
	before_selection = selection;
	SetActivity({});
	RefreshCharacterCount();
	RefreshState(false);
}

void EditorWindow::SetDisplayedVideoCallback(std::function<std::optional<DisplayedVideoFrame>()> callback) {
	displayed_video = std::move(callback);
	RefreshVideoState();
}

void EditorWindow::SetAlignToVideoCallbacks(std::function<void()> execute, std::function<bool()> enabled) {
	align_to_video = std::move(execute);
	can_align_to_video = std::move(enabled);
	RefreshVideoCommandState();
}

bool EditorWindow::CanAlignToVideoInput() const {
	return !loader.IsLoading() && document.ActiveLine() && !HasUncommittableInput() && !HasDraft();
}

bool EditorWindow::CanVisualEditInput() const {
	auto const *line = document.ActiveLine();
	return !loader.IsLoading() && line && !HasPendingEdits() &&
		   duration_editor->GetText() == FormatDurationValue(line->Start.GetMillisecond(), line->End.GetMillisecond());
}
bool EditorWindow::CanRunAutomation() const {
	return document.HasDocument() && !loader.IsLoading() && !HasUncommittableInput() && !HasDraft();
}

void EditorWindow::RefreshAfterAutomation() {
	if (!HasUncommittableInput() && !HasDraft())
		LoadEditor();
	grid->RefreshRows(false);
	RefreshState(false);
}

bool EditorWindow::SetAutomationSelection(int start, int stop) {
	body_double_click_selection.reset();
	if (start > stop)
		std::swap(start, stop);
	auto const bytes = SubtitleDocument::NormalizeBodyText(ToUtf8(editor->GetText()));
	auto bookmark_offset = [&](int offset) {
		return TextOffsetOf(bytes, static_cast<int>(agi::IndexOfCharacter(bytes, static_cast<size_t>(std::max(0, offset)))));
	};
	editor->SetCaret(BodyCaretPosition(bookmark_offset(start)), BodyCaretPosition(bookmark_offset(stop)));
	return true;
}

std::pair<int, int> EditorWindow::GetAutomationSelection() const {
	auto const selection = CaptureTextSelection();
	auto const bytes = SubtitleDocument::NormalizeBodyText(ToUtf8(editor->GetText()));
	auto count = [&](int offset) { return static_cast<int>(agi::CharacterCount(bytes.substr(0, ByteOffsetOf(bytes, offset)), 0)); };
	return {count(selection.selection_start), count(selection.selection_end)};
}

void EditorWindow::RefreshAfterVideoAlignment(bool selection_changed) {
	refreshing_rows = true;
	auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
	grid->RefreshRows(selection_changed);
	LoadEditor();
	RefreshState(selection_changed);
}

void EditorWindow::RefreshGridFrameHighlight() {
	grid->RefreshFrameHighlight();
}

void EditorWindow::RefreshVideoState() {
	if (time_display_mode == SubtitleTimeDisplayMode::Frame && !TimingFramerate()) {
		RefreshState(false);
		return;
	}
	RefreshVideoDisplayState(false);
	RefreshVideoCommandState();
}

void EditorWindow::RefreshVideoDisplayState(bool timecodes_changed) {
	RefreshGridFrameHighlight();
	if (shift_times_dialog && shift_times_dialog->IsOpen())
		shift_times_dialog->UpdateContext(!document.SelectedRows().empty(), TimingFramerate());
	// Frame timing cannot be shown without timecodes, so the mode gives way to the
	// one it replaced as soon as the media stops supplying them.
	if (time_display_mode == SubtitleTimeDisplayMode::Frame && !TimingFramerate())
		SetTimeDisplayMode(non_frame_display_mode);
	RefreshTimeModeControls(timecodes_changed);
}

void EditorWindow::RefreshVideoCommandState() {
	auto const frame = displayed_video ? displayed_video() : std::nullopt;
	bool const enabled = !loader.IsLoading() && !HasUncommittableInput() && !document.SelectedRows().empty() &&
						 frame && frame->frame >= 0 && frame->timecodes && frame->timecodes->IsLoaded();
	bool const blocked = CommandsBlocked();
	for (auto const& spec : CursorSplitCommands) {
		if (auto command = commands.find(spec.name); command != commands.end() && command->second.button)
			command->second.button->SetEnabled(CanSplitLineAtCursor(spec.mode));
	}
	for (auto const& spec : FrameSplitCommands) {
		if (auto command = commands.find(spec.name); command != commands.end() && command->second.button)
			command->second.button->SetEnabled(CanSplitSelectedLinesAtFrame());
	}
	for (auto const& spec : VideoTimeInsertCommands) {
		if (auto command = commands.find(spec.name); command != commands.end() && command->second.button)
			command->second.button->SetEnabled(CanInsertLineAtVideoTime());
	}
	if (auto command = commands.find("time/align"); command != commands.end()) {
		command->second.enabled = [this] { return can_align_to_video && can_align_to_video(); };
		if (command->second.button)
			command->second.button->SetEnabled(!blocked && command->second.enabled());
	}
	if (auto command = commands.find("subtitle/select/visible"); command != commands.end() && command->second.button)
		command->second.button->SetEnabled(command->second.enabled && command->second.enabled() && !blocked);
	GetButton(EditorAction::SnapStart)->SetEnabled(enabled && !blocked);
	GetButton(EditorAction::SnapEnd)->SetEnabled(enabled && !blocked);
	bool const current_frame_enabled = enabled && !frame->opening && frame->frame != std::numeric_limits<int>::max() && document.ActiveLine();
	bool const scene_enabled = current_frame_enabled && frame->keyframes && !frame->keyframes->empty() && frame->frame < frame->frame_count;
	for (auto const& [name, available] : {std::pair{"time/snap/scene", scene_enabled}, std::pair{"time/frame/current", current_frame_enabled}}) {
		auto command = commands.find(name);
		if (command == commands.end())
			continue;
		command->second.enabled = [available] { return available; };
		if (command->second.button)
			command->second.button->SetEnabled(available && !blocked);
	}
}

void EditorWindow::SetTimecodesCallback(std::function<agi::vfr::Framerate const *()> callback) {
	timecodes = std::move(callback);
	RefreshVideoState();
}

void EditorWindow::RefreshTimingSource(std::optional<std::pair<std::int64_t, std::int64_t>> const& range) {
	if (time_display_mode == SubtitleTimeDisplayMode::Frame && !TimingFramerate())
		SetTimeDisplayMode(non_frame_display_mode);
	if (range) {
		updating_editor = true;
		auto reset = agi::make_scope_exit([&] { updating_editor = false; });
		LoadTimingFields(range);
	}
	RefreshState(false, true);
}

void EditorWindow::SetEditorHeightRequestCallback(std::function<void(vl::vint)> callback) {
	editor_height_request = std::move(callback);
	editor_requested_extra_height = -1;
	UpdateEditorHeightRequest();
}

bool EditorWindow::SnapTiming(bool set_start) {
	if (loader.IsLoading() || HasUncommittableInput())
		return false;
	auto frame = displayed_video ? displayed_video() : std::nullopt;
	if (!frame || !frame->timecodes)
		return false;
	auto changed = document.SnapTimingToVideo(frame->frame, *frame->timecodes, set_start);
	if (changed)
		RefreshRows(false);
	return changed;
}

bool EditorWindow::SnapTimingToScene() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput() || document.SelectedRows().empty())
		return false;
	auto const frame = displayed_video ? displayed_video() : std::nullopt;
	if (!frame || frame->opening || frame->frame < 0 || frame->frame >= frame->frame_count || !frame->timecodes || !frame->timecodes->IsLoaded() || !frame->keyframes || frame->keyframes->empty())
		return false;
	if (HasDraft())
		CommitTiming();
	auto const changed = document.SnapTimingToScene(frame->frame, frame->frame_count, *frame->keyframes, *frame->timecodes);
	if (changed)
		RefreshRows(false);
	return changed;
}

bool EditorWindow::ShiftTimingToCurrentFrame() {
	if (loader.IsLoading() || !document.HasDocument() || !document.ActiveLine() || CommandsBlocked() || HasUncommittableInput() || document.SelectedRows().empty())
		return false;
	auto const frame = displayed_video ? displayed_video() : std::nullopt;
	if (!frame || frame->opening || frame->frame < 0 || frame->frame == std::numeric_limits<int>::max() || !frame->timecodes || !frame->timecodes->IsLoaded())
		return false;
	if (HasDraft())
		CommitTiming();
	auto const changed = document.ShiftTimingToCurrentFrame(frame->frame, *frame->timecodes);
	if (changed)
		RefreshRows(false);
	return changed;
}

void EditorWindow::SelectionChanged() {
	if (refreshing_rows)
		return;
	LoadEditor();
	RefreshState();
}

void EditorWindow::RefreshRows(bool ensure_active_visible) {
	refreshing_rows = true;
	auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
	grid->RefreshRows(ensure_active_visible);
	LoadEditor();
	RefreshState();
}

bool EditorWindow::ApplyDraft(bool coalesce) {
	auto const previous = native_edit_in_progress;
	native_edit_in_progress = true;
	auto restore_native_edit = agi::make_scope_exit([this, previous] { native_edit_in_progress = previous; });
	if (!timing_draft)
		return false;
	auto const selection = CaptureTextSelection();
	document.SetTextSelection(selection);
	bool changed;
	if (audio_timing_drafts.empty()) {
		auto const range = GetTimingRange();
		if (!range)
			throw agi::InvalidInputException(_("Commit needs a valid and ordered timing draft"));
		changed = document.ApplyTiming(range->first, range->second);
	}
	else {
		std::vector<SubtitleTimingEdit> edits;
		edits.reserve(audio_timing_drafts.size());
		for (auto const& [row, range] : audio_timing_drafts)
			edits.push_back({.row = row, .start_ms = range.first, .end_ms = range.second});
		changed = document.ApplyTiming(edits, coalesce);
	}
	// Do not reload the body: that would destroy the live multiline/IME editor.
	updating_editor = true;
	auto reset = agi::make_scope_exit([&] { updating_editor = false; });
	auto const *line = document.ActiveLine();
	LoadTimingFields(std::pair<std::int64_t, std::int64_t>{line->Start.GetMillisecond(), line->End.GetMillisecond()});
	timing_draft = false;
	audio_timing_drafts.clear();
	refreshing_rows = true;
	auto reset_rows = agi::make_scope_exit([&] { refreshing_rows = false; });
	grid->RefreshRows(false);
	RefreshState(false);
	return changed;
}

bool EditorWindow::ApplyText() {
	return CommitTiming();
}

bool EditorWindow::CommitTiming(bool next_line, bool coalesce) {
	if (loader.IsLoading() || !document.ActiveLine())
		return false;
	auto const changed = ApplyDraft(coalesce);
	if (!coalesce) {
		document.EndTimingEdit();
		audio_drag_originals.clear();
	}
	if (next_line)
		return NavigateTiming(1, false, true) || changed;
	return changed;
}

bool EditorWindow::CommitDuration() {
	if (loader.IsLoading() || !document.ActiveLine())
		return false;
	auto const displayed_duration = ParseDurationValue(duration_editor->GetText());
	// The wx time fields commit as they are typed, so a pending start or end edit is
	// already in the document by the time a duration applies. This host commits on
	// Enter instead, so write the draft first: the ends below are derived from the
	// document, and a row would otherwise keep an end computed from a stale start.
	if (timing_draft)
		CommitTiming(false, false);
	// A duration is relative, so unlike start and end it does not put every
	// selected row at the same time: each row keeps its own start.
	std::vector<SubtitleTimingEdit> edits;
	for (int const row : document.SelectedRows()) {
		auto const range = *document.TimingRange(row);
		edits.push_back({.row = row,
						 .start_ms = range.first,
						 .end_ms = EndForDisplayedDuration(range.first, range.second, displayed_duration)});
	}
	if (document.ApplyTiming(edits, false)) {
		SetActivity(Tr("Dialogue duration updated."));
		RefreshRows(false);
		return true;
	}
	// Nothing moved: show the duration the rows already hold rather than the text
	// that produced no change.
	{
		updating_editor = true;
		auto reset = agi::make_scope_exit([&] { updating_editor = false; });
		LoadTimingFields(document.TimingRange(document.ActiveRow()));
	}
	RefreshState();
	return false;
}

bool EditorWindow::NavigateTiming(int direction, bool reset_default, bool create) {
	if (loader.IsLoading() || HasUncommittableInput() || !document.ActiveLine() || direction == 0)
		return false;
	auto const old_end = GetTimingRange().value_or(std::pair<std::int64_t, std::int64_t>{0, document.ActiveLine()->End.GetMillisecond()}).second;
	int const target = document.ActiveRow() + (direction > 0 ? 1 : -1);
	if (target < 0)
		return false;
	if (target >= document.RowCount()) {
		if ((!reset_default && !create) || !document.InsertLine(false))
			return false;
	}
	else
		document.SelectKeyboard(target);
	RefreshRows(true);
	if (reset_default || (create && document.ActiveLine()->End.GetMillisecond() == 0)) {
		auto const end = std::min<std::int64_t>(std::numeric_limits<int>::max(), old_end + config::GetIntOptionOrDefault("Timing/Default Duration", 3000));
		SetTimingDraft(old_end, end);
	}
	return true;
}

bool EditorWindow::SetTimingDraft(std::int64_t start_ms, std::int64_t end_ms) {
	if (loader.IsLoading() || !document.ActiveLine() || document.SelectedRows().empty())
		return false;
	if (start_ms < 0 || end_ms < start_ms || end_ms > std::numeric_limits<int>::max())
		throw agi::InvalidInputException(_("Waveform timing requires an ordered range of nonnegative 32-bit milliseconds"));
	{
		updating_editor = true;
		auto reset = agi::make_scope_exit([&] { updating_editor = false; });
		LoadTimingFields(std::pair<std::int64_t, std::int64_t>{start_ms, end_ms});
	}
	UpdateDraft();
	return true;
}

std::optional<std::pair<std::int64_t, std::int64_t>> EditorWindow::GetTimingRange(int row) const {
	if (row == document.ActiveRow() || (timing_draft && audio_timing_drafts.empty() && std::ranges::binary_search(document.SelectedRows(), row)))
		return GetTimingRange();
	auto found = audio_timing_drafts.find(row);
	if (found != audio_timing_drafts.end())
		return found->second;
	return document.TimingRange(row);
}

bool EditorWindow::SetAudioTimingDraft(AudioTimingEdit const& edit, std::vector<int> const& displayed_rows) {
	if (loader.IsLoading() || !document.ActiveLine() || HasUncommittableInput())
		return false;
	// A row/document reset retires the original endpoints. Late move/finish
	// callbacks from its native capture must not target the replacement row.
	if (!edit.begin && audio_drag_originals.empty())
		return false;
	if (edit.begin) {
		document.EndTimingEdit();
		audio_drag_originals.clear();
		auto add = [&](int row) {
			if (auto range = GetTimingRange(row))
				audio_drag_originals.emplace(row, *range);
		};
		add(document.ActiveRow());
		for (int row : document.SelectedRows())
			add(row);
		for (int row : displayed_rows)
			add(row);
		// Preserve staged field edits on rows not grabbed by this gesture.
		for (auto const& [row, range] : audio_drag_originals)
			if (range != document.TimingRange(row))
				audio_timing_drafts[row] = range;
	}
	auto const original_marker = edit.kind == AudioTimingEditKind::End ? edit.original_end : edit.original_start;
	for (auto const& [row, original] : audio_drag_originals) {
		bool const active = row == document.ActiveRow();
		bool const selected = std::ranges::binary_search(document.SelectedRows(), row);
		bool start = active || (edit.selected && selected);
		bool end = start;
		if (edit.coincident) {
			start = original.first == original_marker;
			end = original.second == original_marker;
		}
		else if (edit.kind == AudioTimingEditKind::Start)
			end = false;
		else if (edit.kind == AudioTimingEditKind::End)
			start = false;
		if (!start && !end)
			continue;
		auto range = original;
		if (edit.kind == AudioTimingEditKind::Translate) {
			auto const delta = edit.start - edit.original_start;
			range.first += delta;
			range.second += delta;
		}
		else if (edit.kind == AudioTimingEditKind::Range) {
			range = {edit.start, edit.end};
		}
		else {
			if (start)
				range.first = edit.target_ms;
			if (end)
				range.second = edit.target_ms;
		}
		range.first = std::clamp<std::int64_t>(range.first, 0, std::numeric_limits<int>::max());
		range.second = std::clamp<std::int64_t>(range.second, 0, std::numeric_limits<int>::max());
		if (range.first > range.second)
			std::swap(range.first, range.second);
		if (range == document.TimingRange(row))
			audio_timing_drafts.erase(row);
		else
			audio_timing_drafts[row] = range;
	}
	auto const active = audio_timing_drafts.find(document.ActiveRow());
	auto const range = active == audio_timing_drafts.end() ? *document.TimingRange(document.ActiveRow()) : active->second;
	{
		updating_editor = true;
		auto reset = agi::make_scope_exit([&] { updating_editor = false; });
		LoadTimingFields(std::pair<std::int64_t, std::int64_t>{range.first, range.second});
	}
	UpdateDraft(false);
	if (config::GetBoolOptionOrDefault("Audio/Auto/Commit", false))
		CommitTiming(false, true);
	if (edit.finish) {
		audio_drag_originals.clear();
		document.EndTimingEdit();
	}
	return true;
}

std::optional<std::pair<std::int64_t, std::int64_t>> EditorWindow::GetTimingRange() const {
	if (loader.IsLoading() || !document.ActiveLine())
		return std::nullopt;
	// A staged waveform range is exact milliseconds while the fields only hold the
	// display mode's rounding of them, so the staged value wins for as long as it
	// stands. Editing a field clears the staged ranges before this can disagree.
	// The fields hold the exact milliseconds they were last loaded with, so a display
	// that cannot name them (centiseconds, or a frame boundary) does not round the
	// staged value away. A keystroke clears it and puts the text back in charge.
	if (field_range && field_range->first <= field_range->second)
		return field_range;
	try {
		auto first = ParseTimingValue(start_editor->GetText(), false);
		auto last = ParseTimingValue(end_editor->GetText(), true);
		if (last >= first)
			return std::pair<std::int64_t, std::int64_t>{first, last};
	}
	catch (agi::InvalidInputException const&) {
		// Invalid typed drafts remain intact; they are not a usable waveform range.
	}
	return std::nullopt;
}

void EditorWindow::SetTimingStateChangedCallback(std::function<void()> callback) {
	timing_state_changed = std::move(callback);
	if (timing_state_changed)
		timing_state_changed();
}

void EditorWindow::DiscardTiming() {
	if (loader.IsLoading())
		return;
	updating_editor = true;
	auto reset = agi::make_scope_exit([&] { updating_editor = false; });
	auto const *line = document.ActiveLine();
	LoadTimingFields(line ? std::optional{std::pair<std::int64_t, std::int64_t>{line->Start.GetMillisecond(), line->End.GetMillisecond()}}
						  : std::optional<std::pair<std::int64_t, std::int64_t>>{});
	timing_draft = false;
	audio_timing_drafts.clear();
	audio_drag_originals.clear();
	document.EndTimingEdit();
	RefreshState();
}

void EditorWindow::DiscardDraft() {
	DiscardTiming();
}

void EditorWindow::Undo() {
	if (!loader.IsLoading() && document.Undo())
		RefreshRows(true);
}

void EditorWindow::Redo() {
	if (!loader.IsLoading() && document.Redo())
		RefreshRows(true);
}

bool EditorWindow::SaveDocument(bool save_as) {
	try {
		if (InspectBodyInput(*editor, editor->GetText()) != BodyTextState::Ready)
			throw agi::InvalidInputException(_("Complete or correct the Unicode body text before saving"));
		if (!document.HasDocument())
			return false;
		if (save_as || !document.CanSave()) {
			agi::SaveFileDialogRequest request;
			request.title = _("Save ASS subtitles");
			request.wildcard = _("ASS subtitles (*.ass)") + "|*.ass";
			request.default_extension = "ass";
			auto suggested = document.Path();
			if (!suggested.empty())
				suggested.replace_extension(".ass");
			request.default_filename = suggested.empty() ? _("Untitled") + ".ass" : ToUtf8(vl::WString(suggested.filename().c_str()));
			request.default_path = ToUtf8(vl::WString(suggested.parent_path().c_str()));
			auto path = files->RequestSaveFile(request);
			if (path.empty())
				return false;
			ApplyDraft();
			if (before_save)
				before_save();
			if (save_as_callback)
				save_as_callback(path);
			else
				document.SaveAs(path);
		}
		else {
			ApplyDraft();
			if (before_save)
				before_save();
			document.Save();
		}
		if (config::mru)
			config::mru->Add("Subtitle", document.Path());
		SetActivity(agi::fs::HasExtension(document.Path(), "srt") ? Tr("Saved as SRT.") : Tr("Saved as ASS (UTF-8)."));
		// Saving re-derives the mode from the written file, but only while the user has
		// not chosen one: an explicit pick survives a save.
		SyncTimeDisplayModeFromFile(false);
		RefreshState();
		return true;
	}
	catch (agi::UserCancelException const&) {
		RefreshState(false);
		return false;
	}
}

bool EditorWindow::Save(bool save_as) {
	return !loader.IsLoading() && SaveDocument(save_as);
}

bool EditorWindow::ConfirmDiscardChanges(bool allow_save_while_loading) {
	if (!timing_draft && !document.IsModified() && InspectBodyInput(*editor, editor->GetText()) == BodyTextState::Ready)
		return true;
	auto answer = interactions->Request({.title = _("Unsaved subtitle changes"),
										 .message = _("Save your subtitle changes, including pending audio timing?\nYes: Save. No: Discard. Cancel: Keep editing."),
										 .buttons = agi::InteractionButtons::YesNoCancel,
										 .icon = agi::InteractionIcon::Warning});
	if (answer == agi::InteractionResult::Yes)
		return allow_save_while_loading ? SaveDocument(false) : Save();
	return answer == agi::InteractionResult::No;
}

bool EditorWindow::New() {
	if (loader.IsLoading() || !ConfirmDiscardChanges())
		return false;
	document.New();
	SetActivity(Tr("New subtitle document. Save to choose an ASS filename."));
	initial_line_id = 0;
	grid->RefreshDocument();
	SyncTimeDisplayModeFromFile(true);
	RefreshState();
	return true;
}

bool EditorWindow::InsertLine(bool before) {
	if (loader.IsLoading() || HasUncommittableInput() || !document.InsertLine(before))
		return false;
	SetActivity(before ? Tr("Inserted a line before the active line.") : Tr("Inserted a line after the active line."));
	RefreshRows(true);
	return true;
}

bool EditorWindow::CanInsertLineAtVideoTime() const {
	return CanEditAtPresentedVideoFrame();
}

bool EditorWindow::InsertLineAtVideoTime(bool before) {
	if (!CanInsertLineAtVideoTime())
		return false;
	auto const frame = displayed_video();
	document.SetTextSelection(CaptureTextSelection());
	if (!document.InsertLineAtVideoTime(before, frame->timecodes->TimeAtFrame(frame->frame, agi::vfr::START)))
		return false;
	SetActivity(before ? Tr("Inserted a line before the active line.") : Tr("Inserted a line after the active line."));
	RefreshRows(true);
	return true;
}

bool EditorWindow::CanNavigateSelection() const {
	return !loader.IsLoading() && !CommandsBlocked() && !HasUncommittableInput() && !HasDraft();
}

bool EditorWindow::CanToggleSelectionAnchor() const {
	if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput())
		return false;
	auto const anchor = document.GetSelectionAnchor();
	if (!anchor)
		return document.ActiveLine() != nullptr;
	return !HasDraft() || !anchor->available || (document.ActiveLine() && document.ActiveLine()->Id == anchor->line_id);
}

void EditorWindow::RefreshSelectionNavigationState() {
	auto const anchor = document.GetSelectionAnchor();
	auto caption = Tr("Anchor Current Line");
	if (anchor)
		caption = ToGac(agi::format((anchor->available ? _("Return to Anchor (line %d)") : _("Clear Unavailable Anchor (line %d)")).c_str(), anchor->row + 1));
	SetCommandDisplayName("grid/selection/anchor", caption);
	if (auto *button = GetCommandButton("grid/selection/anchor"); button && button->GetText() != caption) {
		button->SetText(caption);
		auto *menu = dynamic_cast<GuiMenu *>(button->GetBoundsComposition()->GetRelatedControlHost());
		if (!menu)
			throw std::logic_error("Selection anchor command must belong to a menu");
		menu->GetBoundsComposition()->ForceCalculateSizeImmediately();
	}
	for (auto const *name : {"grid/selection/back", "grid/selection/forward", "grid/selection/anchor", "grid/line/prev", "grid/line/next"}) {
		auto const& command = commands.at(name);
		command.button->SetEnabled(command.enabled());
	}
	if (status_panel.table)
		status_panel.labels[0]->SetText(anchor ? caption : vl::WString{});
}

bool EditorWindow::NavigateSelectionHistory(bool forward) {
	if (!CanNavigateSelection())
		return false;
	if (!(forward ? document.NavigateSelectionForward() : document.NavigateSelectionBack()))
		return false;
	RefreshRows(true);
	return true;
}

bool EditorWindow::MoveActiveLine(bool forward) {
	if (!CanNavigateSelection() || !document.MoveActiveLine(forward))
		return false;
	RefreshRows(true);
	return true;
}

bool EditorWindow::ToggleSelectionAnchor() {
	if (!CanToggleSelectionAnchor())
		return false;
	auto const result = document.ToggleSelectionAnchor();
	switch (result.action) {
		case SubtitleDocument::AnchorAction::Pinned:
			SetActivity(ToGac(agi::format(_("Anchored line %d").c_str(), result.row + 1)));
			break;
		case SubtitleDocument::AnchorAction::Returned:
			SetActivity(ToGac(agi::format(_("Returned to line %d; anchor cleared").c_str(), result.row + 1)));
			RefreshRows(true);
			return true;
		case SubtitleDocument::AnchorAction::Cleared:
			SetActivity(ToGac(agi::format(_("Anchor cleared from line %d").c_str(), result.row + 1)));
			break;
		case SubtitleDocument::AnchorAction::Missing:
			SetActivity(ToGac(agi::format(_("Anchor at line %d is unavailable; anchor cleared").c_str(), result.row + 1)));
			break;
		case SubtitleDocument::AnchorAction::None:
			return false;
	}
	RefreshState(false);
	return true;
}

bool EditorWindow::DeleteSelectedLines() {
	if (loader.IsLoading() || HasUncommittableInput() || !document.DeleteSelectedLines())
		return false;
	SetActivity(Tr("Deleted selected lines. Undo restores the lines and selection."));
	RefreshRows(true);
	return true;
}

bool EditorWindow::DuplicateSelectedLines() {
	if (loader.IsLoading() || HasUncommittableInput() || !document.DuplicateSelectedLines())
		return false;
	SetActivity(Tr("Duplicated selected lines. Undo restores the previous selection."));
	RefreshRows(true);
	return true;
}

bool EditorWindow::JoinSelectedLines(subtitle_edit_ops::JoinMode mode) {
	if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput() || !document.JoinSelectedLines(mode))
		return false;
	SetActivity(Tr("Joined selected lines. Undo restores the lines and selection."));
	RefreshRows(document.SourceToDisplayRow(document.ActiveRow()) >= 0);
	return true;
}

bool EditorWindow::RecombineSelectedLines() {
	if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput() || !document.RecombineSelectedLines())
		return false;
	SetActivity(Tr("Recombine Lines"));
	RefreshRows(document.SourceToDisplayRow(document.ActiveRow()) >= 0);
	return true;
}

bool EditorWindow::SwapSelectedLines() {
	if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput() || !document.SwapSelectedLines())
		return false;
	SetActivity(Tr("Swapped selected lines. Undo restores their order and selection."));
	RefreshRows(document.SourceToDisplayRow(document.ActiveRow()) >= 0);
	return true;
}

bool EditorWindow::SplitSelectedLinesByWhitespace() {
	if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput() || !document.SplitSelectedLinesByWhitespace())
		return false;
	SetActivity(Tr("Split selected lines by whitespace. Undo restores the lines and selection."));
	RefreshRows(document.SourceToDisplayRow(document.ActiveRow()) >= 0);
	return true;
}

bool EditorWindow::CanSplitSelectedLinesByKaraoke() const {
	return !loader.IsLoading() && !CommandsBlocked() && !HasPendingEdits() && document.HasDocument() &&
		   document.ActiveLine() && !document.SelectedRows().empty();
}

bool EditorWindow::SplitSelectedLinesByKaraoke() {
	if (!CanSplitSelectedLinesByKaraoke())
		return false;
	document.SetTextSelection(CaptureTextSelection());
	if (!document.SplitSelectedLinesByKaraoke())
		return false;
	SetActivity(Tr("Split Lines (by karaoke)"));
	RefreshRows(true);
	return true;
}

bool EditorWindow::CanSplitLineAtCursor(SubtitleCursorSplitMode mode) const {
	if (loader.IsLoading() || CommandsBlocked() || HasPendingEdits() || !document.HasDocument() ||
		!document.ActiveLine() || document.SelectedRows().empty())
		return false;
	if (mode == SubtitleCursorSplitMode::Preserve)
		return true;
	auto const frame = displayed_video ? displayed_video() : std::nullopt;
	return frame && !frame->opening && frame->frame >= 0 && frame->frame != std::numeric_limits<int>::max() &&
		   frame->timecodes && frame->timecodes->IsLoaded();
}

bool EditorWindow::SplitLineAtCursor(SubtitleCursorSplitMode mode) {
	if (!CanSplitLineAtCursor(mode))
		return false;
	std::optional<int> video_split_ms;
	if (mode == SubtitleCursorSplitMode::Video) {
		auto const frame = displayed_video();
		auto const *line = document.ActiveLine();
		video_split_ms = subtitle_timing_ops::CursorSplitTimeAtFrame(line->Start.GetMillisecond(), line->End.GetMillisecond(),
																	 frame->frame, *frame->timecodes);
	}
	document.SetTextSelection(CaptureTextSelection());
	if (!document.SplitLineAtCursor(mode, video_split_ms))
		return false;
	SetActivity(Tr("Split"));
	RefreshRows(document.SourceToDisplayRow(document.ActiveRow()) >= 0);
	return true;
}

bool EditorWindow::CanEditAtPresentedVideoFrame() const {
	if (loader.IsLoading() || CommandsBlocked() || HasPendingEdits() || !document.HasDocument() ||
		!document.ActiveLine() || document.SelectedRows().empty())
		return false;
	auto const frame = displayed_video ? displayed_video() : std::nullopt;
	return frame && frame->presented && !frame->opening && frame->frame >= 0 && frame->frame < frame->frame_count &&
		   frame->frame != std::numeric_limits<int>::max() && frame->timecodes && frame->timecodes->IsLoaded();
}

bool EditorWindow::CanSplitSelectedLinesAtFrame() const {
	return CanEditAtPresentedVideoFrame();
}

bool EditorWindow::SplitSelectedLinesAtFrame(subtitle_timing_ops::FrameSplitMode mode) {
	if (!CanSplitSelectedLinesAtFrame())
		return false;
	auto const frame = displayed_video();
	document.SetTextSelection(CaptureTextSelection());
	if (!document.SplitSelectedLinesAtFrame(frame->frame, *frame->timecodes, mode))
		return false;
	SetActivity(Tr("Split"));
	RefreshRows(true);
	return true;
}

bool EditorWindow::SelectAllLines() {
	if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput() || !document.HasDocument() || document.RowCount() == 0)
		return false;
	document.SelectAllLines();
	SetActivity(Tr("Selected all subtitle lines, including hidden fold members."));
	refreshing_rows = true;
	auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
	grid->RefreshRows(false);
	RefreshState(false);
	return true;
}

bool EditorWindow::CopyLines() {
	if (loader.IsLoading() || HasUncommittableInput() || document.SelectedRows().empty())
		return false;
	auto frame = displayed_video ? displayed_video() : std::nullopt;
	clipboard->Write(document.CopySelectedLines(frame && frame->timecodes ? *frame->timecodes : agi::vfr::Framerate{}));
	SetActivity(Tr("Copied selected rows, including exact millisecond timing."));
	RefreshState();
	return true;
}

bool EditorWindow::CutLines() {
	if (loader.IsLoading() || HasUncommittableInput() || document.SelectedRows().empty())
		return false;
	auto revision = document.Revision();
	auto frame = displayed_video ? displayed_video() : std::nullopt;
	clipboard->Write(document.CopySelectedLines(frame && frame->timecodes ? *frame->timecodes : agi::vfr::Framerate{}));
	// Native clipboard calls may dispatch messages. Never delete a newer
	// selection/document if the captured copy intent lost its authority.
	if (document.Revision() != revision || loader.IsLoading() || HasUncommittableInput())
		throw agi::InvalidInputException(_("Subtitle state changed while copying; no rows were cut"));
	if (!document.DeleteSelectedLines())
		return false;
	SetActivity(Tr("Cut selected lines after copying successfully. Undo restores them."));
	RefreshRows(true);
	return true;
}

bool EditorWindow::PasteLines() {
	if (loader.IsLoading() || HasUncommittableInput() || !document.HasDocument())
		return false;
	auto revision = document.Revision();
	auto data = clipboard->Read();
	if (document.Revision() != revision || loader.IsLoading() || HasUncommittableInput())
		throw agi::InvalidInputException(_("Subtitle state changed while reading the clipboard; no rows were pasted"));
	if (!document.PasteLines(data))
		return false;
	SetActivity(Tr("Pasted rows before the active line. Undo restores the previous selection."));
	RefreshRows(true);
	return true;
}

void EditorWindow::ShowShiftTimes() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	shift_times_dialog = std::make_unique<ShiftTimesDialog>([this](ShiftTimesSettings const& settings, agi::vfr::Framerate const& fps) {
		if (loader.IsLoading() || !document.HasDocument() || HasUncommittableInput())
			throw agi::InvalidInputException(_("Subtitle state is not ready for Shift Times"));
		auto const result = document.ShiftTimes(settings, fps);
		shift_times_dialog->SaveHistory(agi::fs::PathToString(document.Path().filename()), result);
		if (result.committed)
			RefreshRows(true); }, [this] { RefreshState(); }, [this](std::exception_ptr error) { if (report_error) report_error(error); });
	shift_times_dialog->UpdateContext(!document.SelectedRows().empty(), TimingFramerate());
	shift_times_dialog->Show(window);
}
void EditorWindow::ApplyVideoProperties(VideoPropertyUpdateInput const& input, VideoPropertyUpdatePlan const& plan, presentation::Revision expected_revision) {
	if (loader.IsLoading() || (plan.resample_mode && HasPendingEdits()))
		throw agi::InvalidInputException(_("Commit or discard pending subtitle edits before resampling to the video resolution"));
	if (document.ApplyVideoProperties(input, plan, expected_revision) && plan.resample_mode)
		RefreshRows(true);
}

void EditorWindow::ShowResample() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	ExecuteCommand("video/stop");
	auto const expected_revision = document.Revision();
	auto const expected_video = video_resolution ? video_resolution() : std::nullopt;
	if (HasLayoutResSensitiveTags(*document.ReadOnlyFile())) {
		auto answer = interactions->Request({.title = _("LayoutRes-dependent tags detected"),
											 .message = _("This script contains \\frx, \\fry, or \\be tags whose rendering depends on the LayoutRes headers. Changing the resolution may alter their appearance in ways that cannot be automatically corrected.\n\nContinue anyway?"),
											 .buttons = agi::InteractionButtons::YesNo,
											 .icon = agi::InteractionIcon::Warning});
		if (answer != agi::InteractionResult::Yes)
			return;
	}
	if (document.Revision() != expected_revision || loader.IsLoading() || (video_resolution ? video_resolution() : std::nullopt) != expected_video)
		throw agi::InvalidInputException(_("Subtitle or video state changed while choosing resample settings; no subtitles were changed"));
	auto reference = BuildResampleDialogReference(*document.ReadOnlyFile(), nullptr);
	if (expected_video) {
		reference.has_video = true;
		reference.video_w = expected_video->width;
		reference.video_h = expected_video->height;
		reference.video_matrix = MatrixFromString(expected_video->source_matrix);
	}
	resample_dialog = std::make_unique<ResampleDialog>(reference, [this, weak = activation.GetLifetime(), expected_revision, expected_video](std::optional<ResampleSettings> result) {
		if (weak.expired())
			return;
		if (!result) {
			RefreshState();
			return;
		}
		RunAction([&] {
			if (document.Revision() != expected_revision || loader.IsLoading() || HasUncommittableInput() || (video_resolution ? video_resolution() : std::nullopt) != expected_video)
				throw agi::InvalidInputException(_("Subtitle or video state changed while choosing resample settings; no subtitles were changed"));
			if (document.ResampleResolution(*result, expected_revision))
				RefreshRows(true);
			else
				RefreshState();
		});
	});
	resample_dialog->Show(window);
}
void EditorWindow::ShowFontPortabilityAudit(int filter) {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput() || HasDraft())
		return;
	font_portability_audit_dialog = std::make_unique<FontPortabilityAuditDialog>(document, static_cast<FontPortabilityAuditFilter>(filter), [this] { return !loader.IsLoading() && document.HasDocument() && !HasUncommittableInput() && !HasDraft(); }, [this] { RefreshState(); });
	font_portability_audit_dialog->Show(window);
}

void EditorWindow::ShowFontCollector() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	font_collector_dialog = std::make_unique<FontCollectorDialog>(std::make_shared<AssFile>(*document.ReadOnlyFile()), document.Path(), [this] { RefreshState(); });
	font_collector_dialog->Show(window);
}

void EditorWindow::ShowFontUsageInventory() {
	if (loader.IsLoading() || CommandsBlocked())
		return;
	if (!font_usage_inventory_dialog)
		font_usage_inventory_dialog = std::make_unique<FontUsageInventoryDialog>(report_error);
	font_usage_inventory_dialog->Show(window);
}

bool EditorWindow::ExecuteTranslationHostCommand(std::string const& name, bool repeat) {
	if (name != "edit/undo" && name != "edit/redo" && name != "subtitle/save" && name != "edit/line/delete" && name != "edit/line/duplicate" && name != "app/toggle/global_hotkeys")
		return false;
	if (repeat || !activation.IsActive() || loader.IsLoading() || !translation_assistant || !translation_assistant->IsOpen())
		return true;
	if (name == "edit/undo")
		Undo();
	else if (name == "edit/redo")
		Redo();
	else if (name == "edit/line/delete")
		DeleteSelectedLines();
	else if (name == "edit/line/duplicate")
		DuplicateSelectedLines();
	else if (name == "subtitle/save") {
		if (document.CanSave() && !HasUncommittableInput())
			Save();
	}
	else {
		OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(!OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool());
		RefreshState();
	}
	return true;
}

void EditorWindow::ShowTranslationAssistant() {
	if (loader.IsLoading() || !document.ActiveLine() || CommandsBlocked() || HasUncommittableInput())
		return;
	if (HasDraft() && !ApplyDraft(false))
		return;
	if (translation_playback.stop)
		translation_playback.stop();
	translation_assistant = std::make_unique<TranslationAssistantDialog>(document, CreateNotificationSink(window, activation.GetLifetime()), hotkeys, translation_playback, [this] { RefreshRows(true); }, [this](std::string const& name, bool repeat) { return ExecuteTranslationHostCommand(name, repeat); });
	translation_assistant->Show(window);
	RefreshState();
}

void EditorWindow::ShowTimingProcessor() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	if (HasDraft())
		ApplyDraft(false);
	ExecuteCommand("video/stop");
	auto const expected_revision = document.Revision();
	auto const reference = timing_processor_reference ? timing_processor_reference() : TimingProcessorReference{};
	timing_processor_dialog = std::make_unique<TimingProcessorDialog>(document.ReadOnlyFile()->GetStyles(), reference, [this, weak = activation.GetLifetime(), expected_revision, reference](TimingProcessorSettings const& settings) {
			if (weak.expired())
				throw agi::InvalidInputException(_("The subtitle editor is no longer available; no subtitles were changed"));
			auto current = timing_processor_reference ? timing_processor_reference() : TimingProcessorReference{};
			if (loader.IsLoading() || HasUncommittableInput() || current.source_generation != reference.source_generation)
				throw agi::InvalidInputException(_("Subtitle or video state changed while choosing timing settings; no subtitles were changed"));
			document.ProcessTiming(settings, reference, expected_revision); }, [this, weak = activation.GetLifetime(), expected_revision] {
			if (weak.expired())
				return;
			if (document.Revision() != expected_revision)
				RefreshRows(true);
			else
				RefreshState(); });
	timing_processor_dialog->Show(window);
}

void EditorWindow::SetStylingAssistantMedia(std::function<StylingAssistantMedia()> factory) {
	if (!factory)
		styling_assistant_dialog.reset();
	styling_media = std::move(factory);
}
void EditorWindow::ShowStylingAssistant() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked())
		return;
	if (!styling_assistant_dialog || !styling_assistant_dialog->IsOpen())
		styling_assistant_dialog = std::make_unique<StylingAssistantDialog>(document, hotkeys, styling_media ? styling_media() : StylingAssistantMedia{}, [this](auto const& name) { return ExecuteCommand(name); }, [this] { return !loader.IsLoading() && !CommandsBlocked() && !HasUncommittableInput() && document.ActiveLine() && document.ActiveLine()->Id == initial_line_id; }, [this] {
			if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput() || !document.ActiveLine() || document.ActiveLine()->Id != initial_line_id)
				return false;
			ApplyDraft(false);
			return !timing_draft && !HasUncommittableInput(); }, [this](bool changed_active) {
			if (changed_active)
				RefreshRows(true);
			else {
				refreshing_rows = true;
				auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
				grid->RefreshRows(false);
				RefreshState();
			} });
	styling_assistant_dialog->Show(window);
}

void EditorWindow::ShowSearchReplace(bool replace) {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	ExecuteCommand("video/stop");
	if (!search_replace_dialog)
		search_replace_dialog = std::make_unique<SearchReplaceDialog>(document, CreateNotificationSink(window, activation.GetLifetime()), [this] { RefreshRows(true); }, [this] {
			if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput()) return false;
			ApplyDraft();
			return true; });
	search_replace_dialog->Show(window, replace);
}

void EditorWindow::SearchLast(bool all) {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	ExecuteCommand("video/stop");
	if (!search_replace_dialog || !search_replace_dialog->ExecuteLast(all ? SearchOperation::FindAll : SearchOperation::FindNext))
		ShowSearchReplace(false);
}

void EditorWindow::SetDiscordStatusProvider(std::function<std::string()> provider) {
	discord_status_provider = std::move(provider);
	if (preferences_dialog)
		preferences_dialog->SetDiscordStatusProvider(discord_status_provider);
}

void EditorWindow::ShowLanguage() {
	if (!config::opt || CommandsBlocked())
		return;
	auto languages = BuildGacuiRuntimeLocaleHost().get_available_languages();
	auto const& configured = OPT_GET("App/Language")->GetString();
	auto current = std::ranges::find(languages, configured);
	if (current == languages.end())
		current = std::ranges::find(languages, "en_US");
	agi::SingleChoiceInteractionRequest request;
	request.title = _("Language");
	request.message = _("Please choose a language. The change will take effect the next time you start Aegisub.");
	request.choices = languages;
	request.default_choice = static_cast<int>(std::distance(languages.begin(), current));
	request.request_id = "locale_choice.ui_language";
	language_dialog = std::make_unique<SingleChoiceDialog>(request, [this, languages = std::move(languages)](std::optional<int> selection) {
		if (selection)
			OPT_SET("App/Language")->SetString(languages.at(static_cast<std::size_t>(*selection)));
		NotifyCommandChanged();
	});
	language_dialog->Show(window);
}

void EditorWindow::ShowPreferences() {
	if (CommandsBlocked())
		return;
	auto catalog = workspace_command_labels ? workspace_command_labels() : std::map<std::string, std::string>{};
	for (auto const& [name, entry] : commands)
		catalog[name] = ToUtf8(entry.display_name);
	std::map<std::string, std::string> descriptions;
	for (auto const& [name, label] : catalog) {
		auto help_name = name.starts_with("video/ar/") ? "video/aspect/" + name.substr(9) : name;
		if (auto help = agi::CommandHelp(help_name); !help.empty())
			descriptions[name] = _(std::string(help));
	}
	if (hotkeys)
		for (auto const& [name, combo] : hotkeys->GetHotkeyMap())
			if (auto help = agi::CommandHelp(name); !help.empty())
				descriptions[name] = _(std::string(help));
	descriptions["gacui/edit/apply"] = _("Apply pending edits to the current subtitle line");
	descriptions["gacui/edit/discard"] = _("Discard pending edits to the current subtitle line");
	descriptions["gacui/edit/block/left"] = _("Move the ASS override, comment or escape block at the body caret one step left");
	descriptions["gacui/edit/block/right"] = _("Move the ASS override, comment or escape block at the body caret one step right");
	descriptions["gacui/subtitle/cancel-load"] = _("Cancel loading the subtitle file");
	descriptions["gacui/tool/check-fonts"] = _("Check fonts used by the subtitle document");
	descriptions["gacui/audio/cancel-open"] = _("Cancel opening the audio file");
	descriptions["gacui/audio/fit-selection"] = _("Zoom the audio display to fit the current selection");
	descriptions["gacui/audio/pan-left"] = _("Scroll the audio display left");
	descriptions["gacui/audio/pan-right"] = _("Scroll the audio display right");
	descriptions["gacui/audio/play-applied-line"] = _("Play the audio for the subtitle line's applied timing");
	descriptions["gacui/audio/zoom-in"] = _("Zoom in on the audio display");
	descriptions["gacui/audio/zoom-out"] = _("Zoom out on the audio display");
	descriptions["gacui/video/cancel-open"] = _("Cancel opening the video file");
	if (workspace_command_descriptions)
		for (auto const& [name, help] : workspace_command_descriptions())
			if (!help.empty())
				descriptions[name] = _(help);
	if (!preferences_dialog) {
		preferences_dialog = std::make_unique<PreferencesDialog>(uses_skia_audio, [this] { NotifyCommandChanged(); }, hotkeys);
		preferences_dialog->GetWindow()->WindowClosed.AttachLambda([this, weak = activation.GetLifetime()](GuiGraphicsComposition *, GuiEventArgs&) {
			agi::ui::MainAsyncIfAlive(weak, [this] { NotifyCommandChanged(); });
		});
	}
	preferences_dialog->SetDiscordStatusProvider(discord_status_provider);
	preferences_dialog->SetCommandLabels(std::move(catalog));
	preferences_dialog->SetCommandDescriptions(std::move(descriptions));
	preferences_dialog->Show(window);
}

void EditorWindow::ShowSpellChecker() {
	if (loader.IsLoading() || !document.ActiveLine() || CommandsBlocked() || HasUncommittableInput())
		return;
	if (HasDraft())
		ApplyDraft(false);
	if (HasDraft() || HasUncommittableInput())
		return;
	if (!spell_checker_dialog || !spell_checker_dialog->IsOpen())
		spell_checker_dialog = std::make_unique<SpellCheckerDialog>(document, CreateNotificationSink(window, activation.GetLifetime()), [this] {
			if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput())
				return false;
			if (HasDraft())
				ApplyDraft(false);
			return !HasDraft() && !HasUncommittableInput(); }, [this](bool reload_owner) {
			if (reload_owner || (document.ActiveLine() && document.ActiveLine()->Id != initial_line_id)) {
				RefreshRows(true);
				return;
			}
			refreshing_rows = true;
			auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
			grid->RefreshRows(true);
			before_selection = document.TextSelection();
			RestoreTextSelection(before_selection);
			RefreshState(); });
	spell_checker_dialog->Show(window);
}

void EditorWindow::ShowLogViewer() {
	if (!log_viewer_dialog || !log_viewer_dialog->IsOpen())
		log_viewer_dialog = std::make_unique<LogViewerDialog>(report_error);
	log_viewer_dialog->Show(window);
}

void EditorWindow::ShowSelectLines() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked())
		return;
	if (!select_lines_dialog || !select_lines_dialog->IsOpen()) {
		select_lines_dialog = std::make_unique<SelectLinesDialog>(document, CreateNotificationSink(window, activation.GetLifetime()), [this](std::string const& message, bool active_changed) {
			SetActivity(ToGac(message));
			if (active_changed)
				RefreshRows(true);
			else {
				refreshing_rows = true;
				auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
				grid->RefreshRows(false);
				RefreshState(false);
			}
		});
	}
	select_lines_dialog->Show(window);
}

void EditorWindow::SelectVisibleLines() {
	if (stop_video)
		stop_video();
	auto frame = displayed_video ? displayed_video() : std::nullopt;
	if (!frame || frame->opening || frame->frame < 0 || !frame->timecodes || !frame->timecodes->IsLoaded())
		return;
	auto const active_row = document.ActiveRow();
	document.SelectVisibleLines(frame->frame, *frame->timecodes);
	if (document.ActiveRow() != active_row)
		RefreshRows(true);
	else {
		refreshing_rows = true;
		auto reset = agi::make_scope_exit([&] { refreshing_rows = false; });
		grid->RefreshRows(false);
		RefreshState(false);
	}
}

void EditorWindow::CycleTagHiding() {
	auto const mode = (OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() + 1) % 3;
	OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(mode);
	const std::array messages{
		Tr("ASS Override Tag mode set to show full tags."),
		Tr("ASS Override Tag mode set to simplify tags."),
		Tr("ASS Override Tag mode set to hide tags.")};
	SetActivity(messages.at(static_cast<std::size_t>(mode)));
	RefreshState(false);
}

void EditorWindow::ShowKaraokeCopier() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	if (HasDraft())
		ApplyDraft();
	auto const expected_revision = document.Revision();
	karaoke_copier_dialog = std::make_unique<KaraokeCopierDialog>(*document.ReadOnlyFile(), [this, expected_revision](std::vector<std::pair<int, std::string>> const& edits) {
			if (loader.IsLoading())
				throw agi::InvalidInputException(_("Subtitle state changed while copying karaoke timing; no subtitles were changed"));
			if (document.ApplyKaraokeCopier(edits, expected_revision))
				RefreshRows(true); }, [this] { RefreshState(); });
	karaoke_copier_dialog->Show(window);
}

void EditorWindow::ShowAttachmentManager() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked() || HasUncommittableInput())
		return;
	if (HasDraft())
		ApplyDraft(false);
	ExecuteCommand("video/stop");
	attachment_manager_dialog = std::make_unique<AttachmentManagerDialog>(document, [this] { RefreshState(); FocusBody(); }, [this](bool redo) { if (redo) Redo(); else Undo(); });
	attachment_manager_dialog->Show(window);
}

bool EditorWindow::CanStartAutomationExport() const {
	return document.HasDocument() && ReadyForExternalFilePrompt();
}

void EditorWindow::ShowExport() {
	if (!CanStartAutomationExport())
		return;
	ExecuteCommand("video/stop");
	auto const *current = timecodes ? timecodes() : nullptr;
	auto fps = current ? *current : agi::vfr::Framerate{};
	auto video_fps = export_video_fps ? export_video_fps() : fps;
	AutomationExportContext automation;
	try {
		if (automation_export)
			automation = automation_export();
	}
	catch (agi::UserCancelException const&) {
		return;
	}
	auto settings = BuildExportSettings(*document.ReadOnlyFile(), fps, video_fps, automation.filters);
	export_dialog = std::make_unique<ExportDialog>(std::move(settings), fps, [this]() {
			if (loader.IsLoading() || !document.HasDocument() || HasUncommittableInput())
				throw agi::InvalidInputException(_("Complete or correct editor input before exporting"));
			ApplyDraft();
			return std::make_shared<AssFile>(*document.ReadOnlyFile()); }, [this](ExportSettings const& settings, bool attempted) { document.SetExportPreferences(ExportFilterPreferences(settings), attempted ? std::optional(settings.encoding) : std::nullopt); document.SetAutomationSettings(settings.automation_settings); }, [this, weak = activation.GetLifetime()] { if (!weak.expired()) RefreshState(); }, std::move(automation));
	export_dialog->Show(window);
}

void EditorWindow::ShowSubtitleProperties() {
	if (loader.IsLoading() || !document.HasDocument() || CommandsBlocked())
		return;
	ExecuteCommand("video/stop");
	auto const revision = document.Revision();
	auto const video = video_resolution ? video_resolution() : std::nullopt;
	subtitle_properties_dialog = std::make_unique<SubtitlePropertiesDialog>(*document.ReadOnlyFile(),
																			video ? std::optional(std::pair{video->width, video->height}) : std::nullopt,
																			[this, weak = activation.GetLifetime(), revision, video](std::optional<SubtitleScriptProperties> properties) {
																				if (weak.expired())
																					return;
																				if (!properties) {
																					RefreshState();
																					return;
																				}
																				RunAction([&] {
																					if (document.Revision() != revision || loader.IsLoading() || (video_resolution ? video_resolution() : std::nullopt) != video)
																						throw agi::InvalidInputException(_("Subtitle state changed while editing properties; no properties were changed"));
																					document.ApplyScriptProperties(*properties);
																					RefreshState();
																				});
																			});
	subtitle_properties_dialog->Show(window);
}

bool EditorWindow::PasteOverLines() {
	if (loader.IsLoading() || HasUncommittableInput() || document.SelectedRows().empty() ||
		(paste_over_dialog && paste_over_dialog->IsOpen()))
		return false;
	auto const revision = document.Revision();
	auto require_intent = [this, revision] {
		if (document.Revision() != revision || loader.IsLoading() || HasUncommittableInput())
			throw agi::InvalidInputException(_("Subtitle state changed while choosing Paste Over; no rows were replaced"));
	};
	auto data = clipboard->Read();
	require_intent();
	auto const count = subtitle_clipboard::CountPasteLines(data);
	auto const plan = document.PreviewPasteOver(count);
	if (plan.targets.empty())
		return false;
	if (plan.requires_confirmation) {
		auto message = FormatTr("Clipboard line count: {}\nAvailable target line count: {}\n\n", count, plan.available_count) +
					   (count > plan.available_count
							? _("Continue to paste over the available target lines and ignore the remaining clipboard content?")
							: _("Continue to paste over selected lines until the clipboard is exhausted and leave the rest unchanged?"));
		if (interactions->Request({.title = _("Paste Lines Over"), .message = std::move(message), .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Warning}) != agi::InteractionResult::Yes)
			return false;
		require_intent();
	}
	auto initial = paste_over_policy::NormalizeFields(OPT_GET("Tool/Paste Lines Over/Fields")->GetListBool());
	paste_over_dialog = std::make_unique<PasteOverDialog>(initial,
														  [this, weak = activation.GetLifetime(), revision, data = std::move(data)](std::optional<std::vector<bool>> fields) {
															  if (weak.expired() || !fields)
																  return;
															  RunAction([&] {
																  if (document.Revision() != revision || loader.IsLoading() || HasUncommittableInput())
																	  throw agi::InvalidInputException(_("Subtitle state changed while choosing Paste Over; no rows were replaced"));
																  bool const changed = document.PasteOverLines(data, *fields);
																  OPT_SET("Tool/Paste Lines Over/Fields")->SetListBool(*fields);
																  SetActivity(changed ? Tr("Pasted selected fields over existing rows. Undo restores the previous values.")
																					  : Tr("Paste Over did not change any selected fields."));
																  if (changed)
																	  RefreshRows(false);
																  else
																	  RefreshState();
															  });
														  });
	paste_over_dialog->Show(window);
	return true;
}

bool EditorWindow::MoveSelectedLines(bool up) {
	if (loader.IsLoading() || HasUncommittableInput() || !document.MoveSelectedLines(up))
		return false;
	SetActivity(up ? Tr("Moved selected lines up.") : Tr("Moved selected lines down."));
	RefreshRows(true);
	return true;
}

bool EditorWindow::SortLines(SubtitleSortKey key, bool selected_only) {
	if (loader.IsLoading() || HasDraft() || HasUncommittableInput() || !document.SortLines(key, selected_only))
		return false;
	SetActivity(selected_only ? Tr("Sorted each selected block; unselected lines stay in place.") : Tr("Sorted all lines."));
	RefreshRows(true);
	return true;
}

bool EditorWindow::ApplyFold(SubtitleFoldAction action, std::optional<int> source_row) {
	if (loader.IsLoading() || CommandsBlocked() || HasUncommittableInput() || !document.CanFold(action, source_row))
		return false;
	int const active_id = document.ActiveLine() ? document.ActiveLine()->Id : -1;
	if (!document.ApplyFold(action, source_row))
		return false;
	auto const previous_refresh = refreshing_rows;
	refreshing_rows = true;
	auto restore = agi::make_scope_exit([this, previous_refresh] { refreshing_rows = previous_refresh; });
	grid->RefreshRows(true);
	if (!document.ActiveLine() || document.ActiveLine()->Id != active_id)
		LoadEditor();
	RefreshState();
	return true;
}

bool EditorWindow::CheckFonts() {
	if (!activation.IsActive() || !window.GetEnabled() || loader.IsLoading() || HasUncommittableInput() || !document.HasDocument())
		return false;
	// Core font resolution may be slow. It receives only a detached snapshot;
	// the worker never borrows the live document, selection, editor or history.
	auto snapshot = std::make_shared<AssFile>(*document.ReadOnlyFile());
	auto runner = background_runners->Create(_("Check fonts"), _("Checking fonts used by the applied document."));
	try {
		runner->Run([snapshot = std::move(snapshot)](agi::ProgressSink *sink) { RunFontCheck(*snapshot, *sink); });
	}
	catch (agi::UserCancelException const&) {
		SetActivity(Tr("Font check cancelled; subtitles are unchanged."));
		RefreshState();
		return false;
	}
	SetActivity(Tr("Font check finished; subtitles are unchanged. No fonts were copied."));
	RefreshState();
	return true;
}

bool EditorWindow::OpenStyleManager(FontFamilySelectionModel model) {
	if (CommandsBlocked() || loader.IsLoading() || !document.HasDocument())
		return false;
	if (style_manager_dialog && style_manager_dialog->IsOpen()) {
		style_manager_dialog->Show(window);
		return true;
	}
	style_manager_dialog = std::make_unique<StyleManagerDialog>(document, std::move(model), nullptr, nullptr, nullptr,
																[this, weak = activation.GetLifetime()] {
																	if (weak.expired() || !style_manager_dialog)
																		return;
																	auto *old_instance = style_manager_dialog.get();
																	auto old_lifetime = old_instance->GetLifetime();
																	agi::ui::MainAsyncIfAlive(weak, [this, old_instance, old_lifetime] {
																		if (old_lifetime.expired() || style_manager_dialog.get() != old_instance)
																			return;
																		style_manager_dialog.reset();

																		RefreshState();
																		FocusBody();
																	});
																});
	style_manager_dialog->Show(window);
	return true;
}

void EditorWindow::Open(bool choose_encoding) {
	if (loader.IsLoading() || CommandsBlocked())
		return;
	agi::OpenFileDialogRequest request;
	if (choose_encoding) {
		request.title = _("Open ASS / SSA / SRT / TXT / MicroDVD subtitles with charset");
		request.wildcard = _("ASS / SSA / SRT / TXT / MicroDVD subtitles (*.ass;*.ssa;*.srt;*.txt;*.sub)") + "|*.ass;*.ssa;*.srt;*.txt;*.sub";
	}
	else {
		request.title = _("Open ASS / SSA / SRT / TTXT / TXT / MicroDVD / Matroska subtitles");
		request.wildcard = _("Subtitle files (*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.mkv;*.mka;*.mks)") + "|*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.mkv;*.mka;*.mks";
	}
	OpenPath(files->RequestOpenFile(request), choose_encoding);
}

void EditorWindow::OpenAutosave() {
	if (loader.IsLoading() || CommandsBlocked())
		return;
	auto const revision = document.Revision();
	auto const previous_path = document.Path();
	auto const script_directory = previous_path.empty() ? std::filesystem::current_path() : std::filesystem::absolute(previous_path).parent_path();
	auto paths = *config::path;
	paths.SetToken("?script", script_directory);
	auto directory = [&](char const *option) {
		auto const configured = OPT_GET(option)->GetString();
		return std::filesystem::absolute(configured.empty() ? script_directory : paths.Decode(configured)).lexically_normal();
	};
	auto const backup = directory("Path/Auto/Backup");
	using autosave_recovery::Directory;
	using autosave_recovery::Kind;
	std::array sources{
		Directory{.path = directory("Path/Auto/Save"), .kind = Kind::Autosave, .suffix = ".AUTOSAVE.ass"},
		Directory{.path = backup, .kind = Kind::OriginalBackup, .suffix = ".ORIGINAL.ass"},
		Directory{.path = backup, .kind = Kind::OriginalBackup, .suffix = ".ORIGINAL.srt"},
		Directory{.path = backup, .kind = Kind::OriginalBackup, .suffix = ".ORIGINAL.ttxt"},
		Directory{.path = backup, .kind = Kind::OriginalBackup, .suffix = ".ORIGINAL.txt"},
		Directory{.path = backup, .kind = Kind::OriginalBackup, .suffix = ".ORIGINAL.sub"},
		Directory{.path = std::filesystem::absolute(paths.Decode("?user/recovered")).lexically_normal(), .kind = Kind::Recovered, .suffix = ".ass"}};
	auto catalog = autosave_recovery::Discover(sources);
	try {
		autosave_recovery_dialog = std::make_unique<AutosaveRecoveryDialog>(std::move(catalog), [this, revision, previous_path, weak = activation.GetLifetime()](std::optional<agi::fs::path> selected) {
			if (weak.expired())
				return;
			RunAction([&] {
				if (selected && document.Revision() == revision && document.Path() == previous_path && !loader.IsLoading())
					OpenPath(std::move(*selected));
				RefreshState(false);
			});
		});
		autosave_recovery_dialog->Show(window);
	}
	catch (...) {
		autosave_recovery_dialog.reset();
		throw;
	}
	RefreshState(false);
}

void EditorWindow::OpenPaths(std::vector<agi::fs::path> paths) {
	ChooseInputPath(std::move(paths), [this](std::optional<agi::fs::path> selected) {
		if (selected)
			OpenPath(std::move(*selected));
	});
}

void EditorWindow::ChooseInputPath(std::vector<agi::fs::path> paths, std::function<void(std::optional<agi::fs::path>)> completed, std::optional<std::string> message) {
	if (paths.empty() || loader.IsLoading() || CommandsBlocked()) {
		if (completed)
			completed({});
		return;
	}
	for (auto& path : paths) {
		if (path.empty())
			throw std::invalid_argument(_("Cannot open an empty subtitle file path."));
		path = std::filesystem::absolute(path).lexically_normal();
	}
	if (paths.size() == 1) {
		if (completed)
			completed(std::move(paths.front()));
		return;
	}
	auto const revision = document.Revision();
	auto const previous_path = document.Path();
	agi::SingleChoiceInteractionRequest request;
	request.title = _("Open subtitle file");
	request.message = message ? std::move(*message) : _("Select one subtitle file to open. Other files will not be opened.");
	request.default_choice = 0;
	request.choices.reserve(paths.size());
	auto parent_suffix = [](agi::fs::path const& path, std::size_t depth) {
		auto const parent = path.parent_path();
		agi::fs::path suffix;
		for (auto component = parent.end(); depth && component != parent.begin(); --depth) {
			--component;
			suffix = suffix.empty() ? *component : *component / suffix;
		}
		return suffix;
	};
	for (auto const& path : paths) {
		auto const name = path.filename();
		auto label = agi::fs::PathToString(name.empty() ? path : name);
		auto same_name = [&](auto const& other) { return other != path && other.filename() == name; };
		if (!name.empty() && std::ranges::any_of(paths, same_name)) {
			auto const parent = path.parent_path();
			agi::fs::path suffix;
			std::size_t depth = 0;
			for (auto component = parent.end(); component != parent.begin();) {
				--component;
				suffix = parent_suffix(path, ++depth);
				if (std::ranges::none_of(paths, [&](auto const& other) { return same_name(other) && parent_suffix(other, depth) == suffix; }))
					break;
			}
			label += " — " + agi::fs::PathToString(suffix);
		}
		request.choices.push_back(std::move(label));
	}
	try {
		input_choice = std::make_unique<SingleChoiceDialog>(request, [this, paths = std::move(paths), completed = std::move(completed), revision, previous_path, weak = activation.GetLifetime()](std::optional<int> selection) mutable {
			if (weak.expired())
				return;
			RunAction([&] {
				std::optional<agi::fs::path> selected;
				if (selection && *selection >= 0 && std::cmp_less(*selection, paths.size()) &&
					document.Revision() == revision && document.Path() == previous_path && !loader.IsLoading())
					selected = std::move(paths[*selection]);
				RefreshState(false);
				if (completed)
					completed(std::move(selected));
			});
		});
		input_choice->Show(window);
	}
	catch (...) {
		input_choice.reset();
		throw;
	}
	RefreshState(false);
}

void EditorWindow::OpenPath(agi::fs::path path, bool choose_encoding) {
	OpenPathRequest(std::move(path), choose_encoding);
}

void EditorWindow::OpenInputPath(agi::fs::path path, SubtitleInputDestination destination, SubtitleInputCompletion completed) {
	if (destination != SubtitleInputDestination::Main && destination != SubtitleInputDestination::Secondary)
		throw std::invalid_argument("Unknown subtitle input destination");
	auto input = std::make_shared<InputRequest>();
	input->destination = destination;
	input->completed = std::move(completed);
	RunAction([&] { OpenPathRequest(std::move(path), false, input); }, input);
}

void EditorWindow::OpenPathRequest(agi::fs::path path, bool choose_encoding, std::shared_ptr<InputRequest> input) {
	if (path.empty() || loader.IsLoading() || CommandsBlocked()) {
		CompleteInput(input, SubtitleInputOutcome::Cancelled);
		return;
	}
	if ((!input || input->destination == SubtitleInputDestination::Main) && !ConfirmDiscardChanges()) {
		CompleteInput(input, SubtitleInputOutcome::Cancelled);
		return;
	}
	if (input) {
		input->revision = document.Revision();
		input->previous_path = document.Path();
	}
	if (agi::fs::HasExtension(path, "txt")) {
		if (!choose_encoding) {
			ShowTextImportOptions(std::move(path), {}, std::move(input));
			return;
		}
		auto const revision = document.Revision();
		auto const previous_path = document.Path();
		auto choices = agi::charset::GetEncodingsList<std::vector<std::string>>();
		if (choices.empty())
			throw std::logic_error("No supported subtitle encodings are available");
		auto request = charset_choice::BuildRequest(choices);
		try {
			load_choice = std::make_unique<SingleChoiceDialog>(request, [this, path = std::move(path), choices = std::move(choices), input, revision, previous_path, weak = activation.GetLifetime()](std::optional<int> selection) mutable {
				if (weak.expired())
					return;
				RunAction([&] {
					auto encoding = charset_choice::ResolveSelection(choices, selection);
					if (!encoding || encoding->empty()) {
						SetActivity(Tr("Character set selection cancelled; previous document and draft retained."));
						RefreshState(false);
						CompleteInput(input, SubtitleInputOutcome::Cancelled);
						return;
					}
					if (document.Revision() != revision || document.Path() != previous_path || loader.IsLoading()) {
						SetActivity(Tr("Text import skipped because the subtitle document changed; current edits retained."));
						RefreshState(false);
						CompleteInput(input, SubtitleInputOutcome::Stale);
						return;
					}
					ShowTextImportOptions(std::move(path), std::move(*encoding), input);
				},
						  input);
			});
			load_choice->Show(window);
		}
		catch (...) {
			load_choice.reset();
			throw;
		}
		RefreshState(false);
		return;
	}
	BeginOpenPath(std::move(path), {}, choose_encoding ? SubtitleLoader::EncodingMode::Prompt : SubtitleLoader::EncodingMode::FormatDefault, {}, SubtitleAdoptionPolicy::OrdinaryOpen, {}, std::move(input));
}

void EditorWindow::ShowTextImportOptions(agi::fs::path path, std::string selected_encoding, std::shared_ptr<InputRequest> input) {
	auto const revision = document.Revision();
	auto const previous_path = document.Path();
	auto const encoding_mode = selected_encoding.empty() ? SubtitleLoader::EncodingMode::FormatDefault : SubtitleLoader::EncodingMode::Selected;
	try {
		text_import_options = std::make_unique<TextImportOptionsDialog>([this, path = std::move(path), selected_encoding = std::move(selected_encoding), input, encoding_mode, revision, previous_path, weak = activation.GetLifetime()](bool accepted) mutable {
			if (weak.expired())
				return;
			RunAction([&] {
				if (!accepted) {
					SetActivity(Tr("Text import cancelled; previous document and draft retained."));
					RefreshState(false);
					CompleteInput(input, SubtitleInputOutcome::Cancelled);
					return;
				}
				if (document.Revision() != revision || document.Path() != previous_path || loader.IsLoading()) {
					SetActivity(Tr("Text import skipped because the subtitle document changed; current edits retained."));
					RefreshState(false);
					CompleteInput(input, SubtitleInputOutcome::Stale);
					return;
				}
				BeginOpenPath(std::move(path), CaptureTXTImportSettings(), encoding_mode, std::move(selected_encoding), SubtitleAdoptionPolicy::OrdinaryOpen, {}, input);
			},
					  input);
		});
		text_import_options->Show(window);
	}
	catch (...) {
		text_import_options.reset();
		throw;
	}
	RefreshState(false);
}

SubtitleLoader::ChoiceSinkFactory EditorWindow::LoadChoices() {
	return [this, weak = activation.GetLifetime()](std::stop_token stop) {
		return CreateWorkerSingleChoiceSink(std::move(stop), weak, [this](agi::SingleChoiceInteractionRequest const& request, auto reply) {
			try {
				load_choice = std::make_unique<SingleChoiceDialog>(request, std::move(reply));
				load_choice->Show(window);
			}
			catch (...) {
				load_choice.reset();
				throw;
			}
		});
	};
}

SubtitleLoader::RunnerFactory EditorWindow::LoadRunners() {
	return [runners = background_runners, weak = activation.GetLifetime()](std::stop_token stop) {
		return CreateWorkerBackgroundRunnerFactory(runners, std::move(stop), weak);
	};
}

void EditorWindow::OpenSubtitlesFromVideo(agi::fs::path path, std::function<bool()> source_current) {
	if (!source_current || !IsMatroskaSubtitlePath(path))
		throw std::invalid_argument("Current-video subtitle intake requires a Matroska source and an identity guard");
	if (!source_current() || loader.IsLoading() || CommandsBlocked() || !ConfirmDiscardChanges())
		return;
	if (!source_current()) {
		SetActivity(Tr("Video subtitle import skipped because the video changed; current edits retained."));
		RefreshState(false);
		return;
	}
	BeginOpenPath(std::move(path), {}, SubtitleLoader::EncodingMode::FormatDefault, {}, SubtitleAdoptionPolicy::CurrentVideo, std::move(source_current));
}

void EditorWindow::AdoptLoadedDocument(SubtitleDocument&& loaded, SubtitleAdoptionPolicy policy) {
	if (document_adopt)
		document_adopt(std::move(loaded), policy);
	else
		document.Adopt(std::move(loaded), policy == SubtitleAdoptionPolicy::ExternalReload);
}

void EditorWindow::BeginOpenPath(agi::fs::path path, std::optional<TXTImportSettings> text_import, SubtitleLoader::EncodingMode encoding_mode, std::string selected_encoding, SubtitleAdoptionPolicy policy, std::function<bool()> source_current, std::shared_ptr<InputRequest> input) {
	body_double_click_selection.reset();
	SubtitleImportSettings settings{.text = std::move(text_import)};
	if (agi::fs::HasExtension(path, "sub")) {
		auto const *fps = TimingFramerate();
		settings.microdvd = CaptureMicroDVDImportSettings(fps ? *fps : agi::vfr::Framerate{});
	}
	if (encoding_mode == SubtitleLoader::EncodingMode::FormatDefault && IsMatroskaSubtitlePath(path))
		settings.matroska = CaptureMKVImportSettings();
	cancel_requested = false;
	loader.Start(path, [this, path, policy, input, source_current = std::move(source_current), weak = activation.GetLifetime()](SubtitleLoadResult result) {
		if (weak.expired())
			return;
		RunAction([&] {
			cancel_requested = false;
			bool adopted = false;
			auto outcome = SubtitleInputOutcome::Cancelled;
			std::shared_ptr<SubtitleDocument> secondary;
			if (source_current && !source_current()) {
				SetActivity(Tr("Video subtitle import skipped because the video changed; current edits retained."));
				outcome = SubtitleInputOutcome::Stale;
			}
			else if (input && (document.Revision() != input->revision || document.Path() != input->previous_path)) {
				SetActivity(Tr("Subtitle input skipped because the subtitle document changed; current edits retained."));
				outcome = SubtitleInputOutcome::Stale;
			}
			else if (result.cancelled)
				SetActivity(Tr("Load cancelled; previous document and draft retained."));
			else if (result.error) {
				outcome = SubtitleInputOutcome::Failed;
				SetActivity(Tr("Load failed; previous document and draft retained."));
				try {
					std::rethrow_exception(result.error);
				}
				catch (agi::fs::FileNotFound const&) {
					if (config::mru && (!input || input->destination == SubtitleInputDestination::Main))
						config::mru->Remove("Subtitle", path);
					report_error(result.error);
				}
				catch (...) {
					report_error(result.error);
				}
			}
			else if (input && input->destination == SubtitleInputDestination::Secondary) {
				secondary = std::move(result.document);
				outcome = SubtitleInputOutcome::Completed;
				SetActivity(Tr("Loaded."));
			}
			else {
				BackupLoadedSubtitles(*result.document);
				AdoptLoadedDocument(std::move(*result.document), policy);
				adopted = true;
				outcome = SubtitleInputOutcome::Completed;
				SetActivity(Tr("Loaded."));
				// Line ids are per file, so a replaced document must not inherit the
				// original text captured for the one it replaced.
				initial_line_id = 0;
				grid->RefreshDocument();
				// A replaced document restarts from its format's own default mode.
				SyncTimeDisplayModeFromFile(true);
				if (config::mru)
					config::mru->Add("Subtitle", path);
			}
			RefreshState(adopted);
			CompleteInput(input, outcome, std::move(secondary));
		}, input);
		// Secondary and cancelled loads can leave the primary unchanged after its
		// swatches were cleared while the shared reader was busy.
		QueueBodyColorSwatches(); }, std::move(settings), LoadChoices(), LoadRunners(), encoding_mode, std::move(selected_encoding));
	RefreshState(false);
}

bool EditorWindow::ReadyForExternalFilePrompt() const {
	if (loader.IsLoading() || CommandsBlocked() || updating_editor || native_edit_in_progress || HasUncommittableInput())
		return false;
	if (document.ActiveLine()) {
		if (!ParseMetadataInteger(layer_editor->GetText(), 0, 0x7fffffff))
			return false;
		for (auto *margin : margin_editors)
			if (!ParseMetadataInteger(margin->GetText(), -10000, 10000))
				return false;
		for (auto *control : {actor_editor, effect_editor})
			if (InspectBodyText(control->GetText()) != BodyTextState::Ready)
				return false;
	}
	return true;
}

bool EditorWindow::HasExternalReloadEdits() const {
	return document.IsModified() || HasPendingEdits();
}

bool EditorWindow::HasPendingEdits() const {
	if (HasDraft() || HasUncommittableInput())
		return true;
	auto const *line = document.ActiveLine();
	if (!line)
		return false;
	if (actor_editor->GetText() != ToGac(line->Actor.get()) || effect_editor->GetText() != ToGac(line->Effect.get()) ||
		layer_editor->GetText() != vl::itow(line->Layer))
		return true;
	for (std::size_t index = 0; index < margin_editors.size(); ++index)
		if (margin_editors[index]->GetText() != vl::itow(line->Margin[index]))
			return true;
	return false;
}

void EditorWindow::ReloadExternalFile() {
	if (loader.IsLoading() || document.Path().empty())
		return;
	auto const expected_revision = document.Revision();
	auto const path = document.Path();
	SubtitleImportSettings settings;
	if (agi::fs::HasExtension(path, "sub")) {
		auto const *fps = TimingFramerate();
		settings.microdvd = CaptureMicroDVDImportSettings(fps ? *fps : agi::vfr::Framerate{});
	}
	if (IsMatroskaSubtitlePath(path))
		settings.matroska = CaptureMKVImportSettings();
	cancel_requested = false;
	loader.Start(path, [this, weak = activation.GetLifetime(), expected_revision, path](SubtitleLoadResult result) {
		if (weak.expired())
			return;
		RunAction([&] {
			cancel_requested = false;
			if (result.cancelled)
				SetActivity(Tr("Reload cancelled; previous document and draft retained."));
			else if (result.error) {
				SetActivity(Tr("Reload failed; previous document and draft retained."));
				report_error(result.error);
			}
			else if (document.Revision() != expected_revision || document.Path() != path)
				SetActivity(Tr("Reload skipped because the subtitle document changed; current edits retained."));
			else {
				BackupLoadedSubtitles(*result.document);
				AdoptLoadedDocument(std::move(*result.document), SubtitleAdoptionPolicy::ExternalReload);
				initial_line_id = 0;
				timing_draft = false;
				audio_timing_drafts.clear();
				audio_drag_originals.clear();
				grid->RefreshDocument();
				SyncTimeDisplayModeFromFile(true);
				LoadEditor();
				grid->RestoreFirstVisibleRow(document.ReadOnlyFile()->Properties.scroll_position);
				SetActivity(Tr("Subtitles reloaded from disk."));
			}
			RefreshState(!result.cancelled && !result.error);
		}); }, std::move(settings), LoadChoices(), LoadRunners());
	RefreshState(false);
}

void EditorWindow::CancelLoad() {
	if (!loader.IsLoading())
		return;
	loader.Cancel();
	load_choice.reset();
	cancel_requested = true;
	RefreshState(false);
}

bool EditorWindow::RequestClose() {
	// A posted close is possible even when a modal dialog disables this owner.
	// Do not join producers which could be waiting for the modal UI to finish.
	if (!window.GetEnabled() || (paste_over_dialog && paste_over_dialog->IsOpen()) || (text_import_options && text_import_options->IsOpen()) || (load_choice && load_choice->IsOpen()) || (input_choice && input_choice->IsOpen()) || (autosave_recovery_dialog && autosave_recovery_dialog->IsOpen()))
		return false;
	// Native prompts pump messages. Stop the reader first so no successful
	// completion can replace the document while the close prompt is visible.
	if (loader.IsLoading()) {
		loader.CancelAndWait();
		cancel_requested = true;
	}
	return ConfirmDiscardChanges(true);
}

void EditorWindow::RegisterCommand(std::string name, GuiButton *button, std::function<void()> action, bool grid_only) {
	auto caption = button ? button->GetText() : vl::WString();
	static const std::map<std::string_view, char const *, std::less<>> icon_names{
		{"edit/style/bold", N_("Toggle Bold")},
		{"edit/style/italic", N_("Toggle Italics")},
		{"edit/style/underline", N_("Toggle Underline")},
		{"edit/style/strikeout", N_("Toggle Strikeout")},
		{"edit/font", N_("Font Face")},
		{"edit/color/primary", N_("Primary Color")},
		{"edit/color/secondary", N_("Secondary Color")},
		{"edit/color/outline", N_("Outline Color")},
		{"edit/color/shadow", N_("Shadow Color")},
		{"grid/line/next/create", N_("Next Line")},
	};
	if (!caption.Length()) {
		if (auto found = icon_names.find(name); found != icon_names.end())
			caption = Tr(found->second);
	}
	commands.emplace(std::move(name), CommandEntry{.button = button, .execute = std::move(action), .enabled = {}, .checked = {}, .grid_only = grid_only, .display_name = caption});
}

void EditorWindow::BindCommand(std::string name, GuiButton *button, std::function<void()> action, bool grid_only) {
	RegisterCommand(name, button, std::move(action), grid_only);
	Listen(button->Clicked, [this, name = std::move(name)](GuiGraphicsComposition *, GuiEventArgs&) { ExecuteCommand(name); });
}

void EditorWindow::SetVideoColorPick(std::function<bool(VideoColorPickCallback)> arm, std::function<void()> cancel) {
	video_pick = std::move(arm);
	video_pick_cancel = std::move(cancel);
}

void EditorWindow::BindColorButton(std::string open_command, char const *pick_command, ColorSlot slot, GuiButton *button) {
	// The dialog a single click opens and the pick a double click runs share one
	// button, so neither command may bind the click itself: the gesture owns it.
	RegisterCommand(std::move(open_command), button, [this, slot] { PickColor(slot); });
	RegisterCommand(pick_command, button, [this, slot] { ArmVideoColorPick(slot); });
	SetCommandDisplayName(pick_command, ColorPickModeName(slot));
	auto *receiver = button->GetBoundsComposition()->GetEventReceiver();
	// A press the framework did not pair only retires the swallow debt a rerouted
	// press left, which would otherwise eat the next ordinary click.
	Listen(receiver->mouseDown, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		if (args.button == NativeMouseButton::Left)
			color_click.OnPlainPress();
	});
	Listen(receiver->mouseDoubleClick, [this, pick_command](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		if (args.button != NativeMouseButton::Left || color_click.OnDoublePress(pick_command) != subtitle_edit_box_color_click::Action::RunPick)
			return;
		// The rerouted press stops here. Letting it reach the button would push it
		// again and pull the keyboard back from the video pane, which is what answers
		// the pick's Escape.
		args.handled = true;
		ExecuteCommand(pick_command);
	});
	Listen(button->Clicked, [this, pick_command, slot](GuiGraphicsComposition *, GuiEventArgs&) {
		if (color_click.OnButtonClick(pick_command) != subtitle_edit_box_color_click::Action::DeferOpen)
			return;
		deferred_color_open = slot;
		GetApplication()->DelayExecuteInMainThread([this, weak = activation.GetLifetime()] {
			if (!weak.expired())
				ConfirmPendingColorClick();
		},
												   static_cast<int>(::GetDoubleClickTime()));
	});
}

void EditorWindow::ConfirmPendingColorClick() {
	// A second press either rerouted the click or retired the pending one, and the
	// sequencer knows which. Only an expired window opens the dialog after all.
	if (color_click.OnWindowExpired() != subtitle_edit_box_color_click::Action::OpenDialog)
		return;
	auto const slot = deferred_color_open;
	deferred_color_open = {};
	if (slot) {
		static constexpr std::array open_commands{"edit/color/primary", "edit/color/secondary", "edit/color/outline", "edit/color/shadow"};
		ExecuteCommand(open_commands.at(static_cast<std::size_t>(*slot)));
	}
}

void EditorWindow::ArmVideoColorPick(ColorSlot slot) {
	// The pick writes a tag into the row the button was pressed over, so it needs what
	// the dialog needs. Whether a frame can be read at all is the pane's decision, and
	// the double click that cannot pick is told so rather than left silent.
	if (!video_pick || loader.IsLoading() || !document.ActiveLine() || document.SelectedRows().empty()) {
		SetActivity(Tr("Video color picking needs a loaded video and an active subtitle line."));
		RefreshState();
		return;
	}
	color_pick_target = ColorPickTarget{
		.slot = slot,
		.revision = document.Revision(),
		.active_row = document.ActiveRow(),
		.selected_rows = document.SelectedRows(),
		.selection = document.TextSelection(),
	};
	auto const weak = activation.GetLifetime();
	if (!video_pick([this, weak, slot](VideoColorPickResult const& result) {
			if (!weak.expired())
				RunAction([this, slot, result] { FinishVideoColorPick(slot, result); });
		})) {
		color_pick_target = {};
		SetActivity(Tr("Video color picking needs a loaded video and an active subtitle line."));
		RefreshState();
		return;
	}
	SetActivity({});
	RefreshState();
}

void EditorWindow::FinishVideoColorPick(ColorSlot slot, VideoColorPickResult const& result) {
	// Clear the wait first: the colour write below commits the document, and the
	// commit that invalidates a pick must not invalidate the one that just landed.
	auto const target = color_pick_target;
	color_pick_target = {};
	if (!target)
		return;
	if (!result.sample) {
		SetActivity(result.message.empty() ? vl::WString() : ToGac(result.message));
		// A cancelled pick took the keyboard from the body; hand it back. A failed
		// sample leaves the focus where the pane put it and only says why.
		FocusBody();
		RefreshState();
		return;
	}
	auto const& selection = document.TextSelection();
	bool const moved = document.Revision() != target->revision || document.ActiveRow() != target->active_row ||
					   document.SelectedRows() != target->selected_rows ||
					   selection.insertion_point != target->selection.insertion_point ||
					   selection.selection_start != target->selection.selection_start ||
					   selection.selection_end != target->selection.selection_end;
	if (moved || !document.ApplyColorOverride(slot, result.sample->color)) {
		SetActivity(Tr("Video color pick cancelled: subtitles or video changed meanwhile."));
		RefreshState();
		return;
	}
	ReloadBodyText();
	FocusBody();
	SetActivity(DescribeColorPick(*result.sample));
	RefreshRows(false);
	RefreshState();
}

void EditorWindow::CancelVideoColorPick() {
	// The document moved under a waiting pick. Ending it reports the cancellation and
	// clears the target, so this only hands the request to the pane.
	if (color_pick_target && video_pick_cancel)
		video_pick_cancel();
}

GuiButton *EditorWindow::GetCommandButton(std::string_view name) const {
	auto const command = commands.find(name);
	return command == commands.end() ? nullptr : command->second.button;
}

EditorCommandState EditorWindow::QueryCommand(std::string_view name) const {
	auto found = commands.find(name);
	if (found == commands.end())
		return {};
	auto const& entry = found->second;
	return {.exists = true,
			.enabled = (!entry.button || entry.button->GetEnabled()) && (!entry.enabled || entry.enabled()) && !CommandsBlocked(),
			.checked = entry.checked && entry.checked()};
}

void EditorWindow::SetCommandChangedCallback(std::function<void()> callback) {
	command_changed = std::move(callback);
}

EditorCommandState EditorWindow::QueryCommandButton(std::string_view name) const {
	auto state = QueryCommand(name);
	if (!state.exists && workspace_command_query)
		state = workspace_command_query(name);
	state.enabled = state.enabled && !CommandsBlocked();
	return state;
}

void EditorWindow::UpdateEditorHeightRequest() {
	if (!activation.IsActive() || !editor_height_request)
		return;
	auto extra = show_original ? OriginalRowHeight : 0;
	if (command_buttons_row && command_buttons_row->GetVisible()) {
		auto const margin = command_buttons_row->GetAlignmentToParent();
		extra += command_buttons_row->GetCachedMinSize().y + margin.top + margin.bottom + edit_table->GetCellPadding();
	}
	if (extra != editor_requested_extra_height) {
		editor_requested_extra_height = extra;
		editor_height_request(extra);
	}
}

void EditorWindow::RefreshCommandButtons() {
	if (!activation.IsActive() || !config::opt || !edit_table)
		return;
	auto entries = toolbar::NormalizeCommandButtonCommands(toolbar::LoadCommandButtonCommands(*OPT_GET("Subtitle/Edit Box/Command Buttons/Commands")));
	if (entries != command_buttons_warning_entries) {
		command_buttons_warning_entries = entries;
		if (entries.size() > 64)
			LOG_W("gacui/commands-bar") << "Commands Bar has " << entries.size() << " configured items; showing at most 64 items";
	}
	if (entries.size() > 64)
		entries.resize(64);
	if (command_buttons_rebuild_queued) {
		for (auto const& item : command_buttons)
			item.second->SetEnabled(false);
		return;
	}
	auto labels = workspace_command_labels ? workspace_command_labels() : std::map<std::string, std::string>{};
	for (auto const& [name, entry] : commands)
		labels[name] = ToUtf8(entry.display_name);
	std::vector<std::string> signature;
	for (auto const& entry : entries) {
		auto const [name, custom] = toolbar::ParseCommandEntry(entry);
		auto const label = labels.find(name);
		signature.push_back(entry + "\n" + (label == labels.end() ? name : label->second) + "\n" + (QueryCommandButton(name).exists ? "1" : "0"));
	}
	if (!command_buttons_cell) {
		auto const row = edit_table->GetRows();
		edit_table->SetRowsAndColumns(row + 1, edit_table->GetColumns());
		command_buttons_cell = AddEditorCell(edit_table, static_cast<int>(row), 0);
		edit_table->SetRowOption(row, GuiCellOption::MinSizeOption());
	}
	if (command_buttons_row && signature != command_buttons_signature) {
		for (auto const& item : command_buttons)
			item.second->SetEnabled(false);
		if (!command_buttons_rebuild_queued) {
			command_buttons_rebuild_queued = true;
			agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
				command_buttons_rebuild_queued = false;
				SafeDeleteComposition(std::exchange(command_buttons_row, nullptr));
				RefreshCommandButtons();
			});
		}
		return;
	}
	if (!command_buttons_row) {
		command_buttons.clear();
		command_buttons_signature = std::move(signature);
		command_buttons_row = new GuiFlowComposition;
		command_buttons_row->SetAlignmentToParent(Margin(0, 2, 0, 2));
		command_buttons_row->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
		command_buttons_row->SetRowPadding(2);
		command_buttons_row->SetColumnPadding(2);
		command_buttons_row->CachedMinSizeChanged.AttachLambda([this, weak = activation.GetLifetime()](auto *, auto&) {
			if (!weak.expired())
				UpdateEditorHeightRequest();
		});
		command_buttons_cell->AddChild(command_buttons_row);
		bool separator = false;
		for (auto const& entry : entries) {
			auto const [name, custom] = toolbar::ParseCommandEntry(entry);
			if (name.empty()) {
				separator = true;
				continue;
			}
			if (separator) {
				auto *item = new GuiFlowItemComposition;
				item->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
				command_buttons_row->AddChild(item);
				auto *line = new GuiLabel(theme::ThemeName::Label);
				line->SetText(L"│");
				line->GetBoundsComposition()->SetPreferredMinSize(Size(8, 28));
				item->AddChild(line->GetBoundsComposition());
				separator = false;
			}
			if (!QueryCommandButton(name).exists)
				continue;
			auto label = custom.empty() ? (labels.contains(name) ? labels.at(name) : name) : custom;
			if (custom.empty()) {
				std::string display;
				for (std::size_t i = 0; i < label.size(); ++i) {
					if (label[i] != '&')
						display += label[i];
					else if (i + 1 < label.size() && label[i + 1] == '&') {
						display += '&';
						++i;
					}
				}
				agi::util::strings::trim_inplace(display);
				label = display.empty() ? name : display;
			}
			auto *button = new GuiToolstripButton(theme::ThemeName::ToolstripButton);
			button->SetAutoSelection(false);
			button->SetText(ToGac(label));
			button->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
			button->GetBoundsComposition()->SetPreferredMinSize(Size(0, 28));
			auto *caption = new GuiLabel(theme::ThemeName::Label);
			caption->SetText(ToGac(label));
			caption->GetBoundsComposition()->SetAlignmentToParent(Margin(3, 0, 3, 0));
			caption->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
			button->AddChild(caption);
			auto *help = new GuiLabel(theme::ThemeName::Label);
			help->SetText(ToGac(name));
			InstallTooltip(button, help);
			auto *item = new GuiFlowItemComposition;
			item->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
			command_buttons_row->AddChild(item);
			item->AddChild(button->GetBoundsComposition());
			button->Clicked.AttachLambda([this, name](auto *, auto&) {
				if (!command_buttons_rebuild_queued && QueryCommandButton(name).enabled)
					ExecuteCommand(name);
			});
			command_buttons.emplace_back(name, button);
		}
	}
	bool const visible = OPT_GET("Subtitle/Edit Box/Command Buttons/Enabled")->GetBool();
	command_buttons_row->SetVisible(visible);
	edit_table->SetRowOption(edit_table->GetRows() - 1, visible ? GuiCellOption::MinSizeOption() : GuiCellOption::AbsoluteOption(0));
	for (auto const& [name, button] : command_buttons) {
		auto const state = QueryCommandButton(name);
		button->SetEnabled(state.enabled);
		static_cast<GuiSelectableButton *>(button)->SetSelected(state.checked);
	}
	UpdateEditorHeightRequest();
}

void EditorWindow::NotifyCommandChanged() {
	if (!activation.IsActive())
		return;
	command_update_pending = true;
	if (command_update_depth == 0)
		PublishCommandState();
}

bool EditorWindow::DeferWorkspaceCommandRefresh() {
	if (command_update_depth == 0)
		return false;
	NotifyCommandChanged();
	return true;
}

void EditorWindow::PublishCommandState() {
	command_update_pending = false;
	if (!activation.IsActive())
		return;
	bool const numeric_enabled = !loader.IsLoading() && document.ActiveLine() && !CommandsBlocked();
	for (auto *spinner : {layer_spinner, margin_spinners[0], margin_spinners[1], margin_spinners[2]})
		spinner->SetEnabled(numeric_enabled);
	RefreshSelectionNavigationState();
	RefreshVideoCommandState();
	if (auto command = commands.find("edit/line/split/by_karaoke"); command != commands.end() && command->second.button)
		command->second.button->SetEnabled(CanSplitSelectedLinesByKaraoke());
	if (command_changed)
		command_changed();
	RefreshCommandButtons();
}

bool EditorWindow::ExecuteCommand(std::string const& name) {
	body_double_click_selection.reset();
	auto found = commands.find(name);
	if (found == commands.end())
		return workspace_command && workspace_command(name, false);
	RunAction([&] {
		if (!CommandsBlocked() && before_command)
			RunAction(before_command);
		if (!CommandsBlocked() && (!found->second.button || found->second.button->GetEnabled()) && (!found->second.enabled || found->second.enabled())) {
			SetLastCommand(found->second.display_name);
			RunAction(found->second.execute);
		}
		// Some commands bypass RefreshState and still need a publication.
		NotifyCommandChanged();
	});
	return true;
}

bool EditorWindow::ExecuteShortcutCommand(std::string const& name, NativeWindowKeyInfo const& info, GuiWindow& key_owner) {
	if (CommandsBlocked())
		return true;
	auto const found = commands.find(name);
	if (found == commands.end())
		return false;
	auto const focus = GetKeyboardFocus(key_owner, grid);
	auto *focused_text = GetFocusedDocumentViewer(key_owner);
	if (info.autoRepeatKeyDown || (found->second.grid_only && focus != KeyboardFocus::Grid) ||
		((name == "gacui/edit/block/left" || name == "gacui/edit/block/right") && focused_text != editor) ||
		(name.starts_with("edit/text/") && (!focused_text || focused_text != GetActiveTextEditor())))
		return true;
	return ExecuteCommand(name);
}

bool EditorWindow::CommandsBlocked() const {
	return HasBlockingInteraction() || (external_commands_blocked && external_commands_blocked());
}

bool EditorWindow::HasBlockingInteraction() const {
	return !activation.IsActive() || !window.GetEnabled() ||
		   (text_import_options && text_import_options->IsOpen()) ||
		   (load_choice && load_choice->IsOpen()) ||
		   (input_choice && input_choice->IsOpen()) ||
		   (autosave_recovery_dialog && autosave_recovery_dialog->IsOpen()) ||
		   (karaoke_copier_dialog && karaoke_copier_dialog->IsOpen()) ||
		   (translation_assistant && translation_assistant->IsOpen()) || (shift_times_dialog && shift_times_dialog->IsOpen()) ||
		   (export_dialog && export_dialog->IsOpen()) ||
		   (preferences_dialog && preferences_dialog->IsOpen()) || (language_dialog && language_dialog->IsOpen()) || (paste_over_dialog && paste_over_dialog->IsOpen()) || (color_picker_dialog && color_picker_dialog->IsOpen()) ||
		   (font_picker_dialog && font_picker_dialog->IsOpen()) || (style_editor_dialog && style_editor_dialog->IsOpen()) || (subtitle_properties_dialog && subtitle_properties_dialog->IsOpen()) || (resample_dialog && resample_dialog->IsOpen()) || (font_collector_dialog && font_collector_dialog->IsOpen()) || (font_portability_audit_dialog && font_portability_audit_dialog->IsOpen()) || (timing_processor_dialog && timing_processor_dialog->IsOpen()) || (style_manager_dialog && style_manager_dialog->IsBlockingOwner()) || (attachment_manager_dialog && attachment_manager_dialog->IsOpen());
}

void EditorWindow::SetWorkspaceCommands(std::function<std::string()> key_context,
										std::function<bool(std::string const&, bool)> execute,
										std::function<std::map<std::string, std::string>()> labels,
										std::function<EditorCommandState(std::string_view)> query,
										std::function<std::map<std::string, std::string>()> descriptions,
										std::function<bool(NativeWindowKeyInfo const&)> raw_key) {
	workspace_command_query = std::move(query);
	workspace_command_labels = std::move(labels);
	workspace_command_descriptions = std::move(descriptions);
	workspace_key_context = std::move(key_context);
	workspace_raw_key = std::move(raw_key);
	workspace_command = std::move(execute);
	RefreshCommandButtons();
}

bool EditorWindow::OnKey(NativeWindowKeyInfo const& info) {
	body_double_click_selection.reset();
	suppress_command_char = false;
	if (CommandsBlocked())
		return true;
	if (auto *popup = GetOwnedPopup(window)) {
		if (info.code == VKEY::KEY_ESCAPE && !info.ctrl && !info.alt && !info.shift && !info.osSuper) {
			if (body_spelling_menu && body_spelling_menu->GetOpening())
				HideBodySpellingMenu();
			else
				popup->Hide();
			return true;
		}
		if (info.alt)
			return false;
		// Combo dropdowns also use GuiMenu; retain their own native navigation.
		return !IsFocusedComboPopup(window, popup) || !PreserveControlInput(window, info);
	}
	// The opt-in global timing map precedes printable text preservation. IME
	// process/packet keys have no chord; AltGr and OS chords always stay native.
	if (info.osSuper || (info.ctrl && info.alt))
		return false;
	if (auto handled = OnTimingClipboardKey(info))
		return *handled;
	if (info.code == VKEY::KEY_APPS && !info.ctrl && !info.alt && !info.shift && GetActiveTextEditor() == editor)
		return OnBodyKey(info);
	auto chord = KeyChord(info);
	if (chord.empty())
		return false;
	bool const always = config::opt && OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool();
	auto command = always ? hotkeys->ScanExact("Always", chord) : std::string{};
	bool const explicit_always = !command.empty();
	if (!explicit_always && workspace_raw_key && workspace_raw_key(info))
		return true;
	auto *focused_document = GetActiveTextEditor();
	bool const foreign_document = focused_document && focused_document != editor;
	if (!explicit_always && foreign_document &&
		(PreserveTextInput(info) || info.code == VKEY::KEY_TAB ||
		 (info.ctrl && !info.alt && (info.code == VKEY::KEY_Z || info.code == VKEY::KEY_Y))))
		return false;
	if (!explicit_always && OnTimingKey(info))
		return true;
	auto const focus = GetKeyboardFocus(window, grid);
	bool const body_focused = focused_document == editor;
	if (!explicit_always && body_focused && OnBodyKey(info))
		return true;
	if (!explicit_always && body_focused && info.code == VKEY::KEY_RETURN && info.shift && !info.ctrl && !info.alt) {
		ReplaceBodySelection("\\N");
		suppress_command_char = true;
		return true;
	}
	bool const body_paste = body_focused && !info.alt &&
							((info.ctrl && !info.shift && info.code == VKEY::KEY_V) ||
							 (!info.ctrl && info.shift && info.code == VKEY::KEY_INSERT));
	if (!explicit_always && body_paste) {
		auto reader = GetCurrentController()->ClipboardService()->ReadClipboard();
		if (reader && reader->ContainsText())
			ReplaceBodySelection(ToUtf8(reader->GetText()));
		return true;
	}
	bool const body_return = info.code == VKEY::KEY_RETURN && !info.ctrl && !info.alt && !info.shift && !info.osSuper &&
							 body_focused;
	if (!explicit_always && !body_return && focus == KeyboardFocus::Text && PreserveTextInput(info))
		return false;
	std::string context = focus == KeyboardFocus::Text && !foreign_document ? "Subtitle Edit Box" : focus == KeyboardFocus::Grid ? "Subtitle Grid"
																																 : "Default";
	if (focus == KeyboardFocus::Other) {
		auto media_context = workspace_key_context ? workspace_key_context() : std::string{};
		if (!media_context.empty())
			context = std::move(media_context);
		else if (!explicit_always && PreserveControlInput(window, info))
			return false;
	}
	if (command.empty() && context.starts_with("Visual "))
		command = hotkeys->ScanExact(context, chord);
	if (command.empty())
		command = hotkeys->Scan(context.starts_with("Visual ") ? "Video" : context, chord, false);
	// Host-only defaults never replace an explicit shared/unsupported match.
	if (command.empty())
		command = hotkeys->ScanExact("GacUI", chord);
	bool const handled = ExecuteShortcutCommand(command, info, window) ||
						 (workspace_command && workspace_command(command, info.autoRepeatKeyDown));
	// GacUI dispatches native Char independently of the consumed KeyDown, so a
	// command that answers a key the text control would have taken as text has to
	// swallow the character phase too. Only Always chords and the body's Enter are
	// recognized here: an ordinary text key stays with the control.
	suppress_command_char = handled && !info.ctrl && !info.alt &&
							((explicit_always && (chord.size() == 1 || chord == "Space" || chord.starts_with("KP_"))) || body_return);
	return handled;
}
}

namespace aegisub::gacui {
bool EditorWindow::OpenStyleEditor(FontFamilySelectionModel const& model, std::shared_ptr<agi::NotificationSink> const& notifications) {
	if (CommandsBlocked() || loader.IsLoading() || HasUncommittableInput())
		return false;
	auto seed = document.ActiveStyle();
	if (!seed)
		return false;
	auto name = seed->name;
	auto revision = document.Revision();
	style_editor_dialog = std::make_unique<StyleEditorDialog>(*seed, model, document.ReadOnlyFile()->GetTransientFonts(), [this, name = std::move(name), revision](AssStyle const& edited) mutable {
			auto owner_lifetime = activation.GetLifetime();
			auto dialog_lifetime = style_editor_dialog->GetLifetime();
			if (document.Revision() != revision)
				throw std::runtime_error(_("The document changed while the style editor was open. Reopen it to edit the current style."));
			auto const& file = *document.ReadOnlyFile();
			auto const *existing = ass_style_resolution::ResolveEventStyle(file, edited.name);
			auto const *original = ass_style_resolution::ResolveEventStyle(file, name);
			if (existing && existing != original)
				throw std::runtime_error(_("There is already a style with this name. Please choose another name."));
			bool rename = false;
			if (name != edited.name && document.HasStyleReferences(name)) {
				auto requester = interactions;
				auto result = requester->Request({.title = _("Update script?"), .message = _("Do you want to change all instances of this style in the script to this new name?"), .buttons = agi::InteractionButtons::YesNoCancel, .icon = agi::InteractionIcon::Question});
				if (result == agi::InteractionResult::Cancel)
					return false;
				if (owner_lifetime.expired() || dialog_lifetime.expired()) return false;
				if (!style_editor_dialog->GetWindow()->GetOpening()) return false;
				if (document.Revision() != revision)
					throw std::runtime_error(_("The document changed while the style editor was open. Reopen it to edit the current style."));
				rename = result == agi::InteractionResult::Yes;
			}
			document.ApplyStyle(name, edited, rename);
		if (owner_lifetime.expired() || dialog_lifetime.expired()) return false;
			name = edited.name;
			revision = document.Revision();
			RefreshRows(false);
			RefreshMetadata();
			RefreshState();
			return true; }, [this, weak = activation.GetLifetime()] {
			if (weak.expired())
				return;
			auto *closing = style_editor_dialog.get();
			auto closing_lifetime = closing->GetLifetime();
			agi::ui::MainAsyncIfAlive(weak, [this, closing, closing_lifetime] {
				if (closing_lifetime.expired() || style_editor_dialog.get() != closing) return;
				style_editor_dialog.reset();
				FocusBody();
				RefreshState();
			}); }, notifications);
	style_editor_dialog->Show(window);
	return true;
}
}
