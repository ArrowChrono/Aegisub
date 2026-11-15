#include "workspace_window.h"
#include "localization.h"
#include "options.h"
#include <libaegisub/exception.h>
#include "progress_dialog.h"
#include "secondary_subtitle_view.h"
#include "secondary_subtitle_watch.h"
#include "vobsub_packet_stream.h"
#include "single_choice_dialog.h"
#include "workspace_media_commands.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {

bool WorkspaceWindow::SecondaryInputReady() const {
	return automation_initialized && !secondary_loader->IsLoading() && !project_input &&
		   !subtitle_loader.IsLoading() && !editor->CommandsBlocked() && IsAssociatedMediaComplete() &&
		   !video->Snapshot().opening && !audio->Snapshot().opening;
}

void WorkspaceWindow::RememberSecondarySource(SecondarySessionSource source) {
	auto found = std::ranges::find_if(secondary_sources, [&](auto const& entry) {
		return entry.kind == source.kind && entry.path == source.path && entry.video_generation == source.video_generation &&
			   entry.selection.track_number == source.selection.track_number && entry.selection.vobsub_track_index == source.selection.vobsub_track_index;
	});
	if (found == secondary_sources.end()) {
		source.id = next_secondary_source_id++;
		selected_secondary_source = source.id;
		secondary_sources.push_back(std::move(source));
	}
	else {
		found->track_label = std::move(source.track_label);
		selected_secondary_source = found->id;
	}
}

std::vector<WorkspaceRecentItem> WorkspaceWindow::SecondarySourceMenuItems() {
	std::vector<WorkspaceRecentItem> items;
	items.reserve(secondary_sources.size());
	for (auto const& source : secondary_sources) {
		auto label = source.kind == SecondarySourceKind::CurrentScript ? std::wstring(Tr("Use Current Script for Secondary Subtitles").Buffer()) : source.path.wstring();
		if (source.kind == SecondarySourceKind::Embedded) {
			auto prefix = std::wstring(Tr("Video").Buffer());
			prefix.append(L": ").append(label);
			label = std::move(prefix);
		}
		if (!source.track_label.empty())
			label += L" — " + std::wstring(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(source.track_label.data()), static_cast<vl::vint>(source.track_label.size()))).Buffer());
		items.push_back({.label = std::move(label), .alt = {}, .enabled = SecondaryInputReady(), .execute = [this, id = source.id] { SelectSecondarySource(id); }, .checked = source.id == selected_secondary_source});
	}
	return items;
}

void WorkspaceWindow::SelectSecondarySource(std::uint64_t id) {
	if (!SecondaryInputReady())
		return;
	auto found = std::ranges::find(secondary_sources, id, &SecondarySessionSource::id);
	if (found == secondary_sources.end())
		return;
	auto const& source = *found;
	if (source.kind == SecondarySourceKind::CurrentScript) {
		UseCurrentSecondaryScript();
		return;
	}
	bool const embedded = source.kind == SecondarySourceKind::Embedded;
	auto const& video_state = video->Snapshot();
	if (embedded && (!video_state.loaded || video_state.source_generation != source.video_generation || std::filesystem::absolute(video_state.path).lexically_normal() != source.path))
		return;
	OpenSecondaryPath(source.path, embedded, SecondaryOpenMode::User, source.selection);
}

void WorkspaceWindow::OpenSecondarySubtitles() {
	if (!SecondaryInputReady())
		return;
	agi::OpenFileDialogRequest request;
	request.title = _("Open Secondary Subtitles");
	request.option_name = "Path/Last/Subtitles";
	request.wildcard = _("Subtitle files (*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.sup;*.pgs;*.idx;*.mkv;*.mka;*.mks)|*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.sup;*.pgs;*.idx;*.mkv;*.mka;*.mks|All files (*.*)|*.*");
	auto path = secondary_files->RequestOpenFile(request);
	if (!path.empty())
		OpenSecondaryPath(std::move(path), false);
}

