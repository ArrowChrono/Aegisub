#pragma once

#include "audio_session.h"

#include <GacUI.h>

#include <array>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace aegisub::gacui {

enum class AudioAction { Open,
						 PlayLine,
						 Stop,
						 Close,
						 CancelOpen,
						 ChooseTrack };

// The native window owns the controls. Join audio work before destroying it or
// shutting down AppRuntime; the session never uses the UI thread for playback.
class AudioWindow {
	vl::presentation::controls::GuiControl& container;
	std::shared_ptr<agi::FileDialogService> files;
	std::function<void(std::exception_ptr)> report_error;
	std::unique_ptr<AudioSession> session;
	std::vector<std::function<void()>> disconnect;
	std::array<vl::presentation::controls::GuiButton *, 6> buttons{};
	vl::presentation::controls::GuiComboBoxListControl *providers = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *tracks = nullptr;
	vl::presentation::controls::GuiTextList *track_items = nullptr;
	vl::presentation::controls::GuiScroll *volume = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiLabel *activity = nullptr;
	std::vector<std::string> provider_names;
	std::function<void(std::optional<int>)> choice_reply;
	std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> line_range;
	std::function<void()> before_command;
	bool updating_volume = false;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void RunAction(std::function<void()> const& action);
	void Refresh(AudioSessionSnapshot const& state);
	void DismissChoice();
	void RequestChoice(agi::SingleChoiceInteractionRequest const& request,
					   std::function<void(std::optional<int>)> reply);

	public:
	AudioWindow(vl::presentation::controls::GuiWindow& window,
				std::shared_ptr<agi::FileDialogService> files,
				std::function<void(std::exception_ptr)> report_error,
				vl::presentation::controls::GuiControl *container = nullptr,
				AudioSessionSourceFactory source_factory = {}, AudioSessionPlayerFactory player_factory = {});
	~AudioWindow();
	AudioWindow(AudioWindow const&) = delete;
	AudioWindow& operator=(AudioWindow const&) = delete;

	void Open();
	void Close();
	void CancelOpen();
	void PlayLine();
	void Stop();
	std::uint64_t PlayRangeForVideo(int start_ms, int end_ms);
	void StopForVideo();
	void SetBeforeCommandCallback(std::function<void()> callback);
	void SetRangeCallback(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> callback);
	void RefreshRangeState();
	[[nodiscard]] AudioSessionSnapshot const& Snapshot() const;
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(AudioAction action) const {
		return buttons.at(static_cast<std::size_t>(action));
	}
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetVolumeBar() const { return volume; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetProviderChoice() const { return providers; }
};

}
