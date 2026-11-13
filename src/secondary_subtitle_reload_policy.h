#pragma once

#include <libaegisub/fs_fwd.h>

#include <cstdint>
#include <string>

enum class SecondarySubtitleExternalReloadAction {
	ReleaseProvider,
	ReloadInPlace,
	RebuildProvider
};

SecondarySubtitleExternalReloadAction PlanSecondarySubtitleExternalReload(
	bool active,
	bool has_provider,
	bool supports_in_place_reload) noexcept;

agi::fs::path ResolveSecondarySubtitleStyleCatalogWatchPath(
	bool is_external_source,
	bool is_srt,
	std::string const& catalog_name);

class SecondarySubtitleWatchState final {
	std::uint64_t generation = 0;
	bool pending = false;

	public:
	std::uint64_t SelectSource() noexcept;
	bool MarkChanged(std::uint64_t event_generation) noexcept;
	bool TryConsume(std::uint64_t event_generation, bool ready) noexcept;

	[[nodiscard]] std::uint64_t Generation() const noexcept { return generation; }
	[[nodiscard]] bool Pending() const noexcept { return pending; }
};
