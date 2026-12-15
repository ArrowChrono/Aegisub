// Copyright (c) 2007, Niels Martin Hansen
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

/// @file audio_player_pulse.cpp
/// @brief PulseAudio-based audio output
/// @ingroup audio_output
///

#ifdef WITH_LIBPULSE
#include "include/aegisub/audio_player.h"

#include "audio_controller.h"
#include "utils.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/log.h>
#include <libaegisub/make_unique.h>

#include <libaegisub/scope_exit.h>

#include <cstdio>
#include <pulse/pulseaudio.h>
#include <atomic>

namespace {
class PulseAudioPlayer final : public AudioPlayer {
	std::atomic<float> volume{1.f};
	std::atomic<bool> is_playing{false};
	std::atomic<int64_t> end_frame{0};
	int64_t start_frame = 0;
	int64_t cur_frame = 0;
	unsigned long bpf = 0;
	bool stream_success = false;
	pa_threaded_mainloop *mainloop = nullptr; // pulseaudio mainloop handle
	pa_context *context = nullptr; // connection context

	pa_stream *stream = nullptr;

	pa_usec_t play_start_time; // timestamp when playback was started

	void Close();
	bool WaitForOperation(pa_operation *operation);

	/// Called by PA to notify about other context-related stuff
	static void pa_context_notify(pa_context *, void *data);
	/// Called by PA when a stream operation completes
	static void pa_stream_success(pa_stream *, int success, void *data);
	/// Called by PA to request more data written to stream
	static void pa_stream_write(pa_stream *p, size_t length, void *data);
	/// Called by PA to notify about other stream-related stuff
	static void pa_stream_notify(pa_stream *, void *data);

public:
	PulseAudioPlayer(agi::AudioProvider *provider);
	~PulseAudioPlayer();

	void Play(int64_t start,int64_t count);
	void Stop();
	bool IsPlaying() { return is_playing; }

	int64_t GetEndPosition() { return end_frame; }
	int64_t GetCurrentPosition();
	void SetEndPosition(int64_t pos);

