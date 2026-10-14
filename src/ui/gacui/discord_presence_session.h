#pragma once

#include <memory>
#include <string>

class UiTimerHost;

namespace aegisub::gacui {

class SubtitleDocument;

class DiscordPresenceSession {
	struct Impl;
	std::unique_ptr<Impl> impl;

	public:
	DiscordPresenceSession(SubtitleDocument& document, std::shared_ptr<UiTimerHost> timers, std::string endpoint = {});
	~DiscordPresenceSession();
	DiscordPresenceSession(DiscordPresenceSession const&) = delete;
	DiscordPresenceSession& operator=(DiscordPresenceSession const&) = delete;
	void SetPreserveDocumentReplacement(bool preserve);
	void Activate();
	void Shutdown();
	[[nodiscard]] std::string GetStatus() const;
};

}
