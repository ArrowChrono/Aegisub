#include "workspace_media_commands.h"
#include "localization.h"
#include "audio_playback_section.h"
#include "about_dialog.h"

#include "audio_waveform.h"
#include "audio_window.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "editor_window.h"
#include "help_urls.h"
#include "include/aegisub/subtitles_provider.h"
#include "provider_catalog.h"
#include "playback_controller.h"
#include "options.h"
#include "single_choice_dialog.h"
#include "subtitle_document.h"
#include "ui_dispatch.h"
#include "video_window.h"
#include "video_navigation_ops.h"
#include "video_zoom.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <libaegisub/signal.h>
#include <shellapi.h>

#include <array>
#include <map>
#include <charconv>
#include <algorithm>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

std::string ToUtf8(vl::WString const& text) {
	auto const bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

void LaunchExternalUrl(std::string const& url) {
	auto const wide = ToGac(url);
	auto const result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide.Buffer(), nullptr, nullptr, SW_SHOWNORMAL));
	if (result <= 32)
		throw std::runtime_error(FormatTr("Could not open the help page in the default browser (error {}).", result));
}
}

class WorkspaceMediaCommands::Impl final {
	static constexpr std::pair<std::string_view, std::string_view> AspectAliases[]{
		{"video/aspect/default", "video/ar/default"},
		{"video/aspect/full", "video/ar/full"},
		{"video/aspect/wide", "video/ar/wide"},
		{"video/aspect/cinematic", "video/ar/cinematic"},
		{"video/aspect/custom", "video/ar/custom"}};

