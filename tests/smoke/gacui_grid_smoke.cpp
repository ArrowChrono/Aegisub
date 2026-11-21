#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "gacui_window_capture.h"
#include "gacui_grid_content_observation.h"
#include "../../src/options.h"
#include "default_config.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>

#include <GacUI.h>
#include <GacUI.Windows.h>
// The Windows macro collides with agi::Exception::GetMessage.
#undef GetMessage

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using aegisub::gacui::SubtitleDocument;
using aegisub::gacui::SubtitleGrid;
using aegisub::gacui::SubtitleGridSnapshot;
namespace policy = aegisub::subtitle_grid_selection_policy;
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

template <class Exception, class Action>
void RequireThrows(Action&& action, std::string_view message) {
	bool caught = false;
	try {
		action();
	}
	catch (Exception const&) {
		caught = true;
	}
	Require(caught, message);
}

class GridSmoke {
	std::ofstream report{"grid-result.txt"};
	SubtitleDocument document;
	std::unique_ptr<GuiWindow> window;
	SubtitleGrid *grid = nullptr;
	int selection_notifications = 0;
	bool completed = false;
	std::string failure;
	bool sample_scroll_frames = false;
	int sampled_scroll_frames = 0;
	std::string scroll_frame_failure;
	bool context_enabled = true;
	std::vector<std::string> context_executed;
	std::array<std::string, 3> fixture_bytes;
	std::ofstream column_trace{"column-geometry.tsv"};
	SubtitleGridSnapshot column_baseline;
	SubtitleGridSnapshot long_columns;
	SubtitleGridSnapshot short_columns;
	aegisub::grid::SubtitleGridWidths manual_widths{};
	agi::vfr::Framerate column_framerate = agi::vfr::Framerate(25.0);
	static constexpr int LargeRowCount = 10000;
	static constexpr std::array<char const *, 3> FixtureNames{"unicode.ass", "empty.ass", "invalid.ass"};

	static std::string ReadBytes(char const *path) {
		std::ifstream stream(path, std::ios::binary);
		Require(static_cast<bool>(stream), "Could not read a required ASS fixture");
		return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
	}

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void Selection(int active, int anchor, std::vector<int> const& selected) const {
		Require(document.ActiveRow() == active, "Wrong active document row: expected " + std::to_string(active) + ", actual " + std::to_string(document.ActiveRow()));
		Require(document.AnchorRow() == anchor, "Wrong selection anchor: expected " + std::to_string(anchor) + ", actual " + std::to_string(document.AnchorRow()));
		Require(document.SelectedRows() == selected, "Wrong selected document rows");
	}

	void LoadsUnicodeAssFields() {
		Require(!document.HasDocument() && document.RowCount() == 0 && document.Revision() == 0,
				"A new document already contained a snapshot");
		Selection(-1, -1, {});
		document.Load("unicode.ass");
		Require(document.HasDocument() && document.RowCount() == 6 && document.Revision() == 1,
				"The ASS fixture did not publish exactly six events");
		Selection(0, 0, {0});
		auto view = document.QueryRows(0, 2);
		Require(view.first_row == 0 && view.total_rows == 6 && view.rows.size() == 2 && view.revision == 1,
				"Visible window metadata was incorrect");
		auto const& first = view.rows[0];
		Require(first.row_index == 0 && !first.comment && first.layer == 2, "First ASS event identity/type/layer changed");
		Require(first.start_ms == 1230 && first.end_ms == 4560, "ASS timing did not preserve centiseconds");
		Require(first.margins == std::array<int, 3>{11, 22, 33}, "ASS margins were reordered or lost");
		Require(first.style == "注釈" && first.actor == "語り手" && first.effect == "scroll up", "Unicode ASS metadata changed");
		Require(first.text == R"({\u1}你好 🌏\N日本語, café)", "Unicode, overrides, literal newlines or commas were lost");
		Require(first.state.active && first.state.selected, "Initial selection was not projected into the first row");
		auto const& second = view.rows[1];
		Require(second.row_index == 1 && second.line_id != first.line_id && second.comment && second.layer == 5,
				"Comment identity/type/layer changed");
		Require(second.start_ms == 5000 && second.end_ms == 6500 && second.text == "保留コメント",
				"Comment timing/text changed");
		Require(!second.state.active && !second.state.selected, "An unselected comment was projected as selected");
		Pass("LoadsUnicodeAssFields");
	}

	void CheckOriginalSnapshot(aegisub::presentation::Revision revision) const {
		Require(document.HasDocument() && document.RowCount() == 6 && document.Revision() == revision,
				"A failed load replaced or revised the existing snapshot");
		Selection(3, 3, {3});
		auto view = document.QueryRows(0, 6);
		Require(view.rows.size() == 6 && view.rows[0].text == R"({\u1}你好 🌏\N日本語, café)" && view.rows[3].text == "Fourth row" && view.rows[3].state.active && view.rows[3].state.selected,
				"A failed load changed content or projected selection");
	}

	void FailedAndCancelledLoads() {
		document.SelectMouse(3);
		auto revision = document.Revision();
		for (auto const *path : {"missing.ass", "invalid.ass"}) {
			RequireThrows<agi::Exception>([&] { document.Load(path); }, "An invalid ASS load did not report failure");
			CheckOriginalSnapshot(revision);
		}
		Pass("FailedLoadPreservesDocument");
		std::stop_source stop;
		stop.request_stop();
		RequireThrows<agi::UserCancelException>([&] { document.Load("empty.ass", "UTF-8", stop.get_token()); },
												"A cancelled load did not report cancellation");
		CheckOriginalSnapshot(revision);
		Pass("CancelledLoadPreservesDocument");
	}

	void EmptyAndAdoptedDocuments() {
		auto revision = document.Revision();
		document.Load("empty.ass");
		Require(document.HasDocument() && document.RowCount() == 0 && document.Revision() == revision + 1,
				"An empty ASS did not replace the document with an empty snapshot");
		Selection(-1, -1, {});
		auto empty = document.QueryRows(-10, std::numeric_limits<int>::max());
		Require(empty.first_row == 0 && empty.total_rows == 0 && empty.rows.empty(), "Empty ASS synthesized a dialogue");
		Require(!document.SelectMouse(0).handled && !document.SelectKeyboard(0).handled,
				"Empty selection accepted a nonexistent row");
		Require(document.Revision() == revision + 1, "An ignored empty selection revised the document");
		Pass("EmptyDocumentHasNoRows");

		SubtitleDocument loaded;
		loaded.Load("unicode.ass");
		loaded.SelectMouse(4);
		revision = document.Revision();
		document.Adopt(std::move(loaded));
		Require(document.Revision() == revision + 1 && document.RowCount() == 6,
				"Adopting a worker snapshot reset the target revision");
		Selection(0, 0, {0});
		Require(document.QueryRows(4, 1).rows[0].text == "Fifth row", "Adoption lost the worker snapshot");
		Pass("AdoptPreservesTargetRevisionAndResetsSelection");
	}

	void WriteLargeFixture() const {
		std::ofstream out("large.ass", std::ios::binary);
		out << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
		for (int row = 0; row < LargeRowCount; ++row) {
			out << "Dialogue: 0,0:00:01.00,0:00:02.00,";
			if (row == 12) {
				std::string repeated;
				for (int i = 0; i < 1366; ++i)
					repeated += "界";
				out << repeated << ',' << repeated << ",0000,0000,0000," << repeated << ',' << repeated;
			}
			else {
				out << "Default,,0000,0000,0000,,";
				if (row == 10 || row == 11)
					out << std::string(row == 10 ? 4096 : 4097, 'a');
				else
					out << "row-" << row;
			}
			out << '\n';
		}
		Require(static_cast<bool>(out), "Could not create the large ASS fixture in test artifacts");
	}

