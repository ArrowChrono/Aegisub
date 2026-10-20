#include "editor_window.h"

#include "subtitle_document.h"
#include "subtitle_loader.h"

namespace aegisub::gacui {

bool EditorWindow::CanAdjoinSelection() const {
	return !loader.IsLoading() && !CommandsBlocked() && !HasUncommittableInput() && document.CanAdjoinSelection();
}

bool EditorWindow::AdjoinSelection(bool set_start) {
	if (!CanAdjoinSelection())
		return false;
	document.SetTextSelection(CaptureTextSelection());
	bool const committed_draft = HasDraft() && CommitTiming();
	bool const changed = document.AdjoinSelection(set_start);
	if (changed)
		RefreshRows(false);
	return changed || committed_draft;
}

}