	static std::string_view CanonicalName(std::string_view name) {
		for (auto const& [alias, canonical] : AspectAliases)
			if (name == alias)
				return canonical;
		return name;
	}
	enum class RecentKind { Subtitle, Video, Audio, Keyframes, Timecodes };
	struct RecentFamily {
		RecentKind kind;
		char const *list;
		std::string_view prefix;
		std::string_view open_command;
		char const *label;
	};
	static constexpr std::array RecentFamilies{
		RecentFamily{RecentKind::Subtitle, "Subtitle", "recent/subtitle/", "subtitle/open", N_("Open recent subtitles")},
		RecentFamily{RecentKind::Video, "Video", "recent/video/", "video/open", N_("Open recent video")},
		RecentFamily{RecentKind::Audio, "Audio", "recent/audio/", "audio/open", N_("Open recent audio")},
		RecentFamily{RecentKind::Keyframes, "Keyframes", "recent/keyframes/", "keyframe/open", N_("Open recent keyframes")},
		RecentFamily{RecentKind::Timecodes, "Timecodes", "recent/timecodes/", "timecode/open", N_("Open recent timecodes")}};
	struct RecentTarget {
		RecentFamily const *family;
		std::size_t index;
		agi::fs::path path;
		bool operator==(RecentTarget const&) const = default;
	};
	agi::ui::UiActivationScope activation;
	GuiWindow& window;
	SubtitleDocument& document;
	EditorWindow& editor;
	AudioWindow& audio;
	VideoWindow& video;
	PlaybackController& playback;
	std::function<void(std::exception_ptr)> report_error;
	std::function<void(std::string const&)> external_url_launcher = LaunchExternalUrl;
	std::function<void(bool, bool)> set_display;
	std::function<std::pair<bool, bool>()> display_state;
	std::function<void()> automation_refresh;
	SecondarySubtitleCommands secondary_subtitles;
	std::unique_ptr<AboutDialog> about;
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
	GuiToolstripButton *aspect_menu;
	GuiToolstripButton *secondary_sources_menu;
	std::function<void(std::vector<WorkspaceRecentItem> const&)> set_secondary_source_items;
	std::map<std::string, GuiToolstripButton *, std::less<>> recent_menus;
	std::function<void(std::string const&, std::vector<WorkspaceRecentItem> const&)> set_recent_items;
	std::function<void(std::string const&, bool)> set_recent_enabled;
	struct Command {
		CommandDescriptor descriptor;
		std::function<void()> execute;
		std::function<bool()> enabled;
		std::function<bool()> checked;
	};
	std::map<std::string, Command, std::less<>> commands;
	std::multimap<std::string, GuiToolstripButton *, std::less<>> menu_bindings;
	std::array<std::vector<agi::fs::path>, RecentFamilies.size()> observed_recent_paths;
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
		return state.loaded && !state.opening && !state.scenechange_pending && !state.keypoint_pending && !state.motion_track_pending && !video.HasPresentationFailed();
	}

	[[nodiscard]] bool AudioReady() const {
		auto const& state = audio.Snapshot();
		return state.loaded && !state.opening;
	}

	[[nodiscard]] bool HasDraftRange() const {
		auto const& range = audio.Waveform().Snapshot().range;
		return range && range->first >= 0 && range->second > range->first;
	}

	void StepVideo(int direction) {
		auto const& state = video.Snapshot();
		auto const target = std::clamp(state.requested_frame + direction, 0, state.frame_count - 1);
		auto const range = aegisub::audio_playback_section::SteppedFrame(state.summary.timecodes, target, direction);
		video.Seek(target);
		if (AudioReady() && OPT_GET(aegisub::audio_playback_section::StepOption)->GetBool())
			audio.PlayRangeForVideo(range.begin, range.end);
	}

	void FastJumpVideo(int direction) {
		auto const& state = video.Snapshot();
		int const distance = direction > 0 ? state.frame_count - 1 - state.requested_frame : state.requested_frame;
		auto const step = std::clamp(OPT_GET("Video/Slider/Fast Jump Step")->GetInt(), std::int64_t{0}, static_cast<std::int64_t>(distance));
		int const target = aegisub::video_navigation_ops::ComputeRelativeFrameJump(state.requested_frame, direction * static_cast<int>(step));
		if (target != state.requested_frame)
			video.Seek(target);
	}

	void JumpKeyframe(bool forward) {
		auto const& state = video.Snapshot();
		int const target = forward
							   ? video_navigation_ops::ComputeNextKeyframe(state.summary.keyframes, state.requested_frame, state.frame_count - 1)
							   : video_navigation_ops::ComputePreviousKeyframe(state.summary.keyframes, state.requested_frame);
		if (target != state.requested_frame)
			video.Seek(target);
	}

	void JumpBoundary(bool forward) {
		auto const *line = document.ActiveLine();
		auto const& events = document.ReadOnlyFile()->Events;
		auto neighbor = events.iterator_to(*line);
		int neighbor_row = line->Row;
		std::optional<int> neighbor_time;
		if (forward) {
			if (++neighbor != events.end()) {
				neighbor_row = neighbor->Row;
				neighbor_time = neighbor->Start.GetMillisecond();
			}
		}
		else if (neighbor != events.begin()) {
			--neighbor;
			neighbor_row = neighbor->Row;
			neighbor_time = neighbor->End.GetMillisecond();
		}
		auto const& state = video.Snapshot();
		auto const& timecodes = state.summary.timecodes;
		int const start = timecodes.FrameAtTime(line->Start.GetMillisecond(), agi::vfr::START);
		int const end = timecodes.FrameAtTime(line->End.GetMillisecond(), agi::vfr::END);
		auto const target = forward
								? video_navigation_ops::PlanNextBoundaryJump(state.requested_frame, start, end, neighbor_time)
								: video_navigation_ops::PlanPreviousBoundaryJump(state.requested_frame, start, end, neighbor_time);
		if (target.kind == video_navigation_ops::JumpTargetKind::None)
			return;
		int const frame = target.kind == video_navigation_ops::JumpTargetKind::Frame
							  ? target.value
							  : timecodes.FrameAtTime(target.value, target.time_mode);
		if (target.change_active_line && document.ApplyVisualSelection({neighbor_row}, neighbor_row))
			editor.RefreshAfterVideoAlignment(true);
		video.Seek(frame);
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

	[[nodiscard]] bool CommandsBlocked() const {
		return editor.CommandsBlocked() || video.IsDialogOpen() || (about && about->IsOpen()) ||
			   (audio.GetChoiceDialog() && audio.GetChoiceDialog()->IsOpen()) ||
			   (video.GetChoiceDialog() && video.GetChoiceDialog()->IsOpen());
	}

	[[nodiscard]] bool RecentEnabled(RecentFamily const& family) const {
		if (CommandsBlocked())
			return false;
		switch (family.kind) {
			case RecentKind::Subtitle: return editor.QueryCommand(family.open_command).enabled;
			case RecentKind::Audio: return !audio.Snapshot().opening;
			case RecentKind::Video: return !video.Snapshot().opening;
			case RecentKind::Keyframes:
			case RecentKind::Timecodes: return !video.Snapshot().opening && !video.Snapshot().keypoint_pending;
		}
		throw std::logic_error("Unknown recent file family");
	}

	[[nodiscard]] std::optional<RecentTarget> ResolveRecent(std::string_view name) const {
		if (!config::mru || !name.starts_with("recent/"))
			return {};
		for (auto const& family : RecentFamilies) {
			if (!name.starts_with(family.prefix))
				continue;
			auto const suffix = name.substr(family.prefix.size());
			std::size_t index = 0;
			auto const [end, error] = std::from_chars(suffix.data(), suffix.data() + suffix.size(), index);
			auto const& paths = *config::mru->Get(family.list);
			if (error == std::errc{} && end == suffix.data() + suffix.size() && index < paths.size())
				return RecentTarget{&family, index, paths[index]};
			return {};
		}
		return {};
	}

	[[nodiscard]] static std::string RecentId(RecentFamily const& family, std::size_t index) {
		return std::string(family.prefix) + std::to_string(index);
	}

	[[nodiscard]] static std::wstring RecentFilename(agi::fs::path const& path) {
		auto const& name = path.native();
		return !name.empty() && name.front() == L'?' ? name : path.filename().wstring();
	}

	[[nodiscard]] static CommandDescriptor DescribeRecent(RecentFamily const& family, std::size_t index, agi::fs::path const& path) {
		auto label = Tr(family.label) + L" " + vl::WString(RecentFilename(path).c_str());
		return DescribeGacCommand(RecentId(family, index), ToUtf8(label), false, _(family.label));
	}

	void RefreshRecentMenu(RecentFamily const& family) {
		std::vector<WorkspaceRecentItem> items;
		if (config::mru) {
			auto const& paths = *config::mru->Get(family.list);
			items.reserve(paths.size());
			for (std::size_t index = 0; index < paths.size(); ++index) {
				auto const id = RecentId(family, index);
				auto const number = std::to_wstring(index + 1);
				items.push_back({.label = number + L" " + RecentFilename(paths[index]),
					.alt = index < 10 ? std::wstring(1, number.front()) : std::wstring{},
					.enabled = RecentEnabled(family),
					.execute = [this, id, target = RecentTarget{&family, index, paths[index]}] {
						// Menu rows name the file visible when this popup opened.
						if (ResolveRecent(id) == target)
							editor.ExecuteCommand(id);
					}});
			}
		}
		set_recent_items(family.list, items);
	}

	void RefreshMenus() {
		auto const toolbar_caption = OPT_GET("App/Show Toolbar")->GetBool() ? Tr("Hide Toolbar") : Tr("Show Toolbar");
		auto& toolbar_descriptor = commands.at("app/toggle/toolbar").descriptor;
		if (auto caption = ToUtf8(toolbar_caption); toolbar_descriptor.label != caption) {
			toolbar_descriptor.label = std::move(caption);
			menu_bindings.find("app/toggle/toolbar")->second->SetText(toolbar_caption);
			editor.InvalidateCommandCatalog();
		}
		bool const blocked = CommandsBlocked();
		for (auto const& [name, item] : menu_bindings) {
			auto state = editor.QueryCommand(name);
			if (!state.exists)
				state = QueryCommand(name);
			item->SetEnabled(!blocked && state.enabled);
			item->SetSelected(state.checked);
		}
		for (std::size_t i = 0; i < RecentFamilies.size(); ++i) {
			auto const& family = RecentFamilies[i];
			auto const enabled = RecentEnabled(family);
			recent_menus.at(family.list)->SetEnabled(enabled);
			if (set_recent_enabled)
				set_recent_enabled(family.list, enabled);
			auto& observed = observed_recent_paths[i];
			if (config::mru) {
				auto const& paths = *config::mru->Get(family.list);
				if (observed != paths) {
					observed = paths;
					editor.InvalidateCommandCatalog();
				}
			}
			else if (!observed.empty()) {
				observed.clear();
				editor.InvalidateCommandCatalog();
			}
		}
		aspect_menu->SetEnabled(!blocked && video.CanSetAspectRatio());
		if (secondary_sources_menu)
			secondary_sources_menu->SetEnabled(!blocked && secondary_subtitles.ready && secondary_subtitles.ready() && secondary_subtitles.sources);
		video.RefreshContextCommands();
		if (automation_refresh)
			automation_refresh();
	}

	void BindMenu(GuiToolstripButton *item, std::string const& name) {
		if (!item)
			return;
		menu_bindings.emplace(name, item);
		if (editor.GetCommandButton(name) != item)
			Listen(item->Clicked, [this, name](GuiGraphicsComposition *, GuiEventArgs&) { editor.ExecuteCommand(name); });
	}

	void BindItem(GuiToolstripButton *item, std::string name, std::function<void()> execute,
				  std::function<bool()> enabled, bool repeat = false, std::function<bool()> checked = {}, vl::WString const& caption = {}) {
		auto descriptor = DescribeGacCommand(name, ToUtf8(caption.Length() || !item ? caption : item->GetText()), repeat);
		BindMenu(item, name);
		commands.emplace(std::move(name), Command{.descriptor = std::move(descriptor), .execute = std::move(execute),
			.enabled = std::move(enabled), .checked = std::move(checked)});
	}

	public:
	Impl(GuiWindow& window, WorkspaceMenuView const& menu_view, SubtitleDocument& document, EditorWindow& editor,
		 AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
		 std::function<void(std::exception_ptr)> report_error,
		 std::function<void(bool, bool)> set_display, std::function<std::pair<bool, bool>()> display_state,
		 std::function<void()> toggle_detached, std::function<bool()> const& is_detached)
		: window(window), document(document), editor(editor), audio(audio), video(video), playback(playback), report_error(std::move(report_error)),
		  set_display(std::move(set_display)), display_state(std::move(display_state)), bar(menu_view.bar), recent_menus(menu_view.recent_menus),
		  set_recent_items(menu_view.set_recent_items), set_recent_enabled(menu_view.set_recent_enabled) {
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
		aspect_menu = menu_view.aspect_menu;
		secondary_sources_menu = menu_view.secondary_sources_menu;
		set_secondary_source_items = menu_view.set_secondary_source_items;
		if (secondary_sources_menu) {
			if (!set_secondary_source_items)
				throw std::invalid_argument("The secondary source menu requires its item projection");
			Listen(secondary_sources_menu->BeforeSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) {
				RefreshMenus();
				auto items = secondary_subtitles.sources ? secondary_subtitles.sources() : std::vector<WorkspaceRecentItem>{};
				for (auto& item : items) {
					item.execute = [this, action = std::move(item.execute)] {
						if (CommandsBlocked() || !secondary_subtitles.ready || !secondary_subtitles.ready())
							return;
						auto on_error = this->report_error;
						try {
							this->video.FinishVisualInteraction();
							action();
						}
						catch (...) {
							if (on_error)
								on_error(std::current_exception());
							else
								throw;
						}
					};
				}
				set_secondary_source_items(items);
			});
		}
		Listen(aspect_menu->BeforeSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshMenus(); });
		for (auto const& family : RecentFamilies)
			Listen(recent_menus.at(family.list)->BeforeSubMenuOpening, [this, family = &family](GuiGraphicsComposition *, GuiEventArgs&) {
				RefreshMenus();
				RefreshRecentMenu(*family);
			});
		for (auto const& [name, item] : menu_view.editor_items) {
			editor.SetCommandDisplayName(name, item->GetText());
			BindMenu(item, name);
		}

		editor.SetCommandChangedCallback([this] { this->video.RefreshVisualToolState(); RefreshMenus(); });
		BindItem(menu_view.media_items.at("app/about"), "app/about", [this] {
			if (!about || !about->IsOpen())
				about = std::make_unique<AboutDialog>();
			about->Show(this->window); }, [] { return true; });

		for (auto const *name : {"help/contents", "help/changelog", "help/video", "help/website", "help/bugs"})
			BindItem(menu_view.media_items.at(name), name, [this, name] { external_url_launcher(aegisub::help::GlobalUrl(name)); }, [] { return true; });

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
			BindItem(menu_view.media_items.at(mode.command), mode.command, [this, mode] { this->set_display(mode.video, mode.audio); RefreshState(); }, [] { return true; }, false, [this, mode] { return this->display_state() == std::pair{mode.video, mode.audio}; });
		}

		BindItem(menu_view.media_items.at("app/toggle/toolbar"), "app/toggle/toolbar", [] { OPT_SET("App/Show Toolbar")->SetBool(!OPT_GET("App/Show Toolbar")->GetBool()); }, [] { return true; });

		auto const can_control_window = [this] {
			auto *native = this->window.GetNativeWindow();
			return native && native->IsVisible() && native->GetSizeState() != INativeWindow::Minimized;
		};
		BindItem(nullptr, "app/minimize", [this] { this->window.ShowMinimized(); }, can_control_window, false, {}, Tr("Minimize"));
		BindItem(nullptr, "app/maximize", [this] {
			if (this->window.GetNativeWindow()->GetSizeState() == INativeWindow::Maximized)
				this->window.ShowRestored();
			else
				this->window.ShowMaximized();
		}, can_control_window, false, {}, Tr("Maximize"));
		BindItem(nullptr, "app/bring_to_front", [this] { this->window.GetNativeWindow()->SetActivate(); }, can_control_window, false, {}, Tr("Bring All to Front"));

		bool const can_detach = static_cast<bool>(toggle_detached);
		BindItem(menu_view.media_items.at("video/detach"), "video/detach", std::move(toggle_detached), [this, can_detach] { return can_detach && this->video.Snapshot().loaded; }, false, is_detached);

		BindItem(menu_view.media_items.at("audio/open"), "audio/open", [this] { this->audio.Open(); }, [] { return true; });
		BindItem(menu_view.media_items.at("subtitle/open/video"), "subtitle/open/video", [this] {
			auto const& state = this->video.Snapshot();
			auto const path = state.path;
			auto const generation = state.source_generation;
			auto const revision = state.open_revision;
			this->editor.OpenSubtitlesFromVideo(path, [this, weak = activation.GetLifetime(), path, generation, revision] {
				if (weak.expired())
					return false;
				auto const& current = this->video.Snapshot();
				return current.loaded && !current.opening && current.path == path && current.source_generation == generation && current.open_revision == revision;
			}); }, [this] {
			auto const& state = this->video.Snapshot();
			return state.loaded && !state.opening && state.summary.has_subtitles && this->editor.QueryCommand("subtitle/open").enabled; });
		BindItem(menu_view.media_items.at("audio/open/video"), "audio/open/video", [this] { this->audio.Open(this->video.Snapshot().path, config::GetStringOptionOrDefault("Audio/Provider", {})); }, [this] { auto const& state = this->video.Snapshot(); return state.loaded && state.summary.has_audio; });
		BindItem(menu_view.media_items.at("audio/open/blank"), "audio/open/blank", [this] { this->audio.Open("dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000", config::GetStringOptionOrDefault("Audio/Provider", {})); }, [] { return true; });
		BindItem(menu_view.media_items.at("audio/open/noise"), "audio/open/noise", [this] { this->audio.Open("dummy-audio:noise?sr=44100&bd=16&ch=1&ln=396900000", config::GetStringOptionOrDefault("Audio/Provider", {})); }, [] { return true; });
		BindItem(menu_view.media_items.at("audio/save/clip"), "audio/save/clip", [this] {
			std::int64_t start = std::numeric_limits<int>::max();
			std::int64_t end = 0;
			for (int row : this->document.SelectedRows()) {
				auto const range = this->document.TimingRange(row).value();
				start = std::min(start, range.first);
				end = std::max(end, range.second);
			}
			this->audio.SaveClip(start, end); }, [this] { return AudioReady() && !this->document.SelectedRows().empty() && this->audio.ClipExportSnapshot().status != AudioClipExportStatus::Running; });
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
		BindItem(menu_view.media_items.at("time/lead/both"), "time/lead/both", [this] {
			AdjustTiming(-OPT_GET("Audio/Lead/IN")->GetInt(), 0);
			AdjustTiming(0, OPT_GET("Audio/Lead/OUT")->GetInt()); }, can_time);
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
		auto const secondary_ready = [this] { return secondary_subtitles.ready && secondary_subtitles.ready(); };
		BindItem(menu_view.media_items.at("video/secondary_subtitles/open"), "video/secondary_subtitles/open", [this] { secondary_subtitles.open_external(); }, [this, secondary_ready] { return secondary_ready() && secondary_subtitles.open_external; });
		BindItem(menu_view.media_items.at("video/secondary_subtitles/open/from_video"), "video/secondary_subtitles/open/from_video", [this] { secondary_subtitles.open_from_video(); }, [this, secondary_ready] { return secondary_ready() && secondary_subtitles.open_from_video && secondary_subtitles.can_open_from_video && secondary_subtitles.can_open_from_video(); });
		BindItem(menu_view.media_items.at("video/secondary_subtitles/current"), "video/secondary_subtitles/current", [this] { secondary_subtitles.use_current_script(); }, [this, secondary_ready] { return secondary_ready() && secondary_subtitles.use_current_script; }, false, [this] { return secondary_subtitles.following_current_script && secondary_subtitles.following_current_script(); });
		BindItem(menu_view.media_items.at("video/secondary_subtitles/reload"), "video/secondary_subtitles/reload", [this] { secondary_subtitles.reload(); }, [this, secondary_ready] { return secondary_ready() && secondary_subtitles.reload && secondary_subtitles.has_external_source && secondary_subtitles.has_external_source(); });
		BindItem(menu_view.media_items.at("video/secondary_subtitles/cancel"), "video/secondary_subtitles/cancel", [this] { secondary_subtitles.cancel_load(); }, [this] { return secondary_subtitles.cancel_load && secondary_subtitles.loading && secondary_subtitles.loading(); });
		BindItem(menu_view.media_items.at("video/secondary_subtitles/toggle"), "video/secondary_subtitles/toggle", [this] { secondary_subtitles.toggle_visibility(); }, [this] { return secondary_subtitles.toggle_visibility && secondary_subtitles.visibility_enabled; }, false, [this] { return secondary_subtitles.visibility_enabled && secondary_subtitles.visibility_enabled(); });
		BindItem(menu_view.media_items.at("video/open/dummy"), "video/open/dummy", [this] { this->playback.Stop(PlaybackDiagnosticCause::UserCommand); this->video.ShowDummyVideo(this->window); }, [this] { return !this->video.Snapshot().opening; });
		BindItem(menu_view.media_items.at("video/details"), "video/details", [this] { this->video.ShowDetails(this->window); }, [this] { auto const& state = this->video.Snapshot(); return state.loaded && !state.opening; });
		BindItem(menu_view.media_items.at("video/close"), "video/close", [this] { this->video.Close(); }, [this] { auto const& state = this->video.Snapshot(); return state.loaded || state.opening; });
		BindItem(menu_view.media_items.at("video/jump"), "video/jump", [this] { this->playback.Stop(PlaybackDiagnosticCause::UserCommand); this->video.ShowJumpTo(this->window); }, [this] { return VideoReady() && this->video.Snapshot().summary.timecodes.IsLoaded(); });
		for (auto const& [name, mode] : {std::pair{"video/jump/start", agi::vfr::START}, {"video/jump/end", agi::vfr::END}})
			BindItem(menu_view.media_items.at(name), name, [this, mode] { this->video.JumpToLineBoundary(mode); }, [this] { return VideoReady(); });
		BindItem(menu_view.media_items.at("timecode/open"), "timecode/open", [this] { this->video.OpenTimecodes(); }, [this] { return RecentEnabled(RecentFamilies[4]); });
		BindItem(menu_view.media_items.at("timecode/save"), "timecode/save", [this] { this->video.SaveTimecodes(); }, [this] { return !this->video.Snapshot().opening && this->video.Snapshot().summary.timecodes.IsLoaded(); });
		BindItem(menu_view.media_items.at("timecode/close"), "timecode/close", [this] { this->video.CloseTimecodes(); }, [this] { return !this->video.Snapshot().opening && !this->video.Snapshot().timecodes_file.empty(); });
		BindItem(menu_view.media_items.at("video/keyframes/generate"), "video/keyframes/generate", [this] { this->playback.Stop(PlaybackDiagnosticCause::UserCommand); this->video.GenerateSceneChangeKeyframes(); }, [this] { return VideoReady() && this->video.Snapshot().scenechange_available; });
		BindItem(menu_view.media_items.at("keyframe/open"), "keyframe/open", [this] { this->video.OpenKeyframes(); }, [this] { return RecentEnabled(RecentFamilies[3]); });
		BindItem(menu_view.media_items.at("keyframe/save"), "keyframe/save", [this] { this->video.SaveKeyframes(); }, [this] { return !this->video.Snapshot().opening && !this->video.Snapshot().summary.keyframes.empty(); });
		BindItem(menu_view.media_items.at("keyframe/close"), "keyframe/close", [this] { this->video.CloseKeyframes(); }, [this] { return !this->video.Snapshot().opening && !this->video.Snapshot().keyframes_file.empty(); });
		for (std::size_t index = 0; index < VideoWindow::ContextCommandNames.size(); ++index) {
			std::string name = VideoWindow::ContextCommandNames[index];
			auto const menu_item = menu_view.media_items.find(name);
			BindItem(menu_item == menu_view.media_items.end() ? nullptr : menu_item->second, name, [this, name] { this->video.ExecuteContextCommand(name); }, [this, name] { return this->video.ContextCommandEnabled(name); }, false, {}, video.GetContextButton(index)->GetText());
		}
		video.SetContextCommandCallbacks([this](std::string const& name) { return this->editor.ExecuteCommand(name); },
										 [this](std::string_view name) { return QueryCommand(name).enabled; });
		BindItem(nullptr, "gacui/video/cancel-open", [this] { this->video.CancelOpen(); }, [this] { return this->video.Snapshot().opening; }, false, {}, Tr("Cancel Open"));
		BindItem(nullptr, "video/play", [this] {
			if (PlayingVideo()) this->playback.Stop(PlaybackDiagnosticCause::UserStop);
			else { this->set_display(true, this->display_state().second); this->playback.Play(); } }, [this] { return PlayingVideo() || (VideoReady() && !this->audio.Snapshot().opening); }, false, {}, Tr("Play or Stop"));
		BindItem(nullptr, "video/play/line", [this] {
			this->set_display(true, this->display_state().second); this->playback.PlayLine(); }, [this] { return VideoReady() && !this->audio.Snapshot().opening && this->video.GetButton(VideoAction::PlayLine)->GetEnabled(); }, false, {}, Tr("Play Applied Line"));
		BindItem(nullptr, "video/stop", [this] { this->playback.Stop(PlaybackDiagnosticCause::UserStop); }, [this] { return PlayingVideo(); }, false, {}, Tr("Stop"));
		BindItem(nullptr, "video/tool/geometry_linking", [this] { this->video.ToggleGeometryLinking(); RefreshState(); }, [this] { return this->video.CanToggleGeometryLinking(); }, false, [this] { return this->video.GeometryLinkingEnabled(); }, Tr("Geometry Linking"));
		BindItem(nullptr, "video/tool/motion_track", [this] { this->playback.Stop(PlaybackDiagnosticCause::UserCommand); this->video.ShowMotionTrack(); RefreshState(); }, [this] { return this->video.CanShowMotionTrack(); }, false, [this] { return this->video.GetVisualTool() == VideoVisualTool::MotionTrack; }, Tr("Motion Track"));
		for (auto const& [name, tool] : {std::pair{"video/tool/cross", VideoVisualTool::Cross}, {"video/tool/drag", VideoVisualTool::Drag}, {"video/tool/clip", VideoVisualTool::RectClip}, {"video/tool/rotate/z", VideoVisualTool::RotateZ}, {"video/tool/rotate/xy", VideoVisualTool::RotateXY}, {"video/tool/scale", VideoVisualTool::Scale}, {"video/tool/shear", VideoVisualTool::Shear}, {"video/tool/vector_clip", VideoVisualTool::VectorClip}, {"video/tool/measure", VideoVisualTool::Measure}})
			BindItem(nullptr, name, [this, tool] { this->video.SetVisualTool(tool); RefreshState(); }, [this] { return this->video.CanSetVisualTool(); }, false, [this, tool] { return this->video.GetVisualTool() == tool; }, tool == VideoVisualTool::Cross ? Tr("Standard") : tool == VideoVisualTool::Drag     ? Tr("Drag")
																																																							: tool == VideoVisualTool::RectClip   ? Tr("Clip")
																																																							: tool == VideoVisualTool::RotateZ    ? Tr("Rotate Z")
																																																							: tool == VideoVisualTool::RotateXY   ? Tr("Rotate XY")
																																																							: tool == VideoVisualTool::Shear      ? Tr("Shear")
																																																							: tool == VideoVisualTool::VectorClip ? Tr("Vector Clip")
																																																							: tool == VideoVisualTool::Measure    ? Tr("Measure")
																																																																  : Tr("Scale"));
		std::array<char const *, 9> const vector_commands{"drag", "line", "bicubic", "convert", "insert", "remove", "freehand", "freehand_smooth", "move"};
		auto const vector_captions = std::array{
			Tr("Vector clip: Drag"), Tr("Vector clip: Line"), Tr("Vector clip: Bicubic"),
			Tr("Vector clip: Convert"), Tr("Vector clip: Insert"), Tr("Vector clip: Remove"),
			Tr("Vector clip: Freehand"), Tr("Vector clip: Freehand smooth"), Tr("Vector clip: Move")};
		for (std::size_t i = 0; i < vector_commands.size(); ++i) {
			auto const mode = static_cast<visual_vector_clip::Mode>(i);
			BindItem(nullptr, std::string("video/tool/vector_clip/") + vector_commands[i], [this, mode] { this->video.SetVisualVectorClipMode(mode); RefreshState(); }, [this, mode] { return VideoReady() && this->video.CanSetVisualVectorClipMode(mode); }, false, [this, mode] { return this->video.GetVisualTool() == VideoVisualTool::VectorClip && this->video.GetVisualVectorClipMode() == mode; }, vector_captions[i]);
		}
		for (auto const& [name, mode] : {std::pair{"video/tool/measure/segment", MeasureMode::Segment}, {"video/tool/measure/perspective", MeasureMode::PerspectiveQuad}})
			BindItem(nullptr, name, [this, mode] { this->video.SetMeasureMode(mode); RefreshState(); }, [this, mode] { return VideoReady() && this->video.CanSetMeasureMode(mode); }, false, [this, mode] { return this->video.GetVisualTool() == VideoVisualTool::Measure && this->video.GetMeasureMode() == mode; }, mode == MeasureMode::Segment ? Tr("Measure: Segment") : Tr("Measure: Perspective Quad"));
		std::array<char const *, 8> const measure_commands{
			"guide/clear", "perspective/use_current", "perspective/fit_text", "perspective/best_fit",
			"perspective/fax_frz_only", "perspective/apply", "perspective/clear_target", "guide/delete"};
		auto const measure_captions = std::array{
			Tr("Clear all guides"), Tr("Use Current Subtitle Quad"), Tr("Fit Text"), Tr("Best Fit (No Reduction)"),
			Tr("Fax + Frz Only"), Tr("Measure: Apply Perspective Quad"), Tr("Clear Target"), Tr("Measure: Delete Guide")};
		for (std::size_t i = 0; i < measure_commands.size(); ++i) {
			auto const action = static_cast<MeasureAction>(i);
			BindItem(nullptr, std::string("video/tool/measure/") + measure_commands[i], [this, action] { this->video.ExecuteMeasureAction(action); RefreshState(); }, [this, action] { return VideoReady() && this->video.CanMeasureAction(action); }, false, [this, action] { return this->video.MeasureActionChecked(action); }, measure_captions[i]);
		}
		for (bool large : {false, true}) {
			auto const bind_nudge = [this, large](char const *direction, Vector2D delta, vl::WString const& caption) {
				auto name = std::string("video/tool/nudge/") + direction + (large ? "/large" : "");
				BindItem(nullptr, name, [this, delta, large] { this->video.NudgeVisualTool(delta, large); }, [this] { return VideoReady() && this->video.CanNudgeVisualTool(); }, true, {}, caption);
			};
			bind_nudge("left", {-1, 0}, large ? Tr("Nudge left (large)") : Tr("Nudge left"));
			bind_nudge("right", {1, 0}, large ? Tr("Nudge right (large)") : Tr("Nudge right"));
			bind_nudge("up", {0, -1}, large ? Tr("Nudge up (large)") : Tr("Nudge up"));
			bind_nudge("down", {0, 1}, large ? Tr("Nudge down (large)") : Tr("Nudge down"));
		}
		for (auto axis : {visual_tool_scale_policy::Axis::X, visual_tool_scale_policy::Axis::Y})
			BindItem(nullptr, axis == visual_tool_scale_policy::Axis::X ? "video/tool/scale/normalize/x" : "video/tool/scale/normalize/y", [this, axis] { this->video.NormalizeVisualScale(axis); }, [this, axis] { return VideoReady() && this->video.CanNormalizeVisualScale(axis); }, false, {}, axis == visual_tool_scale_policy::Axis::X ? Tr("Normalize X scale to 100%") : Tr("Normalize Y scale to 100%"));
		for (auto axis : {visual_shear::Axis::X, visual_shear::Axis::Y})
			BindItem(nullptr, axis == visual_shear::Axis::X ? "video/tool/shear/reset/x" : "video/tool/shear/reset/y", [this, axis] { this->video.ResetVisualShear(axis); }, [this, axis] { return VideoReady() && this->video.CanResetVisualShear(axis); }, false, {}, axis == visual_shear::Axis::X ? Tr("Shear: Reset X") : Tr("Shear: Reset Y"));
		BindItem(nullptr, "video/focus_seek", [this] { this->video.ToggleSeekFocus(this->window); }, [this] { return this->video.CanToggleSeekFocus(); }, false, {}, Tr("Toggle video slider focus"));
		BindItem(nullptr, "video/frame/prev", [this] { StepVideo(-1); }, [this] { return VideoReady() && !PlayingVideo() && this->video.Snapshot().requested_frame > 0; }, true, {}, Tr("Previous Frame"));
		BindItem(nullptr, "video/frame/next", [this] { StepVideo(1); }, [this] { auto const& state = this->video.Snapshot(); return VideoReady() && !PlayingVideo() && state.requested_frame + 1 < state.frame_count; }, true, {}, Tr("Next Frame"));
		for (auto const& [name, forward] : {std::pair{"video/frame/prev/keyframe", false}, {"video/frame/next/keyframe", true}})
			BindItem(nullptr, name, [this, forward] { JumpKeyframe(forward); }, [this] { return VideoReady(); }, true, {}, forward ? Tr("Next Keyframe") : Tr("Previous Keyframe"));
		for (auto const& [name, forward] : {std::pair{"video/frame/prev/boundary", false}, {"video/frame/next/boundary", true}})
			BindItem(nullptr, name, [this, forward] { JumpBoundary(forward); }, [this] { return VideoReady() && this->editor.CanAlignToVideoInput(); }, true, {}, forward ? Tr("Next Boundary") : Tr("Previous Boundary"));
		for (auto const& [name, direction] : {std::pair{"video/frame/prev/large", -1}, {"video/frame/next/large", 1}})
			BindItem(menu_view.media_items.at(name), name, [this, direction] { FastJumpVideo(direction); }, [this] { return VideoReady(); }, true);
		for (auto const& [name, direction] : {std::pair{"video/zoom/in", 1}, {"video/zoom/out", -1}})
			BindItem(nullptr, name, [this, direction] { this->video.SetZoom(std::max(kVideoZoomStep, this->video.GetZoom() + direction * kVideoZoomStep)); }, [this, is_detached] { return VideoReady() && (!is_detached || !is_detached()); }, false, {}, direction > 0 ? Tr("Zoom In") : Tr("Zoom Out"));
		for (auto const& [name, zoom] : {std::pair{"video/zoom/50", .5}, {"video/zoom/100", 1.}, {"video/zoom/200", 2.}}) {
			BindItem(menu_view.media_items.at(name), name, [this, zoom] { this->playback.Stop(PlaybackDiagnosticCause::UserCommand); this->video.SetZoom(zoom); }, [this, is_detached] { return VideoReady() && (!is_detached || !is_detached()); }, false, [this, zoom] { return this->video.GetZoom() == zoom; });
		}
		for (auto [name, mode] : {std::pair{"video/ar/default", VideoAspectMode::Default}, {"video/ar/full", VideoAspectMode::Fullscreen}, {"video/ar/wide", VideoAspectMode::Widescreen}, {"video/ar/cinematic", VideoAspectMode::Cinematic}}) {
			BindItem(menu_view.media_items.at(name), name, [this, mode] {
                this->playback.Stop(PlaybackDiagnosticCause::UserCommand);
                if (!this->video.SetAspectRatio(mode)) throw std::runtime_error(_("Video aspect ratio exceeds the current viewport limits")); }, [this] { return this->video.CanSetAspectRatio(); }, false, [this, mode] { return this->video.GetAspectMode() == mode; });
		}
		BindItem(menu_view.media_items.at("video/ar/custom"), "video/ar/custom", [this] { this->playback.Stop(PlaybackDiagnosticCause::UserCommand); this->video.ShowAspectRatio(this->window); }, [this] { return this->video.CanSetAspectRatio(); }, false, [this] { return this->video.GetAspectMode() == VideoAspectMode::Custom; });
		BindItem(nullptr, "video/opt/autoscroll", [] { OPT_SET("Video/Subtitle Sync")->SetBool(!OPT_GET("Video/Subtitle Sync")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Video/Subtitle Sync")->GetBool(); }, Tr("Toggle autoscroll of video"));
		BindItem(nullptr, "video/subtitles_provider/cycle", [this] {
			auto const next = provider_catalog::NextProviderName(SubtitlesProviderFactory::GetClasses(), OPT_GET("Subtitle/Provider")->GetString());
			if (!next)
				return;
			OPT_SET("Subtitle/Provider")->SetString(*next);
			auto const message = FormatTr("Subtitles provider set to {}", *next);
			this->editor.SetLastCommand(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(message.data()), static_cast<vl::vint>(message.size())))); }, [] { return true; }, false, {}, Tr("Cycle active subtitles provider"));
		BindItem(menu_view.media_items.at("video/opt/scale_with_dpi"), "video/opt/scale_with_dpi", [] { OPT_SET("Video/Scale with DPI")->SetBool(!OPT_GET("Video/Scale with DPI")->GetBool()); }, [] { return true; }, false, [] { return OPT_GET("Video/Scale with DPI")->GetBool(); });

		BindItem(menu_view.media_items.at("video/show_overscan"), "video/show_overscan", [] { OPT_SET("Video/Overscan Mask")->SetBool(!OPT_GET("Video/Overscan Mask")->GetBool()); }, [this] { return VideoReady(); }, false, [] { return OPT_GET("Video/Overscan Mask")->GetBool(); });

		Listen(video.GetButton(VideoAction::Stop)->EnabledChanged,
			   [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshState(); });
		for (auto const *option : {"App/Show Toolbar", "Audio/Auto/Commit", "Audio/Next Line on Commit", "Audio/Auto/Scroll", "Audio/Link", "Audio/Medusa Timing Hotkeys", "Audio/Spectrum", "Video/Subtitle Sync", "Video/Scale with DPI", "Video/Overscan Mask", "Video/Secondary Subtitles/Enabled"})
			option_connections.emplace_back(OPT_SUB(option, &Impl::RefreshState, this));
		RefreshState();
	}

	~Impl() {
		activation.Deactivate();
		about.reset();
		video.SetContextCommandCallbacks({}, {});
		video.GetContextMenu()->Hide();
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
		if (set_secondary_source_items)
			set_secondary_source_items({});
		if (set_recent_items) {
			for (auto const& [type, menu] : recent_menus)
				set_recent_items(type, {});
		}

		for (auto const& detach : disconnect)
			detach();
		bar->SetEnabled(false);
	}

	void RefreshState() { editor.RefreshCommandPresentation(); }

	[[nodiscard]] EditorCommandState QueryCommand(std::string_view name) const {
		if (auto target = ResolveRecent(name))
			return {.exists = true, .enabled = RecentEnabled(*target->family)};
		auto const found = commands.find(CanonicalName(name));
		if (found == commands.end())
			return {};
		auto const& command = found->second;
		return {.exists = true, .enabled = !CommandsBlocked() && command.enabled(), .checked = command.checked && command.checked()};
	}
	void SetAutomationRefresh(std::function<void()> refresh) { automation_refresh = std::move(refresh); }
	void SetSecondarySubtitleCommands(SecondarySubtitleCommands callbacks) {
		secondary_subtitles = std::move(callbacks);
		RefreshState();
	}
	void SetExternalUrlLauncher(std::function<void(std::string const&)> launcher) {
		external_url_launcher = launcher ? std::move(launcher) : LaunchExternalUrl;
	}

	bool Execute(std::string const& name, bool repeat) {
		auto const target = ResolveRecent(name);
		auto const canonical = CanonicalName(name);
		auto const found = commands.find(canonical);
		if (!target && found == commands.end())
			return false;
		if ((repeat && (target || !found->second.descriptor.repeat)) || !QueryCommand(name).enabled)
			return true;
		auto on_error = report_error;
		try {
			if (canonical != "video/tool/geometry_linking" && !canonical.starts_with("video/tool/nudge/") && !canonical.starts_with("video/tool/scale/normalize/") && !canonical.starts_with("video/tool/shear/reset/") && !canonical.starts_with("video/tool/vector_clip/") && !canonical.starts_with("video/tool/measure/"))
				video.FinishVisualInteraction();
			if (!QueryCommand(name).enabled)
				return true;
			if (target) {
				if (ResolveRecent(name) != target)
					return true;
				editor.SetLastCommand(Tr(target->family->label));
				auto const& path = target->path;
				switch (target->family->kind) {
					case RecentKind::Subtitle: editor.OpenPath(path); break;
					case RecentKind::Audio: audio.Open(path, config::GetStringOptionOrDefault("Audio/Provider", {})); break;
					case RecentKind::Video: video.Open(path, config::GetStringOptionOrDefault("Video/Provider", {})); break;
					case RecentKind::Keyframes: video.LoadKeyframes(path); break;
					case RecentKind::Timecodes: video.LoadTimecodes(path); break;
				}
			}
			else {
				editor.SetLastCommand(ToGac(found->second.descriptor.label));
				found->second.execute();
			}
		}
		catch (...) {
			if (on_error)
				on_error(std::current_exception());
		}
		return true;
	}

	[[nodiscard]] std::optional<CommandDescriptor> DescribeCommand(std::string_view name) const {
		if (auto target = ResolveRecent(name))
			return DescribeRecent(*target->family, target->index, target->path);
		if (auto found = commands.find(CanonicalName(name)); found != commands.end())
			return found->second.descriptor;
		return {};
	}

	[[nodiscard]] CommandCatalog GetCommandCatalog() const {
		CommandCatalog catalog;
		for (auto const& [name, command] : commands)
			catalog.emplace(name, command.descriptor);
		for (auto const& [alias, canonical] : AspectAliases)
			catalog.emplace(alias, commands.find(canonical)->second.descriptor);
		if (config::mru)
			for (auto const& family : RecentFamilies) {
				auto const& paths = *config::mru->Get(family.list);
				for (std::size_t index = 0; index < paths.size(); ++index) {
					auto descriptor = DescribeRecent(family, index, paths[index]);
					auto id = descriptor.id;
					catalog.emplace(std::move(id), std::move(descriptor));
				}
			}
		return catalog;
	}

	[[nodiscard]] std::string KeyboardContext() const {
		auto *focused = window.GetGraphicsHost()->GetFocusedComposition();
		if (focused == audio.Waveform().GetComposition())
			return "Audio";
		if (focused == video.GetDisplayComposition())
			return video.VisualToolKeyboardContext();
		return {};
	}

	[[nodiscard]] GuiToolstripButton *GetMenuButton(bool audio) const { return audio ? audio_menu : video_menu; }
	[[nodiscard]] GuiToolstripButton *GetViewMenuButton() const { return view_menu; }
	[[nodiscard]] AboutDialog *GetAboutDialog() const { return about.get(); }
	[[nodiscard]] GuiToolstripButton *GetHelpMenuButton() const { return help_menu; }
	[[nodiscard]] GuiToolstripButton *GetMenuItem(std::string const& name) const {
		auto const found = menu_bindings.find(CanonicalName(name));
		return found == menu_bindings.end() ? nullptr : found->second;
	}
	[[nodiscard]] GuiToolstripButton *GetRecentMenuButton(std::string const& type) const { return recent_menus.at(type); }
	[[nodiscard]] GuiToolstripButton *GetAspectMenuButton() const { return aspect_menu; }
};

