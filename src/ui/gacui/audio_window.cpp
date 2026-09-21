#include "audio_window.h"

#include "audio_provider_factory.h"

#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <format>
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

AudioWindow::AudioWindow(GuiWindow& window, std::shared_ptr<agi::FileDialogService> files,
						 std::function<void(std::exception_ptr)> report_error, GuiControl *container,
						 AudioSessionSourceFactory source_factory, AudioSessionPlayerFactory player_factory)
	: container(container ? *container : window), files(std::move(files)), report_error(std::move(report_error)) {
	struct ButtonSpec {
		AudioAction action;
		wchar_t const *text;
		int x;
		int width;
	};
	for (auto const& spec : std::array{
			 ButtonSpec{.action = AudioAction::Open, .text = L"Open audio...", .x = 12, .width = 105},
			 ButtonSpec{.action = AudioAction::PlayLine, .text = L"Play applied line", .x = 299, .width = 135},
			 ButtonSpec{.action = AudioAction::Stop, .text = L"Stop", .x = 442, .width = 60},
			 ButtonSpec{.action = AudioAction::Close, .text = L"Close audio", .x = 510, .width = 95},
			 ButtonSpec{.action = AudioAction::CancelOpen, .text = L"Cancel", .x = 613, .width = 70},
			 ButtonSpec{.action = AudioAction::ChooseTrack, .text = L"Use track", .x = 510, .width = 95}}) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(spec.text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, spec.action == AudioAction::ChooseTrack ? 73 : 8), Size(spec.width, 30)));
		this->container.AddChild(button);
		buttons.at(static_cast<std::size_t>(spec.action)) = button;
	}
	auto *provider_items = new GuiTextList(theme::ThemeName::TextList);
	providers = new GuiComboBoxListControl(theme::ThemeName::ComboBox, provider_items);
	providers->GetBoundsComposition()->SetExpectedBounds(Rect(Point(125, 8), Size(166, 30)));
	this->container.AddChild(providers);
	provider_items->GetItems().Add(vl::Ptr(new list::TextItem(L"Auto provider")));
	provider_names.emplace_back();
	for (auto const& provider : GetAudioProviderCatalog().providers) {
		if (provider.hidden) {
			continue;
		}
		auto label = aegisub::provider_catalog::DisplayName(provider);
		if (!provider.available) {
			label += " (unavailable)";
		}
		provider_items->GetItems().Add(vl::Ptr(new list::TextItem(ToGac(label))));
		provider_names.push_back(provider.name);
	}
	providers->SetSelectedIndex(0);
	auto *volume_label = new GuiLabel(theme::ThemeName::Label);
	volume_label->SetText(L"Volume");
	volume_label->GetBoundsComposition()->SetExpectedBounds(Rect(Point(694, 0), Size(94, 18)));
	this->container.AddChild(volume_label);
	volume = new GuiScroll(theme::ThemeName::HTracker);
	volume->GetBoundsComposition()->SetExpectedBounds(Rect(Point(691, 18), Size(105, 24)));
	volume->SetPageSize(0);
	volume->SetTotalSize(100);
	volume->SetSmallMove(1);
	volume->SetBigMove(10);
	volume->SetPosition(100);
	this->container.AddChild(volume);
	status = new GuiLabel(theme::ThemeName::Label);
	status->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 47, 12, -1));
	this->container.AddChild(status);
	activity = new GuiLabel(theme::ThemeName::Label);
	activity->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 79, 12, -1));
	this->container.AddChild(activity);
	track_items = new GuiTextList(theme::ThemeName::TextList);
	tracks = new GuiComboBoxListControl(theme::ThemeName::ComboBox, track_items);
	tracks->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 73), Size(490, 30)));
	this->container.AddChild(tracks);
	session = std::make_unique<AudioSession>(AudioSessionCallbacks{
												 .on_state_changed = [this](auto const& state) { Refresh(state); },
												 .on_error = [this](std::string const&) { Refresh(session->Snapshot()); },
												 .on_choice = [this](auto const& request, auto reply) { RequestChoice(request, std::move(reply)); }},
											 std::move(source_factory), std::move(player_factory));
	auto button_action = [this](AudioAction action, auto callback) {
		Listen(GetButton(action)->Clicked, [this, callback](GuiGraphicsComposition *, GuiEventArgs&) { RunAction(callback); });
	};
	button_action(AudioAction::Open, [this] { Open(); });
	button_action(AudioAction::PlayLine, [this] { PlayLine(); });
	button_action(AudioAction::Stop, [this] { Stop(); });
	button_action(AudioAction::Close, [this] { Close(); });
	button_action(AudioAction::CancelOpen, [this] { CancelOpen(); });
	button_action(AudioAction::ChooseTrack, [this] {
		if (!choice_reply || tracks->GetSelectedIndex() < 0) {
			return;
		}
		auto reply = std::move(choice_reply);
		auto selected = static_cast<int>(tracks->GetSelectedIndex());
		DismissChoice();
		reply(selected);
	});
	Listen(volume->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_volume) {
			RunAction([this] { session->SetVolume(static_cast<double>(volume->GetPosition()) / 100.0); });
		}
	});
	DismissChoice();
	Refresh(session->Snapshot());
}

AudioWindow::~AudioWindow() {
	for (auto const& detach : disconnect) {
		detach();
	}
	session->Shutdown();
}

