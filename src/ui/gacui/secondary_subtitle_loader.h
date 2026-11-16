#pragma once

#include "subtitle_loader.h"
#include "secondary_subtitle_packet_stream.h"

#include <libaegisub/fs.h>

#include <optional>
#include <string>

namespace aegisub::gacui {
namespace smoke {
class EntryReloadRaceProbe;
}

[[nodiscard]] bool IsAdvancedSecondarySubtitlePath(agi::fs::path const& filename);

struct SecondarySubtitleSelection {
	std::optional<std::uint64_t> track_number;
	std::optional<int> vobsub_track_index;
	// Persisted selections must match both fields before they can be replayed.
	std::string expected_file_identity;
	std::string expected_codec_id;
};

struct SecondarySubtitleLoadResult {
	std::shared_ptr<SubtitleDocument> document;
	std::shared_ptr<const SecondarySubtitlePacketStream> bitmap;
	agi::fs::path path;
	std::string track_label;
	std::string codec_id;
	std::string file_identity;
	std::optional<std::uint64_t> track_number;
	std::optional<int> vobsub_track_index;
	std::exception_ptr error;
	bool cancelled = false;
};

class SecondarySubtitleLoader {
	friend class smoke::EntryReloadRaceProbe;
	struct State;
	std::shared_ptr<State> state;
	std::jthread worker;

	public:
	using Completion = std::function<void(SecondarySubtitleLoadResult)>;
	using ChoiceSinkFactory = SubtitleLoader::ChoiceSinkFactory;
	using RunnerFactory = SubtitleLoader::RunnerFactory;

	SecondarySubtitleLoader();
	~SecondarySubtitleLoader();
	SecondarySubtitleLoader(SecondarySubtitleLoader const&) = delete;
	SecondarySubtitleLoader& operator=(SecondarySubtitleLoader const&) = delete;

	void Start(agi::fs::path filename, Completion completion, SubtitleImportSettings settings = {}, ChoiceSinkFactory choices = {}, RunnerFactory runners = {}, SecondarySubtitleSelection selection = {});
	void Cancel();
	void CancelAndWait();
	[[nodiscard]] bool IsLoading() const;
};

}
