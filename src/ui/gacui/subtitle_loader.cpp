#include "subtitle_loader.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

#include <stdexcept>
#include <utility>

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

void SubtitleLoader::Start(agi::fs::path filename, Completion completion, std::optional<TXTImportSettings> text_import) {
	if (state->loading)
		throw std::logic_error("A subtitle file is already being loaded");
	if (agi::fs::HasExtension(filename, "txt") && !text_import)
		text_import = CaptureTXTImportSettings();
	state->loading = true;
	try {
		worker = std::jthread([filename = std::move(filename), completion = std::move(completion), text_import = std::move(text_import), weak = std::weak_ptr<State>(state)](std::stop_token const& stop) mutable {
			SubtitleLoadResult result;
			try {
				result.document = std::make_shared<SubtitleDocument>();
				result.document->Load(filename, agi::fs::HasExtension(filename, "srt") || agi::fs::HasExtension(filename, "txt") ? "" : "UTF-8", stop, text_import);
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