	void LargeDocumentQueriesStayBounded() {
		WriteLargeFixture();
		document.Load("large.ass");
		Require(document.RowCount() == LargeRowCount, "Large ASS lost rows");
		auto middle = document.QueryRows(7000, std::numeric_limits<int>::max());
		Require(middle.first_row == 7000 && middle.total_rows == LargeRowCount && middle.rows.size() == 512,
				"A large visible request was not capped");
		Require(middle.rows.front().text == "row-7000" && middle.rows.back().text == "row-7511",
				"Indexed visible query returned the wrong rows");
		auto tail = document.QueryRows(9999, 2);
		Require(tail.rows.size() == 1 && tail.rows[0].row_index == 9999 && tail.rows[0].text == "row-9999",
				"EOF clipping lost the final row");
		auto before = document.QueryRows(-4, 2);
		Require(before.first_row == 0 && before.rows.size() == 2 && before.rows[0].text == "row-0",
				"Negative first-row clipping was incorrect");
		Require(document.QueryRows(4, -1).rows.empty(), "A negative row count produced data");
		auto beyond = document.QueryRows(std::numeric_limits<int>::max(), std::numeric_limits<int>::max());
		Require(beyond.first_row == LargeRowCount && beyond.rows.empty(), "Past-EOF request overflowed or returned data");
		auto bounded = document.QueryRows(10, 3);
		Require(bounded.rows[0].text == std::string(4096, 'a'), "An exact-limit field was unnecessarily truncated");
		Require(bounded.rows[1].text == std::string(4093, 'a') + "…", "An over-limit field did not reserve room for its ellipsis");
		std::string expected;
		for (int i = 0; i < 1364; ++i)
			expected += "界";
		expected += "…";
		auto const& unicode = bounded.rows[2];
		Require(unicode.text == expected && unicode.style == expected && unicode.actor == expected && unicode.effect == expected,
				"UTF-8 truncation split a code point or failed to bound every displayed field");
		Pass("LargeDocumentQueriesStayBounded");
	}

	void SelectionUsesCorePolicy() {
		document.SelectMouse(2);
		Selection(2, 2, {2});
		document.SelectMouse(4, {.ctrl = true});
		Selection(4, 4, {2, 4});
		document.SelectMouse(6, {.shift = true});
		Selection(6, 4, {4, 5, 6});
		document.SelectKeyboard(2, {.shift = true, .ctrl = true});
		Selection(2, 4, {2, 3, 4, 5, 6});
		document.SelectKeyboard(1, {.alt = true});
		Selection(1, 1, {2, 3, 4, 5, 6});
		auto revision = document.Revision();
		document.SelectKeyboard(1, {.alt = true});
		Require(document.Revision() == revision, "An unchanged selection revised the snapshot");
		Require(!document.SelectMouse(-1).handled && !document.SelectKeyboard(LargeRowCount).handled,
				"Invalid rows changed selection");
		Require(document.Revision() == revision, "An invalid selection revised the snapshot");
		document.SelectMouse(5, {}, true);
		Selection(5, 1, {1, 2, 3, 4, 5});
		auto projected = document.QueryRows(0, 7);
		for (int row = 0; row < 7; ++row) {
			auto const& state = projected.rows[static_cast<std::size_t>(row)].state;
			Require(state.active == (row == 5) && state.selected == (row >= 1 && row <= 5),
					"Selection projection disagrees with core policy");
		}
		document.SelectMouse(3);
		revision = document.Revision();
		document.SelectMouse(3, {.ctrl = true});
		Selection(3, 3, {3});
		Require(document.Revision() == revision, "Ctrl-click removed the last selected row or revised an unchanged selection");
		Pass("SelectionUsesCorePolicy");
	}

	void AsyncLoaderChecks() {
		using aegisub::gacui::SubtitleLoader;
		using aegisub::gacui::SubtitleLoadResult;
		// Hold the existing dispatcher boundary, not the worker: the real reader
		// runs asynchronously, and the test can cancel after it posts but before
		// the UI publishes. Every wait has a deadline; the process has one too.
		std::promise<agi::dispatch::Thunk> posted;
		auto gui_thread = std::this_thread::get_id();
		agi::dispatch::Init([&](agi::dispatch::Thunk thunk) { posted.set_value(std::move(thunk)); },
							[gui_thread] { return std::this_thread::get_id() == gui_thread; });
		auto shutdown = agi::make_scope_exit([] { agi::dispatch::Shutdown(); });
		auto loader = std::make_unique<SubtitleLoader>();
		SubtitleDocument published;
		auto wait_for_post = [](std::future<agi::dispatch::Thunk>& future) {
			Require(future.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
					"The subtitle worker did not post within its deadline");
			return future.get();
		};
		auto check_ui = [&] {
			Require(std::this_thread::get_id() == gui_thread && agi::dispatch::IsMainThread(),
					"The loader completion did not run on the configured GUI thread");
			Require(!loader->IsLoading(), "The loader did not become idle before completion");
		};
		int completions = 0;
		auto future = posted.get_future();
		loader->Start("unicode.ass", [&](SubtitleLoadResult const& result) {
			check_ui();
			Require(!result.cancelled && !result.error && result.document && result.document->RowCount() == 6,
					"The asynchronous reader did not return the real ASS snapshot");
			published.Adopt(std::move(*result.document));
			++completions;
		});
		Require(loader->IsLoading() && completions == 0, "Start completed inline instead of posting to the GUI");
		RequireThrows<std::logic_error>([&] { loader->Start("empty.ass", [](SubtitleLoadResult const&) {}); },
										"The loader allowed two concurrent parsers");
		auto completion = wait_for_post(future);
		Require(completions == 0 && loader->IsLoading(), "The worker bypassed the UI publication queue");
		completion();
		loader->CancelAndWait();
		Require(completions == 1 && published.QueryRows(0, 1).rows[0].text == R"({\u1}你好 🌏\N日本語, café)",
				"Asynchronous publication lost Unicode content");
		Pass("AsyncLoaderCompletesOnUiThreadAndRejectsConcurrentStart");

		published.SelectMouse(3);
		auto const published_revision = published.Revision();
		auto check_preserved = [&] {
			Require(published.Revision() == published_revision && published.RowCount() == 6 && published.ActiveRow() == 3 && published.AnchorRow() == 3 && published.SelectedRows() == std::vector<int>{3} && published.QueryRows(3, 1).rows[0].text == "Fourth row",
					"Cancelled or failed asynchronous loading changed the published document");
		};
		for (bool cancel_after_post : {false, true}) {
			posted = {};
			future = posted.get_future();
			int cancellations = 0;
			loader->Start("empty.ass", [&](SubtitleLoadResult const& result) {
				check_ui();
				Require(result.cancelled && !result.document && !result.error,
						"Cancellation allowed a snapshot or error to be published");
				++cancellations;
			});
			if (!cancel_after_post)
				loader->Cancel();
			completion = wait_for_post(future);
			loader->CancelAndWait();
			completion();
			Require(cancellations == 1, "Cancellation completion was lost or duplicated");
			check_preserved();
		}
		Pass("AsyncLoaderCancellationWinsBeforeAndAfterWorkerCompletion");

		posted = {};
		future = posted.get_future();
		loader->Start("missing.ass", [&](SubtitleLoadResult const& result) {
			check_ui();
			Require(!result.cancelled && !result.document && result.error, "A failed worker published data or hid its error");
			RequireThrows<agi::Exception>([&] { std::rethrow_exception(result.error); }, "The worker changed the file-open error");
			++completions;
		});
		completion = wait_for_post(future);
		completion();
		loader->CancelAndWait();
		Require(completions == 2, "Failure completion was lost or duplicated");
		check_preserved();
		Pass("AsyncLoaderFailureReturnsToIdleWithoutPublication");

		posted = {};
		future = posted.get_future();
		int late_callbacks = 0;
		loader->Start("unicode.ass", [&](SubtitleLoadResult const&) { ++late_callbacks; });
		completion = wait_for_post(future);
		loader.reset();
		completion();
		Require(late_callbacks == 0, "A destroyed loader delivered a queued callback");
		check_preserved();
		Pass("DestroyedAsyncLoaderSuppressesQueuedCompletion");
	}

	void Schedule(std::function<void()> action) {
		GetApplication()->DelayExecuteInMainThread([this, action = std::move(action)] {
			try {
				action();
			}
			catch (std::exception const& error) {
				failure = error.what();
				window->Close();
			}
			catch (agi::Exception const& error) {
				failure = error.GetMessage();
				window->Close();
			}
		},
												   100);
	}

	void AfterRender(std::function<void()> action) {
		auto *host = window->GetGraphicsHost();
		host->InvokeAfterRendering([this, action = std::move(action)] {
			try {
				action();
			}
			catch (std::exception const& error) {
				failure = error.what();
				window->Close();
			}
			catch (agi::Exception const& error) {
				failure = error.GetMessage();
				window->Close();
			}
		});
		host->RequestRender();
	}

