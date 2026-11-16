#include "gacui_text_drag_probe.h"

#include "gacui_owned_io.h"
#include "gacui_test_services.h"
#include "gacui_window_capture.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "options.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_layout.h"
#include "ui_services.h"

#include <libaegisub/hotkey.h>
#include <libaegisub/scope_exit.h>

#include <commctrl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace aegisub::gacui::smoke {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

namespace {
void RequireDrag(bool condition, char const *message) {
	if (!condition) throw std::runtime_error(message);
}

class DiscardDragDocument final : public agi::InteractionSink {
	public:
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		RequireDrag(request.buttons == agi::InteractionButtons::YesNoCancel, "Unexpected drag fixture interaction");
		return agi::InteractionResult::No;
	}
};

std::vector<std::string> DragRows(SubtitleDocument const& document) {
	std::vector<std::string> result;
	for (auto const& line : document.ReadOnlyFile()->Events) result.push_back(line.GetEntryData());
	return result;
}

std::vector<std::string> DragMetadata(SubtitleDocument const& document) {
	std::vector<std::string> result;
	for (auto const& line : document.ReadOnlyFile()->Events) {
		AssDialogue metadata(line);
		metadata.Text = "";
		result.push_back(metadata.GetEntryData());
	}
	return result;
}

void RequireBookmark(SubtitleDocument const& document, SubtitleTextSelection expected) {
	auto const actual = document.TextSelection();
	RequireDrag(actual.insertion_point == expected.insertion_point && actual.selection_start == expected.selection_start && actual.selection_end == expected.selection_end,
				"Drag history did not restore the exact directed UTF-16 bookmark");
}

int RenderedMarkerPixels(std::filesystem::path const& path, int x, int top, int bottom, agi::Color color) {
	std::ifstream input(path, std::ios::binary);
	BITMAPFILEHEADER file{};
	BITMAPINFOHEADER info{};
	input.read(reinterpret_cast<char *>(&file), sizeof file);
	input.read(reinterpret_cast<char *>(&info), sizeof info);
	RequireDrag(input && file.bfType == 0x4D42 && info.biBitCount == 32 && info.biCompression == BI_RGB &&
					info.biWidth > x && x >= 0 && top >= 0 && bottom > top && bottom <= std::abs(info.biHeight),
				"Marker oracle did not receive a complete native GPU BMP ROI");
	int count = 0;
	for (int y = top; y < bottom; ++y) {
		auto const row = info.biHeight > 0 ? info.biHeight - 1 - y : y;
		input.seekg(static_cast<std::streamoff>(file.bfOffBits) + (static_cast<std::streamoff>(row) * info.biWidth + x) * 4);
		std::array<unsigned char, 4> pixel{};
		input.read(reinterpret_cast<char *>(pixel.data()), pixel.size());
		RequireDrag(static_cast<bool>(input), "Native marker image ended inside its asserted ROI");
		if (pixel[0] == color.b && pixel[1] == color.g && pixel[2] == color.r) ++count;
	}
	return count;
}
}

// The queued release leases this complete bundle, not a no-op shared_ptr around
// borrowed controller/model objects. Destruction-before-dispatch stays weak.
class BodyTextDragProbe {
	using Clock = std::chrono::steady_clock;
	inline static std::uint64_t next_stream = 0;
	inline static std::uint64_t next_owner = 0;
	inline static std::uint64_t sequence = 0;
	static constexpr char Source[] = "甲乙😀XYZ丙丁\\N尾abc";

	struct Owner {
		std::uint64_t const id = ++next_owner;
		SubtitleDocument document;
		SubtitleLoader loader;
		std::shared_ptr<GuiWindow> window;
		std::unique_ptr<EditorWindow> editor;
		std::vector<std::exception_ptr> errors;
		std::shared_ptr<std::ofstream> journal;
		HWND observed = nullptr;

		void Record(char const *event, UINT message = 0, LPARAM data = 0) const {
			*journal << ++sequence << '\t' << event << '\t' << id << '\t' << GetCurrentProcessId() << '\t' << GetCurrentThreadId() << '\t'
					 << reinterpret_cast<std::uintptr_t>(observed) << '\t' << message << '\t' << data << '\t' << reinterpret_cast<std::uintptr_t>(GetCapture()) << '\t'
					 << (editor ? static_cast<int>(editor->GetBodyTextDragState().phase) : -1) << '\n'
					 << std::flush;
			RequireDrag(static_cast<bool>(*journal), "Could not retain the actual drag/native lifetime journal");
		}
		static LRESULT CALLBACK Observe(HWND hwnd, UINT message, WPARAM flags, LPARAM data, UINT_PTR id, DWORD_PTR context) noexcept {
			auto *self = reinterpret_cast<Owner *>(context);
			try {
				if (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_CAPTURECHANGED || message == WM_CANCELMODE ||
					message == WM_KILLFOCUS || message == WM_ENABLE || message == WM_CLOSE || message == WM_DESTROY || message == WM_NCDESTROY)
					self->Record("native", message, data);
				if (message == WM_NCDESTROY) {
					RequireDrag(RemoveWindowSubclass(hwnd, Observe, id) != FALSE, "Could not retire the drag journal subclass");
					self->observed = nullptr;
				}
			}
			catch (...) {
				self->errors.push_back(std::current_exception());
			}
			return DefSubclassProc(hwnd, message, flags, data);
		}
		~Owner() {
			loader.CancelAndWait();
			editor.reset();
			window.reset();
		}
		void Check() const {
			if (!errors.empty()) std::rethrow_exception(errors.front());
		}
	};
	struct Target {
		Point logical;
		LPARAM device;
	};
	struct Request {
		EditorWindow::BodyTextDragTicket native;
		std::uint64_t stream;
		std::uint64_t generation;
		Target target;
		bool copy;
	};
	static auto Fields(Owner const& owner) {
		auto const& editor = *owner.editor;
		return std::tuple{editor.GetActorEditor()->GetText(), editor.GetEffectEditor()->GetText(), editor.GetLayerEditor()->GetText(),
						  editor.GetMarginEditor(0)->GetText(), editor.GetMarginEditor(1)->GetText(), editor.GetMarginEditor(2)->GetText(),
						  editor.GetStartEditor()->GetText(), editor.GetEndEditor()->GetText(), editor.GetDurationEditor()->GetText(), editor.HasDraft(), editor.GetTimingRange()};
	}
	static auto Snapshot(Owner const& owner) {
		auto const& document = owner.document;
		auto const selection = document.TextSelection();
		auto *body = owner.editor->GetTextEditor();
		return std::tuple{DragRows(document), document.Path(), document.Revision(), document.CommittedRevision(), document.IsModified(),
						  document.CanUndo(), document.CanRedo(), document.ActiveRow(), document.SelectedRows(), selection.insertion_point, selection.selection_start, selection.selection_end,
						  body->GetText(), body->GetCaretBegin(), body->GetCaretEnd(), Fields(owner)};
	}
	struct Stream : std::enable_shared_from_this<Stream> {
		enum class Phase : std::uint8_t { Idle,
										  Pressed,
										  Releasing,
										  Retired,
										  Failed };
		std::uint64_t const id = ++next_stream;
		std::uint64_t generation = 0;
		std::weak_ptr<Owner> owner;
		IoCommandState io;
		std::shared_ptr<std::ofstream> journal;
		Clock::time_point deadline;
		Phase phase = Phase::Idle;
		int pending = 0, accepted = 0, cancelled = 0, replayed = 0, retired = 0, drained = 0;
		std::exception_ptr failure;

