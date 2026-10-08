#include "subtitle_document.h"
#include "ass_file.h"

namespace aegisub::gacui {
void SubtitleDocument::SetExportPreferences(std::string filters, std::optional<std::string> encoding) {
	if (!file)
		return;
	file->Properties.export_filters = std::move(filters);
	if (encoding)
		file->Properties.export_encoding = std::move(*encoding);
}
}
