#include "motion_track_dialog.h"

#include "AegisubIntegerSpinner.h"
#include "AegisubMotionTrack.h"
#include "ass_file.h"
#include "ass_style.h"
#include "automation/automation_text_extents.h"
#include "event_connections.h"
#include "localization.h"
#include "numeric_spinner.h"
#include "options.h"
#include "scenechange_progress_dialog.h"
#include "subtitle_document.h"
#include "ui_services.h"
#include "version.h"
#include "video_session.h"

#include <libaegisub/format.h>
#include <libaegisub/io.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
namespace mt = motion_track;

class MotionWindow final : public generated::MotionTrackWindow {
	public:
	void FitClientSize(Size size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto target = native->Convert(size);
		auto rounded = native->Convert(target);
		if (rounded.x < size.x)
			++target.x.value;
		if (rounded.y < size.y)
			++target.y.value;
		if (native->GetClientSize() != target)
			native->SetClientSize(target);
	}
	void UpdateClientSizeAfterRendering(Size, Size size) override { FitClientSize(size); }
#define EXPOSE(name) using generated::MotionTrackWindow::name;
	EXPOSE(roiX)
	EXPOSE(roiY)
	EXPOSE(roiW)
	EXPOSE(roiH)
	EXPOSE(direction)
	EXPOSE(directionItems)
	EXPOSE(model)
	EXPOSE(modelItems)
	EXPOSE(applyMode)
	EXPOSE(applyModeItems)
	EXPOSE(templateRefresh)
	EXPOSE(epsilon)
	EXPOSE(decimals)
	EXPOSE(smooth)
	EXPOSE(stabilize)
	EXPOSE(growth)
	EXPOSE(applyFad)
	EXPOSE(preview)
	EXPOSE(stats)
	EXPOSE(analyze)
	EXPOSE(apply)
	EXPOSE(exportDebug)
	EXPOSE(close)
#undef EXPOSE
};

WString Wide(std::string const& text) {
	return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}

bool MeasureText(AssStyle *style, std::string const& text, double& width, double& height,
				 double& descent, double& leading) {
	return Automation4::CalculateAutomationTextExtents(*style, text, width, height, descent, leading);
}

std::string StopText(mt::AnalyzeStopReason reason) {
	switch (reason) {
		case mt::AnalyzeStopReason::None: return _("Not started");
		case mt::AnalyzeStopReason::Completed: return _("Completed");
		case mt::AnalyzeStopReason::UserCanceled: return _("Canceled by user");
		case mt::AnalyzeStopReason::ConsecutiveFailures: return _("Stopped after repeated failures");
		case mt::AnalyzeStopReason::ProviderChanged: return _("Video changed");
		case mt::AnalyzeStopReason::FrameUnavailable: return _("Frame unavailable");
		case mt::AnalyzeStopReason::DecodeError: return _("Decode error");
		case mt::AnalyzeStopReason::Error: return _("Error");
	}
	throw std::logic_error("Unknown motion tracking stop reason");
}
}

class MotionTrackDialog::Impl {
	public:
	SubtitleDocument& document;
	VideoSession& session;
	std::unique_ptr<MotionWindow> window;
	std::unique_ptr<SceneChangeProgressDialog> progress;
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::InteractionSink> interactions;
	MotionTrackDialogCallbacks callbacks;
	EventConnections connections;
	agi::ui::UiActivationScope activation;
	std::map<std::string, GuiControl *, std::less<>> controls;
	std::array<generated::NumericSpinner *, 7> numbers{};
	MotionTrackDialogSnapshot state;
	mt::RoiRect roi{.x = 40, .y = 30, .w = 24, .h = 16};
	mt::RoiRideAnchor anchor;
	std::shared_ptr<const mt::MotionTrackSnapshot> snapshot;
	std::shared_ptr<const visual_motion_track::PlanPreviewData> plan_preview;
	std::string message;
	bool open = false;
	bool syncing = false;
	bool invalidated = false;
	bool applying = false;
	bool modal = false;
	bool allow_close = false;
	bool persisted = false;

