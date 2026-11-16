#pragma once

#include <libaegisub/signal.h>

#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

class UiTimer;
class UiTimerHost;
class WatchedFile;
namespace agi {
class InteractionSink;
}

namespace aegisub::gacui {
namespace smoke {
class EntryReloadRaceProbe;
}
class SubtitleDocument;

class ExternalFileChanges final {
	friend class smoke::EntryReloadRaceProbe;
	struct State;
	std::shared_ptr<State> state;
	SubtitleDocument& document;
	std::shared_ptr<agi::InteractionSink> interactions;
	std::function<bool()> ready;
	std::function<bool()> dirty;
	std::function<void()> reload;
	std::function<void(std::string const&)> status;
	std::unique_ptr<WatchedFile> watcher;
	std::unique_ptr<UiTimer> timer;
	std::vector<agi::signal::Connection> connections;
	std::jthread worker;
	void ApplyOption();
	void SyncTarget(bool saved = false);
	void Tick();
	void Scan();
	void Process();
	[[nodiscard]] bool ScanMatchesChangedFile() const;
	bool ConfirmOverwrite(bool exists);

	public:
	ExternalFileChanges(SubtitleDocument& document, std::shared_ptr<UiTimerHost> timers,
						std::shared_ptr<agi::InteractionSink> interactions, std::function<bool()> ready,
						std::function<bool()> dirty, std::function<void()> reload,
						std::function<void(std::string const&)> status = {});
	~ExternalFileChanges();
	ExternalFileChanges(ExternalFileChanges const&) = delete;
	ExternalFileChanges& operator=(ExternalFileChanges const&) = delete;
};
}
