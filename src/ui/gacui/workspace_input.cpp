#include "workspace_window.h"
#include "localization.h"
#include "automation_manager_dialog.h"
#include "automation_parameter_dialog.h"
#include "options.h"
#include "secondary_subtitle_view.h"
#include "single_choice_dialog.h"
#include "workspace_media_commands.h"

#include <libaegisub/scope_exit.h>

#include <filesystem>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {

bool WorkspaceWindow::AutomationBlocksInput() const {
	return (automation && automation->Busy()) || (automation_manager && automation_manager->IsOpen()) ||
		   (automation_parameters && automation_parameters->IsOpen());
}

bool WorkspaceWindow::PostOpenCommandsBlocked() const {
	return editor->HasBlockingInteraction() || AutomationBlocksInput() || !startup_paths.empty() ||
		   (project_input && project_input->phase != InputPhase::Resources);
}

void WorkspaceWindow::OpenInputs(std::vector<agi::fs::path> paths) {
	if (paths.empty() || !automation_initialized || project_input || subtitle_loader.IsLoading() || !IsAssociatedMediaComplete() ||
		editor->CommandsBlocked() || video->Snapshot().opening || audio->Snapshot().opening)
		return;
	for (auto& path : paths) {
		if (path.empty())
			throw std::invalid_argument(_("Cannot open an empty project file path."));
		path = std::filesystem::absolute(path).lexically_normal();
	}
	auto plan = aegisub::project_input::Build(paths);
	input_paths = std::move(paths);
	auto const generation = ++input_generation;
	project_input.emplace(ProjectInput{.plan = std::move(plan), .revision = document.Revision(), .previous_path = document.Path()});
	try {
		if (project_input->plan.subtitles.empty()) {
			BeginInputResources();
			return;
		}
		auto const& resources = project_input->plan;
		std::optional<std::string> message;
		if (resources.video || resources.audio || resources.timecodes || resources.keyframes)
			message = _("Select one subtitle file to load with the other project files.");
		auto const weak = timeline_activation.GetLifetime();
		auto const previous = std::exchange(input_handoff, true);
		auto restore = agi::make_scope_exit([this, weak, previous] { if (!weak.expired()) input_handoff = previous; });
		editor->ChooseInputPath(resources.subtitles, [this, generation, weak](std::optional<agi::fs::path> selected) {
			if (weak.expired() || !project_input || generation != input_generation)
				return;
			SelectInputDestination(generation, std::move(selected)); }, std::move(message));
	}
	catch (...) {
		project_input.reset();
		throw;
	}
}

void WorkspaceWindow::SelectInputDestination(std::uint64_t generation, std::optional<agi::fs::path> selected) {
	if (document.Revision() != project_input->revision || document.Path() != project_input->previous_path) {
		project_input.reset();
		QueueAutomationRefresh();
		return;
	}
	if (!selected) {
		BeginInputResources();
		return;
	}
	if (!OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool()) {
		ReadInputSubtitle(generation, std::move(*selected), SubtitleInputDestination::Main);
		return;
	}
	agi::SingleChoiceInteractionRequest request;
	request.title = _("Subtitle destination");
	request.message = _("Where do you want to load the subtitle file?");
	request.choices = {_("Main subtitles"), _("Secondary subtitles")};
	request.default_choice = 0;
	try {
		input_destination = std::make_unique<SingleChoiceDialog>(request, [this, generation, path = std::move(*selected), weak = timeline_activation.GetLifetime()](std::optional<int> destination) mutable {
			if (weak.expired() || !project_input || generation != input_generation)
				return;
			if (document.Revision() != project_input->revision || document.Path() != project_input->previous_path) {
				project_input.reset();
				QueueAutomationRefresh();
				return;
			}
			if (!destination || (*destination != 0 && *destination != 1)) {
				BeginInputResources();
				return;
			}
			ReadInputSubtitle(generation, std::move(path), *destination == 0 ? SubtitleInputDestination::Main : SubtitleInputDestination::Secondary);
		});
		input_destination->Show(window);
	}
	catch (...) {
		input_destination.reset();
		project_input.reset();
		throw;
	}
}

void WorkspaceWindow::ReadInputSubtitle(std::uint64_t generation, agi::fs::path path, SubtitleInputDestination destination) {
	project_input->phase = InputPhase::Reading;
	auto const weak = timeline_activation.GetLifetime();
	auto const previous = std::exchange(input_handoff, true);
	auto restore = agi::make_scope_exit([this, weak, previous] { if (!weak.expired()) input_handoff = previous; });
	editor->OpenInputPath(std::move(path), destination, [this, weak, generation, destination](SubtitleInputOutcome outcome, std::shared_ptr<SubtitleDocument> secondary) {
		if (weak.expired() || !project_input || generation != input_generation)
			return;
		if (outcome == SubtitleInputOutcome::Stale) {
			project_input.reset();
			QueueAutomationRefresh();
			return;
		}
		if (outcome == SubtitleInputOutcome::Completed) {
			project_input->main_adopted = destination == SubtitleInputDestination::Main;
			if (destination == SubtitleInputDestination::Secondary) {
				if (!secondary) {
					project_input.reset();
					throw std::logic_error("Secondary input completed without an owned source");
				}
				project_input->secondary = std::move(secondary);
			}
		}
		BeginInputResources();
	});
}

void WorkspaceWindow::BeginInputResources() {
	project_input->phase = InputPhase::Resources;
	post_open_audio.reset();
	timeline_pending = true;
	document_video_open_revision = video->Snapshot().open_revision;
	document_audio_open_revision = audio->Snapshot().open_revision;
	QueueAssociatedTimelineFiles();
}

void WorkspaceWindow::FinishInputResources() {
	if (!project_input || project_input->phase != InputPhase::Resources || !project_input->resources_started || !IsAssociatedMediaComplete())
		return;
	auto secondary = std::move(project_input->secondary);
	bool const video_failed = project_input->video_failed;
	project_input.reset();
	if (secondary && !video_failed)
		secondary_subtitles->Publish(std::move(secondary));
	RefreshSecondarySubtitles();
	editor->RefreshVideoState();
	media_commands->RefreshState();
	QueueAutomationRefresh();
}

void WorkspaceWindow::RefreshSecondarySubtitles() {
	secondary_subtitles->SetVisible(OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool());
	secondary_subtitles->Sync(video->Snapshot());
}

}
