#pragma once

#include "include/aegisub/audio_player.h"
#include "ui/gacui/row_clipboard.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace aegisub::gacui::smoke {

// A private desktop does not isolate audio devices or the system clipboard.
struct PlayerControl {
	std::mutex mutex;
	std::vector<std::pair<int64_t, int64_t>> starts;
	int created = 0, destroyed = 0;
	bool wrong_thread = false;
	std::thread::id ui = std::this_thread::get_id();
	std::vector<std::pair<int64_t, int64_t>> Starts() {
		std::scoped_lock lock(mutex);
		return starts;
	}
};
class SilentPlayer final : public AudioPlayer {
	std::shared_ptr<PlayerControl> control;
	std::thread::id owner = std::this_thread::get_id();
	bool playing = false;
	int64_t current = 0, end = 0;
	void CheckThread() {
		std::scoped_lock lock(control->mutex);
		control->wrong_thread |= std::this_thread::get_id() != owner || owner == control->ui;
	}

	public:
	SilentPlayer(agi::AudioProvider *provider, std::shared_ptr<PlayerControl> value) : AudioPlayer(provider), control(std::move(value)) {
		CheckThread();
		std::scoped_lock lock(control->mutex);
		++control->created;
	}
	~SilentPlayer() override {
		CheckThread();
		std::scoped_lock lock(control->mutex);
		++control->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Media command bypassed cancellable playback"); }
	void PlayWithCancellation(int64_t start, int64_t count, std::stop_token const& stop) override {
		CheckThread();
		if (stop.stop_requested())
			return;
		current = start;
		end = start + count;
		playing = true;
		std::scoped_lock lock(control->mutex);
		control->starts.emplace_back(start, count);
	}
	void Stop() override {
		CheckThread();
		playing = false;
	}
	bool IsPlaying() override {
		CheckThread();
		return playing;
	}
	int64_t GetCurrentPosition() override {
		CheckThread();
		return current;
	}
	int64_t GetEndPosition() override {
		CheckThread();
		return end;
	}
	void SetEndPosition(int64_t value) override {
		CheckThread();
		end = value;
	}
	void SetVolume(double) override { CheckThread(); }
};

class MemoryRowClipboard final : public RowClipboard {
	subtitle_clipboard::Data data;

	public:
	int reads = 0, writes = 0;
	subtitle_clipboard::Data Read() override {
		++reads;
		return data;
	}
	void Write(subtitle_clipboard::Data const& value) override {
		data = value;
		++writes;
	}
	[[nodiscard]] subtitle_clipboard::Data const& Snapshot() const { return data; }
};

}
