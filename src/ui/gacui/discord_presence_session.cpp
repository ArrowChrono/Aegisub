#include "discord_presence_session.h"
#include "translation_service.h"

#include <utility>

#ifdef WITH_DISCORD_PRESENCE
#include "discord_presence_client.h"
#include "discord_presence_model.h"
#include "options.h"
#include "subtitle_document.h"
#include "ui_timer.h"

#include <libaegisub/signal.h>

#include <vector>
#endif

namespace aegisub::gacui {

struct DiscordPresenceSession::Impl {
#ifdef WITH_DISCORD_PRESENCE
	SubtitleDocument& document;
	discord_presence::Model model{discord_presence::Model::Clock::now()};
	std::unique_ptr<discord_presence::Client> client;
	std::unique_ptr<UiTimer> timer;
	std::vector<agi::signal::Connection> connections;
	std::string endpoint;
	AssFile const *tracked_document = nullptr;
	bool preserve_replacement = false;
	bool stopped = false;

	[[nodiscard]] discord_presence::Model::SessionId SessionId() const {
		return reinterpret_cast<discord_presence::Model::SessionId>(&document);
	}

	Impl(SubtitleDocument& document, std::shared_ptr<UiTimerHost> timers, std::string endpoint)
		: document(document), endpoint(std::move(endpoint)) {
		if (!timers)
			timers = GetUiTimerHost();
		if (timers)
			timer = timers->CreateTimer([this] { Update(); });
		connections.emplace_back(document.AddContentChangedListener([this] { RefreshDocument(true); }));
		connections.emplace_back(document.AddFileSavedListener([this] { RefreshDocument(false); }));
		for (auto const *option : {"Discord/Enabled", "Discord/Application ID", "Discord/Application Name", "Discord/Large Image Key"})
			connections.emplace_back(OPT_SUB(option, [this] { Update(); }));
		RefreshDocument(true);
	}

	void RefreshDocument(bool detect_replacement) {
		if (stopped)
			return;
		auto const *file = document.ReadOnlyFile();
		if (file) {
			bool const new_session = detect_replacement && file != tracked_document && !preserve_replacement;
			model.UpdateDocument(SessionId(), document.Path(), new_session, discord_presence::Model::WallClock::now());
		}
		else
			model.Remove(SessionId());
		tracked_document = file;
		Update();
	}

	void ClearClient() {
		if (client) {
			client->Update(std::nullopt, std::nullopt);
			client.reset();
		}
	}

	void Update() {
		if (stopped)
			return;
		auto const application_id = OPT_GET("Discord/Enabled")->GetBool()
										? discord_presence::ParseApplicationId(OPT_GET("Discord/Application ID")->GetString())
										: std::nullopt;
		auto activity = model.GetActivity(OPT_GET("Discord/Application Name")->GetString(), discord_presence::Model::Clock::now());
		if (!application_id || !activity) {
			if (timer)
				timer->Stop();
			ClearClient();
			return;
		}
		if (!client)
			client = std::make_unique<discord_presence::Client>(endpoint);
		if (timer && !timer->IsRunning())
			timer->StartRepeating(1000);
		activity->large_image = OPT_GET("Discord/Large Image Key")->GetString();
		client->Update(application_id, std::move(activity));
	}

	void Activate() {
		if (stopped)
			return;
		model.Activate(SessionId());
		Update();
	}

	void Shutdown() {
		if (stopped)
			return;
		stopped = true;
		if (timer)
			timer->Stop();
		connections.clear();
		model.Remove(SessionId());
		ClearClient();
	}

	[[nodiscard]] std::string GetStatus() const {
		if (stopped || !OPT_GET("Discord/Enabled")->GetBool())
			return _("Disconnected");
		if (!discord_presence::ParseApplicationId(OPT_GET("Discord/Application ID")->GetString()))
			return _("Enter a valid Discord Application ID");
		return client ? _(client->GetStatus()) : _("Waiting for a subtitle session");
	}
#else
	Impl(SubtitleDocument&, std::shared_ptr<UiTimerHost>, std::string) {}
	void Activate() {}
	void Shutdown() {}
	[[nodiscard]] std::string GetStatus() const { return _("Unavailable"); }
#endif
};

DiscordPresenceSession::DiscordPresenceSession(SubtitleDocument& document, std::shared_ptr<UiTimerHost> timers, std::string endpoint)
	: impl(std::make_unique<Impl>(document, std::move(timers), std::move(endpoint))) {}

DiscordPresenceSession::~DiscordPresenceSession() { Shutdown(); }

void DiscordPresenceSession::SetPreserveDocumentReplacement(bool preserve) {
#ifdef WITH_DISCORD_PRESENCE
	impl->preserve_replacement = preserve;
#else
	(void)preserve;
#endif
}

void DiscordPresenceSession::Activate() { impl->Activate(); }
void DiscordPresenceSession::Shutdown() { impl->Shutdown(); }
std::string DiscordPresenceSession::GetStatus() const { return impl->GetStatus(); }

}
