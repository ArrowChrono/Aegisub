#include "visual_tool_bar.h"

#include <algorithm>
#include <utility>
#include <wx/button.h>
#include <wx/combobox.h>
#include <wx/menu.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/tglbtn.h>
#include <wx/translation.h>

VisualToolBar::VisualToolBar(wxWindow *parent, std::function<bool()> can_dispatch)
: wxPanel(parent), can_dispatch(std::move(can_dispatch)) {
	Hide();
	SetSizer(new wxBoxSizer(wxHORIZONTAL));
	Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
		Reflow();
		event.Skip();
	});
	Bind(wxEVT_DPI_CHANGED, [this](wxDPIChangedEvent& event) {
		UpdateHeight();
		Reflow();
		event.Skip();
	});
}

void VisualToolBar::BindAction(wxWindow *item, wxEventTypeTag<wxCommandEvent> type, std::function<void()> action) {
	item->Bind(type, [this, item, action = std::move(action)](wxCommandEvent&) {
		if (!can_dispatch() || !item->IsEnabled()) return;
		if (item == more ? item->IsShown() : std::ranges::find(eligible, item) != eligible.end())
			action();
	});
	GetSizer()->Add(item, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(3));
}

wxButton *VisualToolBar::Button(wxString const& label, std::function<void()> action) {
	auto *control = new wxButton(this, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	BindAction(control, wxEVT_BUTTON, std::move(action));
	return control;
}

wxToggleButton *VisualToolBar::Toggle(wxString const& label, std::function<void()> action) {
	auto *control = new wxToggleButton(this, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	BindAction(control, wxEVT_TOGGLEBUTTON, std::move(action));
	return control;
}

wxComboBox *VisualToolBar::Choice(wxString const& name, std::initializer_list<wxString> values, std::function<void()> action) {
	auto *choice = new wxComboBox(this, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, 0, nullptr, wxCB_READONLY);
	choice->SetName(name);
	for (auto const& value : values) choice->Append(value);
	BindAction(choice, wxEVT_COMBOBOX, std::move(action));
	return choice;
}

wxStaticText *VisualToolBar::Status() {
	status = new wxStaticText(this, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
	status->SetMinSize(wxSize(1, -1));
	GetSizer()->Add(status, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(3));
	return status;
}

void VisualToolBar::AddOverflow(std::function<void()> show) {
	more = Button(_("More actions"), std::move(show));
}

void VisualToolBar::UpdateHeight() {
	// Keep the canvas stable when the tallest control moves into the menu.
	int height = 0;
	for (auto *item : GetSizer()->GetChildren())
		height = std::max(height, item->CalcMin().y);
	SetMinSize(wxSize(1, height));
}

void VisualToolBar::Arrange(bool extra, std::initializer_list<Item> priority) {
	if (eligible.empty()) UpdateHeight();
	extra_actions = extra;
	eligible.clear();
	for (auto [control, visible] : priority) {
		if (visible) eligible.push_back(control);
		else control->Hide();
	}
	Reflow();
}

void VisualToolBar::Reflow() {
	if (!more || !status) return;
	// Measure hidden controls too. Only change native visibility once the new
	// cutoff is known, so a refresh doesn't steal focus from a surviving item.
	auto width = [this](wxWindow *item) { return GetSizer()->GetItem(item)->CalcMin().x; };
	int available = GetClientSize().x;
	for (auto *item : eligible) available -= width(item);
	more->SetLabel(_("More actions"));
	bool const compact = available < (extra_actions ? width(more) : 0);
	if (compact) more->SetLabel(_("More"));
	more->Show(extra_actions || compact);
	if (more->IsShown()) available -= width(more);
	for (auto *item : eligible) {
		bool const fold = available < 0;
		if (fold) available += width(item);
		item->Show(!fold);
	}
	status->Show(available >= width(status));
	Layout();
}

std::function<void()> VisualToolBar::SelectAction(wxMenu& menu, int& id) {
	std::vector<std::pair<int, std::function<void()>>> actions;
	auto append = [&](wxMenu& target, wxWindow *item, int index) {
		auto *choice = dynamic_cast<wxComboBox *>(item);
		auto *toggle = dynamic_cast<wxToggleButton *>(item);
		auto *entry = choice   ? target.AppendRadioItem(wxID_ANY, choice->GetString(index))
					  : toggle ? target.AppendCheckItem(wxID_ANY, item->GetLabel())
							   : target.Append(wxID_ANY, item->GetLabel());
		if (toggle) entry->Check(toggle->GetValue());
		if (choice) entry->Check(index == choice->GetSelection());
		entry->Enable(item->IsEnabled());
		if (!item->IsEnabled()) return;
		auto const selection = choice ? choice->GetSelection() : wxNOT_FOUND;
		bool const checked = toggle && toggle->GetValue();
		actions.emplace_back(entry->GetId(), [this, item, choice, toggle, index, selection, checked, label = item->GetLabel()] {
			if (std::ranges::find(eligible, item) == eligible.end() || !item->IsEnabled() || item->GetLabel() != label
				|| (choice && choice->GetSelection() != selection) || (toggle && toggle->GetValue() != checked)) return;
			wxCommandEvent event(choice ? wxEVT_COMBOBOX : toggle ? wxEVT_TOGGLEBUTTON
																  : wxEVT_BUTTON,
								 item->GetId());
			event.SetEventObject(item);
			if (choice) {
				choice->SetSelection(index);
				event.SetInt(index);
				event.SetString(choice->GetString(index));
			}
			if (toggle) {
				toggle->SetValue(!toggle->GetValue());
				event.SetInt(toggle->GetValue());
			}
			item->ProcessWindowEvent(event);
		});
	};
	for (auto *item : eligible) {
		if (item->IsShown()) continue;
		if (auto *choice = dynamic_cast<wxComboBox *>(item)) {
			auto *sub = new wxMenu;
			for (unsigned i = 0; i < choice->GetCount(); ++i) append(*sub, choice, i);
			menu.AppendSubMenu(sub, choice->GetName())->Enable(choice->IsEnabled());
		}
		else
			append(menu, item, -1);
	}
	// The row itself may be destroyed by a tool switch in the native loop.
	id = GetParent()->GetPopupMenuSelectionFromUser(menu);
	for (auto& [key, action] : actions)
		if (key == id) return std::move(action);
	return {};
}