	Impl(SubtitleDocument& document, VideoSession& session,
		 std::shared_ptr<agi::FileDialogService> files, std::shared_ptr<agi::InteractionSink> interactions,
		 MotionTrackDialogCallbacks callbacks)
		: document(document), session(session), window(std::make_unique<MotionWindow>()),
		  files(std::move(files)), interactions(std::move(interactions)), callbacks(std::move(callbacks)) {
		if (!this->callbacks.presented_frame)
			throw std::invalid_argument("Motion tracking requires an actual presented frame provider");
		BindLocalization(*window);
		if (!this->files)
			this->files = CreateFileDialogService(*window, activation.GetLifetime());
		if (!this->interactions)
			this->interactions = CreateInteractionSink(*window, activation.GetLifetime());
		numbers = {window->roiX, window->roiY, window->roiW, window->roiH,
				   window->epsilon, window->decimals, window->smooth};
		std::array names{"roiX", "roiY", "roiW", "roiH", "epsilon", "decimals", "smooth"};
		for (std::size_t i = 0; i < numbers.size(); ++i) {
			auto *field = numbers[i];
			ConfigureNumericSpinner(*field);
			field->SetDecimalPlaces(i == 4 ? 2 : 0);
			field->SetStepValue(i == 4 ? 0.01 : 1);
			field->SetMinimum(i < 2 ? 0 : i < 4 ? visual_motion_track::RoiMinSide
									  : i == 4  ? 0.01
												: 0);
			field->SetMaximum(i < 2 ? 32767 : i < 4 ? visual_motion_track::RoiMaxSide
										  : i == 4  ? 10
										  : i == 5  ? 6
													: 15);
			controls.emplace(names[i], field->GetTextEditor());
			controls.emplace(std::string(names[i]) + "Up", field->GetIncreaseButton());
			controls.emplace(std::string(names[i]) + "Down", field->GetDecreaseButton());
			connections.Listen(field->TextChanged, [this, i](auto *, auto&) {
				if (!syncing)
					Run([this, i] { if (i < 4) ReadRoi(); else OptionsChanged(); });
			});
		}
		for (auto const *text : {N_("Forward"), N_("Backward"), N_("Both")})
			window->directionItems->GetItems().Add(Ptr(new list::TextItem(Tr(text))));
		for (auto const *text : {N_("Translation"), N_("Similarity"), N_("Affine"), N_("Homography")})
			window->modelItems->GetItems().Add(Ptr(new list::TextItem(Tr(text))));
		for (auto const *text : {N_("Compact"), N_("Exact")})
			window->applyModeItems->GetItems().Add(Ptr(new list::TextItem(Tr(text))));
		syncing = true;
		window->direction->SetSelectedIndex(std::clamp<std::int64_t>(OPT_GET("Tool/Motion Track/Direction")->GetInt(), 0, 2));
		window->model->SetSelectedIndex(std::clamp<std::int64_t>(OPT_GET("Tool/Motion Track/Model")->GetInt(), 0, 3));
		window->applyMode->SetSelectedIndex(std::clamp<std::int64_t>(OPT_GET("Tool/Motion Track/Apply Mode")->GetInt(), 0, 1));
		window->templateRefresh->SetSelected(OPT_GET("Tool/Motion Track/Template Refresh")->GetBool());
		window->stabilize->SetSelected(OPT_GET("Tool/Motion Track/Stabilize")->GetBool());
		window->growth->SetSelected(OPT_GET("Tool/Motion Track/Scale Border Shadow Blur")->GetBool());
		window->applyFad->SetSelected(OPT_GET("Tool/Motion Track/Apply Fad")->GetBool());
		window->epsilon->SetText(Wide(agi::format("%.2f", std::clamp(OPT_GET("Tool/Motion Track/Compact Error")->GetDouble(), 0.01, 10.0))));
		window->decimals->SetText(itow(std::clamp<std::int64_t>(OPT_GET("Tool/Motion Track/Position Decimals")->GetInt(), 0, 6)));
		window->smooth->SetText(itow(std::clamp<std::int64_t>(OPT_GET("Tool/Motion Track/Smooth Frames")->GetInt(), 0, 15)));
		SetRoi(roi, true);
		syncing = false;
#define MAP(name) controls.emplace(#name, window->name);
		MAP(direction)
		MAP(model)
		MAP(applyMode)
		MAP(templateRefresh)
		MAP(stabilize)
		MAP(growth)
		MAP(applyFad)
		MAP(preview)
		MAP(stats)
		MAP(analyze)
		MAP(apply)
		MAP(close)
#undef MAP
		controls.emplace("export", window->exportDebug);
		for (auto *combo : {window->direction, window->model, window->applyMode})
			connections.Listen(combo->SelectedIndexChanged, [this](auto *, auto&) { if (!syncing) Run([this] { OptionsChanged(); }); });
		for (auto *check : {window->templateRefresh, window->stabilize, window->growth, window->applyFad})
			connections.Listen(check->SelectedChanged, [this](auto *, auto&) { if (!syncing) Run([this] { OptionsChanged(); }); });
		connections.Listen(window->preview->SelectedChanged, [this](auto *, auto&) { if (!syncing) Run([this] { Preview(); }); });
		connections.Listen(window->analyze->Clicked, [this](auto *, auto&) { Run([this] { Analyze(); }); });
		connections.Listen(window->apply->Clicked, [this](auto *, auto&) { Run([this] { Apply(); }); });
		connections.Listen(window->exportDebug->Clicked, [this](auto *, auto&) { Run([this] { Export(); }); });
		connections.Listen(window->close->Clicked, [this](auto *, auto&) { Run([this] { Close(); }); });
		connections.Listen(window->WindowClosing, [this](auto *, GuiRequestEventArgs& args) {
			if (!allow_close) {
				args.cancel = true;
				Run([this] { Close(); });
			}
		});
		connections.Listen(window->WindowClosed, [this](auto *, auto&) { open = false; });
		connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
			if (!args.handled && !args.ctrl && !args.alt && !args.shift && !args.osSuper && args.code == VKEY::KEY_ESCAPE) {
				args.handled = true;
				Run([this] { Close(); });
			}
		});
		activation.AddConnection(document.AddCommitDetailsListener([this](AssFileCommitDetails const&) {
			if (open && !applying && !this->document.IsApplyingMotionTrack() && state.target_identity &&
				!this->document.MotionTrackSourceCurrent(state.target_identity, this->session.Snapshot().summary.timecodes))
				Run([this] { InvalidateSource(); });
		}));
		Refresh();
		window->ForceCalculateSizeImmediately();
		window->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	}

	~Impl() {
		activation.Deactivate();
		if (state.busy)
			session.CancelMotionTrack(state.job_id);
		session.ResetMotionTrack();
		document.ClearMotionTrackSource();
		if (open)
			Persist();
		if (callbacks.reset_overlay)
			callbacks.reset_overlay();
		callbacks = {};
		progress.reset();
		connections.DisconnectAll();
	}

	void Run(std::function<void()> const& action) {
		try {
			action();
		}
		catch (...) {
			if (callbacks.report_error)
				callbacks.report_error(std::current_exception());
			else
				throw;
		}
	}

	[[nodiscard]] mt::TrackDirection Direction() const {
		return static_cast<mt::TrackDirection>(std::clamp<vint>(window->direction->GetSelectedIndex(), 0, 2));
	}

	[[nodiscard]] mt::TrackModel Model() const {
		constexpr std::array models{mt::TrackModel::Translation, mt::TrackModel::Similarity, mt::TrackModel::Affine, mt::TrackModel::Homography};
		return models.at(static_cast<std::size_t>(std::clamp<vint>(window->model->GetSelectedIndex(), 0, 3)));
	}

	[[nodiscard]] bool ValuesValid() const {
		return std::ranges::all_of(numbers.begin(), numbers.end() - 1, [](auto *field) { return field->GetValid(); }) &&
			   (Model() != mt::TrackModel::Translation || window->smooth->GetValid());
	}

	[[nodiscard]] bool MediaCurrent() const {
		auto const& video = session.Snapshot();
		return video.loaded && !video.opening && video.source_generation == state.source_generation &&
			   video.timing_revision == state.timing_revision;
	}

	[[nodiscard]] bool SourceCurrent() const {
		return MediaCurrent() && state.target_identity && !invalidated &&
			   document.MotionTrackSourceCurrent(state.target_identity, session.Snapshot().summary.timecodes);
	}

	[[nodiscard]] bool ReadyResult() const {
		return open && !state.busy && !state.closing && !modal && ValuesValid() && snapshot &&
			   mt::MotionTrackSettingsMatch(*snapshot, Direction(), Model()) && SourceCurrent();
	}

	void OverlayChanged() {
		if (open && callbacks.overlay_changed)
			callbacks.overlay_changed();
	}

	void ClearPreview() {
		plan_preview.reset();
		bool const previous = syncing;
		syncing = true;
		window->preview->SetSelected(false);
		syncing = previous;
	}

	void Refresh() {
		bool const idle = open && !state.busy && !state.closing && !modal;
		window->SetIdle(idle);
		window->SetTranslation(Model() == mt::TrackModel::Translation);
		window->SetStabilizationAvailable(Model() == mt::TrackModel::Translation || Model() == mt::TrackModel::Similarity);
		window->SetGrowthAvailable(Model() == mt::TrackModel::Similarity && window->applyMode->GetSelectedIndex() == 1);
		window->SetAnalyzeEnabled(idle && ValuesValid() && session.CanAnalyzeMotionTrack() && callbacks.presented_frame().has_value());
		window->SetApplyEnabled(ReadyResult() && snapshot->success_count > 0);
		window->SetExportEnabled(ReadyResult() && !snapshot->samples.empty());
		std::string text = message;
		if (snapshot) {
			if (!text.empty())
				text += "\n";
			text += FormatTr("OK/failed: {}/{}\nSeed frame: {}\nStop reason: {}",
							 snapshot->success_count, snapshot->failure_count, snapshot->backend_seed_frame, StopText(snapshot->stop_reason));
			if (!mt::MotionTrackSettingsMatch(*snapshot, Direction(), Model()))
				text += "\n" + _("The model or direction changed; run Analyze before Apply or preview.");
			if (!snapshot->diagnostic_message.empty())
				text += "\n" + FormatTr("Diagnostic: {}", snapshot->diagnostic_message);
		}
		if (state.busy)
			text += (text.empty() ? "" : "\n") + FormatTr("Tracking: {} of {} frames", state.done, state.total);
		window->SetStatsText(Wide(text));
	}

	void ReadRoi() {
		if (state.busy || state.closing)
			return;
		if (std::ranges::all_of(numbers.begin(), numbers.begin() + 4, [](auto *field) { return field->GetValid(); })) {
			roi = {.x = static_cast<int>(numbers[0]->GetParsedValue().Value()), .y = static_cast<int>(numbers[1]->GetParsedValue().Value()), .w = static_cast<int>(numbers[2]->GetParsedValue().Value()), .h = static_cast<int>(numbers[3]->GetParsedValue().Value())};
			auto const frame = callbacks.presented_frame();
			anchor = snapshot && frame ? mt::RideAnchorAtFrame(*snapshot, *frame) : mt::RoiRideAnchor{};
			message.clear();
		}
		ClearPreview();
		Refresh();
		OverlayChanged();
	}

	void SetRoi(mt::RoiRect value, bool reanchor) {
		if (state.busy || state.closing)
			return;
		if (value.w < visual_motion_track::RoiMinSide || value.w > visual_motion_track::RoiMaxSide ||
			value.h < visual_motion_track::RoiMinSide || value.h > visual_motion_track::RoiMaxSide)
			throw std::invalid_argument("Motion tracking ROI sides are outside the shared contract");
		roi = value;
		if (reanchor) {
			auto const frame = callbacks.presented_frame();
			anchor = snapshot && frame ? mt::RideAnchorAtFrame(*snapshot, *frame) : mt::RoiRideAnchor{};
		}
		bool const previous = syncing;
		syncing = true;
		auto restore = agi::make_scope_exit([&] { syncing = previous; });
		std::array values{roi.x, roi.y, roi.w, roi.h};
		for (std::size_t i = 0; i < values.size(); ++i) {
			if (i < 2) {
				numbers[i]->SetMinimum(std::min(0, values[i]));
				numbers[i]->SetMaximum(std::max(32767, values[i]));
			}
			numbers[i]->SetText(itow(values[i]));
		}
		ClearPreview();
		Refresh();
		OverlayChanged();
	}

	void OptionsChanged() {
		if (state.busy || state.closing)
			return;
		message.clear();
		ClearPreview();
		Refresh();
		OverlayChanged();
	}

	bool Confirm(std::string const& text, agi::InteractionIcon icon = agi::InteractionIcon::Question) {
		auto const weak = activation.GetLifetime();
		modal = true;
		Refresh();
		auto restore = agi::make_scope_exit([this, weak] {
			if (!weak.expired()) {
				modal = false;
				Refresh();
			}
		});
		auto const answer = interactions->Request({.title = _("Motion Track"), .message = text, .buttons = agi::InteractionButtons::YesNo, .icon = icon});
		return !weak.expired() && open && !state.closing && answer == agi::InteractionResult::Yes;
	}

	void Analyze() {
		if (!open || state.busy || state.closing || modal || !ValuesValid() || !session.CanAnalyzeMotionTrack())
			return;
		if (callbacks.stop_playback)
			callbacks.stop_playback();
		auto const& video = session.Snapshot();
		auto const frame = callbacks.presented_frame();
		if (!frame || !video.loaded || video.width < visual_motion_track::RoiMinSide || video.height < visual_motion_track::RoiMinSide) {
			message = _("A drawn video frame of sufficient size is required.");
			Refresh();
			return;
		}
		auto const prepared = document.PrepareMotionTrackSource(video.summary.timecodes, video.frame_count);
		if (!prepared) {
			message = _("Select at least one non-comment subtitle with a nonempty video time range.");
			Refresh();
			return;
		}
		auto const generation = video.source_generation;
		auto const timing = video.timing_revision;
		auto const revision = document.Revision();
		auto const range = mt::CheckDecodeInterval(prepared->decode_interval);
		if (range == mt::RangeCheck::TooLong) {
			message = _("The tracking range exceeds 10000 frames and cannot be analyzed.");
			Refresh();
			return;
		}
		if (range == mt::RangeCheck::NeedsConfirmation &&
			!Confirm(_("The tracking range exceeds 1500 frames and may take a while.\nContinue?"), agi::InteractionIcon::Warning))
			return;
		if (document.Revision() != revision || callbacks.presented_frame() != frame || session.Snapshot().source_generation != generation ||
			session.Snapshot().timing_revision != timing || !session.CanAnalyzeMotionTrack() || !open || state.closing) {
			message = _("The source changed while preparing tracking; run Analyze again.");
			Refresh();
			return;
		}
		int const seed = std::clamp(*frame, prepared->decode_interval.first, prepared->decode_interval.last);
		auto seeded_roi = snapshot && MediaCurrent() ? mt::MapRoiToFrame(*snapshot, seed, roi, anchor) : roi;
		seeded_roi.w = std::clamp(seeded_roi.w, visual_motion_track::RoiMinSide, std::min(visual_motion_track::RoiMaxSide, video.width));
		seeded_roi.h = std::clamp(seeded_roi.h, visual_motion_track::RoiMinSide, std::min(visual_motion_track::RoiMaxSide, video.height));
		seeded_roi.x = std::clamp(seeded_roi.x, 0, video.width - seeded_roi.w);
		seeded_roi.y = std::clamp(seeded_roi.y, 0, video.height - seeded_roi.h);
		auto capture = document.CaptureMotionTrackSource(video.summary.timecodes, video.frame_count, true);
		if (!capture || capture->revision != revision || capture->target_ids != prepared->target_ids)
			throw std::logic_error("Motion tracking preflight changed without an intervening event");
		VideoMotionTrackRequest request{
			.domains = {.decode_interval = capture->decode_interval, .direction_domain = capture->decode_interval, .video_frame_count = video.frame_count, .storage_width = video.width, .storage_height = video.height, .search_radius_override = static_cast<int>(std::clamp<std::int64_t>(OPT_GET("Tool/Motion Track/Search Radius")->GetInt(), 0, std::numeric_limits<int>::max()))},
			.roi = seeded_roi,
			.direction = Direction(),
			.model = Model(),
			.template_refresh = Model() == mt::TrackModel::Translation && window->templateRefresh->GetSelected(),
			.seed_frame = seed,
			.source_generation = generation,
			.timing_revision = timing,
			.target_identity = capture->identity,
			.continue_job = state.job_id && snapshot && !invalidated ? std::optional(state.job_id) : std::nullopt};
		auto const weak = activation.GetLifetime();
		auto const job = session.AnalyzeMotionTrack(request, [this, weak](VideoMotionTrackEvent event) {
			if (!weak.expired())
				Run([this, event = std::move(event)] { OnEvent(event); });
		});
		if (!job)
			throw std::logic_error("Motion tracking admission changed without an intervening event");
		snapshot.reset();
		anchor = {};
		SetRoi(seeded_roi, false);
		state.job_id = *job;
		state.source_generation = generation;
		state.timing_revision = timing;
		state.target_identity = capture->identity;
		state.done = 0;
		state.total = capture->decode_interval.last - capture->decode_interval.first + 1;
		state.terminal = false;
		state.continued = false;
		state.cancelling = false;
		state.busy = true;
		invalidated = false;
		message.clear();
		ClearPreview();
		progress = std::make_unique<SceneChangeProgressDialog>([this] { Run([this] { Cancel(); }); }, true, _("Motion Track"), _("Tracking..."));
		progress->Update({.message = _("Tracking..."), .fraction = 0.0});
		progress->Show(*window);
		Refresh();
		OverlayChanged();
	}

	void OnEvent(VideoMotionTrackEvent const& event) {
		if (event.job_id != state.job_id || event.source_generation != state.source_generation ||
			event.timing_revision != state.timing_revision || event.target_identity != state.target_identity || state.terminal)
			return;
		state.done = event.done;
		state.total = event.total;
		state.continued = event.continued;
		if (!invalidated && MediaCurrent()) {
			snapshot = event.snapshot;
			anchor = event.roi_anchor;
		}
		if (progress)
			progress->Update({.message = event.terminal ? StopText(event.stop_reason) : _("Tracking..."),
							  .fraction = event.total > 0 ? std::optional(static_cast<double>(event.done) / event.total) : std::nullopt},
							 state.cancelling);
		if (event.terminal) {
			state.terminal = true;
			state.busy = false;
			state.cancelling = false;
			++state.completion_count;
			if (progress)
				progress->Close();
			if (invalidated || !MediaCurrent())
				snapshot.reset();
			else if (event.stop_reason == mt::AnalyzeStopReason::UserCanceled || event.stop_reason == mt::AnalyzeStopReason::ConsecutiveFailures)
				message = _("Move the ROI back onto the object and Analyze again to continue from it.");
			if (state.closing)
				agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { FinishClose(); });
		}
		Refresh();
		OverlayChanged();
		if (event.error && callbacks.report_error)
			callbacks.report_error(event.error);
	}

	void Cancel() {
		if (!state.busy || state.cancelling)
			return;
		state.cancelling = true;
		session.CancelMotionTrack(state.job_id);
		Refresh();
	}

	[[nodiscard]] std::optional<mt::ApplyPlanInput> ApplyInput(bool require_success = true) const {
		if (!ReadyResult() || (require_success && snapshot->success_count <= 0))
			return {};
		mt::ApplyPlanInput input;
		mt::FillApplyInputFromSnapshot(input, *snapshot);
		auto const& video = session.Snapshot();
		input.storage_width = video.width;
		input.storage_height = video.height;
		mt::FillApplyInputScriptResolution(input, *document.ReadOnlyFile());
		input.timecodes = video.summary.timecodes;
		input.video_frame_count = video.frame_count;
		input.seed_time_ms = input.timecodes.TimeAtFrame(snapshot->origin_seed_frame, agi::vfr::START);
		input.options.mode = window->applyMode->GetSelectedIndex() == 1 ? mt::ApplyMode::Exact : mt::ApplyMode::Compact;
		input.options.compact_epsilon = window->epsilon->GetParsedValue().Value();
		input.options.position_decimals = static_cast<int>(window->decimals->GetParsedValue().Value());
		input.options.smooth_frames = Model() == mt::TrackModel::Translation ? static_cast<int>(window->smooth->GetParsedValue().Value()) : 0;
		input.options.stabilization.enable = (Model() == mt::TrackModel::Translation || Model() == mt::TrackModel::Similarity) && window->stabilize->GetSelected();
		bool const growth = Model() == mt::TrackModel::Similarity && input.options.mode == mt::ApplyMode::Exact && window->growth->GetSelected();
		input.options.scale_border = growth;
		input.options.scale_shadow = growth;
		input.options.scale_blur = growth;
		input.options.apply_fad = Model() == mt::TrackModel::Translation && window->applyFad->GetSelected();
		input.text_extents = &MeasureText;
		return input;
	}

	void Apply() {
		auto input = ApplyInput();
		if (!input)
			return;
		auto const identity = state.target_identity;
		auto const revision = document.Revision();
		auto const plan = document.BuildMotionTrackPlan(identity, *input);
		if (snapshot->stop_reason != mt::AnalyzeStopReason::Completed &&
			!Confirm(_("The trajectory is incomplete (tracking was interrupted).\nApplying will fail unless every needed frame is covered.\n\nTry to apply anyway?"), agi::InteractionIcon::Warning))
			return;
		auto current = [&] {
			if (identity == state.target_identity && document.Revision() == revision && SourceCurrent() && open && !state.closing)
				return true;
			message = _("The source or selection changed while confirming; prepare Apply again.");
			Refresh();
			return false;
		};
		if (!current())
			return;
		if (!plan.has_mutations()) {
			message = plan.message.empty() ? _("The trajectory does not cover every required frame.") : _(plan.message.c_str());
			Refresh();
			return;
		}
		if (plan.needs_confirmation() && !Confirm(FormatTr("This will create {} events.\nContinue?", plan.event_count)))
			return;
		if (!current())
			return;
		if (!plan.needs_manual_review.empty() &&
			!Confirm(FormatTr("{} lines need a manual geometry review after applying.\nApply anyway?", plan.needs_manual_review.size()), agi::InteractionIcon::Warning))
			return;
		if (!current())
			return;
		applying = true;
		auto restore = agi::make_scope_exit([this] { applying = false; });
		std::string failure;
		try {
			bool const applied = document.ApplyMotionTrackPlan(identity, revision, plan, input->timecodes, failure);
			message = applied ? _("Motion track applied.") : failure;
		}
		catch (mt::MotionTrackApplyPublicationError const&) {
			message = _("Motion track was applied, but updating the editor failed. Do not apply again to retry the update.");
		}
		ClearPreview();
		Refresh();
		OverlayChanged();
	}

	void Preview() {
		if (!window->preview->GetSelected()) {
			plan_preview.reset();
			OverlayChanged();
			return;
		}
		auto input = ApplyInput();
		if (!input) {
			ClearPreview();
			Refresh();
			return;
		}
		auto const plan = document.BuildMotionTrackPlan(state.target_identity, *input);
		if (!plan.has_mutations()) {
			message = plan.message.empty() ? _("Plan preview is unavailable.") : _(plan.message.c_str());
			ClearPreview();
			Refresh();
			OverlayChanged();
			return;
		}
		plan_preview = visual_motion_track::BuildPlanPreview(plan, input->storage_width, input->storage_height,
															 input->script_width, input->script_height);
		message.clear();
		Refresh();
		OverlayChanged();
	}

	void Export() {
		auto input = ApplyInput(false);
		if (!input)
			return;
		auto const plan = document.BuildMotionTrackPlan(state.target_identity, *input);
		std::ostringstream buffer;
		document.ExportMotionTrackDebug(buffer, state.target_identity, *input, plan, snapshot.get(), GetAegisubShortVersionString());
		if (!Confirm(_("The debug file contains the original selected subtitle text, font names, tracking samples and current apply settings.\nIt does not include video, audio, unrelated subtitles or project file paths.\n\nReview subtitle content before sharing this file. Continue?"), agi::InteractionIcon::Info))
			return;
		auto const weak = activation.GetLifetime();
		auto const file_service = files;
		modal = true;
		Refresh();
		auto restore = agi::make_scope_exit([this, weak] {
			if (!weak.expired()) {
				modal = false;
				Refresh();
			}
		});
		auto const path = file_service->RequestSaveFile({.title = _("Export Motion Track debug data"),
														 .default_filename = "motion-track-debug.json",
														 .default_extension = "json",
														 .wildcard = _("JSON files (*.json)|*.json")});
		if (weak.expired() || path.empty())
			return;
		agi::io::Save output(path);
		output.Get() << buffer.str();
		if (!output.Get())
			throw std::runtime_error(_("Could not write Motion Track debug data."));
		output.Close();
	}

	void Persist() {
		if (persisted)
			return;
		OPT_SET("Tool/Motion Track/Direction")->SetInt(window->direction->GetSelectedIndex());
		OPT_SET("Tool/Motion Track/Model")->SetInt(window->model->GetSelectedIndex());
		OPT_SET("Tool/Motion Track/Apply Mode")->SetInt(window->applyMode->GetSelectedIndex());
		if (window->epsilon->GetValid())
			OPT_SET("Tool/Motion Track/Compact Error")->SetDouble(window->epsilon->GetParsedValue().Value());
		if (window->decimals->GetValid())
			OPT_SET("Tool/Motion Track/Position Decimals")->SetInt(static_cast<std::int64_t>(window->decimals->GetParsedValue().Value()));
		if (window->smooth->GetValid())
			OPT_SET("Tool/Motion Track/Smooth Frames")->SetInt(static_cast<std::int64_t>(window->smooth->GetParsedValue().Value()));
		OPT_SET("Tool/Motion Track/Template Refresh")->SetBool(window->templateRefresh->GetSelected());
		OPT_SET("Tool/Motion Track/Stabilize")->SetBool(window->stabilize->GetSelected());
		OPT_SET("Tool/Motion Track/Scale Border Shadow Blur")->SetBool(window->growth->GetSelected());
		OPT_SET("Tool/Motion Track/Apply Fad")->SetBool(window->applyFad->GetSelected());
		persisted = true;
	}

	void RebindOwner(GuiWindow& owner) {
		bool const changed_owner = window->GetNativeWindow()->GetParent() != owner.GetNativeWindow();
		window->GetNativeWindow()->SetParent(owner.GetNativeWindow());
		if (!open || changed_owner) {
			window->ForceCalculateSizeImmediately();
			window->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
			auto const bounds = owner.GetNativeWindow()->GetBounds();
			auto const size = window->GetNativeWindow()->GetBounds().GetSize();
			window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
		}
	}

	void Show(GuiWindow& owner) {
		if (state.closing)
			return;
		RebindOwner(owner);
		if (!open) {
			allow_close = false;
			persisted = false;
			open = true;
		}
		Refresh();
		window->Show();
		window->GetNativeWindow()->SetActivate();
		if (callbacks.ensure_overlay)
			callbacks.ensure_overlay();
		OverlayChanged();
	}

	void Close() {
		if (!open || state.closing)
			return;
		state.closing = true;
		Persist();
		if (state.busy) {
			Cancel();
			Refresh();
			return;
		}
		FinishClose();
	}

	void FinishClose() {
		if (state.busy)
			return;
		session.ResetMotionTrack();
		document.ClearMotionTrackSource();
		snapshot.reset();
		plan_preview.reset();
		anchor = {};
		state.target_identity = 0;
		if (callbacks.reset_overlay)
			callbacks.reset_overlay();
		allow_close = true;
		window->Close();
		state.closing = false;
	}

	void InvalidateSource() {
		invalidated = true;
		ClearPreview();
		snapshot.reset();
		anchor = {};
		document.ClearMotionTrackSource();
		session.ResetMotionTrack();
		if (state.busy)
			state.cancelling = true;
		message = _("The video, subtitles or timecodes changed; run Analyze again.");
		Refresh();
		OverlayChanged();
	}
};

