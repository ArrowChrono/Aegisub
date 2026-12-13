#pragma once

#include <cstdint>
#include <functional>
#include <memory>

struct VideoPlaybackTimerSchedule {
	std::int64_t nominal_first_due_ns = 0;
	int interval_ms = 0;
};

class VideoControllerTimer {
public:
	virtual ~VideoControllerTimer() = default;

	virtual void StartOnce(int delay_ms) = 0;
	virtual void Start(int interval_ms) = 0;
	virtual void Stop() = 0;
	virtual bool IsRunning() const = 0;
	[[nodiscard]] virtual VideoPlaybackTimerSchedule GetRepeatingSchedule() const = 0;
};

std::unique_ptr<VideoControllerTimer> CreateVideoControllerTimer(
	std::function<void()> on_play_timer);