	void Mouse(int row, policy::ModifierState modifiers = {}) {
		GuiItemMouseEventArgs event(grid->GetBoundsComposition());
		event.itemIndex = row;
		event.left = true;
		event.shift = modifiers.shift;
		event.ctrl = modifiers.ctrl;
		event.alt = modifiers.alt;
		grid->ItemLeftButtonDown.Execute(event);
	}

	void Key(VKEY code, policy::ModifierState modifiers = {}) {
		auto *focus = grid->GetFocusableComposition();
		GuiKeyEventArgs event(focus);
		event.code = code;
		event.shift = modifiers.shift;
		event.ctrl = modifiers.ctrl;
		event.alt = modifiers.alt;
		focus->GetEventReceiver()->keyDown.Execute(event);
		Require(event.handled, "A supported key was not handled by the real grid");
	}

	void CheckVisibleState() const {
		auto snapshot = grid->DebugSnapshot();
		Require(snapshot.total_rows == document.RowCount() && snapshot.revision == document.Revision(),
				"The visible grid metadata is stale");
		Require(snapshot.active_row == document.ActiveRow() && snapshot.selected_rows == document.SelectedRows(),
				"The grid has a competing selection authority");
		auto const& native_selection = static_cast<GuiSelectableListControl&>(*grid).GetSelectedItems();
		Require(native_selection.Count() == 0, "Framework selection handlers retained a second selection model");
		Require(snapshot.visible_rows > 0 && snapshot.visible_rows < 100,
				"The real window did not realize a bounded visible row set");
		Require(snapshot.cached_rows > 0 && snapshot.cached_rows <= 512,
				"The virtual provider retained an unbounded row cache");
		Require(snapshot.realized_rows >= snapshot.visible_rows && snapshot.realized_rows < 100,
				"The native arranger realized an unbounded row set");
		std::vector<int> expected_selected;
		for (int row : snapshot.visible_row_indices) {
			if (std::binary_search(document.SelectedRows().begin(), document.SelectedRows().end(), row))
				expected_selected.push_back(row);
			Require(grid->GetArranger()->GetVisibleStyle(row)->GetFont().bold == (row == document.ActiveRow()),
					"The actual native row style did not mark the active row");
		}
		Require(snapshot.visible_selected_rows == expected_selected,
				"Actual native row highlights disagree with core selection");
		for (auto row : snapshot.visible_line_ids)
			Require(row >= 0, "The visible row has an invalid identity");
	}

	void CheckViewportCoverage(char const *phase) const {
		auto *arranger = dynamic_cast<list::ListViewColumnItemArranger *>(grid->GetArranger());
		Require(arranger != nullptr, "The grid has no native detail arranger");
		auto viewport = grid->GetContainerComposition()->GetGlobalBounds();
		int data_top = static_cast<int>(viewport.y1);
		for (auto *button : arranger->GetColumnButtons()) {
			data_top = std::max(data_top, static_cast<int>(button->GetBoundsComposition()->GetGlobalBounds().y2));
		}
		int data_bottom = static_cast<int>(viewport.y2);
		Require(data_top > static_cast<int>(viewport.y1) && data_top < data_bottom,
				"The detail header does not leave a valid data viewport");

		std::vector<std::pair<int, Rect>> bands;
		auto snapshot = grid->DebugSnapshot();
		for (int row : snapshot.visible_row_indices) {
			auto *style = arranger->GetVisibleStyle(row);
			auto bounds = arranger->GetCallback()->GetItemBounds(style)->GetGlobalBounds();
			if (bounds.y2 > data_top && bounds.y1 < data_bottom) {
				bands.emplace_back(row, bounds);
			}
		}
		auto context = std::string(phase) + ": scroll=" + std::to_string(static_cast<int>(grid->GetViewPosition().y)) + ", visible=" + std::to_string(bands.size()) + ", data_top=" + std::to_string(data_top) + ", data_bottom=" + std::to_string(data_bottom);
		Require(!bands.empty(), "No row covers the data viewport: " + context);
		context += ", first_row=" + std::to_string(bands.front().first) + ", first_y=" + std::to_string(static_cast<int>(bands.front().second.y1)) + ", last_y=" + std::to_string(static_cast<int>(bands.back().second.y2));
		std::ofstream("scroll-geometry.txt", std::ios::app) << context << '\n';
		// Item bounds include their native background wrapper, so adjacent row
		// bands must touch. One coordinate unit permits native border rounding.
		Require(bands.front().second.y1 <= data_top + 1,
				"Leading blank region below the fixed header: " + context);
		for (std::size_t i = 1; i < bands.size(); ++i) {
			Require(bands[i].first == bands[i - 1].first + 1,
					"Noncontiguous realized document rows: " + context);
			Require(std::abs(static_cast<int>(bands[i].second.y1 - bands[i - 1].second.y2)) <= 1,
					"An interior gap or overlap splits the realized row bands: " + context);
		}
		if (bands.back().first < document.RowCount() - 1) {
			Require(bands.back().second.y2 >= data_bottom - 1,
					"Trailing blank region despite further document rows: " + context);
		}
		CheckVisibleState();
	}

	void RapidScrollCoverage() {
		std::ofstream fixture("scroll.ass", std::ios::binary);
		fixture << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
		for (int row = 0; row < 685; ++row) {
			fixture << "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0000,0000,0000,,row-" << row;
			if (row >= 397) {
				fixture << " 字幕 🌏😀 café";
			}
			fixture << '\n';
		}
		fixture.close();
		Require(static_cast<bool>(fixture), "Could not create the mixed-script scroll fixture");
		document.Load("scroll.ass");
		grid->RefreshDocument();
		window->SetClientSize(Size(960, 480));
		AfterRender([this] {
			CheckViewportCoverage("initial mixed-script document");
			auto first = grid->GetArranger()->GetVisibleStyle(0)->GetGlobalBounds();
			auto second = grid->GetArranger()->GetVisibleStyle(1)->GetGlobalBounds();
			int pitch = static_cast<int>(second.y1 - first.y1);
			Require(pitch > 0, "The initial document rows have no native pitch");
			for (int row : {90, 390, 120, 450, 380, 399, 392}) {
				grid->GetVerticalScroll()->SetPosition((row * pitch) + 7);
			}
			AfterRender([this, pitch] {
				CheckViewportCoverage("rapid thumb jumps and reversal");
				Selection(0, 0, {0});
				for (int row : {590, 420, 610, 397}) {
					grid->GetVerticalScroll()->SetPosition((row * pitch) + 11);
				}
				AfterRender([this] {
					CheckViewportCoverage("second rapid mid-document reversal");
					Selection(0, 0, {0});
					Pass("VirtualGridRapidScrollFillsViewport");
					WheelBurstCoverage();
				});
			});
		});
	}

