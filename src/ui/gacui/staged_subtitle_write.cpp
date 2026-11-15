#include "staged_subtitle_write.h"
#include "translation_service.h"

#include "ass_io_core.h"
#include "subtitle_format.h"

#include <libaegisub/exception.h>
#include <libaegisub/file_mapping.h>
#include <libaegisub/fs.h>
#include <libaegisub/vfr.h>

#include <unicode/utf8.h>

#include <filesystem>
#include <system_error>
#include <utility>

namespace aegisub::gacui {
StagedSubtitleWrite::StagedSubtitleWrite(agi::fs::path path)
	: path(std::move(path)) {}

StagedSubtitleWrite::~StagedSubtitleWrite() {
	std::error_code error;
	std::filesystem::remove(path, error);
}

void StagedSubtitleWrite::Write(AssFile const& file, agi::fs::path const& destination, std::string const& encoding, bool write_ui_state) {
	AssWriteOptions options;
	options.write_project_garbage = true;
	options.write_ui_state = write_ui_state;
	options.write_secondary_subtitles_reference = write_ui_state;
	options.write_extradata = true;
	if (agi::fs::HasExtension(destination, "ass"))
		WriteAssFileForCore(&file, path, agi::vfr::Framerate(), "UTF-8", options);
	else
		SubtitleFormat::GetWriter(destination)->WriteFile(&file, path, {}, encoding);
	if (agi::fs::HasExtension(destination, "ass")) {
		agi::read_file_mapping output(path);
		std::size_t offset = 0;
		while (offset < output.size()) {
			UChar32 character;
			U8_NEXT(output.read(), offset, output.size(), character);
			if (character <= 0)
				throw agi::InvalidInputException(_("Subtitle text must be valid UTF-8 without NUL characters"));
		}
	}
}
}
