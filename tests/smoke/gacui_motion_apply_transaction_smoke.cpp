#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_attachment.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "ui/gacui/subtitle_document.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <exception>
#include <malloc.h>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace allocation_fault {
thread_local bool enabled = false;
thread_local std::size_t count = 0;
thread_local std::size_t fail_at = 0;
thread_local bool triggered = false;
void Check() {
	if (enabled && ++count == fail_at) {
		enabled = false;
		triggered = true;
		throw std::bad_alloc();
	}
}
void Start(std::size_t nth) {
	count = 0;
	fail_at = nth;
	triggered = false;
	enabled = true;
}
void Stop() { enabled = false; }
}

void *operator new(std::size_t size) {
	allocation_fault::Check();
	if (auto *p = std::malloc(size ? size : 1)) return p;
	throw std::bad_alloc();
}
void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
void *operator new(std::size_t size, std::align_val_t alignment) {
	allocation_fault::Check();
	if (auto *p = _aligned_malloc(size ? size : 1, static_cast<std::size_t>(alignment))) return p;
	throw std::bad_alloc();
}
void *operator new[](std::size_t size, std::align_val_t alignment) { return ::operator new(size, alignment); }
void operator delete(void *p, std::align_val_t) noexcept { _aligned_free(p); }
void operator delete[](void *p, std::align_val_t) noexcept { _aligned_free(p); }
void operator delete(void *p, std::size_t, std::align_val_t) noexcept { _aligned_free(p); }
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept { _aligned_free(p); }
void *operator new(std::size_t size, std::nothrow_t const&) noexcept {
	try {
		return ::operator new(size);
	}
	catch (...) {
		return nullptr;
	}
}
void *operator new[](std::size_t size, std::nothrow_t const&) noexcept { return ::operator new(size, std::nothrow); }
void operator delete(void *p, std::nothrow_t const&) noexcept { std::free(p); }
void operator delete[](void *p, std::nothrow_t const&) noexcept { std::free(p); }
void *operator new(std::size_t size, std::align_val_t alignment, std::nothrow_t const&) noexcept {
	try {
		return ::operator new(size, alignment);
	}
	catch (...) {
		return nullptr;
	}
}
void *operator new[](std::size_t size, std::align_val_t alignment, std::nothrow_t const&) noexcept { return ::operator new(size, alignment, std::nothrow); }
void operator delete(void *p, std::align_val_t, std::nothrow_t const&) noexcept { _aligned_free(p); }
void operator delete[](void *p, std::align_val_t, std::nothrow_t const&) noexcept { _aligned_free(p); }

