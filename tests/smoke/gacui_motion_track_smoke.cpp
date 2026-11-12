#include "gacui_owned_io.h"
#include "gacui_window_capture.h"

#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "motion_track/session.h"
#include "options.h"
#include "perspective_ass_state.h"
#include "subtitle_grid_folding.h"
#include "ui_services.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/motion_track_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/scenechange_progress_dialog.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/video_window.h"
#include "visual_tool_motion_track_shared.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace aegisub::gacui::motion_track_smoke {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui::smoke;
using Clock = std::chrono::steady_clock;
namespace mt = aegisub::motion_track;

void Require(bool value, std::string_view message) {
	if (!value)
		throw std::runtime_error(std::string(message));
}

std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& failure) {
		return failure.GetMessage();
	}
	catch (std::exception const& failure) {
		return failure.what();
	}
	catch (vl::Error const& failure) {
		auto const text = vl::wtou8(vl::WString(failure.Description()));
		return {reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length())};
	}
	catch (...) {
		return "Unexpected non-standard Motion Track smoke exception";
	}
}

std::vector<std::string> Entries(SubtitleDocument const& document) {
	std::vector<std::string> result;
	for (auto const& line : document.ReadOnlyFile()->Events)
		result.push_back(line.GetEntryData());
	return result;
}

class FileDialogs final : public agi::FileDialogService {
	public:
	int saves = 0;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override {
		throw std::runtime_error("Unexpected tracking Open dialog");
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override {
		throw std::runtime_error("Unexpected tracking multi-file dialog");
	}
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override {
		++saves;
		return "motion-track-debug.json";
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override {
		throw std::runtime_error("Unexpected tracking directory dialog");
	}
};

void WriteFixture() {
	std::ofstream subtitles("motion-track.ass", std::ios::binary);
	subtitles << "[Script Info]\nScriptType: v4.00+\nPlayResX: 192\nPlayResY: 128\n"
				 "[V4+ Styles]\n"
				 "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
				 "Style: Default,Arial,14,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,7,0,0,0,1\n"
				 "[Events]\n"
				 "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
				 "Dialogue: 7,0:00:00.00,0:00:01.60,Default,Anchor,1,2,3,,{=0}{\\an7\\pos(15,100)\\p1}m 0 0 l 9 0 9 5 0 5\n"
				 "Dialogue: 2,0:00:00.08,0:00:01.44,Default,TrackOne,4,5,6,,{\\an7\\pos(50,42)\\bord2\\1c&H00FFFF&\\p1}m 0 0 l 12 0 12 8 0 8\n"
				 "Dialogue: 3,0:00:00.16,0:00:01.36,Default,TrackTwo,7,8,9,,{\\an7\\pos(70,50)\\shad1\\p1}m 0 0 l 10 0 10 6 0 6\n"
				 "Comment: 4,0:00:00.00,0:00:01.60,Default,Comment,10,11,12,,comment sentinel\n"
				 "Dialogue: 5,0:00:02.00,0:00:03.00,Default,Bystander,13,14,15,,unselected sentinel\n"
				 "[Aegisub Extradata]\nData: 0,motion.anchor,eunaltered payload\n";
	subtitles.close();
	Require(static_cast<bool>(subtitles), "Could not save the Motion Track subtitle fixture");
	std::ofstream video("motion-track.y4m", std::ios::binary);
	video << "YUV4MPEG2 W192 H128 F25:1 Ip A1:1 C420jpeg\n";
	for (int frame = 0; frame < 40; ++frame) {
		video << "FRAME\n";
		for (int y = 0; y < 128; ++y)
			for (int x = 0; x < 192; ++x) {
				auto const world_x = static_cast<std::uint32_t>(x - frame + 512);
				auto const world_y = static_cast<std::uint32_t>(y - frame / 2 + 512);
				auto hash = world_x * 374761393u + world_y * 668265263u;
				hash = (hash ^ (hash >> 13)) * 1274126177u;
				hash ^= hash >> 16;
				video.put(static_cast<char>(32 + hash % 192));
			}
		for (int sample = 0; sample < 192 * 128 / 2; ++sample)
			video.put(static_cast<char>(128));
	}
	video.close();
	Require(static_cast<bool>(video), "Could not save the real textured Y4M fixture");
	std::ofstream timing("motion-track-replacement.txt", std::ios::binary);
	timing << "# timecode format v2\n";
	for (int frame = 0; frame < 40; ++frame)
		timing << frame * 41 << '\n';
	timing.close();
	Require(static_cast<bool>(timing), "Could not save replacement timecodes");
}

bool PrecisionPhase() {
	auto const *phase = std::getenv("AEGISUB_GACUI_MOTION_PRECISION");
	return phase && std::string_view(phase) == "1";
}

std::array<double, 9> PrecisionPose(mt::TrackModel model, int frame) {
	double const step = frame - 10;
	return {1 + 0.004 * step, 0.003 * step, 0,
			-0.002 * step, 1 - 0.003 * step, 0,
			model == mt::TrackModel::Homography ? 0.00008 * step : 0,
			model == mt::TrackModel::Homography ? -0.00005 * step : 0, 1};
}

void WritePrecisionVideo(char const *name, mt::TrackModel model) {
	std::ofstream output(std::string("motion-track-") + name + ".y4m", std::ios::binary);
	output << "YUV4MPEG2 W192 H128 F25:1 Ip A1:1 C420jpeg\n";
	for (int frame = 0; frame < 40; ++frame) {
		output << "FRAME\n";
		auto const matrix = PrecisionPose(model, frame);
		double const step = frame - 10;
		for (int y = 0; y < 128; ++y)
			for (int x = 0; x < 192; ++x) {
				double const dx = x - 95.5 - 0.8 * step;
				double const dy = y - 63.5 + 0.4 * step;
				double const a = matrix[0] - dx * matrix[6], b = matrix[1] - dx * matrix[7];
				double const c = matrix[3] - dy * matrix[6], d = matrix[4] - dy * matrix[7];
				double const determinant = a * d - b * c;
				Require(std::isfinite(determinant) && std::abs(determinant) > 0.1, "Precision fixture inverse projection is singular");
				double const u = (d * dx - b * dy) / determinant;
				double const v = (a * dy - c * dx) / determinant;
				double const value = 128 + 30 * std::sin(u * 0.19 + v * 0.07) + 24 * std::cos(v * 0.27 - u * 0.09) +
									 20 * std::sin(u * 0.41 + 1.7) * std::cos(v * 0.33 + 0.4);
				output.put(static_cast<char>(std::clamp(std::lround(value), 0L, 255L)));
			}
		for (int index = 0; index < 192 * 128 / 2; ++index)
			output.put(static_cast<char>(128));
	}
	output.close();
	Require(static_cast<bool>(output), "Cannot save analytic nontranslation video");
}

bool ReloadPhase() {
	auto const *phase = std::getenv("AEGISUB_GACUI_MOTION_RELOAD");
	return phase && std::string_view(phase) == "1";
}

class Smoke final {
	bool const reload = ReloadPhase();
	std::ofstream report{reload ? "motion-track-reload-result.txt" : "motion-track-result.txt"};
	std::ofstream states{reload ? "motion-track-reload-state.tsv" : "motion-track-state.tsv"};
	std::ofstream jobs{reload ? "motion-track-reload-jobs.tsv" : "motion-track-jobs.tsv"};
	std::exception_ptr failure;
	MainQueue queue{[this](std::exception_ptr const& error) {
		if (!failure)
			failure = error;
	}};
	AppRuntime runtime;
	SubtitleDocument document;
	std::shared_ptr<FileDialogs> files = std::make_shared<FileDialogs>();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<GuiWindow> detached;
	GuiCustomControl *pane = nullptr;
	std::unique_ptr<VideoWindow> video;
	std::unique_ptr<OwnedKeyIo> input;
	Clock::time_point const deadline = Clock::now() + std::chrono::seconds(180);
	std::vector<std::string> baseline;
	std::set<std::uint64_t> seen_jobs;
	bool completed = false;
	std::uint64_t ui_responses = 0;
	bool simulated_playing = false;
	std::uint64_t stop_count = 0;
	std::uint64_t stopped_dialog_job = 0;
	bool stopped_pending_job = false;

	[[nodiscard]] MotionTrackDialog& Dialog() const {
		auto *dialog = video->GetMotionTrackDialog();
		Require(dialog && dialog->IsOpen(), "The Motion Track dialog is not open");
		return *dialog;
	}

	void Check() {
		Require(Clock::now() < deadline, "Motion Track exceeded its non-resettable 180-second deadline");
		if (failure)
			std::rethrow_exception(failure);
		Require(!video || !video->HasPresentationFailed(), "The Motion Track video surface failed");
	}

	void Tick() {
		queue.Flush();
		auto& host = video->GetWindow();
		FlushOwnedWindowTasks(host, RequireIsolatedKeyDesktop, deadline);
		host.ForceCalculateSizeImmediately();
		if (auto *dialog = video->GetMotionTrackDialog(); dialog && dialog->IsOpen()) {
			FlushOwnedWindowTasks(*dialog->GetWindow(), RequireIsolatedKeyDesktop, deadline);
			DrainClose(*dialog->GetWindow());
			dialog->GetWindow()->ForceCalculateSizeImmediately();
			if (auto *progress = dialog->GetProgressDialog(); progress && progress->IsOpen()) {
				FlushOwnedWindowTasks(*progress->GetWindow(), RequireIsolatedKeyDesktop, deadline);
				DrainClose(*progress->GetWindow());
			}
		}
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		++ui_responses;
		Check();
	}

	void DrainClose(GuiWindow& owner) {
		auto *native = owner.GetNativeWindow();
		Require(native, "Motion Track close transaction has no native owner");
		auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE),
				"Motion Track close exceeded its finite native dispatch bound");
	}

