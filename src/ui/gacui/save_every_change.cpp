#include "save_every_change.h"

#include "ass_file.h"
#include "ass_io_core.h"
#include "options.h"
#include "subtitle_format.h"
#include "subtitle_document.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/file_mapping.h>

#include <unicode/utf8.h>
#include <libaegisub/vfr.h>

#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace aegisub::gacui {
struct SaveEveryChange::State {
	struct Request {
		std::unique_ptr<AssFile> snapshot;
		agi::fs::path target;
		std::optional<SubtitleDocument::FileFingerprint> expected;
		std::uint64_t generation;
		int revision;
		std::string encoding;
		bool write_ui_state;
	};
	struct Completion {
		agi::fs::path target;
		std::optional<SubtitleDocument::FileFingerprint> fingerprint;
		std::string error;
		std::uint64_t generation;
		int revision;
	};
	SubtitleDocument *document;
	std::mutex mutex;
	std::condition_variable changed;
	std::optional<Request> pending;
	std::vector<Completion> completed;
	std::uint64_t generation = 0;
	bool stopping = false;
	agi::signal::Connection option_connection;
};

namespace {
struct StagingFile {
	agi::fs::path path;
	~StagingFile() {
		std::error_code error;
		std::filesystem::remove(path, error);
	}
};
}

SaveEveryChange::SaveEveryChange(SubtitleDocument& document)
	: state(std::make_shared<State>()) {
	state->document = &document;
	if (config::opt)
		state->option_connection = OPT_SUB("App/Auto/Save on Every Change", [this](auto const&) { BeginRevision(); });
	worker = std::jthread([owner = state](std::stop_token const& stop) {
		for (;;) {
			std::optional<State::Request> request;
			{
				std::unique_lock lock(owner->mutex);
				owner->changed.wait(lock, [&] { return owner->stopping || owner->pending.has_value(); });
				if (owner->stopping)
					return;
				request.swap(owner->pending);
			}
			State::Completion completion{.target = request->target, .fingerprint = {}, .error = {}, .generation = request->generation, .revision = request->revision};
			try {
				StagingFile staging{agi::fs::UniquePath(request->target.parent_path() / (agi::fs::HasExtension(request->target, "srt") ? ".aegisub-gac-auto-%%%%%%%%.srt" : ".aegisub-gac-auto-%%%%%%%%.ass"))};
				AssWriteOptions options;
				options.write_project_garbage = true;
				options.write_ui_state = request->write_ui_state;
				options.write_extradata = true;
				if (agi::fs::HasExtension(request->target, "ass"))
					WriteAssFileForCore(request->snapshot.get(), staging.path, agi::vfr::Framerate(), "UTF-8", options);
				else
					SubtitleFormat::GetWriter(request->target)->WriteFile(request->snapshot.get(), staging.path, {}, request->encoding);
				if (agi::fs::HasExtension(request->target, "ass")) {
					agi::read_file_mapping output(staging.path);
					std::size_t offset = 0;
					while (offset < output.size()) {
						UChar32 character;
						U8_NEXT(output.read(), offset, output.size(), character);
						if (character <= 0)
							throw agi::InvalidInputException("Subtitle text must be valid UTF-8 without NUL characters");
					}
				}
				auto const fingerprint = SubtitleDocument::Fingerprint(staging.path, stop);
				std::scoped_lock lock(owner->mutex);
				if (owner->stopping || owner->generation != request->generation)
					continue;
				if (request->expected && SubtitleDocument::Fingerprint(request->target, stop) != *request->expected)
					throw agi::InvalidInputException("The subtitle file changed on disk; reload it or Save As another file");
				agi::fs::Rename(staging.path, request->target);
				completion.fingerprint = fingerprint;
				owner->completed.emplace_back(std::move(completion));
			}
			catch (agi::Exception const& error) {
				completion.error = "Save on every change failed: " + error.GetMessage();
			}
			catch (std::exception const& error) {
				completion.error = "Save on every change failed: " + std::string(error.what());
			}
			catch (...) {
				completion.error = "Save on every change failed: unhandled write error.";
			}
			if (!completion.error.empty()) {
				std::scoped_lock lock(owner->mutex);
				if (!owner->stopping && owner->generation == request->generation)
					owner->completed.emplace_back(std::move(completion));
			}
			agi::dispatch::Main().Async([weak = std::weak_ptr<State>(owner)] {
				if (auto alive = weak.lock())
					ApplyCompleted(alive);
			});
		}
	});
}

SaveEveryChange::~SaveEveryChange() {
	state->option_connection.Disconnect();
	{
		std::scoped_lock lock(state->mutex);
		state->document = nullptr;
		state->stopping = true;
		state->pending.reset();
		++state->generation;
	}
	worker.request_stop();
	state->changed.notify_one();
}

void SaveEveryChange::ApplyCompleted(std::shared_ptr<State> const& owner, bool notify) {
	std::vector<State::Completion> completed;
	SubtitleDocument *document;
	{
		std::scoped_lock lock(owner->mutex);
		document = owner->document;
		completed.swap(owner->completed);
	}
	if (!document)
		return;
	bool saved = false;
	for (auto const& completion : completed) {
		if (document->filename != completion.target)
			continue;
		if (completion.fingerprint) {
			document->saved_file = *completion.fingerprint;
			document->external_file_changed = false;
			if (document->external_detection_enabled)
				document->external_file_baseline = document->saved_file;
			if (document->history)
				document->history->MarkSaved(completion.revision);
			saved = true;
		}
		else if (document->automatic_save_status)
			document->automatic_save_status(completion.error);
	}
	if (saved) {
		document->file_saved();
		if (notify)
			document->content_changed();
	}
}

void SaveEveryChange::ApplyCompletedWrites() { ApplyCompleted(state, false); }

void SaveEveryChange::BeginRevision() {
	{
		std::scoped_lock lock(state->mutex);
		++state->generation;
		state->pending.reset();
	}
	ApplyCompleted(state, false);
}

void SaveEveryChange::Queue() {
	auto& document = *state->document;
	try {
		std::optional<SubtitleDocument::FileFingerprint> expected;
		if (!document.PrepareCurrentFileWrite(expected, true))
			return;
		if (document.before_automatic_save)
			document.before_automatic_save();
		auto snapshot = document.CreateSaveSnapshot();
		if (!snapshot->Extradata.empty())
			snapshot->CleanExtradata();
		std::scoped_lock lock(state->mutex);
		state->pending.emplace(State::Request{.snapshot = std::move(snapshot), .target = document.filename, .expected = expected, .generation = state->generation, .revision = document.history->CurrentRevision(), .encoding = OPT_GET("App/Save Charset")->GetString(), .write_ui_state = config::GetBoolOptionOrDefault("App/Save UI State", true)});
		state->changed.notify_one();
	}
	catch (agi::Exception const& error) {
		if (document.automatic_save_status)
			document.automatic_save_status("Save on every change failed: " + error.GetMessage());
	}
	catch (std::exception const& error) {
		if (document.automatic_save_status)
			document.automatic_save_status("Save on every change failed: " + std::string(error.what()));
	}
}
}
