#include "editor_text_drag.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "localization.h"
#include "options.h"
#include "subtitle_grid.h"
#include "text_offsets.h"

#include <libaegisub/scope_exit.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <GacUI.Windows.h>
#include <commctrl.h>
#undef GetMessage

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

namespace {
std::string ToUtf8(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
}
class EditorWindow::TextDrag::Impl {
	EditorWindow& owner;
	GuiGraphicsComposition *composition;
	HWND handle = nullptr;
	DWORD process = 0;
	DWORD thread = 0;
	std::shared_ptr<int> lifetime = std::make_shared<int>(0);
	std::vector<std::function<void()>> disconnect;
	std::vector<agi::signal::Connection> connections;
	GuiBoundsComposition *layer = nullptr;
	GuiBoundsComposition *marker = nullptr;
	BodyTextDragState state;
	std::uint64_t serial = 0;
	int down_depth = 0;
	int up_depth = 0;
	bool owned_down = false;
	bool controlled = false;
	bool ignore_late = false;
	bool layout_queued = false;
	NativePoint pressed;
	NativePoint pointer;
	int pressed_offset = 0;
	AssFile const *file = nullptr;
	presentation::Revision revision = 0;
	int line_id = 0;
	std::vector<int> rows;
	std::string text;
	SubtitleTextSelection before;

