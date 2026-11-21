#include "AegisubIntegerSpinner.h"
#include "gacui_owned_io.h"
#include "gacui_layout_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "ass_style.h"
#include "font_variant_resolver.h"
#include "options.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/localization.h"
#include "ui/gacui/numeric_spinner.h"
#include "ui/gacui/row_clipboard.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/style_editor_dialog.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_window.h"
#include "ui_services.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>
#include <algorithm>
#include <array>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace vl::presentation;
using namespace vl::presentation::controls;
void Require(bool value, std::string const& reason) {
	if (!value)
		throw std::runtime_error(reason);
}
std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (vl::Error const& e) {
		auto bytes = vl::wtou8(vl::WString(e.Description()));
		return "vl::Error: " + std::string(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
	}
	catch (vl::Exception const& e) {
		auto bytes = vl::wtou8(e.Message());
		return "vl::Exception: " + std::string(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (...) {
		return "Unexpected style editor error";
	}
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink, public agi::NotificationSink {
	public:
	std::deque<agi::InteractionResult> decisions;
	int prompts = 0;
	std::vector<std::pair<std::string, std::string>> notifications;
	std::function<void()> on_notification;
	std::function<void()> on_request;
	void ShowInfo(std::string const&, std::string const&) override { throw std::runtime_error("Unexpected style info notification"); }
	void ShowWarning(std::string const&, std::string const&) override { throw std::runtime_error("Unexpected style warning notification"); }
	void ShowError(std::string const& title, std::string const& message) override {
		notifications.emplace_back(title, message);
		std::ofstream("style-editor-notifications.txt", std::ios::app) << title << ": " << message << '\n';
		if (auto callback = std::exchange(on_notification, {}))
			callback();
	}
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { throw std::runtime_error("Unexpected open prompt"); }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open prompt"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected save prompt"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory prompt"); }
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(request.title == "Update script?" && request.buttons == agi::InteractionButtons::YesNoCancel && !decisions.empty(), "Unexpected style rename request");
		++prompts;
		auto answer = decisions.front();
		decisions.pop_front();
		if (auto callback = std::exchange(on_request, {}))
			callback();
		return answer;
	}
};
class NoClipboard final : public RowClipboard {
	public:
	aegisub::subtitle_clipboard::Data Read() override { throw std::runtime_error("Style editor accessed row clipboard"); }
	void Write(aegisub::subtitle_clipboard::Data const&) override { throw std::runtime_error("Style editor changed row clipboard"); }
};
struct Line {
	int id, start, end;
	std::string style, text;
	std::array<int, 3> margins;
	bool operator==(Line const&) const = default;
};
std::vector<Line> Lines(SubtitleDocument const& document) {
	std::vector<Line> lines;
	for (auto const& line : document.ReadOnlyFile()->Events)
		lines.push_back({.id = line.Id, .start = line.Start.GetMillisecond(), .end = line.End.GetMillisecond(), .style = line.Style.get(), .text = line.Text.get(), .margins = line.Margin});
	return lines;
}
class StyleSmoke {
	std::ofstream report{"style-editor-result.txt"};
	std::ofstream trace{"style-editor-actions.txt"};
	std::vector<std::string> errors;
	MainQueue queue{[this](auto const& error) { errors.push_back(Describe(error)); }};
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::unique_ptr<GuiWindow> owner;
	std::unique_ptr<EditorWindow> editor;
	std::unique_ptr<StyleEditorDialog> managed_editor;
	FontFamilySelectionModel Model(bool localized = true) {
		auto resolver = CreatePlatformFontVariantResolver();
		std::vector<FontFamilyRecord> records;
		for (auto const *face : {"Arial", "Times New Roman"}) {
			FontFamilyRecord record;
			record.id = static_cast<FontFamilyId>(records.size() + 1);
			record.localized_family_name = record.english_win32_family_name = face;
			record.variant_profile = resolver->BuildProfile(face, 1, 48);
			records.push_back(std::move(record));
		}
		return BuildFontFamilySelectionModel(std::make_shared<FontFamilyCatalog>(std::move(records)), localized);
	}
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void NumericSpinnerHostRequestPreservesDefaultContract() {
		auto spinner = std::make_unique<generated::NumericSpinner>();
		ConfigureNumericSpinner(*spinner);
		spinner->SetMinimum(-11);
		spinner->SetMaximum(13);
		spinner->SetStepValue(3);
		spinner->SetText(L"12");
		Require(!spinner->GetHostStepRequest() && spinner->GetValid() && !spinner->CanStep(true) && spinner->CanStep(false),
				"Default spinner changed its nonaligned boundary contract");
		spinner->Step(true);
		Require(spinner->GetText() == L"12", "Default spinner clamped a rejected whole step");
		spinner->SetText(L"invalid");
		spinner->Step(false);
		Require(!spinner->GetValid() && !spinner->CanStep(true) && !spinner->CanStep(false) && spinner->GetText() == L"invalid",
				"Default spinner rewrote or enabled invalid input");

		std::vector<bool> requests;
		int text_changes = 0;
		auto subscription = spinner->TextChanged.AttachLambda([&](auto *, auto&) { ++text_changes; });
		spinner->SetHostStepRequest(vl::Ptr(new generated::NumericSpinnerStepRequest([&](bool increase) { requests.push_back(increase); })));
		Require(!spinner->GetValid() && spinner->CanStep(true) && spinner->CanStep(false),
				"Host policy disguised invalid input or blocked an authorized request");
		spinner->Step(true);
		spinner->Step(false);
		Require(requests == std::vector<bool>{true, false} && text_changes == 0 && spinner->GetText() == L"invalid" && !spinner->GetValid(),
				"Explicit host requests changed text, validity, or dispatched more than once");
		spinner->SetText(L"13");
		text_changes = 0;
		compositions::GuiEventArgs click(spinner->GetIncreaseButton()->GetBoundsComposition());
		spinner->GetIncreaseButton()->Clicked.Execute(click);
		compositions::GuiKeyEventArgs key(spinner->GetTextEditor()->GetFocusableComposition());
		key.code = VKEY::KEY_DOWN;
		spinner->GetTextEditor()->GetFocusableComposition()->GetEventReceiver()->keyDown.Execute(key);
		Require(key.handled && requests == std::vector<bool>{true, false, true, false} && text_changes == 0 && spinner->GetText() == L"13",
				"Mouse and keyboard host requests do not share one dispatch without internal stepping");
		spinner->SetEnabled(false);
		spinner->Step(true);
		Require(requests.size() == 4 && !spinner->CanStep(true) && !spinner->CanStep(false),
				"Disabled host spinner emitted an edit request");
		spinner->SetEnabled(true);
		spinner->SetStepValue(0);
		spinner->Step(false);
		Require(requests.size() == 4 && !spinner->CanStep(true), "Invalid host configuration emitted an edit request");
		spinner->SetStepValue(3);
		spinner->SetHostStepRequest({});
		Require(!spinner->CanStep(true) && spinner->CanStep(false), "Removing host policy retained permissive boundary buttons");
		spinner->SetNormalizeStep([](double, double, double candidate) { return std::clamp(candidate, -11.0, 13.0); });
		spinner->SetText(L"12");
		Require(spinner->CalculateStep(12, true) == 13, "CalculateStep did not use the existing NormalizeStep policy");
		spinner->Step(true);
		Require(spinner->GetText() == L"13" && !spinner->CanStep(true) && requests.size() == 4,
				"Unconfigured host path changed normalized stepping or continued dispatching host requests");
		spinner->TextChanged.Detach(subscription);
		Pass("NumericSpinnerHostRequestPreservesDefaultContract");
	}
	StyleEditorDialog& Dialog() {
		if (managed_editor && managed_editor->IsOpen())
			return *managed_editor;
		Require(editor->GetStyleEditorDialog() && editor->GetStyleEditorDialog()->IsOpen(), "Style editor did not open");
		return *editor->GetStyleEditorDialog();
	}
	void Open() {
		Require(editor->OpenStyleEditor(Model(), dialogs), "Style editor entry point rejected valid document");
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*Dialog().GetWindow());
	}
	void Click(GuiWindow& window, GuiControl *control, bool enabled = true) {
		trace << "INPUT click " << Narrow(control->GetText()) << '\n'
			  << std::flush;
		window.ForceCalculateSizeImmediately();
		auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
		auto viewport = window.GetClientSize();
		Require(control->GetEnabled() == enabled && control->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= viewport.x && bounds.y2 <= viewport.y, "Native control is hidden, disabled, empty or outside client bounds");
		for (auto *parent = control->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
			auto clip = parent->GetGlobalBounds();
			if (!(bounds.x1 >= clip.x1 && bounds.y1 >= clip.y1 && bounds.x2 <= clip.x2 && bounds.y2 <= clip.y2)) {
				trace << "CLIP control=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n';
				int index = 0;
				for (vl::presentation::compositions::GuiGraphicsComposition *ancestor = control->GetBoundsComposition(); ancestor; ancestor = ancestor->GetParent()) {
					auto rectangle = ancestor->GetGlobalBounds();
					trace << "ancestor " << index++ << '=' << rectangle.x1 << ',' << rectangle.y1 << ',' << rectangle.x2 << ',' << rectangle.y2 << " min=" << static_cast<int>(ancestor->GetMinSizeLimitation()) << '\n';
				}
				trace << std::flush;
				throw std::runtime_error("Native style control is clipped by an ancestor composition");
			}
		}
		smoke::OwnedKeyIo(window).Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		queue.Flush();
	}
	void Click(std::string_view name) {
		trace << "ACTION click " << name << '\n'
			  << std::flush;
		auto& dialog = Dialog();
		Click(*dialog.GetWindow(), dialog.GetControl(name));
	}
	void Type(std::string_view name, wchar_t const *text) {
		trace << "ACTION type " << name << '\n'
			  << std::flush;
		auto& dialog = Dialog();
		auto *control = dynamic_cast<GuiSinglelineTextBox *>(dialog.GetControl(name));
		Require(control, "Expected editable style field");
		Click(*dialog.GetWindow(), control);
		smoke::OwnedKeyIo io(*dialog.GetWindow());
		io.Run(L"!KeyPress:Ctrl+A");
		io.Run(vl::WString(L"!Type:") + text);
		queue.Flush();
		Require(control->GetText() == text, "Native text input did not reach style field " + std::string(name));
	}
	void SelectCombo(std::string_view name, int item) {
		auto& dialog = Dialog();
		auto *combo = dynamic_cast<GuiComboBoxListControl *>(dialog.GetControl(name));
		Require(combo, "Expected style combo");
		auto bounds = combo->GetBoundsComposition()->GetGlobalBounds();
		smoke::OwnedKeyIo(*dialog.GetWindow()).Run(vl::WString(L"!LeftClick:") + vl::itow(bounds.x2 - 6) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		queue.Flush();
		Require(combo->GetSubMenuOpening(), "Native combo arrow did not open its popup");
		auto *popup = combo->GetSubMenu();
		popup->ForceCalculateSizeImmediately();
		auto *list = dynamic_cast<GuiTextList *>(combo->GetContainedListControl());
		list->EnsureItemVisible(item);
		popup->ForceCalculateSizeImmediately();
		smoke::FlushOwnedWindowTasks(*popup);
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		popup->ForceCalculateSizeImmediately();
		auto *row = list->GetArranger()->GetVisibleStyle(item);
		Require(row, "Style combo item lacks actual native row bounds");
		auto cell = row->GetGlobalBounds();
		Require(cell.Width() > 0 && cell.Height() > 0 && cell.x1 >= 0 && cell.y1 >= 0 && cell.x2 <= popup->GetClientSize().x && cell.y2 <= popup->GetClientSize().y, "Style combo item is cropped");
		auto handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
		smoke::OwnedKeyIo(*popup).Run(vl::WString(L"!LeftClick:") + vl::itow((cell.x1 + cell.x2) / 2) + L"," + vl::itow((cell.y1 + cell.y2) / 2));
		MSG close{};
		for (int count = 0; count < 32 && PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&close);
		queue.Flush();
		Require(combo->GetSelectedIndex() == item, "Native combo selection did not publish chosen index");
	}
	void DrainPopup(GuiComboBoxListControl *combo) {
		auto *popup = combo->GetSubMenu();
		if (auto *native = popup->GetNativeWindow()) {
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			MSG close{};
			for (int count = 0; count < 32 && PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&close);
			Require(!PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Font popup close exceeded finite dispatch bound");
		}
		queue.Flush();
	}
	void Closed(HWND handle) {
		MSG message{};
		for (int i = 0; i < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++i)
			DispatchMessageW(&message);
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*owner);
		queue.Flush();
		Require(!editor->GetStyleEditorDialog(), "Closed style dialog was not released");
		Require(owner->GetEnabled(), "Closing style editor did not restore owner modality");
	}
	void Close(std::string_view button) {
		auto handle = windows::GetWindowsForm(Dialog().GetWindow()->GetNativeWindow())->GetWindowHandle();
		Click(button);
		Closed(handle);
	}
	void Fixture() {
		AssFile seed;
		seed.LoadDefault();
		seed.SetScriptInfo("PlayResX", "1280");
		seed.SetScriptInfo("PlayResY", "720");
		seed.Events.front().Text = R"({\rDefault}first 字幕\Nsecond line)";
		seed.Events.front().Start = 1500;
		seed.Events.front().End = 4300;
		auto *other = new AssStyle;
		other->name = "Other";
		other->fontsize = 30;
		other->UpdateData();
		seed.Styles.push_back(*other);
		for (int i = 1; i < 4; ++i) {
			auto *line = new AssDialogue;
			line->Style = i == 2 ? "Other" : "Default";
			line->Text = i == 2 ? R"({\rDefault\i1}reset on another style)" : "unrelated " + std::to_string(i);
			line->Start = 5000 + i * 100;
			line->End = 6300 + i * 200;
			line->Margin = {11 + i, 21 + i, 31 + i};
			seed.Events.push_back(*line);
		}
		WriteAssFileForCore(&seed, "style-editor-input.ass", agi::vfr::Framerate(), "UTF-8", {});
		document.Load("style-editor-input.ass");
		document.SelectMouse(0);
		document.SelectMouse(3, {.ctrl = true});
		document.SelectMouse(0, {.alt = true});
		document.SetTextSelection({.insertion_point = 7, .selection_start = 2, .selection_end = 7});
	}
	void Scenario() {
		auto old_contains = OPT_GET("Subtitle/Font/Use Contains Matching")->GetBool();
		auto old_expand = OPT_GET("Subtitle/Font/Auto Expand List On Input")->GetBool();
		auto restore_font_options = agi::make_scope_exit([&] {
			OPT_SET("Subtitle/Font/Use Contains Matching")->SetBool(old_contains);
			OPT_SET("Subtitle/Font/Auto Expand List On Input")->SetBool(old_expand);
		});
		auto baseline = Lines(document);
		auto selected = document.SelectedRows();
		auto active = document.ActiveLine()->Id;
		auto caret = document.TextSelection();
		Open();
		Require(!owner->GetEnabled(), "Style editor did not enforce owner modality");
		for (auto const *name : {"name", "family", "fontsize", "bold", "italic", "underline", "strikeout", "color0", "color1", "color2", "color3", "margin0", "margin1", "margin2", "align7", "align8", "align9", "align4", "align5", "align6", "align1", "align2", "align3", "outlineWidth", "shadowWidth", "opaque", "scalex", "scaley", "angle", "spacing", "encoding", "previewText", "previewColor", "accept", "cancel", "apply", "help"}) {
			auto *control = Dialog().GetControl(name);
			Require(control && control->GetBoundsComposition()->GetEventuallyVisible(), std::string("Missing visible wx style control ") + name);
			auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
			auto size = Dialog().GetWindow()->GetClientSize();
			Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= size.x && bounds.y2 <= size.y, std::string("Cropped style control ") + name);
		}
		smoke::CaptureAllocation(*Dialog().GetWindow(), "style-editor-initial.bmp");
		auto *window = Dialog().GetWindow();
		auto *native = window->GetNativeWindow();
		auto const handle = windows::GetWindowsForm(native)->GetWindowHandle();
		auto const dpi = GetDpiForWindow(handle);
		Require(dpi != 0, "Style Editor resize requires the actual owner DPI");
		auto const before_size = window->GetClientSize();
		auto const normal = Size(before_size.x + 180, before_size.y + 32);
		std::array<NativeSize, 2> first_allocations{};
		int resize_index = 0;
		for (auto requested : {normal, Size(1, 1), normal, Size(1, 1), normal}) {
			window->SetClientSize(requested);
			window->ForceCalculateSizeImmediately();
			smoke::FlushOwnedWindowTasks(*window);
			queue.Flush();
			Click("name");
			smoke::OwnedKeyIo(*window).Run(L"!KeyPress:Ctrl+A");
			auto *name = dynamic_cast<GuiSinglelineTextBox *>(Dialog().GetControl("name"));
			Require(name && name->GetText().Length() > 0 && name->GetCaretBegin() == TextPos(0, 0) && name->GetCaretEnd() == TextPos(0, name->GetText().Length()), "Resized Style Editor name field did not receive native selection input");
			auto const minimum = window->GetBoundsComposition()->GetCachedMinSize();
			auto const logical = Size(std::max(requested.x, minimum.x), std::max(requested.y, minimum.y));
			auto const allocation = native->GetClientSize();
			RECT client{};
			trace << "style resize=" << resize_index << " hwnd=" << handle << " actual_os_dpi=" << GetDpiForWindow(handle)
				  << " requested=" << requested.x << ',' << requested.y << " minimum=" << minimum.x << ',' << minimum.y
				  << " native=" << allocation.x.value << ',' << allocation.y.value << " font=" << window->GetDisplayFont().size << '\n' << std::flush;
			Require(window->GetNativeWindow() == native && IsWindowVisible(handle) && GetDpiForWindow(handle) == dpi && GetClientRect(handle, &client) &&
						allocation == NativeSize((logical.x * dpi + 95) / 96, (logical.y * dpi + 95) / 96) && native->Convert(allocation) == logical &&
						client.right == allocation.x.value && client.bottom == allocation.y.value,
					"Style Editor client did not use the smallest native extent containing the settled logical allocation");
			auto& first = first_allocations[resize_index % 2];
			if (resize_index < 2)
				first = allocation;
			else
				Require(allocation == first, "Repeated Style Editor resize did not restore the original native allocation");
			auto image = Dialog().GetPreviewImage();
			auto preview = Dialog().GetPreviewComposition()->GetCachedBounds();
			Require(image && image->GetFrame(0)->GetSize() == Size(preview.Width(), preview.Height()), "Resizing stretched a stale preview bitmap instead of re-rendering its ASS viewport");
			Require(Lines(document) == baseline && !document.CanUndo(), "Preview resize mutated the document or history");
			if (resize_index == 0)
				smoke::CaptureAllocation(*window, "style-editor-resized.bmp");
			++resize_index;
		}
		window->SetClientSize(before_size);
		window->ForceCalculateSizeImmediately();
		smoke::FlushOwnedWindowTasks(*window);
		queue.Flush();
		auto numeric_snapshot = [&] {
			auto const& draft = Dialog().Draft();
			return std::array<double, 10>{draft.fontsize, static_cast<double>(draft.Margin[0]), static_cast<double>(draft.Margin[1]), static_cast<double>(draft.Margin[2]), draft.outline_w, draft.shadow_w, draft.scalex, draft.scaley, draft.angle, draft.spacing};
		};
		auto validation_state = [&](wchar_t const *expected) {
			auto *validation = dynamic_cast<GuiLabel *>(Dialog().GetControl("validation"));
			Require(validation, "Style numeric validation must have a visible-field error label");
			bool valid = *expected == L'\0';
			Require(validation->GetText() == expected && validation->GetBoundsComposition()->GetEventuallyVisible() == !valid, "Style numeric validation did not present the exact first field error or clear it after repair");
			Require(Dialog().GetControl("accept")->GetEnabled() == valid && Dialog().GetControl("apply")->GetEnabled() == valid, "Style OK/Apply state disagrees with complete numeric draft validity");
			Require(!owner->GetEnabled() && Lines(document) == baseline && !document.CanUndo() && dialogs->notifications.empty(), "Numeric validation changed owner modality, document, history or emitted a notification");
			if (!valid) {
				Dialog().GetWindow()->ForceCalculateSizeImmediately();
				auto bounds = validation->GetBoundsComposition()->GetGlobalBounds();
				auto size = Dialog().GetWindow()->GetClientSize();
				Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= size.x && bounds.y2 <= size.y, "Style numeric validation is empty or cropped outside the client");
				for (auto *parent = validation->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
					auto clip = parent->GetGlobalBounds();
					Require(bounds.x1 >= clip.x1 && bounds.y1 >= clip.y1 && bounds.x2 <= clip.x2 && bounds.y2 <= clip.y2, "Style numeric validation is clipped by an ancestor");
				}
			}
		};
		auto numeric_revision = document.Revision();
		auto complete_numeric = numeric_snapshot();
		Type("fontsize", L"-");
		Type("angle", L"1.");
		Type("margin2", L"1.5");
		validation_state(L"Font size: value outside allowed range or precision");
		Require(Dialog().GetControl("fontsize")->GetText() == L"-" && Dialog().GetControl("angle")->GetText() == L"1." && Dialog().GetControl("margin2")->GetText() == L"1.5" && numeric_snapshot() == complete_numeric, "Multiple invalid fields replaced raw input or partially published numeric work");
		auto const complete_name = Dialog().Draft().name;
		auto const complete_underline = Dialog().Draft().underline;
		auto const raw_name = Dialog().GetControl("name")->GetText();
		auto *underline = dynamic_cast<GuiSelectableButton *>(Dialog().GetControl("underline"));
		Require(underline, "Style underline must be a native selectable control");
		auto const raw_underline = underline->GetSelected();
		Type("name", L"Uncommitted invalid style");
		Click("underline");
		validation_state(L"Font size: value outside allowed range or precision");
		Require(underline->GetSelected() != raw_underline && Dialog().GetControl("name")->GetText() == L"Uncommitted invalid style" && Dialog().Draft().name == complete_name && Dialog().Draft().underline == complete_underline && numeric_snapshot() == complete_numeric, "Name or checkbox edit published an incomplete style while numeric fields remained invalid");
		smoke::CaptureAllocation(*Dialog().GetWindow(), "style-editor-multiple-invalid.bmp");
		Type("fontsize", L"55.5");
		validation_state(L"Rotation: value outside allowed range or precision");
		Require(numeric_snapshot() == complete_numeric && Dialog().GetControl("angle")->GetText() == L"1." && Dialog().GetControl("margin2")->GetText() == L"1.5", "Repairing the first field published an incomplete numeric snapshot or rewrote later errors");
		Type("angle", L"20.5");
		validation_state(L"Vertical margin: value outside allowed range or precision");
		Require(numeric_snapshot() == complete_numeric && Dialog().GetControl("fontsize")->GetText() == L"55.5" && Dialog().GetControl("margin2")->GetText() == L"1.5", "Repairing rotation published work before the integer margin was valid");
		Type("name", raw_name.Buffer());
		Click("underline");
		validation_state(L"Vertical margin: value outside allowed range or precision");
		Require(Dialog().GetControl("name")->GetText() == raw_name && underline->GetSelected() == raw_underline && Dialog().Draft().name == complete_name && Dialog().Draft().underline == complete_underline && numeric_snapshot() == complete_numeric, "Restoring raw nonnumeric controls bypassed the remaining numeric validation");
		Type("margin2", L"-32");
		validation_state(L"");
		Require(Dialog().Draft().fontsize == 55.5 && Dialog().Draft().angle == 20.5 && Dialog().Draft().Margin[2] == -32 && document.Revision() == numeric_revision, "Complete numeric repair did not atomically publish all repaired values without history");
		smoke::CaptureAllocation(*Dialog().GetWindow(), "style-editor-numeric-repaired.bmp");
		Pass("StyleEditorFirstNumericErrorAndAtomicDraftRepair");
		auto preview_text = Dialog().GetControl("previewText")->GetText();
		Click("previewText");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Ctrl+A");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Delete");
		queue.Flush();
		Require(Dialog().GetControl("previewText")->GetText() == L"", "Numeric boundary fixture did not clear preview glyphs");
		struct NumericContract {
			char const *name;
			double minimum, maximum, step;
			int places;
			wchar_t const *lower, *upper;
		};
		std::array<NumericContract, 10> const numeric_contracts{{
			{.name = "fontsize", .minimum = 0, .maximum = 10000, .step = 1, .places = 1, .lower = L"0", .upper = L"10000"},
			{.name = "margin0", .minimum = -10000, .maximum = 10000, .step = 1, .places = 0, .lower = L"-10000", .upper = L"10000"},
			{.name = "margin1", .minimum = -10000, .maximum = 10000, .step = 1, .places = 0, .lower = L"-10000", .upper = L"10000"},
			{.name = "margin2", .minimum = -10000, .maximum = 10000, .step = 1, .places = 0, .lower = L"-10000", .upper = L"10000"},
			{.name = "outlineWidth", .minimum = 0, .maximum = 1000, .step = 0.1, .places = 1, .lower = L"0", .upper = L"1000"},
			{.name = "shadowWidth", .minimum = 0, .maximum = 1000, .step = 0.1, .places = 1, .lower = L"0", .upper = L"1000"},
			{.name = "scalex", .minimum = 0, .maximum = 10000, .step = 0.1, .places = 1, .lower = L"0", .upper = L"10000"},
			{.name = "scaley", .minimum = 0, .maximum = 10000, .step = 0.1, .places = 1, .lower = L"0", .upper = L"10000"},
			{.name = "angle", .minimum = -360, .maximum = 360, .step = 0.1, .places = 1, .lower = L"-360", .upper = L"360"},
			{.name = "spacing", .minimum = 0, .maximum = 1000, .step = 0.1, .places = 1, .lower = L"0", .upper = L"1000"},
		}};
		for (std::size_t i = 0; i < numeric_contracts.size(); ++i) {
			auto const& contract = numeric_contracts[i];
			auto *spinner = dynamic_cast<generated::NumericSpinner *>(Dialog().GetControl(std::string(contract.name) + "Spinner"));
			Require(spinner && spinner->ConfigurationValid() && spinner->GetMinimum() == contract.minimum && spinner->GetMaximum() == contract.maximum && spinner->GetStepValue() == contract.step && spinner->GetDecimalPlaces() == contract.places, "Compiled style numeric contract changed for " + std::string(contract.name));
			auto restore = Dialog().GetControl(contract.name)->GetText();
			Type(contract.name, contract.lower);
			validation_state(L"");
			Require(numeric_snapshot()[i] == contract.minimum, "Legal lower boundary was not published for " + std::string(contract.name));
			Type(contract.name, contract.upper);
			validation_state(L"");
			Require(numeric_snapshot()[i] == contract.maximum, "Legal upper boundary was not published for " + std::string(contract.name));
			Type(contract.name, restore.Buffer());
		}
		struct InvalidNumericInput {
			char const *name;
			wchar_t const *text, *error;
		};
		for (auto const& input : {
				 InvalidNumericInput{.name = "fontsize", .text = L"-0.1", .error = L"Font size: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "scalex", .text = L"10000.1", .error = L"Scale X: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "outlineWidth", .text = L"1000.1", .error = L"Outline: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "angle", .text = L"-360.1", .error = L"Rotation: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "angle", .text = L"360.1", .error = L"Rotation: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "margin0", .text = L"-10001", .error = L"Left margin: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "margin1", .text = L"10001", .error = L"Right margin: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "spacing", .text = L"1.25", .error = L"Spacing: value outside allowed range or precision"},
				 InvalidNumericInput{.name = "margin2", .text = L"2.5", .error = L"Vertical margin: value outside allowed range or precision"},
			 }) {
			auto restore = Dialog().GetControl(input.name)->GetText();
			Type(input.name, input.text);
			validation_state(input.error);
			Require(Dialog().GetControl(input.name)->GetText() == input.text, "Out-of-range or overprecision input lost its raw draft");
			Type(input.name, restore.Buffer());
			validation_state(L"");
		}
		Require(document.Revision() == numeric_revision, "Numeric boundary editing created history");
		Type("previewText", preview_text.Buffer());
		Pass("StyleEditorTenNumericContractsAndBoundaryInputs");
		Type("angle", L"1.");
		Click("scalex");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Ctrl+A");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Delete");
		queue.Flush();
		Require(Dialog().GetControl("scalex")->GetText() == L"", "Scale empty-input fixture did not clear its native editor");
		Click("fontsize");
		Require(Dialog().GetControl("scalex")->GetText() == L"100.0", "Empty scale did not restore its XML default on blur; raw=" + Narrow(Dialog().GetControl("scalex")->GetText()));
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Ctrl+A");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Delete");
		queue.Flush();
		Require(Dialog().GetControl("fontsize")->GetText() == L"", "Font-size empty-input fixture did not clear its native editor");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Enter");
		queue.Flush();
		Require(Dialog().IsOpen() && Dialog().GetControl("fontsize")->GetText() == L"48.0", "Enter did not restore empty font size without accepting another invalid field; raw=" + Narrow(Dialog().GetControl("fontsize")->GetText()));
		validation_state(L"Rotation: value outside allowed range or precision");
		Type("angle", L"20.5");
		validation_state(L"");
		Pass("StyleEditorEmptyBlurAndEnterKeepNumericDefaults");
		Type("fontsize", L"not a number");
		Require(!Dialog().GetControl("accept")->GetEnabled() && !Dialog().GetControl("apply")->GetEnabled() && dialogs->notifications.empty(), "Invalid numeric draft did not silently disable acceptance");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Enter");
		queue.Flush();
		Require(Dialog().IsOpen() && !document.CanUndo() && dialogs->notifications.empty(), "Enter accepted an invalid numeric draft or emitted a per-keystroke notification");
		Type("fontsize", L"44.5");
		Require(Dialog().GetControl("accept")->GetEnabled() && Dialog().GetControl("apply")->GetEnabled(), "Valid numeric draft did not enable acceptance");
		Click("numericUp0");
		Require(Dialog().Draft().fontsize == 45.5, "Font-size spinner did not use wx 1-point step");
		Type("margin0", L"-120");
		Type("margin1", L"175");
		Type("margin2", L"32");
		Type("outlineWidth", L"3.5");
		Type("shadowWidth", L"4.2");
		Type("scalex", L"115");
		Type("scaley", L"85");
		Type("angle", L"12.5");
		Type("spacing", L"1.5");
		OPT_SET("Subtitle/Font/Use Contains Matching")->SetBool(true);
		OPT_SET("Subtitle/Font/Auto Expand List On Input")->SetBool(true);
		Type("family", L"New");
		auto *family_combo = dynamic_cast<GuiComboBoxListControl *>(Dialog().GetControl("familyCombo"));
		auto *family_items = dynamic_cast<GuiTextList *>(Dialog().GetControl("familyItems"));
		auto observe_family_popup = [&](char const *phase, bool check_anchor = false) {
			auto *combo = dynamic_cast<GuiComboBoxListControl *>(Dialog().GetControl("familyCombo"));
			auto *list = dynamic_cast<GuiTextList *>(Dialog().GetControl("familyItems"));
			auto *menu = combo->GetSubMenu();
			if (check_anchor)
				menu->ForceCalculateSizeImmediately();
			auto *popup_window = menu->GetNativeWindow();
			auto const popup = popup_window ? windows::GetWindowsForm(popup_window)->GetWindowHandle() : nullptr;
			auto const dialog = windows::GetWindowsForm(Dialog().GetWindow()->GetNativeWindow())->GetWindowHandle();
			RECT client{};
			POINT popup_origin{};
			bool const have_client = GetClientRect(popup, &client) && ClientToScreen(popup, &popup_origin);
			auto const dialog_dpi = GetDpiForWindow(dialog);
			trace << phase << " query=" << Narrow(Dialog().GetControl("family")->GetText()) << " row=" << list->GetSelectedItemIndex()
				  << " selected=" << combo->GetSelectedIndex() << " open=" << combo->GetSubMenuOpening()
				  << " live=" << IsWindow(popup) << " popup=" << popup << " dialog=" << dialog << " owner=" << GetWindow(popup, GW_OWNER)
				  << " client=" << client.right << ',' << client.bottom << " origin=" << popup_origin.x << ',' << popup_origin.y
				  << " dpi=" << dialog_dpi << ',' << GetDpiForWindow(popup) << " font=" << Dialog().GetWindow()->GetDisplayFont().size << '\n' << std::flush;
			if (check_anchor) {
				POINT dialog_origin{};
				Require(have_client && ClientToScreen(dialog, &dialog_origin) && IsWindowVisible(popup) && GetWindow(popup, GW_OWNER) == dialog && GetDpiForWindow(popup) != 0,
						"Style font popup is not a live native window attached to the current dialog");
				auto const anchor = combo->GetBoundsComposition()->GetGlobalBounds();
				auto const left = dialog_origin.x + anchor.x1 * dialog_dpi / 96;
				auto const top = dialog_origin.y + anchor.y1 * dialog_dpi / 96;
				auto const right = left + (anchor.Width() * dialog_dpi + 95) / 96;
				auto const bottom = top + (anchor.Height() * dialog_dpi + 95) / 96;
				trace << "anchor=" << left << ',' << top << ',' << right << ',' << bottom << '\n' << std::flush;
				Require(client.right > 0 && client.bottom > 0 && (popup_origin.x == left || popup_origin.x + client.right == right) &&
							(popup_origin.y == bottom || popup_origin.y + client.bottom == top),
						"Style font popup client origin is not anchored to the native combo edge");
			}
			return popup;
		};
		observe_family_popup("contains", true);
		Require(family_combo->GetSubMenuOpening() && family_items->GetItems().Count() == 2 && family_items->GetSelectedItemIndex() == 1 && family_combo->GetSelectedIndex() == -1, "Contains matching did not highlight the first match while retaining the complete uncommitted list");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
		queue.Flush();
		observe_family_popup("escape before drain");
		DrainPopup(family_combo);
		observe_family_popup("escape after drain");
		MSG pending_close{};
		bool const dialog_close_pending = PeekMessageW(&pending_close, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE) != FALSE;
		trace << "escape pending dialog close=" << dialog_close_pending << '\n' << std::flush;
		Require(!dialog_close_pending, "Escape queued a native close for the Style Editor after dismissing its font popup");
		Require(IsWindowVisible(handle) && Dialog().IsOpen() && !family_combo->GetSubMenuOpening() && Dialog().GetControl("family")->GetText() == L"New", "Escape committed the match, changed typed query or cancelled the style dialog instead of dismissing its font popup");
		OPT_SET("Subtitle/Font/Use Contains Matching")->SetBool(false);
		Type("family", L"Roman");
		observe_family_popup("contains-only while in prefix mode");
		Require(!family_combo->GetSubMenuOpening() && family_items->GetSelectedItemIndex() == -1, "Prefix mode opened a popup or kept a highlight for a contains-only match");
		Type("family", L"Times");
		observe_family_popup("prefix", true);
		Require(family_combo->GetSubMenuOpening() && family_items->GetSelectedItemIndex() == 1 && family_combo->GetSelectedIndex() == -1 &&
					Dialog().GetControl("family")->GetText() == L"Times",
				"Prefix mode did not auto-expand without replacing the typed query");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Enter");
		queue.Flush();
		DrainPopup(family_combo);
		Require(Dialog().IsOpen() && !family_combo->GetSubMenuOpening() && Dialog().GetControl("family")->GetText() == L"Times New Roman" && !document.CanUndo(), "Enter in the family popup did not commit its actual highlighted name without accepting the whole style dialog");
		OPT_SET("Subtitle/Font/Auto Expand List On Input")->SetBool(false);
		SelectCombo("familyCombo", 1);
		Require(Dialog().Draft().font == "Times New Roman", "Inline family combo did not commit selected font face");
		SelectCombo("variant", 0);
		SelectCombo("encoding", 4);
		Click("bold");
		Click("italic");
		Click("underline");
		Click("strikeout");
		Click("opaque");
		for (int alignment : {7, 8, 9, 4, 5, 6, 1, 2, 3, 9}) {
			Click("align" + std::to_string(alignment));
			Require(Dialog().Draft().alignment == alignment, "Native numpad alignment button did not publish its value");
		}
		Type("previewText", L"Style preview 字幕\\Nsecond line");
		auto revision = document.Revision();
		Require(Lines(document) == baseline && document.Revision() == revision && !document.CanUndo(), "Style preview mutated committed document/history");
		smoke::CaptureAllocation(*Dialog().GetWindow(), "style-editor-edited.bmp");
		Click("color0");
		auto *color = Dialog().GetColorDialog();
		Require(color && color->IsOpen(), "Primary swatch did not launch color picker");
		color->SetScreenSource(nullptr);
		auto color_handle = windows::GetWindowsForm(color->GetWindow()->GetNativeWindow())->GetWindowHandle();
		Click(*color->GetWindow(), color->GetValueEditor());
		smoke::OwnedKeyIo color_io(*color->GetWindow());
		color_io.Run(L"!KeyPress:Ctrl+A");
		color_io.Run(L"!Type:&H44CC22&");
		Click(*color->GetWindow(), color->GetAlphaEditor(true));
		color_io.Run(L"!KeyPress:Ctrl+A");
		color_io.Run(L"!Type:&H40&");
		Click(*color->GetWindow(), color->GetButton(ColorPickerAction::Accept));
		MSG close{};
		for (int i = 0; i < 32 && PeekMessageW(&close, color_handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++i)
			DispatchMessageW(&close);
		queue.Flush();
		Type("name", L"Renamed,Style");
		dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		Click("apply");
		Require(document.Revision() == revision && Lines(document) == baseline && Dialog().IsOpen(), "Cancelled rename committed or closed style editor");
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		Click("apply");
		auto style = document.ActiveStyle();
		Require(style && style->name == "Renamed;Style" && style->fontsize == 45.5 && style->bold && style->italic && style->underline && style->strikeout && style->alignment == 9 && style->Margin == std::array<int, 3>{-120, 175, 32} && style->borderstyle == 3 && style->outline_w == 3.5 && style->shadow_w == 4.2 && style->scalex == 115 && style->scaley == 85 && style->angle == 12.5 && style->spacing == 1.5 && style->primary == agi::Color(0x22, 0xCC, 0x44, 0x40), "Apply did not commit all edited ASS style fields");
		Require(document.ReadOnlyFile()->Events.front().Text.get().find("\\rRenamed;Style") != std::string::npos, "Rename did not rewrite exact reset references");
		auto committed = Lines(document);
		Require(committed[2].style == "Other" && committed[2].text.find("\\rRenamed;Style") != std::string::npos, "Rename missed another style's reset or changed its style field");
		for (std::size_t i = 0; i < baseline.size(); ++i)
			Require(committed[i].id == baseline[i].id && committed[i].start == baseline[i].start && committed[i].end == baseline[i].end && committed[i].margins == baseline[i].margins, "Style edit silently resampled dialogues");
		Require(document.SelectedRows() == selected && document.ActiveLine()->Id == active && document.TextSelection().insertion_point == caret.insertion_point, "Style edit lost active line, selected identities or caret");
		Type("fontsize", L"99");
		auto applied_revision = document.Revision();
		auto complete_after_apply = numeric_snapshot();
		Type("fontsize", L"-");
		Type("angle", L"1.");
		auto *after_apply_validation = Dialog().GetControl("validation");
		Require(after_apply_validation && after_apply_validation->GetText() == L"Font size: value outside allowed range or precision" && after_apply_validation->GetBoundsComposition()->GetEventuallyVisible() && !Dialog().GetControl("accept")->GetEnabled() && !Dialog().GetControl("apply")->GetEnabled(), "Invalid edit after Apply did not expose its field error and block acceptance");
		Require(numeric_snapshot() == complete_after_apply && document.Revision() == applied_revision && Lines(document) == committed && document.ActiveStyle()->fontsize == 45.5 && document.ActiveStyle()->angle == 12.5 && !owner->GetEnabled(), "Invalid edit after Apply leaked into the committed style, dialogue history or owner modality");
		Close("cancel");
		Require(document.ActiveStyle()->fontsize == 45.5 && document.ActiveStyle()->angle == 12.5 && document.Revision() == applied_revision && Lines(document) == committed && owner->GetEnabled(), "Cancel rolled back Apply, leaked later invalid draft or failed to restore its owner");
		Pass("StyleEditorInvalidDraftAfterApplyCancelKeepsAppliedTransaction");
		Pass("StyleEditorNativeControlsPreviewApplyCancelPreserveDialogueState");
		Require(document.Undo() && Lines(document) == baseline && document.ActiveStyle()->name == "Default" && !document.IsModified(), "One undo did not restore combined style/reference transaction and saved checkpoint");
		Require(document.Redo() && Lines(document) == committed && document.ActiveStyle()->name == "Renamed;Style", "Redo did not restore combined style/reference transaction");
		Pass("StyleEditorRenameUndoRedoPreserveBookmarksAndSavedCheckpoint");
		Open();
		revision = document.Revision();
		OPT_SET("Subtitle/Font/Auto Expand List On Input")->SetBool(true);
		Type("family", L"Times");
		auto const closing_popup = observe_family_popup("before native dialog close", true);
		auto const closing_dialog = windows::GetWindowsForm(Dialog().GetWindow()->GetNativeWindow())->GetWindowHandle();
		Dialog().GetWindow()->Close();
		Closed(closing_dialog);
		Require(!IsWindowVisible(closing_popup) && document.Revision() == revision && Lines(document) == committed,
				"Closing Style Editor left its font popup visible or changed the document");
		Open();
		Type("family", L"Times");
		observe_family_popup("after native dialog reopen", true);
		auto *reopened_combo = dynamic_cast<GuiComboBoxListControl *>(Dialog().GetControl("familyCombo"));
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
		DrainPopup(reopened_combo);
		Require(!reopened_combo->GetSubMenuOpening(), "Reopened Style Editor did not dismiss its own popup");
		OPT_SET("Subtitle/Font/Auto Expand List On Input")->SetBool(false);
		revision = document.Revision();
		Type("name", L"Other");
		auto notification_count = dialogs->notifications.size();
		Click("apply");
		Require(dialogs->notifications.size() == notification_count + 1 && dialogs->notifications.back() == std::pair<std::string, std::string>{"Style name conflict", "There is already a style with this name. Please choose another name."}, "Name conflict did not use the exact wx notification contract");
		Require(document.Revision() == revision && Dialog().IsOpen(), "Conflicting style name was committed");
		Type("name", L"*Other");
		notification_count = dialogs->notifications.size();
		auto prompts_before = dialogs->prompts;
		Click("apply");
		Require(dialogs->notifications.size() == notification_count + 1 && dialogs->notifications.back() == std::pair<std::string, std::string>{"Style name conflict", "There is already a style with this name. Please choose another name."} && dialogs->prompts == prompts_before && document.Revision() == revision && Lines(document) == committed, "Compatible non-exact conflict was not rejected before rename interaction without mutation");
		Type("name", L"No references renamed");
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Close("accept");
		Require(Lines(document) == committed && document.ReadOnlyFile()->GetScriptInfo("PlayResX") == "1280" && document.ReadOnlyFile()->GetScriptInfo("PlayResY") == "720", "Rename No changed references or document resolution");
		Pass("StyleEditorConflictAndRenameNoRespectWxChoices");
		Open();
		revision = document.Revision();
		document.ApplyText("external mutation", document.TextSelection(), document.TextSelection());
		Type("fontsize", L"66");
		notification_count = dialogs->notifications.size();
		Click("apply");
		Require(dialogs->notifications.size() == notification_count + 1 && dialogs->notifications.back().first == "Style Editor", "Stale-source error did not use the injected notification boundary");
		Require(document.Revision() == revision + 1 && Dialog().IsOpen(), "Stale style editor committed into replaced source");
		Close("cancel");
		document.SaveAs("style-editor-output.ass");
		Require(!document.IsModified(), "Style document save did not set checkpoint");
		std::ofstream state("style-editor-expected.txt");
		state << "name=No references renamed\nfont-size=45.5\nscale=115,85\nangle=12.5\nspacing=1.5\nresolution=1280,720\nrename-references=No\n";
		document.New();
		auto close_from_sink = [&] {
			auto *dialog = editor->GetStyleEditorDialog();
			auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
			dialog->GetWindow()->Close();
			MSG close{};
			for (int count = 0; count < 32 && PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&close);
		};
		Open();
		Type("name", L"Closed during rename prompt");
		revision = document.Revision();
		dialogs->decisions.push_back(agi::InteractionResult::Yes);
		dialogs->on_request = close_from_sink;
		Click("apply");
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*owner);
		queue.Flush();
		trace << "reentrant prompt present=" << static_cast<bool>(editor->GetStyleEditorDialog()) << " revision=" << document.Revision() << " expected=" << revision << " style=" << document.ActiveStyle()->name << " undo=" << document.CanUndo() << '\n'
			  << std::flush;
		Require(!editor->GetStyleEditorDialog() && document.Revision() == revision && document.ActiveStyle()->name == "Default" && !document.CanUndo(), "Reentrant rename prompt close committed after its style owner was destroyed");
		Open();
		document.ApplyText("notification closure", document.TextSelection(), document.TextSelection());
		revision = document.Revision();
		dialogs->on_notification = close_from_sink;
		Click("apply");
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*owner);
		queue.Flush();
		Require(!editor->GetStyleEditorDialog() && document.Revision() == revision && document.ActiveStyle()->name == "Default", "Reentrant notification close mutated or accessed the destroyed style owner");
		Pass("StyleEditorRejectsChangedDocumentAuthority");
	}
	void ManagedScenario() {
		document.New();
		auto baseline = Lines(document);
		auto selected = document.SelectedRows();
		auto active = document.ActiveLine()->Id;
		auto open = [&](AssStyle const& initial, int index) {
			managed_editor = std::make_unique<StyleEditorDialog>(initial, Model(), document.ReadOnlyFile()->GetTransientFonts(), [this, index](AssStyle const& edited) mutable {
					trace << "managed callback index=" << index << " name=" << edited.name << '\n' << std::flush;
					int next = index == -1 ? static_cast<int>(document.ReadOnlyFile()->Styles.size()) : index;
					document.ApplyManagedStyle(index, edited, false);
					index = next;
					return true; }, [] {}, dialogs);
			managed_editor->Show(*owner);
			queue.Flush();
			smoke::FlushOwnedWindowTasks(*managed_editor->GetWindow());
		};
		Require(document.BeginFontPreview(), "Cannot stage Font preview at the Style publication boundary");
		auto font_selection = *document.EffectiveFontSelectionAtCaret(Model());
		font_selection.point_size += 7;
		Require(document.PreviewFontSelection(font_selection, Model()) && Lines(document) != baseline, "Font preview fixture did not publish temporary tags");
		AssStyle created;
		created.name = "Managed new";
		open(created, -1);
		Type("fontsize", L"40");
		Click("apply");
		Require(document.ReadOnlyFile()->Styles.size() == 2 && document.ReadOnlyFile()->Styles.back().name == "Managed new" && document.ReadOnlyFile()->Styles.back().fontsize == 40, "Managed New did not insert the complete accepted style once");
		Type("fontsize", L"72");
		Close("cancel");
		managed_editor.reset();
		Require(document.ReadOnlyFile()->Styles.back().fontsize == 40 && Lines(document) == baseline && document.SelectedRows() == selected && document.ActiveLine()->Id == active, "Managed New Cancel leaked draft or changed dialogue identity/selection");
		Require(document.Undo() && document.ReadOnlyFile()->Styles.size() == 1 && !document.IsModified(), "Managed New undo did not restore saved baseline");
		Require(document.Redo() && document.ReadOnlyFile()->Styles.size() == 2, "Managed New redo did not reinsert accepted style");
		AssStyle copied(document.ReadOnlyFile()->Styles.back());
		copied.name = "Managed copy";
		open(copied, -1);
		Close("accept");
		managed_editor.reset();
		Require(document.ReadOnlyFile()->Styles.size() == 3 && document.ReadOnlyFile()->Styles.back().fontsize == 40 && document.ReadOnlyFile()->Styles.back().name == "Managed copy" && Lines(document) == baseline, "Managed Copy did not preserve copied fields and leave all dialogues untouched");
		AssFile duplicate(*document.ReadOnlyFile());
		auto *later = new AssStyle;
		later->name = "Default";
		later->fontsize = 77;
		later->UpdateData();
		duplicate.Styles.push_back(*later);
		WriteAssFileForCore(&duplicate, "style-editor-duplicates.ass", agi::vfr::Framerate(), "UTF-8", {});
		document.Load("style-editor-duplicates.ass");
		auto original = Lines(document);
		open(document.ReadOnlyFile()->Styles.front(), 0);
		auto revision = document.Revision();
		auto notification_count = dialogs->notifications.size();
		Click("apply");
		trace << "duplicate notifications before=" << notification_count << " after=" << dialogs->notifications.size() << " last=" << (dialogs->notifications.empty() ? "none" : dialogs->notifications.back().first) << '\n'
			  << std::flush;
		Require(dialogs->notifications.size() == notification_count + 1 && dialogs->notifications.back() == std::pair<std::string, std::string>{"Style name conflict", "There is already a style with this name. Please choose another name."}, "Non-winning duplicate did not report the exact wx conflict through the injected sink");
		Require(document.Revision() == revision && document.ReadOnlyFile()->Styles.front().fontsize == 48 && document.ReadOnlyFile()->Styles.back().fontsize == 77, "Non-winning duplicate edited the last-compatible winner or relaxed wx conflict validation");
		Type("name", L"Unique earlier definition");
		Close("accept");
		managed_editor.reset();
		Require(document.ReadOnlyFile()->Styles.front().name == "Unique earlier definition" && document.ReadOnlyFile()->Styles.front().fontsize == 48 && document.ReadOnlyFile()->Styles.back().name == "Default" && document.ReadOnlyFile()->Styles.back().fontsize == 77 && Lines(document) == original, "Indexed editing did not rename only the selected earlier non-winning definition");
		Require(document.Undo() && document.ReadOnlyFile()->Styles.front().name == "Default" && document.ReadOnlyFile()->Styles.front().fontsize == 48 && document.ReadOnlyFile()->Styles.back().name == "Default" && document.ReadOnlyFile()->Styles.back().fontsize == 77 && Lines(document) == original, "Indexed duplicate undo failed to restore both definitions in order without changing dialogue identity");
		Pass("StyleEditorManagedNewCopyAndExactDuplicateTransactions");
	}

	void PrimaryEntryAndLocation() {
		SubtitleDocument primary_document;
		SubtitleLoader primary_loader;
		primary_document.Load("style-editor-input.ass");
		GuiWindow primary(theme::ThemeName::Window);
		primary.SetClientSize(Size(1100, 1040));
		WorkspaceWindow workspace(primary, primary_document, primary_loader, dialogs, dialogs,
								  [this](auto const& error) { errors.push_back(Describe(error)); });
		primary.ShowDeactivated();
		primary.ForceCalculateSizeImmediately();
		auto baseline = Lines(primary_document);
		trace << "primary baseline undo=" << primary_document.CanUndo() << " revision=" << primary_document.Revision() << '\n'
			  << std::flush;
		auto *entry = workspace.Editor().GetStyleEditButton();
		Require(entry && entry->GetText() == L"Edit" && entry->GetEnabled(), "Compiled primary metadata Edit entry is missing or disabled for an assigned style");
		OPT_SET("Tool/Style Editor/Last/X")->SetInt(-1);
		OPT_SET("Tool/Style Editor/Last/Y")->SetInt(-1);
		OPT_SET("Tool/Style Editor/Last/Width")->SetInt(-1);
		OPT_SET("Tool/Style Editor/Last/Height")->SetInt(-1);
		smoke::FlushOwnedWindowTasks(primary);
		auto open = [&]() -> StyleEditorDialog& {
			Click(primary, entry);
			queue.Flush();
			auto *dialog = workspace.Editor().GetStyleEditorDialog();
			Require(dialog && dialog->IsOpen() && !primary.GetEnabled() && dialog->Draft().name == "Default", "Native primary metadata Edit did not open the assigned style");
			auto minimum = dialog->GetWindow()->GetBoundsComposition()->GetCachedMinSize();
			auto client = dialog->GetWindow()->GetClientSize();
			Require(client.x >= minimum.x && client.y >= minimum.y, "Style first native layout is below its intrinsic minimum");
			return *dialog;
		};
		auto cancel = [&](StyleEditorDialog& dialog) {
			auto handle = windows::GetWindowsForm(dialog.GetWindow()->GetNativeWindow())->GetWindowHandle();
			Click(*dialog.GetWindow(), dialog.GetControl("cancel"));
			MSG close{};
			for (int count = 0; count < 32 && PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&close);
			queue.Flush();
			if (auto *pending = workspace.Editor().GetStyleEditorDialog())
				trace << "primary native-close opening=" << pending->GetWindow()->GetOpening() << " logical-open-or-pending=" << pending->IsOpen() << '\n'
					  << std::flush;
			smoke::FlushOwnedWindowTasks(primary);
			queue.Flush();
			trace << "primary cancel dialog=" << static_cast<bool>(workspace.Editor().GetStyleEditorDialog()) << " owner=" << primary.GetEnabled() << " lines=" << (Lines(primary_document) == baseline) << " undo=" << primary_document.CanUndo() << " revision=" << primary_document.Revision() << '\n'
				  << std::flush;
			Require(!workspace.Editor().GetStyleEditorDialog() && primary.GetEnabled() && Lines(primary_document) == baseline && !primary_document.CanUndo(), "Primary Style Cancel changed the document or failed to restore its owner");
		};
		auto& first = open();
		smoke::CaptureAllocation(primary, "style-primary-metadata-entry.bmp");
		smoke::CaptureAllocation(*first.GetWindow(), "style-primary-initial.bmp");
		auto *native = first.GetWindow()->GetNativeWindow();
		auto bounds = native->GetBounds();
		native->SetBounds(NativeRect(NativePoint(bounds.x1 + 20, bounds.y1 + 15), NativeSize(bounds.Width() + 60, bounds.Height() + 40)));
		auto saved = native->GetBounds();
		Require(OPT_GET("Tool/Style Editor/Last/X")->GetInt() == saved.x1.value && OPT_GET("Tool/Style Editor/Last/Y")->GetInt() == saved.y1.value && OPT_GET("Tool/Style Editor/Last/Width")->GetInt() == saved.Width().value && OPT_GET("Tool/Style Editor/Last/Height")->GetInt() == saved.Height().value && !OPT_GET("Tool/Style Editor/Maximized")->GetBool(), "Style location did not store its physical move/size/state");
		cancel(first);
		saved = NativeRect(NativePoint(OPT_GET("Tool/Style Editor/Last/X")->GetInt(), OPT_GET("Tool/Style Editor/Last/Y")->GetInt()), NativeSize(OPT_GET("Tool/Style Editor/Last/Width")->GetInt(), OPT_GET("Tool/Style Editor/Last/Height")->GetInt()));
		trace << "primary persisted-after-close=" << saved.x1.value << "," << saved.y1.value << "," << saved.Width().value << "," << saved.Height().value << '\n'
			  << std::flush;
		auto& reopened = open();
		auto restored = reopened.GetWindow()->GetNativeWindow()->GetBounds();
		trace << "primary saved=" << saved.x1.value << "," << saved.y1.value << "," << saved.Width().value << "," << saved.Height().value << " restored=" << restored.x1.value << "," << restored.y1.value << "," << restored.Width().value << "," << restored.Height().value << " minimum=" << reopened.GetWindow()->GetBoundsComposition()->GetCachedMinSize().x << "," << reopened.GetWindow()->GetBoundsComposition()->GetCachedMinSize().y << '\n'
			  << std::flush;
		Require(reopened.GetWindow()->GetNativeWindow()->GetBounds() == saved, "Style did not restore the saved physical location and size");
		smoke::CaptureAllocation(*reopened.GetWindow(), "style-primary-restored.bmp");
		cancel(reopened);
		OPT_SET("Tool/Style Editor/Last/X")->SetInt(1000000);
		OPT_SET("Tool/Style Editor/Last/Y")->SetInt(1000000);
		OPT_SET("Tool/Style Editor/Last/Width")->SetInt(120);
		OPT_SET("Tool/Style Editor/Last/Height")->SetInt(120);
		auto& clamped = open();
		auto clamped_bounds = clamped.GetWindow()->GetNativeWindow()->GetBounds();
		RECT rectangle{.left = static_cast<LONG>(clamped_bounds.x1.value), .top = static_cast<LONG>(clamped_bounds.y1.value), .right = static_cast<LONG>(clamped_bounds.x2.value), .bottom = static_cast<LONG>(clamped_bounds.y2.value)};
		auto monitor = MonitorFromRect(&rectangle, MONITOR_DEFAULTTONULL);
		MONITORINFO info{.cbSize = sizeof(MONITORINFO)};
		Require(monitor && GetMonitorInfoW(monitor, &info) && rectangle.left >= info.rcWork.left && rectangle.top >= info.rcWork.top && rectangle.right <= info.rcWork.right && rectangle.bottom <= info.rcWork.bottom, "Offscreen stored Style location was not monitor-clamped at its fitted minimum");
		auto *owner_screen = GetCurrentController()->ScreenService()->GetScreen(primary.GetNativeWindow());
		Require(owner_screen != nullptr, "Primary Style owner has no fallback monitor");
		auto work_area = owner_screen->GetClientBounds();
		Require(clamped_bounds.x1.value == std::max(work_area.x1.value, work_area.x2.value - 1 - clamped_bounds.Width().value) && clamped_bounds.y1.value == std::max(work_area.y1.value, work_area.y2.value - 1 - clamped_bounds.Height().value), "Offscreen Style did not clamp original saved coordinates to the wx inclusive work-area edges");
		trace << "primary offscreen exact=" << clamped_bounds.x1.value << "," << clamped_bounds.y1.value << " work=" << work_area.x1.value << "," << work_area.y1.value << "," << work_area.x2.value << "," << work_area.y2.value << '\n'
			  << std::flush;
		smoke::CaptureAllocation(*clamped.GetWindow(), "style-primary-offscreen-clamped.bmp");
		cancel(clamped);
		auto type_metadata = [&](GuiSinglelineTextBox *field, wchar_t const *text) {
			Click(primary, field);
			auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
			writer->SetText(text);
			Require(writer->Submit(), "Fake metadata clipboard fixture failed");
			smoke::OwnedKeyIo(primary).Run(L"!KeyPress:Ctrl+A");
			smoke::OwnedKeyIo(primary).Run(L"!KeyPress:Ctrl+V");
			queue.Flush();
			Require(field->GetText() == text, "Native metadata draft did not reach the primary field");
		};
		auto *actor = workspace.Editor().GetActorEditor();
		auto *effect = workspace.Editor().GetEffectEditor();
		auto committed_actor = primary_document.ActiveLine()->Actor.get();
		auto committed_effect = primary_document.ActiveLine()->Effect.get();
		type_metadata(actor, L"draft actor Ω");
		type_metadata(effect, L"draft effect 字幕");
		auto drafts_preserved = [&] {
			Require(actor->GetText() == L"draft actor Ω" && effect->GetText() == L"draft effect 字幕" && primary_document.ActiveLine()->Actor.get() == committed_actor && primary_document.ActiveLine()->Effect.get() == committed_effect, "External style publication discarded or committed unrelated metadata drafts");
		};
		auto *combo = workspace.Editor().GetStyleCombo();
		auto count = combo->GetContainedListControl()->GetItemProvider()->Count();
		AssStyle published = *primary_document.ActiveStyle();
		published.name = "Published choice";
		Require(primary_document.ApplyManagedStyle(-1, published, false), "External managed style publication was rejected");
		queue.Flush();
		drafts_preserved();
		Require(combo->GetContainedListControl()->GetItemProvider()->Count() == count + 1 && combo->GetSelectedIndex() >= 0 && combo->GetText() == L"Default" && entry->GetEnabled(), "External style addition failed to update only the primary style choices");
		AssStyle renamed = *primary_document.ActiveStyle();
		renamed.name = "Published renamed default";
		Require(primary_document.ApplyStyle("Default", renamed, false), "External assigned-style removal by rename was rejected");
		queue.Flush();
		drafts_preserved();
		Require(combo->GetSelectedIndex() == -1 && combo->GetText() == L"Default" && !entry->GetEnabled(), "Removed assigned style remained selectable or editable");
		Require(primary_document.Undo(), "Cannot undo external assigned-style removal");
		queue.Flush();
		drafts_preserved();
		Require(combo->GetSelectedIndex() >= 0 && combo->GetText() == L"Default" && entry->GetEnabled(), "Style Undo did not restore primary choices and Edit state");
		Require(primary_document.Undo(), "Cannot undo external managed style publication");
		queue.Flush();
		drafts_preserved();
		Require(combo->GetContainedListControl()->GetItemProvider()->Count() == count, "Style Undo retained a removed primary choice");
		smoke::CaptureAllocation(primary, "style-primary-drafts-preserved.bmp");
		Require(primary_document.ApplyMetadata({.style = "Missing assigned style"}), "Cannot exercise unknown assigned-style metadata");
		queue.Flush();
		Require(!entry->GetEnabled(), "Missing assigned style incorrectly enabled Edit via a fallback style");
		auto unknown_lines = Lines(primary_document);
		auto unknown_revision = primary_document.Revision();
		Click(primary, entry, false);
		queue.Flush();
		Require(!workspace.Editor().GetStyleEditorDialog() && Lines(primary_document) == unknown_lines && primary_document.Revision() == unknown_revision, "Disabled primary Edit accepted native input or mutated the unknown-style line");
		smoke::CaptureAllocation(primary, "style-primary-unknown-assigned.bmp");
		primary_document.Undo();
		queue.Flush();
		Require(entry->GetEnabled(), "Restored assigned style did not re-enable the primary Edit entry");
		primary_loader.CancelAndWait();
		Pass("StyleEditorPrimaryXmlEntryAndPhysicalLocationPersistence");
	}

	public:
	~StyleSmoke() {
		loader.CancelAndWait();
		managed_editor.reset();
		editor.reset();
		queue.Flush();
		owner.reset();
		runtime.Shutdown();
		queue.Close();
	}
	void VisibilityLayouts() {
		auto const baseline = Lines(document);
		auto const revision = document.Revision();
		auto const modified = document.IsModified();
		AssStyle initial;
		initial.font = "Arial";
		managed_editor = std::make_unique<StyleEditorDialog>(initial, Model(false), document.ReadOnlyFile()->GetTransientFonts(), [](AssStyle const&) -> bool { throw std::runtime_error("Visibility-only style dialog applied a document edit"); }, [] {});
		managed_editor->Show(*owner);
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*Dialog().GetWindow());
		Require(!Dialog().GetControl("vertical")->GetBoundsComposition()->GetEventuallyVisible(), "Nonlocalized font model exposed the compact vertical toggle");
		Require(!Dialog().GetControl("fontInfo")->GetBoundsComposition()->GetEventuallyVisible(), "Known font unexpectedly showed a warning row");
		smoke::CaptureAllocation(*Dialog().GetWindow(), "style-font-hidden-vertical.bmp");
		Type("family", L"UninstalledFamilyWithMoreThanThirtyOneCharacters");
		smoke::OwnedKeyIo(*Dialog().GetWindow()).Run(L"!KeyPress:Tab");
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*Dialog().GetWindow());
		Require(!Dialog().GetControl("variant")->GetBoundsComposition()->GetEventuallyVisible(), "Unknown family retained a multi-variant row");
		Require(Dialog().GetControl("fontInfo")->GetBoundsComposition()->GetEventuallyVisible(), "Overlong GDI family did not expose its warning row");
		smoke::CaptureAllocation(*Dialog().GetWindow(), "style-font-hidden-variant-warning.bmp");
		auto const handle = windows::GetWindowsForm(managed_editor->GetWindow()->GetNativeWindow())->GetWindowHandle();
		Click("cancel");
		MSG close{};
		for (int count = 0; count < 32 && PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&close);
		Require(!PeekMessageW(&close, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Visibility dialog close exceeded its finite message bound");
		queue.Flush();
		smoke::FlushOwnedWindowTasks(*owner);
		queue.Flush();
		Require(!managed_editor->IsOpen() && Lines(document) == baseline && document.Revision() == revision && document.IsModified() == modified,
				"Visibility-only style cancellation changed the document or history");
		managed_editor.reset();
		queue.Flush();
	}
	void LocalizedValidation() {
		auto const baseline = Lines(document);
		auto const revision = document.Revision();
		auto const modified = document.IsModified();
		auto const undo = document.CanUndo();
		auto const redo = document.CanRedo();
		{
			auto locale_host = BuildGacuiRuntimeLocaleHost();
			auto restore_language = agi::make_scope_exit([&] { locale_host.initialize_language("en_US"); });
			Require(locale_host.has_language("zh_CN"), "Localized style validation requires the real staged zh_CN catalog");
			locale_host.initialize_language("zh_CN");
			Open();
			Require(Dialog().GetWindow()->GetText() == L"样式编辑器" && Dialog().GetControl("cancel")->GetText() == L"取消", "Localized style dialog did not load the real Chinese catalog");
			auto numeric_snapshot = [&] {
				auto const& draft = Dialog().Draft();
				return std::array<double, 10>{draft.fontsize, static_cast<double>(draft.Margin[0]), static_cast<double>(draft.Margin[1]), static_cast<double>(draft.Margin[2]), draft.outline_w, draft.shadow_w, draft.scalex, draft.scaley, draft.angle, draft.spacing};
			};
			auto const complete_numeric = numeric_snapshot();
			Type("fontsize", L"-");
			Type("angle", L"1.");
			auto *validation = dynamic_cast<GuiLabel *>(Dialog().GetControl("validation"));
			Require(validation && validation->GetText() == L"字体大小：数值超出允许范围或精度" && validation->GetBoundsComposition()->GetEventuallyVisible(), "Chinese validation did not identify the exact first field and reason");
			Require(Dialog().GetControl("fontsize")->GetText() == L"-" && Dialog().GetControl("angle")->GetText() == L"1." && numeric_snapshot() == complete_numeric && !Dialog().GetControl("accept")->GetEnabled() && !Dialog().GetControl("apply")->GetEnabled(), "Localized invalid drafts were rewritten, partially published or accepted");
			Type("fontsize", L"55.5");
			Require(validation->GetText() == L"旋转：数值超出允许范围或精度" && validation->GetBoundsComposition()->GetEventuallyVisible() && Dialog().GetControl("fontsize")->GetText() == L"55.5" && Dialog().GetControl("angle")->GetText() == L"1." && numeric_snapshot() == complete_numeric && !Dialog().GetControl("accept")->GetEnabled() && !Dialog().GetControl("apply")->GetEnabled(), "Chinese validation did not advance to rotation while preserving the last complete draft");
			Dialog().GetWindow()->ForceCalculateSizeImmediately();
			auto bounds = validation->GetBoundsComposition()->GetGlobalBounds();
			auto size = Dialog().GetWindow()->GetClientSize();
			Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= size.x && bounds.y2 <= size.y, "Chinese validation text is empty or outside the native client");
			for (auto *parent = validation->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
				auto clip = parent->GetGlobalBounds();
				Require(bounds.x1 >= clip.x1 && bounds.y1 >= clip.y1 && bounds.x2 <= clip.x2 && bounds.y2 <= clip.y2, "Chinese validation text is clipped by an ancestor");
			}
			smoke::CaptureAllocation(*Dialog().GetWindow(), "style-editor-zh-cn-validation.bmp");
			Require(!owner->GetEnabled() && Lines(document) == baseline && document.Revision() == revision && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo, "Chinese invalid editing changed owner modality or document history");
			Close("cancel");
			Require(owner->GetEnabled() && Lines(document) == baseline && document.Revision() == revision && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo, "Chinese invalid-draft Cancel applied or reverted document state");
		}
		Require(Tr("Cancel") == L"Cancel", "Localized validation leaked its language to later smoke scenarios");
		Pass("StyleEditorLocalizedValidationPreservesRawDraftAndCancel");
	}
	void Run() {
		smoke::RequireIsolatedKeyDesktop();
		Require(static_cast<bool>(report), "Cannot create style editor result");
		auto profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& error) { errors.push_back(Describe(error)); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Style runtime failed: " + error);
		Fixture();
		owner = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		owner->SetClientSize(Size(1100, 850));
		editor = std::make_unique<EditorWindow>(*owner, document, loader, dialogs, dialogs, [this](auto const& error) { errors.push_back(Describe(error)); }, nullptr, std::make_shared<NoClipboard>());
		std::string failure;
		bool completed = false;
		GetApplication()->DelayExecuteInMainThread([&] {
			try {
				NumericSpinnerHostRequestPreservesDefaultContract();
				Scenario();
				VisibilityLayouts();
				LocalizedValidation();
				ManagedScenario();
				PrimaryEntryAndLocation();
				Require(errors.empty(), "Unexpected style editor runtime error");
				completed = true;
			}
			catch (...) {
				failure = Describe(std::current_exception());
				report << "FAIL " << failure << '\n'
					   << std::flush;
				managed_editor.reset();
				editor.reset();
			}
			owner->Close();
		},
												   0);
		GetApplication()->Run(owner.get());
		Require(failure.empty(), failure);
		Require(completed, "Style smoke stopped before completion");
		report << "STATUS passed\n"
			   << std::flush;
	}
};
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory process-local clipboard substitution failed");
		StyleSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("style-editor-result.txt", std::ios::app) << "STATUS failed\n"
																<< Describe(std::current_exception()) << '\n';
	}
}
