#pragma once

#include "subtitle_document.h"

#include <exception>
#include <functional>
#include <memory>
#include <thread>

namespace aegisub::gacui {

struct SubtitleLoadResult {
	std::shared_ptr<SubtitleDocument> document;
	std::exception_ptr error;
	bool cancelled = false;
};

// One owned reader at a time. Start, Cancel, IsLoading and destruction belong
// to the UI thread; completions are posted through the installed AppRuntime.
// Keep dispatch alive until CancelAndWait completes, then drain the UI queue
// before shutting down the runtime. Joining alone does not run completions.
class SubtitleLoader {
	struct State;
	std::shared_ptr<State> state;
	std::jthread worker;

	public:
	using Completion = std::function<void(SubtitleLoadResult)>;

	SubtitleLoader();
	~SubtitleLoader();
	SubtitleLoader(SubtitleLoader const&) = delete;
	SubtitleLoader& operator=(SubtitleLoader const&) = delete;

	void Start(agi::fs::path filename, Completion completion, std::optional<TXTImportSettings> text_import = {});
	void Cancel();
	void CancelAndWait();
	[[nodiscard]] bool IsLoading() const;
};

}
