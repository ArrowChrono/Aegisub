#include "external_file_changes.h"
#include "directory_changes.h"
#include "translation_service.h"

#include "ass_file.h"
#include "options.h"
#include "reload_external_changes_policy.h"
#include "save_every_change.h"
#include "subtitle_document.h"
#include "ui_services.h"
#include "ui_timer.h"
#include "watched_file.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/scope_exit.h>

#include <optional>
#include <utility>

namespace aegisub::gacui {
struct ExternalFileChanges::State {
	ExternalFileChanges *owner = nullptr;
	AssFile const *identity = nullptr;
	agi::fs::path path;
	std::optional<SubtitleDocument::FileFingerprint> prompted;
	std::optional<SubtitleDocument::FileFingerprint> scanned;
	std::uint64_t epoch = 0;
	bool pending = false;
	bool busy = false;
	bool prompting = false;
};

ExternalFileChanges::ExternalFileChanges(SubtitleDocument& document, std::shared_ptr<UiTimerHost> timers,
										 std::shared_ptr<agi::InteractionSink> interactions, std::function<bool()> ready,
										 std::function<bool()> dirty, std::function<void()> reload, std::function<void(std::string const&)> status)
	: state(std::make_shared<State>()), document(document), interactions(std::move(interactions)), ready(std::move(ready)), dirty(std::move(dirty)), reload(std::move(reload)), status(std::move(status)) {
	state->owner = this;
	watcher = std::make_unique<WatchedFile>(CreateDirectoryChangesBackend([this] { return this->document.Path(); }));
	watcher->SetChangedCallback([this](auto const&) { state->pending = true; Tick(); });
	watcher->SetErrorCallback([this](auto const& message) { if (this->status) this->status(message); });
	if (!timers)
		timers = GetUiTimerHost();
	if (timers)
		timer = timers->CreateTimer([this] { Tick(); });
	document.external_prompt_ready = [this] { return !state->prompting && this->ready(); };
	document.confirm_external_overwrite = [this](bool exists) { return ConfirmOverwrite(exists); };
	connections.emplace_back(document.AddContentChangedListener([this] { SyncTarget(); }));
	connections.emplace_back(document.AddFileSavedListener([this] { SyncTarget(true); }));
	if (config::opt)
		connections.emplace_back(OPT_SUB("App/Auto/Reload External Changes", [this](auto const&) { ApplyOption(); }));
	SyncTarget();
	ApplyOption();
}

ExternalFileChanges::~ExternalFileChanges() {
	if (timer)
		timer->Stop();
	state->owner = nullptr;
	connections.clear();
	watcher->ClearTargetPath();
	document.external_prompt_ready = {};
	document.confirm_external_overwrite = {};
	document.external_detection_enabled = false;
	document.external_file_baseline.reset();
	document.InvalidateAutomaticSave();
	worker.request_stop();
	if (worker.joinable())
		worker.join();
}

void ExternalFileChanges::SyncTarget(bool saved) {
	if (!saved && state->identity == document.ReadOnlyFile() && state->path == document.Path())
		return;
	document.external_file_changed = false;
	state->identity = document.ReadOnlyFile();
	state->path = document.Path();
	++state->epoch;
	state->prompted.reset();
	state->scanned.reset();
	state->pending = false;
	if (document.external_detection_enabled && !state->path.empty()) {
		document.external_file_baseline = document.saved_file;
		watcher->SetTargetPath(state->path);
	}
	else {
		document.external_file_baseline.reset();
		watcher->ClearTargetPath();
	}
}

void ExternalFileChanges::ApplyOption() {
	auto const enabled = config::GetBoolOptionOrDefault("App/Auto/Reload External Changes", true);
	auto const plan = reload_external_changes::PlanWatchArm(enabled, true, !document.Path().empty(), document.external_file_baseline.has_value());
	document.external_detection_enabled = enabled;
	if (plan.clear_pending || plan.clear_snapshots) {
		++state->epoch;
		state->pending = false;
		state->scanned.reset();
		state->prompted.reset();
		document.external_file_baseline.reset();
		document.external_file_changed = false;
		document.InvalidateAutomaticSave();
	}
	if (plan.disarm_watcher)
		watcher->ClearTargetPath();
	if (plan.bind_target)
		watcher->SetTargetPath(document.Path());
	if (plan.record_baseline_if_missing) {
		try {
			document.external_file_baseline = SubtitleDocument::Fingerprint(document.Path());
		}
		catch (agi::Exception const& error) {
			if (status)
				status(error.GetMessage());
		}
	}
	if (timer) {
		timer->Stop();
		if (enabled)
			timer->StartRepeating(150);
	}
}

void ExternalFileChanges::Tick() {
	if (!document.external_detection_enabled || document.Path().empty())
		return;
	if (document.save_every_change)
		document.save_every_change->ApplyCompletedWrites();
	if (state->pending && !state->busy)
		Scan();
	Process();
	if (!state->prompting && ready())
		document.ResumeAutomaticSave();
}

void ExternalFileChanges::Scan() {
	state->pending = false;
	state->busy = true;
	auto const epoch = state->epoch;
	auto path = state->path;
	worker = std::jthread([weak = std::weak_ptr<State>(state), epoch, path = std::move(path)](std::stop_token const& stop) {
		std::optional<SubtitleDocument::FileFingerprint> snapshot;
		std::string error;
		try {
			snapshot = SubtitleDocument::Fingerprint(path, stop);
		}
		catch (agi::UserCancelException const&) {
			return;
		}
		catch (agi::Exception const& exception) {
			error = exception.GetMessage();
		}
		catch (std::exception const& exception) {
			error = exception.what();
		}
		agi::dispatch::Main().Async([weak, epoch, path, snapshot, error = std::move(error)] {
			if (auto alive = weak.lock(); alive && alive->owner) {
				alive->busy = false;
				if (alive->epoch != epoch || alive->path != path || !alive->owner->document.external_detection_enabled)
					return;
				alive->scanned = snapshot;
				if (!error.empty() && alive->owner->status)
					alive->owner->status(error);
				alive->owner->Process();
			}
		});
	});
}

bool ExternalFileChanges::ScanMatchesChangedFile() const {
	return state->scanned && document.external_file_baseline && *state->scanned != *document.external_file_baseline &&
		   *state->scanned == SubtitleDocument::Fingerprint(state->path);
}

void ExternalFileChanges::Process() {
	if (!state->scanned || state->prompting || !ready())
		return;
	if (document.save_every_change)
		document.save_every_change->ApplyCompletedWrites();
	if (!state->scanned)
		return;
	auto const snapshot = *state->scanned;
	state->scanned.reset();
	if (document.external_file_baseline && snapshot == *document.external_file_baseline) {
		document.external_file_changed = false;
		return;
	}
	document.external_file_changed = true;
	if (state->prompted && snapshot == *state->prompted)
		return;
	state->prompting = true;
	auto restore = agi::make_scope_exit([this] { state->prompting = false; });
	auto const identity = document.ReadOnlyFile();
	auto const path = document.Path();
	bool wants_reload = false;
	if (!snapshot.exists) {
		interactions->Request({.title = _("Subtitle file changed"), .message = _("The subtitle file was deleted or moved by another program.\n\nThe current subtitles will be kept in memory. If you save, the file will be recreated."), .buttons = agi::InteractionButtons::Ok, .icon = agi::InteractionIcon::Warning});
		if (document.ReadOnlyFile() != identity || document.Path() != path)
			return;
		document.EnsureHistory();
		document.history->MarkSaved(-1);
		document.content_changed();
	}
	else {
		auto message = _("The subtitle file has been modified by another program.\n\nDo you want to reload it?");
		if (dirty())
			message += _("\n\nYou have unsaved edits in Aegisub. Reloading will discard the current in-memory changes.");
		message += _("\n\nReloading only updates the subtitle script. The currently loaded audio, video, timecodes, and keyframes will be kept.");
		wants_reload = interactions->Request({.title = _("Subtitle file changed"), .message = std::move(message), .buttons = agi::InteractionButtons::YesNo, .icon = dirty() ? agi::InteractionIcon::Warning : agi::InteractionIcon::Question}) == agi::InteractionResult::Yes;
		if (document.ReadOnlyFile() != identity || document.Path() != path)
			return;
	}
	auto const action = reload_external_changes::PlanAfterPrompt(wants_reload, document.external_detection_enabled, state->pending);
	if (action == reload_external_changes::AfterPromptAction::Reload) {
		document.InvalidateAutomaticSave();
		reload();
	}
	else
		state->prompted = snapshot;
}

bool ExternalFileChanges::ConfirmOverwrite(bool exists) {
	if (state->prompting)
		return false;
	state->prompting = true;
	auto restore = agi::make_scope_exit([this] { state->prompting = false; });
	auto message = exists
					   ? _("The subtitle file has been modified by another program since it was last loaded or saved.\n\nSaving now will overwrite those external changes. Continue?")
					   : _("The subtitle file was deleted or moved by another program since it was last loaded or saved.\n\nSaving now will recreate it. Continue?");
	return interactions->Request({.title = _("Subtitle file changed"), .message = message, .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Warning}) == agi::InteractionResult::Yes;
}
}
