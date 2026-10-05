#include "video_window.h"
#include "single_choice_dialog.h"

#include "composited_video_surface.h"
#include "options.h"
#include <libaegisub/ass/time.h>
#include "tooltip_label.h"
#include "native_bitmaps.h"
#include "libresrc/bitmap.h"
#include "resize_repaint.h"
#include "video_color_pick.h"
#include "video_provider_manager.h"

#include "source_frame.h"
#include "video_frame.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <utility>
#include <charconv>
#include <format>
#include <cmath>
#include <stdexcept>

namespace aegisub::gacui {
namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::optional<double> ParseZoom(vl::WString const& input) {
	auto text = vl::wtoa(input);
	std::string_view number(text.Buffer(), static_cast<std::size_t>(text.Length()));
	if (!number.empty() && number.back() == '%')
		number.remove_suffix(1);
	while (!number.empty() && (number.front() == ' ' || number.front() == '\t'))
		number.remove_prefix(1);
	while (!number.empty() && (number.back() == ' ' || number.back() == '\t'))
		number.remove_suffix(1);
	if (!number.empty() && number.front() == '+')
		number.remove_prefix(1);
	double percent = 0.0;
	auto result = std::from_chars(number.data(), number.data() + number.size(), percent);
	if (result.ec != std::errc{} || result.ptr != number.data() + number.size() || !std::isfinite(percent) || percent == 0.0)
		return {};
	return std::max(.125, percent / 100.0);
}

// The picker's viewport is measured in device pixels while GacUI reports pointer
// positions in 96-dpi units, so the rectangle is compared in the pointer's space.
// Outside the image yields nothing: a click on the letterbox leaves the pick
// waiting rather than sampling a colour the user never pointed at.
std::optional<std::pair<double, double>> MapDisplayPoint(GuiGraphicsComposition& display, CompositedVideoSurfaceSnapshot const& surface, vl::vint pointer_x, vl::vint pointer_y, double target_width, double target_height) {
	auto const area = display.GetCachedClientArea();
	auto const logical_width = static_cast<double>(std::max<vl::vint>(1, area.Width()));
	auto const logical_height = static_cast<double>(std::max<vl::vint>(1, area.Height()));
	if (surface.width <= 0 || surface.height <= 0 || surface.viewport.width <= 0 || surface.viewport.height <= 0 || target_width <= 0.0 || target_height <= 0.0)
		return {};
	auto const scale_x = logical_width / surface.width;
	auto const scale_y = logical_height / surface.height;
	auto const left = static_cast<double>(surface.viewport.x) * scale_x;
	auto const top = static_cast<double>(surface.viewport.y) * scale_y;
	auto const width = static_cast<double>(surface.viewport.width) * scale_x;
	auto const height = static_cast<double>(surface.viewport.height) * scale_y;
	auto const x = static_cast<double>(pointer_x);
	auto const y = static_cast<double>(pointer_y);
	if (x < left || y < top || x > left + width || y > top + height)
		return {};
	return std::pair{((x - left) * target_width) / width, ((y - top) * target_height) / height};
}

}

class VideoWindow::DpiListener final : public INativeWindowListener {
	INativeWindow *native = nullptr;
	VideoWindow& video;

	public:
	DpiListener(GuiWindow& window, VideoWindow& video) : native(window.GetNativeWindow()), video(video) {
		if (!native || !native->InstallListener(this))
			throw std::runtime_error("Could not observe video host DPI changes");
	}
	~DpiListener() override {
		if (native)
			native->UninstallListener(this);
	}
	void DpiChanged(bool preparing) override {
		if (!preparing)
			video.RefreshZoom();
	}
	void Destroyed() override { native = nullptr; }
};

