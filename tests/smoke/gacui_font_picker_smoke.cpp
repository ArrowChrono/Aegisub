#include "gacui_owned_io.h"
#include "gacui_layout_capture.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_attachment.h"
#include "ass_info.h"
#include "ass_style.h"
#include "ass_io_core.h"
#include "font_family_catalog.h"
#include "font_variant_policy.h"
#include "options.h"
#include "ui/gacui/font_picker_dialog.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/runtime_host.h"
#include "app_runtime.h"
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>
#include <array>
#include <fstream>
#include <filesystem>
#include <memory>
#include <map>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
void Require(bool value, char const *message) {
	if (!value)
		throw std::runtime_error(message);
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::vector<std::string> Texts(SubtitleDocument const& doc) {
	std::vector<std::string> values;
	for (auto const& line : doc.ReadOnlyFile()->Events)
		values.push_back(line.Text.get());
	return values;
}
std::string ReadBytes(char const *path) {
	std::ifstream input(path, std::ios::binary);
	Require(input.good(), "Cannot read snapshot artifact");
	return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
void WriteSnapshot(AssFile const& file, std::string const& path) {
	WriteAssFileForCore(&file, path, agi::vfr::Framerate(), "UTF-8", {.write_generator = false, .generator_header = {}, .write_project_garbage = true, .write_ui_state = true, .write_extradata = true});
}
std::vector<std::string> PristineTexts() {
	return {"{\\b650\\i1}你好 🌏\\N日本語, café", "{\\rReset}second 😀 line", "unselected unchanged"};
}
void CheckSnapshot(AssFile const& snapshot, std::vector<std::string> const& expected_text, std::string const& name) {
	auto expected = ReadAssFileForCore("font-fixture.ass", "UTF-8");
	Require(expected_text.size() == 3 && snapshot.Events.size() == 3, "Snapshot event count differs from independent fixture");
	std::size_t index = 0;
	for (auto& line : expected.Events)
		line.Text = expected_text[index++];
	WriteSnapshot(expected, name + "-expected.ass");
	WriteSnapshot(snapshot, name + ".ass");
	Require(ReadBytes((name + ".ass").c_str()) == ReadBytes((name + "-expected.ass").c_str()), "Snapshot lost permanent events, styles, info, project state, extradata or attachment bytes");
	Require(snapshot.next_extradata_id == 8 && snapshot.Extradata.size() == 1 && snapshot.Extradata[0].id == 7 && snapshot.Extradata[0].key == "font.snapshot" && snapshot.Extradata[0].value == "persistent payload", "Snapshot lost extradata identity or allocation state");
	Require(snapshot.Attachments.size() == 1 && snapshot.Attachments[0].GetFileName(true) == "snapshot.bin" && snapshot.Attachments[0].GetEntryData() == "filename: snapshot.bin\r\n!!!!\r\n", "Snapshot lost complete encoded attachment");
	auto const expected_settings = std::map<std::string, std::string>{{"snapshot", "preserved"}};
	Require(expected.Properties.automation_settings == expected_settings && snapshot.Properties.automation_settings == expected_settings, "Fixture or snapshot lost independent automation settings sentinel");
}
FontFamilySelectionModel Catalog() {
	std::vector<FontFamilyRecord> records;
	for (auto const& [id, name] : std::array{std::pair{101u, "Arial"}, std::pair{102u, "Courier New"}, std::pair{103u, "Times New Roman"}}) {
		FontFamilyRecord record;
		record.id = id;
		record.localized_family_name = name;
		record.english_win32_family_name = name;
		record.names = {{.value = name, .locale = "en-US", .kind = FontFamilyNameKind::Win32Family}, {.value = "Shared Alias", .locale = "", .kind = FontFamilyNameKind::Win32Family}};
		std::array<FontVariantOutcome, 4> outcomes{};
		for (std::size_t index = 0; index < outcomes.size(); ++index) {
			bool bold = index == 1 || index == 3, italic = index >= 2;
			outcomes[index] = {.requested_weight = bold ? 700 : 400, .requested_italic = italic, .realized_weight = bold ? 700 : 400, .realized_italic = italic, .role = std::array{FontVariantRole::Regular, FontVariantRole::Bold, FontVariantRole::Italic, FontVariantRole::BoldItalic}[index], .status = FontVariantStatus::Canonical, .entity_token = id * 10 + index + 1};
		}
		record.variant_profile = BuildFontFamilyVariantProfile(outcomes, FontVariantBackend::VsFilterGdi, FontSelectionEvidence::Observed, true);
		records.push_back(std::move(record));
	}
	auto model = BuildFontFamilySelectionModel(std::make_shared<FontFamilyCatalog const>(std::move(records)), true);
	model.vertical_ui_mode = VerticalFontUiMode::CompactToggle;
	FillVerticalCapability(model, {"@Arial", "@Courier New"});
	return model;
}
void Fixture() {
	std::ofstream out("font-fixture.ass", std::ios::binary);
	out << R"([Script Info]
ScriptType: v4.00+
PlayResX: 1280
PlayResY: 720
Title: Unicode snapshot 保留
[Aegisub Project Garbage]
Automation Scripts: $snapshot.lua
Automation Settings snapshot: preserved
Export Filters: snapshot-filter
Export Encoding: UTF-8
Last Style Storage: Snapshot styles
Audio File: snapshot-audio.wav
Video File: snapshot-video.mkv
Timecodes File: snapshot-timecodes.txt
Keyframes File: snapshot-keyframes.txt
Secondary Subtitles File: snapshot-secondary.ass
Video Zoom Percent: 0.75
Scroll Position: 2
Active Line: 1
Video Position: 27
Video AR Mode: 2
Video AR Value: 1.5
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
Style: Reset,Courier New,28,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,-1,0,0,100,100,0,0,1,2,0,2,10,10,10,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:01.00,0:00:04.00,Default,A,0,0,0,,{\b650\i1}你好 🌏\N日本語, café
Dialogue: 1,0:00:01.20,0:00:04.20,Default,B,0,0,0,,{\rReset}second 😀 line
Dialogue: 0,0:00:05.00,0:00:06.00,Default,C,0,0,0,,unselected unchanged
[Graphics]
filename: snapshot.bin
!!!!
[Aegisub Extradata]
Data: 7,font.snapshot,epersistent payload
)";
}
class Scenario {
	std::ofstream report{"font-picker-result.txt"};
	SubtitleDocument document;
	FontFamilySelectionModel model = Catalog();
	std::unique_ptr<GuiWindow> owner;
	std::unique_ptr<FontPickerDialog> picker;
	std::vector<std::string> original;
	int previews = 0, commits = 0, reverts = 0, completions = 0;
	bool completed = false;
	bool close_on_preview = false;
	std::string failure;
	std::optional<FontFaceDialogSelection> accepted;
	std::unique_ptr<AssFile> retained_snapshot;
	aegisub::presentation::Revision preview_committed_revision = 0;
	aegisub::presentation::Revision preview_presentation_revision = 0;
	bool dirty_snapshot_phase = false;
	AppRuntime runtime;
	MainQueue queue{[this](std::exception_ptr const& error) {try{std::rethrow_exception(error);}catch(std::exception const& e){failure=e.what();} }};
	SubtitleDocument editor_document;
	std::unique_ptr<GuiWindow> editor_owner;
	std::unique_ptr<SubtitleLoader> editor_loader;
	std::unique_ptr<EditorWindow> editor_controller;
	SubtitleTextSelection initial_selection{.insertion_point = 10, .selection_start = 10, .selection_end = 10};
	void CheckHistoryClean() { Require(document.IsModified() == dirty_snapshot_phase && document.CanUndo() == dirty_snapshot_phase && !document.CanRedo(), "Preview altered persistent dirty/undo/redo state"); }
	std::unique_ptr<AssFile> CaptureSnapshot(std::vector<std::string> const& expected_text, std::string const& name) {
		auto const revision = document.Revision(), permanent = document.CommittedRevision();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto const selection = document.TextSelection();
		auto const selected = document.SelectedRows();
		auto const active = document.ActiveRow(), anchor = document.AnchorRow();
		auto const texts = Texts(document);
		auto const source_bytes = ReadBytes("font-fixture.ass");
		auto const path = document.Path();
		auto const automation_settings = document.ReadOnlyFile()->Properties.automation_settings;
		auto const next_extradata_id = document.ReadOnlyFile()->next_extradata_id;
		WriteSnapshot(*document.ReadOnlyFile(), name + "-live-before.ass");
		std::vector<int> ids;
		std::vector<AssDialogue const *> addresses;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			ids.push_back(line.Id);
			addresses.push_back(&line);
		}
		auto snapshot = document.CreateSaveSnapshot();
		Require(snapshot && snapshot.get() != document.ReadOnlyFile(), "Save snapshot borrowed the live file");
		CheckSnapshot(*snapshot, expected_text, name);
		Require(document.Revision() == revision && document.CommittedRevision() == permanent && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo, "Snapshot capture/write changed revisions, dirty state or history");
		auto const after = document.TextSelection();
		Require(after.insertion_point == selection.insertion_point && after.selection_start == selection.selection_start && after.selection_end == selection.selection_end && document.SelectedRows() == selected && document.ActiveRow() == active && document.AnchorRow() == anchor, "Snapshot capture/write moved selection or UTF-16 caret");
		Require(Texts(document) == texts && document.Path() == path && ReadBytes("font-fixture.ass") == source_bytes, "Snapshot capture/write changed live text, path or source bytes");
		WriteSnapshot(*document.ReadOnlyFile(), name + "-live-after.ass");
		Require(ReadBytes((name + "-live-before.ass").c_str()) == ReadBytes((name + "-live-after.ass").c_str()), "Snapshot capture/write changed non-text live ASS content");
		Require(document.ReadOnlyFile()->Properties.automation_settings == automation_settings && document.ReadOnlyFile()->next_extradata_id == next_extradata_id, "Snapshot capture/write changed live automation settings or extradata allocation state");
		std::size_t index = 0;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			Require(line.Id == ids[index] && &line == addresses[index], "Snapshot capture replaced live rows or identities");
			++index;
		}
		return snapshot;
	}
	void Later(std::function<void()> action) {
		GetApplication()->DelayExecuteInMainThread([this, action = std::move(action)] {
			try {
				action();
			}
			catch (std::exception const& error) {
				failure = error.what();
				picker.reset();
				owner->Close();
			}
			catch (agi::Exception const& error) {
				failure = error.GetMessage();
				picker.reset();
				owner->Close();
			}
		},
												   80);
	}
	void CheckBounds(GuiWindow& window, GuiGraphicsComposition *composition) {
		window.ForceCalculateSizeImmediately();
		auto bounds = composition->GetGlobalBounds();
		auto client = window.GetClientSize();
		Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y, "Chooser native target lies outside client bounds");
		for (auto *ancestor = composition->GetParent(); ancestor; ancestor = ancestor->GetParent()) {
			auto clip = ancestor->GetGlobalBounds();
			Require(bounds.x1 >= clip.x1 && bounds.y1 >= clip.y1 && bounds.x2 <= clip.x2 && bounds.y2 <= clip.y2, "Chooser native target is clipped by an ancestor");
		}
	}
	void Click(GuiWindow& window, GuiGraphicsComposition *composition) {
		CheckBounds(window, composition);
		auto bounds = composition->GetGlobalBounds();
		smoke::OwnedKeyIo io(window);
		io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
	}
	void Click(GuiGraphicsComposition *composition) { Click(*picker->GetWindow(), composition); }
	void Click(GuiControl *control) { Click(control->GetBoundsComposition()); }
	void Text(GuiSinglelineTextBox *editor, wchar_t const *text) {
		TextInWindow(*picker->GetWindow(), editor, text);
	}
	void TextInWindow(GuiWindow& window, GuiSinglelineTextBox *editor, wchar_t const *text) {
		auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
		Require(writer.Obj() != nullptr, "Fake clipboard writer unavailable");
		writer->SetText(text);
		Require(writer->Submit(), "Fake clipboard fixture rejected");
		editor->SetFocused();
		smoke::OwnedKeyIo io(window);
		io.Run(L"!KeyPress:Ctrl+A");
		io.Run(L"!KeyPress:Ctrl+V");
		queue.Flush();
		if (editor->GetText() != text)
			throw std::runtime_error("Native chooser paste mismatch: " + Narrow(editor->GetText()));
	}
	void DrainPopup(GuiComboBoxListControl *combo) {
		if (auto *native = combo->GetSubMenu()->GetNativeWindow()) {
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			MSG close{};
			for (int count = 0; count < 32 && PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&close);
		}
		queue.Flush();
	}
	GuiWindow *OpenPopup(GuiComboBoxListControl *combo) {
		CheckBounds(*picker->GetWindow(), combo->GetBoundsComposition());
		if (!combo->GetSubMenuOpening()) {
			auto bounds = combo->GetBoundsComposition()->GetGlobalBounds();
			smoke::OwnedKeyIo(*picker->GetWindow()).Run(vl::WString(L"!LeftClick:") + vl::itow(bounds.x2 - 6) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			queue.Flush();
		}
		Require(combo->GetSubMenuOpening(), "Native chooser combo did not open");
		auto *popup = combo->GetSubMenu();
		popup->ForceCalculateSizeImmediately();
		return popup;
	}
	void List(GuiTextList *list, int index) {
		auto *combo = list == picker->GetFamilyList() ? picker->GetFamilyCombo() : picker->GetVariantCombo();
		auto *popup = OpenPopup(combo);
		list->EnsureItemVisible(index);
		popup->ForceCalculateSizeImmediately();
		smoke::FlushOwnedWindowTasks(*popup);
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		popup->ForceCalculateSizeImmediately();
		auto *item = list->GetArranger()->GetVisibleStyle(index);
		Require(item, "Chooser popup list item not realized");
		Click(*popup, item);
		DrainPopup(combo);
		Require(combo->GetSelectedIndex() == index, "Native chooser popup did not select the chosen item");
	}
	void FormMetrics(char const *name) {
		auto& window = *picker->GetWindow();
		window.ForceCalculateSizeImmediately();
		std::ofstream out("font-picker-form-metrics.txt", std::ios::app);
		auto handle = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
		out << name << " dpi=" << GetDpiForWindow(handle) << " client=" << window.GetClientSize().x << ',' << window.GetClientSize().y << '\n';
		for (auto const& [label, control] : std::array<std::pair<char const *, GuiControl *>, 9>{{{"font", picker->GetFontGroup()}, {"family", picker->GetFamilyCombo()}, {"variant", picker->GetVariantCombo()}, {"size", picker->GetSizeEditor()}, {"information", picker->GetInformationGroup()}, {"text", picker->GetInformationControl()}, {"copy", picker->GetButton(FontPickerAction::CopyInformation)}, {"ok", picker->GetButton(FontPickerAction::Accept)}, {"cancel", picker->GetButton(FontPickerAction::Cancel)}}}) {
			if (!control->GetVisible())
				continue;
			CheckBounds(window, control->GetBoundsComposition());
			auto r = control->GetBoundsComposition()->GetGlobalBounds();
			out << label << '=' << r.x1 << ',' << r.y1 << ',' << r.x2 << ',' << r.y2 << '\n';
		}
		auto copy = picker->GetButton(FontPickerAction::CopyInformation)->GetBoundsComposition()->GetGlobalBounds();
		auto info = picker->GetInformationGroup()->GetBoundsComposition()->GetGlobalBounds();
		auto ok = picker->GetButton(FontPickerAction::Accept)->GetBoundsComposition()->GetGlobalBounds();
		Require(copy.y2 < info.y2 && copy.x2 <= info.x2 && ok.y1 > info.y2, "Copy All is not inside the information group above the separate footer");
	}
	void InitialInformationMinimum(FontPickerDialog& dialog, std::string const& name) {
		auto bounds = dialog.GetInformationControl()->GetBoundsComposition()->GetGlobalBounds();
		auto preferred = dialog.GetInformationControl()->GetBoundsComposition()->GetPreferredMinSize();
		auto client = dialog.GetWindow()->GetClientSize();
		std::ofstream("font-information-initial-minimum.txt", std::ios::app) << name << " client=" << client.x << ',' << client.y << " outer=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << " preferred=" << preferred.x << ',' << preferred.y << '\n';
		Require(preferred.y == 130 && bounds.Height() >= preferred.y, "First owned font layout undersized the information minimum");
	}
	void InformationViewport(FontPickerDialog& dialog, std::string const& name) {
		auto& window = *dialog.GetWindow();
		smoke::CaptureAllocation(window, name + ".bmp");
		auto *information = dialog.GetInformationControl();
		auto *container = information->GetContainerComposition();
		auto viewport = container->GetParent()->GetGlobalBounds();
		auto document_bounds = container->GetGlobalBounds();
		Require(information->GetBoundsComposition()->GetGlobalBounds().Height() >= information->GetBoundsComposition()->GetPreferredMinSize().y, "Information field fell below its declared height minimum");
		auto text = information->GetText();
		std::wstring content(text.Buffer(), static_cast<std::size_t>(text.Length()));
		auto begin = content.find(L'\n') + 1;
		auto end = content.find(L'\n', begin);
		Require(begin != 0 && end != std::wstring::npos, "Information viewport fixture lacks a second line");
		if (end > begin && content[end - 1] == L'\r')
			--end;
		auto caret = information->GetCaretBounds(TextPos(1, static_cast<vl::vint>(end - begin)), true);
		std::ofstream metrics("font-information-viewport.txt", std::ios::app);
		metrics << name << " first=" << Narrow(text).substr(0, Narrow(text).find('\n')) << " viewport=" << viewport.x1 << ',' << viewport.y1 << ',' << viewport.x2 << ',' << viewport.y2 << " document=" << document_bounds.x1 << ',' << document_bounds.y1 << ',' << document_bounds.x2 << ',' << document_bounds.y2 << " second-end=" << caret.x1 << ',' << caret.y1 << ',' << caret.x2 << ',' << caret.y2 << '\n';
		Require(container->GetPreferredMinSize().x == viewport.Width(), "Information minimum retained a stale viewport width");
		Require(document_bounds.Width() >= viewport.Width(), "Information document viewport is narrower than the available field");
		Require(caret.Height() > 0, "Information second-line suffix lacks realized text geometry");
		Require(caret.x2 <= document_bounds.Width(), "Information second-line suffix is clipped by its document viewport");
	}
	void Open() {
		preview_committed_revision = document.CommittedRevision();
		preview_presentation_revision = document.Revision();
		Require(document.BeginFontPreview(), "Cannot begin font transaction");
		auto seed = document.EffectiveFontSelectionAtCaret(model);
		Require(seed && seed->effective_weight == 650 && seed->has_explicit_weight && seed->italic, "Numeric weight/italic seed lost ASS provenance");
		FontPickerHooks hooks;
		hooks.on_preview = [this](auto const& selection, auto const& current_model) { Require(current_model.catalog == model.catalog && current_model.choices == model.choices, "Injected fixed font model changed during preview"); ++previews; document.PreviewFontSelection(selection, current_model); CheckHistoryClean(); Require(document.CommittedRevision() == preview_committed_revision, "Font preview advanced permanent generation"); if(close_on_preview){close_on_preview=false;auto *form=windows::GetWindowsForm(picker->GetWindow()->GetNativeWindow());SendMessageW(form->GetWindowHandle(),WM_CLOSE,0,0);} };
		hooks.on_commit = [this](auto const& selection, auto const& current_model) { Require(current_model.catalog == model.catalog && current_model.choices == model.choices, "Injected fixed font model changed during commit"); ++commits; document.CommitFontSelection(selection, current_model); };
		hooks.on_revert = [this] { ++reverts; document.CancelFontPreview(); };
		picker = std::make_unique<FontPickerDialog>(*seed, model, std::move(hooks), [this](auto result) { ++completions; accepted = std::move(result); document.CancelFontPreview(); });
		picker->Show(*owner);
		InitialInformationMinimum(*picker, "fixture-open-" + std::to_string(completions));
	}
	void CheckControls() {
		auto *window = picker->GetWindow();
		window->ForceCalculateSizeImmediately();
		for (auto action : {FontPickerAction::Accept, FontPickerAction::Cancel, FontPickerAction::CopyInformation}) {
			auto bounds = picker->GetButton(action)->GetBoundsComposition()->GetGlobalBounds();
			auto client = window->GetClientSize();
			Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y, "Chooser action button is clipped");
		}
		Require(previews == 0 && commits == 0 && Texts(document) == original, "Opening chooser mutated document");
		FormMetrics("initial");
		smoke::CaptureAllocation(*window, "font-picker-initial.bmp");
		Text(picker->GetFaceEditor(), L"Q");
		InformationViewport(*picker, "font-information-short-first");
		Text(picker->GetFaceEditor(), L"Long first font family name exercises nonwrapping horizontal scrolling without truncating later lines");
		InformationViewport(*picker, "font-information-long-first");
		auto *information = picker->GetInformationControl();
		Require(information->GetHorizontalScroll()->GetEnabled() && information->GetHorizontalScroll()->GetTotalSize() > information->GetHorizontalScroll()->GetPageSize(), "Long information line lost nonwrapping horizontal scrolling");
		information->SetFocused();
		smoke::OwnedKeyIo(*picker->GetWindow()).Run(L"!KeyPress:Ctrl+Home");
		smoke::OwnedKeyIo(*picker->GetWindow()).Run(L"!KeyPress:End");
		queue.Flush();
		smoke::CaptureAllocation(*picker->GetWindow(), "font-information-long-end.bmp");
		Require(information->GetHorizontalScroll()->GetPosition() > 0, "Native End did not scroll to the long information suffix");
		std::ofstream("font-information-viewport.txt", std::ios::app) << "native-long-end total=" << information->GetHorizontalScroll()->GetTotalSize() << " page=" << information->GetHorizontalScroll()->GetPageSize() << " position=" << information->GetHorizontalScroll()->GetPosition() << '\n';
		Text(picker->GetFaceEditor(), L"Q");
		InformationViewport(*picker, "font-information-short-after-long");
		Require(!information->GetHorizontalScroll()->GetEnabled(), "Short information retained long-line horizontal overflow");
		int resize_index = 0;
		auto *native = window->GetNativeWindow();
		auto const owner_handle = windows::GetWindowsForm(native)->GetWindowHandle();
		auto const dpi = GetDpiForWindow(owner_handle);
		Require(dpi != 0, "Font Picker resize requires the actual owner DPI");
		std::array<NativeSize, 2> first_allocations{};
		for (auto requested : {Size(760, 520), Size(640, 426), Size(760, 520), Size(640, 426), Size(760, 520)}) {
			window->SetClientSize(requested);
			auto const stage = "font-information-resize-" + std::to_string(resize_index);
			InformationViewport(*picker, stage);
			FormMetrics(stage.c_str());
			Require(window->GetClientSize().x == requested.x && !information->GetHorizontalScroll()->GetEnabled(), "Information viewport resizing inflated the dialog or retained stale horizontal overflow");
			auto const minimum = window->GetBoundsComposition()->GetCachedMinSize();
			auto const logical = Size(std::max(requested.x, minimum.x), std::max(requested.y, minimum.y));
			auto const expected = NativeSize((logical.x * dpi + 95) / 96, (logical.y * dpi + 95) / 96);
			auto const allocation = native->GetClientSize();
			RECT client{};
			Require(GetClientRect(owner_handle, &client) && allocation == expected && native->Convert(allocation) == logical &&
						client.right == allocation.x.value && client.bottom == allocation.y.value,
					"Font Picker client did not use the smallest native extent containing the settled logical allocation");
			auto& first = first_allocations[resize_index % 2];
			if (resize_index < 2)
				first = allocation;
			else
				Require(allocation == first, "Repeated Font Picker resize did not restore the original native allocation");

			auto *combo = picker->GetFamilyCombo();
			auto *popup = OpenPopup(combo);
			auto *popup_native = popup->GetNativeWindow();
			Require(popup_native != nullptr, "Family popup has no native window after opening");
			auto const popup_handle = windows::GetWindowsForm(popup_native)->GetWindowHandle();
			RECT popup_client{};
			Require(IsWindowVisible(popup_handle) && GetWindow(popup_handle, GW_OWNER) == owner_handle && GetClientRect(popup_handle, &popup_client) &&
						popup_client.right > 0 && popup_client.bottom > 0,
					"Resized Font Picker did not open its live owned family popup");
			std::ofstream metrics("font-picker-form-metrics.txt", std::ios::app);
			metrics << stage << " native=" << allocation.x.value << ',' << allocation.y.value
					<< " minimum=" << minimum.x << ',' << minimum.y << " popup=" << popup_client.right << ',' << popup_client.bottom
					<< " popup-dpi=" << GetDpiForWindow(popup_handle) << " font=" << window->GetDisplayFont().size << '\n';
			smoke::OwnedKeyIo(*window).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
			DrainPopup(combo);
			Require(picker->IsOpen() && !combo->GetSubMenuOpening() && !IsWindowVisible(popup_handle) && picker->GetFaceEditor()->GetText() == L"Q",
					"Escape after resize did not retire the popup with the original font draft intact");
			++resize_index;
		}

		Text(picker->GetFaceEditor(), L"Shared Alias");
		Later([this] {
			smoke::CaptureAllocation(*picker->GetWindow(), "font-picker-ambiguous.bmp");
			Require(Narrow(picker->GetInformationControl()->GetText()).find("Catalog match: Ambiguous") != std::string::npos, "Ambiguous aliases were silently promoted to exact");
			OPT_SET("Subtitle/Font/Use Contains Matching")->SetBool(true);
			OPT_SET("Subtitle/Font/Auto Expand List On Input")->SetBool(true);
			Text(picker->GetFaceEditor(), L"cOuRiEr");
			Require(picker->GetFamilyList()->GetItems().Count() == 3 && picker->GetFamilyList()->GetSelectedItemIndex() == 1 && picker->GetFaceEditor()->GetText() == L"cOuRiEr", "Case-insensitive contains highlighting filtered the list or replaced the query");
			smoke::OwnedKeyIo(*picker->GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
			DrainPopup(picker->GetFamilyCombo());
			Require(picker->IsOpen() && !picker->GetFamilyCombo()->GetSubMenuOpening() && picker->GetFaceEditor()->GetText() == L"cOuRiEr", "Escape cancelled the chooser instead of dismissing its font popup");
			List(picker->GetFamilyList(), 1);
			Text(picker->GetSizeEditor(), L"31x");
			Require(!picker->GetButton(FontPickerAction::Accept)->GetEnabled(), "Malformed point size was accepted");
			Text(picker->GetSizeEditor(), L"31");
			Click(picker->GetSizeStepButton(true));
			Require(picker->GetSizeEditor()->GetText() == L"32", "Native size spin did not increment by one");
			picker->GetSizeEditor()->SetFocused();
			smoke::OwnedKeyIo(*picker->GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_DOWN));
			Require(picker->GetSizeEditor()->GetText() == L"31", "Native size Down did not decrement by one");
			Click(picker->GetUnderlineControl());
			Click(picker->GetVerticalControl());
			Later([this] {
				CheckHistoryClean();
				Require(previews > 0 && Texts(document) != original, "Chooser did not apply a live document preview");
				retained_snapshot = CaptureSnapshot(PristineTexts(), "font-clean-preview-snapshot");
				Require(document.ActiveText().find("\\b650") != std::string::npos && document.ActiveText().find("\\i1") != std::string::npos, "Preview replaced protected explicit numeric/italic tags");
				Click(picker->GetButton(FontPickerAction::CopyInformation));
				Require(GetCurrentController()->ClipboardService()->ReadClipboard()->GetText() == picker->GetInformationControl()->GetText(), "Copy All bypassed fake clipboard or copied different information");
				smoke::CaptureAllocation(*picker->GetWindow(), "font-picker-cancel-preview.bmp");
				Click(picker->GetButton(FontPickerAction::Cancel));
				Later([this] { Cancelled(); });
			});
		});
	}
	void Cancelled() {
		Require(document.CommittedRevision() == preview_committed_revision, "Cancel advanced permanent generation");
		Require(completions == 1 && !accepted && reverts == 1 && commits == 0 && Texts(document) == original, "Cancel did not revert preview exactly once");
		CheckHistoryClean();
		Require(document.TextSelection().selection_start == initial_selection.selection_start && document.TextSelection().selection_end == initial_selection.selection_end, "Cancel drifted UTF-16 caret bookmark");
		report << "PASS CustomFontXmlSearchInformationAndCancelPreserveDocument\n"
			   << "PASS CustomFontSaveSnapshotExcludesNativePreviewWithoutRetiringIt\n"
			   << std::flush;
		picker.reset();
		Open();
		Later([this] { PrepareCommit(); });
	}
	void PrepareCommit() {
		Text(picker->GetFaceEditor(), L"Courier");
		List(picker->GetFamilyList(), 1);
		Click(picker->GetReplaceExplicitControl());
		List(picker->GetVariantList(), 1);
		Text(picker->GetSizeEditor(), L"36");
		Click(picker->GetUnderlineControl());
		Later([this] {
			CheckHistoryClean();
			FormMetrics("canonical");
			Require(!picker->GetStatusControl()->GetVisible(), "Canonical family incorrectly displays a status line");
			smoke::CaptureAllocation(*picker->GetWindow(), "font-picker-canonical.bmp");
			smoke::CaptureAllocation(*picker->GetWindow(), "font-picker-commit-preview.bmp");
			Click(picker->GetButton(FontPickerAction::Accept));
			Later([this] { Committed(); });
		});
	}
	void Committed() {
		Require(document.CommittedRevision() > preview_committed_revision, "Accepted font did not advance permanent generation");
		CheckSnapshot(*retained_snapshot, PristineTexts(), "font-clean-snapshot-after-accept");
		Require(completions == 2 && commits == 1 && accepted && accepted->selected_family_id == 102 && accepted->effective_weight == 700 && !accepted->italic && accepted->underline, "Commit did not retain selected catalog identity and full variant state");
		Require(document.IsModified() && document.CanUndo() && !document.CanRedo(), "Commit did not create one dirty undo entry");
		auto final = Texts(document);
		Require(final[0].find("\\b1") != std::string::npos && final[0].find("\\i0") != std::string::npos && final[0].find("\\fs36") != std::string::npos && final[0].find("\\fnCourier New") != std::string::npos && final[2] == original[2], "Full custom selection did not update only selected rows");
		document.SaveAs("font-picker-committed.ass");
		Require(document.Undo() && Texts(document) == original && !document.CanUndo(), "One Undo did not restore all rows without preview history");
		Require(document.Redo() && Texts(document) == final, "Redo did not restore final typed selection");
		report << "PASS CustomFontCommitWritesFullSelectionOnceAndUndoRedo\n"
			   << std::flush;
		picker.reset();
		document.Undo();
		Require(document.BeginFontPreview(), "Cannot begin stale-preview guard");
		auto selected = *document.EffectiveFontSelectionAtCaret(model);
		selected.point_size = 42;
		Require(document.PreviewFontSelection(selected, model), "Stale guard fixture preview was empty");
		auto const rendered_before = document.TextSelection();
		document.ApplyText("newer independent edit", rendered_before, {.insertion_point = 7, .selection_start = 7, .selection_end = 7});
		Require(Texts(document)[0] == "newer independent edit" && Texts(document)[1] == original[1] && Texts(document)[2] == original[2], "Independent edit retained transient font tags on untouched rows");
		auto newer = Texts(document);
		document.CancelFontPreview();
		Require(Texts(document) == newer, "Cancel overwrote a newer document edit");
		document.SaveAs("font-foreign-edit.ass");
		Require(document.Undo() && Texts(document) == original && document.TextSelection().selection_start == initial_selection.selection_start && document.TextSelection().selection_end == initial_selection.selection_end, "Foreign edit Undo retained preview text or transient caret bookmark");
		Require(document.Redo() && Texts(document) == newer, "Foreign edit Redo retained transient font tags");
		document.SaveAs("font-foreign-redone.ass");
		document.Undo();
		Require(document.BeginFontPreview(), "Cannot begin save-boundary font preview");
		Require(document.PreviewFontSelection(selected, model), "Save-boundary preview did not change font");
		document.SaveAs("font-save-during-preview.ass");
		Require(Texts(document) == original && document.TextSelection().selection_start == initial_selection.selection_start, "Save persisted transient preview tags or shifted caret");
		SubtitleDocument saved;
		saved.Load("font-save-during-preview.ass");
		Require(Texts(saved) == original, "Saved file contains transient font preview tags");
		Require(document.BeginFontPreview(), "Cannot begin selection-boundary preview");
		document.PreviewFontSelection(selected, model);
		document.SelectMouse(2);
		document.CancelFontPreview();
		Require(Texts(document) == original && document.ActiveRow() == 2, "Selection-boundary retirement changed caller selection or retained preview");
		document.SelectMouse(0);
		document.SetTextSelection(initial_selection);
		Require(document.BeginFontPreview(), "Cannot begin caret-boundary preview");
		document.PreviewFontSelection(selected, model);
		document.SetTextSelection({.insertion_point = 2, .selection_start = 2, .selection_end = 2});
		document.CancelFontPreview();
		Require(Texts(document) == original && document.TextSelection().insertion_point == 2, "Caret-boundary retirement changed caller caret or retained preview");
		report << "PASS CustomFontStalePreviewNeverOverwritesNewerEdits\n"
			   << std::flush;
		document.SetTextSelection(initial_selection);
		document.Load("font-fixture.ass");
		document.SelectMouse(0);
		document.SelectMouse(1, {.shift = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SetTextSelection(initial_selection);
		Require(document.BeginFontPreview(), "Cannot begin pristine-text no-op preview");
		document.PreviewFontSelection(selected, model);
		auto const before_pristine_noop = document.CommittedRevision();
		Require(!document.ApplyText(original[0]) && Texts(document) == original && !document.IsModified() && !document.CanUndo(), "Applying pristine text recorded transient font differences as a user edit");
		Require(document.CommittedRevision() == before_pristine_noop, "Pristine-text no-op advanced committed generation");
		document.SetTextSelection(initial_selection);
		Require(document.BeginFontPreview(), "Cannot begin splicer preview");
		document.PreviewFontSelection(selected, model);
		Require(document.ReplaceSelectionWithText("新增 😀"), "Foreign UTF-16 splice failed after preview retirement");
		auto const spliced = Texts(document);
		Require(spliced[0].find("新增 😀") != std::string::npos && spliced[0].find("\\fs42") == std::string::npos && spliced[1] == original[1], "Splice used transient preview offsets or preserved preview tags on another row");
		Require(document.Undo() && Texts(document) == original && document.TextSelection().selection_start == initial_selection.selection_start, "Splice Undo lost pristine text or UTF-16 bookmark");
		document.Load("font-fixture.ass");
		document.SelectMouse(0);
		document.SelectMouse(1, {.shift = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SetTextSelection(initial_selection);
		Open();
		Later([this] { ReentrantClose(); });
	}
	void ReentrantClose() {
		Text(picker->GetSizeEditor(), L"39");
		Later([this] {
			auto const commits_before = commits, reverts_before = reverts, completions_before = completions;
			close_on_preview = true;
			Click(picker->GetButton(FontPickerAction::Accept));
			queue.Flush();
			Require(!picker->IsOpen() && owner->GetEnabled() && commits == commits_before && reverts == reverts_before + 1 && completions == completions_before + 1 && !accepted && Texts(document) == original && !document.CanUndo(), "Reentrant native close in final preview committed or failed to restore exactly once");
			document.SaveAs("font-reentrant-close.ass");
			picker.reset();
			report << "PASS CustomFontReentrantPreviewCloseNeverCommits\n"
				   << std::flush;
			DirtySnapshotPreview();
		});
	}
	void DirtySnapshotPreview() {
		auto const before_edit = document.CommittedRevision();
		Require(document.UpdateText("{\\b650\\i1}永久修改 😀 first", initial_selection, initial_selection), "First permanent body edit was empty");
		auto const first_edit = document.CommittedRevision();
		Require(first_edit > before_edit, "First body edit did not advance permanent generation");
		Require(document.UpdateText("{\\b650\\i1}永久修改 😀 final\\N日本語, café", initial_selection, initial_selection), "Second permanent body edit was empty");
		Require(document.CommittedRevision() > first_edit, "Coalesced body edit reused permanent generation");
		dirty_snapshot_phase = true;
		auto const permanent = document.CommittedRevision();
		Require(!document.UpdateText(document.ActiveText(), initial_selection, initial_selection) && document.CommittedRevision() == permanent, "No-op body update advanced permanent generation");
		Open();
		Text(picker->GetSizeEditor(), L"45");
		Later([this] {
			auto const expected = std::vector<std::string>{"{\\b650\\i1}永久修改 😀 final\\N日本語, café", "{\\b650\\i1}永久修改 😀 final\\N日本語, café", "unselected unchanged"};
			Require(Texts(document) != expected && document.Revision() > preview_presentation_revision, "Dirty snapshot fixture lacks transient live font text");
			retained_snapshot = CaptureSnapshot(expected, "font-dirty-preview-snapshot");
			Text(picker->GetSizeEditor(), L"47");
			Later([this, expected] {
				CheckSnapshot(*retained_snapshot, expected, "font-dirty-snapshot-after-preview");
				CaptureSnapshot(expected, "font-dirty-second-preview-snapshot");
				Click(picker->GetButton(FontPickerAction::Cancel));
				Later([this, expected] {
					Require(Texts(document) == expected && document.CommittedRevision() == preview_committed_revision && document.IsModified(), "Cancel discarded existing permanent edits or advanced generation");
					auto const before_undo = document.CommittedRevision();
					Require(document.Undo() && Texts(document) == PristineTexts() && !document.CanUndo() && document.CommittedRevision() > before_undo, "One Undo did not restore coalesced permanent edits with a new generation");
					auto const before_redo = document.CommittedRevision();
					Require(document.Redo() && Texts(document) == expected && document.CommittedRevision() > before_redo, "Redo lost permanent body text or failed to advance generation");
					picker.reset();
					document.SetTextSelection(initial_selection);
					Open();
					Text(picker->GetSizeEditor(), L"49");
					Later([this, expected] {
						Click(picker->GetButton(FontPickerAction::Accept));
						Later([this, expected] {
							Require(document.CommittedRevision() > preview_committed_revision && accepted && Texts(document) != expected, "Dirty font acceptance did not produce a permanent edit");
							CheckSnapshot(*retained_snapshot, expected, "font-dirty-snapshot-after-accept");
							auto const permanent = document.CommittedRevision();
							document.SaveAs("font-dirty-accepted.ass");
							Require(document.CommittedRevision() == permanent && !document.IsModified(), "Save advanced permanent generation or failed to establish saved baseline");
							picker.reset();
							dirty_snapshot_phase = false;
							report << "PASS CustomFontSaveSnapshotsPreserveDirtyPermanentStateAndDetachFromLaterEdits\n"
								   << std::flush;
							SnapshotReplacementBoundaries();
							SameFamilyReselection();
						});
					});
				});
			});
		});
	}
	void SnapshotReplacementBoundaries() {
		SubtitleDocument replacement;
		auto const empty_revision = replacement.CommittedRevision();
		bool rejected = false;
		try {
			auto snapshot = replacement.CreateSaveSnapshot();
		}
		catch (agi::InvalidInputException const&) {
			rejected = true;
		}
		Require(rejected && !replacement.HasDocument() && replacement.CommittedRevision() == empty_revision, "Snapshot without a document did not reject without side effects");
		replacement.New();
		Require(replacement.CommittedRevision() > empty_revision, "New document did not advance permanent generation");
		auto const new_revision = replacement.CommittedRevision();
		auto default_snapshot = replacement.CreateSaveSnapshot();
		Require(default_snapshot && !default_snapshot->Events.empty() && replacement.CommittedRevision() == new_revision && !replacement.IsModified(), "Default document snapshot changed generation or history");
		replacement.Load("font-fixture.ass");
		Require(replacement.CommittedRevision() > new_revision, "Load did not advance permanent generation");
		auto const loaded_revision = replacement.CommittedRevision();
		SubtitleDocument prepared;
		prepared.Load("font-fixture.ass");
		replacement.Adopt(std::move(prepared));
		Require(replacement.CommittedRevision() > loaded_revision && !replacement.IsModified() && !replacement.CanUndo(), "Adopt failed to establish a fresh permanent generation and history");
		auto snapshot = replacement.CreateSaveSnapshot();
		CheckSnapshot(*snapshot, PristineTexts(), "font-adopted-save-snapshot");
		report << "PASS CustomFontSaveSnapshotDocumentReplacementAndEmptyBoundary\n"
			   << std::flush;
	}
	void SameFamilyReselection() {
		document.Load("font-fixture.ass");
		document.SelectMouse(0);
		document.SelectMouse(1, {.shift = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SetTextSelection(initial_selection);
		Open();
		List(picker->GetFamilyList(), 0);
		Later([this] {
			CheckHistoryClean();
			Require(Texts(document)[0] == original[0] && Texts(document)[2] == original[2] && !picker->GetReplaceExplicitControl()->GetSelected(), "Family-only selection changed protected explicit variants or an unselected row");
			Click(picker->GetBoldControl());
			Click(picker->GetItalicControl());
			Later([this] {
				auto const expected = std::vector<std::string>{"{\\b1\\i0}你好 🌏\\N日本語, café", "{\\rReset\\fnArial\\fs24\\b1\\i0}second 😀 line", "unselected unchanged"};
				Require(picker->GetBoldControl()->GetSelected() && !picker->GetItalicControl()->GetSelected() && Texts(document) == expected, "Manual Bold and Italic did not replace only their selected explicit variants");
				CheckHistoryClean();
				List(picker->GetFamilyList(), 0);
				Later([this, expected] {
					std::ofstream("font-picker-same-family-state.txt") << "face=" << Narrow(picker->GetFaceEditor()->GetText()) << " bold=" << picker->GetBoldControl()->GetSelected() << " italic=" << picker->GetItalicControl()->GetSelected() << " replace=" << picker->GetReplaceExplicitControl()->GetSelected() << '\n';
					WriteSnapshot(*document.ReadOnlyFile(), "font-picker-same-family-live.ass");
					smoke::CaptureAllocation(*picker->GetWindow(), "font-picker-same-family-reselection.bmp");
					Require(picker->GetFaceEditor()->GetText() == L"Arial" && picker->GetBoldControl()->GetSelected() && !picker->GetItalicControl()->GetSelected() && !picker->GetReplaceExplicitControl()->GetSelected(), "Same-family reselection discarded manual Bold or Italic intent");
					Require(Texts(document) == expected, "Same-family reselection rewrote the manual preview or an unselected row");
					CheckSnapshot(*document.ReadOnlyFile(), expected, "font-same-family-manual-preview");
					CheckHistoryClean();
					auto const commits_before = commits, reverts_before = reverts, completions_before = completions;
					Click(picker->GetButton(FontPickerAction::Cancel));
					Later([this, commits_before, reverts_before, completions_before] {
						Require(commits == commits_before && reverts == reverts_before + 1 && completions == completions_before + 1 && !accepted && Texts(document) == original, "Cancel after same-family reselection did not restore every selected and unselected line exactly once");
						Require(document.CommittedRevision() == preview_committed_revision && document.TextSelection().insertion_point == initial_selection.insertion_point && document.TextSelection().selection_start == initial_selection.selection_start && document.TextSelection().selection_end == initial_selection.selection_end, "Same-family Cancel changed permanent history or UTF-16 bookmark");
						CheckHistoryClean();
						CheckSnapshot(*document.ReadOnlyFile(), original, "font-same-family-cancelled");
						picker.reset();
						TypedFamilyReselection();
					});
				});
			});
		});
	}
	void TypedFamilyReselection() {
		Open();
		Text(picker->GetFaceEditor(), L"Courier New");
		if (picker->GetFamilyCombo()->GetSubMenuOpening()) {
			smoke::OwnedKeyIo(*picker->GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
			DrainPopup(picker->GetFamilyCombo());
		}
		Click(picker->GetSizeEditor());
		Later([this] {
			Require(picker->GetFaceEditor()->GetText() == L"Courier New" && !picker->GetFamilyCombo()->GetSubMenuOpening() && Texts(document)[0].find("\\b650\\i1") != std::string::npos && Texts(document)[2] == original[2] && !picker->GetReplaceExplicitControl()->GetSelected(), "Typed known family blur changed protected explicit variants or an unselected row");
			CheckHistoryClean();
			Click(picker->GetBoldControl());
			Click(picker->GetItalicControl());
			Later([this] {
				auto const expected = std::vector<std::string>{"{\\b1\\i0\\fnCourier New}你好 🌏\\N日本語, café", "{\\rReset\\fs24\\b1\\i0}second 😀 line", "unselected unchanged"};
				Require(picker->GetBoldControl()->GetSelected() && !picker->GetItalicControl()->GetSelected() && Texts(document) == expected, "Typed family manual Bold and Italic did not replace their selected explicit variants");
				CheckHistoryClean();
				List(picker->GetFamilyList(), 1);
				Later([this, expected] {
					std::ofstream("font-picker-typed-family-state.txt") << "face=" << Narrow(picker->GetFaceEditor()->GetText()) << " bold=" << picker->GetBoldControl()->GetSelected() << " italic=" << picker->GetItalicControl()->GetSelected() << " replace=" << picker->GetReplaceExplicitControl()->GetSelected() << '\n';
					WriteSnapshot(*document.ReadOnlyFile(), "font-picker-typed-family-live.ass");
					smoke::CaptureAllocation(*picker->GetWindow(), "font-picker-typed-family-reselection.bmp");
					Require(picker->GetFaceEditor()->GetText() == L"Courier New" && picker->GetBoldControl()->GetSelected() && !picker->GetItalicControl()->GetSelected() && !picker->GetReplaceExplicitControl()->GetSelected(), "Typed same-family list selection discarded manual Bold or Italic intent");
					Require(Texts(document) == expected, "Typed same-family list selection rewrote the manual preview or an unselected row");
					CheckSnapshot(*document.ReadOnlyFile(), expected, "font-typed-family-manual-preview");
					CheckHistoryClean();
					auto const commits_before = commits, reverts_before = reverts, completions_before = completions;
					Click(picker->GetButton(FontPickerAction::Cancel));
					Later([this, commits_before, reverts_before, completions_before] {
						Require(commits == commits_before && reverts == reverts_before + 1 && completions == completions_before + 1 && !accepted && Texts(document) == original, "Cancel after typed family reselection did not restore every selected and unselected line exactly once");
						Require(document.CommittedRevision() == preview_committed_revision && document.TextSelection().insertion_point == initial_selection.insertion_point && document.TextSelection().selection_start == initial_selection.selection_start && document.TextSelection().selection_end == initial_selection.selection_end, "Typed same-family Cancel changed permanent history or UTF-16 bookmark");
						CheckHistoryClean();
						CheckSnapshot(*document.ReadOnlyFile(), original, "font-typed-family-cancelled");
						report << "PASS CustomFontSameFamilyReselectionPreservesManualVariantsAndCancel\n"
							   << std::flush;
						picker.reset();
						OwnerTeardown(0);
					});
				});
			});
		});
	}
	void OwnerTeardown(int mode) {
		editor_document.Load("font-fixture.ass");
		editor_document.SelectMouse(0);
		editor_document.SelectMouse(1, {.shift = true});
		editor_document.SetTextSelection(initial_selection);
		editor_owner = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		editor_owner->SetClientSize(Size(950, 700));
		editor_loader = std::make_unique<SubtitleLoader>();
		editor_controller = std::make_unique<EditorWindow>(*editor_owner, editor_document, *editor_loader, nullptr, nullptr, [this](std::exception_ptr const& error) {try{std::rethrow_exception(error);}catch(std::exception const& e){failure=e.what();} });
		editor_owner->ShowDeactivated();
		editor_owner->ForceCalculateSizeImmediately();
		auto *font = editor_controller->GetButton(EditorAction::Font);
		auto bounds = font->GetBoundsComposition()->GetGlobalBounds();
		smoke::OwnedKeyIo io(*editor_owner);
		io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		auto *dialog = editor_controller->GetFontPickerDialog();
		Require(dialog && dialog->IsOpen() && !editor_owner->GetEnabled(), "Native editor font button did not open an owned modal");
		InitialInformationMinimum(*dialog, "owner-open-" + std::to_string(mode));
		if (mode == 0) {
			OwnerDestroyed(mode);
			return;
		}
		TextInWindow(*dialog->GetWindow(), dialog->GetSizeEditor(), L"37");
		Later([this, mode] { OwnerDestroyed(mode); });
	}
	void OwnerDestroyed(int mode) {
		auto *dialog = editor_controller->GetFontPickerDialog();
		auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		if (mode > 0)
			Require(Texts(editor_document) != original && !editor_document.IsModified() && !editor_document.CanUndo(), "Owner teardown did not have a dirty live preview with clean history");
		smoke::CaptureAllocation(*dialog->GetWindow(), "font-owner-" + std::to_string(mode) + "-before.bmp");
		InformationViewport(*dialog, "font-information-owner-" + std::to_string(mode));
		std::vector<std::string> committed;
		if (mode == 2) {
			auto bounds = dialog->GetButton(FontPickerAction::Accept)->GetBoundsComposition()->GetGlobalBounds();
			smoke::OwnedKeyIo io(*dialog->GetWindow());
			io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(dialog->IsOpen() && editor_owner->GetEnabled() && editor_document.CanUndo(), "Accepted font did not leave a pending completion after native close");
			committed = Texts(editor_document);
		}
		editor_controller.reset();
		queue.Flush();
		Require(!IsWindow(handle) && editor_owner->GetEnabled(), "Owner teardown leaked the font window or left the modal owner disabled");
		if (mode < 2)
			Require(Texts(editor_document) == original && !editor_document.IsModified() && !editor_document.CanUndo() && editor_document.TextSelection().selection_start == initial_selection.selection_start, "Idle/dirty owner teardown failed to restore pristine document/history/caret");
		else
			Require(Texts(editor_document) == committed && editor_document.Undo() && Texts(editor_document) == original && !editor_document.CanUndo(), "Pending accepted completion duplicated or reverted the single font commit");
		editor_document.SaveAs("font-owner-" + std::to_string(mode) + "-after.ass");
		smoke::CaptureAllocation(*editor_owner, "font-owner-" + std::to_string(mode) + "-after.bmp");
		editor_loader->CancelAndWait();
		editor_loader.reset();
		editor_owner.reset();
		if (mode < 2) {
			OwnerTeardown(mode + 1);
			return;
		}
		report << "PASS CustomFontEditorOwnerTeardownPreservesPreviewAndPendingCommit\nSTATUS passed\n"
			   << std::flush;
		completed = true;
		owner->Close();
	}

	public:
	void Run() {
		smoke::RequireIsolatedKeyDesktop();
		auto profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](std::exception_ptr const& error) {try{std::rethrow_exception(error);}catch(std::exception const& e){failure=e.what();} });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Font owner teardown runtime initialization failed");
		Fixture();
		document.Load("font-fixture.ass");
		document.SelectMouse(0);
		document.SelectMouse(1, {.shift = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SelectMouse(0, {.ctrl = true});
		document.SetTextSelection(initial_selection);
		Require(document.SelectedRows().size() == 2, "Font scenario is not a multi-row selection");
		original = Texts(document);
		owner = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		owner->SetText(L"Custom font selector acceptance");
		owner->SetClientSize(Size(800, 620));
		auto shutdown = agi::make_scope_exit([&] { editor_controller.reset();if(editor_loader)editor_loader->CancelAndWait();picker.reset();queue.Flush();runtime.Shutdown(); });
		GetApplication()->DelayExecuteInMainThread([this] { try { Open(); Later([this] { CheckControls(); }); } catch (std::exception const& error) { failure = error.what(); owner->Close(); } }, 50);
		GetApplication()->Run(owner.get());
		Require(failure.empty(), failure.c_str());
		Require(completed, "Custom font scenario closed early");
	}
};
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory fake clipboard identity was not installed before windows");
		Scenario scenario;
		scenario.Run();
	}
	catch (std::exception const& error) {
		std::ofstream("font-picker-result.txt", std::ios::app) << "STATUS failed\n"
															   << error.what() << '\n';
	}
	catch (agi::Exception const& error) {
		std::ofstream("font-picker-result.txt", std::ios::app) << "STATUS failed\n"
															   << error.GetMessage() << '\n';
	}
}
