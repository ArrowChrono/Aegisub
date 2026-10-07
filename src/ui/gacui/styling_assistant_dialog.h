#pragma once
#include "keyboard_shortcuts.h"
#include "subtitle_document.h"
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace aegisub::gacui {
namespace generated {
class StylingStyleTemplate;
}
struct StylingAssistantMedia {
	std::function<bool()> audio_available, video_available;
	std::function<void()> play_audio, play_video, seek;
};
class StylingAssistantDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	SubtitleDocument& document;
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	StylingAssistantMedia media;
	std::function<bool(std::string const&)> command;
	std::function<bool()> allowed, prepare;
	std::function<void(bool)> project;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	vl::presentation::controls::GuiSinglelineTextBox *style_name;
	vl::presentation::controls::GuiMultilineTextBox *current_line;
	vl::presentation::controls::GuiTextList *styles;
	vl::presentation::controls::GuiSelectableButton *auto_seek;
	vl::presentation::controls::GuiButton *play_audio, *play_video;
	generated::StylingStyleTemplate *style_template = nullptr;
	vl::presentation::elements::GuiSolidBackgroundElement *style_background = nullptr;
	std::optional<vl::presentation::VKEY> suppress_command_char;
	bool invalid_name = false;
	vl::presentation::Color normal_foreground;
	void SetInvalidName(bool invalid);
	std::vector<agi::signal::Connection> connections;
	std::vector<std::function<void()>> disconnect;
	bool open = false, updating = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	std::vector<std::string> style_names;
	void Refresh(bool focus, bool preserve_style = false);
	void Activate();
	bool PrepareAction();
	void Play(bool video);
	void Complete();
	void Navigate(int direction);
	bool HandleKey(vl::presentation::NativeWindowKeyInfo const& key);

	public:
	StylingAssistantDialog(SubtitleDocument& document, std::shared_ptr<agi::hotkey::Hotkey> hotkeys,
						   StylingAssistantMedia media, std::function<bool(std::string const&)> command, std::function<bool()> allowed,
						   std::function<bool()> prepare, std::function<void(bool)> project);
	~StylingAssistantDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	void Commit(bool next);
	void UpdateInputState();
	bool IsOpen() const { return open; }
	auto *GetWindow() const { return window.get(); }
	auto *GetStyleEditor() const { return style_name; }
	auto *GetStyleList() const { return styles; }
	vl::presentation::Color GetStyleBackground() const;
	vl::presentation::Color GetStyleForeground() const;
	vl::presentation::Color GetStyleCaretTemplateColor() const;
	std::optional<vl::presentation::Color> GetDocumentCaretColor() const;
	auto *GetCurrentLine() const { return current_line; }
	auto *GetPlayAudio() const { return play_audio; }
	auto *GetPlayVideo() const { return play_video; }
	auto *GetAutoSeek() const { return auto_seek; }
};
}
