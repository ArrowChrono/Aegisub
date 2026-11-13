#include "secondary_subtitle_reload_policy.h"

#include "ass_style_storage.h"

SecondarySubtitleExternalReloadAction PlanSecondarySubtitleExternalReload(
	bool active,
	bool has_provider,
	bool supports_in_place_reload) noexcept {
	if (!active)
		return SecondarySubtitleExternalReloadAction::ReleaseProvider;
	if (has_provider && supports_in_place_reload)
		return SecondarySubtitleExternalReloadAction::ReloadInPlace;
	return SecondarySubtitleExternalReloadAction::RebuildProvider;
}

std::uint64_t SecondarySubtitleWatchState::SelectSource() noexcept {
	++generation;
	pending = false;
	return generation;
}

bool SecondarySubtitleWatchState::MarkChanged(std::uint64_t event_generation) noexcept {
	if (event_generation != generation)
		return false;
	pending = true;
	return true;
}

bool SecondarySubtitleWatchState::TryConsume(std::uint64_t event_generation, bool ready) noexcept {
	if (event_generation != generation || !pending || !ready)
		return false;
	pending = false;
	return true;
}
agi::fs::path ResolveSecondarySubtitleStyleCatalogWatchPath(
	bool is_external_source,
	bool is_srt,
	std::string const& catalog_name) {
	if (!is_external_source || !is_srt)
		return {};
	return AssStyleStorage::GetCatalogPath(catalog_name);
}
