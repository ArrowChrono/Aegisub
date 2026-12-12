#pragma once

#include <libaegisub/fs_fwd.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace agi {
class AudioProvider;
}

/// Project's UI-thread owner. Subscribers detach their borrowed provider during notification.
class AudioSourceSession {
	public:
	using Changed = std::function<void(agi::AudioProvider *, agi::fs::path const&)>;

	explicit AudioSourceSession(Changed changed);
	~AudioSourceSession();
	bool Open(std::unique_ptr<agi::AudioProvider> candidate, agi::fs::path const& path);
	void Close();
	[[nodiscard]] agi::AudioProvider *Get() const { return provider.get(); }
	[[nodiscard]] uint64_t Epoch() const { return epoch; }

	private:
	Changed changed;
	std::unique_ptr<agi::AudioProvider> provider;
	uint64_t epoch = 0;
	bool notifying = false;
	bool close_requested = false;
};