	void SetVolume(double vol) { volume = vol; }
};

PulseAudioPlayer::PulseAudioPlayer(agi::AudioProvider *provider) : AudioPlayer(provider) {
	// Initialise a mainloop
	mainloop = pa_threaded_mainloop_new();
	if (!mainloop)
		throw AudioPlayerOpenError("Failed to initialise PulseAudio threaded mainloop object");

	if (pa_threaded_mainloop_start(mainloop) < 0) {
		pa_threaded_mainloop_free(mainloop);
		throw AudioPlayerOpenError("Failed to start PulseAudio mainloop");
	}
	auto cleanup = agi::make_scope_exit([this] { Close(); });
	pa_threaded_mainloop_lock(mainloop);
	auto unlock = agi::make_scope_exit([this] { pa_threaded_mainloop_unlock(mainloop); });
	context = pa_context_new(pa_threaded_mainloop_get_api(mainloop), "Aegisub");
	if (!context)
		throw AudioPlayerOpenError("Failed to create PulseAudio context");
	pa_context_set_state_callback(context, pa_context_notify, this);
	if (pa_context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0)
		throw AudioPlayerOpenError(pa_strerror(pa_context_errno(context)));
	while (pa_context_get_state(context) != PA_CONTEXT_READY) {
		if (!PA_CONTEXT_IS_GOOD(pa_context_get_state(context)))
			throw AudioPlayerOpenError(pa_strerror(pa_context_errno(context)));
		pa_threaded_mainloop_wait(mainloop);
	}

	// Set up stream
	bpf = /*provider->GetChannels() * provider->GetBytesPerSample()*/sizeof(int16_t);
	pa_sample_spec ss;
	ss.format = PA_SAMPLE_S16LE; // FIXME
	ss.rate = provider->GetSampleRate();
	ss.channels = /*provider->GetChannels()*/1;
	pa_channel_map map;
	pa_channel_map_init_auto(&map, ss.channels, PA_CHANNEL_MAP_DEFAULT);

	stream = pa_stream_new(context, "Sound", &ss, &map);
	if (!stream)
		throw AudioPlayerOpenError("PulseAudio could not create stream");
	pa_stream_set_state_callback(stream, pa_stream_notify, this);
	pa_stream_set_write_callback(stream, pa_stream_write, this);
	auto flags = static_cast<pa_stream_flags_t>(PA_STREAM_INTERPOLATE_TIMING | PA_STREAM_NOT_MONOTONOUS | PA_STREAM_AUTO_TIMING_UPDATE);
	if (pa_stream_connect_playback(stream, nullptr, nullptr, flags, nullptr, nullptr) < 0)
		throw AudioPlayerOpenError(pa_strerror(pa_context_errno(context)));
	while (pa_stream_get_state(stream) != PA_STREAM_READY) {
		if (!PA_STREAM_IS_GOOD(pa_stream_get_state(stream)) || !PA_CONTEXT_IS_GOOD(pa_context_get_state(context)))
			throw AudioPlayerOpenError(pa_strerror(pa_context_errno(context)));
		pa_threaded_mainloop_wait(mainloop);
	}
	cleanup.release();
}

PulseAudioPlayer::~PulseAudioPlayer() {
	Close();
}

void PulseAudioPlayer::Close() {
	// Join the callback thread before releasing any object it can reach.
	pa_threaded_mainloop_stop(mainloop);
	if (stream) {
		pa_stream_set_write_callback(stream, nullptr, nullptr);
		pa_stream_set_state_callback(stream, nullptr, nullptr);
		pa_stream_disconnect(stream);
		pa_stream_unref(stream);
	}
	if (context) {
		pa_context_set_state_callback(context, nullptr, nullptr);
		pa_context_disconnect(context);
		pa_context_unref(context);
	}
	pa_threaded_mainloop_free(mainloop);
}

// Called with the mainloop locked. A disconnect cancels pending operations
// without necessarily invoking their success callbacks.
bool PulseAudioPlayer::WaitForOperation(pa_operation *operation) {
	if (!operation) return false;
	auto release = agi::make_scope_exit([&] { pa_operation_unref(operation); });
	stream_success = false;
	while (pa_operation_get_state(operation) == PA_OPERATION_RUNNING) {
		if (!PA_STREAM_IS_GOOD(pa_stream_get_state(stream)) || !PA_CONTEXT_IS_GOOD(pa_context_get_state(context))) {
			pa_operation_cancel(operation);
			return false;
		}
		pa_threaded_mainloop_wait(mainloop);
	}
	return stream_success;
}

void PulseAudioPlayer::Play(int64_t start, int64_t count) {
	Stop();
	pa_threaded_mainloop_lock(mainloop);
	auto unlock = agi::make_scope_exit([this] { pa_threaded_mainloop_unlock(mainloop); });
	start_frame = cur_frame = start;
	end_frame = start + count;
	play_start_time = 0;
	pa_stream_get_time(stream, &play_start_time);
	auto writable = pa_stream_writable_size(stream);
	if (writable == static_cast<size_t>(-1)) {
		LOG_E("audio/player/pulse") << pa_strerror(pa_context_errno(context));
		return;
	}
	is_playing = true;
	if (writable) pa_stream_write(stream, writable, this);
	if (!WaitForOperation(pa_stream_trigger(stream, pa_stream_success, this))) {
		is_playing = false;
		LOG_E("audio/player/pulse") << "Error triggering stream: " << pa_strerror(pa_context_errno(context));
	}
}

void PulseAudioPlayer::Stop() {
	pa_threaded_mainloop_lock(mainloop);
	auto unlock = agi::make_scope_exit([this] { pa_threaded_mainloop_unlock(mainloop); });
	if (!is_playing.exchange(false)) return;
	start_frame = cur_frame = 0;
	end_frame = 0;
	if (!WaitForOperation(pa_stream_flush(stream, pa_stream_success, this)))
		LOG_E("audio/player/pulse") << "Error flushing stream: " << pa_strerror(pa_context_errno(context));
}

void PulseAudioPlayer::SetEndPosition(int64_t pos) {
	end_frame = pos;
}

int64_t PulseAudioPlayer::GetCurrentPosition() {
	pa_threaded_mainloop_lock(mainloop);
	auto unlock = agi::make_scope_exit([this] { pa_threaded_mainloop_unlock(mainloop); });
	if (!is_playing) return 0;
	pa_usec_t now;
	if (pa_stream_get_time(stream, &now) < 0 || now < play_start_time) return start_frame;
	return start_frame + (now - play_start_time) * provider->GetSampleRate() / 1000000;
}

/// @brief Called by PA to notify about other context-related stuff
void PulseAudioPlayer::pa_context_notify(pa_context *, void *data) {
	pa_threaded_mainloop_signal(static_cast<PulseAudioPlayer *>(data)->mainloop, 0);
}

/// @brief Called by PA when an operation completes
void PulseAudioPlayer::pa_stream_success(pa_stream *, int success, void *data) {
	auto *thread = static_cast<PulseAudioPlayer *>(data);
	thread->stream_success = success != 0;
	pa_threaded_mainloop_signal(thread->mainloop, 0);
}

/// @brief Called by PA to request more data (and other things?)
void PulseAudioPlayer::pa_stream_write(pa_stream *p, size_t length, void *data) {
	auto *thread = static_cast<PulseAudioPlayer *>(data);
	auto const end = thread->end_frame.load();
	if (!thread->is_playing) return;

	if (thread->cur_frame >= end + thread->provider->GetSampleRate()) {
		// More than a second past end of stream
		thread->is_playing = false;
		if (auto *op = pa_stream_drain(p, nullptr, nullptr)) pa_operation_unref(op);
		return;

	} else if (thread->cur_frame >= end) {
		// Past end of stream, but not a full second, add some silence
		void *buf = calloc(length, 1);
		::pa_stream_write(p, buf, length, free, 0, PA_SEEK_RELATIVE);
		thread->cur_frame += length / thread->bpf;
		return;
	}

	unsigned long bpf = thread->bpf;
	unsigned long frames = length / thread->bpf;
	auto maxframes = static_cast<size_t>(end - thread->cur_frame);
	if (frames > maxframes) frames = maxframes;
	void *buf = malloc(frames * bpf);
	thread->provider->GetInt16MonoAudioWithVolume(reinterpret_cast<int16_t*>(buf), thread->cur_frame, frames, thread->volume);
	::pa_stream_write(p, buf, frames*bpf, free, 0, PA_SEEK_RELATIVE);
	thread->cur_frame += frames;
}

/// @brief Called by PA to notify about other stuff
void PulseAudioPlayer::pa_stream_notify(pa_stream *, void *data) {
	pa_threaded_mainloop_signal(static_cast<PulseAudioPlayer *>(data)->mainloop, 0);
}
}

std::unique_ptr<AudioPlayer> CreatePulseAudioPlayer(agi::AudioProvider *provider, AudioPlayerHost const&) {
	return agi::make_unique<PulseAudioPlayer>(provider);
}
#endif // WITH_LIBPULSE