	template <class Predicate>
	void Until(Predicate predicate, std::string_view message, bool job_wait = false) {
		auto const stop = job_wait ? deadline : std::min(deadline, Clock::now() + std::chrono::seconds(10));
		do {
			Tick();
			if (predicate())
				return;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		} while (Clock::now() < stop);
		throw std::runtime_error(std::string(message));
	}

	void Pass(char const *name) {
		Check();
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void Record(char const *stage) {
		auto const& session = video->Snapshot();
		auto const surface = video->DebugSurfaceSnapshot();
		auto *dialog = video->GetMotionTrackDialog();
		states << stage << '\t' << document.Revision() << '\t' << session.source_generation << '\t'
			   << session.timing_revision << '\t' << session.displayed_frame << '\t'
			   << surface.drawn_frame_number << '\t' << surface.upload_revision << '\t' << surface.drawn_revision
			   << '\t' << static_cast<bool>(surface.drawn_visual_tool_snapshot) << '\t'
			   << static_cast<bool>(dialog && dialog->IsOpen()) << '\t' << static_cast<bool>(dialog && dialog->IsBusy())
			   << '\t' << session.motion_track_job_id << '\t' << session.motion_track_pending << '\t' << ui_responses << '\n'
			   << std::flush;
	}

	void Drawn(bool interacting = false) {
		Until([&] {
			auto const surface = video->DebugSurfaceSnapshot();
			return video->IsCurrentFrameDrawn() && (interacting || !video->DebugVisualInteractionPending()) &&
				   surface.drawn_revision == surface.upload_revision &&
				   surface.drawn_frame_number == video->Snapshot().displayed_frame &&
				   surface.drawn_visual_tool_snapshot;
		},
			  "The intended Motion Track snapshot was not actually drawn");
	}

	static Point Center(GuiWindow& host, GuiControl *control, std::string_view name = "<unnamed>") {
		Require(control && control->GetEnabled() && control->GetVisuallyEnabled() && control->GetVisible(),
				"The intended Motion Track control is absent, hidden or disabled: " + std::string(name));
		auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
		auto const client = host.GetClientSize();
		Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 &&
					bounds.x2 <= client.x && bounds.y2 <= client.y,
				"The actual Motion Track control is outside its owning native client");
		for (auto *parent = control->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
			auto const ancestor = parent->GetGlobalBounds();
			Require(parent->GetVisible() && bounds.x1 >= ancestor.x1 && bounds.y1 >= ancestor.y1 &&
						bounds.x2 <= ancestor.x2 && bounds.y2 <= ancestor.y2,
					"The actual Motion Track control is clipped by an ancestor");
		}
		return {(bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2};
	}

	void Click(GuiWindow& host, GuiControl *control, std::string_view name = "<unnamed>") {
		FlushOwnedWindowTasks(host, RequireIsolatedKeyDesktop, deadline);
		host.ForceCalculateSizeImmediately();
		auto const point = Center(host, control, name);
		OwnedKeyIo io(host);
		io.Run(vl::WString(L"!LeftClick:") + vl::itow(point.x) + L"," + vl::itow(point.y));
		Check();
	}

	void Click(std::string_view name) {
		auto& dialog = Dialog();
		Click(*dialog.GetWindow(), dialog.GetControl(name), name);
	}

	void ExportWithNativeConsent() {
		auto *native = Dialog().GetWindow()->GetNativeWindow();
		auto owner = windows::GetWindowsForm(native)->GetWindowHandle();
		auto const thread_id = GetCurrentThreadId();
		std::atomic<bool> confirmed = false;
		auto const stop = std::min(deadline, Clock::now() + std::chrono::seconds(10));
		std::jthread consent([&, owner, thread_id, stop](std::stop_token const& cancellation) {
			struct Find {
				HWND owner;
				HWND dialog = nullptr;
			} state{.owner = owner};
			while (!cancellation.stop_requested() && Clock::now() < stop && !confirmed) {
				EnumThreadWindows(thread_id, [](HWND handle, LPARAM parameter) -> BOOL {
					auto& found = *reinterpret_cast<Find*>(parameter);
					wchar_t name[64]{};
					GetClassNameW(handle, name, 64);
					if (std::wstring_view(name) == L"#32770" && GetWindow(handle, GW_OWNER) == found.owner &&
						IsWindowVisible(handle) && GetDlgItem(handle, IDYES))
						found.dialog = handle;
					return found.dialog ? FALSE : TRUE; }, reinterpret_cast<LPARAM>(&state));
				if (state.dialog) {
					auto button = GetDlgItem(state.dialog, IDYES);
					if (IsWindowEnabled(button)) {
						SendMessageW(button, BM_CLICK, 0, 0);
						confirmed = true;
						return;
					}
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
			}
		});
		Click("export");
		consent.request_stop();
		consent.join();
		Require(confirmed && files->saves == 1, "Export did not pass its actual owned native consent and file-service boundary");
	}

	void Text(std::string_view name, wchar_t const *value) {
		auto& dialog = Dialog();
		auto *control = dynamic_cast<GuiSinglelineTextBox *>(dialog.GetControl(name));
		Require(control, "A Motion Track numeric editor is not the published real text control");
		Click(*dialog.GetWindow(), control, name);
		OwnedKeyIo io(*dialog.GetWindow());
		io.Run(L"!KeyPress:Ctrl+A");
		io.Run(vl::WString(L"!Type:") + value);
		io.Run(L"!KeyPress:Tab");
		Tick();
	}

	void Combo(std::string_view name, int index) {
		auto& dialog = Dialog();
		auto *control = dynamic_cast<GuiComboBoxListControl *>(dialog.GetControl(name));
		Require(control, "A Motion Track combo is not the published real list control");
		Click(*dialog.GetWindow(), control, name);
		OwnedKeyIo io(*dialog.GetWindow());
		io.Run(L"!KeyPress:Home");
		for (int i = 0; i < index; ++i)
			io.Run(L"!KeyPress:Down");
		io.Run(L"!KeyPress:Enter");
		auto *popup = control->GetSubMenu();
		DrainClose(*popup);
		Until([&] { return control->GetSelectedIndex() == index && !control->GetSubMenuOpening() && !popup->GetOpening(); },
			  "Native Motion Track combo input did not select its intended value");
		Drawn();
	}

	void Toggle(std::string_view name, bool selected) {
		auto *control = dynamic_cast<GuiSelectableButton *>(Dialog().GetControl(name));
		Require(control, "A Motion Track check is not a selectable button");
		if (control->GetSelected() != selected)
			Click(name);
		Require(control->GetSelected() == selected, "Native Motion Track toggle did not preserve its requested value");
	}

	Point StoragePoint(double x, double y) {
		Drawn();
		auto const state = video->DebugSurfaceSnapshot();
		auto const area = video->GetDisplayComposition()->GetCachedClientArea();
		auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
		Require(state.width > 0 && state.height > 0 && state.viewport.width > 0 && state.viewport.height > 0 &&
					state.logical_width == area.Width() && state.logical_height == area.Height(),
				"The Motion Track input mapping is not its actual drawn allocation");
		double const logical_x = (state.viewport.x + x * state.viewport.width / 192.0) * state.logical_width / state.width;
		double const logical_y = (state.height - state.viewport.y - state.viewport.height + y * state.viewport.height / 128.0) *
								 state.logical_height / state.height;
		return {bounds.x1 + static_cast<vl::vint>(std::lround(logical_x)), bounds.y1 + static_cast<vl::vint>(std::lround(logical_y))};
	}

	void Mouse(wchar_t const *verb, Point point) {
		input->Run(vl::WString(verb) + vl::itow(point.x) + L"," + vl::itow(point.y));
		Record("pointer");
	}

	void Roi(double x, double y, double width, double height) {
		Text("roiX", vl::itow(static_cast<vl::vint>(x)).Buffer());
		Text("roiY", vl::itow(static_cast<vl::vint>(y)).Buffer());
		Text("roiW", vl::itow(static_cast<vl::vint>(width)).Buffer());
		Text("roiH", vl::itow(static_cast<vl::vint>(height)).Buffer());
		Drawn();
		auto const actual = Dialog().OverlayRoi();
		Require(actual.x == x && actual.y == y && actual.w == width && actual.h == height,
				"Actual ROI editors did not publish their exact storage rectangle");
	}

	void CloseDialog() {
		if (auto *dialog = video->GetMotionTrackDialog(); dialog && dialog->IsOpen()) {
			Require(!dialog->IsBusy(), "Cannot retire the Motion dialog while a scenario job is still running");
			Click("close");
			Until([&] { return !video->GetMotionTrackDialog() || !video->GetMotionTrackDialog()->IsOpen(); },
				  "The modeless Motion Track dialog did not close");
		}
	}

	void Load(bool folded = true) {
		CloseDialog();
		document.Load("motion-track.ass");
		if (folded) {
			document.ApplyAutomationSelection({0, 1, 2}, 0);
			Require(document.ApplyFold(SubtitleFoldAction::Create), "Cannot create the real collapsed tracking source group");
			document.SaveAs("motion-track-folded.ass");
			document.Load("motion-track-folded.ass");
			document.ApplyAutomationSelection({1, 2, 3}, 0);
			Require(document.SourceToDisplayRow(1) < 0 && document.SourceToDisplayRow(2) < 0,
					"Tracking sources were not hidden by the collapsed grid projection");
		}
		else
			document.ApplyAutomationSelection({1, 2, 3}, 0);
		baseline = Entries(document);
		Require(!document.CanUndo(), "Tracking fixture preparation left subtitle history");
		video->Seek(10);
		Until([&] { return video->Snapshot().displayed_frame == 10 && video->IsCurrentFrameDrawn(); },
			  "The tracking seed frame was not actually drawn");
		video->ShowMotionTrack();
		Until([&] { return video->GetMotionTrackDialog() && video->GetMotionTrackDialog()->IsOpen(); },
			  "Motion Track did not open its modeless native window");
		Drawn();
		Roi(48, 40, 48, 40);
		Combo("direction", 2);
		Combo("model", 0);
		Combo("applyMode", 0);
		Toggle("preview", false);
		Toggle("templateRefresh", false);
		Text("decimals", L"2");
		Text("smooth", L"0");
		Text("epsilon", L"0.10");
		Drawn();
		Record("loaded");
	}

	void WriteSamples(char const *label, mt::MotionTrackSnapshot const& snapshot) {
		std::ofstream output(std::string("motion-track-") + label + "-samples.tsv");
		output << "frame\tmodel\tstatus\tcenter_x\tcenter_y\tconfidence\tresidual\n"
			   << std::setprecision(17);
		for (auto const& sample : snapshot.samples)
			output << sample.frame << '\t' << static_cast<int>(sample.model) << '\t' << static_cast<int>(sample.status) << '\t'
				   << sample.center_x << '\t' << sample.center_y << '\t' << sample.confidence << '\t' << sample.residual << '\n';
		output.close();
		Require(static_cast<bool>(output), "Could not retain complete Motion Track sample evidence");
	}

	std::shared_ptr<mt::MotionTrackSnapshot const> Analyze(char const *label) {
		Drawn();
		Until([&] { return Dialog().GetControl("analyze")->GetVisuallyEnabled(); },
			  "Analyze was not enabled after its intended snapshot was actually drawn");
		auto const original_entries = Entries(document);
		auto const original_revision = document.Revision();
		auto const before_job = Dialog().DebugSnapshot().job_id;
		auto const completed_before = Dialog().DebugSnapshot().completion_count;
		auto const response_start = ui_responses;
		auto const generation = video->Snapshot().source_generation;
		auto const timing = video->Snapshot().timing_revision;
		simulated_playing = true;
		video->SetPlaybackStatus({}, true, false);
		auto const stops_before = stop_count;
		Click("analyze");
		Require(!simulated_playing && stop_count == stops_before + 1 &&
					!stopped_pending_job && stopped_dialog_job == before_job,
				"Analyze did not synchronously stop host playback once before admitting its job");
		Until([&] { return Dialog().DebugSnapshot().job_id != before_job; },
			  "Analyze did not start a new identified tracking operation");
		auto const job = Dialog().DebugSnapshot().job_id;
		Require(job != 0 && seen_jobs.insert(job).second, "Analyze reused a previous tracking operation identity");
		Until([&] {
			auto const& state = video->Snapshot();
			auto const debug = Dialog().DebugSnapshot();
			Require(state.motion_track_job_id == (state.motion_track_pending ? job : 0) &&
						state.source_generation == generation && state.timing_revision == timing &&
						debug.job_id == job && debug.source_generation == generation && debug.timing_revision == timing,
					"A tracking operation changed media, timing or job identity before terminal completion");
			return !state.motion_track_pending && !debug.busy;
		},
			  "Analyze did not finish before the non-resettable operation deadline", true);
		auto snapshot = Dialog().CaptureForOverlay();
		auto const debug = Dialog().DebugSnapshot();
		Require(snapshot && !snapshot->analyze_running && snapshot->stop_reason == mt::AnalyzeStopReason::Completed,
				"Analyze did not publish a completed immutable tracking snapshot");
		Require(debug.job_id == job && debug.source_generation == generation && debug.timing_revision == timing &&
					debug.target_identity != 0 && debug.terminal && !debug.busy && !debug.cancelling &&
					debug.completion_count == completed_before + 1 && debug.done == debug.total,
				"Analyze terminal feedback did not belong to exactly one current job and document capture");
		Require(Entries(document) == original_entries && document.Revision() == original_revision,
				"Analyze changed the subtitle document or history");
		Require(ui_responses > response_start, "The actual UI queue did not respond while tracking");
		jobs << label << '\t' << job << '\t' << generation << '\t' << timing << '\t'
			 << snapshot->revision << '\t' << snapshot->samples.size() << '\t' << snapshot->success_count
			 << '\t' << snapshot->failure_count << '\t' << static_cast<int>(snapshot->stop_reason) << '\n'
			 << std::flush;
		WriteSamples(label, *snapshot);
		Drawn();
		return snapshot;
	}

	void RequireTrajectory(mt::MotionTrackSnapshot const& snapshot, mt::TrackModel model) {
		Require(snapshot.model == model && snapshot.storage_width == 192 && snapshot.storage_height == 128 &&
					snapshot.origin_seed_frame == 10 && snapshot.decode_interval.first == 2 && snapshot.decode_interval.last == 35,
				"Analyze did not retain selected hidden source domains and the actually drawn seed");
		Require(snapshot.samples.size() == 34 && snapshot.success_count == 34 && snapshot.failure_count == 0,
				"The textured real-video fixture did not cover every target frame with a valid sample");
		for (auto const& sample : snapshot.samples) {
			Require(sample.status == mt::TrackStatus::Ok && sample.model == model,
					"A completed native model trajectory contains invalid samples");
			double const expected_x = 71.5 + sample.frame - 10;
			double const expected_y = 59.5 + sample.frame / 2 - 5;
			Require(std::abs(sample.center_x - expected_x) <= 0.8 && std::abs(sample.center_y - expected_y) <= 0.8,
					"The real native backend lost the analytic textured translation");
		}
	}

	void RoiWorkflow();
	void FourModels();
	void NonTranslationPrecision();
	void CancelContinue();
	void ApplyHistory();
	void StaleSources();
	void HostAndOptions();
	void ReloadOptions();
	void RequirePersistedControls();

	public:
	void Run();
};

void Smoke::RoiWorkflow() {
	Load();
	auto const original = Entries(document);
	auto const revision = document.Revision();
	auto const first = StoragePoint(20, 16);
	auto const last = StoragePoint(62, 49);
	Mouse(L"!MouseMove:", first);
	Drawn();
	Mouse(L"!LeftDown:", first);
	Require(video->GetWindow().GetNativeWindow()->IsCapturing(), "A real-frame ROI band did not capture its native owner");
	Mouse(L"!LeftUp:", last);
	Drawn();
	auto roi = Dialog().OverlayRoi();
	Require(roi.x == 20 && roi.y == 16 && roi.w == 42 && roi.h == 33,
			"ROI release without a preceding motion did not apply its final native position");
	Require(!video->GetWindow().GetNativeWindow()->IsCapturing(), "ROI final release retained native capture");

	auto const inside = StoragePoint(35, 30);
	auto const translated = StoragePoint(43, 36);
	Mouse(L"!MouseMove:", inside);
	Drawn();
	Mouse(L"!LeftDown:", inside);
	Mouse(L"!MouseMove:", translated);
	Drawn(true);
	roi = Dialog().OverlayRoi();
	Require(roi.x == 28 && roi.y == 22 && roi.w == 42 && roi.h == 33,
			"Live ROI move did not preserve its dimensions and requested translation");
	video->GetWindow().GetNativeWindow()->ReleaseCapture();
	Tick();
	Mouse(L"!LeftUp:", translated);
	Drawn();
	auto const released = Dialog().OverlayRoi();
	Require(released.x == roi.x && released.y == roi.y && released.w == roi.w && released.h == roi.h,
			"Capture loss rolled back a live Motion Track ROI edit");

	auto const surface = video->DebugSurfaceSnapshot();
	auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
	auto const content_top = (surface.height - surface.viewport.y - surface.viewport.height) * surface.logical_height / surface.height;
	auto const content_left = surface.viewport.x * surface.logical_width / surface.width;
	Require(content_top > 12 || content_left > 12, "The ROI fixture did not create a real letterbox region");
	Point const letterbox = content_top > 12
								? Point(bounds.x1 + surface.logical_width / 2, bounds.y1 + 3)
								: Point(bounds.x1 + 3, bounds.y1 + surface.logical_height / 2);
	Mouse(L"!MouseMove:", letterbox);
	Drawn();
	Mouse(L"!LeftDown:", letterbox);
	auto const letterbox_interaction = video->DebugVisualInteractionSnapshot();
	Require(video->GetWindow().GetNativeWindow()->IsCapturing() && !letterbox_interaction.captured &&
				!letterbox_interaction.controller_interacting,
			"An empty letterbox press changed the SDK or Motion interaction owner");
	Mouse(L"!LeftUp:", letterbox);
	Drawn();
	Require(!video->GetWindow().GetNativeWindow()->IsCapturing(), "Letterbox release retained SDK capture");
	auto const after_letterbox = Dialog().OverlayRoi();
	Require(after_letterbox.x == roi.x && after_letterbox.y == roi.y && after_letterbox.w == roi.w && after_letterbox.h == roi.h &&
				Entries(document) == original && document.Revision() == revision && !document.CanUndo(),
			"ROI input altered subtitle history or changed its rectangle after a letterbox press");
	CaptureWindow(video->GetWindow(), "motion-track-roi.bmp");
	Pass("MotionTrackNativeRoiUsesDrawnFrameAndPreservesCaptureLossEdits");
}

void Smoke::NonTranslationPrecision() {
	for (auto const& [name, model] : std::array{std::pair{"affine-precision", mt::TrackModel::Affine}, std::pair{"homography-precision", mt::TrackModel::Homography}}) {
		CloseDialog();
		WritePrecisionVideo(name, model);
		auto const previous_generation = video->Snapshot().source_generation;
		video->Open(std::string("motion-track-") + name + ".y4m", "YUV4MPEG");
		Until([&] { return video->Snapshot().loaded && !video->Snapshot().opening && video->Snapshot().source_generation > previous_generation && video->IsCurrentFrameDrawn(); },
			  "Nontranslation fixture did not load and draw through the real provider");
		Load(false);
		Roi(56, 32, 80, 64);
		Combo("model", model == mt::TrackModel::Affine ? 2 : 3);
		Combo("applyMode", 1);
		Text("decimals", L"6");
		auto const snapshot = Analyze(name);
		Require(snapshot->model == model && snapshot->origin_seed_frame == 10 && snapshot->storage_width == 192 && snapshot->storage_height == 128 &&
					snapshot->decode_interval.first == 2 && snapshot->decode_interval.last == 35 && snapshot->samples.size() == 34 && snapshot->success_count == 34 && snapshot->failure_count == 0,
				"Nontranslation Analyze did not preserve every original target frame");
		std::ofstream evidence(std::string("motion-track-") + name + "-precision.tsv");
		evidence << "frame\tprobe_x\tprobe_y\texpected_x\texpected_y\tactual_x\tactual_y\terror\tcenter_x\tcenter_y\tm00\tm01\tm02\tm10\tm11\tm12\tm20\tm21\tm22\n"
				 << std::setprecision(17);
		std::set<int> frames;
		for (auto const& sample : snapshot->samples) {
			Require(sample.status == mt::TrackStatus::Ok && sample.model == model && sample.frame >= 2 && sample.frame <= 35 && frames.insert(sample.frame).second,
					"Nontranslation Analyze returned a failed, duplicated or foreign sample");
			auto const truth = PrecisionPose(model, sample.frame);
			auto const& actual = sample.transform.matrix;
			for (auto const& [x, y] : std::array{std::pair{0.0, 0.0}, std::pair{-39.5, -31.5}, std::pair{39.5, -31.5}, std::pair{39.5, 31.5}, std::pair{-39.5, 31.5}}) {
				double const tw = truth[6] * x + truth[7] * y + truth[8];
				double const aw = actual[6] * x + actual[7] * y + actual[8];
				Require(std::isfinite(aw) && std::abs(aw) > 0.1, "Tracked nontranslation probe has an invalid projective denominator");
				double const expected_x = 95.5 + 0.8 * (sample.frame - 10) + (truth[0] * x + truth[1] * y) / tw;
				double const expected_y = 63.5 - 0.4 * (sample.frame - 10) + (truth[3] * x + truth[4] * y) / tw;
				double const actual_x = 95.5 + (actual[0] * x + actual[1] * y + actual[2]) / aw;
				double const actual_y = 63.5 + (actual[3] * x + actual[4] * y + actual[5]) / aw;
				double const error = std::hypot(actual_x - expected_x, actual_y - expected_y);
				evidence << sample.frame << '\t' << x << '\t' << y << '\t' << expected_x << '\t' << expected_y << '\t' << actual_x << '\t' << actual_y << '\t' << error << '\t' << sample.center_x << '\t' << sample.center_y;
				for (double value : actual) evidence << '\t' << value;
				evidence << '\n'
						 << std::flush;
				Require(static_cast<bool>(evidence) && std::isfinite(error) && error <= 1.0, "Native nontranslation center/corner error exceeds one storage pixel");
			}
			double const center_error = std::hypot(sample.center_x - (95.5 + 0.8 * (sample.frame - 10)), sample.center_y - (63.5 - 0.4 * (sample.frame - 10)));
			Require(std::isfinite(center_error) && center_error <= 1.0, "Native nontranslation center error exceeds one storage pixel");
		}
		evidence.close();
		Require(static_cast<bool>(evidence), "Nontranslation precision evidence was not saved");
		auto const revision = document.Revision();
		Click("apply");
		Until([&] { return document.Revision() == revision + 1; }, "Native nontranslation Exact Apply did not commit one transaction");
		auto const applied = Entries(document);
		Require(applied != baseline && document.CanUndo(), "Nontranslation Apply did not change the captured source");
		auto const saved = std::string("motion-track-") + name + "-applied.ass";
		document.SaveAs(saved);
		SubtitleDocument reopened;
		reopened.Load(saved);
		Require(Entries(reopened) == applied && !reopened.CanUndo(), "Nontranslation saved ASS did not roundtrip exactly");
		CloseDialog();
		document.Load(saved);
		video->BindVisualTools(document);
		video->ShowMotionTrack();
		std::ofstream drawn(std::string("motion-track-") + name + "-drawn.tsv");
		drawn << "frame\ttime\tsource\ttiming\tdrawn_frame\tupload_revision\tdrawn_revision\tdocument_revision\n";
		auto const generation = video->Snapshot().source_generation;
		auto const timing = video->Snapshot().timing_revision;
		for (int frame : {2, 10, 20, 35}) {
			video->Seek(frame);
			Drawn();
			auto const surface = video->DebugSurfaceSnapshot();
			Require(video->Snapshot().displayed_frame == frame && surface.drawn_frame_number == frame && surface.drawn_revision == surface.upload_revision &&
						video->Snapshot().source_generation == generation && video->Snapshot().timing_revision == timing && Entries(document) == applied,
					"Reloaded nontranslation ASS did not reach the intended current drawn frame");
			drawn << frame << '\t' << video->Snapshot().summary.timecodes.TimeAtFrame(frame) << '\t' << generation << '\t' << timing << '\t' << surface.drawn_frame_number << '\t' << surface.upload_revision << '\t' << surface.drawn_revision << '\t' << document.Revision() << '\n'
				  << std::flush;
			CaptureWindow(video->GetWindow(), std::string("motion-track-") + name + "-frame-" + std::to_string(frame) + ".bmp");
		}
		drawn.close();
		Require(static_cast<bool>(drawn), "Nontranslation drawn-frame evidence was not saved");
		Pass(model == mt::TrackModel::Affine ? "MotionTrackNativeAffinePrecisionApplyReloadDrawn" : "MotionTrackNativeHomographyPrecisionApplyReloadDrawn");
	}
}

void Smoke::FourModels() {
	Load();
	struct ModelCase {
		char const *name;
		int index;
		mt::TrackModel model;
	};
	std::array const cases{
		ModelCase{.name = "translation", .index = 0, .model = mt::TrackModel::Translation},
		ModelCase{.name = "similarity", .index = 1, .model = mt::TrackModel::Similarity},
		ModelCase{.name = "affine", .index = 2, .model = mt::TrackModel::Affine},
		ModelCase{.name = "homography", .index = 3, .model = mt::TrackModel::Homography},
	};
	for (auto const& item : cases) {
		Combo("model", item.index);
		auto *smooth = dynamic_cast<GuiSinglelineTextBox *>(Dialog().GetControl("smooth"));
		Require(smooth, "Smooth does not expose its actual numeric editor");
		if (item.model != mt::TrackModel::Translation) {
			Require(!smooth->GetVisuallyEnabled() && smooth->GetText() == L"16" && Dialog().GetControl("analyze")->GetEnabled(),
					"An invalid inactive Smooth draft blocked a non-Translation Analyze or was silently discarded");
		}
		auto snapshot = Analyze(item.name);
		RequireTrajectory(*snapshot, item.model);
		Require(!document.CanUndo() && Entries(document) == baseline,
				"A native tracking model introduced subtitle history");
		if (item.model != mt::TrackModel::Translation) {
			Require(Dialog().GetControl("apply")->GetEnabled() && Dialog().GetControl("export")->GetEnabled() &&
						!smooth->GetVisuallyEnabled() && smooth->GetText() == L"16",
					"An invalid inactive Smooth draft blocked the completed non-Translation result");
			Toggle("preview", true);
			Until([&] {
				auto const preview = Dialog().CapturePlanPreview();
				return preview && !preview->paths.empty();
			},
				  "The non-Translation planner consumed an inactive invalid smoothing draft");
			Require(Entries(document) == baseline && !document.CanUndo(),
					"Inactive-smoothing plan preview mutated subtitle data");
			Toggle("preview", false);
		}
		if (item.model == mt::TrackModel::Translation) {
			video->Seek(20);
			Drawn();
			Require(video->Snapshot().displayed_frame == 20 && video->DebugSurfaceSnapshot().drawn_frame_number == 20,
					"Posed ROI editing began before its target frame was actually drawn");
			auto const *sample = mt::FindSample(snapshot->samples, 20);
			auto const anchor = Dialog().OverlayRoiAnchor();
			Require(sample && sample->status == mt::TrackStatus::Ok && anchor.valid &&
						Dialog().CaptureForOverlay() == snapshot,
					"Posed ROI input did not retain the completed trajectory and its actual drawn anchor");
			double const shift_x = sample->center_x - anchor.center_x;
			double const shift_y = sample->center_y - anchor.center_y;
			Require(std::isfinite(shift_x) && std::isfinite(shift_y), "The drawn Translation ROI pose is not finite");
			auto const corner = StoragePoint(96 + shift_x, 80 + shift_y);
			auto const expanded = StoragePoint(100 + shift_x, 83 + shift_y);
			auto const surface = video->DebugSurfaceSnapshot();
			auto const bounds = video->GetDisplayComposition()->GetGlobalBounds();
			double const delivered_x = ((expanded.x - bounds.x1) * static_cast<double>(surface.width) / surface.logical_width -
										surface.viewport.x) *
									   192 / surface.viewport.width;
			double const delivered_y = ((expanded.y - bounds.y1) * static_cast<double>(surface.height) / surface.logical_height -
										(surface.height - surface.viewport.y - surface.viewport.height)) *
									   128 / surface.viewport.height;
			std::ofstream operands("motion-track-posed-roi-operands.tsv");
			operands << "frame\ttrack_revision\tanchor_frame\tanchor_x\tanchor_y\tsample_x\tsample_y\tshift_x\tshift_y\tdevice_width\tdevice_height\tlogical_width\tlogical_height\tviewport_x\tviewport_y\tviewport_width\tviewport_height\tlogical_x\tlogical_y\tstorage_x\tstorage_y\tanchor_endpoint_x\tanchor_endpoint_y\n"
					 << std::setprecision(17) << 20 << '\t' << snapshot->revision << '\t' << anchor.frame << '\t'
					 << anchor.center_x << '\t' << anchor.center_y << '\t'
					 << sample->center_x << '\t' << sample->center_y << '\t' << shift_x << '\t' << shift_y << '\t'
					 << surface.width << '\t' << surface.height << '\t' << surface.logical_width << '\t' << surface.logical_height << '\t'
					 << surface.viewport.x << '\t' << surface.viewport.y << '\t' << surface.viewport.width << '\t' << surface.viewport.height << '\t'
					 << expanded.x - bounds.x1 << '\t' << expanded.y - bounds.y1 << '\t'
					 << delivered_x << '\t' << delivered_y << '\t' << delivered_x - shift_x << '\t' << delivered_y - shift_y << '\n';
			operands.close();
			Require(static_cast<bool>(operands) &&
						std::lround(delivered_x - shift_x) == 100 && std::lround(delivered_y - shift_y) == 83,
					"The actual native ROI endpoint is outside the intended exact anchor rounding cells");
			Mouse(L"!MouseMove:", corner);
			Drawn();
			Mouse(L"!LeftDown:", corner);
			Require(video->GetWindow().GetNativeWindow()->IsCapturing(), "The posed ROI corner did not hit its drawn handle");
			Mouse(L"!LeftUp:", expanded);
			Drawn();
			auto const roi = Dialog().OverlayRoi();
			Require(roi.x == 48 && roi.y == 40 && roi.w == 52 && roi.h == 43,
					"A posed ROI resize did not use its tracked anchor coordinate space");
			CaptureWindow(video->GetWindow(), "motion-track-posed-roi.bmp");
			video->Seek(10);
			Drawn();
			Roi(48, 40, 48, 40);
			Text("smooth", L"16");
			Require(smooth->GetText() == L"16" && smooth->GetVisuallyEnabled() &&
						!Dialog().GetControl("analyze")->GetEnabled() && !Dialog().GetControl("apply")->GetEnabled() &&
						!Dialog().GetControl("export")->GetEnabled(),
					"Translation accepted an out-of-range active Smooth draft");
		}
	}
	Combo("model", 0);
	auto *smooth = dynamic_cast<GuiSinglelineTextBox *>(Dialog().GetControl("smooth"));
	Require(smooth && smooth->GetVisuallyEnabled() && smooth->GetText() == L"16" &&
				!Dialog().GetControl("analyze")->GetEnabled() && !Dialog().GetControl("apply")->GetEnabled() &&
				!Dialog().GetControl("export")->GetEnabled(),
			"Returning to Translation failed to reactivate the preserved invalid Smooth draft");
	Text("smooth", L"0");
	Require(Dialog().GetControl("analyze")->GetEnabled(),
			"Correcting the active Smooth draft did not restore operation admission");
	Pass("MotionTrackNativeAnalyzeRunsFourModelsWithoutSubtitleMutation");
}

void Smoke::CancelContinue() {
	Load();
	Combo("model", 3);
	auto const revision = document.Revision();
	auto const original = Entries(document);
	auto const previous_job = video->Snapshot().motion_track_job_id;
	Click("analyze");
	Until([&] { return video->Snapshot().motion_track_job_id != previous_job && video->Snapshot().motion_track_pending; },
		  "The cancel scenario did not observe a newly running job");
	auto const cancelled_job = video->Snapshot().motion_track_job_id;
	auto const target_identity = Dialog().DebugSnapshot().target_identity;
	auto const completion_count = Dialog().DebugSnapshot().completion_count;
	Require(seen_jobs.insert(cancelled_job).second, "Cancelled job reused an older operation identity");
	Until([&] {
		auto *progress = Dialog().GetProgressDialog();
		auto const snapshot = Dialog().CaptureForOverlay();
		return progress && progress->IsOpen() && snapshot && snapshot->samples.size() >= 2 &&
			   snapshot->samples.size() < 34 && video->Snapshot().motion_track_pending;
	},
		  "The real tracking job did not expose a cancellable committed sample prefix", true);
	auto const prefix = Dialog().CaptureForOverlay();
	auto *progress = Dialog().GetProgressDialog();
	Require(progress && progress->GetCancelButton(), "Tracking progress did not expose its native cancel control");
	auto const response_start = ui_responses;
	Click(*progress->GetWindow(), progress->GetCancelButton());
	Until([&] { return !video->Snapshot().motion_track_pending && !Dialog().IsBusy(); },
		  "Cancellation did not reach the terminal operation boundary", true);
	auto const cancelled = Dialog().CaptureForOverlay();
	auto const cancelled_debug = Dialog().DebugSnapshot();
	Require(cancelled && cancelled->stop_reason == mt::AnalyzeStopReason::UserCanceled &&
				cancelled->samples.size() >= prefix->samples.size() && cancelled->samples.size() < 34 &&
				Entries(document) == original && document.Revision() == revision && ui_responses > response_start,
			"Cancel lost committed samples, completed as success, changed ASS, or stopped real UI dispatch");
	Require(cancelled_debug.terminal && cancelled_debug.job_id == cancelled_job &&
				cancelled_debug.target_identity == target_identity && cancelled_debug.completion_count == completion_count + 1,
			"Cancelled operation did not emit exactly one terminal callback for its original capture");
	WriteSamples("cancelled", *cancelled);
	auto const origin = cancelled->origin_seed_frame;
	auto continued = Analyze("continued");
	Require(Dialog().DebugSnapshot().continued && Dialog().DebugSnapshot().target_identity == target_identity,
			"Continue rebuilt a new document baseline instead of retaining the completed-prefix owner");
	Require(continued->origin_seed_frame == origin && continued->samples.size() == 34 &&
				continued->decode_interval.first == cancelled->decode_interval.first &&
				continued->decode_interval.last == cancelled->decode_interval.last,
			"Continue discarded the original seed or target domain instead of completing its prefix");
	for (auto const& prior : cancelled->samples) {
		auto const *current = mt::FindSample(continued->samples, prior.frame);
		Require(current && current->status == mt::TrackStatus::Ok && std::abs(current->center_x - prior.center_x) <= 0.8 &&
					std::abs(current->center_y - prior.center_y) <= 0.8,
				"Continue lost a previously committed trajectory frame");
	}
	RequireTrajectory(*continued, mt::TrackModel::Homography);
	Pass("MotionTrackNativeCancelContinueKeepsJobAndCommittedPrefix");
}

void Smoke::ApplyHistory() {
	Load();
	AssDialogueBase const original_anchor = document.ReadOnlyFile()->Events.front();
	auto nonfold_data = [](AssFile const& file, AssDialogueBase const& line) {
		std::vector<std::pair<std::uint32_t, std::pair<std::string, std::string>>> result;
		for (auto const& entry : file.GetExtradata(line.ExtradataIds.get()))
			if (entry.key != "_aegi_folddata")
				result.emplace_back(entry.id, std::pair{entry.key, entry.value});
		return result;
	};
	auto const original_anchor_data = nonfold_data(*document.ReadOnlyFile(), original_anchor);
	Require(original_anchor_data.size() == 1 && original_anchor_data.front().second == std::pair<std::string, std::string>{"motion.anchor", "unaltered payload"},
			"The unselected fold anchor did not retain its unrelated extradata fixture");
	auto require_preserved = [&] {
		auto const& file = *document.ReadOnlyFile();
		auto const& anchor = file.Events.front();
		Require(anchor.Id == original_anchor.Id && anchor.Row == original_anchor.Row &&
					anchor.Comment == original_anchor.Comment && anchor.Layer == original_anchor.Layer &&
					anchor.Margin == original_anchor.Margin && anchor.Start == original_anchor.Start && anchor.End == original_anchor.End &&
					anchor.Style == original_anchor.Style && anchor.Actor == original_anchor.Actor &&
					anchor.Effect == original_anchor.Effect && anchor.Text == original_anchor.Text &&
					nonfold_data(file, anchor) == original_anchor_data,
				"Apply changed the unselected fold anchor identity, raw fields or unrelated extradata");
		auto const groups = document.FoldGroups();
		int last_target = -1;
		int row = 0;
		int anchor_count = 0;
		std::vector<int> output_rows;
		for (auto const& line : file.Events) {
			if (line.Actor.get() == "TrackOne" || line.Actor.get() == "TrackTwo")
				output_rows.push_back(row);
			if (line.Actor.get() == "TrackTwo")
				last_target = row;
			if (line.Id == original_anchor.Id)
				++anchor_count;
			++row;
		}
		Require(!output_rows.empty() && document.SelectedRows() == output_rows &&
					document.ActiveRow() == output_rows.front(),
				"Apply did not select every generated output row and activate its first row");
		Require(anchor_count == 1 && last_target > 0 && groups.size() == 1 &&
					groups.front().start == 0 && groups.front().end == last_target && groups.front().collapsed,
				"Apply lost the original fold anchor, final TrackTwo boundary or collapsed group");
		row = 0;
		int marker_count = 0;
		for (auto const& line : file.Events) {
			for (auto const& entry : file.GetExtradata(line.ExtradataIds.get())) {
				if (entry.key != "_aegi_folddata")
					continue;
				++marker_count;
				Require((row == 0 && entry.value == "0;1;" + std::to_string(groups.front().id)) ||
							(row == last_target && entry.value == "1;1;" + std::to_string(groups.front().id)),
						"Apply copied a fold marker onto the wrong output or changed its collapsed state");
			}
			++row;
		}
		Require(marker_count == 2, "Apply duplicated or lost a remapped fold boundary marker");
		auto const entries = Entries(document);
		Require(std::ranges::find(entries, baseline[3]) != entries.end() &&
					std::ranges::find(entries, baseline[4]) != entries.end(),
				"Apply retargeted changed selection or altered an unselected/comment source");
	};
	auto snapshot = Analyze("apply");
	RequireTrajectory(*snapshot, mt::TrackModel::Translation);
	auto const revision = document.Revision();
	auto const before_pixels = video->CaptureRgba();
	Toggle("preview", true);
	Until([&] {
		auto const preview = Dialog().CapturePlanPreview();
		return preview && !preview->paths.empty();
	},
		  "Plan preview did not publish an immutable ghost path");
	Drawn();
	Require(video->CaptureRgba() != before_pixels && Entries(document) == baseline && document.Revision() == revision && !document.CanUndo(),
			"Plan ghost did not reach actual video pixels or introduced a subtitle edit");
	CaptureWindow(video->GetWindow(), "motion-track-preview.bmp");
	ExportWithNativeConsent();
	Until([&] { return files->saves == 1 && std::filesystem::exists("motion-track-debug.json"); },
		  "The actual Export button did not write its selected debug destination");
	std::ifstream debug_input("motion-track-debug.json", std::ios::binary);
	std::string const debug_bytes{std::istreambuf_iterator<char>(debug_input), std::istreambuf_iterator<char>()};
	Require(!debug_bytes.empty() && debug_bytes.find("motion-track.y4m") == std::string::npos &&
				debug_bytes.find(std::filesystem::current_path().string()) == std::string::npos,
			"Exported tracking evidence is empty or exposes media/workspace paths");
	Toggle("preview", false);
	document.ApplyAutomationSelection({4}, 4);
	auto const apply_revision = document.Revision();
	Click("apply");
	Until([&] { return document.Revision() == apply_revision + 1; }, "Compact Apply did not publish exactly one document transaction");
	auto const compact = Entries(document);
	Require(compact != baseline && document.CanUndo() && !document.CanRedo(),
			"Compact Apply did not replace captured targets");
	require_preserved();
	Combo("applyMode", 1);
	auto const exact_revision = document.Revision();
	Click("apply");
	Until([&] { return document.Revision() == exact_revision + 1; }, "Exact reapply did not create exactly one transaction");
	auto const exact = Entries(document);
	Require(exact != compact && exact.size() > compact.size(), "Exact reapply did not replace Compact output from the same captured originals");
	require_preserved();
	std::ofstream exact_evidence("motion-track-exact.tsv", std::ios::binary);
	exact_evidence << "actor\tframe\ttime\tstart\tend\texpected_x\texpected_y\tactual_x\tactual_y\ttext\n";
	std::set<int> covered_one;
	std::set<int> covered_two;
	for (auto const& line : document.ReadOnlyFile()->Events) {
		bool const first = line.Actor.get() == "TrackOne";
		bool const second = line.Actor.get() == "TrackTwo";
		if (!first && !second)
			continue;
		Require(!line.Comment && line.Layer == (first ? 2 : 3) && line.Margin == (first ? std::array{4, 5, 6} : std::array{7, 8, 9}) &&
					line.Style.get() == "Default" && line.Text.get().ends_with(first ? "m 0 0 l 12 0 12 8 0 8" : "m 0 0 l 10 0 10 6 0 6"),
				"Exact reapply changed baseline metadata or drawing payload");
		for (int frame = first ? 2 : 4; frame <= (first ? 35 : 33); ++frame) {
			int const time = video->Snapshot().summary.timecodes.TimeAtFrame(frame);
			if (time < line.Start.GetMillisecond() || time >= line.End.GetMillisecond())
				continue;
			auto& covered = first ? covered_one : covered_two;
			Require(covered.insert(frame).second, "Exact output overlaps the same source frame");
			auto evaluated = perspective::EvaluateEffectiveAssState({.file = document.ReadOnlyFile(), .line = &line, .play_resolution = {.width = 192, .height = 128}, .capture_time_ms = time});
			Require(static_cast<bool>(evaluated), "Exact output is not valid static ASS geometry");
			double const expected_x = (first ? 50.0 : 70.0) + frame - 10;
			double const expected_y = (first ? 42.0 : 50.0) + frame / 2 - 5;
			exact_evidence << line.Actor.get() << '\t' << frame << '\t' << time << '\t'
						   << line.Start.GetMillisecond() << '\t' << line.End.GetMillisecond() << '\t'
						   << expected_x << '\t' << expected_y << '\t'
						   << evaluated.value.transform.position.x << '\t' << evaluated.value.transform.position.y << '\t'
						   << line.Text.get() << '\n'
						   << std::flush;
			Require(std::abs(evaluated.value.transform.position.x - expected_x) <= 0.85 &&
						std::abs(evaluated.value.transform.position.y - expected_y) <= 0.85,
					"Exact reapply compounded motion or lost the original source geometry");
		}
	}
	Require(covered_one.size() == 34 && covered_two.size() == 30, "Exact output did not cover both original source intervals");
	document.SaveAs("motion-track-applied.ass");
	SubtitleDocument reopened;
	reopened.Load("motion-track-applied.ass");
	Require(Entries(reopened) == exact && !reopened.CanUndo(), "Save/reopen changed exact generated ASS events");
	Require(document.Undo() && Entries(document) == compact, "One Undo did not restore the complete Compact output");
	Require(document.Undo() && Entries(document) == baseline && !document.CanUndo(), "Two Undo boundaries did not restore the exact captured originals");
	Require(document.Redo() && Entries(document) == compact, "First Redo did not restore Compact");
	Require(document.Redo() && Entries(document) == exact && !document.CanRedo() && !document.IsModified(),
			"Second Redo did not restore the saved Exact checkpoint");
	CaptureWindow(video->GetWindow(), "motion-track-applied.bmp");
	Pass("MotionTrackNativeCompactExactReapplyPreservesOriginalsAndHistory");
}

void Smoke::StaleSources() {
	Load(false);
	document.ApplyAutomationSelection({3}, 0);
	auto fallback = Analyze("active-fallback");
	Require(fallback->decode_interval.first == 0 && fallback->decode_interval.last == 39 && fallback->samples.size() == 40,
			"A comment-only selected set did not fall back to its active non-comment source");
	auto const fallback_revision = document.Revision();
	Click("apply");
	Until([&] { return document.Revision() == fallback_revision + 1; }, "Active fallback Apply did not commit");
	auto const fallback_result = Entries(document);
	for (std::size_t index = 1; index < baseline.size(); ++index)
		Require(std::ranges::find(fallback_result, baseline[index]) != fallback_result.end(),
				"Active fallback Apply changed an unselected/comment source");
	Require(document.Undo() && Entries(document) == baseline && !document.CanUndo(),
			"Active fallback did not undo in exactly one transaction");
	Load(false);
	Analyze("stale-row");
	auto const original = Entries(document);
	document.Load("motion-track.ass");
	Until([&] { return !Dialog().GetControl("apply")->GetEnabled(); }, "Replacement rows left old captured geometry applicable");
	Require(Entries(document) == original && !document.CanUndo(), "Row identity retirement applied stale generated output");

	CloseDialog();
	video->ShowMotionTrack();
	Drawn();
	Roi(48, 40, 48, 40);
	document.ApplyAutomationSelection({1, 2}, 0);
	Analyze("stale-timecodes");
	auto const before_timing = video->Snapshot().timing_revision;
	video->LoadTimecodes("motion-track-replacement.txt");
	Until([&] { return video->Snapshot().timing_revision > before_timing && !Dialog().GetControl("apply")->GetEnabled(); },
		  "Timecode replacement did not retire the old Apply capture");
	Require(Entries(document) == original && !document.CanUndo(), "Timing retirement changed subtitle data");
	video->CloseTimecodes();
	Until([&] { return video->Snapshot().timecodes_file.empty(); }, "Could not restore source frame timing");

	CloseDialog();
	video->ShowMotionTrack();
	Drawn();
	Roi(48, 40, 48, 40);
	Combo("model", 3);
	auto const old_generation = video->Snapshot().source_generation;
	Click("analyze");
	Until([&] { return video->Snapshot().motion_track_pending; }, "Stale-source scenario did not own a running tracking job");
	auto const old_job = video->Snapshot().motion_track_job_id;
	video->Open("motion-track.y4m", "YUV4MPEG");
	Until([&] {
		return video->Snapshot().loaded && !video->Snapshot().opening &&
			   video->Snapshot().source_generation > old_generation && !video->Snapshot().motion_track_pending && video->IsCurrentFrameDrawn();
	},
		  "Media replacement did not drain the old tracking operation", true);
	Require(Entries(document) == original && !document.CanUndo() && !Dialog().GetControl("apply")->GetEnabled(),
			"A stale successful tracking callback survived source replacement");
	auto const after = Dialog().CaptureForOverlay();
	Require(!after || (!after->analyze_running && after->stop_reason == mt::AnalyzeStopReason::ProviderChanged),
			"Source replacement retained an old successful trajectory object");
	jobs << "retired-source" << '\t' << old_job << '\t' << old_generation << '\t' << video->Snapshot().timing_revision << '\n'
		 << std::flush;
	Pass("MotionTrackNativeStaleSourceTimingAndRowsRejectApply");
}

void Smoke::HostAndOptions() {
	Load(false);
	Combo("model", 3);
	auto *closing_dialog = &Dialog();
	auto const completed_before = closing_dialog->DebugSnapshot().completion_count;
	auto const close_revision = document.Revision();
	Click("analyze");
	Until([&] { return closing_dialog->IsBusy() && video->Snapshot().motion_track_pending; },
		  "The busy-close scenario did not acquire a running native tracking operation");
	auto const closing_job = closing_dialog->DebugSnapshot().job_id;
	auto const closing_source = closing_dialog->DebugSnapshot().source_generation;
	auto const closing_timing = closing_dialog->DebugSnapshot().timing_revision;
	Require(closing_job != 0 && seen_jobs.insert(closing_job).second,
			"The busy-close scenario reused a tracking job identity");
	auto hwnd = windows::GetWindowsForm(closing_dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
	SendMessageW(hwnd, WM_CLOSE, 0, 0);
	auto const cancelling = closing_dialog->DebugSnapshot();
	Require(cancelling.busy && cancelling.closing && cancelling.cancelling && !cancelling.terminal &&
				cancelling.job_id == closing_job && cancelling.completion_count == completed_before,
			"Busy native close skipped its cancellation-request boundary or prematurely reported terminal completion");
	Until([&] { return !closing_dialog->IsOpen() && !closing_dialog->IsBusy() && !video->Snapshot().motion_track_pending; },
		  "Busy native close did not wait for cancellation completion and then close exactly once", true);
	auto const closed = closing_dialog->DebugSnapshot();
	Require(closed.job_id == closing_job && closed.source_generation == closing_source && closed.timing_revision == closing_timing &&
				closed.terminal && !closed.cancelling && !closed.closing && closed.completion_count == completed_before + 1 &&
				!closing_dialog->CaptureForOverlay() && !closing_dialog->CapturePlanPreview() &&
				document.Revision() == close_revision && Entries(document) == baseline && !document.CanUndo(),
			"Busy close lost terminal ownership, retained stale track/preview, or changed subtitle history");
	Record("busy-close-terminal");
	video->ShowMotionTrack();
	Drawn();
	Require(&Dialog() == closing_dialog && !Dialog().IsBusy() && !Dialog().CaptureForOverlay(),
			"Reopening after busy close retained a stale job result or replaced the live dialog owner");
	Combo("model", 0);
	Text("smooth", L"3");
	Toggle("templateRefresh", false);
	Toggle("applyFad", true);
	Combo("model", 1);
	Combo("direction", 0);
	Combo("applyMode", 0);
	Text("epsilon", L"0.37");
	Combo("applyMode", 1);
	Text("decimals", L"4");
	Toggle("stabilize", true);
	Toggle("growth", true);
	auto const roi = Dialog().OverlayRoi();
	video->SetVisualTool(VideoVisualTool::Drag);
	Drawn();
	Require(Dialog().IsOpen() && video->GetVisualTool() == VideoVisualTool::Drag,
			"A main tool change destroyed the modeless tracking dialog");
	CloseDialog();
	Require(video->GetVisualTool() == VideoVisualTool::Drag, "Closing an inactive Motion overlay replaced the user's chosen main tool");
	video->ShowMotionTrack();
	Drawn();
	Require(video->GetVisualTool() == VideoVisualTool::MotionTrack, "Reopening did not reattach the retained Motion Track overlay");
	Roi(roi.x, roi.y, roi.w, roi.h);

	detached = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	detached->SetText(L"Motion Track detached smoke");
	detached->SetClientSize(Size(900, 700));
	auto *composition = pane->GetBoundsComposition();
	auto *old_parent = composition->GetParent();
	Require(old_parent && old_parent->RemoveChild(composition), "Could not detach the existing video pane");
	detached->GetContainerComposition()->AddChild(composition);
	video->RebindWindow(*detached);
	video->SetDetachedViewport(true);
	input = std::make_unique<OwnedKeyIo>(*detached);
	detached->Show();
	Drawn();
	video->ShowMotionTrack();
	Drawn();
	Require(video->GetWindow().GetNativeWindow() == detached->GetNativeWindow() &&
				Dialog().GetWindow()->GetNativeWindow()->GetParent() == detached->GetNativeWindow() &&
				Dialog().OverlayRoi().x == roi.x && Dialog().OverlayRoi().y == roi.y,
			"Detached reattachment recreated or lost the tracking ROI owner");
	Center(*Dialog().GetWindow(), Dialog().GetControl("analyze"));
	CaptureWindow(*detached, "motion-track-detached.bmp");
	CloseDialog();
	video->ShowMotionTrack();
	Drawn();
	RequirePersistedControls();
	CloseDialog();
	Require(video->GetVisualTool() == VideoVisualTool::Cross, "Closing the owned tracking overlay did not restore Cross");
	Require(detached->GetContainerComposition()->RemoveChild(composition), "Could not reattach the tested video pane");
	old_parent->AddChild(composition);
	video->SetDetachedViewport(false);
	video->RebindWindow(*window);
	input = std::make_unique<OwnedKeyIo>(*window);
	detached->Close();
	detached.reset();
	Tick();
	Require(Entries(document) == baseline && !document.CanUndo(), "Host/lifetime operations changed subtitle data or history");
	Pass("MotionTrackNativeDialogOptionsAndReattachFollowCurrentHost");
}

void Smoke::RequirePersistedControls() {
	auto *model = dynamic_cast<GuiComboBoxListControl *>(Dialog().GetControl("model"));
	auto *direction = dynamic_cast<GuiComboBoxListControl *>(Dialog().GetControl("direction"));
	auto *apply_mode = dynamic_cast<GuiComboBoxListControl *>(Dialog().GetControl("applyMode"));
	auto *decimals = dynamic_cast<GuiSinglelineTextBox *>(Dialog().GetControl("decimals"));
	auto *epsilon = dynamic_cast<GuiSinglelineTextBox *>(Dialog().GetControl("epsilon"));
	auto *smooth = dynamic_cast<GuiSinglelineTextBox *>(Dialog().GetControl("smooth"));
	auto *stabilize = dynamic_cast<GuiSelectableButton *>(Dialog().GetControl("stabilize"));
	auto *growth = dynamic_cast<GuiSelectableButton *>(Dialog().GetControl("growth"));
	auto *template_refresh = dynamic_cast<GuiSelectableButton *>(Dialog().GetControl("templateRefresh"));
	auto *apply_fad = dynamic_cast<GuiSelectableButton *>(Dialog().GetControl("applyFad"));
	Require(model && direction && apply_mode && decimals && epsilon && smooth && stabilize && growth && template_refresh && apply_fad &&
				model->GetSelectedIndex() == 1 && direction->GetSelectedIndex() == 0 && apply_mode->GetSelectedIndex() == 1 &&
				decimals->GetText() == L"4" && epsilon->GetText() == L"0.37" && smooth->GetText() == L"3" &&
				stabilize->GetSelected() && growth->GetSelected() && !template_refresh->GetSelected() && apply_fad->GetSelected(),
			"Reopened Motion dialog controls disagreed with every persisted nondefault setting");
}

void Smoke::ReloadOptions() {
	Require(OPT_GET("Tool/Motion Track/Model")->GetInt() == 1 &&
				OPT_GET("Tool/Motion Track/Direction")->GetInt() == 0 &&
				OPT_GET("Tool/Motion Track/Apply Mode")->GetInt() == 1 &&
				OPT_GET("Tool/Motion Track/Position Decimals")->GetInt() == 4 &&
				OPT_GET("Tool/Motion Track/Stabilize")->GetBool() &&
				OPT_GET("Tool/Motion Track/Scale Border Shadow Blur")->GetBool() &&
				OPT_GET("Tool/Motion Track/Search Radius")->GetInt() == 12 &&
				OPT_GET("Tool/Motion Track/Smooth Frames")->GetInt() == 3 &&
				OPT_GET("Tool/Motion Track/Compact Error")->GetDouble() == 0.37 &&
				!OPT_GET("Tool/Motion Track/Template Refresh")->GetBool() &&
				OPT_GET("Tool/Motion Track/Apply Fad")->GetBool(),
			"Fresh-process Motion options did not reload the persisted nondefault values");
	video->ShowMotionTrack();
	Drawn();
	RequirePersistedControls();
	CaptureWindow(*Dialog().GetWindow(), "motion-track-reload-dialog.bmp");
	Record("fresh-process-options");
	CloseDialog();
	Require(Entries(document) == baseline && !document.CanUndo(), "Reloading Motion settings changed subtitle history");
	Pass("MotionTrackFreshProcessReloadsPersistedOptionsIntoActualDialog");
}

void Smoke::Run() {
	RequireIsolatedKeyDesktop();
	Require(static_cast<bool>(report) && static_cast<bool>(states) && static_cast<bool>(jobs), "Cannot create Motion Track artifacts");
	WriteFixture();
	states << "stage\tdocument_revision\tsource\ttiming\tdisplayed\tdrawn\tupload_revision\tdrawn_revision\toverlay\topen\tbusy\tjob\tpending\tui_responses\n";
	jobs << "scenario\tjob\tsource\ttiming\tsnapshot_revision\tsamples\tsuccess\tfailed\tstop_reason\n";
	auto const profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.ui_timer_host = CreateUiTimerHost([this](std::exception_ptr const& error) {
		if (!failure)
			failure = error;
	});
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Could not initialize tracking runtime: " + error);
	OPT_SET("Video/Renderer/Backend")->SetString("opengl");
	OPT_SET("Subtitle/Provider")->SetString("libass");
	OPT_SET("Video/Scale with DPI")->SetBool(true);
	OPT_SET("Tool/Visual/Autohide")->SetBool(false);
	if (!reload)
		OPT_SET("Tool/Motion Track/Search Radius")->SetInt(12);
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetText(L"Motion Track native smoke");
	window->SetClientSize(Size(1000, 800));
	pane = new GuiCustomControl(theme::ThemeName::CustomControl);
	pane->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
	window->AddChild(pane);
	video = std::make_unique<VideoWindow>(*window, files, [this](std::exception_ptr const& value) {
		if (!failure)
			failure = value; }, pane);
	video->SetTransportCallbacks({}, {}, [this] {
		++stop_count;
		stopped_pending_job = video->Snapshot().motion_track_pending;
		auto *dialog = video->GetMotionTrackDialog();
		stopped_dialog_job = dialog ? dialog->DebugSnapshot().job_id : 0;
		simulated_playing = false;
		video->SetPlaybackStatus({}, false, false);
	});
	input = std::make_unique<OwnedKeyIo>(*window);
	document.Load("motion-track.ass");
	video->BindVisualTools(document);
	GetApplication()->DelayExecuteInMainThread([this] {
		try {
			video->Open("motion-track.y4m", "YUV4MPEG");
			Until([&] {
				return video->Snapshot().loaded && !video->Snapshot().opening && video->Snapshot().width == 192 &&
					   video->Snapshot().height == 128 && video->Snapshot().frame_count == 40 && video->IsCurrentFrameDrawn();
			},
				  "The actual Y4M provider did not draw the tracking fixture");
			Require(video->SetZoom(3), "Could not choose the tracking fixture viewport");
			if (PrecisionPhase()) {
				NonTranslationPrecision();
			}
			else if (reload) {
				baseline = Entries(document);
				ReloadOptions();
			}
			else {
				RoiWorkflow();
				FourModels();
				CancelContinue();
				ApplyHistory();
				StaleSources();
				HostAndOptions();
			}
			completed = true;
		}
		catch (...) {
			if (!failure)
				failure = std::current_exception();
			report << "STATUS failed\n"
				   << Describe(failure) << '\n'
				   << std::flush;
			Require(static_cast<bool>(report), "Could not retain the original Motion Track failure before teardown");
			Record("failed");
			try {
				CaptureWindow(video->GetWindow(), "motion-track-failure.bmp");
				if (auto *dialog = video->GetMotionTrackDialog(); dialog && dialog->IsOpen())
					CaptureWindow(*dialog->GetWindow(), "motion-track-dialog-failure.bmp");
			}
			catch (...) {
				std::ofstream("motion-track-capture-error.txt") << Describe(std::current_exception()) << '\n';
			}
		}
		window->Close();
	},
											   0);
	GetApplication()->Run(window.get());
	input.reset();
	video.reset();
	detached.reset();
	window.reset();
	queue.Flush();
	config::opt->Flush();
	runtime.Shutdown();
	std::ofstream cleanup(reload ? "motion-track-reload-cleanup.txt" : "motion-track-cleanup.txt");
	cleanup << "video_destroyed=1\nwindow_destroyed=1\nruntime_shutdown=1\n";
	cleanup.close();
	if (failure)
		std::rethrow_exception(failure);
	Require(completed && static_cast<bool>(cleanup), "Tracking smoke ended before all scenarios and cleanup completed");
	report << "STATUS passed\n"
		   << std::flush;
}
}

void GuiMain() {
	using namespace aegisub::gacui::motion_track_smoke;
	try {
		Smoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream(ReloadPhase() ? "motion-track-reload-result.txt" : "motion-track-result.txt", std::ios::app) << "STATUS failed\n"
																<< Describe(std::current_exception()) << '\n';
	}
}
