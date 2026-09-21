#include "audio_window.h"

#include "audio_waveform.h"
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
#include "audio_skia_view.h"
#endif

#include "audio_provider_factory.h"
#include "options.h"

#include <libaegisub/fs.h>
#include <libaegisub/exception.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

namespace aegisub::gacui {
namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::int64_t SampleTime(std::int64_t samples, int rate, bool round_up) {
	if (samples < 0 || rate <= 0)
		throw agi::InvalidInputException("Audio time requires nonnegative samples and a positive sample rate");
	// A truncated Wave64 can declare far more samples than it contains. Avoid
	// multiplying that declared extent by 1000 before dividing by the rate.
	auto seconds = samples / rate;
	auto remainder = ((samples % rate) * 1000 + (round_up ? rate - 1 : 0)) / rate;
	if (seconds > (std::numeric_limits<std::int64_t>::max() - remainder) / 1000)
		throw agi::InvalidInputException("The audio duration cannot be represented in milliseconds");
	return seconds * 1000 + remainder;
}
}

AudioWindow::AudioWindow(GuiWindow& window, std::shared_ptr<agi::FileDialogService> files,
						 std::function<void(std::exception_ptr)> report_error, GuiControl *container,
						 AudioSessionSourceFactory source_factory, AudioSessionPlayerFactory player_factory, AudioDisplayBackend backend, bool compact_layout)
	: container(container ? *container : window), compact_layout(compact_layout), files(std::move(files)), report_error(std::move(report_error)) {
	bool use_skia = false;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	use_skia = backend == AudioDisplayBackend::Configured;
#else
	static_cast<void>(backend);
#endif
	struct ButtonSpec {
		AudioAction action;
		wchar_t const *text;
		int x;
		int width;
		bool waveform = false;
	};
	for (auto const& spec : std::array{
			 ButtonSpec{.action = AudioAction::Open, .text = L"Open audio...", .x = 12, .width = 105},
			 ButtonSpec{.action = AudioAction::PlayLine, .text = L"Play applied line", .x = 299, .width = 135},
			 ButtonSpec{.action = AudioAction::Stop, .text = L"Stop", .x = 442, .width = 60},
			 ButtonSpec{.action = AudioAction::Close, .text = L"Close audio", .x = 510, .width = 95},
			 ButtonSpec{.action = AudioAction::CancelOpen, .text = L"Cancel", .x = 613, .width = 70},
			 ButtonSpec{.action = AudioAction::ChooseTrack, .text = L"Use track", .x = 510, .width = 95},
			 ButtonSpec{.action = AudioAction::ZoomIn, .text = L"Zoom +", .x = 12, .width = 70, .waveform = true},
			 ButtonSpec{.action = AudioAction::ZoomOut, .text = L"Zoom -", .x = 90, .width = 70, .waveform = true},
			 ButtonSpec{.action = AudioAction::FitLine, .text = L"Fit line", .x = 168, .width = 90, .waveform = true},
			 ButtonSpec{.action = AudioAction::PlaySelection, .text = L"Play selection", .x = 266, .width = 130, .waveform = true},
			 ButtonSpec{.action = AudioAction::PanLeft, .text = L"Pan <", .x = 404, .width = 70, .waveform = true},
			 ButtonSpec{.action = AudioAction::PanRight, .text = L"Pan >", .x = 482, .width = 70, .waveform = true},
			 ButtonSpec{.action = AudioAction::ToggleSpectrum, .text = L"Spectrum", .x = 560, .width = 102, .waveform = true}}) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(spec.text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, spec.action == AudioAction::ChooseTrack ? 73 : 8), Size(spec.width, 30)));
		if (spec.waveform) {
			button->GetBoundsComposition()->SetAlignmentToParent(Margin(spec.x, -1, -1, 8));
			button->GetBoundsComposition()->SetPreferredMinSize(Size(spec.width, 28));
		}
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
												 .on_choice = [this](auto const& request, auto reply) { RequestChoice(request, std::move(reply)); },
												 .on_waveform_changed = [this](auto const& state) { RefreshWaveform(state); },
												 .on_content_changed = [this](auto const& state) { RunAction([&] { RefreshContent(state); }); }},
											 std::move(source_factory), std::move(player_factory));
	AudioWaveformCallbacks waveform_callbacks;
	waveform_callbacks.on_viewport_changed = [this](auto first, auto last, int width) {
		RunAction([&] { RequestWaveform(first, last, width); });
	};
	waveform_callbacks.on_visual_changed = [this] { RunAction([this] { RefreshSkiaView(); }); };
	waveform_callbacks.on_range_commit = [this](auto first, auto last) {
		RunAction([&] {
			try {
				if (stage_timing && stage_timing(first, last))
					RefreshTimingRange();
				else
					// With no editable subtitle, retain an audio-only audition range.
					RefreshRangeState();
			}
			catch (...) {
				RefreshTimingRange();
				throw;
			}
		});
	};
	waveform = std::make_unique<AudioWaveform>(window, this->container, std::move(waveform_callbacks), this->report_error, use_skia);
	waveform->GetComposition()->SetAlignmentToParent(Margin(12, 110, 12, 44));
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (use_skia) {
		skia_view = std::make_unique<AudioSkiaView>(window, *waveform->GetComposition(), [this](AudioContentRequest request) { return session->RequestContent(std::move(request)); }, [this] { session->CancelContent(); }, [this](std::string const& error) {
				if (waveform_view_error != error) {
					waveform_view_error = error;
					Refresh(session->Snapshot());
				} });
	}