WorkspaceMediaCommands::WorkspaceMediaCommands(GuiWindow& window, WorkspaceMenuView const& menu_view,
											   SubtitleDocument& document, EditorWindow& editor, AudioWindow& audio, VideoWindow& video, PlaybackController& playback,
											   std::function<void(std::exception_ptr)> report_error,
											   std::function<void(bool, bool)> set_display,
											   std::function<std::pair<bool, bool>()> display_state,
											   std::function<void()> toggle_detached, std::function<bool()> const& is_detached)
	: impl(std::make_unique<Impl>(window, menu_view, document, editor, audio, video, playback, std::move(report_error), std::move(set_display), std::move(display_state), std::move(toggle_detached), is_detached)) {}
WorkspaceMediaCommands::~WorkspaceMediaCommands() = default;
void WorkspaceMediaCommands::RefreshState() { impl->RefreshState(); }
EditorCommandState WorkspaceMediaCommands::QueryCommand(std::string_view name) const { return impl->QueryCommand(name); }

void WorkspaceMediaCommands::SetAutomationRefresh(std::function<void()> refresh) { impl->SetAutomationRefresh(std::move(refresh)); }
void WorkspaceMediaCommands::SetSecondarySubtitleCommands(SecondarySubtitleCommands callbacks) { impl->SetSecondarySubtitleCommands(std::move(callbacks)); }
void WorkspaceMediaCommands::SetExternalUrlLauncher(std::function<void(std::string const&)> launcher) { impl->SetExternalUrlLauncher(std::move(launcher)); }
bool WorkspaceMediaCommands::Execute(std::string const& name, bool repeat) { return impl->Execute(name, repeat); }
std::string WorkspaceMediaCommands::KeyboardContext() const { return impl->KeyboardContext(); }
CommandCatalog WorkspaceMediaCommands::GetCommandCatalog() const { return impl->GetCommandCatalog(); }
std::optional<CommandDescriptor> WorkspaceMediaCommands::DescribeCommand(std::string_view name) const { return impl->DescribeCommand(name); }
AboutDialog *WorkspaceMediaCommands::GetAboutDialog() const { return impl->GetAboutDialog(); }
GuiToolstripButton *WorkspaceMediaCommands::GetHelpMenuButton() const { return impl->GetHelpMenuButton(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuButton(bool audio) const { return impl->GetMenuButton(audio); }
GuiToolstripButton *WorkspaceMediaCommands::GetViewMenuButton() const { return impl->GetViewMenuButton(); }
GuiToolstripButton *WorkspaceMediaCommands::GetMenuItem(std::string const& name) const { return impl->GetMenuItem(name); }
GuiToolstripButton *WorkspaceMediaCommands::GetRecentMenuButton(bool timecodes) const { return impl->GetRecentMenuButton(timecodes ? "Timecodes" : "Keyframes"); }
GuiToolstripButton *WorkspaceMediaCommands::GetRecentMenuButton(std::string const& type) const { return impl->GetRecentMenuButton(type); }
GuiToolstripButton *WorkspaceMediaCommands::GetRecentMenuButton(char const *type) const { return impl->GetRecentMenuButton(type); }
GuiToolstripButton *WorkspaceMediaCommands::GetAspectMenuButton() const { return impl->GetAspectMenuButton(); }
}
