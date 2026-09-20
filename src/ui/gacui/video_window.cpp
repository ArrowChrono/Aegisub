#include "video_window.h"

#include "composited_video_surface.h"
#include "resize_repaint.h"
#include "video_provider_manager.h"

#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <utility>

namespace aegisub::gacui {
namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

}

VideoWindow::VideoWindow(GuiWindow& window, std::shared_ptr<agi::FileDialogService> files,
						 std::function<void(std::exception_ptr)> report_error, GuiControl *container)
	: window(window), container(container ? *container : window), manages_title(!container), files(std::move(files)), report_error(std::move(report_error)) {
	struct ButtonSpec {
		VideoAction action;
		wchar_t const *text;
		int x;
		int width;
	};
	for (auto const& spec : std::array{
			 ButtonSpec{.action = VideoAction::Open, .text = L"Open video...", .x = 12, .width = 120},
			 ButtonSpec{.action = VideoAction::Previous, .text = L"Previous", .x = 370, .width = 90},
			 ButtonSpec{.action = VideoAction::Next, .text = L"Next", .x = 468, .width = 80},
			 ButtonSpec{.action = VideoAction::Close, .text = L"Close video", .x = 556, .width = 100},
			 ButtonSpec{.action = VideoAction::CancelOpen, .text = L"Cancel open", .x = 664, .width = 110},
			 ButtonSpec{.action = VideoAction::ChooseTrack, .text = L"Use track", .x = 664, .width = 110}}) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(spec.text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, spec.action == VideoAction::ChooseTrack ? 52 : 12), Size(spec.width, 32)));
		this->container.AddChild(button);
		buttons.at(static_cast<std::size_t>(spec.action)) = button;
	}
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
	auto *pane = new GuiBoundsComposition;
	pane->SetAlignmentToParent(Margin(12, 92, 12, 76));
	this->container.GetContainerComposition()->AddChild(pane);
	surface = std::make_unique<CompositedVideoSurface>(window, *pane, this->report_error);
	session = std::make_unique<VideoSession>(VideoSessionCallbacks{
		.on_state_changed = [this](auto const& state) {
			auto opened = opening && !state.opening && state.last_open.opened;
			opening = state.opening;
			Refresh(state);
			if (opened && on_opened) on_opened(); },
		.on_frame_ready = [this](VideoRenderPacket packet, double) {
			// Packet ownership lasts through the synchronous GL upload. Only this
			// UI-thread consumer touches graphics; the parent still owns presentation.
			surface->Present(packet.source_frame, packet.frame_number,
				packet.has_subtitle_overlay ? &packet.subtitle_overlay : nullptr);
			++accepted_frames;
			video_error.clear(); },
		.on_error = [this](std::string const& message) {
			video_error = message;
			Refresh(session->Snapshot()); },
		.on_choice = [this](auto const& request, auto reply) { RequestChoice(request, std::move(reply)); },
	});
	repaint = std::make_unique<ResizeRepaint>(window, this->report_error);
	auto listen_button = [this](VideoAction action, auto callback) {
		Listen(GetButton(action)->Clicked, [this, callback](GuiGraphicsComposition *, GuiEventArgs&) { RunAction(callback); });
	};
	listen_button(VideoAction::Open, [this] { Open(); });
	listen_button(VideoAction::Previous, [this] { Seek(Snapshot().requested_frame - 1); });
	listen_button(VideoAction::Next, [this] { Seek(Snapshot().requested_frame + 1); });
	listen_button(VideoAction::Close, [this] { Close(); });
	listen_button(VideoAction::CancelOpen, [this] { CancelOpen(); });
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
	DismissChoice();
	Refresh(session->Snapshot());
}

VideoWindow::~VideoWindow() {
	for (auto const& detach : disconnect)
		detach();
	session->Shutdown();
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
	choice_reply = {};
	tracks->SetVisible(false);
	GetButton(VideoAction::ChooseTrack)->SetVisible(false);
	activity->SetVisible(true);
}

