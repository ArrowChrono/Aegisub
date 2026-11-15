#include "secondary_subtitle_loader.h"

#include "mkv_wrap.h"
#include "pgs_sup_packet_stream.h"
#include "secondary_subtitle_decoder.h"
#include "track_choice.h"
#include "translation_service.h"
#include "vobsub_packet_stream.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {
void CheckCancelled(std::stop_token const& stop) {
	if (stop.stop_requested())
		throw agi::UserCancelException("Secondary subtitle loading cancelled");
}

void RequireDecoder(std::string const& codec) {
	if (!secondary_subtitle_decoder::IsAvailable(codec))
		throw agi::EnvironmentError(_("No decoder plugin is available for the selected bitmap subtitle format"));
}

int Choose(std::vector<std::string> const& labels, std::shared_ptr<agi::SingleChoiceInteractionSink> const& sink, std::stop_token const& stop, bool vobsub, int default_choice = 0) {
	CheckCancelled(stop);
	if (labels.empty())
		throw agi::InvalidInputException(_("No supported subtitle tracks were found"));
	if (labels.size() == 1)
		return 0;
	auto request = aegisub::track_choice::BuildRequest(aegisub::track_choice::DialogKind::Subtitle, labels, true);
	if (vobsub) {
		request.title = _("Multiple VobSub tracks found");
		request.message = _("Choose which VobSub track to load into the secondary subtitle strip:");
		request.request_id = "vobsub.track_choice.secondary";
	}
	request.default_choice = default_choice;
	auto const answer = sink ? sink->RequestSingleChoice(request) : std::nullopt;
	CheckCancelled(stop);
	auto selected = aegisub::track_choice::ResolveSelection(labels.size(), answer);
	if (!selected)
		throw agi::UserCancelException("Secondary subtitle track selection cancelled");
	return *selected;
}

std::string VobSubLabel(VobSubTrackInfo const& track) {
	auto label = std::to_string(track.index) + " (" + track.language + ")";
	if (!track.name.empty())
		label += ": " + track.name;
	if (track.is_default)
		label += " [" + _("default") + "]";
	return label;
}

void LoadSource(SecondarySubtitleLoadResult& result, SubtitleImportSettings settings, std::shared_ptr<agi::SingleChoiceInteractionSink> const& choices, std::shared_ptr<agi::BackgroundRunnerFactory> const& runners, SecondarySubtitleSelection const& selection, std::stop_token const& stop) {
	CheckCancelled(stop);
	if (IsPgsSupSubtitlePath(result.path)) {
		RequireDecoder(kSecondarySubtitleCodecHdmvPgs);
		result.bitmap = std::make_shared<SecondarySubtitlePacketStream>(ReadPgsSupPacketStream(result.path, stop));
	}
	else if (IsVobSubIndexPath(result.path)) {
		RequireDecoder(kSecondarySubtitleCodecDvdSubtitle);
		auto const index = ReadVobSubIndex(result.path, stop);
		std::vector<std::string> labels;
		int default_choice = 0;
		for (auto const& track : index.tracks) {
			if (track.index == index.default_track_index)
				default_choice = static_cast<int>(labels.size());
			labels.push_back(VobSubLabel(track));
		}
		auto selected = index.tracks.end();
		if (selection.vobsub_track_index) {
			selected = std::ranges::find_if(index.tracks, [&](auto const& track) { return track.index == *selection.vobsub_track_index; });
			if (selected == index.tracks.end())
				throw agi::InvalidInputException(_("The selected VobSub subtitle track is unavailable"));
		}
		else {
			auto const ordinal = Choose(labels, choices, stop, true, default_choice);
			selected = index.tracks.begin() + ordinal;
		}
		CheckCancelled(stop);
		result.vobsub_track_index = selected->index;
		result.track_label = VobSubLabel(*selected);
		result.bitmap = std::make_shared<SecondarySubtitlePacketStream>(ReadVobSubPacketStream(result.path, selected->index, stop));
	}
	else {
		auto const scan = MatroskaWrapper::ScanTracks(result.path, stop);
		std::vector<MkvTrackInfo const *> candidates;
		std::vector<std::string> labels;
		for (auto const& track : scan.tracks) {
			bool const bitmap = IsDecodableMkvBitmapSubtitleTrack(track) && secondary_subtitle_decoder::IsAvailable(std::string(GetSecondarySubtitleCodecId(track.bitmap_subtitle_codec)));
			if (IsImportableMkvSubtitleTrack(track) || bitmap) {
				candidates.push_back(&track);
				labels.push_back(DescribeMkvTrack(track));
			}
		}
		MkvTrackInfo const *selected = nullptr;
		if (selection.track_number) {
			auto found = std::ranges::find_if(candidates, [&](auto track) { return track->track_number == *selection.track_number; });
			if (found == candidates.end())
				throw agi::InvalidInputException(_("The selected Matroska subtitle track is unavailable"));
			selected = *found;
		}
		else
			selected = candidates[Choose(labels, choices, stop, false)];
		CheckCancelled(stop);
		if (!selection.expected_codec_id.empty() && selection.expected_codec_id != selected->codec_id)
			throw agi::InvalidInputException(_("The saved secondary subtitle track type changed; select the track again"));
		result.track_number = selected->track_number;
		result.track_label = DescribeMkvTrack(*selected);
		result.codec_id = selected->codec_id;
		if (IsDecodableMkvBitmapSubtitleTrack(*selected))
			result.bitmap = std::make_shared<SecondarySubtitlePacketStream>(MatroskaWrapper::GetBitmapSubtitlePacketsForTrack(result.path, selected->track_number, runners, stop));
		else {
			settings.matroska->selected_track_number = selected->track_number;
			result.document = std::make_shared<SubtitleDocument>();
			result.document->Load(result.path, "UTF-8", stop, settings, choices, runners);
		}
	}
	CheckCancelled(stop);
}
}

