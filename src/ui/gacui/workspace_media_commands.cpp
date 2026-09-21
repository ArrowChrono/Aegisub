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
	std::function<void(bool, bool)> set_display;
	std::function<std::pair<bool, bool>()> display_state;
	GuiToolstripMenuBar *bar;
	MediaMenuButton *audio_menu;
	MediaMenuButton *video_menu;
	MediaMenuButton *view_menu;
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

	void Bind(MediaMenuButton *menu, std::string name, wchar_t const *text, wchar_t const *alt,
			  std::function<void()> execute, std::function<bool()> enabled,
			  bool repeat = false, std::function<bool()> checked = {}) {
		auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		item->SetText(text);
		item->SetAlt(alt);
		item->SetAutoSelection(false);
		menu->GetToolstripSubMenu()->GetToolstripItems().Add(item);
		commands.emplace(name, Command{.item = item, .execute = std::move(execute), .enabled = std::move(enabled), .checked = std::move(checked), .repeat = repeat});
		Listen(item->Clicked, [this, name = std::move(name)](GuiGraphicsComposition *, GuiEventArgs&) { Execute(name, false); });
	}

	public:
	Impl(GuiWindow& window, GuiControl& menu_container, EditorWindow& editor,
		 AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
		 std::function<void(std::exception_ptr)> report_error,
		 std::function<void(bool, bool)> set_display, std::function<std::pair<bool, bool>()> display_state)
		: window(window), editor(editor), audio(audio), video(video), playback(playback), report_error(std::move(report_error)),
		  set_display(std::move(set_display)), display_state(std::move(display_state)),
		  bar(new GuiToolstripMenuBar(theme::ThemeName::MenuBar)) {
		bar->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		menu_container.AddChild(bar);
		audio_menu = AddMenu(L"Audio", L"A");
		video_menu = AddMenu(L"Video", L"V");
		view_menu = AddMenu(L"View", L"W");
		struct DisplayMode {
			char const *command;
			wchar_t const *label;
			wchar_t const *alt;
			bool video;
			bool audio;
		};
		for (auto const& mode : {
				 DisplayMode{.command = "app/display/subs", .label = L"Subtitles only", .alt = L"S", .video = false, .audio = false},
				 DisplayMode{.command = "app/display/audio_subs", .label = L"Audio and subtitles", .alt = L"A", .video = false, .audio = true},
				 DisplayMode{.command = "app/display/video_subs", .label = L"Video and subtitles", .alt = L"V", .video = true, .audio = false},
				 DisplayMode{.command = "app/display/full", .label = L"Video, audio and subtitles", .alt = L"F", .video = true, .audio = true}}) {
			Bind(view_menu, mode.command, mode.label, mode.alt, [this, mode] { this->set_display(mode.video, mode.audio); RefreshMenus(); }, [] { return true; }, false, [this, mode] { return this->display_state() == std::pair{mode.video, mode.audio}; });
		}

		Bind(audio_menu, "audio/open", L"Open audio...", L"O", [this] { this->audio.Open(); }, [] { return true; });
		Bind(audio_menu, "audio/close", L"Close audio", L"C", [this] { this->audio.Close(); }, [this] { auto const& state = this->audio.Snapshot(); return state.loaded || state.opening; });
		Bind(audio_menu, "gacui/audio/cancel-open", L"Cancel audio open", L"X", [this] { this->audio.CancelOpen(); }, [this] { return this->audio.Snapshot().opening; });
		// Both wx commands freeze the current markers in dialogue mode. Dynamic
		// selection-end tracking and karaoke syllable ranges are not implemented.
		Bind(audio_menu, "audio/play/line", L"Play draft line", L"L", [this] { this->audio.PlaySelection(); }, [this] { return AudioReady() && HasDraftRange(); });
		Bind(audio_menu, "audio/play/current", L"Play current range", L"U", [this] { this->audio.PlaySelection(); }, [this] { return AudioReady() && HasDraftRange(); });
		Bind(audio_menu, "gacui/audio/play-applied-line", L"Play applied line", L"D", [this] { this->audio.PlayLine(); }, [this] { return this->audio.GetButton(AudioAction::PlayLine)->GetEnabled(); });
		Bind(audio_menu, "audio/stop", L"Stop playback", L"S", [this] { this->audio.Stop(); }, [this] { auto const& state = this->audio.Snapshot(); return PlayingVideo() || state.starting || state.playing || state.stopping; });
		Bind(audio_menu, "gacui/audio/pan-left", L"Pan left half a view", L"H", [this] { this->audio.PanWaveform(-1); }, [this] { return AudioReady(); }, true);
		Bind(audio_menu, "gacui/audio/pan-right", L"Pan right half a view", L"R", [this] { this->audio.PanWaveform(1); }, [this] { return AudioReady(); }, true);
		Bind(audio_menu, "gacui/audio/zoom-in", L"Zoom in", L"I", [this] { this->audio.ZoomWaveform(0.5); }, [this] { return AudioReady(); }, true);
		Bind(audio_menu, "gacui/audio/zoom-out", L"Zoom out", L"Z", [this] { this->audio.ZoomWaveform(2.0); }, [this] { return AudioReady(); }, true);
		Bind(audio_menu, "gacui/audio/fit-selection", L"Fit current range", L"F", [this] { this->audio.FitTimingRange(); }, [this] { return AudioReady() && this->audio.Waveform().Snapshot().range.has_value(); });
		Bind(audio_menu, "audio/view/spectrum", L"Spectrum display", L"P", [this] { this->audio.SetSpectrum(true); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return this->audio.IsSpectrum(); });
		Bind(audio_menu, "audio/view/waveform", L"Waveform display", L"W", [this] { this->audio.SetSpectrum(false); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return !this->audio.IsSpectrum(); });
		Bind(audio_menu, "audio/opt/spectrum", L"Toggle spectrum", L"T", [this] { this->audio.SetSpectrum(!this->audio.IsSpectrum()); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return this->audio.IsSpectrum(); });

		Bind(video_menu, "video/open", L"Open video...", L"O", [this] { this->video.Open(); }, [] { return true; });
		Bind(video_menu, "video/close", L"Close video", L"C", [this] { this->video.Close(); }, [this] { auto const& state = this->video.Snapshot(); return state.loaded || state.opening; });
		Bind(video_menu, "gacui/video/cancel-open", L"Cancel video open", L"X", [this] { this->video.CancelOpen(); }, [this] { return this->video.Snapshot().opening; });
		Bind(video_menu, "video/play", L"Play or stop video", L"P", [this] {
			if (PlayingVideo()) this->playback.Stop();
			else { this->set_display(true, this->display_state().second); this->playback.Play(); } }, [this] { return PlayingVideo() || (VideoReady() && !this->audio.Snapshot().opening); });
		Bind(video_menu, "video/play/line", L"Play applied line", L"L", [this] {
			this->set_display(true, this->display_state().second); this->playback.PlayLine(); }, [this] { return VideoReady() && !this->audio.Snapshot().opening && this->video.GetButton(VideoAction::PlayLine)->GetEnabled(); });
		Bind(video_menu, "video/stop", L"Stop video", L"S", [this] { this->playback.Stop(); }, [this] { return PlayingVideo(); });
		Bind(video_menu, "video/frame/prev", L"Previous frame", L"R", [this] { this->video.Seek(this->video.Snapshot().requested_frame - 1); }, [this] { return VideoReady() && !PlayingVideo() && this->video.Snapshot().requested_frame > 0; }, true);
		Bind(video_menu, "video/frame/next", L"Next frame", L"N", [this] { this->video.Seek(this->video.Snapshot().requested_frame + 1); }, [this] { auto const& state = this->video.Snapshot(); return VideoReady() && !PlayingVideo() && state.requested_frame + 1 < state.frame_count; }, true);
		RefreshMenus();
	}

	~Impl() {
		audio_menu->Retire();
		video_menu->Retire();
		view_menu->Retire();
		audio_menu->SetSubMenuOpening(false);
		video_menu->SetSubMenuOpening(false);
		view_menu->SetSubMenuOpening(false);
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
	[[nodiscard]] GuiToolstripButton *GetViewMenuButton() const { return view_menu; }
	[[nodiscard]] GuiToolstripButton *GetMenuItem(std::string const& name) const {
		auto const found = commands.find(name);
		return found == commands.end() ? nullptr : found->second.item;
	}
};

WorkspaceMediaCommands::WorkspaceMediaCommands(GuiWindow& window, GuiControl& menu_container,
											   EditorWindow& editor, AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
											   std::function<void(std::exception_ptr)> report_error,
											   std::function<void(bool, bool)> set_display,
											   std::function<std::pair<bool, bool>()> display_state)
	: impl(std::make_unique<Impl>(window, menu_container, editor, audio, video, playback, std::move(report_error), std::move(set_display), std::move(display_state))) {}
WorkspaceMediaCommands::~WorkspaceMediaCommands() = default;
bool WorkspaceMediaCommands::Execute(std::string const& name, bool repeat) { return impl->Execute(name, repeat); }
std::string WorkspaceMediaCommands::KeyboardContext() const { return impl->KeyboardContext(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuButton(bool audio) const { return impl->GetMenuButton(audio); }
GuiToolstripButton *WorkspaceMediaCommands::GetViewMenuButton() const { return impl->GetViewMenuButton(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuItem(std::string const& name) const { return impl->GetMenuItem(name); }

}
