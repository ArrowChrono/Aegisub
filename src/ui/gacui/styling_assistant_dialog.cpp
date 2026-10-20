#include "styling_assistant_dialog.h"
#include "localization.h"
#include "theme_palette.h"
#include "translation_service.h"
#include "AegisubStylingAssistant.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style_resolution.h"
#include "options.h"
#include <libaegisub/hotkey.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <cwctype>
#include <stdexcept>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class StyleTemplate final : public generated::StylingStyleTemplate {
	public:
	using generated::StylingStyleTemplate::background;
};
class StylingWindow final : public generated::StylingAssistantWindow {
	bool remember_position = false;

	public:
	void FitClientSize(Size client_size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto target = native->Convert(client_size);
		auto const rounded = native->Convert(target);
		if (rounded.x < client_size.x)
			++target.x.value;
		if (rounded.y < client_size.y)
			++target.y.value;
		if (native->GetClientSize() != target)
			native->SetClientSize(target);
	}
	void UpdateClientSizeAfterRendering(Size, Size client_size) override { FitClientSize(client_size); }
	void Moved() override {
		GuiWindow::Moved();
		auto const minimum = GetGraphicsHost()->GetMainComposition()->GetCachedMinSize();
		auto const current = GetClientSize();
		if (current.x < minimum.x || current.y < minimum.y)
			FitClientSize(Size(std::max(current.x, minimum.x), std::max(current.y, minimum.y)));
		if (remember_position && config::opt) {
			auto const position = GetNativeWindow()->GetBounds().LeftTop();
			OPT_SET("Tool/Styling Assistant/Last/X")->SetInt(position.x.value);
			OPT_SET("Tool/Styling Assistant/Last/Y")->SetInt(position.y.value);
		}
	}
	void RestorePosition(GuiWindow& owner) {
		remember_position = false;
		auto *native = GetNativeWindow();
		auto const owner_bounds = owner.GetNativeWindow()->GetBounds();
		auto const size = native->GetBounds().GetSize();
		auto center = [&] { SetLocation(NativePoint(owner_bounds.x1.value + (owner_bounds.Width().value - size.x.value) / 2, owner_bounds.y1.value + (owner_bounds.Height().value - size.y.value) / 2)); };
		auto x = static_cast<vl::vint>(config::GetIntOptionOrDefault("Tool/Styling Assistant/Last/X", -1));
		auto y = static_cast<vl::vint>(config::GetIntOptionOrDefault("Tool/Styling Assistant/Last/Y", -1));
		if (x == -1 && y == -1)
			center();
		else {
			SetLocation(NativePoint(x, y));
			auto *screens = GetCurrentController()->ScreenService();
			auto *screen = screens->GetScreen(native);
			if (!screen) {
				center();
				screen = screens->GetScreen(native);
			}
			if (!screen)
				return;
			auto const area = screen->GetClientBounds();
			x = std::max(x, area.x1.value);
			y = std::max(y, area.y1.value);
			if (x + size.x.value > area.x2.value - 1)
				x = std::max(area.x1.value, area.x2.value - 1 - size.x.value);
			if (y + size.y.value > area.y2.value - 1)
				y = std::max(area.y1.value, area.y2.value - 1 - size.y.value);
			SetLocation(NativePoint(x, y));
		}
		remember_position = true;
	}
	using generated::StylingAssistantWindow::acceptKey;
	using generated::StylingAssistantWindow::audioKey;
	using generated::StylingAssistantWindow::autoSeek;
	using generated::StylingAssistantWindow::cancel;
	using generated::StylingAssistantWindow::currentLine;
	using generated::StylingAssistantWindow::help;
	using generated::StylingAssistantWindow::nextKey;
	using generated::StylingAssistantWindow::playAudio;
	using generated::StylingAssistantWindow::playVideo;
	using generated::StylingAssistantWindow::previewKey;
	using generated::StylingAssistantWindow::previousKey;
	using generated::StylingAssistantWindow::styleName;
	using generated::StylingAssistantWindow::styles;
	using generated::StylingAssistantWindow::videoKey;
};
vl::WString Wide(std::string const& value) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(value.data()), static_cast<vl::vint>(value.size())));
}
std::string Narrow(vl::WString const& value) {
	auto utf8 = vl::wtou8(value);
	return {reinterpret_cast<char const *>(utf8.Buffer()), static_cast<std::size_t>(utf8.Length())};
}
bool Prefix(vl::WString const& name, vl::WString const& prefix) {
	if (name.Length() < prefix.Length())
		return false;
	for (vl::vint i = 0; i < prefix.Length(); ++i)
		if (std::towlower(name[i]) != std::towlower(prefix[i]))
			return false;
	return true;
}
vl::Ptr<DocumentModel> CopyStylingBaseline(DocumentModel const& source) {
	auto result = vl::Ptr(new DocumentModel);
	result->styles.Clear();
	for (auto const& name : source.styles.Keys()) {
		auto original = source.styles.Get(name);
		auto style = vl::Ptr(new DocumentStyle);
		style->parentStyleName = original->parentStyleName;
		style->styles = vl::Ptr(new DocumentStyleProperties);
		DocumentModel::MergeStyle(style->styles, original->styles);
		result->styles.Add(name, style);
	}
	return result;
}
bool ProducesCharacter(VKEY code) {
	if ((code >= VKEY::KEY_A && code <= VKEY::KEY_Z) || (code >= VKEY::KEY_0 && code <= VKEY::KEY_9) || (code >= VKEY::KEY_NUMPAD0 && code <= VKEY::KEY_NUMPAD9))
		return true;
	switch (code) {
		case VKEY::KEY_SPACE:
		case VKEY::KEY_RETURN:
		case VKEY::KEY_MULTIPLY:
		case VKEY::KEY_ADD:
		case VKEY::KEY_SUBTRACT:
		case VKEY::KEY_DECIMAL:
		case VKEY::KEY_DIVIDE:
		case VKEY::KEY_OEM_NEC_EQUAL:
		case VKEY::KEY_OEM_PLUS:
		case VKEY::KEY_OEM_COMMA:
		case VKEY::KEY_OEM_MINUS:
		case VKEY::KEY_OEM_PERIOD:
		case VKEY::KEY_OEM_1:
		case VKEY::KEY_OEM_2:
		case VKEY::KEY_OEM_3:
		case VKEY::KEY_OEM_4:
		case VKEY::KEY_OEM_5:
		case VKEY::KEY_OEM_6:
		case VKEY::KEY_OEM_7:
		case VKEY::KEY_OEM_8:
		case VKEY::KEY_OEM_102: return true;
		default: return false;
	}
}
}
StylingAssistantDialog::StylingAssistantDialog(SubtitleDocument& document, std::shared_ptr<agi::hotkey::Hotkey> hotkeys,
											   StylingAssistantMedia media, std::function<bool(std::string const&)> command, std::function<bool()> allowed,
											   std::function<bool()> prepare, std::function<void(bool)> project)
	: document(document), hotkeys(std::move(hotkeys)), media(std::move(media)), command(std::move(command)), allowed(std::move(allowed)), prepare(std::move(prepare)), project(std::move(project)) {
	auto layout = std::make_unique<StylingWindow>();
	BindLocalization(*layout);
	style_name = layout->styleName;
	current_line = layout->currentLine;
	styles = layout->styles;
	auto_seek = layout->autoSeek;
	play_audio = layout->playAudio;
	play_video = layout->playVideo;
	auto *defaults = static_cast<templates::GuiDocumentLabelTemplate *>(style_name->GetControlTemplateObject());
	auto baseline = CopyStylingBaseline(*style_name->GetDocument().Obj());
	auto caret = defaults->GetCaretColor();
	auto *default_background = dynamic_cast<elements::GuiSolidBackgroundElement *>(defaults->GetOwnedElement().Obj());
	if (!default_background)
		throw std::logic_error("Styling Assistant requires a solid textbox background from the current theme");
	auto normal_background = default_background->GetColor();
	normal_foreground = style_name->GetDocument()->GetStyle(DocumentModel::DefaultStyleName, {}).color;
	style_name->SetControlTemplate([this, baseline, caret, normal_background](vl::reflection::description::Value const&) -> templates::GuiControlTemplate * {
		auto *local = new StyleTemplate;
		auto const& palette = DarkPalette();
		local->SetInvalidForeground(palette.invalid_foreground);
		local->SetErrorBackground(palette.error_background);
		local->SetFocusBorder(palette.focus_border);
		local->SetUnfocusedBorder(palette.unfocused_border);
		auto local_baseline = CopyStylingBaseline(*baseline.Obj());
		auto foreground = vl::Ptr(new DocumentStyleProperties);
		foreground->color = invalid_name ? local->GetInvalidForeground() : normal_foreground;
		local_baseline->MergeBaselineStyle(foreground, vl::WString(DocumentModel::DefaultStyleName) + L"-Override");
		local->SetBaselineDocument(local_baseline);
		local->SetNormalCaret(caret);
		local->SetInvalidName(invalid_name);
		local->SetNormalBackground(normal_background);
		style_template = local;
		style_background = local->background.Obj();
		return local;
	});
	std::pair<GuiLabel *, char const *> labels[] = {{layout->acceptKey, "tool/styling_assistant/commit"}, {layout->previewKey, "tool/styling_assistant/preview"}, {layout->previousKey, "grid/line/prev"}, {layout->nextKey, "grid/line/next"}, {layout->videoKey, "video/play/line"}, {layout->audioKey, "audio/play/selection"}};
	for (auto [label, name] : labels)
		label->SetText(this->hotkeys ? Wide(this->hotkeys->GetHotkey("Styling Assistant", name)) : vl::WString());
	Listen(layout->cancel->Clicked, [this](auto *, auto&) { window->Close(); });
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Styling_Assistant/", nullptr, nullptr, SW_SHOWNORMAL); });
	Listen(style_name->TextChanged, [this](auto *, auto&) { Complete(); });
	Listen(styles->SelectionChanged, [this](auto *, auto&) {
		if (updating)
			return;
		auto index = styles->GetSelectedItemIndex();
		if (index < 0)
			return;
		updating = true;
		style_name->SetText(styles->GetItems().Get(index)->GetText());
		updating = false;
		Commit(false);
		style_name->SetFocused();
	});
	Listen(styles->ItemLeftButtonDown, [this](auto *, GuiItemMouseEventArgs& args) {
		if (updating || args.itemIndex < 0)
			return;
		updating = true;
		style_name->SetText(styles->GetItems().Get(args.itemIndex)->GetText());
		updating = false;
		Commit(false);
		style_name->SetFocused();
	});
	Listen(styles->ItemLeftButtonDoubleClick, [this](auto *, GuiItemMouseEventArgs& args) {
		if (args.itemIndex < 0)
			return;
		updating = true;
		style_name->SetText(styles->GetItems().Get(args.itemIndex)->GetText());
		updating = false;
		Commit(true);
		style_name->SetFocused();
	});
	Listen(play_audio->Clicked, [this](auto *, auto&) { Play(false); });
	Listen(play_video->Clicked, [this](auto *, auto&) { Play(true); });
	window = std::move(layout);
	Listen(window->WindowActivated, [this](auto *, auto&) { Activate(); });
	Listen(window->WindowClosed, [this](auto *, auto&) { open = false; });
	connections.emplace_back(document.AddActiveLineChangedListener([this] { bool was_active = open && window->GetNativeWindow()->IsActivated(); Refresh(was_active); }));
	connections.emplace_back(document.AddContentChangedListener([this] { Refresh(false, true); }));
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewCharInput, [this](auto *, GuiCharEventArgs& args) {
		if (suppress_command_char) {
			suppress_command_char.reset();
			args.handled = true;
		}
	});
	Listen(window->GetBoundsComposition()->GetEventReceiver()->keyUp, [this](auto *, GuiKeyEventArgs& args) {
		if (suppress_command_char == args.code)
			suppress_command_char.reset();
	});
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](auto const& key) { return HandleKey(key); });
	Refresh(false);
}
StylingAssistantDialog::~StylingAssistantDialog() {
	keyboard.reset();
	connections.clear();
	if (open)
		window->Close();
	for (auto& detach : disconnect)
		detach();
}
void StylingAssistantDialog::Refresh(bool focus, bool preserve_style) {
	updating = true;
	auto names = document.ReadOnlyFile() ? document.ReadOnlyFile()->GetStyles() : std::vector<std::string>{};
	if (names != style_names) {
		style_names = std::move(names);
		styles->GetItems().Clear();
		for (auto const& name : style_names)
			styles->GetItems().Add(vl::Ptr(new list::TextItem(Wide(name))));
	}
	auto *line = document.ActiveLine();
	current_line->LoadTextAndClearUndoRedo(line ? Wide(line->Text.get()) : vl::WString());
	UpdateInputState();
	if (line && !preserve_style) {
		style_name->LoadTextAndClearUndoRedo(Wide(line->Style.get()));
		for (vl::vint i = 0; i < styles->GetItems().Count(); ++i)
			if (Narrow(styles->GetItems().Get(i)->GetText()) == line->Style.get())
				styles->SetSelected(i, true);
		if (focus) {
			style_name->SetCaret(TextPos(0, 0), TextPos(0, style_name->GetText().Length()));
			style_name->SetFocused();
		}
	}
	if (!preserve_style)
		SetInvalidName(false);
	updating = false;
}
void StylingAssistantDialog::UpdateInputState() {
	bool const enabled = document.ActiveLine() && (!allowed || allowed());
	style_name->SetEnabled(enabled);
	styles->SetEnabled(enabled);
	play_audio->SetEnabled(enabled && media.audio_available && media.audio_available());
	play_video->SetEnabled(enabled && media.video_available && media.video_available());
}
bool StylingAssistantDialog::PrepareAction() {
	if (!open || !window->GetEnabled() || (allowed && !allowed()) || !document.ActiveLine())
		return false;
	auto const row = document.ActiveRow();
	auto const id = document.ActiveLine()->Id;
	auto const selected = document.SelectedRows();
	if (prepare && !prepare())
		return false;
	return document.ActiveRow() == row && document.ActiveLine() && document.ActiveLine()->Id == id &&
		   document.SelectedRows() == selected && (!allowed || allowed());
}
void StylingAssistantDialog::Play(bool video) {
	if (!PrepareAction())
		return;
	auto const& available = video ? media.video_available : media.audio_available;
	auto const& play = video ? media.play_video : media.play_audio;
	if (available && available() && play)
		play();
	style_name->SetFocused();
}
void StylingAssistantDialog::Activate() {
	Refresh(false, true);
	if (!window->GetNativeWindow()->IsActivated() || !PrepareAction())
		return;
	if (auto_seek->GetSelected() && media.seek)
		media.seek();
	style_name->SetFocused();
}
void StylingAssistantDialog::Complete() {
	if (updating)
		return;
	auto from = std::min(style_name->GetCaretBegin().column, style_name->GetCaretEnd().column);
	auto prefix = style_name->GetText().Left(from);
	if (!prefix.Length()) {
		SetInvalidName(false);
		return;
	}
	for (vl::vint i = 0; i < styles->GetItems().Count(); ++i) {
		auto name = styles->GetItems().Get(i)->GetText();
		if (!Prefix(name, prefix))
			continue;
		updating = true;
		style_name->SetText(name);
		style_name->SetCaret(TextPos(0, prefix.Length()), TextPos(0, name.Length()));
		updating = false;
		SetInvalidName(false);
		return;
	}
	SetInvalidName(true);
}
void StylingAssistantDialog::Navigate(int direction) {
	auto const target = document.ActiveRow() + direction;
	bool const restore_focus = window->GetNativeWindow()->IsActivated() && IsBodyEditorFocused(*window, style_name);
	if (target < 0 || target >= document.RowCount() || !PrepareAction())
		return;
	document.SelectKeyboard(target);
	if (project)
		project(true);
	UpdateInputState();
	if (restore_focus && window->GetNativeWindow()->IsActivated() && style_name->GetEnabled())
		style_name->SetFocused();
	if (window->GetNativeWindow()->IsActivated() && auto_seek->GetSelected() && media.seek && PrepareAction())
		media.seek();
}
void StylingAssistantDialog::Commit(bool next) {
	auto const name = Narrow(style_name->GetText());
	if (!document.ReadOnlyFile() || !aegisub::ass_style_resolution::ResolveEventStyle(*document.ReadOnlyFile(), name) || !PrepareAction())
		return;
	if (!document.ApplyStylingAssistantStyle(name))
		return;
	if (project)
		project(false);
	if (next)
		Navigate(1);
}
void StylingAssistantDialog::SetInvalidName(bool invalid) {
	auto was_updating = updating;
	updating = true;
	if (invalid_name != invalid) {
		invalid_name = invalid;
		auto begin = style_name->GetCaretBegin(), end = style_name->GetCaretEnd();
		bool focused = window && IsBodyEditorFocused(*window, style_name);
		style_name->SetControlTemplate(style_name->GetControlTemplate());
		style_name->SetCaret(begin, end);
		if (focused)
			style_name->SetFocused();
	}

	style_template->SetInvalidName(invalid);
	updating = was_updating;
}
Color StylingAssistantDialog::GetStyleForeground() const {
	if (!style_name->GetText().Length())
		return normal_foreground;
	return style_name->SummarizeStyle(TextPos(0, 0), TextPos(0, style_name->GetText().Length()))->color.Value();
}
Color StylingAssistantDialog::GetStyleCaretTemplateColor() const { return style_template->GetCaretColor(); }
std::optional<Color> StylingAssistantDialog::GetDocumentCaretColor() const {
	std::vector<GuiGraphicsComposition *> pending{style_name->GetBoundsComposition()};
	elements::GuiDocumentElement *found = nullptr;
	while (!pending.empty()) {
		auto *node = pending.back();
		pending.pop_back();
		if (auto *element = dynamic_cast<elements::GuiDocumentElement *>(node->GetOwnedElement().Obj())) {
			if (found && found != element)
				return {};
			found = element;
		}
		for (auto *child : node->Children())
			pending.push_back(child);
	}
	if (!found)
		return {};
	return found->GetCaretColor();
}
Color StylingAssistantDialog::GetStyleBackground() const { return style_background->GetColor(); }
bool StylingAssistantDialog::HandleKey(NativeWindowKeyInfo const& key) {
	suppress_command_char.reset();
	if (key.osSuper || (key.ctrl && key.alt))
		return false;
	if (!open || !window->GetEnabled() || (allowed && !allowed()))
		return false;
	if (!key.ctrl && !key.alt && !key.shift && key.code == VKEY::KEY_ESCAPE) {
		window->Close();
		return true;
	}
	auto chord = KeyChord(key);
	auto name = hotkeys ? hotkeys->Scan("Styling Assistant", chord, true) : std::string();
	auto consumed = [&] {
		if (!key.ctrl && !key.alt && ProducesCharacter(key.code))
			suppress_command_char = key.code;
		return true;
	};
	if (name == "tool/styling_assistant/commit")
		Commit(true);
	else if (name == "tool/styling_assistant/preview")
		Commit(false);
	else if (name == "grid/line/next")
		Navigate(1);
	else if (name == "grid/line/prev")
		Navigate(-1);
	else if (name == "audio/play/selection") {
		Play(false);
	}
	else if (name == "video/play/line") {
		Play(true);
	}
	else if (!name.empty() && command && command(name))
		return consumed();
	else {
		if (!key.ctrl && !key.alt && !key.shift && key.code == VKEY::KEY_BACK) {
			auto begin = style_name->GetCaretBegin(), end = style_name->GetCaretEnd();
			auto from = std::min(begin.column, end.column), to = std::max(begin.column, end.column);
			if (from > 0)
				style_name->SetCaret(TextPos(0, from - 1), TextPos(0, to));
		}
		return false;
	}
	return consumed();
}
void StylingAssistantDialog::Show(GuiWindow& owner) {
	bool fresh = !open;
	if (fresh) {
		window->ForceCalculateSizeImmediately();
		static_cast<StylingWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
		window->GetNativeWindow()->SetParent(owner.GetNativeWindow());
		static_cast<StylingWindow *>(window.get())->RestorePosition(owner);
		Listen(owner.EnabledChanged, [this, &owner](auto *, auto&) { if(open) window->SetEnabled(owner.GetEnabled()); });
	}
	open = true;
	window->Show();
	window->GetNativeWindow()->SetActivate();
	if (fresh)
		Refresh(true);
	else
		style_name->SetFocused();
}
}
