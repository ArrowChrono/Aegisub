#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_attachment.h"
#include "ass_file.h"
#include <libaegisub/fs.h>
#include <libaegisub/string_utils.h>
#include <algorithm>
#include <ranges>
#include <stdexcept>
namespace aegisub::gacui {
bool SubtitleDocument::AttachFiles(std::vector<agi::fs::path> const& paths, std::string const& description) {
	if (!file || paths.empty())
		return false;
	std::vector<AssAttachment> prepared;
	prepared.reserve(paths.size());
	for (auto const& path : paths) {
		auto const extension = agi::util::strings::to_lower_copy(agi::fs::PathToString(path.extension()));
		auto group = extension == ".ttf" || extension == ".ttc" || extension == ".pfb" ? AssEntryGroup::FONT : AssEntryGroup::GRAPHIC;
		prepared.emplace_back(path, group);
	}
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	file->Attachments.reserve(file->Attachments.size() + prepared.size());
	for (auto& attachment : prepared)
		file->Attachments.push_back(std::move(attachment));
	RecordChange({}, AssFile::COMMIT_ATTACHMENT, description);
	return true;
}
bool SubtitleDocument::DeleteAttachments(std::vector<int> indices) {
	if (!file || indices.empty())
		return false;
	std::ranges::sort(indices);
	auto const duplicates = std::ranges::unique(indices);
	indices.erase(duplicates.begin(), duplicates.end());
	if (indices.front() < 0 || static_cast<std::size_t>(indices.back()) >= file->Attachments.size())
		throw std::out_of_range(_("Attachment selection is no longer valid"));
	RetireFontPreview();
	EnsureHistory();
	UpdateHistoryBookmark();
	for (auto index : indices | std::views::reverse)
		file->Attachments.erase(file->Attachments.begin() + index);
	RecordChange({}, AssFile::COMMIT_ATTACHMENT, _("remove attachment"));
	return true;
}
}