MotionTrackDialog::MotionTrackDialog(SubtitleDocument& document, VideoSession& session,
									 std::shared_ptr<agi::FileDialogService> files,
									 std::shared_ptr<agi::InteractionSink> interactions,
									 MotionTrackDialogCallbacks callbacks)
	: impl(std::make_unique<Impl>(document, session, std::move(files), std::move(interactions), std::move(callbacks))) {}
MotionTrackDialog::~MotionTrackDialog() = default;
void MotionTrackDialog::Show(GuiWindow& owner) { impl->Show(owner); }
void MotionTrackDialog::RebindOwner(GuiWindow& owner) { impl->RebindOwner(owner); }
void MotionTrackDialog::Close() { impl->Close(); }
void MotionTrackDialog::InvalidateSource() { impl->InvalidateSource(); }
void MotionTrackDialog::SynchronizePresentedFrame() { impl->Refresh(); }
bool MotionTrackDialog::IsOpen() const { return impl->open; }
bool MotionTrackDialog::IsBusy() const { return impl->state.busy; }
bool MotionTrackDialog::IsModal() const { return impl->modal; }
GuiWindow *MotionTrackDialog::GetWindow() const { return impl->window.get(); }
GuiControl *MotionTrackDialog::GetControl(std::string_view name) const {
	auto const found = impl->controls.find(name);
	return found == impl->controls.end() ? nullptr : found->second;
}
SceneChangeProgressDialog *MotionTrackDialog::GetProgressDialog() const { return impl->progress.get(); }
MotionTrackDialogSnapshot MotionTrackDialog::DebugSnapshot() const { return impl->state; }
motion_track::RoiRect MotionTrackDialog::OverlayRoi() const { return impl->roi; }
motion_track::RoiRideAnchor MotionTrackDialog::OverlayRoiAnchor() const { return impl->anchor; }
void MotionTrackDialog::SetOverlayRoi(motion_track::RoiRect roi, bool reanchor) { impl->SetRoi(roi, reanchor); }
std::shared_ptr<const motion_track::MotionTrackSnapshot> MotionTrackDialog::CaptureForOverlay() const { return impl->snapshot; }
std::shared_ptr<const visual_motion_track::PlanPreviewData> MotionTrackDialog::CapturePlanPreview() const { return impl->plan_preview; }
}