	void RequireOwned() const {
		DWORD pid = 0, owner_pid = 0;
		auto const native_owner = GetWindow(handle, GW_OWNER);
		if (!IsWindow(handle) || GetWindowThreadProcessId(handle, &pid) != thread || thread != GetCurrentThreadId() ||
			pid != process || pid != GetCurrentProcessId() || (native_owner && (GetWindowThreadProcessId(native_owner, &owner_pid) != thread || owner_pid != process)))
			throw std::logic_error("Text drag escaped its native window lifetime or UI thread");
	}
	[[nodiscard]] bool CurrentSource() const {
		if (!lifetime || !handle || !owner.window.GetOpening() || !owner.CanUseBodySemantics() ||
			owner.editor->GetEditMode() != GuiDocumentEditMode::Editable || !owner.editor->GetFocused() ||
			!owner.editor->GetBoundsComposition()->GetEventuallyVisible() || owner.document.ReadOnlyFile() != file ||
			owner.document.Revision() != revision || owner.document.ActiveLine()->Id != line_id ||
			owner.document.SelectedRows() != rows || owner.document.ActiveText() != text ||
			SubtitleDocument::NormalizeBodyText(ToUtf8(owner.editor->GetText())) != text) return false;
		auto const selection = owner.CaptureTextSelection();
		auto const bookmark = owner.document.TextSelection();
		return selection.insertion_point == before.insertion_point && selection.selection_start == before.selection_start && selection.selection_end == before.selection_end &&
			   bookmark.insertion_point == before.insertion_point && bookmark.selection_start == before.selection_start && bookmark.selection_end == before.selection_end;
	}
	void HideMarker() {
		if (marker) marker->SetVisible(false);
		state.marker_bounds = {};
	}
	void Cancel() {
		// An idle adapter does not own the capture of ordinary stock gestures.
		auto const captured = state.phase == BodyTextDragPhase::Armed || state.phase == BodyTextDragPhase::Preview;
		state = {};
		state.interaction = ++serial;
		controlled = false;
		owned_down = false;
		ignore_late = true;
		HideMarker();
		if (captured && handle && GetCapture() == handle && !ReleaseCapture())
			throw std::runtime_error(_("Could not release the subtitle text capture"));
	}
	void RetireBorrows() {
		// ReleaseCapture can fail during native destruction; queued work and UI
		// borrows must still retire before that error reaches the host.
		auto retire = agi::make_scope_exit([&] {
			lifetime.reset();
			connections.clear();
			auto detach = std::move(disconnect);
			for (auto const& action : detach) action();
			if (auto *previous = std::exchange(layer, nullptr)) SafeDeleteComposition(previous);
			marker = nullptr;
		});
		Cancel();
	}
	template <class Action>
	void Guard(Action action) {
		owner.RunAction([&] {
			try {
				action();
			}
			catch (...) {
				Cancel();
				throw;
			}
		});
	}
	template <class Event, class Action>
	void Listen(Event& event, Action action) {
		auto handler = event.AttachLambda([this, action](auto *sender, auto& args) { Guard([&] { action(sender, args); }); });
		disconnect.emplace_back([receiver = &event, handler] { receiver->Detach(handler); });
	}
	[[nodiscard]] NativePoint MousePoint(GuiMouseEventArgs const& args) const {
		auto const bounds = composition->GetGlobalBounds();
		return owner.window.GetNativeWindow()->Convert(Point(args.x + bounds.x1, args.y + bounds.y1));
	}
	void UpdatePoint() {
		if (state.phase != BodyTextDragPhase::Preview) return;
		state.target_valid = false;
		HideMarker();
		if (layout_queued || !CurrentSource()) return;
		RequireOwned();
		auto const logical = owner.window.GetNativeWindow()->Convert(pointer);
		auto clip = owner.editor->GetBoundsComposition()->GetGlobalBounds();
		for (auto *ancestor = composition; ancestor; ancestor = ancestor->GetParent()) {
			if (!ancestor->GetVisible()) return;
			auto const bounds = ancestor->GetGlobalBounds();
			clip = Rect(std::max(clip.x1, bounds.x1), std::max(clip.y1, bounds.y1), std::min(clip.x2, bounds.x2), std::min(clip.y2, bounds.y2));
		}
		if (!clip.Contains(logical)) return;
		auto const document_bounds = composition->GetGlobalBounds();
		auto const caret = owner.editor->CalculateCaretFromPoint(Point(logical.x - document_bounds.x1, logical.y - document_bounds.y1));
		state.target_utf16 = owner.BodyBookmarkOffset(caret);
		if (state.target_utf16 >= before.selection_start && state.target_utf16 <= before.selection_end) return;
		auto const caret_bounds = owner.editor->GetCaretBounds(owner.BodyCaretPosition(state.target_utf16), false);
		Rect area(std::max(clip.x1, document_bounds.x1 + caret_bounds.x1), std::max(clip.y1, document_bounds.y1 + caret_bounds.y1),
				  std::min(clip.x2, document_bounds.x1 + caret_bounds.x1 + (state.copy ? 4 : 2)), std::min(clip.y2, document_bounds.y1 + caret_bounds.y2));
		if (area.Width() <= 0 || area.Height() <= 0) return;
		if (!layer) {
			std::unique_ptr<GuiBoundsComposition, decltype(&SafeDeleteComposition)> overlay(new GuiBoundsComposition, SafeDeleteComposition);
			overlay->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
			overlay->SetAlignmentToParent(Margin(0, 0, 0, 0));
			overlay->SetTransparentToMouse(true);
			auto *parent = owner.editor->GetBoundsComposition();
			if (!parent->AddChild(overlay.get())) throw std::logic_error("Could not attach the text drop marker layer");
			auto detach = agi::make_scope_exit([&] { if (overlay) parent->RemoveChild(overlay.get()); });
			auto line = std::make_unique<GuiBoundsComposition>();
			line->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
			line->SetTransparentToMouse(true);
			auto fill = vl::Ptr<elements::GuiSolidBackgroundElement>(elements::GuiSolidBackgroundElement::Create());
			line->SetOwnedElement(fill);
			if (!overlay->AddChild(line.get())) throw std::logic_error("Could not attach the text drop marker");
			marker = line.release();
			layer = overlay.release();
		}
		// The layer survives gestures, but the editor palette can change between them.
		auto *fill = dynamic_cast<elements::GuiSolidBackgroundElement *>(marker->GetOwnedElement().Obj());
		if (!fill) throw std::logic_error("Text drop marker lost its solid fill");
		auto const color = config::opt ? OPT_GET("Colour/Subtitle/Syntax/Normal")->GetColor() : agi::Color(0, 0, 0);
		fill->SetColor(Color(color.r, color.g, color.b));
		owner.window.GetBoundsComposition()->ForceCalculateSizeImmediately();
		auto const origin = layer->GetGlobalBounds().LeftTop();
		marker->SetExpectedBounds(Rect(area.x1 - origin.x, area.y1 - origin.y, area.x2 - origin.x, area.y2 - origin.y));
		marker->SetVisible(true);
		owner.window.GetBoundsComposition()->ForceCalculateSizeImmediately();
		if (marker->GetGlobalBounds() != area) throw std::logic_error("Text drop marker differs from live caret allocation");
		state.marker_bounds = area;
		state.target_valid = true;
		owner.window.GetGraphicsHost()->RequestRender();
	}
	void QueueLayout() {
		if (state.phase != BodyTextDragPhase::Preview) return;
		state.target_valid = false;
		HideMarker();
		if (std::exchange(layout_queued, true)) return;
		std::weak_ptr<int> weak = lifetime;
		owner.window.GetGraphicsHost()->InvokeAfterRendering([this, weak] {
			if (weak.expired()) return;
			GetCurrentController()->AsyncService()->InvokeInMainThread(nullptr, [this, weak] {
				if (weak.expired()) return;
				layout_queued = false;
				Guard([&] { if (state.phase == BodyTextDragPhase::Preview) { if (CurrentSource()) UpdatePoint(); else Cancel(); } });
			});
		});
		owner.window.GetGraphicsHost()->RequestRender();
	}
	void Commit() {
		if (!CurrentSource()) {
			Cancel();
			return;
		}
		auto const pending = state;
		auto const source = text;
		auto const selection = before;
		auto const click = pressed_offset;
		Cancel();
		if (!pending.dragged) {
			owner.RestoreTextSelection({.insertion_point = click, .selection_start = click, .selection_end = click});
			return;
		}
		if (!pending.target_valid) return;
		auto const edit = subtitle_edit_ops::BuildTextDragPreview(source, ByteOffsetOf(source, selection.selection_start),
																  ByteOffsetOf(source, selection.selection_end), ByteOffsetOf(source, pending.target_utf16), pending.copy);
		if (!edit.changed || edit.text == source) return;
		SubtitleTextSelection after{.insertion_point = TextOffsetOf(edit.text, selection.insertion_point == selection.selection_start ? edit.selection_start : edit.selection_end),
									.selection_start = TextOffsetOf(edit.text, edit.selection_start),
									.selection_end = TextOffsetOf(edit.text, edit.selection_end)};
		auto const previous = owner.native_edit_in_progress;
		owner.native_edit_in_progress = true;
		auto restore = agi::make_scope_exit([&] { owner.native_edit_in_progress = previous; });
		owner.document.EndTextEdit();
		auto end_edit = agi::make_scope_exit([&] { owner.document.EndTextEdit(); });
		owner.document.UpdateText(edit.text, selection, after);
		owner.ReloadBodyText();
		{
			owner.refreshing_rows = true;
			auto reset = agi::make_scope_exit([&] { owner.refreshing_rows = false; });
			owner.grid->RefreshRows(false);
		}
		owner.editor->EnsureCaretVisible();
		owner.SetActivity({});
		owner.RefreshState(false);
	}
	void Down(GuiMouseEventArgs& args) {
		auto const owned = down_depth > 0 || std::exchange(owned_down, false);
		Cancel();
		if (args.button != NativeMouseButton::Left) return;
		ignore_late = false;
		if (!owned || args.handled || args.shift || args.alt || args.osSuper || !owner.CanUseBodySemantics() ||
			owner.editor->GetEditMode() != GuiDocumentEditMode::Editable || !owner.editor->GetFocused() ||
			SubtitleDocument::NormalizeBodyText(ToUtf8(owner.editor->GetText())) != owner.document.ActiveText()) return;
		auto const selection = owner.CaptureTextSelection();
		auto const caret = owner.editor->CalculateCaretFromPoint(Point(args.x, args.y));
		auto const offset = owner.BodyBookmarkOffset(caret);
		if (selection.selection_start == selection.selection_end || offset < selection.selection_start || offset >= selection.selection_end) return;
		RequireOwned();
		if (GetCapture() != handle) throw std::logic_error("Selected text down has no native capture");
		owner.HideBodyCalltip();
		owner.HideBodySpellingMenu();
		owner.body_double_click_selection.reset();
		before = selection;
		file = owner.document.ReadOnlyFile();
		revision = owner.document.Revision();
		line_id = owner.document.ActiveLine()->Id;
		rows = owner.document.SelectedRows();
		text = owner.document.ActiveText();
		pressed_offset = offset;
		pressed = pointer = MousePoint(args);
		state.phase = BodyTextDragPhase::Armed;
		state.copy = args.ctrl;
		state.interaction = ++serial;
		args.handled = true;
		ignore_late = true;
	}
	void Move(GuiMouseEventArgs& args) {
		if (state.phase != BodyTextDragPhase::Idle || (ignore_late && args.left)) args.handled = true;
		if (state.phase != BodyTextDragPhase::Armed && state.phase != BodyTextDragPhase::Preview) return;
		if (!args.left || !CurrentSource() || GetCapture() != handle || args.alt || args.osSuper || args.shift) {
			Cancel();
			return;
		}
		pointer = MousePoint(args);
		state.copy = args.ctrl;
		if (state.phase == BodyTextDragPhase::Armed) {
			auto const dpi = GetDpiForWindow(handle);
			auto const x = GetSystemMetricsForDpi(SM_CXDRAG, dpi), y = GetSystemMetricsForDpi(SM_CYDRAG, dpi);
			if (x <= 0 || y <= 0) throw std::logic_error("Native text drag threshold is unavailable");
			if (std::abs(pointer.x.value - pressed.x.value) < x && std::abs(pointer.y.value - pressed.y.value) < y) return;
			state.phase = BodyTextDragPhase::Preview;
			state.dragged = true;
		}
		UpdatePoint();
	}
	void Up(GuiMouseEventArgs& args) {
		if (args.button != NativeMouseButton::Left) return;
		if (ignore_late || state.phase != BodyTextDragPhase::Idle) args.handled = true;
		if (state.phase != BodyTextDragPhase::Armed && state.phase != BodyTextDragPhase::Preview) return;
		if (!up_depth || !CurrentSource() || args.alt || args.shift || args.osSuper) {
			Cancel();
			return;
		}
		state.copy = args.ctrl;
		pointer = MousePoint(args);
		if (state.phase == BodyTextDragPhase::Preview) UpdatePoint();
		state.phase = BodyTextDragPhase::Pending;
		HideMarker();
		if (!controlled) {
			std::weak_ptr<int> weak = lifetime;
			auto const expected = serial;
			// Reloading a viewer from inside its routed MouseUp invalidates the
			// stock dispatch frame; commit only after that native frame retires.
			GetCurrentController()->AsyncService()->InvokeInMainThread(nullptr, [this, weak, expected] {
				if (weak.expired() || serial != expected || state.phase != BodyTextDragPhase::Pending) return;
				Guard([&] { Commit(); });
			});
		}
	}
	static LRESULT CALLBACK NativeProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) noexcept {
		auto *self = reinterpret_cast<Impl *>(data);
		std::weak_ptr<int> weak = self->lifetime;
		try {
			if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
				self->Cancel();
				++self->down_depth;
			}
			if (message == WM_LBUTTONUP) ++self->up_depth;
			if ((message == WM_CAPTURECHANGED && self->state.phase != BodyTextDragPhase::Idle && (!self->up_depth || lparam != 0)) ||
				message == WM_CANCELMODE || message == WM_KILLFOCUS || message == WM_CLOSE || (message == WM_ENABLE && !wparam)) self->Cancel();
			if (message == WM_DESTROY) self->RetireBorrows();
			if (message == WM_NCDESTROY) {
				if (!RemoveWindowSubclass(hwnd, NativeProc, id)) std::terminate();
				self->handle = nullptr;
			}
		}
		catch (...) {
			auto failure = std::current_exception();
			self->owner.RunAction([&] { std::rethrow_exception(failure); });
		}
		auto const result = DefSubclassProc(hwnd, message, wparam, lparam);
		DWORD_PTR current = 0;
		if (!weak.expired() && GetWindowSubclass(hwnd, NativeProc, id, &current) && current == data) {
			if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) --self->down_depth;
			if (message == WM_LBUTTONUP) --self->up_depth;
		}
		return result;
	}

	public:
	explicit Impl(EditorWindow& editor) : owner(editor), composition(editor.BodyDocumentComposition()) {
		auto *form = windows::GetWindowsForm(owner.window.GetNativeWindow());
		handle = form ? form->GetWindowHandle() : nullptr;
		thread = GetWindowThreadProcessId(handle, &process);
		RequireOwned();
		if (!SetWindowSubclass(handle, NativeProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this)))
			throw std::runtime_error(_("Could not install subtitle text drag handling"));
		try {
			auto *events = composition->GetEventReceiver();
			Listen(events->mouseDown, [this](auto *, GuiMouseEventArgs& args) { Down(args); });
			Listen(events->mouseMove, [this](auto *, GuiMouseEventArgs& args) { Move(args); });
			Listen(events->mouseUp, [this](auto *, GuiMouseEventArgs& args) { Up(args); });
			Listen(events->mouseDoubleClick, [this](auto *, auto&) { Cancel(); });
			Listen(owner.window.GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
				if (state.phase == BodyTextDragPhase::Idle) return;
				if (args.code == VKEY::KEY_CONTROL || args.code == VKEY::KEY_LCONTROL || args.code == VKEY::KEY_RCONTROL) {
					if (state.phase != BodyTextDragPhase::Pending) {
						state.copy = args.ctrl;
						UpdatePoint();
					}
					return;
				}
				if (args.code == VKEY::KEY_ESCAPE) args.handled = true;
				Cancel();
			});
			Listen(owner.editor->GetFocusableComposition()->GetEventReceiver()->lostFocus, [this](auto *, auto&) { Cancel(); });
			Listen(owner.editor->VisuallyEnabledChanged, [this](auto *, auto&) { if (!owner.editor->GetVisuallyEnabled()) Cancel(); });
			Listen(owner.editor->VisibleChanged, [this](auto *, auto&) { if (!owner.editor->GetBoundsComposition()->GetEventuallyVisible()) Cancel(); });
			Listen(owner.editor->SelectionChanged, [this](auto *, auto&) { if (state.phase != BodyTextDragPhase::Idle && !CurrentSource()) Cancel(); });
			Listen(owner.editor->TextChanged, [this](auto *, auto&) { Cancel(); });
			Listen(owner.window.WindowClosing, [this](auto *, auto&) { Cancel(); });
			Listen(owner.window.WindowClosed, [this](auto *, auto&) { Cancel(); });
			for (auto *ancestor = composition; ancestor; ancestor = ancestor->GetParent())
				Listen(ancestor->CachedBoundsChanged, [this](auto *, auto&) { QueueLayout(); });
			Listen(owner.editor->GetHorizontalScroll()->PositionChanged, [this](auto *, auto&) { QueueLayout(); });
			Listen(owner.editor->GetVerticalScroll()->PositionChanged, [this](auto *, auto&) { QueueLayout(); });
			Listen(owner.editor->GetBoundsComposition()->GetEventReceiver()->renderTargetChanged, [this](auto *, auto&) { QueueLayout(); });
			connections.emplace_back(owner.document.AddContentChangedListener([this] { Cancel(); }));
			connections.emplace_back(owner.document.AddActiveLineChangedListener([this] { Cancel(); }));
			connections.emplace_back(owner.document.AddSelectedSetChangedListener([this] { Cancel(); }));
			connections.emplace_back(owner.document.AddTextSelectionChangedListener([this] { if (state.phase != BodyTextDragPhase::Idle && !CurrentSource()) Cancel(); }));
			connections.emplace_back(owner.document.AddFileSavedListener([this] { Cancel(); }));
		}
		catch (...) {
			RetireBorrows();
			RemoveWindowSubclass(handle, NativeProc, reinterpret_cast<UINT_PTR>(this));
			throw;
		}
	}
	~Impl() {
		try {
			RetireBorrows();
			if (handle && !RemoveWindowSubclass(handle, NativeProc, reinterpret_cast<UINT_PTR>(this))) std::terminate();
		}
		catch (...) {
			std::terminate();
		}
	}
	Impl(Impl const&) = delete;
	Impl& operator=(Impl const&) = delete;
	[[nodiscard]] BodyTextDragState State() const { return state; }
	void OwnNextDown(bool enabled) {
		if (enabled) {
			RequireOwned();
			if (!lifetime || state.phase != BodyTextDragPhase::Idle) throw std::logic_error("Owned text input started before the previous release completed");
		}
		owned_down = enabled;
	}
	BodyTextDragTicket Prepare() {
		RequireOwned();
		if (!lifetime || (state.phase != BodyTextDragPhase::Armed && state.phase != BodyTextDragPhase::Preview) || !CurrentSource() || GetCapture() != handle)
			throw std::logic_error("Controlled text release has no current captured source");
		controlled = true;
		return {.lifetime = lifetime, .interaction = serial};
	}
	bool Acknowledge(BodyTextDragTicket const& ticket) {
		if (!lifetime || ticket.lifetime.lock() != lifetime || ticket.interaction != serial || !controlled || state.phase != BodyTextDragPhase::Pending) return false;
		RequireOwned();
		if (!CurrentSource()) {
			Cancel();
			return false;
		}
		Commit();
		return true;
	}
};

EditorWindow::TextDrag::TextDrag(EditorWindow& editor) : impl(std::make_unique<Impl>(editor)) {}
EditorWindow::TextDrag::~TextDrag() = default;
BodyTextDragState EditorWindow::TextDrag::State() const { return impl->State(); }
void EditorWindow::TextDrag::OwnNextDown(bool enabled) { impl->OwnNextDown(enabled); }
EditorWindow::BodyTextDragTicket EditorWindow::TextDrag::Prepare() { return impl->Prepare(); }
bool EditorWindow::TextDrag::Acknowledge(BodyTextDragTicket const& ticket) { return impl->Acknowledge(ticket); }

BodyTextDragState EditorWindow::GetBodyTextDragState() const { return body_drag ? body_drag->State() : BodyTextDragState{}; }
void EditorWindow::SetOwnedBodyTextInput(bool enabled) { body_drag->OwnNextDown(enabled); }
EditorWindow::BodyTextDragTicket EditorWindow::PrepareBodyTextRelease() { return body_drag->Prepare(); }
bool EditorWindow::AcknowledgeBodyTextRelease(BodyTextDragTicket const& ticket) { return body_drag->Acknowledge(ticket); }

}
