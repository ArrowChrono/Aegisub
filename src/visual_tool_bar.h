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
	wxStaticText *status = nullptr;
	std::function<bool()> can_dispatch;
	bool extra_actions = false;
	std::vector<wxWindow *> eligible;
	void BindAction(wxWindow *item, wxEventTypeTag<wxCommandEvent> type, std::function<void()> action);
	void UpdateHeight();
	void Reflow();

	public:
	VisualToolBar(wxWindow *parent, std::function<bool()> can_dispatch);
	wxButton *Button(wxString const& label, std::function<void()> action);
	wxToggleButton *Toggle(wxString const& label, std::function<void()> action);
	wxComboBox *Choice(wxString const& name, std::initializer_list<wxString> values, std::function<void()> action);
	wxStaticText *Status();
	void AddOverflow(std::function<void()> show);
	struct Item {
		wxWindow *control;
		bool visible;
	};
	void Arrange(bool extra, std::initializer_list<Item> priority);
	// Return the action so the caller can check its lifetime and selection
	// again after the native popup's nested event loop.
	std::function<void()> SelectAction(wxMenu& menu, int& id);
};