#endif
	GetButton(AudioAction::ToggleSpectrum)->SetVisible(use_skia);
	auto *waveform_help = new GuiLabel(theme::ThemeName::Label);
	waveform_help->SetText(L"Drag: timing draft | Apply to commit");
	waveform_help->GetBoundsComposition()->SetAlignmentToParent(Margin(use_skia ? 670 : 560, -1, 12, 15));
	this->container.AddChild(waveform_help);
	if (compact_layout) {
		// Keep the waveform usable at the workspace's 210-pixel audio height.
		auto place = [](GuiControl *control, Size size, Margin alignment) {
			auto *bounds = control->GetBoundsComposition();
			bounds->SetExpectedBounds(Rect(Point(0, 0), size));
			bounds->SetPreferredMinSize(size);
			bounds->SetAlignmentToParent(alignment);
		};
		GetButton(AudioAction::Open)->SetText(L"Open audio");
		GetButton(AudioAction::Close)->SetText(L"Close");
		place(GetButton(AudioAction::Open), Size(86, 28), Margin(8, 6, -1, -1));
		providers->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
		place(providers, Size(150, 28), Margin(100, 6, -1, -1));
		place(GetButton(AudioAction::Close), Size(62, 28), Margin(256, 6, -1, -1));
		place(GetButton(AudioAction::CancelOpen), Size(64, 28), Margin(324, 6, -1, -1));
		place(GetButton(AudioAction::PlayLine), Size(132, 28), Margin(394, 6, -1, -1));
		place(GetButton(AudioAction::Stop), Size(56, 28), Margin(532, 6, -1, -1));
		for (auto *label : {status, activity, volume_label, waveform_help})
			label->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
		place(status, Size(0, 18), Margin(8, 38, 8, -1));
		place(activity, Size(0, 20), Margin(8, 62, 8, -1));
		tracks->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
		place(tracks, Size(0, 28), Margin(8, 58, 104, -1));
		place(GetButton(AudioAction::ChooseTrack), Size(90, 28), Margin(-1, 58, 8, -1));
		place(GetButton(AudioAction::ZoomIn), Size(64, 28), Margin(8, -1, -1, 6));
		place(GetButton(AudioAction::ZoomOut), Size(64, 28), Margin(76, -1, -1, 6));
		GetButton(AudioAction::FitLine)->SetText(L"Fit");
		place(GetButton(AudioAction::FitLine), Size(44, 28), Margin(144, -1, -1, 6));
		GetButton(AudioAction::PlaySelection)->SetText(L"Play range");
		place(GetButton(AudioAction::PlaySelection), Size(88, 28), Margin(192, -1, -1, 6));
		place(GetButton(AudioAction::PanLeft), Size(56, 28), Margin(284, -1, -1, 6));
		place(GetButton(AudioAction::PanRight), Size(56, 28), Margin(344, -1, -1, 6));
		place(GetButton(AudioAction::ToggleSpectrum), Size(90, 28), Margin(404, -1, -1, 6));
		volume_label->SetText(L"Vol");
		place(volume_label, Size(30, 18), Margin(502, -1, -1, 11));
		place(volume, Size(70, 24), Margin(536, -1, -1, 8));
		waveform_help->SetVisible(false);
		place(waveform_help, Size(0, 0), Margin(0, 0, 0, 0));
		waveform->GetComposition()->SetAlignmentToParent(Margin(8, 92, 8, 40));
	}
	auto button_action = [this](AudioAction action, auto callback) {
		Listen(GetButton(action)->Clicked, [this, callback](GuiGraphicsComposition *, GuiEventArgs&) { RunAction(callback); });
	};
	button_action(AudioAction::Open, [this] { Open(); });
	button_action(AudioAction::PlayLine, [this] { PlayLine(); });
	button_action(AudioAction::Stop, [this] { Stop(); });
	button_action(AudioAction::Close, [this] { Close(); });
	button_action(AudioAction::CancelOpen, [this] { CancelOpen(); });
	button_action(AudioAction::ZoomIn, [this] { ZoomWaveform(0.5); });
	button_action(AudioAction::ZoomOut, [this] { ZoomWaveform(2.0); });
	button_action(AudioAction::FitLine, [this] { FitTimingRange(); });
	button_action(AudioAction::PlaySelection, [this] { PlaySelection(); });
	button_action(AudioAction::PanLeft, [this] { PanWaveform(-1); });
	button_action(AudioAction::PanRight, [this] { PanWaveform(1); });
	button_action(AudioAction::ToggleSpectrum, [this] { SetSpectrum(!IsSpectrum()); });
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
	if (waveform_source != state.source_generation || !state.loaded) {
		waveform_source = state.source_generation;
		// The Skia adapter owns display-error recovery, including terminal
		// graphics failures before a source is loaded or after it is replaced.
		if (!UsesSkiaAudio())
			waveform_view_error.clear();
		waveform->CancelInteraction();
		waveform->SetData({}, 0, 1);
		waveform->SetDuration(state.loaded && state.sample_rate > 0 ? SampleTime(state.total_samples, state.sample_rate, true) : 0);
	}
	waveform->SetEnabled(state.loaded && !state.opening);
	waveform->SetCursor(state.loaded && state.sample_rate > 0 ? std::optional(SampleTime(state.current_sample, state.sample_rate, false)) : std::nullopt);
	if (!UsesSkiaAudio() && state.loaded && !state.opening && !state.starting && !state.stopping && waveform_view_error.empty() && session->WaveformSnapshot().request_id == 0) {
		auto const& view = waveform->Snapshot();
		RequestWaveform(view.viewport_start_ms, view.viewport_end_ms, view.width);
	}
	RefreshSkiaView();
	if (!state.opening) {
		DismissChoice();
	}
	GetButton(AudioAction::Close)->SetEnabled(state.loaded || state.opening);
	GetButton(AudioAction::CancelOpen)->SetEnabled(state.opening);
	GetButton(AudioAction::Stop)->SetEnabled(state.starting || state.playing || state.stopping);
	GetButton(AudioAction::ToggleSpectrum)->SetEnabled(UsesSkiaAudio() && state.loaded && !state.opening);
	GetButton(AudioAction::ToggleSpectrum)->SetText(IsSpectrum() ? L"Waveform" : L"Spectrum");
	updating_volume = true;
	auto reset = agi::make_scope_exit([&] { updating_volume = false; });
	volume->SetPosition(static_cast<int>(state.volume * 100.0 + 0.5));
	RefreshRangeState();
	if (state.loaded) {
		auto phase = state.stopping ? "Stopping" : state.starting ? "Starting"
											   : state.playing    ? "Playing"
											   : state.completed  ? "Finished"
																  : "Stopped";
		status->SetText(ToGac(compact_layout ? std::format("{} | {:.3f} / {:.3f} s | {} Hz | {}", phase,
														   state.sample_rate > 0 ? static_cast<double>(state.current_sample) / state.sample_rate : 0.0,
														   state.sample_rate > 0 ? static_cast<double>(state.total_samples) / state.sample_rate : 0.0,
														   state.sample_rate, state.selected_provider)
											 : std::format("Audio: {} | {} | {:.3f} / {:.3f} s | {} Hz | {} / {}",
														   agi::fs::PathToString(state.path.filename()), phase,
														   state.sample_rate > 0 ? static_cast<double>(state.current_sample) / state.sample_rate : 0.0,
														   state.sample_rate > 0 ? static_cast<double>(state.total_samples) / state.sample_rate : 0.0,
														   state.sample_rate, state.selected_provider, state.storage_kind)));
	}
	else {
		status->SetText(compact_layout ? L"No audio" : L"Audio: no source | Open audio or a video containing an audio track");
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
	else if (!waveform_view_error.empty()) {
		message = waveform_view_error;
	}
	else if (!session->WaveformSnapshot().error.empty()) {
		message = "Waveform: " + session->WaveformSnapshot().error;
	}
	else if (state.last_open.status == media_open::OpenStatus::Cancelled) {
		message = "Audio open cancelled; previous source retained";
	}
	else if (state.loaded && state.decoded_samples < state.total_samples) {
		message = std::format("Caching audio: {:.1f}% | Only fully cached ranges can be auditioned",
							  state.total_samples > 0 ? 100.0 * static_cast<double>(state.decoded_samples) / static_cast<double>(state.total_samples) : 0.0);
	}
	else {
		message = compact_layout ? "Drag: timing draft | Apply to commit" : "Play applied line uses committed timing. Play selection auditions the timing draft without applying it.";
	}
	activity->SetText(ToGac(message));
	if (on_state_changed)
		on_state_changed();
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
void AudioWindow::SetStateChangedCallback(std::function<void()> callback) { on_state_changed = std::move(callback); }

void AudioWindow::SetRangeCallback(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> callback) {
	line_range = std::move(callback);
	RefreshRangeState();
}

void AudioWindow::RefreshRangeState() {
	auto range = line_range ? line_range() : std::nullopt;
	auto const& state = session->Snapshot();
	GetButton(AudioAction::PlayLine)->SetEnabled(state.loaded && !state.opening && range && range->first >= 0 && range->second > range->first);
	auto selected = waveform->Snapshot().range;
	GetButton(AudioAction::PlaySelection)->SetEnabled(state.loaded && !state.opening && selected && selected->second > selected->first);
	for (auto action : {AudioAction::ZoomIn, AudioAction::ZoomOut, AudioAction::PanLeft, AudioAction::PanRight})
		GetButton(action)->SetEnabled(state.loaded && !state.opening);
	GetButton(AudioAction::FitLine)->SetEnabled(state.loaded && !state.opening && selected.has_value());
}

void AudioWindow::RequestWaveform(std::int64_t start_ms, std::int64_t end_ms, int width) {
	if (UsesSkiaAudio()) {
		RefreshSkiaView();
		return;
	}
	auto const& state = session->Snapshot();
	if (!state.loaded || state.opening || width <= 0 || end_ms <= start_ms || state.sample_rate <= 0)
		return;
	auto resolution = std::min(width, 8191);
	auto columns = resolution + 1; // Cover the leading partial global column too.
	auto step = std::max(static_cast<double>(end_ms - start_ms) / resolution, 1000.0 / state.sample_rate);
	auto first = std::floor(static_cast<double>(start_ms) / step);
	if (!std::isfinite(first) || first < 0 || first > std::numeric_limits<int>::max() - columns) {
		// The global cache-column contract is finite. Report this viewport once
		// and let an explicit zoom/pan recover; audio clock ticks must not retry it.
		waveform_view_error = "Waveform position exceeds the column range; zoom out to continue";
		session->CancelWaveform();
		waveform->SetData({}, 0, 1);
		return;
	}
	waveform_view_error.clear();
	auto const& current = session->WaveformSnapshot();
	if (current.request_id != 0 && current.first_column == first && current.column_count == columns && current.milliseconds_per_column == step)
		return;
	session->RequestWaveform(static_cast<int>(first), columns, step);
}

void AudioWindow::RefreshWaveform(AudioWaveformDataSnapshot const& state) {
	if (!waveform || UsesSkiaAudio())
		return;
	waveform->SetData(waveform_view_error.empty() ? state.columns : nullptr,
					  state.first_column * state.milliseconds_per_column, state.milliseconds_per_column > 0 ? state.milliseconds_per_column : 1);
	// Refresh the shared activity line on recovery too, not only on failure.
	Refresh(session->Snapshot());
}

void AudioWindow::SetTimingCallbacks(std::function<std::optional<WaveformRange>()> range,
									 std::function<bool(std::int64_t, std::int64_t)> stage) {
	timing_range = std::move(range);
	stage_timing = std::move(stage);
	RefreshTimingRange();
}

void AudioWindow::RefreshTimingRange() {
	waveform->CancelInteraction();
	waveform->SetRange(timing_range ? timing_range() : std::nullopt);
	RefreshRangeState();
}

void AudioWindow::PlaySelection() {
	auto range = waveform->Snapshot().range;
	if (!range || range->second <= range->first)
		return;
	if (before_command)
		before_command();
	session->PlayRange(range->first, range->second);
}

void AudioWindow::ZoomWaveform(double factor) {
	auto const& view = waveform->Snapshot();
	auto span = std::max<std::int64_t>(1, static_cast<std::int64_t>((view.viewport_end_ms - view.viewport_start_ms) * factor));
	auto first = std::max<std::int64_t>(0, (view.viewport_start_ms + view.viewport_end_ms - span) / 2);
	waveform->SetViewport(first, first + span);
}

void AudioWindow::PanWaveform(int direction) {
	auto const& view = waveform->Snapshot();
	auto span = view.viewport_end_ms - view.viewport_start_ms;
	auto first = std::max<std::int64_t>(0, view.viewport_start_ms + direction * (span / 2));
	waveform->SetViewport(first, first + span);
}

void AudioWindow::FitTimingRange() {
	if (auto range = waveform->Snapshot().range) {
		auto margin = std::max<std::int64_t>(250, (range->second - range->first) / 4);
		waveform->SetViewport(std::max<std::int64_t>(0, range->first - margin), range->second + margin);
	}
}

AudioWaveformDataSnapshot const& AudioWindow::WaveformData() const { return session->WaveformSnapshot(); }

void AudioWindow::RefreshSkiaView() {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (skia_view && waveform)
		skia_view->Refresh(waveform->Snapshot(), session->Snapshot());
#endif
}

void AudioWindow::RefreshContent(AudioContentDataSnapshot const& state) {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (skia_view) {
		skia_view->SetContent(state);
		Refresh(session->Snapshot());
	}
#else
	static_cast<void>(state);
#endif
}

bool AudioWindow::UsesSkiaAudio() const { return SkiaView() != nullptr; }
AudioSkiaView *AudioWindow::SkiaView() const {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	return skia_view.get();
#else
	return nullptr;
#endif
}

bool AudioWindow::IsSpectrum() const { return UsesSkiaAudio() && OPT_GET("Audio/Spectrum")->GetBool(); }

void AudioWindow::SetSpectrum(bool spectrum) {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (skia_view) {
		waveform->CancelInteraction();
		OPT_SET("Audio/Spectrum")->SetBool(spectrum);
		skia_view->RefreshSettings();
		Refresh(session->Snapshot());
	}
#else
	static_cast<void>(spectrum);
#endif
}

AudioContentDataSnapshot const& AudioWindow::ContentData() const { return session->ContentSnapshot(); }

AudioSessionSnapshot const& AudioWindow::Snapshot() const { return session->Snapshot(); }

}
