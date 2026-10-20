#include "translation_assistant_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "AegisubTranslationAssistant.h"
#include "ass_dialogue.h"
#include "keyboard_shortcuts.h"
#include "options.h"
#include "theme_palette.h"
#include "ui_services.h"
#include <libaegisub/hotkey.h>
#include <libaegisub/exception.h>
#include <libaegisub/string_utils.h>
#include <libaegisub/scope_exit.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class TranslationWindow final : public generated::TranslationAssistantWindow {
	public:
	void EnsureMinimumClientSize(Size size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto target = native->Convert(size);
		auto rounded = native->Convert(target);
		if (rounded.x < size.x)
			++target.x.value;
		if (rounded.y < size.y)
			++target.y.value;
		auto current = native->GetClientSize();
		target.x.value = std::max(target.x.value, current.x.value);
		target.y.value = std::max(target.y.value, current.y.value);
		if (current != target)
			native->SetClientSize(target);
	}
	void UpdateClientSizeAfterRendering(Size, Size minimum) override { EnsureMinimumClientSize(minimum); }
	using generated::TranslationAssistantWindow::cancel;
	using generated::TranslationAssistantWindow::help;
	using generated::TranslationAssistantWindow::key_accept;
	using generated::TranslationAssistantWindow::key_audio;
	using generated::TranslationAssistantWindow::key_commitPreview;
	using generated::TranslationAssistantWindow::key_delete;
	using generated::TranslationAssistantWindow::key_insert;
	using generated::TranslationAssistantWindow::key_next;
	using generated::TranslationAssistantWindow::key_prev;
	using generated::TranslationAssistantWindow::key_video;
	using generated::TranslationAssistantWindow::lineNumber;
	using generated::TranslationAssistantWindow::original;
	using generated::TranslationAssistantWindow::playAudio;
	using generated::TranslationAssistantWindow::playVideo;
	using generated::TranslationAssistantWindow::preview;
	using generated::TranslationAssistantWindow::translation;
};
WString Wide(std::string const& text) {
	return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
}
TranslationAssistantDialog::TranslationAssistantDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications,
													   std::shared_ptr<agi::hotkey::Hotkey> hotkeys, TranslationPlayback playback, std::function<void()> completed, std::function<bool(std::string const&, bool)> host_command)
	: document(document), notifications(std::move(notifications)), hotkeys(std::move(hotkeys)), playback(std::move(playback)), completed(std::move(completed)), host_command(std::move(host_command)) {
	auto layout = std::make_unique<TranslationWindow>();
	BindLocalization(*layout);
	original = layout->original;
	translation = layout->translation;
	line_number = layout->lineNumber;
	preview = layout->preview;
	controls = {{"original", original}, {"translation", translation}, {"lineNumber", line_number}, {"preview", preview}, {"playAudio", layout->playAudio}, {"playVideo", layout->playVideo}, {"cancel", layout->cancel}, {"help", layout->help}};
	std::vector<std::pair<GuiLabel *, std::string>> keys{
		{layout->key_accept, "tool/translation_assistant/commit"}, {layout->key_commitPreview, "tool/translation_assistant/preview"}, {layout->key_prev, "tool/translation_assistant/prev"}, {layout->key_next, "tool/translation_assistant/next"}, {layout->key_insert, "tool/translation_assistant/insert_original"}, {layout->key_video, "video/play/line"}, {layout->key_audio, "audio/play/selection"}, {layout->key_delete, "edit/line/delete"}};
	for (auto const& [label, command] : keys)
		label->SetText(Wide(this->hotkeys ? this->hotkeys->GetHotkey("Translation Assistant", command) : ""));
	Listen(layout->playAudio->Clicked, [this](auto *, auto&) { Execute("audio/play/selection"); });
	Listen(layout->playVideo->Clicked, [this](auto *, auto&) { Execute("video/play/line"); });
	Listen(layout->cancel->Clicked, [this](auto *, auto&) { Close(); });
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"https://aegisub.org/docs/latest/translation_assistant/", nullptr, nullptr, SW_SHOWNORMAL); });
	window = std::move(layout);
	error_notifications = CreateNotificationSink(*window, activation.GetLifetime());
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](auto const& info) { return Key(info); });
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewCharInput, [this](auto *, GuiCharEventArgs& args) {
		if (suppress_char) {
			args.handled = true;
			suppress_char = false;
		}
	});
	content_connection = document.AddContentChangedListener([this] { if (open && !local) ObserveDocument(); });
	active_connection = document.AddActiveLineChangedListener([this] { if (open && !local) ObserveDocument(); });
}
TranslationAssistantDialog::~TranslationAssistantDialog() {
	activation.Deactivate();
	completed = {};
	host_command = {};
	content_connection.Disconnect();
	active_connection.Disconnect();
	keyboard.reset();
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}
bool TranslationAssistantDialog::BadBlock(std::size_t index) const {
	auto& current = blocks.at(index);
	auto text = current->GetText();
	return current->GetType() != AssBlockType::PLAIN ||
		   (OPT_GET("Tool/Translation Assistant/Skip Whitespace")->GetBool() && std::ranges::all_of(text, agi::util::strings::is_space));
}
void TranslationAssistantDialog::ObserveDocument() {
	auto const *line = document.ActiveLine();
	if (!line || line->Id != line_id || line->Text.get() != active_text) {
		Reset();
		return;
	}
	revision = document.Revision();
	line_number->SetText(Wide(FormatTr("Current line: {}/{}", document.ActiveRow() + 1, document.RowCount())));
}
void TranslationAssistantDialog::Reset(bool initial) {
	auto const *line = document.ActiveLine();
	if (!line) {
		Finish();
		return;
	}
	line_id = line->Id;
	active_text = line->Text.get();
	revision = document.Revision();
	blocks = line->ParseTags();
	block = 0;
	if (blocks.empty() || BadBlock(block)) {
		if (!Move(true)) {
			if (initial) {
				completion_notice = _("There is nothing to translate in the file.");
				Close();
			}
			else
				Finish();
		}
	}
	else
		Display();
}
bool TranslationAssistantDialog::Move(bool forward) {
	bool const was_local = local;
	local = true;
	auto restore = agi::make_scope_exit([&] { local = was_local; });
	auto const original_row = document.ActiveRow();
	auto const original_block = block;
	std::vector<std::unique_ptr<AssDialogueBlock>> original_blocks;
	for (;;) {
		bool const edge = blocks.empty() || (forward ? block + 1 == blocks.size() : block == 0);
		if (edge) {
			int row = document.ActiveRow() + (forward ? 1 : -1);
			if (row < 0 || row >= document.RowCount()) {
				if (!original_blocks.empty())
					blocks = std::move(original_blocks);
				block = original_block;
				if (document.ActiveRow() != original_row)
					document.SelectKeyboard(original_row);
				auto const *line = document.ActiveLine();
				line_id = line->Id;
				active_text = line->Text.get();
				revision = document.Revision();
				return false;
			}
			if (original_blocks.empty())
				original_blocks = std::move(blocks);
			document.SelectKeyboard(row);
			auto const *line = document.ActiveLine();
			line_id = line->Id;
			active_text = line->Text.get();
			revision = document.Revision();
			blocks = line->ParseTags();
			block = forward || blocks.empty() ? 0 : blocks.size() - 1;
		}
		else if (forward)
			++block;
		else
			--block;
		if (!blocks.empty() && !BadBlock(block)) {
			Display();
			return true;
		}
	}
}
void TranslationAssistantDialog::Display() {
	line_number->SetText(Wide(FormatTr("Current line: {}/{}", document.ActiveRow() + 1, document.RowCount())));
	WString text;
	vint first = 0, last = 0;
	for (std::size_t i = 0; i < blocks.size(); ++i) {
		if (i == block)
			first = text.Length();
		text += Wide(blocks[i]->GetText());
		if (i == block)
			last = text.Length();
	}
	original->LoadTextAndClearUndoRedo(text);
	auto style = Ptr(new DocumentStyleProperties);
	style->color = DarkPalette().translation_active;
	original->EditStyle(TextPos(0, first), TextPos(0, last), style);
	original->EnsureTextPositionVisible(TextPos(0, first), false);
	translation->LoadTextAndClearUndoRedo(L"");
	translation->SetFocused();
	if (preview->GetSelected() && playback.seek)
		playback.seek(document.ActiveLine()->Start.GetMillisecond());
	RefreshPlayback();
}
void TranslationAssistantDialog::Commit(bool advance) {
	auto text = Narrow(translation->GetText());
	agi::util::strings::replace_all_inplace(text, "\r\n", "\\N");
	agi::util::strings::replace_all_inplace(text, "\r", "\\N");
	agi::util::strings::replace_all_inplace(text, "\n", "\\N");
	local = true;
	auto restore = agi::make_scope_exit([&] { local = false; });
	if (blocks.at(block)->GetType() != AssBlockType::PLAIN)
		throw agi::InvalidInputException(_("Only plain ASS text blocks can be translated"));
	*blocks.at(block) = AssDialogueBlockPlain(text);
	document.ApplyTranslationBlocks(blocks, revision, line_id);
	revision = document.Revision();
	active_text = document.ActiveText();
	if (advance) {
		if (!Move(true))
			Finish();
	}
	else
		Display();
}
void TranslationAssistantDialog::InsertOriginal() {
	auto position = translation->GetCaretEnd();
	translation->SetCaret(position, position);
	translation->SetSelectionText(Wide(blocks.at(block)->GetText()));
	translation->SetFocused();
}
void TranslationAssistantDialog::Finish() {
	completion_notice = _("No more lines to translate.");
	Close();
}
void TranslationAssistantDialog::Close() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
void TranslationAssistantDialog::RefreshPlayback() {
	auto *layout = static_cast<TranslationWindow *>(window.get());
	layout->SetAudioReady(playback.ready && playback.ready(false));
	layout->SetVideoReady(playback.ready && playback.ready(true));
}
bool TranslationAssistantDialog::Execute(std::string const& command, bool repeat) {
	if (!open || closing)
		return false;
	try {
		bool const assistant_command = command.starts_with("tool/translation_assistant/") &&
									   (command == "tool/translation_assistant/commit" || command == "tool/translation_assistant/preview" ||
										command == "tool/translation_assistant/next" || command == "tool/translation_assistant/prev" || command == "tool/translation_assistant/insert_original");
		bool const playback_command = command == "audio/play/selection" || command == "video/play/line" || command == "audio/stop" || command == "video/stop";
		if (!assistant_command && !playback_command) {
			bool handled = host_command && host_command(command, repeat);
			if (handled && open && !closing)
				ObserveDocument();
			return handled;
		}
		if (repeat)
			return true;
		if (command == "tool/translation_assistant/commit")
			Commit(true);
		else if (command == "tool/translation_assistant/preview")
			Commit(false);
		else if (command == "tool/translation_assistant/next")
			Move(true);
		else if (command == "tool/translation_assistant/prev")
			Move(false);
		else if (command == "tool/translation_assistant/insert_original")
			InsertOriginal();
		else if (command == "audio/stop") {
			if (playback.stop_audio)
				playback.stop_audio();
		}
		else if (command == "video/stop") {
			if (playback.stop)
				playback.stop();
		}
		else if (command == "audio/play/selection" || command == "video/play/line") {
			bool video = command == "video/play/line";
			if (playback.ready && playback.ready(video) && playback.play)
				playback.play(video);
			translation->SetFocused();
		}
		else
			return false;
	}
	catch (agi::Exception const& error) {
		error_notifications->ShowError(_("Translation Assistant"), error.GetMessage());
	}
	catch (std::exception const& error) {
		error_notifications->ShowError(_("Translation Assistant"), error.what());
	}
	return true;
}
bool TranslationAssistantDialog::Key(NativeWindowKeyInfo const& info) {
	suppress_char = false;
	if (info.osSuper || (info.ctrl && info.alt))
		return false;
	if (info.code == VKEY::KEY_ESCAPE && !info.ctrl && !info.alt && !info.shift) {
		Close();
		return true;
	}
	auto chord = KeyChord(info);
	if (chord.empty() || !hotkeys)
		return false;
	auto command = hotkeys->Scan("Translation Assistant", chord, config::GetBoolOptionOrDefault("Audio/Medusa Timing Hotkeys", false));
	bool handled = !command.empty() && Execute(command, info.autoRepeatKeyDown);
	std::string_view character_chord = chord;
	if (character_chord.starts_with("Shift-"))
		character_chord.remove_prefix(6);
	suppress_char = handled && !info.ctrl && !info.alt &&
					(character_chord.size() == 1 || character_chord == "Space" || character_chord.starts_with("KP_") || info.code == VKEY::KEY_RETURN);
	return handled;
}
void TranslationAssistantDialog::Show(GuiWindow& parent) {
	owner = &parent;
	previous_focus = parent.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	closing = false;
	auto bounds = parent.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&parent, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			if (previous_focus)
				owner->GetGraphicsHost()->SetFocus(previous_focus);
			auto notice = std::move(completion_notice);
			completion_notice.clear();
			if (!notice.empty())
				notifications->ShowInfo(_("Translation Assistant"), notice);
			pending = false;
			if (completed)
				completed();
		});
	});
	Reset(true);
	if (open && !closing) {
		window->ForceCalculateSizeImmediately();
		static_cast<TranslationWindow *>(window.get())->EnsureMinimumClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	}
}
}
