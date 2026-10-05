#include "workspace_media_commands.h"

#include "audio_waveform.h"
#include "audio_window.h"
#include "editor_window.h"
#include "playback_controller.h"
#include "options.h"
#include "video_window.h"

#include <GacUI.h>
#include <libaegisub/signal.h>

#include <map>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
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
	GuiToolstripButton *file_menu;
	GuiToolstripButton *edit_menu;
	GuiToolstripButton *subtitle_menu;
	GuiToolstripButton *timing_menu;
	GuiToolstripButton *automation_menu;
	GuiToolstripButton *help_menu;
	GuiToolstripButton *audio_menu;
	GuiToolstripButton *video_menu;
	GuiToolstripButton *view_menu;
	struct Command {
		GuiToolstripButton *item;
		std::function<void()> execute;
		std::function<bool()> enabled;
		std::function<bool()> checked;
		bool repeat;
	};
	std::map<std::string, Command, std::less<>> commands;
	std::vector<std::function<void()>> disconnect;
	std::vector<agi::signal::Connection> option_connections;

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

	void AdjustTiming(std::int64_t start_delta, std::int64_t end_delta) {
		auto range = editor.GetTimingRange();
		if (!range)
			return;
		auto const start = std::clamp(range->first + start_delta, std::int64_t{0}, range->second);
		auto const end = std::clamp(range->second + end_delta, start, std::int64_t{std::numeric_limits<int>::max()});
		AudioTimingEdit edit{.kind = start_delta ? AudioTimingEditKind::Start : AudioTimingEditKind::End,
							 .original_start = range->first,
							 .original_end = range->second,
							 .start = start,
							 .end = end,
							 .target_ms = start_delta ? start : end,
							 .begin = true,
							 .finish = true};
		editor.SetAudioTimingDraft(edit);
	}

	void RefreshMenus() {
		bool const blocked = editor.CommandsBlocked();
		for (auto const& [name, command] : commands) {
			command.item->SetEnabled(!blocked && command.enabled());
			command.item->SetSelected(command.checked && command.checked());
		}
	}

	void BindItem(GuiToolstripButton *item, std::string name, std::function<void()> execute,
				  std::function<bool()> enabled, bool repeat = false, std::function<bool()> checked = {}) {
		commands.emplace(name, Command{.item = item, .execute = std::move(execute), .enabled = std::move(enabled), .checked = std::move(checked), .repeat = repeat});
		Listen(item->Clicked, [this, name = std::move(name)](GuiGraphicsComposition *, GuiEventArgs&) { Execute(name, false); });
	}

	public:
	Impl(GuiWindow& window, WorkspaceMenuView const& menu_view, EditorWindow& editor,
		 AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
		 std::function<void(std::exception_ptr)> report_error,
		 std::function<void(bool, bool)> set_display, std::function<std::pair<bool, bool>()> display_state,
		 std::function<void()> toggle_detached, std::function<bool()> is_detached)
		: window(window), editor(editor), audio(audio), video(video), playback(playback), report_error(std::move(report_error)),
		  set_display(std::move(set_display)), display_state(std::move(display_state)), bar(menu_view.bar) {
		for (auto const& [name, menu] : menu_view.top_level)
			Listen(menu->BeforeSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshMenus(); });
		file_menu = menu_view.top_level.at("File");
		edit_menu = menu_view.top_level.at("Edit");
		subtitle_menu = menu_view.top_level.at("Subtitle");
		timing_menu = menu_view.top_level.at("Timing");
		automation_menu = menu_view.top_level.at("Automation");
		help_menu = menu_view.top_level.at("Help");
		video_menu = menu_view.top_level.at("Video");
		audio_menu = menu_view.top_level.at("Audio");
		view_menu = menu_view.top_level.at("View");
		for (auto const& [name, item] : menu_view.editor_items) {
			editor.SetCommandDisplayName(name, item->GetText());
			BindItem(item, name, [this, name] { this->editor.ExecuteCommand(name); }, [this, name] { return this->editor.QueryCommand(name).enabled; });
		}

		editor.SetCommandChangedCallback([this] { RefreshMenus(); });

		struct DisplayMode {
			char const *command;
			bool video;
			bool audio;
		};
		for (auto const& mode : {
				 DisplayMode{.command = "app/display/subs", .video = false, .audio = false},
				 DisplayMode{.command = "app/display/audio_subs", .video = false, .audio = true},
				 DisplayMode{.command = "app/display/video_subs", .video = true, .audio = false},
				 DisplayMode{.command = "app/display/full", .video = true, .audio = true}}) {
			BindItem(menu_view.media_items.at(mode.command), mode.command, [this, mode] { this->set_display(mode.video, mode.audio); RefreshMenus(); }, [] { return true; }, false, [this, mode] { return this->display_state() == std::pair{mode.video, mode.audio}; });
		}

		bool const can_detach = static_cast<bool>(toggle_detached);
		BindItem(menu_view.media_items.at("video/detach"), "video/detach", std::move(toggle_detached), [can_detach] { return can_detach; }, false, std::move(is_detached));

		BindItem(menu_view.media_items.at("audio/open"), "audio/open", [this] { this->audio.Open(); }, [] { return true; });
		BindItem(menu_view.media_items.at("audio/close"), "audio/close", [this] { this->audio.Close(); }, [this] { auto const& state = this->audio.Snapshot(); return state.loaded || state.opening; });
		BindItem(menu_view.media_items.at("gacui/audio/cancel-open"), "gacui/audio/cancel-open", [this] { this->audio.CancelOpen(); }, [this] { return this->audio.Snapshot().opening; });
		BindItem(menu_view.media_items.at("audio/play/line"), "audio/play/line", [this] { this->audio.PlaySelection(false); }, [this] { return AudioReady() && HasDraftRange(); });
		BindItem(menu_view.media_items.at("audio/play/current"), "audio/play/current", [this] { this->audio.PlaySelection(false); }, [this] { return AudioReady() && HasDraftRange(); });
		BindItem(menu_view.media_items.at("audio/play/selection"), "audio/play/selection", [this] { this->audio.PlaySelection(); }, [this] { return AudioReady() && HasDraftRange(); });
		BindItem(menu_view.media_items.at("audio/play/toggle"), "audio/play/toggle", [this] { this->audio.TogglePlayback(); }, [this] { return AudioReady() && HasDraftRange(); });
		BindItem(menu_view.media_items.at("audio/play/to_end"), "audio/play/to_end", [this] { this->audio.PlayToEnd(); }, [this] { return AudioReady() && HasDraftRange(); });
		for (auto const& [name, section] : {std::pair{"before", AudioPlaybackSection::Before}, {"after", AudioPlaybackSection::After}, {"begin", AudioPlaybackSection::Begin}, {"end", AudioPlaybackSection::End}}) {
			auto command = std::string("audio/play/selection/") + name;
			BindItem(menu_view.media_items.at(command), command, [this, section] { this->audio.PlaySection(section); }, [this] { return AudioReady() && HasDraftRange(); });
		}
		auto can_time = [this] { return AudioReady() && this->editor.GetTimingRange().has_value(); };
		BindItem(menu_view.media_items.at("audio/commit"), "audio/commit", [this] { this->editor.CommitTiming(OPT_GET("Audio/Next Line on Commit")->GetBool()); }, can_time);
		BindItem(menu_view.media_items.at("audio/commit/stay"), "audio/commit/stay", [this] { this->editor.CommitTiming(); }, can_time);
		BindItem(menu_view.media_items.at("audio/commit/next"), "audio/commit/next", [this] { this->editor.CommitTiming(true); }, can_time);
		BindItem(menu_view.media_items.at("audio/commit/default"), "audio/commit/default", [this] { this->editor.CommitTiming(); this->editor.NavigateTiming(1, true); }, can_time);
		BindItem(menu_view.media_items.at("time/next"), "time/next", [this] { this->editor.NavigateTiming(1); }, can_time, true);
		BindItem(menu_view.media_items.at("time/prev"), "time/prev", [this] { this->editor.NavigateTiming(-1); }, can_time, true);
		BindItem(menu_view.media_items.at("time/lead/in"), "time/lead/in", [this] { AdjustTiming(-OPT_GET("Audio/Lead/IN")->GetInt(), 0); }, can_time);
		BindItem(menu_view.media_items.at("time/lead/out"), "time/lead/out", [this] { AdjustTiming(0, OPT_GET("Audio/Lead/OUT")->GetInt()); }, can_time);
		for (int direction : {-1, 1}) {
			auto suffix = direction > 0 ? "increase" : "decrease";
			BindItem(menu_view.media_items.at(std::string("time/start/") + suffix), std::string("time/start/") + suffix, [this, direction] { AdjustTiming(direction * 10, 0); }, can_time, true);
			for (auto shift : {"", "/shift"})
				BindItem(menu_view.media_items.at(std::string("time/length/") + suffix + shift), std::string("time/length/") + suffix + shift, [this, direction] { AdjustTiming(0, direction * 10); }, can_time, true);
		}
		BindItem(menu_view.media_items.at("audio/scroll/left"), "audio/scroll/left", [this] { this->audio.ScrollWaveform(-128); }, [this] { return AudioReady(); }, true);
		BindItem(menu_view.media_items.at("audio/scroll/right"), "audio/scroll/right", [this] { this->audio.ScrollWaveform(128); }, [this] { return AudioReady(); }, true);
		BindItem(menu_view.media_items.at("audio/go_to"), "audio/go_to", [this] { this->audio.ScrollTimingRangeIntoView(); }, can_time);
		BindItem(menu_view.media_items.at("audio/opt/autocommit"), "audio/opt/autocommit", [this] { this->audio.SetAutoCommit(!OPT_GET("Audio/Auto/Commit")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Auto/Commit")->GetBool(); });
		BindItem(menu_view.media_items.at("audio/opt/autonext"), "audio/opt/autonext", [this] { this->audio.SetAutoNext(!OPT_GET("Audio/Next Line on Commit")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Next Line on Commit")->GetBool(); });
		BindItem(menu_view.media_items.at("audio/opt/autoscroll"), "audio/opt/autoscroll", [this] { this->audio.SetAutoScroll(!OPT_GET("Audio/Auto/Scroll")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Auto/Scroll")->GetBool(); });
		BindItem(menu_view.media_items.at("audio/opt/vertical_link"), "audio/opt/vertical_link", [this] { this->audio.SetVolumeLinked(!OPT_GET("Audio/Link")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Link")->GetBool(); });
		BindItem(menu_view.media_items.at("app/toggle/global_hotkeys"), "app/toggle/global_hotkeys", [] { OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(!OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool(); });
		BindItem(menu_view.media_items.at("gacui/audio/play-applied-line"), "gacui/audio/play-applied-line", [this] { this->audio.PlayLine(); }, [this] { return this->audio.GetButton(AudioAction::PlayLine)->GetEnabled(); });
		BindItem(menu_view.media_items.at("audio/stop"), "audio/stop", [this] { this->audio.Stop(); }, [this] { auto const& state = this->audio.Snapshot(); return PlayingVideo() || state.starting || state.playing || state.stopping; });
		BindItem(menu_view.media_items.at("gacui/audio/pan-left"), "gacui/audio/pan-left", [this] { this->audio.PanWaveform(-1); }, [this] { return AudioReady(); }, true);
		BindItem(menu_view.media_items.at("gacui/audio/pan-right"), "gacui/audio/pan-right", [this] { this->audio.PanWaveform(1); }, [this] { return AudioReady(); }, true);
		BindItem(menu_view.media_items.at("gacui/audio/zoom-in"), "gacui/audio/zoom-in", [this] { this->audio.ZoomWaveform(0.5); }, [this] { return AudioReady(); }, true);
		BindItem(menu_view.media_items.at("gacui/audio/zoom-out"), "gacui/audio/zoom-out", [this] { this->audio.ZoomWaveform(2.0); }, [this] { return AudioReady(); }, true);
		BindItem(menu_view.media_items.at("gacui/audio/fit-selection"), "gacui/audio/fit-selection", [this] { this->audio.FitTimingRange(); }, [this] { return AudioReady() && this->audio.Waveform().Snapshot().range.has_value(); });
		BindItem(menu_view.media_items.at("audio/view/spectrum"), "audio/view/spectrum", [this] { this->audio.SetSpectrum(true); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return this->audio.IsSpectrum(); });
		BindItem(menu_view.media_items.at("audio/view/waveform"), "audio/view/waveform", [this] { this->audio.SetSpectrum(false); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return !this->audio.IsSpectrum(); });
		BindItem(menu_view.media_items.at("audio/opt/spectrum"), "audio/opt/spectrum", [this] { this->audio.SetSpectrum(!this->audio.IsSpectrum()); }, [this] { return AudioReady() && this->audio.UsesSkiaAudio(); }, false, [this] { return this->audio.IsSpectrum(); });

		BindItem(menu_view.media_items.at("video/open"), "video/open", [this] { this->video.Open(); }, [] { return true; });
		BindItem(menu_view.media_items.at("video/close"), "video/close", [this] { this->video.Close(); }, [this] { auto const& state = this->video.Snapshot(); return state.loaded || state.opening; });
		BindItem(menu_view.media_items.at("gacui/video/cancel-open"), "gacui/video/cancel-open", [this] { this->video.CancelOpen(); }, [this] { return this->video.Snapshot().opening; });
		BindItem(menu_view.media_items.at("video/play"), "video/play", [this] {
			if (PlayingVideo()) this->playback.Stop();
			else { this->set_display(true, this->display_state().second); this->playback.Play(); } }, [this] { return PlayingVideo() || (VideoReady() && !this->audio.Snapshot().opening); });
		BindItem(menu_view.media_items.at("video/play/line"), "video/play/line", [this] {
			this->set_display(true, this->display_state().second); this->playback.PlayLine(); }, [this] { return VideoReady() && !this->audio.Snapshot().opening && this->video.GetButton(VideoAction::PlayLine)->GetEnabled(); });
		BindItem(menu_view.media_items.at("video/stop"), "video/stop", [this] { this->playback.Stop(); }, [this] { return PlayingVideo(); });
		BindItem(menu_view.media_items.at("video/frame/prev"), "video/frame/prev", [this] { this->video.Seek(this->video.Snapshot().requested_frame - 1); }, [this] { return VideoReady() && !PlayingVideo() && this->video.Snapshot().requested_frame > 0; }, true);
		BindItem(menu_view.media_items.at("video/frame/next"), "video/frame/next", [this] { this->video.Seek(this->video.Snapshot().requested_frame + 1); }, [this] { auto const& state = this->video.Snapshot(); return VideoReady() && !PlayingVideo() && state.requested_frame + 1 < state.frame_count; }, true);
		Listen(video.GetButton(VideoAction::Stop)->EnabledChanged,
			   [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshMenus(); });
		for (auto const *option : {"Audio/Auto/Commit", "Audio/Next Line on Commit", "Audio/Auto/Scroll", "Audio/Link", "Audio/Medusa Timing Hotkeys", "Audio/Spectrum"})
			option_connections.emplace_back(OPT_SUB(option, &Impl::RefreshMenus, this));
		RefreshMenus();
	}

	~Impl() {
		editor.SetCommandChangedCallback({});
		option_connections.clear();
		file_menu->SetEnabled(false);
		edit_menu->SetEnabled(false);
		subtitle_menu->SetEnabled(false);
		timing_menu->SetEnabled(false);
		audio_menu->SetEnabled(false);
		video_menu->SetEnabled(false);
		automation_menu->SetEnabled(false);
		view_menu->SetEnabled(false);
		help_menu->SetEnabled(false);
		file_menu->SetSubMenuOpening(false);
		edit_menu->SetSubMenuOpening(false);
		subtitle_menu->SetSubMenuOpening(false);
		timing_menu->SetSubMenuOpening(false);
		audio_menu->SetSubMenuOpening(false);
		video_menu->SetSubMenuOpening(false);
		automation_menu->SetSubMenuOpening(false);
		view_menu->SetSubMenuOpening(false);
		help_menu->SetSubMenuOpening(false);
		for (auto const& detach : disconnect)
			detach();
		bar->SetEnabled(false);
	}

	void RefreshState() { RefreshMenus(); }

	bool Execute(std::string const& name, bool repeat) {
		auto const found = commands.find(name);
		if (found == commands.end())
			return false;
		auto const& command = found->second;
		if (editor.CommandsBlocked() || (repeat && !command.repeat) || !command.enabled())
			return true;
		if (!editor.QueryCommand(name).exists)
			editor.SetLastCommand(command.item->GetText());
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

WorkspaceMediaCommands::WorkspaceMediaCommands(GuiWindow& window, WorkspaceMenuView const& menu_view,
											   EditorWindow& editor, AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
											   std::function<void(std::exception_ptr)> report_error,
											   std::function<void(bool, bool)> set_display,
											   std::function<std::pair<bool, bool>()> display_state,
											   std::function<void()> toggle_detached, std::function<bool()> is_detached)
	: impl(std::make_unique<Impl>(window, menu_view, editor, audio, video, playback, std::move(report_error), std::move(set_display), std::move(display_state), std::move(toggle_detached), std::move(is_detached))) {}
WorkspaceMediaCommands::~WorkspaceMediaCommands() = default;
void WorkspaceMediaCommands::RefreshState() { impl->RefreshState(); }
bool WorkspaceMediaCommands::Execute(std::string const& name, bool repeat) { return impl->Execute(name, repeat); }
std::string WorkspaceMediaCommands::KeyboardContext() const { return impl->KeyboardContext(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuButton(bool audio) const { return impl->GetMenuButton(audio); }
GuiToolstripButton *WorkspaceMediaCommands::GetViewMenuButton() const { return impl->GetViewMenuButton(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuItem(std::string const& name) const { return impl->GetMenuItem(name); }

}
