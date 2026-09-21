#include "workspace_media_commands.h"

#include "audio_waveform.h"
#include "audio_window.h"
#include "editor_window.h"
#include "playback_controller.h"
#include "video_window.h"

#include <GacUI.h>

#include <map>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

class MediaMenuButton final : public GuiToolstripButton {
	std::function<void()> prepare;

	protected:
	IGuiAltActionHost *GetActivatingAltHost() override {
		// GacUI collects enabled access keys before BeforeSubMenuOpening.
		if (prepare)
			prepare();
		return GuiToolstripButton::GetActivatingAltHost();
	}

	public:
	explicit MediaMenuButton(std::function<void()> prepare)
		: GuiToolstripButton(theme::ThemeName::MenuBarButton), prepare(std::move(prepare)) {}
	void Retire() {
		prepare = {};
		SetEnabled(false);
	}
};
}

class WorkspaceMediaCommands::Impl final {
	GuiWindow& window;
	EditorWindow& editor;
	AudioWindow& audio;
	VideoWindow& video;
	PlaybackController& playback;
	std::function<void(std::exception_ptr)> report_error;
	GuiToolstripMenuBar *bar;
	MediaMenuButton *audio_menu;
	MediaMenuButton *video_menu;
	struct Command {
		GuiToolstripButton *item;
		std::function<void()> execute;
		std::function<bool()> enabled;
		std::function<bool()> checked;
		bool repeat;
	};
	std::map<std::string, Command, std::less<>> commands;
	std::vector<std::function<void()>> disconnect;

	template <class Event, class Callback>
	void Listen(Event& event, Callback const& callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}

	[[nodiscard]] bool PlayingVideo() const {
		auto const phase = playback.Snapshot().phase;
		return phase != PlaybackPhase::Stopped && phase != PlaybackPhase::Error;
	}

	[[nodiscard]] bool VideoReady() const {
		auto const& state = video.Snapshot();
		return state.loaded && !state.opening && !video.HasPresentationFailed();
	}

	[[nodiscard]] bool AudioReady() const {
		auto const& state = audio.Snapshot();
		return state.loaded && !state.opening;
	}

	[[nodiscard]] bool HasDraftRange() const {
		auto const& range = audio.Waveform().Snapshot().range;
		return range && range->first >= 0 && range->second > range->first;
	}

	void RefreshMenus() {
		bool const blocked = editor.CommandsBlocked();
		for (auto const& [name, command] : commands) {
			command.item->SetEnabled(!blocked && command.enabled());
			command.item->SetSelected(command.checked && command.checked());
		}
	}