VideoWindow::VideoWindow(GuiWindow& window, std::shared_ptr<agi::FileDialogService> files,
						 std::function<void(std::exception_ptr)> report_error, GuiControl *container,
						 VideoSessionSourceFactory source_factory, bool compact_layout, VideoPanelView panel)
	: window(&window), container(container ? *container : window), manages_title(!container), compact_layout(compact_layout), panel(panel), files(std::move(files)), report_error(std::move(report_error)) {
	if (panel.display) {
		buttons = panel.buttons;
		tracks = panel.tracks;
		track_items = panel.track_items;
		status = panel.status;
		activity = panel.activity;
		transport_status = panel.transport_status;
		seek = panel.seek;
		display = panel.display->GetBoundsComposition();
		panel.display->SetFocusableComposition(display);
		auto const images = std::array{AEGISUB_NATIVE_BITMAP(button_play), AEGISUB_NATIVE_BITMAP(button_playline), AEGISUB_NATIVE_BITMAP(button_pause), AEGISUB_NATIVE_BITMAP(toggle_video_autoscroll), AEGISUB_NATIVE_BITMAP(toggle_video_secondary_subtitles)};
		for (std::size_t i = 0; i < images.size(); ++i)
			SetBitmapImage(*panel.images[i], images[i], 16);
		for (auto *control : std::array<GuiControl *, 10>{panel.play, panel.play_line, panel.stop, panel.autoscroll, panel.secondary_subtitles, panel.seek, panel.frame_number, panel.frame_time, panel.relative_time, panel.zoom})
			InstallTooltip(control, control->GetTooltipControl());
		panel.zoom->SetSelectedIndex(std::clamp<std::int64_t>(OPT_GET("Video/Default Zoom")->GetInt(), 0, 23));
		zoom_value = (panel.zoom->GetSelectedIndex() + 1) * .125;
		panel.zoom_editor->SetText(panel.zoom->GetText());
		InstallTooltip(panel.zoom_editor, panel.zoom_editor->GetTooltipControl());
	}
	else {
		struct ButtonSpec {
			VideoAction action;
			wchar_t const *text;
			int x;
			int width;
			bool transport = false;
		};
		for (auto const& spec : std::array{
				 ButtonSpec{.action = VideoAction::Open, .text = L"Open video...", .x = 12, .width = 120},
				 ButtonSpec{.action = VideoAction::Previous, .text = L"Previous", .x = 370, .width = 90},
				 ButtonSpec{.action = VideoAction::Next, .text = L"Next", .x = 468, .width = 80},
				 ButtonSpec{.action = VideoAction::Close, .text = L"Close video", .x = 556, .width = 100},
				 ButtonSpec{.action = VideoAction::CancelOpen, .text = L"Cancel open", .x = 664, .width = 110},
				 ButtonSpec{.action = VideoAction::ChooseTrack, .text = L"Use track", .x = 664, .width = 110},
				 ButtonSpec{.action = VideoAction::Play, .text = L"Play", .x = 12, .width = 80, .transport = true},
				 ButtonSpec{.action = VideoAction::PlayLine, .text = L"Play applied line", .x = 100, .width = 145, .transport = true},
				 ButtonSpec{.action = VideoAction::Stop, .text = L"Stop", .x = 253, .width = 80, .transport = true}}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(spec.text);
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, spec.action == VideoAction::ChooseTrack ? 52 : 12), Size(spec.width, 32)));
			if (spec.transport) {
				button->GetBoundsComposition()->SetAlignmentToParent(Margin(spec.x, -1, -1, 76));
				button->GetBoundsComposition()->SetPreferredMinSize(Size(spec.width, 32));
				button->SetVisible(false);
				button->SetEnabled(false);
			}
			this->container.AddChild(button);
			buttons.at(static_cast<std::size_t>(spec.action)) = button;
		}
		// Provider overrides belong to the standalone diagnostic preview. The
		// workspace follows the shared preference, like wx's normal video box.
		if (!compact_layout) {
			auto *provider_items = new GuiTextList(theme::ThemeName::TextList);
			providers = new GuiComboBoxListControl(theme::ThemeName::ComboBox, provider_items);
			providers->GetBoundsComposition()->SetExpectedBounds(Rect(Point(140, 12), Size(222, 32)));
			this->container.AddChild(providers);
			provider_items->GetItems().Add(vl::Ptr(new list::TextItem(L"Auto provider")));
			provider_names.emplace_back();
			for (auto const& provider : VideoProviderFactory::GetCatalog().providers) {
				if (provider.hidden)
					continue;
				auto label = aegisub::provider_catalog::DisplayName(provider);
				if (!provider.available)
					label += " (unavailable)";
				provider_items->GetItems().Add(vl::Ptr(new list::TextItem(ToGac(label))));
				provider_names.push_back(provider.name);
			}
			providers->SetSelectedIndex(0);
		}
		track_items = new GuiTextList(theme::ThemeName::TextList);
		tracks = new GuiComboBoxListControl(theme::ThemeName::ComboBox, track_items);
		tracks->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 52), Size(644, 32)));
		this->container.AddChild(tracks);
		activity = new GuiLabel(theme::ThemeName::Label);
		activity->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 58, 12, -1));
		this->container.AddChild(activity);
		status = new GuiLabel(theme::ThemeName::Label);
		status->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 12));
		this->container.AddChild(status);
		seek = new GuiScroll(theme::ThemeName::HTracker);
		seek->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 40));
		seek->GetBoundsComposition()->SetPreferredMinSize(Size(0, 24));
		seek->SetPageSize(0);
		seek->SetSmallMove(1);
		this->container.AddChild(seek);
		transport_status = new GuiLabel(theme::ThemeName::Label);
		transport_status->GetBoundsComposition()->SetAlignmentToParent(Margin(350, -1, 12, 82));
		transport_status->SetVisible(false);
		this->container.AddChild(transport_status);
		auto *pane = new GuiCustomControl(theme::ThemeName::CustomControl);
		display = pane->GetBoundsComposition();
		display->SetAlignmentToParent(Margin(12, 92, 12, 116));
		pane->SetFocusableComposition(display);
		this->container.AddChild(pane);
	}
	surface = std::make_unique<CompositedVideoSurface>(window, *display, this->report_error);
	session = std::make_unique<VideoSession>(VideoSessionCallbacks{
												 .on_state_changed = [this](auto const& state) {
			auto opened = opening && !state.opening && state.last_open.opened;
			opening = state.opening;
			Refresh(state);
			if (opened && on_opened) on_opened(); },
												 .on_frame_ready = [this](VideoRenderPacket packet, double) {
			// Packet ownership lasts through the synchronous GL upload. Only this
			// UI-thread consumer touches graphics; the parent still owns presentation.
			auto const previous_size = surface->GetSourceDisplaySize();
			surface->Present(packet.source_frame, packet.frame_number,
				packet.has_subtitle_overlay ? &packet.subtitle_overlay : nullptr);
			++accepted_frames;
			video_error.clear();
			if (previous_size != surface->GetSourceDisplaySize()) RefreshViewportSize(); },
												 .on_error = [this](std::string const& message) {
			video_error = message;
			Refresh(session->Snapshot()); },
												 .on_choice = [this](auto const& request, auto reply) { RequestChoice(request, std::move(reply)); },
											 },
											 std::move(source_factory));
	repaint = std::make_unique<ResizeRepaint>(window, this->report_error);
	dpi_listener = std::make_unique<DpiListener>(window, *this);
	color_zoom = std::make_unique<VideoColorZoom>(this->report_error);
	if (panel.display) {
		Listen(display->CachedBoundsChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshDetachedZoom(); });
		if (panel.image_scroll)
			Listen(panel.image_scroll->TypedControlTemplateObject(true)->GetContainerComposition()->CachedBoundsChanged,
				   [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshCanvasSize(); });
		RefreshAutoscroll();
		autoscroll_connection = OPT_SUB("Video/Subtitle Sync", &VideoWindow::RefreshAutoscroll, this);
		Listen(panel.autoscroll->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			RunAction([] { OPT_SET("Video/Subtitle Sync")->SetBool(!OPT_GET("Video/Subtitle Sync")->GetBool()); });
		});
		RefreshZoom();
		scale_connection = OPT_SUB("Video/Scale with DPI", &VideoWindow::RefreshZoom, this);
		Listen(panel.zoom->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshPresetZoom(); });
		Listen(panel.zoom->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshPresetZoom(); });
		Listen(panel.zoom->AfterSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			this->window->GetGraphicsHost()->SetFocus(this->panel.zoom->GetFocusableComposition());
		});
		Listen(panel.zoom_editor->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.code != VKEY::KEY_RETURN || args.ctrl || args.alt || args.shift || args.osSuper)
				return;
			args.handled = true;
			RunAction([this] { CommitZoomInput(); });
		});
		Listen(panel.frame_up->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { RunAction([this] { JumpToInputFrame(1); }); });
		Listen(panel.frame_down->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { RunAction([this] { JumpToInputFrame(-1); }); });
		Listen(panel.frame_number->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper || !Snapshot().loaded || Snapshot().opening)
				return;
			if (args.code != VKEY::KEY_RETURN && args.code != VKEY::KEY_UP && args.code != VKEY::KEY_DOWN)
				return;
			args.handled = true;
			RunAction([this, code = args.code] { JumpToInputFrame(code == VKEY::KEY_UP ? 1 : code == VKEY::KEY_DOWN ? -1
																													: 0); });
		});
		Listen(panel.frame_number->GetBoundsComposition()->GetEventReceiver()->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			this->panel.frame_number->SetText(vl::itow(std::max(0, Snapshot().displayed_frame)));
		});
	}

	Listen(display->GetEventReceiver()->mouseDown, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		if (args.button == NativeMouseButton::Right) {
			// A context menu has no meaning behind a waiting pick, and the usual way
			// out of a mode is the button that would otherwise open one.
			if (color_pick) {
				FinishColorPick({});
				args.handled = true;
			}
			return;
		}
		if (args.button != NativeMouseButton::Left)
			return;
		this->window->GetGraphicsHost()->SetFocus(display);
		// The pick reads the pressed point, not the released one: a press that
		// lands on a pixel answers with that pixel even if the finger drifts.
		if (color_pick)
			RunAction([this, x = args.x, y = args.y] { SampleColorPick(x, y); });
		args.handled = true;
	});
	Listen(display->GetEventReceiver()->mouseMove, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		// The magnifier is only ever the pick's companion: outside the armed mode the
		// pointer belongs to the transport controls and nothing is drawn.
		if (!color_pick)
			return;
		RunAction([this, x = args.x, y = args.y] { ShowColorZoom(x, y); });
	});
	Listen(display->GetEventReceiver()->mouseLeave, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (color_pick)
			color_zoom->Hide();
	});
	Listen(display->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.code != VKEY::KEY_ESCAPE || args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		if (!color_pick)
			return;
		// Arming took the focus precisely so this key has somewhere to be answered.
		args.handled = true;
		FinishColorPick({});
	});
	auto listen_button = [this](VideoAction action, auto callback) {
		Listen(GetButton(action)->Clicked, [this, callback](GuiGraphicsComposition *, GuiEventArgs&) { RunAction(callback); });
	};
	listen_button(VideoAction::Open, [this] { Open(); });
	listen_button(VideoAction::Previous, [this] { Seek(Snapshot().requested_frame - 1); });
	listen_button(VideoAction::Next, [this] { Seek(Snapshot().requested_frame + 1); });
	listen_button(VideoAction::Close, [this] { Close(); });
	listen_button(VideoAction::CancelOpen, [this] { CancelOpen(); });
	listen_button(VideoAction::Play, [this] { if (on_play) on_play(); });
	listen_button(VideoAction::PlayLine, [this] { if (on_play_line) on_play_line(); });
	listen_button(VideoAction::Stop, [this] { if (on_stop) on_stop(); });
	listen_button(VideoAction::ChooseTrack, [this] {
		if (!choice_reply || tracks->GetSelectedIndex() < 0)
			return;
		auto reply = std::move(choice_reply);
		auto selected = static_cast<int>(tracks->GetSelectedIndex());
		DismissChoice();
		reply(selected);
	});
	Listen(seek->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_seek)
			RunAction([this] { Seek(static_cast<int>(seek->GetPosition())); });
	});
	Listen(seek->GetBoundsComposition()->GetEventReceiver()->mouseDown, [this](GuiGraphicsComposition *sender, GuiMouseEventArgs& args) {
		if (args.handled || args.button != NativeMouseButton::Left || !seek->GetVisuallyEnabled())
			return;
		// Tracker skins own thumb dragging; a track click instead seeks directly.
		for (auto *control = args.eventSource ? args.eventSource->GetRelatedControl() : nullptr;
			 control && control != seek; control = control->GetParent()) {
			if (dynamic_cast<GuiButton *>(control))
				return;
		}
		auto width = sender->GetCachedBounds().Width();
		auto maximum = seek->GetTotalSize() - seek->GetPageSize();
		if (width <= 1 || maximum <= 0)
			return;
		auto x = std::clamp<vl::vint>(args.x, 0, width - 1);
		auto position = (x * maximum + (width - 1) / 2) / (width - 1);
		args.handled = true;
		RunAction([this, position] { seek->SetPosition(position); });
	});
	DismissChoice();
	Refresh(session->Snapshot());
}