void AudioWindow::RunAction(std::function<void()> const& action) {
	try {
		action();
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

void AudioWindow::DismissChoice() {
	choice_reply = {};
	tracks->SetVisible(false);
	GetButton(AudioAction::ChooseTrack)->SetVisible(false);
	activity->SetVisible(true);
}

void AudioWindow::RequestChoice(agi::SingleChoiceInteractionRequest const& request,
								std::function<void(std::optional<int>)> reply) {
	choice_reply = std::move(reply);
	track_items->GetItems().Clear();
	for (auto const& item : request.choices) {
		track_items->GetItems().Add(vl::Ptr(new list::TextItem(ToGac(item))));
	}
	tracks->SetSelectedIndex(request.choices.empty() ? -1 : std::clamp(request.default_choice, 0, static_cast<int>(request.choices.size()) - 1));
	tracks->SetVisible(true);
	GetButton(AudioAction::ChooseTrack)->SetVisible(true);
	activity->SetVisible(false);
}

void AudioWindow::Refresh(AudioSessionSnapshot const& state) {
	if (!state.opening) {
		DismissChoice();
	}
	GetButton(AudioAction::Close)->SetEnabled(state.loaded || state.opening);
	GetButton(AudioAction::CancelOpen)->SetEnabled(state.opening);
	GetButton(AudioAction::Stop)->SetEnabled(state.starting || state.playing || state.stopping);
	updating_volume = true;
	auto reset = agi::make_scope_exit([&] { updating_volume = false; });
	volume->SetPosition(static_cast<int>(state.volume * 100.0 + 0.5));
	RefreshRangeState();
	if (state.loaded) {
		auto phase = state.stopping ? "Stopping" : state.starting ? "Starting"
											   : state.playing    ? "Playing"
											   : state.completed  ? "Finished"
																  : "Stopped";
		status->SetText(ToGac(std::format("Audio: {} | {} | {:.3f} / {:.3f} s | {} Hz | {} / {}",
										  agi::fs::PathToString(state.path.filename()), phase,
										  state.sample_rate > 0 ? static_cast<double>(state.current_sample) / state.sample_rate : 0.0,
										  state.sample_rate > 0 ? static_cast<double>(state.total_samples) / state.sample_rate : 0.0,
										  state.sample_rate, state.selected_provider, state.storage_kind)));
	}
	else {
		status->SetText(L"Audio: no source | Open audio or a video containing an audio track");
	}
	std::string message;
	if (state.opening) {
		message = "Opening " + agi::fs::PathToString(state.opening_path.filename());
		if (state.progress.fraction) {
			message += std::format(" ({:.0f}%)", *state.progress.fraction * 100.0);
		}
		if (!state.progress.message.empty()) {
			message += " | " + state.progress.message;
		}
	}
	else if (!state.error.empty()) {
		message = state.error;
	}
	else if (!state.last_open.error.empty()) {
		message = state.last_open.error;
	}
	else if (state.last_open.status == media_open::OpenStatus::Cancelled) {
		message = "Audio open cancelled; previous source retained";
	}
	else if (state.loaded && state.decoded_samples < state.total_samples) {
		message = std::format("Caching audio: {:.1f}% | Only fully cached ranges can be auditioned",
							  state.total_samples > 0 ? 100.0 * static_cast<double>(state.decoded_samples) / static_cast<double>(state.total_samples) : 0.0);
	}
	else {
		message = "Audio only: play the active line's applied timing. Apply drafts before auditioning edits.";
	}
	activity->SetText(ToGac(message));
}

void AudioWindow::Open() {
	agi::OpenFileDialogRequest request;
	request.title = "Open audio";
	request.option_name = "Path/Last/Audio";
	request.wildcard = "Audio and video files|*.wav;*.flac;*.mp3;*.ogg;*.opus;*.m4a;*.aac;*.mkv;*.mp4;*.avi;*.mov;*.webm|All files|*.*";
	auto path = files->RequestOpenFile(request);
	if (path.empty()) {
		return;
	}
	if (before_command) {
		before_command();
	}
	DismissChoice();
	auto index = providers->GetSelectedIndex();
	session->Open(std::move(path), index < 0 ? std::string{} : provider_names.at(static_cast<std::size_t>(index)));
}

void AudioWindow::Close() {
	if (before_command) {
		before_command();
	}
	DismissChoice();
	session->Close();
}

void AudioWindow::CancelOpen() {
	DismissChoice();
	session->CancelOpen();
}

void AudioWindow::PlayLine() {
	if (before_command) {
		before_command();
	}
	auto range = line_range ? line_range() : std::nullopt;
	if (range) {
		session->PlayRange(range->first, range->second);
	}
}

void AudioWindow::Stop() {
	if (before_command) {
		before_command();
	}
	session->Stop();
}

std::uint64_t AudioWindow::PlayRangeForVideo(int start_ms, int end_ms) { return session->PlayRange(start_ms, end_ms); }
void AudioWindow::StopForVideo() { session->Stop(); }
void AudioWindow::SetBeforeCommandCallback(std::function<void()> callback) { before_command = std::move(callback); }

void AudioWindow::SetRangeCallback(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> callback) {
	line_range = std::move(callback);
	RefreshRangeState();
}

void AudioWindow::RefreshRangeState() {
	auto range = line_range ? line_range() : std::nullopt;
	auto const& state = session->Snapshot();
	GetButton(AudioAction::PlayLine)->SetEnabled(state.loaded && !state.opening && range && range->first >= 0 && range->second > range->first);
}

AudioSessionSnapshot const& AudioWindow::Snapshot() const { return session->Snapshot(); }

}