void WorkspaceWindow::LoadAdvancedSecondary(agi::fs::path path, SecondarySubtitleSelection selection, SecondarySubtitleLoader::Completion completed) {
	if (secondary_loader->IsLoading())
		throw std::logic_error("A secondary subtitle source is already being loaded");
	auto const intent = ++secondary_intent;
	auto const weak = timeline_activation.GetLifetime();
	SubtitleImportSettings settings;
	if (IsMatroskaSubtitlePath(path))
		settings.matroska = CaptureMKVImportSettings();
	auto choices = [this, weak, intent](std::stop_token const& stop) {
		return CreateWorkerSingleChoiceSink(stop, weak, [this, intent](agi::SingleChoiceInteractionRequest const& request, auto reply) {
			if (intent != secondary_intent) {
				reply(std::nullopt);
				return;
			}
			secondary_choice = std::make_unique<SingleChoiceDialog>(request, std::move(reply));
			secondary_choice->Show(window);
		});
	};
	auto runners = [runners = secondary_runners, weak](std::stop_token const& stop) {
		return CreateWorkerBackgroundRunnerFactory(runners, stop, weak);
	};
	secondary_loader->Start(std::move(path), [this, weak, intent, completed = std::move(completed)](SecondarySubtitleLoadResult result) mutable {
		if (weak.expired())
			return;
		if (intent == secondary_intent) {
			secondary_choice.reset();
			completed(std::move(result));
		}
		QueueAssociatedTimelineFiles();
		media_commands->RefreshState();
		QueueAutomationRefresh(); }, std::move(settings), std::move(choices), std::move(runners), std::move(selection));
	media_commands->RefreshState();
	QueueAutomationRefresh();
}

void WorkspaceWindow::RestoreSecondarySubtitles() {
	if (!secondary_restore || !SecondaryInputReady())
		return;
	auto pending = std::exchange(secondary_restore, std::nullopt).value();
	if (pending.document_generation != timeline_document_generation || pending.intent != secondary_intent)
		return;
	bool const embedded = pending.association.kind == SecondarySubtitleAssociation::Kind::Embedded;
	auto const& state = video->Snapshot();
	if (embedded && (!state.loaded || std::filesystem::absolute(state.path).lexically_normal() != pending.path))
		throw agi::InvalidInputException(_("The saved secondary subtitle video is unavailable; select the source again"));
	SecondarySubtitleSelection selection{.track_number = pending.association.track_number,
										 .expected_file_identity = std::move(pending.association.file_identity),
										 .expected_codec_id = std::move(pending.association.codec_id)};
	OpenSecondaryPath(std::move(pending.path), embedded, SecondaryOpenMode::Restore, std::move(selection));
}

void WorkspaceWindow::OpenSecondaryPath(agi::fs::path path, bool embedded, SecondaryOpenMode mode, SecondarySubtitleSelection selection) {
	if (!SecondaryInputReady() || path.empty())
		return;
	path = std::filesystem::absolute(path).lexically_normal();
	secondary_restore.reset();
	bool const enable = mode == SecondaryOpenMode::User;
	auto const visibility_revision = secondary_visibility_revision;
	auto const weak = timeline_activation.GetLifetime();
	auto const video_generation = video->Snapshot().source_generation;
	auto const video_open_revision = video->Snapshot().open_revision;
	if (IsAdvancedSecondarySubtitlePath(path)) {
		LoadAdvancedSecondary(path, mode == SecondaryOpenMode::Reload ? secondary_selection : std::move(selection),
							  [this, weak, path, embedded, enable, visibility_revision, video_generation, video_open_revision](SecondarySubtitleLoadResult result) {
								  if (weak.expired())
									  return;
								  if (result.cancelled)
									  editor->ShowAutosaveStatus(_("Secondary subtitle loading cancelled; previous source retained."));
								  else if (result.error)
									  report_error(result.error);
								  else if (!embedded || (video->Snapshot().loaded && !video->Snapshot().opening &&
														 video->Snapshot().source_generation == video_generation && video->Snapshot().open_revision == video_open_revision &&
														 std::filesystem::absolute(video->Snapshot().path).lexically_normal() == path))
									  PublishSecondary(std::move(result), embedded, enable && visibility_revision == secondary_visibility_revision);
							  });
		return;
	}
	auto const intent = ++secondary_intent;
	editor->OpenInputPath(path, SubtitleInputDestination::Secondary,
						  [this, weak, intent, enable, visibility_revision](SubtitleInputOutcome outcome, std::shared_ptr<SubtitleDocument> source) {
							  if (weak.expired() || intent != secondary_intent || outcome != SubtitleInputOutcome::Completed)
								  return;
							  if (!source)
								  throw std::logic_error("Secondary input completed without an owned source");
							  auto path = source->Path();
							  PublishSecondary({.document = std::move(source), .path = std::move(path)}, false, enable && visibility_revision == secondary_visibility_revision);
						  });
}