		void Record(char const *event, Request const& request) const {
			*journal << ++sequence << '\t' << event << '\t' << id << '\t' << generation << '\t' << static_cast<int>(phase) << '\t'
					 << io.leftPressing << '\t' << io.pressingKeys.Count() << '\t' << request.stream << '\t' << request.generation << '\t'
					 << request.native.interaction << '\t' << request.native.lifetime.expired() << '\n'
					 << std::flush;
			RequireDrag(static_cast<bool>(*journal), "Could not retain drag release/drain/ACK ordering");
		}
		void Check() const {
			if (failure) std::rethrow_exception(failure);
		}
		Request Issue(Target target, bool copy = false) {
			auto lease = owner.lock();
			RequireDrag(lease && lease->editor && phase == Phase::Idle && io.leftPressing, "Release ticket lacks an idle owned stream and held SDK Down");
			phase = Phase::Pressed;
			Request result{.native = lease->editor->PrepareBodyTextRelease(), .stream = id, .generation = ++generation, .target = target, .copy = copy};
			Record("issued", result);
			return result;
		}
		void Queue(Request const& request, std::function<void()> const& after_native = {}) {
			++pending;
			Record("queued", request);
			std::weak_ptr<Stream> weak = shared_from_this();
			GetCurrentController()->AsyncService()->InvokeInMainThread(nullptr, [weak, request, after_native] {
				auto self = weak.lock();
				if (!self) return;
				auto done = agi::make_scope_exit([&] { --self->pending; });
				try {
					RequireDrag(Clock::now() < self->deadline, "Drag release exceeded the frozen scenario deadline");
					if (self->id != request.stream || self->generation != request.generation || self->phase != Phase::Pressed) {
						++self->replayed;
						self->Record("foreign-or-replayed", request);
						return;
					}
					auto lease = self->owner.lock();
					if (!lease || request.native.lifetime.expired()) {
						self->phase = Phase::Retired;
						++self->retired;
						self->Record("owner-retired-without-sdk-work", request);
						return;
					}
					self->phase = Phase::Releasing;
					auto const unchanged = Snapshot(*lease);
					Send(*lease, WM_LBUTTONUP, request.copy ? MK_CONTROL : 0, request.target.device);
					RequireDrag(Snapshot(*lease) == unchanged, "Native Up committed before the owned SDK drain ACK");
					self->Record("native-up-provisional", request);
					if (after_native) after_native();
					if (request.native.lifetime.expired()) {
						self->phase = Phase::Retired;
						++self->retired;
						self->Record("adapter-retired-without-sdk-work", request);
						return;
					}
					Native(*lease);
					auto const before_drain = Snapshot(*lease);
					auto const command = vl::WString(L"!LeftUp:") + vl::itow(request.target.logical.x) + L"," + vl::itow(request.target.logical.y) + (request.copy ? L",ctrl" : L"");
					RunIo(*lease, self->io, command);
					FlushOwnedWindowTasks(*lease->window, RequireIsolatedKeyDesktop, self->deadline);
					if (request.copy) {
						RunIo(*lease, self->io, L"!KeyUp:Ctrl");
						FlushOwnedWindowTasks(*lease->window, RequireIsolatedKeyDesktop, self->deadline);
					}
					lease->Check();
					RequireDrag(!self->io.leftPressing && self->io.pressingKeys.Count() == 0, "Drag release did not finish the official SDK mouse/modifier drain");
					RequireDrag(Snapshot(*lease) == before_drain, "Official SDK drain committed or changed the source before ACK");
					++self->drained;
					self->Record("official-sdk-drained", request);
					if (lease->editor->AcknowledgeBodyTextRelease(request.native))
						++self->accepted;
					else
						++self->cancelled;
					self->phase = Phase::Idle;
					self->Record("ack-complete", request);
				}
				catch (...) {
					self->failure = std::current_exception();
					self->phase = Phase::Failed;
				}
			});
		}
	};

	GuiWindow& parent;
	std::ofstream& report;
	Clock::time_point const deadline = Clock::now() + std::chrono::seconds(45);
	std::shared_ptr<std::ofstream> native = std::make_shared<std::ofstream>("text-drag-native.tsv");
	std::shared_ptr<std::ofstream> protocol = std::make_shared<std::ofstream>("text-drag-release.tsv");