void VideoWindow::RequestChoice(agi::SingleChoiceInteractionRequest const& request,
								std::function<void(std::optional<int>)> reply) {
	choice_reply = std::move(reply);
	track_items->GetItems().Clear();
	for (auto const& item : request.choices)
		track_items->GetItems().Add(vl::Ptr(new list::TextItem(ToGac(item))));
	tracks->SetSelectedIndex(request.choices.empty() ? -1 : std::clamp(request.default_choice, 0, static_cast<int>(request.choices.size()) - 1));
	tracks->SetVisible(true);
	GetButton(VideoAction::ChooseTrack)->SetVisible(true);
	activity->SetVisible(false);
}

void VideoWindow::Refresh(VideoSessionSnapshot const& state) {
	if (!state.opening)
		DismissChoice();
	GetButton(VideoAction::Previous)->SetEnabled(state.loaded && state.requested_frame > 0);
	GetButton(VideoAction::Next)->SetEnabled(state.loaded && state.requested_frame + 1 < state.frame_count);
	GetButton(VideoAction::Close)->SetEnabled(state.loaded || state.opening);
	GetButton(VideoAction::CancelOpen)->SetEnabled(state.opening);
	seek->SetEnabled(state.loaded && state.frame_count > 1);
	updating_seek = true;
	auto reset = agi::make_scope_exit([&] { updating_seek = false; });
	seek->SetTotalSize(std::max(1, state.frame_count - 1));
	seek->SetBigMove(std::max(1, state.frame_count / 20));
	seek->SetPosition(std::max(0, state.requested_frame));
	if (state.loaded) {
		if (manages_title)
			window.SetText(L"AegisubGac Video Preview | " + vl::WString(state.path.filename().c_str()));
		status->SetText(L"Frame " + vl::itow(state.displayed_frame + 1) + L" / " + vl::itow(state.frame_count) + L" | " + vl::itow(state.width) + L" x " + vl::itow(state.height) + L" | " + ToGac(state.selected_provider) + L" / " + ToGac(state.decoder_name) + (state.requested_frame == state.displayed_frame ? L"" : L" | Seeking " + vl::itow(state.requested_frame + 1)));
	}
	else {
		if (manages_title)
			window.SetText(L"AegisubGac Video Preview");
		status->SetText(L"Composited OpenGL | Select a preferred provider, then open a video");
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
	else
		message = "Provider selection uses the shared preference/fallback policy. Seeking is asynchronous.";
	activity->SetText(ToGac(message));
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
	video_error.clear();
	DismissChoice();
	auto index = providers->GetSelectedIndex();
	session->Open(std::move(path), index < 0 ? std::string{} : provider_names.at(static_cast<std::size_t>(index)));
}

void VideoWindow::Close() {
	DismissChoice();
	video_error.clear();
	session->Close();
	surface->Clear();
}

void VideoWindow::CancelOpen() {
	DismissChoice();
	session->CancelOpen();
}

void VideoWindow::Seek(int frame) {
	video_error.clear();
	session->Seek(frame);
}

VideoSessionSnapshot const& VideoWindow::Snapshot() const { return session->Snapshot(); }

void VideoWindow::SeekTime(int milliseconds) {
	if (Snapshot().loaded)
		Seek(Snapshot().summary.timecodes.FrameAtTime(milliseconds, agi::vfr::START));
}

void VideoWindow::SetSubtitles(AssFile const *file) { session->SetSubtitles(file); }

void VideoWindow::SetOpenedCallback(std::function<void()> callback) { on_opened = std::move(callback); }
void VideoWindow::SetStateChangedCallback(std::function<void()> callback) { on_state_changed = std::move(callback); }

CompositedVideoSurfaceSnapshot VideoWindow::DebugSurfaceSnapshot() const { return surface->DebugSnapshot(); }

std::vector<unsigned char> VideoWindow::CaptureRgba() { return surface->CaptureRgba(); }
}