void WorkspaceWindow::PublishSecondary(SecondarySubtitleLoadResult result, bool embedded, bool enable) {
	if (result.cancelled || result.error || static_cast<bool>(result.document) == static_cast<bool>(result.bitmap))
		throw std::logic_error("Secondary source publication requires exactly one completed payload");
	auto const watch_changed = embedded || !secondary_embedded_video.empty() || secondary_subtitles->IsFollowingCurrentScript() || secondary_subtitles->SourcePath() != result.path;
	auto const source_path = result.path;
	SecondarySubtitleAssociation association{.kind = embedded ? SecondarySubtitleAssociation::Kind::Embedded : SecondarySubtitleAssociation::Kind::External,
											 .path = embedded ? agi::fs::path{} : result.path,
											 .track_number = result.track_number,
											 .codec_id = std::move(result.codec_id),
											 .file_identity = std::move(result.file_identity)};
	if (embedded) {
		auto media = document.GetMediaFileReferences();
		media.video = result.path;
		document.SetMediaFileReferences(media);
	}
	document.SetSecondarySubtitleAssociation(association);
	secondary_selection = {.track_number = result.track_number, .vobsub_track_index = result.vobsub_track_index};
	secondary_embedded_video = embedded ? result.path : agi::fs::path{};
	secondary_embedded_generation = embedded ? video->Snapshot().source_generation : 0;
	RememberSecondarySource({.kind = embedded ? SecondarySourceKind::Embedded : SecondarySourceKind::External, .path = result.path, .selection = secondary_selection, .track_label = result.track_label, .video_generation = secondary_embedded_generation});
	if (result.bitmap) {
		if (result.bitmap->fallback_canvas_width <= 0 || result.bitmap->fallback_canvas_height <= 0) {
			auto packet = std::make_shared<SecondarySubtitlePacketStream>(*result.bitmap);
			if (packet->fallback_canvas_width <= 0)
				packet->fallback_canvas_width = video->Snapshot().width;
			if (packet->fallback_canvas_height <= 0)
				packet->fallback_canvas_height = video->Snapshot().height;
			result.bitmap = std::move(packet);
		}
		secondary_subtitles->PublishBitmap(std::move(result.bitmap), std::move(result.path));
	}
	else
		secondary_subtitles->Publish(std::move(result.document));
	if (watch_changed) {
		if (embedded)
			secondary_watch->Clear();
		else {
			agi::fs::path companion;
			if (IsVobSubIndexPath(source_path)) {
				companion = GetVobSubCompanionPath(source_path);
				if (!std::filesystem::exists(companion))
					companion = GetVobSubCompanionPath(source_path, true);
			}
			secondary_watch->SetSource(source_path, std::move(companion));
		}
	}
	if (enable)
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(true);
	RefreshSecondarySubtitles();
	media_commands->RefreshState();
	QueueAutomationRefresh();
}

void WorkspaceWindow::UseCurrentSecondaryScript() {
	if (!SecondaryInputReady())
		return;
	++secondary_intent;
	secondary_restore.reset();
	document.SetSecondarySubtitleAssociation({});
	secondary_watch->Clear();
	secondary_embedded_video.clear();
	secondary_selection = {};
	secondary_subtitles->FollowCurrentScript(document);
	RememberSecondarySource({.kind = SecondarySourceKind::CurrentScript});
	OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(true);
	RefreshSecondarySubtitles();
	media_commands->RefreshState();
	QueueAutomationRefresh();
}

void WorkspaceWindow::ReloadSecondarySubtitles() {
	if (secondary_subtitles->IsFollowingCurrentScript())
		return;
	OpenSecondaryPath(secondary_subtitles->SourcePath(), !secondary_embedded_video.empty(), SecondaryOpenMode::Reload);
}

}
