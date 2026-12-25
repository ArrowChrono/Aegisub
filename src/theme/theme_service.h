#pragma once
#include "theme_palette.h"
#include "theme_file.h"
#include <libaegisub/signal.h>
#include <functional>
#include <memory>
#include <utility>

namespace aegisub::theme {
using ThemeSubscription = agi::signal::Connection;
class ThemeService {
	agi::fs::path directory;
	std::optional<ThemeFiles> files;
	ThemeResolveInputs inputs;
	ResolvedTheme Resolve();
	ResolvedTheme current;
	using Callback = std::function<void()>;
	using Listeners = std::vector<std::weak_ptr<Callback>>;
	agi::signal::Signal<Listeners&, Domain> collect_listeners;
	std::vector<ThemeSubscription> subscriptions;
	unsigned depth = 0;
	bool pending = false;
	bool publishing = false;
	Domain retry_notification = Domain::None;
	void Refresh();

	public:
	ThemeService(agi::Options& options, ThemeTone tone, bool high_contrast, SystemColorInputs system, agi::fs::path directory = {});
	void ReloadFiles();
	ResolvedTheme const& Current() const { return current; }
	void RefreshSystemColors(ThemeTone tone, bool high_contrast, SystemColorInputs system);
	ThemeSubscription Subscribe(Domain domains, Callback callback);
	ThemeSubscription Subscribe(Callback callback) { return Subscribe(Domain::All, std::move(callback)); }
	class ScopedBatch {
		ThemeService *owner;

		public:
		explicit ScopedBatch(ThemeService& service) : owner(&service) { ++service.depth; }
		ScopedBatch(ScopedBatch const&) = delete;
		ScopedBatch& operator=(ScopedBatch const&) = delete;
		~ScopedBatch() { if (owner) --owner->depth; }
		void Commit();
	};
};
}
