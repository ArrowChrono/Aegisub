#pragma once

#include <wx/panel.h>

#include <functional>
#include <initializer_list>
#include <vector>

class wxMenu;
class wxButton;
class wxComboBox;
class wxStaticText;
class wxToggleButton;

// A single horizontal row. The tool owns the action semantics and decides
// which controls are eligible to move into the menu, in priority order.
class VisualToolBar final : public wxPanel {
	wxButton *more = nullptr;
	bool extra_actions = false;
	std::vector<wxWindow *> secondary;
	void Reflow();

	public:
	explicit VisualToolBar(wxWindow *parent);
	wxButton *Button(wxString const& label, std::function<void()> action);
	wxToggleButton *Toggle(wxString const& label, std::function<void()> action);
	wxComboBox *Choice(wxString const& name, std::initializer_list<wxString> values, int selection);
	wxStaticText *Status();
	wxButton *AddOverflow(std::function<void()> show);
	void Arrange(bool extra, std::initializer_list<wxWindow *> priority);
	// Return the action so the caller can check its lifetime and selection
	// again after the native popup's nested event loop.
	std::function<void()> SelectAction(wxMenu& menu, int& id);
};
