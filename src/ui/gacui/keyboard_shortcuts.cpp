#include "keyboard_shortcuts.h"

#include "hotkey_config.h"
#include "libresrc/default_config.h"

#include <libaegisub/cajun/reader.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/hotkey.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#undef GetMessage

#include <sstream>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

bool IsOemKey(VKEY code) {
	switch (code) {
		case VKEY::KEY_OEM_PLUS:
		case VKEY::KEY_OEM_COMMA:
		case VKEY::KEY_OEM_MINUS:
		case VKEY::KEY_OEM_PERIOD:
		case VKEY::KEY_OEM_1:
		case VKEY::KEY_OEM_2:
		case VKEY::KEY_OEM_3:
		case VKEY::KEY_OEM_4:
		case VKEY::KEY_OEM_5:
		case VKEY::KEY_OEM_6:
		case VKEY::KEY_OEM_7:
		case VKEY::KEY_OEM_8:
		case VKEY::KEY_OEM_102: return true;
		default: return false;
	}
}

bool IsPrintableKey(VKEY code) {
	return (code >= VKEY::KEY_A && code <= VKEY::KEY_Z) ||
		   (code >= VKEY::KEY_0 && code <= VKEY::KEY_9) ||
		   (code >= VKEY::KEY_NUMPAD0 && code <= VKEY::KEY_DIVIDE) ||
		   code == VKEY::KEY_SPACE || code == VKEY::KEY_OEM_NEC_EQUAL || IsOemKey(code);
}

bool IsTextNavigation(VKEY code) {
	switch (code) {
		case VKEY::KEY_BACK:
		case VKEY::KEY_TAB:
		case VKEY::KEY_INSERT:
		case VKEY::KEY_DELETE:
		case VKEY::KEY_LEFT:
		case VKEY::KEY_RIGHT:
		case VKEY::KEY_UP:
		case VKEY::KEY_DOWN:
		case VKEY::KEY_HOME:
		case VKEY::KEY_END:
		case VKEY::KEY_PRIOR:
		case VKEY::KEY_NEXT: return true;
		default: return false;
	}
}

std::string KeyName(VKEY code) {
	if ((code >= VKEY::KEY_A && code <= VKEY::KEY_Z) ||
		(code >= VKEY::KEY_0 && code <= VKEY::KEY_9))
		return std::string(1, static_cast<char>(code));
	if (code >= VKEY::KEY_F1 && code <= VKEY::KEY_F24)
		return "F" + std::to_string(static_cast<int>(code) - static_cast<int>(VKEY::KEY_F1) + 1);
	if (code >= VKEY::KEY_NUMPAD0 && code <= VKEY::KEY_NUMPAD9)
		return "KP_" + std::to_string(static_cast<int>(code) - static_cast<int>(VKEY::KEY_NUMPAD0));
	if (IsOemKey(code)) {
		// VK_TO_CHAR is read-only: unlike ToUnicode, it does not update dead-key
		// composition state. OEM punctuation follows the current thread layout.
		auto character = MapVirtualKeyExW(static_cast<UINT>(code), MAPVK_VK_TO_CHAR, GetKeyboardLayout(0));
		if (character >= 33 && character <= 126)
			return std::string(1, static_cast<char>(character));
		return {};
	}
	switch (code) {
		case VKEY::KEY_BACK: return "Backspace";
		case VKEY::KEY_TAB: return "Tab";
		case VKEY::KEY_RETURN: return "Enter";
		case VKEY::KEY_ESCAPE: return "Escape";
		case VKEY::KEY_SPACE: return "Space";
		case VKEY::KEY_DELETE: return "Delete";
		case VKEY::KEY_PAUSE: return "Pause";
		case VKEY::KEY_END: return "End";
		case VKEY::KEY_HOME: return "Home";
		case VKEY::KEY_LEFT: return "Left";
		case VKEY::KEY_UP: return "Up";
		case VKEY::KEY_RIGHT: return "Right";
		case VKEY::KEY_DOWN: return "Down";
		case VKEY::KEY_PRINT: return "Print";
		case VKEY::KEY_INSERT: return "Insert";
		case VKEY::KEY_PRIOR: return "PageUp";
		case VKEY::KEY_NEXT: return "PageDown";
		case VKEY::KEY_MULTIPLY: return "KP_Multiply";
		case VKEY::KEY_ADD: return "KP_Add";
		case VKEY::KEY_SUBTRACT: return "KP_Subtract";
		case VKEY::KEY_DECIMAL: return "KP_Decimal";
		case VKEY::KEY_DIVIDE: return "KP_Divide";
		case VKEY::KEY_OEM_NEC_EQUAL: return "KP_Equal";
		case VKEY::KEY_NUMLOCK: return "Num_Lock";
		case VKEY::KEY_SCROLL: return "Scroll_Lock";
		// Bare modifiers, IME process/packet keys and unknown values never form
		// an application chord just because a modifier flag happens to be set.
		default: return {};
	}
}
}

std::string EditorHotkeyDefaults() {
	std::istringstream source(std::string(reinterpret_cast<char const *>(default_hotkey), default_hotkey_size));
	json::UnknownElement defaults;
	json::Reader::Read(defaults, source);
	json::Object& root = defaults;
	json::Object host;
	json::Array apply;
	apply.emplace_back("Ctrl-Enter");
	host["gacui/edit/apply"] = std::move(apply);
	json::Array redo;
	redo.emplace_back("Ctrl-Shift-Z");
	host["edit/redo"] = std::move(redo);
	root["GacUI"] = std::move(host);
	std::ostringstream output;
	agi::JsonWriter::Write(defaults, output);
	return output.str();
}

