#include "audio_analysis_session.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <stdexcept>
#include <utility>

AudioSourceSession::AudioSourceSession(Changed changed) : changed(std::move(changed)) {}
AudioSourceSession::~AudioSourceSession() = default;

bool AudioSourceSession::Open(std::unique_ptr<agi::AudioProvider> candidate, agi::fs::path const& path) {
	if (!candidate)
		return false;
	if (notifying)
		throw std::logic_error("Cannot replace audio during source notification");

	{
		// The old player's and displays' borrowed pointers remain valid until all
		// listeners have synchronously stopped reading and switched providers.
		auto previous = std::exchange(provider, std::move(candidate));
		++epoch;
		notifying = true;
		auto finish = agi::make_scope_exit([this] { notifying = false; });
		changed(provider.get(), path);
	}
	if (std::exchange(close_requested, false))
		Close();
	return true;
}

void AudioSourceSession::Close() {
	if (!provider)
		return;
	if (notifying) {
		// Opening the audio player can fail inside the provider signal.
		close_requested = true;
		return;
	}
	auto previous = std::move(provider);
	notifying = true;
	auto finish = agi::make_scope_exit([this] { notifying = false; });
	changed(nullptr, {});
}