namespace {
using aegisub::gacui::SubtitleDocument;
using aegisub::gacui::SubtitleFoldAction;
namespace mt = aegisub::motion_track;
constexpr std::size_t MaximumAllocationSites = 10000;
constexpr auto MaximumDuration = std::chrono::seconds(60);
FILE *report = nullptr;
char const *current_case = "initialization";
char const *current_phase = "startup";
std::size_t current_site = 0;
void Phase(char const *value) {
	current_phase = value;
	std::fprintf(report, "PHASE\t%s\tsite=%zu\t%s\tcount=%zu\ttriggered=%d\n", current_case, current_site, current_phase, allocation_fault::count, allocation_fault::triggered);
	std::fflush(report);
}
auto const started = std::chrono::steady_clock::now();

void Require(bool value, char const *message) {
	if (!value) throw std::runtime_error(message);
}
void Deadline() { Require(std::chrono::steady_clock::now() - started < MaximumDuration, "The immutable 60-second deadline expired"); }

void CheckLiveRows(SubtitleDocument const& document) {
	std::size_t count = 0;
	for (auto const& line : document.ReadOnlyFile()->Events) {
		if (std::cmp_greater_equal(count, document.RowCount()) || document.SpellCheckLine(static_cast<int>(count)) != &line) {
			std::fprintf(report, "FATAL\tlive-row-identity\tindex=%zu\trows=%d\n", count, document.RowCount());
			std::fflush(report);
			std::_Exit(1);
		}
		++count;
	}
	Require(std::cmp_equal(count, document.RowCount()), "The row cache retained an extra borrowed identity");
}

struct Snapshot {
	std::vector<std::string> bytes;
	std::vector<std::tuple<std::uint32_t, std::string, std::string>> extra;
	std::vector<std::vector<std::uint32_t>> extra_ids;
	std::vector<std::uintptr_t> addresses;
	std::vector<int> ids;
	std::vector<int> selection;
	std::vector<std::tuple<std::uint64_t, int, int, bool>> folds;
	std::uint32_t next_extra = 0;
	int active = -1, anchor = -1;
	aegisub::presentation::Revision revision = 0, committed = 0;
	aegisub::gacui::SubtitleTextSelection caret;
	bool undo = false, redo = false, modified = false;
};

Snapshot Observe(SubtitleDocument const& document) {
	CheckLiveRows(document);
	Snapshot result;
	auto const& file = *document.ReadOnlyFile();
	for (auto const& info : file.Info) result.bytes.push_back(info.GetEntryData());
	for (auto const& style : file.Styles) result.bytes.push_back(style.GetEntryData());
	for (auto const& attachment : file.Attachments) result.bytes.push_back(attachment.GetEntryData());
	for (auto const& line : file.Events) {
		result.bytes.push_back(line.GetEntryData());
		result.extra_ids.push_back(line.ExtradataIds.get());
		result.addresses.push_back(reinterpret_cast<std::uintptr_t>(&line));
		result.ids.push_back(line.Id);
	}
	for (auto const& entry : file.Extradata) result.extra.emplace_back(entry.id, entry.key, entry.value);
	for (auto const& fold : document.FoldGroups()) result.folds.emplace_back(fold.id, fold.start, fold.end, fold.collapsed);
	result.next_extra = file.next_extradata_id;
	result.selection = document.SelectedRows();
	result.active = document.ActiveRow();
	result.anchor = document.AnchorRow();
	result.revision = document.Revision();
	result.committed = document.CommittedRevision();
	result.caret = document.TextSelection();
	result.undo = document.CanUndo();
	result.redo = document.CanRedo();
	result.modified = document.IsModified();
	return result;
}
void SameDocument(Snapshot const& a, Snapshot const& b, bool exact_allocator = true) {
	bool const allocator_matches = exact_allocator ? a.next_extra == b.next_extra : a.next_extra <= b.next_extra;
	if (a.bytes != b.bytes || a.extra != b.extra || a.extra_ids != b.extra_ids || !allocator_matches) {
		std::fprintf(report, "DIFF\tbytes_equal=%d\textra_equal=%d\tids_equal=%d\tnext_before=%u\tnext_after=%u\tbyte_counts=%zu,%zu\textra_counts=%zu,%zu\n",
					 a.bytes == b.bytes, a.extra == b.extra, a.extra_ids == b.extra_ids, a.next_extra, b.next_extra, a.bytes.size(), b.bytes.size(), a.extra.size(), b.extra.size());
		for (std::size_t i = 0; i < a.bytes.size() && i < b.bytes.size(); ++i)
			if (a.bytes[i] != b.bytes[i]) {
				std::fprintf(report, "FIRST_BYTE_DIFF\tindex=%zu\tbefore=%s\tafter=%s\n", i, a.bytes[i].c_str(), b.bytes[i].c_str());
				break;
			}
		std::fflush(report);
	}
	Require(a.bytes == b.bytes && a.extra == b.extra && a.extra_ids == b.extra_ids && allocator_matches,
			"An interrupted Motion Apply changed document bytes or extradata");
	Require(a.folds == b.folds, "Motion Apply changed fold boundaries or collapse state");
}
void SameBookmark(Snapshot const& a, Snapshot const& b) {
	Require(a.selection == b.selection && a.active == b.active && a.anchor == b.anchor &&
				a.caret.insertion_point == b.caret.insertion_point && a.caret.selection_start == b.caret.selection_start && a.caret.selection_end == b.caret.selection_end,
			"Motion Apply changed the selection, active/anchor row, or editor caret bookmark");
}

void WriteFixture() {
	std::ofstream out("input.ass");
	out << "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n"
		   "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
		   "Style: Default,Arial,28,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1\n\n"
		   "[Fonts]\nfontname: transaction.ttf\n!!!!\n\n"
		   "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
		   "Dialogue: 0,0:00:00.00,0:00:00.80,Default,,0,0,0,,{\\pos(100,120)}first boundary\n"
		   "Dialogue: 1,0:00:00.00,0:00:00.80,Default,,0,0,0,,unselected interior\n"
		   "Dialogue: 2,0:00:00.00,0:00:00.80,Default,,0,0,0,,{\\pos(200,220)}last boundary\n"
		   "Dialogue: 3,0:00:01.00,0:00:02.00,Default,,0,0,0,,unselected exterior\n";
	out.close();
	Require(static_cast<bool>(out), "Could not write the Motion transaction fixture");
	SubtitleDocument document;
	document.Load("input.ass");
	Require(document.ApplyVisualSelection({0, 1, 2}, 0), "Cannot select fold boundaries");
	Require(document.ApplyFold(SubtitleFoldAction::Create), "Cannot create the source fold");
	document.SaveAs("folded.ass");
}

struct Fixture {
	SubtitleDocument document;
	mt::ApplyPlanInput input;
	aegisub::gacui::MotionTrackDocumentCapture capture;
	mt::MotionTrackApplyPlan plan;
	Snapshot before;
	Snapshot previous;
	bool populated = false;
	std::string message;
	std::size_t expected_rows = 0;
	explicit Fixture(bool populated_history) : populated(populated_history) {
		document.Load("folded.ass");
		Require(document.ReadOnlyFile()->Attachments.size() == 1 && document.ReadOnlyFile()->Attachments.front().Group() == AssEntryGroup::FONT, "The representative transaction fixture lost its embedded font attachment");
		Require(!document.CanUndo() && !document.CanRedo(), "Reloaded fixture did not have an empty user-edit history");
		document.ApplyVisualSelection({0, 2}, 2);
		previous = Observe(document);
		if (populated) Require(document.ApplyText("{\\pos(200,220)}edited last boundary"), "Cannot populate the prior edit history");
		document.SetTextSelection({.insertion_point = 9, .selection_start = 3, .selection_end = 9});
		input.timecodes = agi::vfr::Framerate(10.0);
		input.video_frame_count = 20;
		input.decode_interval = input.direction_domain = {.first = 0, .last = 7};
		input.storage_width = input.script_width = 640;
		input.storage_height = input.script_height = 360;
		input.options.mode = mt::ApplyMode::Exact;
		for (int frame = 0; frame < 8; ++frame) {
			mt::TrackSample sample;
			sample.frame = frame;
			sample.status = mt::TrackStatus::Ok;
			sample.center_x = frame * 3.0;
			sample.center_y = frame * 2.0;
			input.samples.push_back(sample);
		}
		auto captured = document.CaptureMotionTrackSource(input.timecodes, input.video_frame_count, false);
		Require(captured.has_value(), "Cannot capture the real Motion source");
		capture = std::move(*captured);
		plan = document.BuildMotionTrackPlan(capture.identity, input);
		Require(plan.has_mutations() && plan.lines.size() == 2, "The representative Motion plan did not cover two targets");
		expected_rows = static_cast<std::size_t>(document.RowCount()) - plan.lines.size();
		for (auto const& line : plan.lines) {
			Require(line.parts.size() > 1, "The Motion transaction fixture did not split each target");
			expected_rows += line.parts.size();
		}
		before = Observe(document);
		Require(before.undo == populated && !before.folds.empty(), "History/fold preconditions were not established");
	}
	bool Apply() { return document.ApplyMotionTrackPlan(capture.identity, capture.revision, plan, input.timecodes, message); }
	void CheckCommitted(bool capture_current = true) {
		CheckLiveRows(document);
		Require(std::cmp_equal(document.RowCount(), expected_rows) && document.CanUndo() && !document.CanRedo(), "Motion outputs/history were not installed together");
		Require(document.MotionTrackSourceCurrent(capture.identity, input.timecodes) == capture_current, "Committed Motion outputs did not finalize or retire the source capture as required");
		Require(document.Revision() > before.revision && document.CommittedRevision() > before.committed, "Motion commit did not publish its revisions");
		Require(document.SelectedRows().size() == expected_rows - 2 && document.ActiveRow() == 0 && document.AnchorRow() == 0, "Motion outputs did not receive the committed selection");
		auto const caret = document.TextSelection();
		Require(caret.insertion_point == 0 && caret.selection_start == 0 && caret.selection_end == 0, "Motion commit retained an old text caret");
		for (auto const& line : plan.lines)
			for (auto const& part : line.parts) {
				bool found = false;
				for (auto const& event : document.ReadOnlyFile()->Events)
					if (event.Text.get() == part.text && event.Start.GetMillisecond() == part.start_ms && event.End.GetMillisecond() == part.end_ms) found = true;
				Require(found, "A committed split output lost planned text or timing");
			}
		auto const folds = document.FoldGroups();
		Require(folds.size() == 1 && folds.front().start == 0 && folds.front().end == static_cast<int>(expected_rows) - 2 && folds.front().collapsed,
				"Motion split outputs did not preserve both collapsed fold boundaries");
	}
	void CheckUndoRedo() {
		auto const applied = Observe(document);
		Phase("undo-motion");
		Require(document.Undo(), "The Motion transaction was not undoable");
		auto const undone = Observe(document);
		SameDocument(before, undone, false);
		SameBookmark(before, undone);
		Require(document.CanUndo() == populated, "Motion Apply damaged the preceding history depth");
		if (populated) {
			Phase("undo-prior-user-edit");
			Require(document.Undo(), "The preceding user edit was lost from history");
			SameDocument(previous, Observe(document), false);
			Require(!document.CanUndo() && document.Redo(), "The preceding user edit history was not restored exactly once");
			SameDocument(before, Observe(document), false);
		}
		Phase("redo-motion");
		Require(document.Redo(), "The Motion transaction was not redoable");
		SameDocument(applied, Observe(document), false);
	}
};

void Sweep(bool populated) {
	auto const *name = populated ? "MotionApplyAllocationFailurePreservesPopulatedHistory" : "MotionApplyAllocationFailurePreservesEmptyHistory";
	current_case = name;
	current_site = 0;
	auto measure = [&](int measurement) {
		Phase("prepare-uninjected-baseline");
		Fixture successful(populated);
		Phase("apply-uninjected-baseline");
		allocation_fault::Start(0);
		bool const applied = successful.Apply();
		allocation_fault::Stop();
		auto const allocations = allocation_fault::count;
		Require(applied && allocations > 0 && allocations <= MaximumAllocationSites, "Actual transaction allocation count exceeded its declared sweep bounds or hook intercepted nothing");
		Phase("verify-uninjected-baseline");
		std::fprintf(report, "COUNT\t%s\t%zu\tmeasurement=%d\n", name, allocations, measurement);
		std::fflush(report);
		successful.CheckCommitted();
		successful.CheckUndoRedo();
		return allocations;
	};
	auto const allocations = measure(1);
	auto const fresh_allocations = measure(2);
	Require(allocations == fresh_allocations, "Fresh independent transaction allocation measurements differed");
	for (std::size_t nth = 1; nth <= allocations; ++nth) {
		Deadline();
		current_site = nth;
		Phase("prepare-injected-fixture");
		Fixture fixture(populated);
		bool threw = false;
		bool publication_failure = false;
		bool returned_applied = false;
		std::fprintf(report, "BEGIN\t%s\t%zu\n", name, nth);
		std::fflush(report);
		Phase("apply-injected");
		allocation_fault::Start(nth);
		try {
			returned_applied = fixture.Apply();
		}
		catch (mt::MotionTrackApplyPublicationError const& error) {
			allocation_fault::Stop();
			Require(static_cast<bool>(error.Cause()), "Publication failure did not retain its originating exception");
			try {
				std::rethrow_exception(error.Cause());
			}
			catch (std::bad_alloc const&) {
				publication_failure = true;
			}
		}
		catch (std::bad_alloc const&) {
			threw = true;
		}
		catch (...) {
			allocation_fault::Stop();
			throw;
		}
		allocation_fault::Stop();
		Require(allocation_fault::triggered, "A declared real allocation site was not reached");
		if (publication_failure) {
			Phase("postcommit-publication-bad-alloc-no-retry");
			fixture.CheckCommitted();
			fixture.CheckUndoRedo();
			std::fprintf(report, "PASS_SITE\t%s\t%zu\tpostcommit-publication-failure\n", name, nth);
			std::fflush(report);
			continue;
		}
		if (!threw) {
			Phase("injected-failure-returned-without-public-error");
			CheckLiveRows(fixture.document);
			std::fprintf(report, "RETURNED\tapplied=%d\trows=%d\trevision=%llu\n", returned_applied, fixture.document.RowCount(), static_cast<unsigned long long>(fixture.document.Revision()));
			if (returned_applied) fixture.CheckCommitted();
			Require(false, "Injected allocation failure was swallowed without an explicit public recovery result");
		}
		Phase("preinstall-bad-alloc-verify-original-state");
		CheckLiveRows(fixture.document);
		auto const after = Observe(fixture.document);
		SameDocument(fixture.before, after);
		SameBookmark(fixture.before, after);
		Require(fixture.before.addresses == after.addresses && fixture.before.ids == after.ids, "A failed transaction replaced live row identities");
		Require(fixture.before.revision == after.revision && fixture.before.committed == after.committed && fixture.before.undo == after.undo && fixture.before.redo == after.redo && fixture.before.modified == after.modified, "A failed transaction changed revision, dirty state, or history");
		Require(fixture.document.MotionTrackSourceCurrent(fixture.capture.identity, fixture.input.timecodes), "A failed transaction invalidated its retryable capture");
		Phase("single-uninjected-retry");
		Require(fixture.Apply(), "The single retry after allocation failure was rejected");
		fixture.CheckCommitted();
		fixture.CheckUndoRedo();
		std::fprintf(report, "PASS_SITE\t%s\t%zu\n", name, nth);
		std::fflush(report);
	}
	std::fprintf(report, "PASS\t%s\n", name);
}

struct ObserverFailure {};
void ObserverCase() {
	current_case = "MotionApplyObserverFailureLeavesCommittedTransactionInstalled";
	current_site = 0;
	Phase("prepare-observer-fixture");
	Fixture fixture(true);
	int notifications = 0;
	agi::signal::Connection observer = fixture.document.AddContentChangedListener([&] {
		++notifications;
		fixture.CheckCommitted();
		throw ObserverFailure{};
	});
	bool notified_failure = false;
	try {
		fixture.Apply();
	}
	catch (mt::MotionTrackApplyPublicationError const& error) {
		Require(static_cast<bool>(error.Cause()), "Observer publication failure lost its cause");
		try {
			std::rethrow_exception(error.Cause());
		}
		catch (ObserverFailure const&) {
			notified_failure = true;
		}
	}
	Require(notified_failure && notifications == 1, "The throwing observer failure was not surfaced exactly once");
	fixture.CheckCommitted();
	observer.Disconnect();
	fixture.CheckUndoRedo();
	std::fprintf(report, "PASS\tMotionApplyObserverFailureLeavesCommittedTransactionInstalled\n");
}

void ReentrantClearCase() {
	current_case = "MotionApplyReentrantClearRetiresCaptureAfterThrowingPublication";
	current_site = 0;
	Phase("prepare-reentrant-clear-fixture");
	Fixture fixture(true);
	int notifications = 0;
	agi::signal::Connection observer = fixture.document.AddContentChangedListener([&] {
		++notifications;
		fixture.CheckCommitted();
		fixture.document.ClearMotionTrackSource();
		Require(fixture.document.MotionTrackSourceCurrent(fixture.capture.identity, fixture.input.timecodes), "Reentrant capture clear was not deferred through publication");
		CheckLiveRows(fixture.document);
		throw ObserverFailure{};
	});
	bool notified_failure = false;
	try {
		fixture.Apply();
	}
	catch (mt::MotionTrackApplyPublicationError const& error) {
		Require(static_cast<bool>(error.Cause()), "Reentrant publication failure lost its cause");
		try {
			std::rethrow_exception(error.Cause());
		}
		catch (ObserverFailure const&) {
			notified_failure = true;
		}
	}
	Require(notified_failure && notifications == 1, "Reentrant publication did not preserve the committed error classification");
	Phase("verify-deferred-clear-after-publication");
	fixture.CheckCommitted(false);
	observer.Disconnect();
	fixture.CheckUndoRedo();
	std::fprintf(report, "PASS\tMotionApplyReentrantClearRetiresCaptureAfterThrowingPublication\n");
}

int Run() {
	std::deque<agi::dispatch::Thunk> pending;
	std::mutex pending_mutex;
	auto const ui_thread = std::this_thread::get_id();
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntime runtime;
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = {
		.invoke_main = [&](auto task) { std::scoped_lock lock(pending_mutex); pending.push_back(std::move(task)); },
		.is_main_thread = [&] { return std::this_thread::get_id() == ui_thread; },
		.flush_main_jobs = [&] {
			std::deque<agi::dispatch::Thunk> ready;
			{ std::scoped_lock lock(pending_mutex); ready.swap(pending); }
			for (auto& task : ready) task();
			return ready.size(); }};
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Cannot initialize the Motion transaction runtime");
	WriteFixture();
	Sweep(false);
	Sweep(true);
	ObserverCase();
	ReentrantClearCase();
	Deadline();
	runtime.Shutdown();
	std::fprintf(report, "STATUS\tpassed\n");
	return 0;
}
}