std::unique_ptr<agi::hotkey::Hotkey> LoadEditorHotkeys(agi::fs::path const& config_file, agi::Options& options) {
	return hotkey_config::Load(config_file, options, EditorHotkeyDefaults());
}

class KeyboardShortcuts::Manager final : public GuiShortcutKeyManager {
	IGuiShortcutKeyManager *previous;
	std::function<bool(NativeWindowKeyInfo const&)> handler;

	public:
	Manager(IGuiShortcutKeyManager *previous, std::function<bool(NativeWindowKeyInfo const&)> handler)
		: previous(previous), handler(std::move(handler)) {}

	bool Execute(NativeWindowKeyInfo const& info) override {
		return handler(info) || GuiShortcutKeyManager::Execute(info) || (previous && previous->Execute(info));
	}
};

KeyboardShortcuts::KeyboardShortcuts(GuiWindow& window, std::function<bool(NativeWindowKeyInfo const&)> handler)
	: host(window.GetGraphicsHost()), previous(host->GetShortcutKeyManager()),
	  manager(std::make_unique<Manager>(previous, std::move(handler))) {
	// Attach only after allocation and callback construction have succeeded.
	host->SetShortcutKeyManager(manager.get());
}

KeyboardShortcuts::~KeyboardShortcuts() {
	// GacUI deletes whichever manager is attached when its host is destroyed.
	host->SetShortcutKeyManager(previous);
}

KeyboardFocus GetKeyboardFocus(GuiWindow& window, GuiControl const *grid) {
	auto *focused = window.GetGraphicsHost()->GetFocusedComposition();
	bool in_grid = false;
	for (auto *control = focused ? focused->GetRelatedControl() : nullptr; control; control = control->GetParent()) {
		if (dynamic_cast<GuiDocumentViewer *>(control) || dynamic_cast<GuiSinglelineTextBox *>(control))
			return KeyboardFocus::Text;
		in_grid |= control == grid;
	}
	return in_grid ? KeyboardFocus::Grid : KeyboardFocus::Other;
}

GuiDocumentViewer *GetFocusedDocumentViewer(GuiWindow& window) {
	auto *focused = window.GetGraphicsHost()->GetFocusedComposition();
	for (auto *control = focused ? focused->GetRelatedControl() : nullptr; control; control = control->GetParent())
		if (auto *viewer = dynamic_cast<GuiDocumentViewer *>(control))
			return viewer;
	return nullptr;
}
bool IsBodyEditorFocused(GuiWindow& window, GuiControl const *body) {
	auto *focused = window.GetGraphicsHost()->GetFocusedComposition();
	for (auto *control = focused ? focused->GetRelatedControl() : nullptr; control; control = control->GetParent())
		if (control == body)
			return true;
	return false;
}

std::string KeyChord(NativeWindowKeyInfo const& info) {
	if (info.osSuper)
		return {};
	auto key = KeyName(info.code);
	if (key.empty())
		return {};
	return hotkey_config::FormatChord(key, {.primary = info.ctrl, .alt = info.alt, .shift = info.shift});
}

bool PreserveTextInput(NativeWindowKeyInfo const& info) {
	if (info.osSuper || (info.ctrl && info.alt))
		return true;
	if (!info.ctrl && !info.alt)
		return IsPrintableKey(info.code) || IsTextNavigation(info.code) ||
			   info.code == VKEY::KEY_RETURN || info.code == VKEY::KEY_ESCAPE;
	if (info.ctrl && !info.alt)
		return IsTextNavigation(info.code) || info.code == VKEY::KEY_SPACE ||
			   info.code == VKEY::KEY_A || info.code == VKEY::KEY_C ||
			   info.code == VKEY::KEY_X || info.code == VKEY::KEY_V;
	return false;
}

bool PreserveControlInput(GuiWindow& window, NativeWindowKeyInfo const& info) {
	auto *focused = window.GetGraphicsHost()->GetFocusedComposition();
	for (auto *control = focused ? focused->GetRelatedControl() : nullptr; control; control = control->GetParent()) {
		if (dynamic_cast<GuiComboBoxBase *>(control))
			return PreserveTextInput(info) || info.code == VKEY::KEY_F4 ||
				   (info.alt && (info.code == VKEY::KEY_UP || info.code == VKEY::KEY_DOWN));
		if (dynamic_cast<GuiButton *>(control) || dynamic_cast<GuiScroll *>(control) || dynamic_cast<GuiSelectableListControl *>(control))
			return PreserveTextInput(info);
	}
	return false;
}

GuiPopup *GetOwnedPopup(GuiWindow& window) {
	auto *owner = window.GetNativeWindow();
	if (!owner)
		return nullptr;
	auto const& windows = GetApplication()->GetWindows();
	for (auto index = windows.Count(); index > 0; --index) {
		auto *popup = dynamic_cast<GuiPopup *>(windows[index - 1]);
		if (!popup || dynamic_cast<GuiTooltip *>(popup) || !popup->GetOpening())
			continue;
		auto *native = popup->GetNativeWindow();
		for (auto *parent = native ? native->GetParent() : nullptr; parent; parent = parent->GetParent())
			if (parent == owner)
				return popup;
	}
	return nullptr;
}

bool IsFocusedComboPopup(GuiWindow& window, GuiPopup const *popup) {
	auto *focused = window.GetGraphicsHost()->GetFocusedComposition();
	for (auto *control = focused ? focused->GetRelatedControl() : nullptr; control; control = control->GetParent())
		if (auto *combo = dynamic_cast<GuiComboBoxBase *>(control))
			return combo->GetSubMenu() == popup;
	return false;
}
}
