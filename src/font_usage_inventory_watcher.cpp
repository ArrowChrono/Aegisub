#include "font_usage_inventory_watcher.h"

#include <libaegisub/fs.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <utility>

namespace {
agi::fs::path Absolute(agi::fs::path const& path) {
	if (path.is_absolute()) return path.lexically_normal();
	std::error_code error;
	auto result = std::filesystem::absolute(path, error);
	return (error ? path : result).lexically_normal();
}

std::string Key(agi::fs::path const& path) {
	auto normalized = Absolute(path);
#ifdef _WIN32
	auto wide = normalized.native();
	std::ranges::transform(wide, wide.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
	normalized = wide;
#endif
	auto key = agi::fs::PathToGenericString(normalized);
	while (key.size() > agi::fs::PathToGenericString(normalized.root_path()).size() && key.back() == '/') key.pop_back();
	return key;
}

bool SameOrBelow(agi::fs::path const& path, agi::fs::path const& root) {
	auto child = Key(path);
	auto parent = Key(root);
	return child == parent || (child.size() > parent.size() && child.starts_with(parent) &&
							   (parent.back() == '/' || child[parent.size()] == '/'));
}

}

FontUsageInventoryWatcher::FontUsageInventoryWatcher(std::function<void()> changed, std::function<void(std::string const&)> error)
	: changed(std::move(changed)), error(std::move(error)) {}

FontUsageInventoryWatcher::~FontUsageInventoryWatcher() { Stop(); }

void FontUsageInventoryWatcher::SetSources(file_watch::Paths const& inputs, bool recurse) {
	Stop();
	recursive = recurse;
	for (auto const& path : inputs) sources.push_back(Absolute(path));
	UpdateSubscription();
}

bool FontUsageInventoryWatcher::UpdateDirectories(file_watch::Paths const& directories) {
	if (subscription && available && has_directory_plan && discovered_directories == directories) return false;
	discovered_directories = directories;
	has_directory_plan = true;
	return UpdateSubscription();
}

bool FontUsageInventoryWatcher::UpdateSubscription() {
	if (sources.empty()) return false;
	file_watch::Request request{.inventory = true};
	for (auto const& source : sources) {
		std::error_code ec;
		if (!std::filesystem::is_directory(source, ec)) {
			request.files.push_back(source);
			continue;
		}
		request.directories.push_back(source);
#ifdef _WIN32
		if (recursive && source != source.root_path()) request.trees.push_back(source);
#endif
		// Scan owns enumeration and link exclusion. Its ancestor hints are
		// already covered by the service and must not match unrelated siblings.
		if (recursive)
			for (auto const& path : discovered_directories)
				if (SameOrBelow(path, source) && Key(path) != Key(source)) request.directories.push_back(path);
	}
	try {
		if (subscription) return subscription.Update(std::move(request));
		subscription = file_watch::Subscribe(std::move(request), [this](file_watch::Notice const& event) {
			available = !event.unavailable;
			if (!event.diagnostic.empty() && error) error(event.diagnostic);
			if (event.dirty && changed) changed();
		});
		available = true;
		return true;
	}
	catch (std::exception const& e) {
		subscription.Cancel();
		available = false;
		if (error) error(e.what());
		return false;
	}
}

void FontUsageInventoryWatcher::Stop() {
	subscription.Cancel();
	discovered_directories.clear();
	sources.clear();
	has_directory_plan = false;
	available = true;
}
