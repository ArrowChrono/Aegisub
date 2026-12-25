#include "theme_service.h"
#include <libaegisub/option.h>
#include <libaegisub/scope_exit.h>
#include <stdexcept>
#include <libaegisub/option_value.h>
namespace aegisub::theme {
ThemeService::ThemeService(agi::Options& options, ThemeTone tone, bool high_contrast, SystemColorInputs system, agi::fs::path path) : directory(std::move(path)), inputs{.tone = tone, .high_contrast = high_contrast, .system = system, .options = options}, current(Resolve()) {
	auto subscribe = [&](std::string const& key) { subscriptions.emplace_back(options.Get(key)->Subscribe([this] { Refresh(); })); };
	if (files) {
		for (auto tone : {ThemeTone::Light, ThemeTone::Dark})
			subscriptions.emplace_back(options.Get(tone == ThemeTone::Dark ? "App/Dark Theme" : "App/Light Theme")->Subscribe([this, tone] {
				if (inputs.tone == tone) Refresh();
			}));
	}
	auto const& keys = ColorSchemeKeyTable();
	for (auto const& key : keys.paired) {
		for (auto tone : {ThemeTone::Light, ThemeTone::Dark})
			subscriptions.emplace_back(options.Get(key.For(tone))->Subscribe([this, tone, name = key.light] {
				if (inputs.tone != tone || inputs.high_contrast) return;
				if (inputs.file && (inputs.file->Custom() || inputs.file->values.contains(name))) return;
				Refresh();
			}));
	}
	for (auto const& scheme : current.audio.schemes)
		for (auto state : {"/UI/", "/UI Focused/"})
			for (auto key : {"Light", "Dark", "Selection"}) subscribe("Colour/Schemes/" + scheme + state + key);
	for (auto const& key : keys.shared) subscribe(key);
	for (auto const& key : keys.typography) subscribe(key);
}
ResolvedTheme ThemeService::Resolve() {
	if (!directory.empty()) {
		if (!files) files.emplace(directory, &inputs.options);
		auto const& selected = inputs.options.Get(inputs.tone == ThemeTone::Dark ? "App/Dark Theme" : "App/Light Theme")->GetString();
		inputs.file = &files->Select(selected, inputs.tone);
	}
	return ResolveTheme(inputs);
}
void ThemeService::ReloadFiles() {
	if (directory.empty()) return;
	ThemeFiles refreshed(directory, &inputs.options);
	auto const& name = inputs.options.Get(inputs.tone == ThemeTone::Dark ? "App/Dark Theme" : "App/Light Theme")->GetString();
	auto& next = refreshed.Select(name, inputs.tone);
	bool const changed = !inputs.file || next.name != inputs.file->name || next.values != inputs.file->values;
	files.emplace(std::move(refreshed));
	inputs.file = &next; // Moving the catalog preserves references to its map entries.
	if (changed) Refresh();
}
ThemeSubscription ThemeService::Subscribe(Domain domains, Callback callback) {
	return collect_listeners.Connect([domains, listener = std::make_shared<Callback>(std::move(callback))](Listeners& listeners, Domain changed) {
		if (static_cast<unsigned>(domains) & static_cast<unsigned>(changed)) listeners.emplace_back(listener);
	});
}
void ThemeService::RefreshSystemColors(ThemeTone tone, bool high_contrast, SystemColorInputs system) {
	inputs.tone = tone;
	inputs.high_contrast = high_contrast;
	inputs.system = system;
	Refresh();
}
void ThemeService::ScopedBatch::Commit() {
	if (!owner) throw std::logic_error("Theme batch already committed");
	auto& service = *std::exchange(owner, nullptr);
	if (!--service.depth && service.pending) service.Refresh();
}

void ThemeService::Refresh() {
	pending = true;
	if (depth || publishing) return;
	publishing = true;
	auto finish = agi::make_scope_exit([this] { publishing = false; });
	for (unsigned pass = 0; pending; ++pass) {
		if (pass == 16) throw std::runtime_error("Theme callbacks did not converge");
		auto next = Resolve();
		pending = false;
		auto changes = Changes(current, next);
		if (changes != Domain::None) {
			next.revision = current.revision + 1;
			current = std::move(next);
		}
		else if (retry_notification == Domain::None) break;
		// Some listeners may have missed the last publication if a callback threw.
		retry_notification = retry_notification | changes;
		auto retry = agi::make_scope_exit([this] { pending = true; });
		Listeners listeners;
		collect_listeners(listeners, retry_notification);
		for (auto const& weak : listeners)
			if (auto listener = weak.lock()) (*listener)();
		retry_notification = Domain::None;
		retry.release();
	}
}
}
