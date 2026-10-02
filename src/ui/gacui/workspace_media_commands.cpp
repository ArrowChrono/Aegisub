#include "workspace_media_commands.h"

#include "audio_waveform.h"
#include "audio_window.h"
#include "editor_window.h"
#include "playback_controller.h"
#include "options.h"
#include "video_window.h"

#include <GacUI.h>

#include <map>
#include <algorithm>
#include <limits>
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
	MediaMenuButton *file_menu;
	MediaMenuButton *edit_menu;
	MediaMenuButton *subtitle_menu;
	MediaMenuButton *timing_menu;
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

	MediaMenuButton *AddMenu(wchar_t const *text, wchar_t const *alt) {
		auto *menu = new MediaMenuButton([this] { RefreshMenus(); });
		menu->SetText(text);
		menu->SetAlt(alt);
		menu->CreateToolstripSubMenu({});
		bar->GetToolstripItems().Add(menu);
		Listen(menu->BeforeSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshMenus(); });
		return menu;
	}

	GuiToolstripButton *AddGroup(GuiToolstripButton *parent, wchar_t const *label) {
		auto *group = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		group->SetText(label);
		group->CreateToolstripSubMenu({});
		parent->GetToolstripSubMenu()->GetToolstripItems().Add(group);
		return group;
	}
	void Bind(GuiToolstripButton *menu, std::string name, wchar_t const *text, wchar_t const *alt,
			  std::function<void()> execute, std::function<bool()> enabled,
			  bool repeat = false, std::function<bool()> checked = {}, wchar_t const *shortcut = nullptr) {
		auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		item->SetText(text);
		item->SetAlt(alt);
		if (shortcut)
			item->SetShortcutText(shortcut);
		item->SetAutoSelection(false);
		menu->GetToolstripSubMenu()->GetToolstripItems().Add(item);
		commands.emplace(name, Command{.item = item, .execute = std::move(execute), .enabled = std::move(enabled), .checked = std::move(checked), .repeat = repeat});
		Listen(item->Clicked, [this, name = std::move(name)](GuiGraphicsComposition *, GuiEventArgs&) { Execute(name, false); });
	}
	// A menu item mirroring an editor command. State follows the editor's own
	// guards; execution goes through the editor's guarded dispatcher.
	void BindEditor(GuiToolstripButton *menu, std::string name, wchar_t const *text, wchar_t const *shortcut = nullptr) {
		auto command = name;
		Bind(menu, std::move(name), text, L"",
			 [this, command] { editor.ExecuteCommand(command); },
			 [this, command] { return editor.QueryCommand(command).enabled; },
			 false, {}, shortcut);
	}
	// wx shows every main-menu command; entries whose host operation is not
	// implemented stay visible but disabled instead of silently disappearing.
	void AddDisabled(GuiToolstripButton *menu, wchar_t const *text) {
		auto *item = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		item->SetText(text);
		item->SetEnabled(false);
		menu->GetToolstripSubMenu()->GetToolstripItems().Add(item);
	}
	void AddSeparator(GuiToolstripButton *menu) {
		menu->GetToolstripSubMenu()->GetToolstripItems().Add(new GuiControl(theme::ThemeName::MenuSplitter));
	}

	public:
	Impl(GuiWindow& window, GuiControl& menu_container, EditorWindow& editor,
		 AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
		 std::function<void(std::exception_ptr)> report_error,
		 std::function<void(bool, bool)> set_display, std::function<std::pair<bool, bool>()> display_state,
		 std::function<void()> toggle_detached, std::function<bool()> is_detached)
		: window(window), editor(editor), audio(audio), video(video), playback(playback), report_error(std::move(report_error)),
		  set_display(std::move(set_display)), display_state(std::move(display_state)),
		  bar(new GuiToolstripMenuBar(theme::ThemeName::MenuBar)) {
		bar->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		menu_container.AddChild(bar);
		// The wx main menu starts with File/Edit/Subtitle/Timing. Items mirroring
		// editor commands follow the editor's own state; items without a host
		// implementation stay visible but disabled.
		file_menu = AddMenu(L"File", L"F");
		edit_menu = AddMenu(L"Edit", L"E");
		subtitle_menu = AddMenu(L"Subtitle", L"S");
		timing_menu = AddMenu(L"Timing", L"T");
		audio_menu = AddMenu(L"Audio", L"A");
		video_menu = AddMenu(L"Video", L"V");
		view_menu = AddMenu(L"View", L"W");

		BindEditor(file_menu, "subtitle/new", L"&New Subtitles", L"Ctrl-N");
		BindEditor(file_menu, "subtitle/open", L"&Open Subtitles...", L"Ctrl-O");
		AddSeparator(file_menu);
		BindEditor(file_menu, "subtitle/save", L"&Save Subtitles", L"Ctrl-S");
		BindEditor(file_menu, "subtitle/save/as", L"Save Subtitles &as...", L"Ctrl-Shift-S");
		AddSeparator(file_menu);
		for (auto const *label : {L"Open Subtitles with &Charset...", L"Open Subtitles from &Video", L"Open A&utosaved Subtitles...", L"&Export...", L"&Properties...", L"A&ttachments...", L"&Font Collector..."})
			AddDisabled(file_menu, label);

		BindEditor(edit_menu, "edit/undo", L"&Undo", L"Ctrl-Z");
		BindEditor(edit_menu, "edit/redo", L"&Redo", L"Ctrl-Y");
		AddSeparator(edit_menu);
		BindEditor(edit_menu, "edit/line/cut", L"Cu&t Lines", L"Ctrl-X");
		BindEditor(edit_menu, "edit/line/copy", L"&Copy Lines", L"Ctrl-C");
		BindEditor(edit_menu, "edit/line/paste", L"&Paste Lines", L"Ctrl-V");
		BindEditor(edit_menu, "edit/line/paste/over", L"Paste Lines &Over...", L"Ctrl-Shift-V");
		AddSeparator(edit_menu);
		for (auto const *label : {L"&Find...", L"Find &Next", L"Find &All", L"Find and R&eplace..."})
			AddDisabled(edit_menu, label);

		for (auto const *label : {L"&Styles Manager...", L"S&tyling Assistant...", L"&Translation Assistant...", L"&Resample Resolution...", L"Spell &Checker..."})
			AddDisabled(subtitle_menu, label);
		AddSeparator(subtitle_menu);
		BindEditor(subtitle_menu, "subtitle/insert/before", L"&Insert (before)");
		BindEditor(subtitle_menu, "subtitle/insert/after", L"Insert (after)");
		BindEditor(subtitle_menu, "edit/line/duplicate", L"&Duplicate Lines", L"Ctrl-D");
		BindEditor(subtitle_menu, "edit/line/delete", L"De&lete Lines", L"Ctrl-Delete");
		AddSeparator(subtitle_menu);
		// The Tools dropdown keeps its own sort items; these mirror the same
		// editor commands so both stay in sync through the command state.
		for (bool selected_only : {false, true}) {
			auto *sort_menu = AddGroup(subtitle_menu, selected_only ? L"Sort selected lines" : L"Sort all lines");
			for (auto const& [name, label] : {std::pair{"start", L"&Start Time"}, {"end", L"&End Time"}, {"style", L"St&yle Name"}, {"actor", L"&Actor Name"}, {"effect", L"&Effect"}, {"layer", L"&Layer"}}) {
				auto command = std::string("grid/sort/") + name + (selected_only ? "/selected" : "");
				BindEditor(sort_menu, command, label);
			}
		}
		AddSeparator(subtitle_menu);
		BindEditor(subtitle_menu, "grid/move/up", L"Move line up", L"Alt-Up");
		BindEditor(subtitle_menu, "grid/move/down", L"Move line down", L"Alt-Down");
		AddSeparator(subtitle_menu);
		BindEditor(subtitle_menu, "gacui/tool/check-fonts", L"Check fonts for missing glyphs...");
		for (auto const *label : {L"&Join Lines", L"Swap Lines", L"Select &All"})
			AddDisabled(subtitle_menu, label);

		BindEditor(timing_menu, "time/snap/start_video", L"Snap &Start to Video", L"Ctrl-3");
		BindEditor(timing_menu, "time/snap/end_video", L"Snap &End to Video", L"Ctrl-4");
		AddSeparator(timing_menu);
		for (auto const *label : {L"S&hift Times...", L"Shift to &Current Frame", L"Snap to S&cene"})
			AddDisabled(timing_menu, label);

		editor.SetCommandChangedCallback([this] { RefreshMenus(); });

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

		if (toggle_detached)
			Bind(view_menu, "video/detach", L"Detach video", L"D", std::move(toggle_detached), [] { return true; }, false, std::move(is_detached));

		Bind(audio_menu, "audio/open", L"Open audio...", L"O", [this] { this->audio.Open(); }, [] { return true; });
		Bind(audio_menu, "audio/close", L"Close audio", L"C", [this] { this->audio.Close(); }, [this] { auto const& state = this->audio.Snapshot(); return state.loaded || state.opening; });
		Bind(audio_menu, "gacui/audio/cancel-open", L"Cancel audio open", L"X", [this] { this->audio.CancelOpen(); }, [this] { return this->audio.Snapshot().opening; });
		Bind(audio_menu, "audio/play/line", L"Play current line", L"L", [this] { this->audio.PlaySelection(false); }, [this] { return AudioReady() && HasDraftRange(); });
		Bind(audio_menu, "audio/play/current", L"Play frozen range", L"U", [this] { this->audio.PlaySelection(false); }, [this] { return AudioReady() && HasDraftRange(); });
		auto *audition_menu = AddGroup(audio_menu, L"Audition");
		auto *audio_timing_menu = AddGroup(audio_menu, L"Timing");
		auto *options_menu = AddGroup(audio_menu, L"Options");
		Bind(audition_menu, "audio/play/selection", L"Play selection", L"", [this] { this->audio.PlaySelection(); }, [this] { return AudioReady() && HasDraftRange(); });
		Bind(audition_menu, "audio/play/toggle", L"Play selection or stop", L"", [this] { this->audio.TogglePlayback(); }, [this] { return AudioReady() && HasDraftRange(); });
		Bind(audition_menu, "audio/play/to_end", L"Play to end of file", L"", [this] { this->audio.PlayToEnd(); }, [this] { return AudioReady() && HasDraftRange(); });
		for (auto const& [name, section] : {std::pair{"before", AudioPlaybackSection::Before}, {"after", AudioPlaybackSection::After}, {"begin", AudioPlaybackSection::Begin}, {"end", AudioPlaybackSection::End}}) {
			auto command = std::string("audio/play/selection/") + name;
			auto label = vl::atow((std::string("Play selection ") + name).c_str());
			Bind(audition_menu, command, label.Buffer(), L"", [this, section] { this->audio.PlaySection(section); }, [this] { return AudioReady() && HasDraftRange(); });
		}
		auto can_time = [this] { return AudioReady() && this->editor.GetTimingRange().has_value(); };
		Bind(audio_timing_menu, "audio/commit", L"Commit timing", L"", [this] { this->editor.CommitTiming(OPT_GET("Audio/Next Line on Commit")->GetBool()); }, can_time);
		Bind(audio_timing_menu, "audio/commit/stay", L"Commit and stay", L"", [this] { this->editor.CommitTiming(); }, can_time);
		Bind(audio_timing_menu, "audio/commit/next", L"Commit and next", L"", [this] { this->editor.CommitTiming(true); }, can_time);
		Bind(audio_timing_menu, "audio/commit/default", L"Commit and reset next timing", L"", [this] { this->editor.CommitTiming(); this->editor.NavigateTiming(1, true); }, can_time);
		Bind(audio_timing_menu, "time/next", L"Next line", L"", [this] { this->editor.NavigateTiming(1); }, can_time, true);
		Bind(audio_timing_menu, "time/prev", L"Previous line", L"", [this] { this->editor.NavigateTiming(-1); }, can_time, true);
		Bind(audio_timing_menu, "time/lead/in", L"Add lead in", L"", [this] { AdjustTiming(-OPT_GET("Audio/Lead/IN")->GetInt(), 0); }, can_time);
		Bind(audio_timing_menu, "time/lead/out", L"Add lead out", L"", [this] { AdjustTiming(0, OPT_GET("Audio/Lead/OUT")->GetInt()); }, can_time);
		for (int direction : {-1, 1}) {
			auto suffix = direction > 0 ? "increase" : "decrease";
			Bind(audio_timing_menu, std::string("time/start/") + suffix, direction > 0 ? L"Start +10 ms" : L"Start -10 ms", L"", [this, direction] { AdjustTiming(direction * 10, 0); }, can_time, true);
			for (auto shift : {"", "/shift"})
				Bind(audio_timing_menu, std::string("time/length/") + suffix + shift, direction > 0 ? L"Length +10 ms" : L"Length -10 ms", L"", [this, direction] { AdjustTiming(0, direction * 10); }, can_time, true);
		}
		Bind(audio_timing_menu, "audio/scroll/left", L"Scroll left", L"", [this] { this->audio.ScrollWaveform(-128); }, [this] { return AudioReady(); }, true);
		Bind(audio_timing_menu, "audio/scroll/right", L"Scroll right", L"", [this] { this->audio.ScrollWaveform(128); }, [this] { return AudioReady(); }, true);
		Bind(audio_timing_menu, "audio/go_to", L"Go to selection", L"", [this] { this->audio.ScrollTimingRangeIntoView(); }, can_time);
		Bind(options_menu, "audio/opt/autocommit", L"Automatically commit timing", L"", [this] { this->audio.SetAutoCommit(!OPT_GET("Audio/Auto/Commit")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Auto/Commit")->GetBool(); });
		Bind(options_menu, "audio/opt/autonext", L"Next line on commit", L"", [this] { this->audio.SetAutoNext(!OPT_GET("Audio/Next Line on Commit")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Next Line on Commit")->GetBool(); });
		Bind(options_menu, "audio/opt/autoscroll", L"Auto scroll to selection", L"", [this] { this->audio.SetAutoScroll(!OPT_GET("Audio/Auto/Scroll")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Auto/Scroll")->GetBool(); });
		Bind(options_menu, "audio/opt/vertical_link", L"Link amplitude and volume", L"", [this] { this->audio.SetVolumeLinked(!OPT_GET("Audio/Link")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Link")->GetBool(); });
		Bind(options_menu, "app/toggle/global_hotkeys", L"Enable timing hotkeys in other panels", L"", [] { OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(!OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool(); });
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
		editor.SetCommandChangedCallback({});
		file_menu->Retire();
		edit_menu->Retire();
		subtitle_menu->Retire();
		timing_menu->Retire();
		audio_menu->Retire();
		video_menu->Retire();
		view_menu->Retire();
		file_menu->SetSubMenuOpening(false);
		edit_menu->SetSubMenuOpening(false);
		subtitle_menu->SetSubMenuOpening(false);
		timing_menu->SetSubMenuOpening(false);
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
											   std::function<std::pair<bool, bool>()> display_state,
											   std::function<void()> toggle_detached, std::function<bool()> is_detached)
	: impl(std::make_unique<Impl>(window, menu_container, editor, audio, video, playback, std::move(report_error), std::move(set_display), std::move(display_state), std::move(toggle_detached), std::move(is_detached))) {}
WorkspaceMediaCommands::~WorkspaceMediaCommands() = default;
bool WorkspaceMediaCommands::Execute(std::string const& name, bool repeat) { return impl->Execute(name, repeat); }
std::string WorkspaceMediaCommands::KeyboardContext() const { return impl->KeyboardContext(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuButton(bool audio) const { return impl->GetMenuButton(audio); }
GuiToolstripButton *WorkspaceMediaCommands::GetViewMenuButton() const { return impl->GetViewMenuButton(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuItem(std::string const& name) const { return impl->GetMenuItem(name); }

}
