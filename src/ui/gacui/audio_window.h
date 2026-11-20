#pragma once

#include "audio_session.h"
#include "audio_waveform.h"

#include <GacUI.h>

#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace aegisub::gacui {

class SingleChoiceDialog;
class AudioWaveform;
class AudioSkiaView;
class AudioSpectrumOptions;

enum class AudioDisplayBackend { Configured,
								 Legacy };

enum class AudioAction { Open,
						 PlayLine,
						 Stop,
						 Close,
						 CancelOpen,
						 ChooseTrack,
						 ZoomIn,
						 ZoomOut,
						 FitLine,
						 PlaySelection,
						 PanLeft,
						 PanRight,
						 ToggleSpectrum,
						 Previous,
						 Next,
						 PlayBefore,
						 PlayAfter,
						 PlayBegin,
						 PlayEnd,
						 PlayToEnd,
						 LeadIn,
						 LeadOut,
						 Commit,
						 ToggleAutoCommit,
						 ToggleAutoNext,
						 ToggleAutoScroll,
						 ToggleLink,
						 SpectrumOptions,
						 ToggleMedusa,
						 Count };

struct AudioPanelView {
	std::array<vl::presentation::controls::GuiButton *, static_cast<std::size_t>(AudioAction::Count)> buttons{};
	vl::presentation::controls::GuiComboBoxListControl *tracks = nullptr;
	vl::presentation::controls::GuiTextList *track_items = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiLabel *activity = nullptr;
	vl::presentation::controls::GuiScroll *volume = nullptr;
	vl::presentation::controls::GuiScroll *amplitude = nullptr;
	vl::presentation::controls::GuiScroll *horizontal_zoom = nullptr;
	vl::presentation::controls::GuiScroll *scrollbar = nullptr;
	vl::presentation::controls::GuiControl *display = nullptr;
	std::array<vl::presentation::elements::GuiImageFrameElement *, 21> images{};
	vl::presentation::compositions::GuiFlowComposition *toolbar = nullptr;
	vl::presentation::compositions::GuiTableComposition *slider_group = nullptr;
	std::array<vl::presentation::controls::GuiButton *, 20> toolbar_buttons{};
	std::array<vl::presentation::compositions::GuiFlowItemComposition *, 5> separators{};
	vl::presentation::compositions::GuiTableComposition *table = nullptr;
	vl::presentation::compositions::GuiCellComposition *track_row = nullptr;
	vl::presentation::compositions::GuiCellComposition *activity_row = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *providers = nullptr;
	vl::presentation::controls::GuiTextList *provider_items = nullptr;
};

enum class AudioPlaybackSection { Before,
								  After,
								  Begin,
								  End };

// The native window owns the controls. Join audio work before destroying it or
// shutting down AppRuntime; the session never uses the UI thread for playback.
class AudioWindow {
	vl::presentation::controls::GuiWindow *window;
	bool compact_layout;
	std::shared_ptr<agi::FileDialogService> files;
	std::function<void(std::exception_ptr)> report_error;
	std::unique_ptr<AudioSession> session;
	std::unique_ptr<AudioWaveform> waveform;
	std::unique_ptr<AudioSpectrumOptions> spectrum_options;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	std::unique_ptr<AudioSkiaView> skia_view;
#endif
	std::vector<std::function<void()>> disconnect;
	std::array<vl::presentation::controls::GuiButton *, static_cast<std::size_t>(AudioAction::Count)> buttons{};
	vl::presentation::controls::GuiComboBoxListControl *providers = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *tracks = nullptr;
	vl::presentation::controls::GuiTextList *track_items = nullptr;
	vl::presentation::controls::GuiScroll *volume = nullptr;
	vl::presentation::controls::GuiScroll *amplitude = nullptr;
	vl::presentation::controls::GuiScroll *horizontal_zoom = nullptr;
	vl::presentation::controls::GuiScroll *scrollbar = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiLabel *activity = nullptr;
	std::vector<std::string> provider_names;
	std::function<void(std::optional<int>)> choice_reply;
	std::unique_ptr<SingleChoiceDialog> choice_dialog;
	std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> line_range;
	std::function<void()> before_command;
	std::function<void()> on_state_changed;
	std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> timing_range;
	std::function<bool(std::int64_t, std::int64_t)> stage_timing;
	std::uint64_t waveform_source = 0;
	std::string waveform_view_error;
	bool opening = false;
	agi::fs::path opening_path;
	bool updating_volume = false;
	bool updating_scroll = false;
	std::uint64_t dynamic_playback = 0;
	std::int64_t dynamic_end = 0;
	std::function<void(std::string_view)> command;
	std::function<void(std::int64_t)> seek;
	std::function<bool(AudioTimingEdit const&)> stage_audio_timing;
	void RefreshViewControls();
	void RefreshOptionButtons();
	void DispatchCommand(std::string_view name);

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void RunAction(std::function<void()> const& action);
	void Refresh(AudioSessionSnapshot const& state);
	void RequestWaveform(std::int64_t start_ms, std::int64_t end_ms, int width);
	void RefreshWaveform(AudioWaveformDataSnapshot const& state);
	void RefreshContent(AudioContentDataSnapshot const& state);
	void RefreshSkiaView();
	void DismissChoice();
	void RequestChoice(agi::SingleChoiceInteractionRequest const& request,
					   std::function<void(std::optional<int>)> reply);

