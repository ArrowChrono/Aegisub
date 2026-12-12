#include <main.h>

#include "../../src/async_video_trace.h"
#include "../../src/audio_controller_timer.h"
#include "../../src/perf_trace.h"
#include "../../src/ui_timer.h"
#include "../../src/video_controller_timer.h"

#include <libaegisub/fs.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>

#include <memory>
#include <utility>
#include <vector>

namespace {

class RecordingUiTimer final : public UiTimer {
public:
	int start_once_delay_ms = -1;
	int start_repeat_interval_ms = -1;
	std::int64_t start_repeat_ns = 0;
	int stop_count = 0;
	bool running = false;

	void StartOnce(int delay_ms) override {
		start_once_delay_ms = delay_ms;
		running = true;
	}

	void StartRepeating(int interval_ms) override {
		start_repeat_ns = aegisub::async_video_trace::CaptureTimestamp();
		start_repeat_interval_ms = interval_ms;
		running = true;
	}

	void Stop() override {
		++stop_count;
		running = false;
	}

	bool IsRunning() const override {
		return running;
	}
};

class RecordingUiTimerHost final : public UiTimerHost {
public:
	std::vector<RecordingUiTimer*> created_timers;

	std::unique_ptr<UiTimer> CreateTimer(std::function<void()>) override {
		auto timer = std::make_unique<RecordingUiTimer>();
		created_timers.push_back(timer.get());
		return timer;
	}
};

class ScopedInstalledUiTimerHost {
	std::shared_ptr<UiTimerHost> previous;

public:
	explicit ScopedInstalledUiTimerHost(std::shared_ptr<UiTimerHost> host)
	: previous(GetUiTimerHost()) {
		InstallUiTimerHost(std::move(host));
	}

	~ScopedInstalledUiTimerHost() {
		InstallUiTimerHost(std::move(previous));
	}
};

}

TEST(ui_timer, install_and_reset_roundtrip_preserves_global_host_slot) {
	ResetUiTimerHost();
	EXPECT_FALSE(GetUiTimerHost());

	auto host = std::make_shared<RecordingUiTimerHost>();
	InstallUiTimerHost(host);
	EXPECT_EQ(host.get(), GetUiTimerHost().get());

	ResetUiTimerHost();
	EXPECT_FALSE(GetUiTimerHost());
}

TEST(video_controller_timer, delegates_start_stop_and_running_state_to_installed_ui_timer_host) {
	auto host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost scope(host);

	auto timer = CreateVideoControllerTimer([] { });
	ASSERT_EQ(1u, host->created_timers.size());

	auto* recorded = host->created_timers.front();
	EXPECT_FALSE(timer->IsRunning());

	timer->Start(42);
	EXPECT_EQ(42, recorded->start_repeat_interval_ms);
	EXPECT_TRUE(timer->IsRunning());
	EXPECT_EQ(0, timer->GetRepeatingSchedule().nominal_first_due_ns);

	timer->Stop();
	EXPECT_EQ(1, recorded->stop_count);
	EXPECT_FALSE(timer->IsRunning());
}

TEST(video_controller_timer, records_nominal_first_due_and_resets_on_restart) {
	agi::Path path_helper;
	auto const directory = agi::fs::UniquePath(path_helper.Decode("?temp/video_playback_schedule_%%%%%%%%"));
	perf_trace::InitializeAt(directory, "test-build", "video");
	auto shutdown = agi::make_scope_exit([] { perf_trace::Shutdown(); });
	auto host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost scope(host);
	auto timer = CreateVideoControllerTimer([] {});
	ASSERT_EQ(1u, host->created_timers.size());
	auto const* recorded = host->created_timers.front();

	auto const before_arm_ns = aegisub::async_video_trace::CaptureTimestamp();
	ASSERT_GT(before_arm_ns, 0);
	timer->Start(42);
	auto const schedule = timer->GetRepeatingSchedule();
	EXPECT_EQ(42, schedule.interval_ms);
	EXPECT_GE(schedule.nominal_first_due_ns, before_arm_ns + 42'000'000);
	EXPECT_LE(schedule.nominal_first_due_ns, recorded->start_repeat_ns + 42'000'000);

	timer->StartOnce(20);
	EXPECT_EQ(0, timer->GetRepeatingSchedule().nominal_first_due_ns);
	timer->Start(55);
	EXPECT_EQ(55, timer->GetRepeatingSchedule().interval_ms);
	EXPECT_GT(timer->GetRepeatingSchedule().nominal_first_due_ns, schedule.nominal_first_due_ns);
	timer->Stop();
	EXPECT_EQ(0, timer->GetRepeatingSchedule().nominal_first_due_ns);
}

TEST(audio_controller_timer, delegates_start_and_stop_to_installed_ui_timer_host) {
	auto host = std::make_shared<RecordingUiTimerHost>();
	ScopedInstalledUiTimerHost scope(host);

	auto timer = CreateAudioControllerTimer([] { });
	ASSERT_EQ(1u, host->created_timers.size());

	auto* recorded = host->created_timers.front();
	timer->Start(20);
	EXPECT_EQ(20, recorded->start_repeat_interval_ms);
	EXPECT_TRUE(recorded->running);

	timer->Stop();
	EXPECT_EQ(1, recorded->stop_count);
	EXPECT_FALSE(recorded->running);
}
