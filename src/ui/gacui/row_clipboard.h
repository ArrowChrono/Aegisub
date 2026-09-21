#pragma once

#include "subtitle_clipboard.h"
#include "ui_dispatch.h"

#include <cstdint>
#include <memory>

namespace aegisub::gacui {

// Row commands use this boundary, not the text control's clipboard shortcuts.
// Failure throws: a caller must not delete cut rows after a failed Write.
class RowClipboard {
	public:
	virtual ~RowClipboard() = default;
	virtual subtitle_clipboard::Data Read() = 0;
	virtual void Write(subtitle_clipboard::Data const& data) = 0;
};

// Windows adapter. The HWND is borrowed and all calls stay on its owning thread.
// Construction does not read or change clipboard contents. Expired owners fail.
std::shared_ptr<RowClipboard> CreateNativeRowClipboard(std::uintptr_t owner_handle,
													   agi::ui::WeakLifetime lifetime);

}
