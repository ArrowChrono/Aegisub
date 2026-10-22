#pragma once

#include <GacUI.h>
#include <libaegisub/fs_fwd.h>

#include <functional>
#include <memory>
#include <string>

namespace agi {
class Options;
namespace hotkey {
class Hotkey;
}
}

namespace aegisub::gacui {

// Add host-only fallback defaults without changing the shared wx resource or
// overlaying an existing authoritative user map.
[[nodiscard]] std::string EditorHotkeyDefaults();

[[nodiscard]] std::unique_ptr<agi::hotkey::Hotkey> LoadEditorHotkeys(agi::fs::path const& config_file, agi::Options& options);

// The window must outlive this adapter. Stacked adapters must be removed in
// reverse installation order; do not replace the host manager independently.
// GacUI previewKey also runs on key-up, so application commands belong here.
class KeyboardShortcuts {
	class Manager;
	vl::presentation::compositions::GuiGraphicsHost *host;
	vl::presentation::compositions::IGuiShortcutKeyManager *previous;
	std::unique_ptr<Manager> manager;

	public:
	KeyboardShortcuts(vl::presentation::controls::GuiWindow& window,
					  std::function<bool(vl::presentation::NativeWindowKeyInfo const&)> handler);
	~KeyboardShortcuts();
	KeyboardShortcuts(KeyboardShortcuts const&) = delete;
	KeyboardShortcuts& operator=(KeyboardShortcuts const&) = delete;
};

[[nodiscard]] vl::presentation::controls::GuiDocumentViewer *GetFocusedDocumentViewer(vl::presentation::controls::GuiWindow& window);

enum class KeyboardFocus { Other,
						   Text,
						   Grid };

[[nodiscard]] KeyboardFocus GetKeyboardFocus(vl::presentation::controls::GuiWindow& window,
											 vl::presentation::controls::GuiControl const *grid);

// The dialogue body is the one text editor whose Enter belongs to a command
// rather than to the control itself, so its caller names it instead of every
// multiline editor being assumed to be it.
[[nodiscard]] bool IsBodyEditorFocused(vl::presentation::controls::GuiWindow& window,
									   vl::presentation::controls::GuiControl const *body);

// Empty means the native key has no supported stored chord representation.
// Pinned GacUI does not retain scan/extended bits, so Enter cannot distinguish
// keypad Enter and navigation cannot distinguish NumLock-off keypad keys.
[[nodiscard]] std::string KeyChord(vl::presentation::NativeWindowKeyInfo const& info);

// True leaves the key to the focused text control instead of row/global commands.
// Ctrl+Alt is reserved here because the native event cannot distinguish AltGr.
[[nodiscard]] bool PreserveTextInput(vl::presentation::NativeWindowKeyInfo const& info);

// Media contexts apply only to their displays. Ordinary controls retain their
// typing/navigation/activation keys even if a Default/Always chord matches.
[[nodiscard]] bool PreserveControlInput(vl::presentation::controls::GuiWindow& window,
										vl::presentation::NativeWindowKeyInfo const& info);

// Non-activating native popups can leave focus in their owner. Tooltips and
// other workspaces are not input owners; closing-but-visible popups still are.
[[nodiscard]] vl::presentation::controls::GuiPopup *GetOwnedPopup(vl::presentation::controls::GuiWindow& window);
[[nodiscard]] bool IsFocusedComboPopup(vl::presentation::controls::GuiWindow& window,
									   vl::presentation::controls::GuiPopup const *popup);
}
