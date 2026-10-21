#include "subtitle_loader.h"
#include "charset_detect.h"
#include "translation_service.h"

#include <libaegisub/charset_conv.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

#include <stdexcept>
#include <utility>
#include <vector>

namespace aegisub::gacui {

struct SubtitleLoader::State {
	bool loading = false;
};

SubtitleLoader::SubtitleLoader()
	: state(std::make_shared<State>()) {
}

SubtitleLoader::~SubtitleLoader() {
	state.reset();
	CancelAndWait();
}

void SubtitleLoader::Start(agi::fs::path filename, Completion completion, SubtitleImportSettings settings, ChoiceSinkFactory choices, RunnerFactory runners, EncodingMode encoding_mode, std::string selected_encoding) {
	if (state->loading)
		throw std::logic_error("A subtitle file is already being loaded");
	if (encoding_mode != EncodingMode::FormatDefault && encoding_mode != EncodingMode::Prompt && encoding_mode != EncodingMode::Selected)
		throw std::invalid_argument("Unknown subtitle encoding mode");
	if ((encoding_mode == EncodingMode::Selected && selected_encoding.empty()) ||
		(encoding_mode != EncodingMode::Selected && !selected_encoding.empty()))
		throw std::invalid_argument("A selected subtitle encoding is required only in selected mode");
	std::vector<std::string> encoding_choices;
	if (encoding_mode != EncodingMode::FormatDefault &&
		!agi::fs::HasExtension(filename, "ass") && !agi::fs::HasExtension(filename, "ssa") && !agi::fs::HasExtension(filename, "srt") &&
		!agi::fs::HasExtension(filename, "sub") && !(encoding_mode == EncodingMode::Selected && agi::fs::HasExtension(filename, "txt")))
		throw agi::InvalidInputException(_("Choose an ASS, SSA, SRT, TXT or MicroDVD file for explicit character set import"));
	if (encoding_mode == EncodingMode::Prompt) {
		encoding_choices = agi::charset::GetEncodingsList<std::vector<std::string>>();
		if (encoding_choices.empty())
			throw std::logic_error("No supported subtitle encodings are available");
	}
	settings.ValidateFor(filename);
	if (agi::fs::HasExtension(filename, "txt") && !settings.text)
		settings.text = CaptureTXTImportSettings();
	if (agi::fs::HasExtension(filename, "sub") && !settings.microdvd)
		settings.microdvd = CaptureMicroDVDImportSettings();
	if (IsMatroskaSubtitlePath(filename) && !settings.matroska)
		settings.matroska = CaptureMKVImportSettings();
	state->loading = true;
	try {
		worker = std::jthread([filename = std::move(filename), completion = std::move(completion), settings = std::move(settings), choices = std::move(choices), runners = std::move(runners), encoding_mode, selected_encoding = std::move(selected_encoding), encoding_choices = std::move(encoding_choices), weak = std::weak_ptr<State>(state)](std::stop_token const& stop) mutable {
			SubtitleLoadResult result;
			try {
				auto choice_sink = choices ? choices(stop) : nullptr;
				auto encoding = agi::fs::HasExtension(filename, "srt") || agi::fs::HasExtension(filename, "txt") || agi::fs::HasExtension(filename, "sub") ? std::string{} : std::string{"UTF-8"};
				if (encoding_mode == EncodingMode::Selected)
					encoding = std::move(selected_encoding);
				if (encoding_mode == EncodingMode::Prompt) {
					auto selected = CharSetDetect::PromptForEncodingChoice(encoding_choices, choice_sink);
					if (!selected || selected->empty())
						throw agi::UserCancelException("Cancelled encoding selection");
					encoding = std::move(*selected);
				}
				if (stop.stop_requested())
					throw agi::UserCancelException("Subtitle loading cancelled");
				result.document = std::make_shared<SubtitleDocument>();
				result.document->Load(filename, encoding, stop, settings, std::move(choice_sink), runners ? runners(stop) : nullptr);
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
					// Cancellation also wins after parsing, before UI publication.
					if (stop.stop_requested())
						result.cancelled = true;
					if (result.cancelled || result.error)
						result.document.reset();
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

void SubtitleLoader::Cancel() {
	worker.request_stop();
}

void SubtitleLoader::CancelAndWait() {
	Cancel();
	if (worker.joinable())
		worker.join();
}

bool SubtitleLoader::IsLoading() const {
	return state->loading;
}

}