	static HWND Native(Owner const& owner) {
		RequireIsolatedKeyDesktop();
		auto *native = owner.window->GetNativeWindow();
		auto *form = native ? windows::GetWindowsForm(native) : nullptr;
		auto hwnd = form ? form->GetWindowHandle() : nullptr;
		DWORD pid = 0, owner_pid = 0;
		auto const parent = GetWindow(hwnd, GW_OWNER);
		RequireDrag(IsWindow(hwnd) && GetWindowThreadProcessId(hwnd, &pid) == GetCurrentThreadId() && pid == GetCurrentProcessId() &&
						(!parent || (GetWindowThreadProcessId(parent, &owner_pid) == GetCurrentThreadId() && owner_pid == pid)),
					"Drag input escaped its owned HWND/PID/UI-thread lifetime");
		return hwnd;
	}
	static void Send(Owner& owner, UINT message, WPARAM flags, LPARAM coordinates) {
		SendMessageW(Native(owner), message, flags, coordinates);
		owner.Check();
	}
	static void RunIo(Owner& owner, IoCommandState& io, vl::WString const& command) {
		Native(owner);
		auto const result = windows::RunIOCommandOnWindowsNativeWindow(&io, owner.window->GetNativeWindow(), command);
		if (result != L"Queued") {
			auto const detail = vl::wtou8(vl::WString(L"Owned drag SDK IO rejected [") + command + L"]: " + result);
			throw std::runtime_error(std::string(reinterpret_cast<char const *>(detail.Buffer()), static_cast<std::size_t>(detail.Length())));
		}
	}
	void Flush(GuiWindow& window) const {
		RequireDrag(Clock::now() < deadline, "Drag scenario exhausted its fixed 45-second total deadline");
		FlushOwnedWindowTasks(window, RequireIsolatedKeyDesktop, deadline);
	}
	void Settle(Stream& stream) const {
		for (int turn = 0; turn < 32 && stream.pending && Clock::now() < deadline; ++turn) {
			Flush(parent);
			stream.Check();
		}
		RequireDrag(stream.pending == 0, "Owned drag release did not reach its real drain ACK barrier");
		stream.Check();
	}
	void Pass(char const *name) const {
		RequireDrag(Clock::now() < deadline, "Drag scenario exhausted its fixed 45-second total deadline");
		report << "PASS " << name << '\n'
			   << std::flush;
	}
	static void WriteSource(std::string const& text) {
		std::ofstream out("text-drag.ass", std::ios::binary);
		out << "[Script Info]\nScriptType: v4.00+\nTitle: Drag fixture retained metadata\n\n[Events]\n"
			<< "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
			<< "Dialogue: 3,0:00:01.00,0:00:04.00,Default,source,0011,0022,0033,retained," << text << '\n'
			<< "Comment: 5,0:00:05.00,0:00:06.00,Default,selected-one,0001,0002,0003,comment,Other selected full text\n"
			<< "Dialogue: 7,0:00:07.00,0:00:08.00,Default,selected-two,0004,0005,0006,effect,Different selected full text\n"
			<< "Dialogue: 9,0:00:09.00,0:00:10.00,Default,unrelated,0007,0008,0009,keep,Unrelated untouched row\n";
		RequireDrag(static_cast<bool>(out), "Could not retain the Unicode drag source fixture");
	}
	void Reset(Owner& owner, bool reverse = false, std::string const& source = Source) const {
		WriteSource(source);
		owner.document.Load("text-drag.ass");
		RequireDrag(owner.document.ApplyVisualSelection({1, 2}, 0), "Drag fixture could not keep active outside the selected rows");
		owner.editor->RefreshRows(true);
		auto const selection = SubtitleTextSelection{.insertion_point = reverse ? 2 : 5, .selection_start = 2, .selection_end = 5};
		owner.document.SetTextSelection(selection);
		owner.editor->RestoreTextSelection(selection);
		owner.editor->GetActorEditor()->SetText(L"pending drag actor");
		owner.editor->GetEffectEditor()->SetText(L"pending drag effect");
		RequireDrag(owner.editor->SetTimingDraft(1400, 3200), "Drag fixture did not stage an actual timing draft");
		owner.editor->FocusBody();
		SetFocus(Native(owner));
		owner.window->ForceCalculateSizeImmediately();
		Flush(*owner.window);
		owner.Check();
		RequireDrag(owner.document.ActiveText() == source && !owner.document.CanUndo() && !owner.document.CanRedo() && !owner.document.IsModified() &&
						owner.editor->HasDraft() && owner.editor->GetTextEditor()->GetFocused() && owner.editor->GetBodyTextDragState().phase == BodyTextDragPhase::Idle,
					"Drag fixture did not start from its exact clean source plus independent staged fields");
		RequireBookmark(owner.document, selection);
	}
	std::shared_ptr<Owner> MakeOwner() {
		auto result = std::make_shared<Owner>();
		result->journal = native;
		WriteSource(Source);
		result->document.Load("text-drag.ass");
		result->window = std::make_shared<GuiWindow>(theme::ThemeName::Window);
		result->window->SetText(L"AegisubGac same-control body drag");
		result->window->GetNativeWindow()->SetParent(parent.GetNativeWindow());
		result->window->SetClientSize(Size(960, 640));
		auto *layout = new WorkspaceLayout;
		RequireDrag(result->window->AddChild(layout), "Could not mount the product XML drag workspace");
		layout->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		layout->SetMediaVisible(false, false);
		std::weak_ptr<Owner> weak = result;
		result->editor = std::make_unique<EditorWindow>(*result->window, result->document, result->loader, std::shared_ptr<agi::FileDialogService>{}, std::make_shared<DiscardDragDocument>(), [weak](std::exception_ptr const& error) { if (auto owner = weak.lock()) owner->errors.push_back(error); }, layout->GetEditorMount(), std::make_shared<MemoryRowClipboard>(), std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{}, R"({"Default":{"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]}})"), std::shared_ptr<agi::BackgroundRunnerFactory>{}, layout->GetEditorMounts());
		result->observed = Native(*result);
		RequireDrag(SetWindowSubclass(result->observed, Owner::Observe, reinterpret_cast<UINT_PTR>(result.get()), reinterpret_cast<DWORD_PTR>(result.get())) != FALSE,
					"Could not install the owned drag native journal");
		result->window->Show();
		result->window->ForceCalculateSizeImmediately();
		Reset(*result);
		result->Record("owner-ready");
		return result;
	}
	[[nodiscard]] std::shared_ptr<Stream> MakeStream(std::shared_ptr<Owner> const& owner) const {
		auto result = std::make_shared<Stream>();
		result->owner = owner;
		result->deadline = deadline;
		result->journal = protocol;
		return result;
	}
	Target PointAt(Owner& owner, int offset, bool ensure_visible = true) const {
		auto *body = owner.editor->GetTextEditor();
		auto const caret = owner.editor->BodyCaretPosition(offset);
		if (ensure_visible) body->EnsureTextPositionVisible(caret, false);
		owner.window->ForceCalculateSizeImmediately();
		Flush(*owner.window);
		auto *composition = owner.editor->BodyDocumentComposition();
		auto const bounds = body->GetCaretBounds(caret, false);
		Point const local(bounds.x1, (bounds.y1 + bounds.y2) / 2);
		RequireDrag(body->CalculateCaretFromPoint(local) == caret, "Drag target does not round-trip through the stock caret hit");
		auto const origin = composition->GetGlobalBounds();
		Point const logical(origin.x1 + local.x, origin.y1 + local.y);
		auto const device = owner.window->GetNativeWindow()->Convert(logical);
		auto const back = owner.window->GetNativeWindow()->Convert(device);
		RequireDrag(body->CalculateCaretFromPoint(Point(back.x - origin.x1, back.y - origin.y1)) == caret, "Drag target loses its scalar caret in native DPI conversion");
		RECT client{};
		RequireDrag(GetClientRect(Native(owner), &client) && device.x.value >= 0 && device.y.value >= 0 && device.x.value < client.right && device.y.value < client.bottom,
					"Drag target escaped the actual native client");
		for (auto *ancestor = composition; ancestor; ancestor = ancestor->GetParent())
			RequireDrag(ancestor->GetVisible() && ancestor->GetGlobalBounds().Contains(logical), "Drag target is clipped by a real visible ancestor");
		return {.logical = logical, .device = MAKELPARAM(static_cast<WORD>(device.x.value), static_cast<WORD>(device.y.value))};
	}
	Target Down(Owner& owner, Stream& stream, bool copy = false) const {
		RequireDrag(stream.phase == Stream::Phase::Idle && !stream.io.leftPressing && stream.io.pressingKeys.Count() == 0, "New drag inherited an unfinished SDK input stream");
		auto const target = PointAt(owner, 4);
		auto const before = Snapshot(owner);
		// Mouse suffix modifiers last for one SDK command, not the whole gesture.
		if (copy) {
			RunIo(owner, stream.io, L"!KeyDown:Ctrl");
			Flush(*owner.window);
			owner.Check();
		}
		owner.editor->SetOwnedBodyTextInput(true);
		auto reset = agi::make_scope_exit([&] { owner.editor->SetOwnedBodyTextInput(false); });
		auto const command = vl::WString(L"!LeftDown:") + vl::itow(target.logical.x) + L"," + vl::itow(target.logical.y) + (copy ? L",ctrl" : L"");
		RunIo(owner, stream.io, command);
		Flush(*owner.window);
		owner.Check();
		RequireDrag(owner.editor->GetBodyTextDragState().phase == BodyTextDragPhase::Armed && stream.io.leftPressing && GetCapture() == Native(owner) && Snapshot(owner) == before,
					"Owned selected-text Down did not arm without changing stock selection, drafts or history");
		return target;
	}
	void Move(Owner& owner, Stream& stream, Target target, bool copy = false) const {
		auto const before = Snapshot(owner);
		auto const command = vl::WString(L"!MouseMove:") + vl::itow(target.logical.x) + L"," + vl::itow(target.logical.y) + (copy ? L",ctrl" : L"");
		RunIo(owner, stream.io, command);
		Flush(*owner.window);
		owner.Check();
		RequireDrag(Snapshot(owner) == before, "Drop-point preview mutated text, bookmarks, history or staged fields");
	}
	void MarkerImage(Owner& owner, std::string const& before, std::string const& preview, std::string const& clean, std::function<void()> const& cancel) const {
		auto const marker = owner.editor->GetBodyTextDragState();
		RequireDrag(marker.phase == BodyTextDragPhase::Preview && marker.target_valid && marker.marker_bounds.Width() == (marker.copy ? 4 : 2), "Preview does not expose the correct live move/copy marker allocation");
		CaptureWindow(*owner.window, preview);
		auto const p1 = owner.window->GetNativeWindow()->Convert(marker.marker_bounds.LeftTop());
		auto const p2 = owner.window->GetNativeWindow()->Convert(marker.marker_bounds.RightBottom());
		auto const x = static_cast<int>((p1.x.value + p2.x.value) / 2), top = static_cast<int>(p1.y.value + 2), bottom = static_cast<int>(p2.y.value - 2);
		auto const color = OPT_GET("Colour/Subtitle/Syntax/Normal")->GetColor();
		auto const baseline = RenderedMarkerPixels(before, x, top, bottom, color);
		auto const rendered = RenderedMarkerPixels(preview, x, top, bottom, color);
		RequireDrag(bottom - top >= 5 && rendered >= bottom - top - 1 && baseline < rendered - 3, "Actual GPU drop marker is absent although drag state reports a valid target");
		cancel();
		RequireDrag(owner.editor->GetBodyTextDragState().phase == BodyTextDragPhase::Idle && owner.editor->GetBodyTextDragState().marker_bounds.Width() == 0, "Cancelled preview retained its marker state");
		CaptureWindow(*owner.window, clean);
		auto const cleared = RenderedMarkerPixels(clean, x, top, bottom, color);
		RequireDrag(cleared < rendered - 3, "Actual GPU drop marker remained visible after cancellation");
		std::ofstream geometry("text-drag-marker-roi.tsv", std::ios::app);
		geometry << before << '\t' << preview << '\t' << clean << '\t' << Native(owner) << '\t' << GetDpiForWindow(Native(owner)) << '\t'
				 << x << '\t' << top << '\t' << bottom << '\t' << baseline << '\t' << rendered << '\t' << cleared << '\t'
				 << static_cast<int>(color.r) << '\t' << static_cast<int>(color.g) << '\t' << static_cast<int>(color.b) << '\n';
		RequireDrag(static_cast<bool>(geometry), "Could not retain the independent GPU marker ROI measurements");
	}
	void UndoRedo(Owner& owner, std::vector<std::string> const& before, std::vector<std::string> const& after, SubtitleTextSelection original, SubtitleTextSelection inserted) const {
		OwnedKeyIo keys(*owner.window);
		keys.Run(L"!KeyPress:Ctrl+Z");
		Flush(*owner.window);
		owner.Check();
		RequireDrag(DragRows(owner.document) == before && !owner.document.CanUndo() && owner.document.CanRedo() && !owner.document.IsModified(), "One global Undo did not restore all selected-plus-active texts in exactly one transaction");
		RequireBookmark(owner.document, original);
		RequireDrag(owner.editor->CaptureTextSelection().insertion_point == original.insertion_point &&
						owner.editor->CaptureTextSelection().selection_start == original.selection_start && owner.editor->CaptureTextSelection().selection_end == original.selection_end,
					"Global Undo restored the model bookmark but not the stock viewer caret");
		keys.Run(L"!KeyPress:Ctrl+Y");
		Flush(*owner.window);
		owner.Check();
		RequireDrag(DragRows(owner.document) == after && owner.document.CanUndo() && !owner.document.CanRedo() && owner.document.IsModified(), "One global Redo did not restore the complete drop transaction");
		RequireBookmark(owner.document, inserted);
		RequireDrag(owner.editor->CaptureTextSelection().insertion_point == inserted.insertion_point &&
						owner.editor->CaptureTextSelection().selection_start == inserted.selection_start && owner.editor->CaptureTextSelection().selection_end == inserted.selection_end,
					"Global Redo restored the model bookmark but not the stock viewer caret");
	}

	public:
	BodyTextDragProbe(GuiWindow& parent, std::ofstream& report) : parent(parent), report(report) {
		*native << "sequence\tevent\towner\tpid\tthread\thwnd\tmessage\tdata\tcapture\tphase\n";
		*protocol << "sequence\tevent\tstream\tgeneration\tphase\tleft\tkeys\trequest_stream\trequest_generation\tinteraction\texpired\n";
	}
	void Run() {
		auto owner = MakeOwner();
		auto stream = MakeStream(owner);
		{
			Down(*owner, *stream);
			CaptureWindow(*owner->window, "text-drag-move-before.bmp");
			auto const target = PointAt(*owner, 14);
			Move(*owner, *stream, target);
			RequireDrag(owner->editor->GetBodyTextDragState().target_utf16 == 14, "Move preview did not hit the exact literal UTF-16 target");
			auto const baseline = Snapshot(*owner);
			auto request = stream->Issue(target);
			MarkerImage(*owner, "text-drag-move-before.bmp", "text-drag-move-preview.bmp", "text-drag-move-cancelled.bmp", [&] {
				Send(*owner, WM_CANCELMODE, 0, 0);
				stream->Queue(request);
				Settle(*stream);
			});
			RequireDrag(Snapshot(*owner) == baseline && stream->accepted == 0 && stream->cancelled == 1 && stream->drained == 1, "Preview cancellation changed the source or skipped its controlled drain");
			{
				auto const original_color = OPT_GET("Colour/Subtitle/Syntax/Normal")->GetColor();
				auto restore_color = agi::make_scope_exit([&] { OPT_SET("Colour/Subtitle/Syntax/Normal")->SetColor(original_color); });
				auto const color_baseline = Snapshot(*owner);
				OPT_SET("Colour/Subtitle/Syntax/Normal")->SetColor(agi::Color(23, 89, 167));
				Flush(*owner->window);
				owner->Check();
				RequireDrag(Snapshot(*owner) == color_baseline, "Editor foreground refresh changed the drag source, bookmark, history or staged fields");
				Down(*owner, *stream);
				CaptureWindow(*owner->window, "text-drag-colour-refresh-before.bmp");
				auto const color_target = PointAt(*owner, 14);
				Move(*owner, *stream, color_target);
				auto color_request = stream->Issue(color_target);
				MarkerImage(*owner, "text-drag-colour-refresh-before.bmp", "text-drag-colour-refresh-preview.bmp", "text-drag-colour-refresh-cancelled.bmp", [&] {
					Send(*owner, WM_CANCELMODE, 0, 0);
					stream->Queue(color_request);
					Settle(*stream);
				});
				RequireDrag(Snapshot(*owner) == color_baseline && stream->accepted == 0 && stream->cancelled == 2 && stream->drained == 2, "Configured-color preview changed the source or skipped its cancellation drain");
			}
			Pass("BodyDragPreviewIsNonMutatingAndNativeGpuMarkerDisappears");
		}
		Request old{};
		for (auto const& test : std::array{
				 std::tuple{false, false, 14, "甲乙YZ丙丁\\N尾ab😀Xc", SubtitleTextSelection{.insertion_point = 14, .selection_start = 11, .selection_end = 14}, "BodyDragMoveRightPreservesSelectedActiveAndOneGlobalHistory"},
				 std::tuple{true, false, 0, "😀X甲乙YZ丙丁\\N尾abc", SubtitleTextSelection{.insertion_point = 0, .selection_start = 0, .selection_end = 3}, "BodyDragReverseMoveLeftPreservesUnicodeAndDirectedBookmark"},
				 std::tuple{false, true, 14, "甲乙😀XYZ丙丁\\N尾ab😀Xc", SubtitleTextSelection{.insertion_point = 17, .selection_start = 14, .selection_end = 17}, "BodyDragCtrlCopyRightPreservesSourceAndOneGlobalHistory"},
				 std::tuple{true, true, 0, "😀X甲乙😀XYZ丙丁\\N尾abc", SubtitleTextSelection{.insertion_point = 0, .selection_start = 0, .selection_end = 3}, "BodyDragReverseCtrlCopyLeftPreservesDirectedBookmark"}}) {
			auto const& [reverse, copy, offset, expected, inserted, name] = test;
			Reset(*owner, reverse);
			auto const original = owner->document.TextSelection();
			auto const rows = DragRows(owner->document);
			auto const metadata = DragMetadata(owner->document);
			auto const fields = Fields(*owner);
			Down(*owner, *stream, copy);
			auto const target = PointAt(*owner, offset);
			Move(*owner, *stream, target, copy);
			auto const preview = owner->editor->GetBodyTextDragState();
			auto const valid_preview = preview.phase == BodyTextDragPhase::Preview && preview.target_valid && preview.target_utf16 == offset && preview.copy == copy;
			if (!valid_preview)
				report << "INFO drag-preview phase=" << static_cast<int>(preview.phase) << " valid=" << preview.target_valid << " target=" << preview.target_utf16
					   << " expected-target=" << offset << " copy=" << preview.copy << " expected-copy=" << copy << " sdk-keys=" << stream->io.pressingKeys.Count() << '\n'
					   << std::flush;
			RequireDrag(valid_preview, "Move/copy did not enter a current valid preview");
			auto request = stream->Issue(target, copy);
			stream->Queue(request);
			Settle(*stream);
			owner->Check();
			RequireDrag(owner->document.ActiveText() == expected, "Drop did not produce the independent literal move/copy Unicode text");
			RequireDrag(DragMetadata(owner->document) == metadata && Fields(*owner) == fields && owner->document.SelectedRows() == std::vector<int>{1, 2} && owner->document.ActiveRow() == 0 && owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Idle,
						"Drop discarded staged metadata/timing or changed its selected-plus-active authority");
			RequireBookmark(owner->document, inserted);
			auto const after = DragRows(owner->document);
			RequireDrag(after.size() == rows.size() && after[3] == rows[3], "Drop changed an unrelated row");
			int index = 0;
			for (auto const& row : owner->document.ReadOnlyFile()->Events) {
				if (index < 3) RequireDrag(row.Text.get() == expected, "Drop did not update every selected-plus-active full text");
				++index;
			}
			UndoRedo(*owner, rows, after, original, inserted);
			old = request;
			Pass(name);
		}
		{
			Reset(*owner);
			Down(*owner, *stream, true);
			CaptureWindow(*owner->window, "text-drag-copy-before.bmp");
			auto const target = PointAt(*owner, 14);
			Move(*owner, *stream, target, true);
			auto request = stream->Issue(target, true);
			MarkerImage(*owner, "text-drag-copy-before.bmp", "text-drag-copy-preview.bmp", "text-drag-copy-cancelled.bmp", [&] {
				RequireDrag(ReleaseCapture() != FALSE, "Copy preview did not really lose native capture");
				stream->Queue(request);
				Settle(*stream);
			});
			Pass("BodyDragCopyMarkerHasDistinctWidthAndRealCaptureLossClearsPixels");
		}
		for (bool copy : {false, true}) {
			for (int offset : {2, 4, 5}) {
				Reset(*owner);
				Down(*owner, *stream, copy);
				auto const outside_source = PointAt(*owner, 14);
				Move(*owner, *stream, outside_source, copy);
				auto const target = PointAt(*owner, offset);
				Move(*owner, *stream, target, copy);
				auto const baseline = Snapshot(*owner);
				RequireDrag(!owner->editor->GetBodyTextDragState().target_valid, "Source interior/edge drop remained a legal marker target");
				stream->Queue(stream->Issue(target, copy));
				Settle(*stream);
				RequireDrag(Snapshot(*owner) == baseline, "Source interior/edge no-op broadcast to other selected rows or changed history");
			}
		}
		Pass("BodyDragMoveAndCopyInsideOrOnEitherSelectionEdgeAreExactNoops");
		{
			Reset(*owner, false, "aaaaaa");
			Down(*owner, *stream);
			auto const target = PointAt(*owner, 0);
			Move(*owner, *stream, target);
			auto const baseline = Snapshot(*owner);
			stream->Queue(stream->Issue(target));
			Settle(*stream);
			RequireDrag(Snapshot(*owner) == baseline, "Byte-identical move broadcast to different selected texts");
			Pass("BodyDragByteIdenticalOutputNeverBroadcastsToSelectedRows");
		}
		{
			Reset(*owner);
			auto const pressed = Down(*owner, *stream);
			auto const rows = DragRows(owner->document);
			auto const fields = Fields(*owner);
			stream->Queue(stream->Issue(pressed));
			Settle(*stream);
			RequireDrag(DragRows(owner->document) == rows && Fields(*owner) == fields && !owner->document.CanUndo(), "Below-threshold native click changed text/history/drafts");
			RequireBookmark(owner->document, {.insertion_point = 4, .selection_start = 4, .selection_end = 4});
			Pass("BodyDragBelowThresholdIsANormalCaretClickNotAnEdit");
		}
		{
			Reset(*owner);
			auto const pressed = PointAt(*owner, 4);
			auto const rows = DragRows(owner->document);
			RunIo(*owner, stream->io, vl::WString(L"!LeftDown:") + vl::itow(pressed.logical.x) + L"," + vl::itow(pressed.logical.y));
			Flush(*owner->window);
			RequireDrag(owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Idle, "Ordinary unmarked SDK selection started a custom drag");
			RunIo(*owner, stream->io, vl::WString(L"!LeftUp:") + vl::itow(pressed.logical.x) + L"," + vl::itow(pressed.logical.y));
			Flush(*owner->window);
			RequireDrag(DragRows(owner->document) == rows && !owner->document.CanUndo() && !stream->io.leftPressing, "Ordinary stock SDK click changed document history");
			RequireBookmark(owner->document, {.insertion_point = 4, .selection_start = 4, .selection_end = 4});
			Pass("BodyDragUnmarkedSdkClicksKeepTheStockSelectionContract");
		}
		for (auto const& test : std::array{
				 std::pair{"null", "BodyDragNullCaptureLossCancelsBeforeQueuedLateUp"},
				 std::pair{"transfer", "BodyDragOwnedCaptureTransferCancelsBeforeLateUp"},
				 std::pair{"mode", "BodyDragCancelModeCancelsWithoutMutation"},
				 std::pair{"escape", "BodyDragEscapeCancelsWithoutMutation"},
				 std::pair{"focus", "BodyDragActualFocusLossCancelsWithoutMutation"},
				 std::pair{"disable", "BodyDragActualDisableCancelsWithoutMutation"},
				 std::pair{"native-disable", "BodyDragActualNativeDisableCancelsWithoutMutation"},
				 std::pair{"caret", "BodyDragCaretChangeRetiresTheOldBookmark"},
				 std::pair{"selection", "BodyDragSelectedSetChangeRetiresTheOldAuthority"},
				 std::pair{"row", "BodyDragActualRowRebindRejectsLateDrop"},
				 std::pair{"document", "BodyDragActualDocumentReplacementRejectsLateDrop"}}) {
			for (bool model_only : {false, true}) {
				if (model_only && std::string_view(test.first) != "caret") continue;
				Reset(*owner);
				Down(*owner, *stream);
				auto const target = PointAt(*owner, 14);
				Move(*owner, *stream, target);
				auto request = stream->Issue(target);
				auto const before = stream->accepted;
				std::string const kind = test.first;
				if (kind == "null")
					RequireDrag(ReleaseCapture() != FALSE, "Cancellation did not really release the owned native capture");
				else if (kind == "transfer") {
					SetCapture(windows::GetWindowsForm(parent.GetNativeWindow())->GetWindowHandle());
					RequireDrag(GetCapture() != Native(*owner), "Capture did not transfer to the actual owned parent");
					ReleaseCapture();
				}
				else if (kind == "mode")
					Send(*owner, WM_CANCELMODE, 0, 0);
				else if (kind == "escape") {
					OwnedKeyIo keys(*owner->window);
					keys.Run(L"!KeyPress:Esc");
					Flush(*owner->window);
				}
				else if (kind == "focus")
					SetFocus(windows::GetWindowsForm(parent.GetNativeWindow())->GetWindowHandle());
				else if (kind == "disable") {
					owner->editor->GetTextEditor()->SetEnabled(false);
					owner->editor->GetTextEditor()->SetEnabled(true);
				}
				else if (kind == "native-disable") {
					EnableWindow(Native(*owner), FALSE);
					EnableWindow(Native(*owner), TRUE);
				}
				else if (kind == "caret") {
					if (model_only)
						owner->document.SetTextSelection({.insertion_point = 0, .selection_start = 0, .selection_end = 0});
					else
						owner->editor->GetTextEditor()->SetCaret(owner->editor->BodyCaretPosition(0), owner->editor->BodyCaretPosition(0));
				}
				else if (kind == "selection")
					RequireDrag(owner->document.ApplyVisualSelection({1}, 0), "Cancellation did not actually change the selected set");
				else if (kind == "row") {
					RequireDrag(owner->document.MoveActiveLine(true), "Cancellation did not actually rebind the row");
					owner->editor->RefreshRows(true);
				}
				else {
					owner->document.Load("text-drag.ass");
					owner->editor->RefreshRows(true);
				}
				owner->Check();
				RequireDrag(owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Idle, "Cancellation was deferred until an already queued late Up");
				auto const baseline = Snapshot(*owner);
				stream->Queue(request);
				Settle(*stream);
				RequireDrag(stream->accepted == before && Snapshot(*owner) == baseline && !stream->io.leftPressing && stream->io.pressingKeys.Count() == 0, "Cancelled late release committed, changed its new source, or skipped SDK drain");
			}
			Pass(test.second);
		}
		for (bool rebind : {false, true}) {
			Reset(*owner);
			Down(*owner, *stream);
			auto const target = PointAt(*owner, 14);
			Move(*owner, *stream, target);
			auto const accepted = stream->accepted;
			auto request = stream->Issue(target);
			std::optional<decltype(Snapshot(*owner))> after_cancellation;
			stream->Queue(request, [&] {
				RequireDrag(owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Pending, "Controlled native Up did not wait for the real ACK boundary");
				if (rebind) {
					RequireDrag(owner->document.MoveActiveLine(true), "Post-native rebind did not change the source");
					owner->editor->RefreshRows(true);
				}
				else {
					OwnedKeyIo keys(*owner->window);
					keys.Run(L"!KeyPress:Esc");
					Flush(*owner->window);
				}
				after_cancellation = Snapshot(*owner);
			});
			Settle(*stream);
			RequireDrag(after_cancellation && Snapshot(*owner) == *after_cancellation && stream->accepted == accepted, "ACK committed a source cancelled after its provisional native Up");
			Pass(rebind ? "BodyDragPostNativeRebindIsRevalidatedBeforeAck" : "BodyDragPostNativeEscapeIsRevalidatedBeforeAck");
		}
		{
			Reset(*owner);
			Down(*owner, *stream);
			auto const target = PointAt(*owner, 14);
			Move(*owner, *stream, target);
			auto request = stream->Issue(target);
			auto const baseline = Snapshot(*owner);
			stream->Queue(old);
			Settle(*stream);
			RequireDrag(stream->io.leftPressing && owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Preview && Snapshot(*owner) == baseline, "Replayed request drained or changed a newer held gesture");
			auto const accepted = stream->accepted;
			stream->Queue(request);
			stream->Queue(request);
			Settle(*stream);
			RequireDrag(stream->accepted == accepted + 1 && !stream->io.leftPressing && owner->document.ActiveText() == "甲乙YZ丙丁\\N尾ab😀Xc", "Duplicate release committed or drained more than once");
			Pass("BodyDragStaleAndDuplicateTicketsCannotDrainANewerGesture");
		}
		for (bool copy : {false, true}) {
			Reset(*owner, copy);
			auto const rows = DragRows(owner->document);
			auto const before = owner->document.TextSelection();
			auto const pressed = PointAt(*owner, 4), target = PointAt(*owner, 14);
			Send(*owner, WM_LBUTTONDOWN, MK_LBUTTON | (copy ? MK_CONTROL : 0), pressed.device);
			RequireDrag(owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Armed, "Real native selected-text Down did not enter the product adapter");
			Send(*owner, WM_MOUSEMOVE, MK_LBUTTON | (copy ? MK_CONTROL : 0), target.device);
			RequireDrag(owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Preview, "Real native movement did not exceed the system drag threshold");
			Send(*owner, WM_LBUTTONUP, copy ? MK_CONTROL : 0, target.device);
			RequireDrag(owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Pending && DragRows(owner->document) == rows, "Native drag mutated its document inside the routed release frame");
			Flush(*owner->window);
			owner->Check();
			RequireDrag(owner->document.ActiveText() == (copy ? "甲乙😀XYZ丙丁\\N尾ab😀Xc" : "甲乙YZ丙丁\\N尾ab😀Xc"), "Deferred native drop did not commit its actual move/copy text");
			auto const after = DragRows(owner->document);
			UndoRedo(*owner, rows, after, before, copy ? SubtitleTextSelection{.insertion_point = 14, .selection_start = 14, .selection_end = 17} : SubtitleTextSelection{.insertion_point = 14, .selection_start = 11, .selection_end = 14});
			Pass(copy ? "BodyDragRealNativeCtrlCopyPreservesReverseSelectionAfterDispatch" : "BodyDragRealNativeMoveCommitsOnlyAfterItsDispatchFrame");
		}
		{
			std::string long_text = Source;
			for (int i = 0; i < 48; ++i) long_text += " soft wrap 中文 😀 abcdefghijklmnopqrstuvwxyz";
			Reset(*owner, false, long_text);
			Down(*owner, *stream);
			auto target = PointAt(*owner, 14);
			Move(*owner, *stream, target);
			auto const baseline = Snapshot(*owner);
			auto *body = owner->editor->GetTextEditor();
			auto const old_target = owner->editor->GetBodyTextDragState().target_utf16;
			auto check_layout_marker = [&](char const *image) {
				auto const current = owner->editor->GetBodyTextDragState();
				RequireDrag(current.target_valid && current.marker_bounds.Height() > 0, "Final layout frame has no live marker allocation");
				auto const first = owner->window->GetNativeWindow()->Convert(current.marker_bounds.LeftTop());
				auto const last = owner->window->GetNativeWindow()->Convert(current.marker_bounds.RightBottom());
				auto const x = static_cast<int>((first.x.value + last.x.value) / 2), top = static_cast<int>(first.y.value + 2), bottom = static_cast<int>(last.y.value - 2);
				auto const pixels = RenderedMarkerPixels(image, x, top, bottom, OPT_GET("Colour/Subtitle/Syntax/Normal")->GetColor());
				RequireDrag(bottom - top >= 5 && pixels >= bottom - top - 1, "Final native layout frame did not draw its recomputed drop marker");
				std::ofstream roi("text-drag-layout-marker-roi.tsv", std::ios::app);
				roi << image << '\t' << x << '\t' << top << '\t' << bottom << '\t' << pixels << '\n';
				RequireDrag(static_cast<bool>(roi), "Could not retain the final layout marker pixel evidence");
			};
			body->EnsureTextPositionVisible(owner->editor->BodyCaretPosition(900), false);
			owner->window->ForceCalculateSizeImmediately();
			// QueueLayout finishes after a real frame, so the transition image
			// cannot stand in for the subsequent marker presentation.
			CaptureWindow(*owner->window, "text-drag-wrapped-scrolled-transition.bmp");
			Flush(*owner->window);
			CaptureWindow(*owner->window, "text-drag-wrapped-scrolled-preview.bmp");
			Flush(*owner->window);
			check_layout_marker("text-drag-wrapped-scrolled-preview.bmp");
			auto const origin = owner->editor->BodyDocumentComposition()->GetGlobalBounds();
			auto const actual = owner->editor->BodyBookmarkOffset(body->CalculateCaretFromPoint(Point(target.logical.x - origin.x1, target.logical.y - origin.y1)));
			auto const state = owner->editor->GetBodyTextDragState();
			RequireDrag(state.phase == BodyTextDragPhase::Preview && state.target_valid && state.target_utf16 == actual && state.target_utf16 != old_target && Snapshot(*owner) == baseline,
						"Wrapped/scrolled preview reused a cached target or mutated its source");
			owner->window->SetClientSize(Size(1030, 700));
			owner->window->ForceCalculateSizeImmediately();
			CaptureWindow(*owner->window, "text-drag-resized-transition.bmp");
			Flush(*owner->window);
			CaptureWindow(*owner->window, "text-drag-resized-preview.bmp");
			Flush(*owner->window);
			check_layout_marker("text-drag-resized-preview.bmp");
			RequireDrag(owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Preview && Snapshot(*owner) == baseline, "Live layout change cancelled or edited a current wrapped preview");
			auto const outside = owner->editor->GetGrid()->GetBoundsComposition()->GetGlobalBounds().LeftTop();
			auto const device = owner->window->GetNativeWindow()->Convert(outside);
			target = {.logical = outside, .device = MAKELPARAM(static_cast<WORD>(device.x.value), static_cast<WORD>(device.y.value))};
			Move(*owner, *stream, target);
			RequireDrag(!owner->editor->GetBodyTextDragState().target_valid && owner->editor->GetBodyTextDragState().marker_bounds.Width() == 0, "Leaving the actual clipped body did not hide the drop point");
			stream->Queue(stream->Issue(target));
			Settle(*stream);
			RequireDrag(Snapshot(*owner) == baseline, "Drop outside the actual body changed a wrapped source");
			Pass("BodyDragWrapScrollAndResizeRecomputeLiveCaretAndOutsideDropIsNoop");
		}
		{
			Reset(*owner);
			Down(*owner, *stream);
			auto const target = PointAt(*owner, 14);
			Move(*owner, *stream, target);
			auto request = stream->Issue(target);
			auto const accepted = stream->accepted, cancelled = stream->cancelled;
			auto hwnd = Native(*owner);
			std::weak_ptr<Owner> weak = owner;
			stream->Queue(request, [&] {
				Send(*owner, WM_CLOSE, 0, 0);
				RequireDrag(!owner->window->GetOpening() && owner->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Idle, "Real owned close did not synchronously cancel the provisional drop");
				owner.reset();
				RequireDrag(weak.use_count() == 1 && IsWindow(hwnd), "Official drain did not retain the sole complete application owner lease");
			});
			Settle(*stream);
			RequireDrag(weak.expired() && !IsWindow(hwnd) && stream->accepted == accepted && stream->cancelled == cancelled + 1 && !stream->io.leftPressing,
						"Close lease did not cancel, drain, ACK and truly destroy the complete application owner in order");
			Pass("BodyDragRealCloseLeasesControllerModelAndWindowThroughDrain");
		}
		{
			owner = MakeOwner();
			stream = MakeStream(owner);
			Down(*owner, *stream);
			auto const target = PointAt(*owner, 14);
			Move(*owner, *stream, target);
			auto dead_request = stream->Issue(target);
			stream->Queue(dead_request);
			auto old_hwnd = Native(*owner);
			owner.reset();
			RequireDrag(!IsWindow(old_hwnd), "Queued drag owner did not actually destroy before release dispatch");
			auto foreign = MakeOwner();
			auto foreign_stream = MakeStream(foreign);
			Down(*foreign, *foreign_stream);
			auto const foreign_target = PointAt(*foreign, 14);
			Move(*foreign, *foreign_stream, foreign_target);
			auto live_request = foreign_stream->Issue(foreign_target);
			auto fresh = MakeOwner();
			auto current = MakeStream(fresh);
			Down(*fresh, *current);
			auto const fresh_target = PointAt(*fresh, 14);
			Move(*fresh, *current, fresh_target);
			auto request = current->Issue(fresh_target);
			RequireDrag(!live_request.native.lifetime.expired() && dead_request.native.lifetime.expired(), "Foreign ticket cases do not distinguish live and expired native lifetimes");
			current->Queue(live_request);
			current->Queue(dead_request);
			Settle(*current);
			Settle(*stream);
			RequireDrag(current->replayed == 2 && current->retired == 0 && current->io.leftPressing && fresh->editor->GetBodyTextDragState().phase == BodyTextDragPhase::Preview &&
							stream->retired == 1 && stream->drained == 0 && stream->io.leftPressing,
						"Foreign live/expired tickets touched the new stream or faked drain of a dead native owner");
			current->Queue(request);
			Settle(*current);
			RequireDrag(current->accepted == 1 && fresh->document.ActiveText() == "甲乙YZ丙丁\\N尾ab😀Xc", "Fresh drag owner could not complete independently of retired requests");
			foreign_stream->Queue(live_request);
			Settle(*foreign_stream);
			RequireDrag(foreign_stream->cancelled == 1 && !foreign_stream->io.leftPressing, "Cancelled foreign live stream did not drain independently");
			owner = std::move(fresh);
			stream = std::move(current);
			Pass("BodyDragDestroyedQueuedOwnerAndForeignTicketsCannotTouchFreshStream");
		}
		{
			Reset(*owner);
			Down(*owner, *stream);
			auto const target = PointAt(*owner, 14);
			Move(*owner, *stream, target);
			auto request = stream->Issue(target);
			stream->Queue(request);
			auto const drained = stream->drained, retired = stream->retired;
			auto const rows = DragRows(owner->document);
			auto *body = owner->editor->GetTextEditor();
			auto const text = body->GetText();
			auto const begin = body->GetCaretBegin(), end = body->GetCaretEnd();
			owner->editor.reset();
			RequireDrag(request.native.lifetime.expired() && GetCapture() == nullptr, "Actual controller retirement retained input capture or its native lifetime");
			Send(*owner, WM_LBUTTONUP, 0, target.device);
			Settle(*stream);
			RequireDrag(stream->retired == retired + 1 && stream->drained == drained && stream->io.leftPressing && DragRows(owner->document) == rows && body->GetText() == text && body->GetCaretBegin() == begin && body->GetCaretEnd() == end,
						"Late input after actual controller destruction changed a surviving document or scheduled dead SDK work");
			Pass("BodyDragActualControllerRetirementRejectsLateInputWithoutDanglingBorrows");
		}
		owner.reset();
		Flush(parent);
		std::ofstream result("text-drag-assessment.json");
		result << "{\"same_control_move_copy\":true,\"one_global_history_transaction\":true,\"actual_gpu_marker\":true,\"sdk_modified\":false,\"stock_global_io_equivalence\":false,\"business_seconds\":45}\n";
		RequireDrag(static_cast<bool>(result), "Could not retain the full same-control drag assessment");
	}
};

void RunBodyTextDragGate(GuiWindow& parent, std::ofstream& report) {
	RequireIsolatedKeyDesktop();
	BodyTextDragProbe(parent, report).Run();
}
}