	MediaMenuButton *AddMenu(wchar_t const *text, wchar_t const *alt) {
		auto *menu = new MediaMenuButton([this] { RefreshMenus(); });
		menu->SetText(text);
		menu->SetAlt(alt);
		menu->CreateToolstripSubMenu({});
		bar->GetToolstripItems().Add(menu);
		Listen(menu->BeforeSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshMenus(); });
		return menu;
	}

	void Bind(bool audio, std::string name, wchar_t const *text, wchar_t const *alt,
			  std::function<void()> execute, std::function<bool()> enabled,
			  bool repeat = false, std::function<bool()> checked = {}) {
		auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		item->SetText(text);
		item->SetAlt(alt);
		item->SetAutoSelection(false);
		(audio ? audio_menu : video_menu)->GetToolstripSubMenu()->GetToolstripItems().Add(item);
		commands.emplace(name, Command{.item = item, .execute = std::move(execute), .enabled = std::move(enabled), .checked = std::move(checked), .repeat = repeat});
		Listen(item->Clicked, [this, name = std::move(name)](GuiGraphicsComposition *, GuiEventArgs&) { Execute(name, false); });
	}

	public:
	Impl(GuiWindow& window, GuiControl& menu_container, EditorWindow& editor,
		 AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
		 std::function<void(std::exception_ptr)> report_error)
		: window(window), editor(editor), audio(audio), video(video), playback(playback), report_error(std::move(report_error)),
		  bar(new GuiToolstripMenuBar(theme::ThemeName::MenuBar)) {
		bar->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		menu_container.AddChild(bar);
		audio_menu = AddMenu(L"Audio", L"A");
		video_menu = AddMenu(L"Video", L"V");

		Bind(true, "audio/open", L"Open audio...", L"O", [this] { this->audio.Open(); }, [] { return true; });
		Bind(true, "audio/close", L"Close audio", L"C", [this] { this->audio.Close(); }, [this] { auto const& state = this->audio.Snapshot(); return state.loaded || state.opening; });
		Bind(true, "gacui/audio/cancel-open", L"Cancel audio open", L"X", [this] { this->audio.CancelOpen(); }, [this] { return this->audio.Snapshot().opening; });
		// Both wx commands freeze the current markers in dialogue mode. Dynamic
		// selection-end tracking and karaoke syllable ranges are not implemented.
		Bind(true, "audio/play/line", L"Play draft line", L"L", [this] { this->audio.PlaySelection(); }, [this] { return AudioReady() && HasDraftRange(); });
		Bind(true, "audio/play/current", L"Play current range", L"U", [this] { this->audio.PlaySelection(); }, [this] { return AudioReady() && HasDraftRange(); });
		Bind(true, "gacui/audio/play-applied-line", L"Play applied line", L"D", [this] { this->audio.PlayLine(); }, [this] { return this->audio.GetButton(AudioAction::PlayLine)->GetEnabled(); });
		Bind(true, "audio/stop", L"Stop playback", L"S", [this] { this->audio.Stop(); }, [this] { auto const& state = this->audio.Snapshot(); return PlayingVideo() || state.starting || state.playing || state.stopping; });
		Bind(true, "gacui/audio/pan-left", L"Pan left half a view", L"H", [this] { this->audio.PanWaveform(-1); }, [this] { return AudioReady(); }, true);
		Bind(true, "gacui/audio/pan-right", L"Pan right half a view", L"R", [this] { this->audio.PanWaveform(1); }, [this] { return AudioReady(); }, true);
		Bind(true, "gacui/audio/zoom-in", L"Zoom in", L"I", [this] { this->audio.ZoomWaveform(0.5); }, [this] { return AudioReady(); }, true);
		Bind(true, "gacui/audio/zoom-out", L"Zoom out", L"Z", [this] { this->audio.ZoomWaveform(2.0); }, [this] { return AudioReady(); }, true);
		Bind(true, "gacui/audio/fit-selection", L"Fit current range", L"F", [this] { this->audio.FitTimingRange(); }, [this] { return AudioReady() && this->audio.Waveform().Snapshot().range.has_value(); });
		Bind(true, "audio/view/spectrum", L"Spectrum display", L"P", [this] { this->audio.SetSpectrum(true); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return this->audio.IsSpectrum(); });
		Bind(true, "audio/view/waveform", L"Waveform display", L"W", [this] { this->audio.SetSpectrum(false); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return !this->audio.IsSpectrum(); });
		Bind(true, "audio/opt/spectrum", L"Toggle spectrum", L"T", [this] { this->audio.SetSpectrum(!this->audio.IsSpectrum()); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return this->audio.IsSpectrum(); });

		Bind(false, "video/open", L"Open video...", L"O", [this] { this->video.Open(); }, [] { return true; });
		Bind(false, "video/close", L"Close video", L"C", [this] { this->video.Close(); }, [this] { auto const& state = this->video.Snapshot(); return state.loaded || state.opening; });
		Bind(false, "gacui/video/cancel-open", L"Cancel video open", L"X", [this] { this->video.CancelOpen(); }, [this] { return this->video.Snapshot().opening; });
		Bind(false, "video/play", L"Play or stop video", L"P", [this] { if (PlayingVideo()) this->playback.Stop(); else this->playback.Play(); }, [this] { return PlayingVideo() || (VideoReady() && !this->audio.Snapshot().opening); });
		Bind(false, "video/play/line", L"Play applied line", L"L", [this] { this->playback.PlayLine(); }, [this] { return VideoReady() && !this->audio.Snapshot().opening && this->video.GetButton(VideoAction::PlayLine)->GetEnabled(); });
		Bind(false, "video/stop", L"Stop video", L"S", [this] { this->playback.Stop(); }, [this] { return PlayingVideo(); });
		Bind(false, "video/frame/prev", L"Previous frame", L"R", [this] { this->video.Seek(this->video.Snapshot().requested_frame - 1); }, [this] { return VideoReady() && !PlayingVideo() && this->video.Snapshot().requested_frame > 0; }, true);
		Bind(false, "video/frame/next", L"Next frame", L"N", [this] { this->video.Seek(this->video.Snapshot().requested_frame + 1); }, [this] { auto const& state = this->video.Snapshot(); return VideoReady() && !PlayingVideo() && state.requested_frame + 1 < state.frame_count; }, true);
		RefreshMenus();
	}

	~Impl() {
		audio_menu->Retire();
		video_menu->Retire();
		audio_menu->SetSubMenuOpening(false);
		video_menu->SetSubMenuOpening(false);
		for (auto const& detach : disconnect)
			detach();
		bar->SetEnabled(false);
	}

	bool Execute(std::string const& name, bool repeat) {
		auto const found = commands.find(name);
		if (found == commands.end())
			return false;
		auto const& command = found->second;
		if (editor.CommandsBlocked() || (repeat && !command.repeat) || !command.enabled())
			return true;
		auto action = command.execute;
		auto on_error = report_error;
		try {
			action();
		}
		catch (...) {
			if (on_error)
				on_error(std::current_exception());
		}
		return true;
	}

	[[nodiscard]] std::string KeyboardContext() const {
		auto *focused = window.GetGraphicsHost()->GetFocusedComposition();
		if (focused == audio.Waveform().GetComposition())
			return "Audio";
		if (focused == video.GetDisplayComposition())
			return "Video";
		return {};
	}

	[[nodiscard]] GuiToolstripButton *GetMenuButton(bool audio) const { return audio ? audio_menu : video_menu; }
	[[nodiscard]] GuiToolstripButton *GetMenuItem(std::string const& name) const {
		auto const found = commands.find(name);
		return found == commands.end() ? nullptr : found->second.item;
	}
};

WorkspaceMediaCommands::WorkspaceMediaCommands(GuiWindow& window, GuiControl& menu_container,
											   EditorWindow& editor, AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
											   std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(window, menu_container, editor, audio, video, playback, std::move(report_error))) {}
WorkspaceMediaCommands::~WorkspaceMediaCommands() = default;
bool WorkspaceMediaCommands::Execute(std::string const& name, bool repeat) { return impl->Execute(name, repeat); }
std::string WorkspaceMediaCommands::KeyboardContext() const { return impl->KeyboardContext(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuButton(bool audio) const { return impl->GetMenuButton(audio); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuItem(std::string const& name) const { return impl->GetMenuItem(name); }

}