VideoWindow::~VideoWindow() {
	dpi_listener.reset();
	DismissChoice();
	for (auto const& detach : disconnect)
		detach();
	session->Shutdown();
}

void VideoWindow::RebindWindow(GuiWindow& owner) {
	if (window == &owner)
		return;
	DismissChoice();
	auto next_repaint = std::make_unique<ResizeRepaint>(owner, report_error);
	auto next_dpi_listener = std::make_unique<DpiListener>(owner, *this);
	surface->RebindWindow(owner);
	repaint = std::move(next_repaint);
	dpi_listener = std::move(next_dpi_listener);
	window = &owner;
	RefreshZoom();
}

void VideoWindow::RunAction(std::function<void()> const& action) {
	try {
		action();
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

void VideoWindow::DismissChoice() {
	auto reply = std::move(choice_reply);
	choice_dialog.reset();
	if (reply)
		reply(std::nullopt);
	tracks->SetVisible(false);
	GetButton(VideoAction::ChooseTrack)->SetVisible(false);
	activity->SetVisible(!panel.display);
}

void VideoWindow::RequestChoice(agi::SingleChoiceInteractionRequest const& request,
								std::function<void(std::optional<int>)> reply) {
	DismissChoice();
	if (request.choices.empty()) {
		reply(std::nullopt);
		return;
	}
	choice_reply = std::move(reply);
	choice_dialog = std::make_unique<SingleChoiceDialog>(request, [this](std::optional<int> selected) {
		auto finish = std::move(choice_reply);
		choice_dialog.reset();
		if (finish)
			finish(selected);
	});
	choice_dialog->Show(*window);
}

void VideoWindow::Refresh(VideoSessionSnapshot const& state) {
	// A pick belongs to the video it was armed against, so a replaced source ends
	// it rather than sampling a frame nobody pointed at.
	if (color_pick && state.source_generation != color_pick_generation)
		FinishColorPick({});
	// A waiting pick follows the frame on screen: keyboard stepping steps the
	// magnifier even while the pointer stays parked.
	RefreshColorZoomFrame();
	if (!state.opening)
		DismissChoice();
	GetButton(VideoAction::Previous)->SetEnabled(state.loaded && state.requested_frame > 0);
	GetButton(VideoAction::Next)->SetEnabled(state.loaded && state.requested_frame + 1 < state.frame_count);
	GetButton(VideoAction::Close)->SetEnabled(state.loaded || state.opening);
	GetButton(VideoAction::CancelOpen)->SetEnabled(state.opening);
	RefreshTransport();
	seek->SetEnabled(state.loaded && state.frame_count > 1);
	updating_seek = true;
	auto reset = agi::make_scope_exit([&] { updating_seek = false; });
	seek->SetTotalSize(std::max(1, state.frame_count - 1));
	seek->SetBigMove(std::max(1, state.frame_count / 20));
	seek->SetPosition(std::max(0, state.requested_frame));
	if (state.loaded) {
		if (manages_title)
			window->SetText(L"AegisubGac Video Preview | " + vl::WString(state.path.filename().c_str()));
		auto text = L"Frame " + vl::itow(state.displayed_frame + 1) + L" / " + vl::itow(state.frame_count) + L" | " + vl::itow(state.width) + L" x " + vl::itow(state.height);
		if (!compact_layout)
			text += L" | " + ToGac(state.selected_provider) + L" / " + ToGac(state.decoder_name);
		if (state.requested_frame != state.displayed_frame)
			text += L" | Seeking " + vl::itow(state.requested_frame + 1);
		status->SetText(text);
	}
	else {
		if (manages_title)
			window->SetText(L"AegisubGac Video Preview");
		status->SetText(compact_layout ? L"No video" : L"Composited OpenGL | Select a preferred provider, then open a video");
	}
	std::string message;
	if (state.opening) {
		message = "Opening " + agi::fs::PathToString(state.opening_path.filename());
		if (state.progress.fraction)
			message += " (" + std::to_string(static_cast<int>(*state.progress.fraction * 100)) + "%)";
		if (!state.progress.message.empty())
			message += " | " + state.progress.message;
	}
	else if (state.subtitles_pending)
		message = "Preparing subtitle preview and fonts...";
	else if (!state.subtitles_error.empty())
		message = state.subtitles_error;
	else if (!video_error.empty())
		message = video_error;
	else if (!state.last_open.error.empty())
		message = state.last_open.error;
	else if (state.last_open.status == media_open::OpenStatus::Cancelled)
		message = "Open cancelled; previous video retained";
	else if (!state.last_open.warning.empty())
		message = state.last_open.warning;
	else if (state.loaded)
		message = compact_layout ? "" : "Loaded " + agi::fs::PathToString(state.path.filename()) + " | " + state.selected_provider;
	else
		message = compact_layout ? "" : "Provider selection uses the shared preference/fallback policy. Seeking is asynchronous.";
	activity->SetText(ToGac(message));
	if (panel.display)
		activity->SetVisible(!message.empty() && !choice_reply);
	if (compact_layout && !panel.display) {
		activity->SetVisible(!message.empty());
		display->SetAlignmentToParent(Margin(8, choice_reply ? 42 : message.empty() ? 8
																					: 38,
											 8, 114));
	}
	RefreshTimeFields();
	if (on_state_changed)
		on_state_changed();
}

void VideoWindow::Open() {
	agi::OpenFileDialogRequest request;
	request.title = "Open video";
	request.option_name = "Path/Last/Video";
	request.wildcard = "Video files|*.mkv;*.mp4;*.avi;*.mov;*.webm;*.m2ts;*.ts;*.y4m|All files|*.*";
	auto path = files->RequestOpenFile(request);
	if (path.empty())
		return;
	// A second source replaces the image a waiting pick was aimed at.
	CancelColorPick();
	if (before_source_change)
		before_source_change();
	video_error.clear();
	DismissChoice();
	auto preferred_provider = OPT_GET("Video/Provider")->GetString();
	if (providers) {
		auto index = providers->GetSelectedIndex();
		preferred_provider = index < 0 ? std::string{} : provider_names.at(static_cast<std::size_t>(index));
	}
	session->Open(std::move(path), std::move(preferred_provider));
}

void VideoWindow::Close() {
	// A pick waits for a frame that is about to stop existing.
	CancelColorPick();
	if (before_source_change)
		before_source_change();
	DismissChoice();
	video_error.clear();
	session->Close();
	surface->Clear();
	RefreshViewportSize();
}

void VideoWindow::CancelOpen() {
	DismissChoice();
	session->CancelOpen();
}

void VideoWindow::Seek(int frame) {
	video_error.clear();
	if (on_seek)
		on_seek(frame);
	else
		session->Seek(frame);
}

void VideoWindow::SeekForPlayback(int frame) {
	video_error.clear();
	session->Seek(frame);
}

void VideoWindow::RequestPlaybackFrame(int frame) { session->RequestPlaybackFrame(frame); }
void VideoWindow::CancelPlaybackFrames() { session->CancelPlaybackFrames(); }

VideoSessionSnapshot const& VideoWindow::Snapshot() const { return session->Snapshot(); }

void VideoWindow::SeekTime(int milliseconds) {
	if (Snapshot().loaded)
		Seek(Snapshot().summary.timecodes.FrameAtTime(milliseconds, agi::vfr::START));
}

void VideoWindow::SetSubtitles(AssFile const *file) {
	if (before_source_change)
		before_source_change();
	session->SetSubtitles(file);
}

bool VideoWindow::BeginColorPick(VideoColorPickCallback on_result) {
	auto const& state = Snapshot();
	auto const surface = DebugSurfaceSnapshot();
	// A pick needs more than a loaded video: the frame the user can see has to be
	// the frame that gets read, and the letterbox it was drawn in has to be known.
	if (!on_result || !state.loaded || state.opening || state.displayed_frame < 0 || !session->FrameGeometry() ||
		surface.frame_number != state.displayed_frame)
		return false;
	// Replacing a waiting pick ends the old one as cancelled, so its owner can hand
	// back whatever focus and cursor the armed mode took.
	FinishColorPick({});
	color_pick = std::move(on_result);
	color_pick_generation = state.source_generation;
	display->SetAssociatedCursor(GetCurrentController()->ResourceService()->GetSystemCursor(INativeCursor::Cross));
	// The escape hatch belongs to the pane, so the pane keeps the keyboard.
	this->window->GetGraphicsHost()->SetFocus(display);
	// Read the magnifier's cache now rather than under the first mouse move, so the
	// grid is on screen as soon as the pointer reaches the video.
	RefreshColorZoomFrame();
	return true;
}

void VideoWindow::CancelColorPick() {
	FinishColorPick({});
}

void VideoWindow::FinishColorPick(VideoColorPickResult const& result) {
	if (!color_pick)
		return;
	auto callback = std::move(color_pick);
	display->SetAssociatedCursor(nullptr);
	color_zoom->Hide();
	color_zoom_target.reset();
	color_zoom_frame.reset();
	color_zoom_frame_number = -1;
	color_zoom_read_attempt = -1;
	callback(result);
}

void VideoWindow::RefreshColorZoomFrame() {
	if (!color_pick)
		return;
	auto const& state = Snapshot();
	if (!state.loaded || state.displayed_frame < 0)
		return;
	// A playing video is not worth a synchronous readback per presented frame: the
	// grid stays on the frame it holds and the badge says it is frozen.
	if (playback_active) {
		if (color_zoom_target)
			color_zoom->ShowAt(*color_zoom_target, true);
		return;
	}
	if (state.displayed_frame == color_zoom_frame_number || color_zoom_read_attempt == state.displayed_frame)
		return;
	color_zoom_read_attempt = state.displayed_frame;
	std::shared_ptr<VideoFrame> frame;
	try {
		frame = session->RawFrame(state.displayed_frame);
	}
	// A frame that cannot be read back leaves the pick armed and answering clicks,
	// where the failure is worth reporting; a magnifier that cannot be drawn is not.
	catch (agi::Exception const&) {
	}
	catch (std::exception const&) {
	}
	if (!frame || frame->data.empty()) {
		color_zoom->Hide();
		return;
	}
	color_zoom_frame = std::move(frame);
	color_zoom_frame_number = state.displayed_frame;
	color_zoom->SetFrame(color_zoom_frame);
	if (color_zoom_target)
		color_zoom->ShowAt(*color_zoom_target, false);
}

void VideoWindow::ShowColorZoom(vl::vint x, vl::vint y) {
	auto const& state = Snapshot();
	auto const geometry = session->FrameGeometry();
	auto const point = MapDisplayPoint(*display, DebugSurfaceSnapshot(), x, y, state.width, state.height);
	if (!geometry || !point) {
		color_zoom->Hide();
		return;
	}
	auto const storage = color_pick::MapDisplayPointToStorage(*geometry, point->first, point->second);
	if (storage.first < 0 || storage.second < 0) {
		color_zoom->Hide();
		return;
	}
	if (!color_zoom_frame) {
		RefreshColorZoomFrame();
		if (!color_zoom_frame)
			return;
	}
	auto const pixel_x = std::clamp(storage.first, 0, static_cast<int>(color_zoom_frame->width) - 1);
	auto const pixel_y = std::clamp(storage.second, 0, static_cast<int>(color_zoom_frame->height) - 1);
	auto *native = window->GetNativeWindow();
	if (!native)
		return;
	// The magnifier floats in screen space beside the pointer, in the same device
	// pixels the native window is placed with.
	auto const client = display->GetGlobalBounds().LeftTop();
	auto const device = native->Convert(Point(client.x + x, client.y + y));
	auto const origin = native->GetClientBoundsInScreen().LeftTop();
	color_zoom_target = VideoColorZoomTarget{
		.x = pixel_x,
		.y = pixel_y,
		.screen_x = static_cast<int>(origin.x.value + device.x.value),
		.screen_y = static_cast<int>(origin.y.value + device.y.value),
	};
	color_zoom->ShowAt(*color_zoom_target, playback_active);
}

void VideoWindow::SampleColorPick(vl::vint x, vl::vint y) {
	auto const& state = Snapshot();
	auto const geometry = session->FrameGeometry();
	auto const point = MapDisplayPoint(*display, DebugSurfaceSnapshot(), x, y, state.width, state.height);
	if (!geometry || !point) {
		FinishColorPick({.message = "Could not sample a colour at the clicked point."});
		return;
	}
	// The clicked point names the provider's displayed image; a raw frame still
	// carries any clean-aperture margin around it.
	auto const storage = color_pick::MapDisplayPointToStorage(*geometry, point->first, point->second);
	if (storage.first < 0 || storage.second < 0) {
		FinishColorPick({.message = "Could not sample a colour at the clicked point."});
		return;
	}
	std::shared_ptr<VideoFrame> frame;
	try {
		frame = session->RawFrame(state.displayed_frame);
	}
	// agi::Exception deliberately does not derive from std::exception; uncaught, an
	// ordinary decode failure would reach the application handler as a crash.
	catch (agi::Exception const& error) {
		FinishColorPick({.message = "Could not read the video frame for color picking: " + error.GetMessage()});
		return;
	}
	catch (std::exception const& error) {
		FinishColorPick({.message = "Could not read the video frame for color picking: " + std::string(error.what())});
		return;
	}
	if (!frame || frame->data.empty()) {
		FinishColorPick({.message = "Could not read the video frame for color picking."});
		return;
	}
	auto const pixel_x = std::clamp(storage.first, 0, static_cast<int>(frame->width) - 1);
	auto const pixel_y = std::clamp(storage.second, 0, static_cast<int>(frame->height) - 1);
	auto const picked = color_pick::PickColor(*frame, pixel_x, pixel_y, {});
	if (!picked.pixels) {
		FinishColorPick({.message = "Could not sample a colour at the clicked point."});
		return;
	}
	VideoColorPickResult result;
	result.sample = VideoColorSample{
		.color = agi::Color{picked.color.r, picked.color.g, picked.color.b, 0},
		.frame = state.displayed_frame,
		.x = pixel_x,
		.y = pixel_y,
		.pixels = picked.pixels,
		.region_width = picked.bbox_w,
		.region_height = picked.bbox_h,
		.confidence = picked.confidence,
		.edge_snapped = picked.edge_snapped,
		.fallback = picked.fallback,
		.capped = picked.capped,
	};
	FinishColorPick(result);
}

void VideoWindow::RefreshAutoscroll() {
	panel.autoscroll->SetSelected(OPT_GET("Video/Subtitle Sync")->GetBool());
}

void VideoWindow::RefreshZoom() {
	RunAction([this] {
		surface->SetZoom(zoom_value, OPT_GET("Video/Scale with DPI")->GetBool());
		RefreshViewportSize();
	});
}

void VideoWindow::RefreshPresetZoom() {
	if (updating_zoom)
		return;
	if (auto value = ParseZoom(panel.zoom->GetText()))
		SetZoom(*value);
}

void VideoWindow::CommitZoomInput() {
	if (auto value = ParseZoom(panel.zoom_editor->GetText()))
		SetZoom(*value);
}

bool VideoWindow::SetZoom(double zoom) {
	if (!Snapshot().loaded || Snapshot().opening || !std::isfinite(zoom) || zoom <= 0.0 ||
		!surface->TrySetZoom(zoom, OPT_GET("Video/Scale with DPI")->GetBool()))
		return false;
	zoom_value = zoom;
	RefreshZoomText();
	RefreshViewportSize();
	if (on_state_changed)
		on_state_changed();
	return true;
}

double VideoWindow::GetHostScale() const {
	auto native = window->GetNativeWindow();
	return native ? static_cast<double>(native->Convert(Size(9600, 9600)).y.value) / 9600.0 : 1.0;
}

Size VideoWindow::GetRequestedViewportSize() const {
	auto const [width, height] = surface->GetSourceDisplaySize();
	if (width <= 0.0 || height <= 0.0)
		return {};
	auto const host_scale = GetHostScale();
	auto const scale = OPT_GET("Video/Scale with DPI")->GetBool() ? host_scale : 1.0;
	return Size(static_cast<vl::vint>(std::ceil(std::max(1.0, std::round(width * zoom_value * scale)) / host_scale)),
				static_cast<vl::vint>(std::ceil(std::max(1.0, std::round(height * zoom_value * scale)) / host_scale)));
}

void VideoWindow::RefreshZoomText() {
	if (panel.zoom) {
		updating_zoom = true;
		auto reset = agi::make_scope_exit([this] { updating_zoom = false; });
		auto const preset = zoom_value / .125;
		panel.zoom->SetSelectedIndex(zoom_value <= 3.0 && preset == std::floor(preset) ? static_cast<vl::vint>(preset) - 1 : -1);
		auto text = ToGac(std::format("{:.6g}%", zoom_value * 100.0));
		panel.zoom->SetText(text);
		panel.zoom_editor->SetText(text);
	}
}

void VideoWindow::RefreshViewportSize() {
	RefreshCanvasSize();
	if (on_viewport_size_changed)
		on_viewport_size_changed();
	RefreshDetachedZoom();
}

void VideoWindow::RefreshCanvasSize() {
	if (!panel.image_scroll)
		return;
	if (detached_viewport) {
		display->SetPreferredMinSize(Size());
		return;
	}
	auto size = GetRequestedViewportSize();
	if (size.x > 0 && size.y > 0) {
		++size.x;
		++size.y;
	}
	auto const view = panel.image_scroll->GetViewSize();
	display->SetPreferredMinSize(Size(std::max(size.x, view.x), std::max(size.y, view.y)));
}

void VideoWindow::RefreshDetachedZoom() {
	if (!detached_viewport)
		return;
	auto const [width, height] = surface->GetSourceDisplaySize();
	auto native = window->GetNativeWindow();
	if (width <= 0.0 || height <= 0.0 || !native)
		return;
	auto const bounds = display->GetGlobalBounds();
	auto const top_left = native->Convert(bounds.LeftTop());
	auto const bottom_right = native->Convert(bounds.RightBottom());
	auto const physical_width = bottom_right.x.value - top_left.x.value;
	auto const physical_height = bottom_right.y.value - top_left.y.value;
	if (physical_width <= 0 || physical_height <= 0)
		return;
	auto const aspect = width / height;
	auto const viewport_height = std::min(physical_height, static_cast<vl::vint>(std::max(1.0, std::round(physical_width / aspect))));
	auto const dpi = OPT_GET("Video/Scale with DPI")->GetBool() ? GetHostScale() : 1.0;
	zoom_value = viewport_height / (height * dpi);
	RefreshZoomText();
}

void VideoWindow::SetDetachedViewport(bool detached) {
	if (detached_viewport == detached)
		return;
	if (detached)
		docked_zoom = zoom_value;
	else
		zoom_value = docked_zoom;
	detached_viewport = detached;
	if (panel.image_scroll) {
		panel.image_scroll->SetExtendToFullWidth(detached);
		panel.image_scroll->SetExtendToFullHeight(detached);
	}
	surface->SetFitViewport(detached);
	RefreshZoomText();
	RefreshZoom();
}

void VideoWindow::SetViewportSizeChangedCallback(std::function<void()> callback) {
	on_viewport_size_changed = std::move(callback);
}

void VideoWindow::JumpToInputFrame(int step) {
	auto const& state = Snapshot();
	if (!state.loaded || state.opening)
		return;
	auto text = vl::wtoa(panel.frame_number->GetText());
	int frame = 0;
	auto result = std::from_chars(text.Buffer(), text.Buffer() + text.Length(), frame);
	if (result.ec != std::errc{} || result.ptr != text.Buffer() + text.Length())
		frame = std::max(0, state.displayed_frame);
	frame = std::clamp(frame, 0, state.frame_count - 1);
	if (step > 0 && frame + 1 < state.frame_count)
		++frame;
	if (step < 0 && frame > 0)
		--frame;
	panel.frame_number->SetText(vl::itow(frame));
	if (on_stop)
		on_stop();
	Seek(frame);
}

void VideoWindow::SetActiveLineRangeCallback(std::function<std::optional<std::pair<int, int>>()> callback) {
	active_line_range = std::move(callback);
	RefreshTimeFields();
}

void VideoWindow::RefreshTimeFields() {
	if (!panel.display)
		return;
	auto const& state = Snapshot();
	panel.frame_number->SetEnabled(state.loaded && !state.opening);
	panel.frame_up->SetEnabled(state.loaded && !state.opening);
	panel.frame_down->SetEnabled(state.loaded && !state.opening);
	panel.zoom->SetEnabled(state.loaded && !state.opening);
	panel.frame_time->SetEnabled(state.loaded);
	panel.relative_time->SetEnabled(state.loaded);
	bool focused = false;
	for (auto *composition = window->GetGraphicsHost()->GetFocusedComposition(); composition; composition = composition->GetParent())
		if (composition == panel.frame_number->GetBoundsComposition())
			focused = true;
	if (!focused || panel.frame_number->GetText() == vl::itow(std::max(0, last_displayed_frame)))
		panel.frame_number->SetText(vl::itow(std::max(0, state.displayed_frame)));
	last_displayed_frame = state.displayed_frame;
	if (!state.loaded || state.displayed_frame < 0) {
		panel.frame_time->SetText(L"");
		panel.relative_time->SetText(L"");
		return;
	}
	auto time = state.summary.timecodes.TimeAtFrame(state.displayed_frame, agi::vfr::EXACT);
	panel.frame_time->SetText(ToGac(agi::Time(time).GetAssFormatted(true)));
	if (auto range = active_line_range ? active_line_range() : std::nullopt)
		panel.relative_time->SetText(ToGac(std::format("{:+}ms; {:+}ms; {}ms", time - range->first, time - range->second, range->second - range->first)));
	else
		panel.relative_time->SetText(L"");
}

void VideoWindow::SetOpenedCallback(std::function<void()> callback) { on_opened = std::move(callback); }
void VideoWindow::SetStateChangedCallback(std::function<void()> callback) { on_state_changed = std::move(callback); }
void VideoWindow::SetSeekCallback(std::function<void(int)> callback) { on_seek = std::move(callback); }
void VideoWindow::SetBeforeSourceChangeCallback(std::function<void()> callback) { before_source_change = std::move(callback); }

void VideoWindow::SetTransportCallbacks(std::function<void()> play, std::function<void()> play_line,
										std::function<void()> stop) {
	on_play = std::move(play);
	on_play_line = std::move(play_line);
	on_stop = std::move(stop);
	RefreshTransport();
}

void VideoWindow::SetPlaybackStatus(std::string const& text, bool active, bool has_range) {
	transport_status->SetText(ToGac(text));
	playback_active = active;
	playback_has_range = has_range;
	RefreshTransport();
}

void VideoWindow::RefreshTransport() {
	auto const& state = Snapshot();
	GetButton(VideoAction::Play)->SetVisible(static_cast<bool>(on_play));
	GetButton(VideoAction::PlayLine)->SetVisible(static_cast<bool>(on_play_line));
	GetButton(VideoAction::Stop)->SetVisible(static_cast<bool>(on_stop));
	GetButton(VideoAction::Play)->SetEnabled(on_play && state.loaded && !state.opening);
	GetButton(VideoAction::PlayLine)->SetEnabled(on_play_line && state.loaded && !state.opening && playback_has_range);
	GetButton(VideoAction::Stop)->SetEnabled(on_stop && playback_active);
	transport_status->SetVisible(!panel.display && (on_play || on_play_line || on_stop));
}

bool VideoWindow::IsCurrentFrameDrawn() const {
	auto const& state = Snapshot();
	auto drawn = surface->DebugSnapshot();
	return !state.frame_pending && state.displayed_frame >= 0 && drawn.visible &&
		   drawn.frame_number == state.displayed_frame && drawn.drawn_frame_number == state.displayed_frame &&
		   drawn.upload_revision == drawn.drawn_revision;
}

bool VideoWindow::HasPresentationFailed() const { return surface->DebugSnapshot().failed; }

CompositedVideoSurfaceSnapshot VideoWindow::DebugSurfaceSnapshot() const { return surface->DebugSnapshot(); }

std::vector<unsigned char> VideoWindow::CaptureRgba() { return surface->CaptureRgba(); }

GuiWindow *VideoWindow::DebugColorZoomWindow() const { return color_zoom ? color_zoom->GetWindow() : nullptr; }

std::string VideoWindow::DebugColorZoomBadge() const { return color_zoom ? color_zoom->DebugBadgeText() : std::string{}; }

std::vector<agi::Color> VideoWindow::DebugColorZoomGrid() const { return color_zoom ? color_zoom->DebugGrid() : std::vector<agi::Color>{}; }
}