	void WheelBurstCoverage() {
		grid->GetVerticalScroll()->SetPosition(0);
		Schedule([this] {
			auto viewport = grid->GetContainerComposition()->GetGlobalBounds();
			auto point = window->GetNativeWindow()->Convert(Point((viewport.x1 + viewport.x2) / 2, (viewport.y1 + viewport.y2) / 2));
			auto *hwnd = vl::presentation::windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
			POINT screen_point{.x = static_cast<LONG>(point.x.value), .y = static_cast<LONG>(point.y.value)};
			Require(ClientToScreen(hwnd, &screen_point) != 0, "Could not map the owned window's wheel target");
			sample_scroll_frames = true;
			for (auto [count, delta] : {std::pair{140, -120}, std::pair{25, 120}, std::pair{50, -240}}) {
				for (int i = 0; i < count; ++i) {
					int previous_frames = sampled_scroll_frames;
					SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<short>(delta)), MAKELPARAM(screen_point.x, screen_point.y));
					// Render this input frame before draining asynchronously queued
					// follow-up layout work, as can happen during a wheel burst.
					vl::presentation::windows::GetWindowsNativeController()->CallbackService()->Invoker()->InvokeGlobalTimer();
					Require(sampled_scroll_frames > previous_frames, "The native wheel frame did not reach the geometry observer");
					Require(scroll_frame_failure.empty(), scroll_frame_failure);
				}
			}
			sample_scroll_frames = false;
			Require(grid->DebugSnapshot().first_visible_row > 300, "The native wheel burst did not reach the middle of the document");
			Selection(0, 0, {0});
			AfterRender([this] {
				CheckViewportCoverage("wheel burst settled");
				Pass("VirtualGridWheelFramesFillViewport");
				AdaptiveColumns();
			});
		});
	}

	void NativeFrameTint() {
		auto has_tint = [this](int row) {
			auto *style = grid->GetArranger()->GetVisibleStyle(row);
			Require(style && style->GetRelatedControl(), "Frame tint requires a realized native row");
			auto *background = style->GetRelatedControl()->GetControlTemplateObject();
			for (auto *child : background->Children()) {
				auto *fill = dynamic_cast<elements::GuiSolidBackgroundElement *>(child->GetOwnedElement().Obj());
				if (child->GetVisible() && fill && fill->GetColor() == Color(255, 253, 234, 64))
					return true;
			}
			return false;
		};
		Require(!has_tint(1), "The unconfigured native row was tinted before a frame was presented");
		grid->SetFrameVisibilityQuery([](int start, int end) { return start <= 1000 && 1000 < end; });
		Require(has_tint(1), "The unconfigured native row did not show the expected frame tint");
		Require(!has_tint(0), "The selected native row did not suppress the frame tint");
		grid->SetFrameVisibilityQuery({});
		Require(!has_tint(1), "Clearing the displayed frame did not remove the native tint");
		Pass("VirtualGridNativeThemeFrameTint");
	}

	void GridInteractions() {
		CheckVisibleState();
		NativeFrameTint();
		Require(grid->GetArranger()->GetVisibleStyle(0) != nullptr && grid->GetArranger()->GetVisibleStyle(9000) == nullptr,
				"The native arranger did not virtualize offscreen rows");
		Pass("VirtualGridRendersOnlyVisibleRows");
		Mouse(2);
		Selection(2, 2, {2});
		Mouse(4, {.ctrl = true});
		Selection(4, 4, {2, 4});
		Mouse(6, {.shift = true});
		Selection(6, 4, {4, 5, 6});
		Require(selection_notifications == 3, "Mouse changes did not report exactly one notification per action");
		CheckVisibleState();
		Pass("VirtualGridMouseUsesCoreSelection");

		Key(VKEY::KEY_DOWN, {.shift = true});
		Selection(7, 4, {4, 5, 6, 7});
		Key(VKEY::KEY_UP, {.alt = true});
		Selection(6, 6, {4, 5, 6, 7});
		Key(VKEY::KEY_HOME);
		Selection(0, 0, {0});
		// GacUI's fixed-height arranger computes page steps from the full
		// viewport, including the fixed header rather than only visible items.
		auto first_bounds = grid->GetArranger()->GetVisibleStyle(0)->GetGlobalBounds();
		auto second_bounds = grid->GetArranger()->GetVisibleStyle(1)->GetGlobalBounds();
		auto row_pitch = static_cast<int>(second_bounds.y1 - first_bounds.y1);
		Require(row_pitch > 0, "The native rows have no measured pitch");
		auto page_step = std::max(1, static_cast<int>(grid->GetViewBounds().Height()) / row_pitch);
		Key(VKEY::KEY_NEXT);
		auto page_target = document.ActiveRow();
		Require(page_target == page_step,
				"PageDown did not use the native viewport page step: expected " + std::to_string(page_step) + ", actual " + std::to_string(page_target));
		Selection(page_target, page_target, {page_target});
		Require(grid->GetArranger()->GetVisibleStyle(page_target) != nullptr,
				"PageDown did not make its destination visible");
		Key(VKEY::KEY_PRIOR);
		Selection(0, 0, {0});
		Key(VKEY::KEY_END);
		Selection(9999, 9999, {9999});
		Require(selection_notifications == 9, "Keyboard changes did not report exactly one notification per action");
		Pass("VirtualGridKeyboardUsesCoreSelection");
		ContextMenuInteractions();
	}

	void ContextMenuInteractions() {
		grid->SetContextCommandCallbacks([this](std::string_view name) -> std::optional<SubtitleGrid::ContextCommand> {
			if (name == "edit/line/duplicate")
				return SubtitleGrid::ContextCommand{L"Duplicate", context_enabled, false};
			return {};
		}, [this](std::string const& name) { context_executed.push_back(name); });
		Mouse(9998, {.shift = true});
		Selection(9998, 9999, {9998, 9999});
		GuiItemMouseEventArgs right(grid->GetBoundsComposition());
		right.button = NativeMouseButton::Right;
		right.itemIndex = 9997;
		grid->ItemRightButtonDown.Execute(right);
		Require(right.handled && grid->DebugContextMenu() && grid->DebugContextMenu()->GetOpening(), "Right-click did not open the grid context popup");
		Selection(9998, 9999, {9998, 9999});
		InvokeContextCommand();
		Schedule([this] {
			Require(context_executed == std::vector<std::string>{"edit/line/duplicate"}, "Context popup did not dispatch the selected command once");
			Key(VKEY::KEY_APPS);
			context_enabled = false;
			InvokeContextCommand();
			Schedule([this] {
				Require(context_executed.size() == 1, "Context popup dispatched after eligibility was revoked");
				context_enabled = true;
				Key(VKEY::KEY_APPS);
				InvokeContextCommand();
				Mouse(9997);
				Schedule([this] {
					Require(context_executed.size() == 1, "Context popup dispatched against a changed selection");
					Key(VKEY::KEY_APPS);
					InvokeContextCommand();
					grid->SetContextCommandCallbacks({}, {});
					Schedule([this] {
						Require(context_executed.size() == 1, "Context popup dispatched after callback detachment");
						Key(VKEY::KEY_END);
						Pass("GridContextPreservesSelectionAndRejectsStaleCommands");
						ScrollGrid();
					});
				});
			});
		});
	}

	void InvokeContextCommand() {
		auto *menu = grid->DebugContextMenu();
		Require(menu && menu->GetOpening() && menu->GetToolstripItems().Count() == 1, "Context popup has no unique command");
		auto *button = dynamic_cast<GuiToolstripButton *>(menu->GetToolstripItems()[0]);
		Require(button && button->GetEnabled(), "Context popup command was not enabled at presentation");
		GuiEventArgs event(button->GetBoundsComposition());
		button->BeforeClicked.Execute(event);
	}

	void ScrollGrid() {
		CheckVisibleState();
		auto snapshot = grid->DebugSnapshot();
		Require(snapshot.first_visible_row > 9900 && grid->GetArranger()->GetVisibleStyle(9999) != nullptr,
				"End navigation did not expose the final real row");
		window->SetClientSize(Size(720, 300));
		Schedule([this, original_visible_rows = snapshot.visible_rows] {
			CheckVisibleState();
			Require(grid->DebugSnapshot().visible_rows < original_visible_rows,
					"Resizing the real window did not recompute the visible row range");
			Pass("VirtualGridResizeRecomputesVisibleWindow");
			ScrollToTopAndReplace();
		});
	}

	void ScrollToTopAndReplace() {
		grid->GetVerticalScroll()->SetPosition(0);
		Schedule([this] {
			CheckVisibleState();
			auto top = grid->DebugSnapshot();
			Require(top.first_visible_row == 0 && grid->GetArranger()->GetVisibleStyle(0) != nullptr && grid->GetArranger()->GetVisibleStyle(9999) == nullptr,
					"Native scrollbar did not replace the realized row range");
			Selection(9999, 9999, {9999});
			Pass("VirtualGridScrollKeepsBoundedCache");
			document.Load("empty.ass");
			grid->RefreshDocument();
			Schedule([this] {
				auto empty = grid->DebugSnapshot();
				Require(empty.total_rows == 0 && empty.visible_rows == 0 && empty.cached_rows == 0 && empty.visible_line_ids.empty() && empty.selected_rows.empty() && empty.active_row == -1,
						"Replacing with an empty document retained stale rows or selection");
				Require(grid->GetArranger()->GetVisibleStyle(0) == nullptr, "Empty grid retained a native item style");
				document.Load("unicode.ass");
				grid->RefreshDocument();
				Schedule([this] {
					CheckVisibleState();
					Require(grid->DebugSnapshot().total_rows == 6 && grid->DebugSnapshot().first_visible_row == 0,
							"Replacement did not reset the scroll range");
					Selection(0, 0, {0});
					auto *cells = dynamic_cast<list::IListViewItemView *>(grid->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
					Require(cells != nullptr, "The real detail control did not expose its cell provider");
					Require(cells->GetText(0) == L"1" && cells->GetSubItem(0, 0) == L"2" && cells->GetSubItem(0, 1) == L"0:00:01.23" && cells->GetSubItem(0, 2) == L"0:00:04.56",
							"The real detail control displayed incorrect row/layer/timing cells");
					Require(cells->GetSubItem(0, 4) == L"注釈" && cells->GetSubItem(0, 5) == L"語り手" && cells->GetSubItem(0, 10) == LR"({\u1}你好 🌏\N日本語, café)",
							"The real detail control lost Unicode or literal ASS text");
					Pass("VirtualGridReplacementClearsStaleRows");
					RapidScrollCoverage();
				});
			});
		});
	}

	void RequireNativeTextFits(GuiGraphicsComposition *node, elements::GuiSolidLabelElement& label, char const *message) {
		auto natural = vl::Ptr(elements::GuiSolidLabelElement::Create());
		natural->SetFont(label.GetFont());
		natural->SetText(label.GetText());
		natural->SetEllipse(false);
		natural->SetWrapLine(false);
		natural->SetMultiline(false);
		auto *renderer = natural->GetRenderer();
		Require(node->GetRenderTarget() != nullptr, "Native label oracle requires its attached render target");
		renderer->SetRenderTarget(node->GetRenderTarget());
		auto detach = agi::make_scope_exit([&] { renderer->SetRenderTarget(nullptr); });
		auto const required = renderer->GetMinSize().x;
		auto const actual = node->GetGlobalBounds().Width();
		Require(label.GetText().Length() == 0 || required > 0, "Native label oracle did not measure nonempty text");
		Require(actual >= required, std::string(message) + ": actual=" + std::to_string(actual) + ", required=" + std::to_string(required));
	}

	SubtitleGridSnapshot CheckColumns(char const *phase) {
		auto snapshot = grid->DebugSnapshot();
		auto *arranger = dynamic_cast<list::ListViewColumnItemArranger *>(grid->GetArranger());
		Require(arranger && arranger->GetColumnButtons().Count() == 12, "Adaptive grid lost native headers");
		auto const viewport = grid->GetContainerComposition()->GetGlobalBounds();
		auto const available = std::max<vl::vint>(0, grid->GetViewSize().x - arranger->splitterWidth);
		auto const total = std::accumulate(snapshot.column_widths.begin(), snapshot.column_widths.end(), std::int64_t{});
		auto hwnd = vl::presentation::windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		auto const dpi = GetDpiForWindow(hwnd);
		Require(dpi > 0, "Could not observe adaptive grid native DPI");
		std::array<wchar_t const *, 12> titles{L"Line", L"Layer", L"Start", L"End", L"CPS", L"Style", L"Actor", L"Effect", L"Left", L"Right", L"Vert", L"Text"};
		for (int column = 0; column < 12; ++column) {
			auto *header = arranger->GetColumnButtons()[column];
			auto const bounds = header->GetBoundsComposition()->GetGlobalBounds();
			Require(header->GetText() == titles[column], "Native adaptive column order differs");
			Require(bounds.Width() == snapshot.column_widths[column], "Native header and published adaptive width differ");
			Require(snapshot.column_widths[column] > 0 && snapshot.column_minimums[column] > 0,
					"An adaptive column disappeared instead of retaining its header");
			if (!snapshot.manual_columns[column]) {
				Require(snapshot.column_widths[column] >= snapshot.column_minimums[column], "Automatic column undercut its minimum");
				std::vector<GuiGraphicsComposition *> pending{header->GetBoundsComposition()};
				int captions = 0;
				while (!pending.empty()) {
					auto *node = pending.back();
					pending.pop_back();
					if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>(); label && label->GetText() == titles[column]) {
						++captions;
						RequireNativeTextFits(node, *label.Obj(), "Actual automatic header clips its full native title glyph extent");
					}
					for (auto *child : node->Children())
						pending.push_back(child);
				}
				Require(captions == 1, "Automatic column has no unique realized native title label");
			}
			column_trace << phase << '\t' << column << '\t' << dpi << '\t' << available << '\t'
						 << snapshot.column_widths[column] << '\t' << snapshot.column_minimums[column] << '\t'
						 << snapshot.manual_columns[column] << '\t' << snapshot.metadata_scanned_rows << '\t'
						 << snapshot.metadata_updated_rows << '\t' << snapshot.column_text_measurements << '\t'
						 << snapshot.column_layout_publications << '\t' << bounds.x1 << '\t' << bounds.x2 << '\n';
		}
		if (!snapshot.manual_columns[11]) {
			auto floor = total - snapshot.column_widths[11] + snapshot.column_minimums[11];
			for (int column : {5, 6})
				if (!snapshot.manual_columns[column])
					floor -= snapshot.column_widths[column] - snapshot.column_minimums[column];
			Require(total == std::max<std::int64_t>(floor, available), "Automatic Text left a gap or added unnecessary overflow");
			if (total == available && grid->GetViewPosition().x == 0) {
				auto const right = arranger->GetColumnButtons()[11]->GetBoundsComposition()->GetGlobalBounds().x2;
				Require(right + arranger->splitterWidth == viewport.x2, "Native Text edge plus trailing splitter does not fill the viewport");
			}
		}
		if (snapshot.visible_rows) {
			auto *style = grid->GetArranger()->GetVisibleStyle(snapshot.first_visible_row);
			Require(style, "Adaptive geometry has no first realized row");
			std::vector<std::pair<GuiGraphicsComposition *, vl::Ptr<elements::GuiSolidLabelElement>>> labels;
			std::vector<GuiGraphicsComposition *> pending{style};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (!aegisub::gacui::smoke::IsSubtitleGridContentComposition(node))
					continue;
				if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>())
					labels.emplace_back(node, label);
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			std::ranges::sort(labels, {}, [](auto const& label) { return label.first->GetGlobalBounds().x1; });
			Require(labels.size() == 12, "Adaptive row must retain all twelve native labels");
			for (int column = 0; column < 5; ++column) {
				if (snapshot.manual_columns[column])
					continue;
				auto const& [node, label] = labels[column];
				RequireNativeTextFits(node, *label.Obj(), "Actual numeric cell clips its full native glyph extent");
			}
		}
		column_trace.flush();
		Require(static_cast<bool>(column_trace), "Could not write adaptive grid geometry evidence");
		return snapshot;
	}

	void ColumnAlignment() {
		auto *option = OPT_SET("Subtitle/Grid/Column");
		auto const previous = option->GetListBool();
		auto restore = agi::make_scope_exit([&] { option->SetListBool(previous); });
		auto *columns = dynamic_cast<list::IColumnItemView *>(grid->GetItemProvider()->RequestView(list::IColumnItemView::Identifier));
		Require(columns, "The grid does not expose its native column view");
		struct ColumnRefreshProbe final : vl::Object, list::IColumnItemViewCallback {
			std::function<void()> refresh;
			void OnColumnRebuilt() override { refresh(); }
			void OnColumnChanged(bool) override {}
		} probe;
		Require(columns->AttachCallback(&probe), "Could not observe the native column rebuild");
		auto detach = agi::make_scope_exit([&] { columns->DetachCallback(&probe); });
		auto check_labels = [&](char const *phase, vl::vint expected_count, int cps_index) {
			auto *row = grid->GetArranger()->GetVisibleStyle(0);
			Require(row, "The column alignment probe has no realized first row");
			row->ForceCalculateSizeImmediately();
			std::vector<std::pair<vl::vint, Alignment>> labels;
			std::vector<GuiGraphicsComposition *> pending{row};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (!aegisub::gacui::smoke::IsSubtitleGridContentComposition(node))
					continue;
				if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>())
					labels.emplace_back(node->GetGlobalBounds().x1, label->GetHorizontalAlignment());
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			std::ranges::sort(labels, {}, &std::pair<vl::vint, Alignment>::first);
			Require(static_cast<vl::vint>(labels.size()) == expected_count, "Unexpected realized column count in alignment probe");
			for (int index = 0; index < static_cast<int>(labels.size()); ++index) {
				auto const expected = index == cps_index ? Alignment::Center : Alignment::Left;
				Require(labels[index].second == expected, std::string(phase) + ": unexpected native label alignment at column " + std::to_string(index));
			}
		};
		auto check = [&](char const *phase, std::vector<bool> visibility, int cps_index) {
			auto const count = std::ranges::count(visibility, true);
			probe.refresh = [&, phase, count, cps_index] {
				// Exercise the native template refresh while the column mapping is
				// updated and the row still has its old label elements.
				auto *row = dynamic_cast<list::DetailListViewItemTemplate *>(grid->GetArranger()->GetVisibleStyle(0));
				Require(row, "Column rebuild did not retain a detail row before refresh");
				row->RefreshItem();
				check_labels(phase, count, cps_index);
			};
			option->SetListBool(std::move(visibility));
			window->ForceCalculateSizeImmediately();
			check_labels(phase, count, cps_index);
		};
		check("all visible", std::vector<bool>(12, true), 4);
		check("CPS in the primary label", {false, false, false, false, true, true, false, false, false, false, false, true}, 0);
		check("CPS moves to a subitem at the same count", {true, false, false, false, true, false, false, false, false, false, false, true}, 1);
		check("CPS hidden at the same count", {true, true, false, false, false, false, false, false, false, false, false, true}, -1);
		check("all restored", std::vector<bool>(12, true), 4);
		Pass("OnlyCpsIsCenteredAfterNativeColumnRemapping");
	}

	void AdaptiveColumns() {
		Require(static_cast<bool>(column_trace), "Could not create adaptive grid geometry evidence");
		column_trace << "phase\tcolumn\tdpi\tviewport\twidth\tminimum\tmanual\tscanned\tupdated\tmeasurements\tpublications\theader_left\theader_right\n";
		std::ofstream fixture("columns.ass", std::ios::binary);
		fixture << "[Script Info]\nScriptType: v4.00+\n[Events]\n";
		for (int row = 0; row < LargeRowCount; ++row) {
			if (row == 0)
				fixture << "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,11,22,33,scroll up,AAAAAAAAAAAAAAAAAAAAAAAAA\n";
			else if (row == 9000)
				fixture << "Dialogue: 2147483647,9:59:58.00,9:59:59.99,最长字幕样式名前後漢字Ω,最长登场人物名語り手🌏,0,0,0,,字幕 café 🌏\n";
			else
				fixture << "Dialogue: 0,0:00:01.00," << (row == 1 ? "0:00:01.00" : "0:00:02.00")
						<< ',' << (row % 2 ? "短" : "Default") << ',' << (row % 2 ? "甲" : "")
						<< ",0,0,0,,AAAAAAAAAAAAAAAAAAAAAAAAA\n";
		}
		fixture.close();
		Require(static_cast<bool>(fixture), "Could not write adaptive column fixture");
		column_baseline = grid->DebugSnapshot();
		document.Load("columns.ass");
		grid->RefreshDocument();
		auto font = grid->GetDisplayFont();
		font.fontFamily = L"Tahoma";
		font.size = 11;
		grid->ApplyDisplayFont(font);
		window->SetClientSize(Size(1700, 480));
		AfterRender([this] {
			long_columns = CheckColumns("long-offscreen");
			auto *cells = dynamic_cast<list::IListViewItemView *>(grid->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
			Require(cells && cells->GetSubItem(0, 6) == L"scroll up" && cells->GetSubItem(0, 7) == L"11" &&
					cells->GetSubItem(0, 8) == L"22" && cells->GetSubItem(0, 9) == L"33" &&
					cells->GetSubItem(0, 10) == L"AAAAAAAAAAAAAAAAAAAAAAAAA",
					"Effect, margin and text cells are not mapped to their distinct values");
			Pass("GridEffectAndMarginsUseLogicalColumns");
			Require(long_columns.metadata_scanned_rows - column_baseline.metadata_scanned_rows == static_cast<std::uint64_t>(LargeRowCount),
					"Replacing the document did not scan exactly its metadata rows once");
			Require(long_columns.column_text_measurements - column_baseline.column_text_measurements < 128,
					"Repeated metadata names caused per-row native measurement");
			Require(long_columns.first_visible_row == 0 && grid->GetArranger()->GetVisibleStyle(9000) == nullptr &&
						long_columns.column_widths[5] > long_columns.column_minimums[5] && long_columns.column_widths[6] > long_columns.column_minimums[6],
					"Offscreen long Unicode metadata did not influence automatic columns");
			aegisub::gacui::smoke::CaptureWindow(*window, "columns-wide.bmp");
			auto *first = grid->GetArranger()->GetVisibleStyle(0);
			auto *second = grid->GetArranger()->GetVisibleStyle(1);
			Require(first && second, "Longest numeric row check requires initial realized rows");
			auto const pitch = second->GetGlobalBounds().y1 - first->GetGlobalBounds().y1;
			Require(pitch > 0, "Longest numeric row check has no measured pitch");
			grid->GetVerticalScroll()->SetPosition(9000 * pitch);
			AfterRender([this, pitch] {
				auto longest = CheckColumns("longest-numeric-row");
				std::ofstream identity("numeric-scroll-identity.txt");
				identity << "requested_row=9000\nmeasured_pitch=" << pitch
						 << "\nscroll_position=" << grid->GetVerticalScroll()->GetPosition()
						 << "\nview_y=" << grid->GetViewPosition().y
						 << "\nfirst_visible_source=" << longest.first_visible_row
						 << "\nvisible_count=" << longest.visible_rows << '\n';
				auto observed_rows = longest.visible_row_indices;
				observed_rows.push_back(9000);
				for (int row : observed_rows) {
					if (auto *style = grid->GetArranger()->GetVisibleStyle(row)) {
						auto bounds = style->GetGlobalBounds();
						identity << "row=" << row << " top=" << bounds.y1 << " bottom=" << bounds.y2
								 << " cached_height=" << style->GetCachedBounds().Height() << '\n';
					}
				}
				identity.close();
				Require(static_cast<bool>(identity), "Could not write numeric scroll identity evidence");
				Require(longest.first_visible_row == 9000, "Native longest numeric row was not rendered at the viewport top");
				Require(longest.metadata_scanned_rows == long_columns.metadata_scanned_rows &&
							longest.column_text_measurements == long_columns.column_text_measurements,
						"Rendering the offscreen numeric maximum rescanned or remeasured metadata");
				grid->GetVerticalScroll()->SetPosition(0);
				AfterRender([this] {
					Require(CheckColumns("longest-numeric-return").first_visible_row == 0, "Longest numeric observation did not restore the initial viewport");
					ResizeColumns(0);
				});
			});
		});
	}

	void ResizeColumns(int step) {
		static constexpr std::array sizes{960, 961, 720, 1700, 960, 961, 720, 1700};
		if (std::cmp_equal(step, sizes.size())) {
			auto current = CheckColumns("resize-roundtrip");
			Require(current.column_widths == long_columns.column_widths, "Repeated native resize accumulated column drift");
			Require(current.metadata_scanned_rows == long_columns.metadata_scanned_rows && current.metadata_updated_rows == long_columns.metadata_updated_rows &&
						current.column_text_measurements == long_columns.column_text_measurements,
					"Viewport-only resize rescanned or remeasured metadata");
			Pass("AdaptiveColumnsMeasureAndResizeNativeGeometry");
			ColumnNavigation();
			return;
		}
		window->SetClientSize(Size(sizes[step], 480));
		AfterRender([this, step] {
			CheckColumns("resize");
			ResizeColumns(step + 1);
		});
	}

	void ColumnNavigation() {
		column_baseline = grid->DebugSnapshot();
		auto *first = grid->GetArranger()->GetVisibleStyle(0);
		auto *second = grid->GetArranger()->GetVisibleStyle(1);
		Require(first && second, "Adaptive navigation requires initial realized rows");
		auto const pitch = second->GetGlobalBounds().y1 - first->GetGlobalBounds().y1;
		Require(pitch > 0, "Adaptive navigation has no measured row pitch");
		Mouse(3);
		Key(VKEY::KEY_END);
		Key(VKEY::KEY_HOME);
		for (int row : {7000, 100, 9000, 4000, 0})
			grid->GetVerticalScroll()->SetPosition(row * pitch);
		grid->RefreshStyleOptions();
		grid->RefreshFrameHighlight();
		Require(document.ApplyText("Changed body only 字幕 🌏"), "Text-only adaptive fixture edit failed");
		grid->RefreshRows();
		Require(document.MoveSelectedLines(false), "Adaptive order-only fixture edit failed");
		grid->RefreshRows();
		AfterRender([this] {
			auto current = CheckColumns("navigation-text");
			Require(current.metadata_scanned_rows == column_baseline.metadata_scanned_rows && current.metadata_updated_rows == column_baseline.metadata_updated_rows &&
						current.column_text_measurements == column_baseline.column_text_measurements && current.column_layout_publications == column_baseline.column_layout_publications &&
						current.column_allocations == column_baseline.column_allocations,
					"Selection, scrolling, palette, frame highlight, text or order edit rebuilt adaptive metadata or repeated allocation");
			Require(current.column_widths == column_baseline.column_widths, "Navigation changed stable content widths");
			Require(document.ActiveRow() == 1 && document.QueryRows(1, 1).rows.front().text == "Changed body only 字幕 🌏",
					"Order-only edit did not preserve the moved row identity and content");
			CheckVisibleState();
			Pass("AdaptiveColumnsCacheIgnoresNavigationAndText");
			ColumnMetadataHistory();
		});
	}

	void ColumnMetadataHistory() {
		document.SelectMouse(9000);
		column_baseline = grid->DebugSnapshot();
		Require(document.ApplyMetadata({.style = "Default", .actor = "甲"}), "Longest metadata edit failed");
		grid->RefreshRows();
		AfterRender([this] {
			short_columns = CheckColumns("shortened-longest");
			Require(short_columns.metadata_scanned_rows == column_baseline.metadata_scanned_rows &&
						short_columns.metadata_updated_rows == column_baseline.metadata_updated_rows + 1,
					"One-row metadata edit was not an exact incremental update");
			Require(short_columns.column_text_measurements == column_baseline.column_text_measurements,
					"Existing replacement metadata names were measured again");
			Require(short_columns.column_widths[5] < long_columns.column_widths[5] && short_columns.column_widths[6] < long_columns.column_widths[6],
					"Replacing the unique longest values retained stale maximum widths");
			Require(document.Undo(), "Metadata Undo failed");
			grid->RefreshRows();
			AfterRender([this] {
				auto restored = CheckColumns("undo-longest");
				Require(restored.column_widths == long_columns.column_widths, "Metadata Undo did not restore automatic widths");
				Require(document.ActiveRow() == 9000 && document.SelectedRows() == std::vector<int>{9000}, "Metadata Undo lost selection identity");
				Require(document.DeleteSelectedLines(), "Longest row deletion failed");
				grid->RefreshRows();
				AfterRender([this] {
					auto deleted = CheckColumns("deleted-longest");
					Require(deleted.total_rows == LargeRowCount - 1 && deleted.column_widths[5] == short_columns.column_widths[5] &&
								deleted.column_widths[6] == short_columns.column_widths[6] && deleted.column_widths[1] < long_columns.column_widths[1],
							"Structural deletion retained the removed metadata or Layer maximum");
					Require(document.Undo(), "Longest row deletion Undo failed");
					grid->RefreshRows();
					AfterRender([this] {
						Require(CheckColumns("undo-delete").column_widths == long_columns.column_widths, "Deletion Undo did not restore metadata maxima");
						Require(document.Redo(), "Longest row deletion Redo failed");
						grid->RefreshRows();
						AfterRender([this] {
							Require(CheckColumns("redo-delete").total_rows == LargeRowCount - 1, "Deletion Redo failed to remove the row");
							Require(document.Undo(), "Final deletion Undo failed");
							grid->RefreshRows();
							AfterRender([this] {
								Require(CheckColumns("history-restored").column_widths == long_columns.column_widths, "History roundtrip retained stale adaptive widths");
								Pass("AdaptiveColumnsTrackIncrementalMetadataAndHistory");
								ColumnFontsAndManualWidths();
							});
						});
					});
				});
			});
		});
	}

	void DragColumn(int column, int delta) {
		auto *arranger = dynamic_cast<list::ListViewColumnItemArranger *>(grid->GetArranger());
		Require(arranger && arranger->GetColumnSplitters().Count() == 12, "Adaptive grid has no native splitters");
		auto *splitter = arranger->GetColumnSplitters()[column];
		auto const bounds = splitter->GetGlobalBounds();
		auto const viewport = grid->GetContainerComposition()->GetGlobalBounds();
		Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= viewport.x1 && bounds.x2 <= viewport.x2 &&
					bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2,
				"Column drag target is not inside its actual viewport");
		auto before = grid->DebugSnapshot();
		GuiMouseEventArgs down(splitter);
		down.button = NativeMouseButton::Left;
		down.left = true;
		down.x = bounds.Width() / 2;
		down.y = bounds.Height() / 2;
		splitter->GetEventReceiver()->mouseDown.Execute(down);
		Require(down.handled, "Native splitter did not accept mouse down");
		auto move = down;
		move.x += delta;
		splitter->GetEventReceiver()->mouseMove.Execute(move);
		auto up = move;
		up.left = false;
		splitter->GetEventReceiver()->mouseUp.Execute(up);
		auto after = grid->DebugSnapshot();
		Require(after.manual_columns[column] && (delta > 0 ? after.column_widths[column] > before.column_widths[column] : after.column_widths[column] < before.column_widths[column]),
				"Native splitter did not resize and mark its column manual");
	}

	void ColumnFontsAndManualWidths() {
		column_baseline = grid->DebugSnapshot();
		auto font = grid->GetDisplayFont();
		font.size = 27;
		grid->ApplyDisplayFont(font);
		aegisub::presentation::SubtitleGridDisplayOptions options;
		options.time_display_mode = SubtitleTimeDisplayMode::Exact;
		options.show_decimal_cps = true;
		grid->SetDisplayOptions(options);
		AfterRender([this] {
			auto large = CheckColumns("large-exact-decimal");
			Require(large.column_widths[0] > column_baseline.column_widths[0] && large.column_widths[2] > column_baseline.column_widths[2] &&
						large.column_widths[4] > column_baseline.column_widths[4],
					"Font and format growth did not enlarge numeric columns");
			Require(large.metadata_scanned_rows == column_baseline.metadata_scanned_rows && large.metadata_updated_rows == column_baseline.metadata_updated_rows &&
						large.column_text_measurements > column_baseline.column_text_measurements && large.column_text_measurements - column_baseline.column_text_measurements < 128,
					"Font change scanned rows or failed to bound unique-name native measurements");
			auto *cells = dynamic_cast<list::IListViewItemView *>(grid->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
			Require(cells && cells->GetSubItem(2, 1) == L"0:00:01.000" && cells->GetSubItem(2, 3) == L"25.0", "Exact time or decimal CPS content was not displayed");
			auto font = grid->GetDisplayFont();
			font.size = 11;
			grid->ApplyDisplayFont(font);
			grid->SetDisplayOptions({});
			AfterRender([this] {
				Require(CheckColumns("font-format-roundtrip").column_widths == long_columns.column_widths, "Font/format roundtrip changed intrinsic widths");
				DragColumn(0, 37);
				AfterRender([this] {
					DragColumn(5, 27);
					AfterRender([this] {
						DragColumn(11, -43);
						AfterRender([this] {
							auto manual = CheckColumns("manual-splitters");
							Require(manual.manual_columns == aegisub::grid::SubtitleGridVisibility{true, false, false, false, false, true, false, false, false, false, false, true},
									"Resizing individual native splitters pinned unrelated automatic columns");
							manual_widths = manual.column_widths;
							column_baseline = manual;
							aegisub::gacui::smoke::CaptureWindow(*window, "columns-manual.bmp");
							auto font = grid->GetDisplayFont();
							font.size = 27;
							grid->ApplyDisplayFont(font);
							aegisub::presentation::SubtitleGridDisplayOptions options;
							options.time_display_mode = SubtitleTimeDisplayMode::Frame;
							options.timecodes = &column_framerate;
							options.show_decimal_cps = true;
							grid->SetDisplayOptions(options);
							window->SetClientSize(Size(1360, 480));
							AfterRender([this] { ReplaceManualColumns(); });
						});
					});
				});
			});
		});
	}

	void RequireManualColumns(char const *phase) {
		auto current = CheckColumns(phase);
		Require(current.manual_columns == aegisub::grid::SubtitleGridVisibility{true, false, false, false, false, true, false, false, false, false, false, true},
				"Manual column ownership changed after font, format, resize or document replacement");
		for (int column : {0, 5, 11})
			Require(current.column_widths[column] == manual_widths[column], "A manual width was silently replaced by automatic sizing");
	}

	void ReplaceManualColumns() {
		RequireManualColumns("manual-large-frame-resize");
		auto current = grid->DebugSnapshot();
		Require(current.revision == column_baseline.revision && current.active_row == column_baseline.active_row && current.selected_rows == column_baseline.selected_rows &&
					current.metadata_scanned_rows == column_baseline.metadata_scanned_rows,
				"Layout changes modified document identity or scanned metadata");
		auto *cells = dynamic_cast<list::IListViewItemView *>(grid->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
		Require(cells && cells->GetSubItem(2, 1) == L"25" && cells->GetSubItem(2, 2) == L"49", "Frame time cells did not use loaded timecodes");
		aegisub::presentation::SubtitleGridDisplayOptions options;
		options.time_display_mode = SubtitleTimeDisplayMode::Frame;
		options.timecodes = &column_framerate;
		options.show_decimal_cps = true;
		column_framerate = agi::vfr::Framerate(1000.0);
		grid->SetDisplayOptions(options, true);
		AfterRender([this, current, options] {
			RequireManualColumns("manual-reloaded-timecodes");
			auto reloaded = grid->DebugSnapshot();
			auto *cells = dynamic_cast<list::IListViewItemView *>(grid->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
			Require(cells && cells->GetSubItem(2, 1) == L"1000" && cells->GetSubItem(2, 2) == L"1999",
					"Reloading the same timecodes object retained old frame text");
			Require(reloaded.column_widths[2] > current.column_widths[2] && reloaded.column_widths[3] > current.column_widths[3],
					"Reloading the same timecodes object did not resize longer frame values");
			Require(reloaded.metadata_scanned_rows == current.metadata_scanned_rows && reloaded.metadata_updated_rows == current.metadata_updated_rows &&
						reloaded.column_text_measurements == current.column_text_measurements,
					"Timecode reload scanned rows or remeasured font glyphs");
			column_framerate = agi::vfr::Framerate(25.0);
			grid->SetDisplayOptions(options, true);
			AfterRender([this, current] {
				RequireManualColumns("manual-restored-timecodes");
				auto restored = grid->DebugSnapshot();
				auto *cells = dynamic_cast<list::IListViewItemView *>(grid->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
				Require(cells && cells->GetSubItem(2, 1) == L"25" && cells->GetSubItem(2, 2) == L"49" &&
							restored.column_widths[2] == current.column_widths[2] && restored.column_widths[3] == current.column_widths[3],
						"Restoring the same timecodes object did not restore frame text and widths");
				Require(restored.metadata_scanned_rows == current.metadata_scanned_rows && restored.metadata_updated_rows == current.metadata_updated_rows &&
							restored.column_text_measurements == current.column_text_measurements,
						"Restoring timecodes scanned rows or remeasured font glyphs");
				ReplaceWithoutTimecodes();
			});
		});
	}

	void ReplaceWithoutTimecodes() {
		aegisub::presentation::SubtitleGridDisplayOptions options;
		options.time_display_mode = SubtitleTimeDisplayMode::Frame;
		grid->SetDisplayOptions(options);
		AfterRender([this] {
			RequireManualColumns("manual-no-timecodes");
			auto *cells = dynamic_cast<list::IListViewItemView *>(grid->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
			Require(cells && cells->GetSubItem(2, 1) == L"" && cells->GetSubItem(2, 2) == L"", "Missing timecodes retained stale frame numbers");
			grid->SetDisplayOptions({});
			document.Load("unicode.ass");
			grid->RefreshDocument();
			AfterRender([this] {
				RequireManualColumns("manual-replaced");
				Require(grid->DebugSnapshot().total_rows == 6, "Replacement retained old row inventory");
				document.Load("empty.ass");
				grid->RefreshDocument();
				AfterRender([this] {
					RequireManualColumns("manual-empty");
					auto empty = grid->DebugSnapshot();
					Require(empty.total_rows == 0 && empty.visible_rows == 0 && empty.column_widths[1] == empty.column_minimums[1] &&
								empty.column_widths[6] == empty.column_minimums[6],
							"Empty document retained old Layer/Actor widths or rows");
					Pass("AdaptiveColumnsPreserveManualWidthsAndFormatChanges");
					completed = true;
					window->Close();
				});
			});
		});
	}

	public:
	void Run() {
		Require(static_cast<bool>(report), "Could not create the smoke report");
		for (std::size_t i = 0; i < FixtureNames.size(); ++i)
			fixture_bytes[i] = ReadBytes(FixtureNames[i]);
		wchar_t mode[2]{};
		bool const column_alignment_only = GetEnvironmentVariableW(L"AEGISUB_GACUI_GRID_COLUMN_ALIGNMENT_ONLY", mode, 2) == 1 && mode[0] == L'1';
		std::optional<agi::Options> alignment_options;
		auto *previous_options = config::opt;
		auto restore_options = agi::make_scope_exit([&] {
			if (alignment_options) {
				window.reset();
				config::opt = previous_options;
			}
		});
		if (column_alignment_only) {
			alignment_options.emplace("grid-alignment-options.json", std::pair{reinterpret_cast<char const *>(default_config), default_config_size}, agi::Options::FLUSH_SKIP);
			config::opt = &*alignment_options;
		}
		if (!column_alignment_only) {
			LoadsUnicodeAssFields();
			FailedAndCancelledLoads();
			EmptyAndAdoptedDocuments();
			LargeDocumentQueriesStayBounded();
			SelectionUsesCorePolicy();
			AsyncLoaderChecks();
		}
		document.Load(column_alignment_only ? "unicode.ass" : "large.ass");
		window = std::make_unique<GuiWindow>(vl::presentation::theme::ThemeName::Window);
		window->SetText(L"AegisubGac grid smoke");
		window->SetClientSize(Size(960, 480));
		grid = new SubtitleGrid(document, [this] { ++selection_notifications; });
		grid->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		window->AddChild(grid);
		auto *frame_probe = new GuiBoundsComposition;
		frame_probe->SetExpectedBounds(Rect(Point(0, 0), Size(1, 1)));
		auto *observer = vl::presentation::elements::GuiDirect2DElement::Create();
		observer->Rendering.AttachLambda([this](GuiGraphicsComposition *, vl::presentation::elements::GuiDirect2DElementEventArgs&) {
			if (sample_scroll_frames && scroll_frame_failure.empty()) {
				++sampled_scroll_frames;
				try {
					CheckViewportCoverage("native wheel rendered frame");
				}
				catch (std::exception const& error) {
					scroll_frame_failure = error.what();
				}
			}
		});
		frame_probe->SetOwnedElement(vl::Ptr(observer));
		window->GetContainerComposition()->AddChild(frame_probe);
		Schedule([this, column_alignment_only] {
			if (column_alignment_only) {
				ColumnAlignment();
				completed = true;
				window->Close();
			}
			else
				GridInteractions();
		});
		GetApplication()->Run(window.get());
		Require(failure.empty(), failure);
		Require(completed, "The real window exited before the grid checks completed");
		for (std::size_t i = 0; i < FixtureNames.size(); ++i)
			Require(ReadBytes(FixtureNames[i]) == fixture_bytes[i], "Read-only loading or navigation modified an input ASS file");
		Pass("InputSubtitleFilesRemainByteIdentical");
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		GridSmoke smoke;
		smoke.Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("grid-result.txt", std::ios::app) << "STATUS failed\n"
														<< error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("grid-result.txt", std::ios::app) << "STATUS failed\n"
														<< error.what() << '\n';
	}
	catch (...) {
		std::ofstream("grid-result.txt", std::ios::app) << "STATUS failed\nUnexpected non-standard smoke exception\n";
	}
}
