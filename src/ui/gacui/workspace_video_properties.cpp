#include "workspace_window.h"
#include "ass_file.h"
#include "options.h"
#include "single_choice_dialog.h"
#include "video_property_update_requests.h"

namespace aegisub::gacui {

void WorkspaceWindow::ScheduleVideoProperties() {
	if (document.ReadOnlyFile() != video_open_document || document.Revision() != video_open_document_revision ||
		video->Snapshot().open_revision != video_properties_open_revision)
		return;
	auto input = video->PropertyUpdateInput(document.ReadOnlyFile(),
											static_cast<VideoResolutionMismatchMode>(OPT_GET("Video/Script Resolution Mismatch")->GetInt()));
	if (!input)
		return;
	auto const& state = video->Snapshot();
	video_properties = VideoPropertiesUpdate{.input = *input, .plan = PlanVideoPropertyUpdate(*input), .document_revision = document.Revision(), .file = document.ReadOnlyFile(), .video_generation = state.source_generation, .open_revision = state.open_revision};
	QueueVideoProperties();
}

bool WorkspaceWindow::VideoPropertiesCurrent() const {
	auto const& state = video->Snapshot();
	return video_properties && document.ReadOnlyFile() == video_properties->file &&
		   document.Revision() == video_properties->document_revision && state.loaded && !state.opening &&
		   state.source_generation == video_properties->video_generation && state.open_revision == video_properties->open_revision;
}

void WorkspaceWindow::QueueVideoProperties() {
	if (!video_properties || video_property_choice || video_properties_queued)
		return;
	if (!VideoPropertiesCurrent()) {
		video_properties.reset();
		return;
	}
	if (!window.GetEnabled() || editor->CommandsBlocked() || video->IsDialogOpen())
		return;
	video_properties_queued = true;
	agi::ui::MainAsyncIfAlive(timeline_activation.GetLifetime(), [this] {
		video_properties_queued = false;
		if (!window.GetEnabled() || editor->CommandsBlocked() || video->IsDialogOpen())
			return;
		ContinueVideoProperties();
	});
}

void WorkspaceWindow::ContinueVideoProperties() {
	if (!VideoPropertiesCurrent()) {
		video_properties.reset();
		QueueAutomaticSceneChange();
		QueueAssociatedTimelineFiles();
		return;
	}
	try {
		auto& update = *video_properties;
		if (update.plan.prompt_for_resolution_mismatch) {
			update.plan.prompt_for_resolution_mismatch = false;
			auto request = BuildVideoResolutionMismatchRequest(update.input, update.plan.aspect_ratio_changed,
															   static_cast<int>(OPT_GET("Video/Last Script Resolution Mismatch Choice")->GetInt()));
			video_property_choice = std::make_unique<SingleChoiceDialog>(request, [this](std::optional<int> selection) {
				video_property_choice.reset();
				if (VideoPropertiesCurrent() && selection) {
					if (auto choice = ParseVideoResolutionMismatchChoice(*selection, video_properties->plan.aspect_ratio_changed)) {
						video_properties->plan = ResolveVideoResolutionMismatchChoice(video_properties->plan, *choice);
						OPT_SET("Video/Last Script Resolution Mismatch Choice")->SetInt(*selection + 1);
					}
				}
				ContinueVideoProperties();
			});
			video_property_choice->Show(window);
			return;
		}
		if (update.plan.prompt_for_layout_res && !update.plan.set_resolution && !update.plan.resample_mode) {
			update.plan.prompt_for_layout_res = false;
			video_property_choice = std::make_unique<SingleChoiceDialog>(BuildLayoutResRequest(update.input), [this](std::optional<int> selection) {
				video_property_choice.reset();
				if (VideoPropertiesCurrent())
					video_properties->plan.set_layout_res = selection && *selection == 0;
				ContinueVideoProperties();
			});
			video_property_choice->Show(window);
			return;
		}
		auto completed = std::move(*video_properties);
		video_properties.reset();
		editor->ApplyVideoProperties(completed.input, completed.plan, completed.document_revision);
	}
	catch (...) {
		video_property_choice.reset();
		video_properties.reset();
		if (report_error)
			report_error(std::current_exception());
	}
	QueueAutomaticSceneChange();
	QueueAssociatedTimelineFiles();
}

}
