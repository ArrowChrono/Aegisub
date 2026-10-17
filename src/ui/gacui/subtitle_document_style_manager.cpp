#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "ass_style_resolution.h"
#include <algorithm>
#include <memory>

namespace aegisub::gacui {
std::vector<AssStyle> SubtitleDocument::StyleManagerStyles() const {
	std::vector<AssStyle> result;
	if (file)
		for (auto const& style : file->Styles)
			result.push_back(style);
	return result;
}
bool SubtitleDocument::ApplyStyleManagerStyles(std::vector<AssStyle> styles, std::string const& description) {
	if (!file)
		return false;
	RetireFontPreview();
	auto original = StyleManagerStyles();
	for (auto& style : styles)
		style.UpdateData();
	if (std::ranges::equal(original, styles, [](auto const& a, auto const& b) { return a.GetEntryData() == b.GetEntryData(); }))
		return false;
	std::vector<std::unique_ptr<AssStyle>> prepared;
	prepared.reserve(styles.size());
	for (auto const& style : styles)
		prepared.push_back(std::make_unique<AssStyle>(style));
	EnsureHistory();
	UpdateHistoryBookmark();
	file->Styles.clear_and_dispose([](AssStyle *style) { delete style; });
	for (auto& style : prepared)
		file->Styles.push_back(*style.release());
	RecordChange({}, AssFile::COMMIT_STYLES, description);
	return true;
}
std::string SubtitleDocument::StyleManagerCleanPreview() const {
	if (!file)
		return {};
	auto plan = ass_style_resolution::BuildStyleCleanPlan(ass_style_resolution::BuildStyleResolutionGraph(*file));
	return plan.empty() ? std::string{} : ass_style_resolution::BuildStyleCleanPreview(plan);
}
bool SubtitleDocument::CleanStyleManagerStyles(presentation::Revision expected_revision) {
	if (!file || revision != expected_revision)
		return false;
	RetireFontPreview();
	auto plan = ass_style_resolution::BuildStyleCleanPlan(ass_style_resolution::BuildStyleResolutionGraph(*file));
	if (plan.empty())
		return false;
	EnsureHistory();
	UpdateHistoryBookmark();
	ass_style_resolution::ApplyStyleCleanPlan(plan);
	RecordChange({}, AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_FULL, _("style clean"));
	return true;
}
std::string SubtitleDocument::StyleManagerCatalog() const { return file ? file->Properties.style_storage : std::string{}; }
void SubtitleDocument::SetStyleManagerCatalog(std::string catalog) {
	if (file)
		file->Properties.style_storage = std::move(catalog);
}
}
