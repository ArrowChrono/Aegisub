#pragma once
#include <wx/event.h>
#include <wx/string.h>

// Borrowed only for the current command. A modeless window can implement this
// directly so its children share the same history while it owns focus.
struct DraftHistoryTarget {
	virtual bool CanStepHistory(bool forward) const = 0;
	virtual void StepHistory(bool forward) = 0;
	virtual wxString HistoryLabel(bool forward) const = 0;
	bool HandleHistoryKey(wxKeyEvent const& event) {
		int key = event.GetKeyCode();
		if (!event.CmdDown() || event.AltDown() || (key != 'Z' && key != 'Y')) return false;
		bool forward = key == 'Y' || event.ShiftDown();
		if (CanStepHistory(forward)) StepHistory(forward);
		return true;
	}

	protected:
	~DraftHistoryTarget() = default;
};
