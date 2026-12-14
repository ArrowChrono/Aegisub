#pragma once

#include "../font_collector_core.h"

#include <libaegisub/fs.h>
#include <wx/file.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include <optional>

class WxZipArchiveWriter final : public FontCollectionArchiveWriter {
	// Outlive both streams, including when constructing the ZIP stream throws.
	struct TemporaryFile {
		agi::fs::path path;
		wxFile file;

		explicit TemporaryFile(agi::fs::path const& directory)
			: path(directory / agi::fs::UniquePath(".aegisub-zip-%%%%%%%%%%%%%%%%.tmp")) {
			if (!file.Create(path.wstring())) path.clear();
		}

		~TemporaryFile() {
			if (path.empty()) return;
			file.Close();
			std::error_code ignored;
			std::filesystem::remove(path, ignored);
		}
	};

	agi::fs::path destination;
	TemporaryFile temporary;
	wxFileOutputStream out;
	std::optional<wxZipOutputStream> zip;

	public:
	explicit WxZipArchiveWriter(agi::fs::path const& destination)
		: destination(destination), temporary(destination.parent_path()), out(temporary.file) {
		if (temporary.file.IsOpened()) zip.emplace(out);
	}

	[[nodiscard]] bool IsOk() const override {
		return zip && out.IsOk() && zip->IsOk();
	}

	bool AddFile(agi::fs::path const& source, agi::fs::path const& name) override {
		wxFFileInputStream in(source.wstring());
		if (!in.IsOk() || !zip->PutNextEntry(name.wstring())) return false;
		zip->Write(in);
		return IsOk() && in.GetLastError() != wxSTREAM_READ_ERROR;
	}

	bool AddMemory(agi::fs::path const& name, std::span<char const> data) override {
		if (!zip->PutNextEntry(name.wstring())) return false;
		zip->Write(data.data(), data.size());
		return IsOk();
	}

	bool Finish() override {
		if (!zip->Close() || !out.IsOk()) return false;
		zip.reset();
		if (!temporary.file.Flush() || !temporary.file.Close()) return false;
		agi::fs::Rename(temporary.path, destination);
		temporary.path.clear();
		return true;
	}
};
