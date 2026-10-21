#pragma once

#include "subtitle_document.h"

#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <string>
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
	enum class EncodingMode : std::uint8_t { FormatDefault,
											 Prompt,
											 Selected };
	using Completion = std::function<void(SubtitleLoadResult)>;
	using ChoiceSinkFactory = std::function<std::shared_ptr<agi::SingleChoiceInteractionSink>(std::stop_token)>;
	using RunnerFactory = std::function<std::shared_ptr<agi::BackgroundRunnerFactory>(std::stop_token)>;

	SubtitleLoader();
	~SubtitleLoader();
	SubtitleLoader(SubtitleLoader const&) = delete;
	SubtitleLoader& operator=(SubtitleLoader const&) = delete;

	void Start(agi::fs::path filename, Completion completion, SubtitleImportSettings settings = {}, ChoiceSinkFactory choices = {}, RunnerFactory runners = {}, EncodingMode encoding_mode = EncodingMode::FormatDefault, std::string selected_encoding = {});
	void Cancel();
	void CancelAndWait();
	[[nodiscard]] bool IsLoading() const;
};

}
