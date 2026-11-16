#pragma once

#include "editor_window.h"

namespace aegisub::gacui {

// Keep native capture hooks and routed-event template instantiations outside
// the editor's already large command-routing translation unit.
class EditorWindow::TextDrag {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	explicit TextDrag(EditorWindow& editor);
	~TextDrag();
	TextDrag(TextDrag const&) = delete;
	TextDrag& operator=(TextDrag const&) = delete;

	[[nodiscard]] BodyTextDragState State() const;
	void OwnNextDown(bool enabled);
	BodyTextDragTicket Prepare();
	bool Acknowledge(BodyTextDragTicket const& ticket);
};

}