int main(int argc, char **argv) {
	try {
		auto const directory = std::filesystem::absolute(argc > 1 ? argv[1] : "artifacts/motion-apply-transaction");
		std::filesystem::create_directories(directory);
		std::filesystem::current_path(directory);
		report = std::fopen("transaction-result.tsv", "w");
		Require(report != nullptr, "Cannot open the Motion transaction artifact");
		std::thread([] {
			std::this_thread::sleep_until(started + MaximumDuration);
			if (auto *timeout = std::fopen("transaction-timeout.txt", "w")) {
				std::fputs("STATUS failed: immutable 60-second process deadline expired\n", timeout);
				std::fclose(timeout);
			}
			std::_Exit(2);
		}).detach();
		auto const result = Run();
		std::fclose(report);
		return result;
	}
	catch (agi::Exception const& error) {
		allocation_fault::Stop();
		if (report) {
			std::fprintf(report, "STATUS\tfailed\tcase=%s\tsite=%zu\tphase=%s\tcount=%zu\ttriggered=%d\t%s\n", current_case, current_site, current_phase, allocation_fault::count, allocation_fault::triggered, error.GetMessage().c_str());
			std::fflush(report);
		}
		return 1;
	}
	catch (std::exception const& error) {
		allocation_fault::Stop();
		if (report) {
			std::fprintf(report, "STATUS\tfailed\tcase=%s\tsite=%zu\tphase=%s\tcount=%zu\ttriggered=%d\t%s\n", current_case, current_site, current_phase, allocation_fault::count, allocation_fault::triggered, error.what());
			std::fflush(report);
		}
		return 1;
	}
}

void GuiMain() {}