	public:
	AudioWindow(vl::presentation::controls::GuiWindow& window,
				std::shared_ptr<agi::FileDialogService> files,
				std::function<void(std::exception_ptr)> report_error,
				vl::presentation::controls::GuiControl *container = nullptr,
				AudioSessionSourceFactory source_factory = {}, AudioSessionPlayerFactory player_factory = {},
				AudioDisplayBackend backend = AudioDisplayBackend::Configured, bool compact_layout = false, AudioPanelView view = {});
	~AudioWindow();
	AudioWindow(AudioWindow const&) = delete;
	AudioWindow& operator=(AudioWindow const&) = delete;

	void Open();
	void Open(agi::fs::path path, std::string preferred_provider = {});
	void Close();
	void CancelOpen();
	void SaveClip(std::int64_t start_ms, std::int64_t end_ms);
	[[nodiscard]] AudioClipExportSnapshot const& ClipExportSnapshot() const;
	void PlayLine();
	void Stop();
	void PlaySelection(bool dynamic = true);
	void PlaySection(AudioPlaybackSection section);
	void PlayToEnd();
	void TogglePlayback();
	void SetAmplitude(int position);
	void SetVolume(int position);
	void SetVolumeLinked(bool linked);
	void SetHorizontalZoom(int level);
	void SetTimingEditCallback(std::function<bool(AudioTimingEdit const&)> callback);
	void SetVideoPosition(std::optional<std::int64_t> position);
	void SetKeyframes(std::vector<std::int64_t> positions);
	void SetContextRanges(std::vector<AudioWaveformContextRange> ranges);
	void SetSnapPoints(std::vector<std::int64_t> points);
	void SetSeekCallback(std::function<void(std::int64_t)> callback);
	void SetCommandCallback(std::function<void(std::string_view)> callback);
	void SetAutoCommit(bool enabled);
	void SetAutoNext(bool enabled);
	void SetAutoScroll(bool enabled);
	void ZoomWaveform(double factor);
	void PanWaveform(int direction);
	void ScrollWaveform(int pixels);
	void FitTimingRange();
	void ScrollTimingRangeIntoView();
	void SetSpectrum(bool spectrum);
	[[nodiscard]] bool IsSpectrum() const;
	[[nodiscard]] bool UsesSkiaAudio() const;
	[[nodiscard]] AudioSkiaView *SkiaView() const;
	void SetTimingCallbacks(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> range,
							std::function<bool(std::int64_t, std::int64_t)> stage);
	void RefreshTimingRange();
	std::uint64_t PlayRangeForVideo(int start_ms, int end_ms);
	void StopForVideo();
	void SetBeforeCommandCallback(std::function<void()> callback);
	void SetStateChangedCallback(std::function<void()> callback);
	void SetRangeCallback(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> callback);
	void RefreshRangeState();
	[[nodiscard]] SingleChoiceDialog *GetChoiceDialog() const { return choice_dialog.get(); }
	[[nodiscard]] AudioSessionSnapshot const& Snapshot() const;
	[[nodiscard]] AudioWaveformDataSnapshot const& WaveformData() const;
	[[nodiscard]] AudioContentDataSnapshot const& ContentData() const;
	[[nodiscard]] AudioWaveform& Waveform() const { return *waveform; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(AudioAction action) const {
		return buttons.at(static_cast<std::size_t>(action));
	}
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetAmplitudeBar() const { return amplitude; }
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetHorizontalZoomBar() const { return horizontal_zoom; }
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetScrollbar() const { return scrollbar; }
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetVolumeBar() const { return volume; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetProviderChoice() const { return providers; }
};

}
