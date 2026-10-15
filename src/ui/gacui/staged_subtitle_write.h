#pragma once

#include <libaegisub/fs_fwd.h>

#include <string>

class AssFile;

namespace aegisub::gacui {
struct StagedSubtitleWrite final {
	agi::fs::path const path;

	explicit StagedSubtitleWrite(agi::fs::path path);
	~StagedSubtitleWrite();
	StagedSubtitleWrite(StagedSubtitleWrite const&) = delete;
	StagedSubtitleWrite& operator=(StagedSubtitleWrite const&) = delete;

	void Write(AssFile const& file, agi::fs::path const& destination, std::string const& encoding, bool write_ui_state);
};
}