bool IsAdvancedSecondarySubtitlePath(agi::fs::path const& filename) {
	return IsPgsSupSubtitlePath(filename) || IsVobSubIndexPath(filename) || IsMatroskaSubtitlePath(filename);
}

struct SecondarySubtitleLoader::State {
	bool loading = false;
};

SecondarySubtitleLoader::SecondarySubtitleLoader() : state(std::make_shared<State>()) {}

SecondarySubtitleLoader::~SecondarySubtitleLoader() {
	state.reset();
	CancelAndWait();
}

void SecondarySubtitleLoader::Start(agi::fs::path filename, Completion completion, SubtitleImportSettings settings, ChoiceSinkFactory choices, RunnerFactory runners, SecondarySubtitleSelection selection) {
	if (state->loading)
		throw std::logic_error("A secondary subtitle source is already being loaded");
	if (!completion)
		throw std::invalid_argument("Secondary subtitle completion is required");
	bool const matroska = IsMatroskaSubtitlePath(filename);
	bool const vobsub = IsVobSubIndexPath(filename);
	if (!IsAdvancedSecondarySubtitlePath(filename))
		throw std::invalid_argument("Secondary advanced loading requires PGS, VobSub IDX or Matroska");
	if ((selection.track_number && !matroska) || (selection.vobsub_track_index && !vobsub))
		throw std::invalid_argument("Secondary subtitle track selection does not match the source");
	if (selection.expected_file_identity.empty() != selection.expected_codec_id.empty() ||
		(!selection.expected_file_identity.empty() && (!matroska || !selection.track_number)))
		throw std::invalid_argument("Persisted secondary identity requires a Matroska track, codec and file identity");
	settings.ValidateFor(filename);
	if (matroska && !settings.matroska)
		settings.matroska = CaptureMKVImportSettings();
	state->loading = true;
	try {
		worker = std::jthread([filename = std::move(filename), completion = std::move(completion), settings = std::move(settings), choices = std::move(choices), runners = std::move(runners), selection = std::move(selection), matroska, weak = std::weak_ptr<State>(state)](std::stop_token const& stop) mutable {
			SecondarySubtitleLoadResult result;
			result.path = std::move(filename);
			try {
				std::optional<SubtitleDocument::FileFingerprint> initial;
				std::string identity;
				if (matroska) {
					initial = SubtitleDocument::Fingerprint(result.path, stop);
					if (!initial->exists)
						throw agi::InvalidInputException(_("The secondary subtitle source is unavailable; select the source again"));
					identity = "v1:" + std::to_string(initial->size) + ":" + std::to_string(initial->modified_time) + ":" + std::to_string(initial->hash);
					if (!selection.expected_file_identity.empty() && selection.expected_file_identity != identity)
						throw agi::InvalidInputException(_("The saved secondary subtitle source changed; select the track again"));
				}
				auto choice_sink = choices ? choices(stop) : nullptr;
				auto runner = runners ? runners(stop) : nullptr;
				LoadSource(result, std::move(settings), choice_sink, runner, selection, stop);
				if (initial) {
					// Text loading already verifies its checkpoint against a second read.
					auto const final = result.document ? result.document->saved_file : SubtitleDocument::Fingerprint(result.path, stop);
					if (*initial != final)
						throw agi::InvalidInputException(_("The secondary subtitle source changed while it was being read; select the track again"));
					CheckCancelled(stop);
					result.file_identity = std::move(identity);
				}
			}
			catch (agi::UserCancelException const&) {
				result.cancelled = true;
			}
			catch (...) {
				result.error = std::current_exception();
			}
			agi::dispatch::Main().Async([weak, stop, result = std::move(result), completion = std::move(completion)]() mutable {
				if (auto owner = weak.lock()) {
					owner->loading = false;
					if (stop.stop_requested())
						result.cancelled = true;
					if (result.cancelled || result.error) {
						result.document.reset();
						result.bitmap.reset();
					}
					completion(std::move(result));
				}
			});
		});
	}
	catch (...) {
		state->loading = false;
		throw;
	}
}

void SecondarySubtitleLoader::Cancel() {
	worker.request_stop();
}

void SecondarySubtitleLoader::CancelAndWait() {
	Cancel();
	if (worker.joinable())
		worker.join();
}

bool SecondarySubtitleLoader::IsLoading() const {
	return state->loading;
}

}
