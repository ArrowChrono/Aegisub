#include "visual_tool_bar.h"

#include <utility>
#include <wx/button.h>
#include <wx/combobox.h>
#include <wx/menu.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/tglbtn.h>
#include <wx/translation.h>

VisualToolBar::VisualToolBar(wxWindow *parent) : wxPanel(parent) {
	SetSizer(new wxBoxSizer(wxHORIZONTAL));
	Bind(wxEVT_SIZE, [this](wxSizeEvent& event) {
		Reflow();
		event.Skip();
	});
}

wxButton *VisualToolBar::Button(wxString const& label, std::function<void()> action) {
	auto *control = new wxButton(this, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	control->Bind(wxEVT_BUTTON, [action = std::move(action)](wxCommandEvent&) { action(); });
	GetSizer()->Add(control, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
	return control;
}

wxToggleButton *VisualToolBar::Toggle(wxString const& label, std::function<void()> action) {
	auto *control = new wxToggleButton(this, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	control->Bind(wxEVT_TOGGLEBUTTON, [action = std::move(action)](wxCommandEvent&) { action(); });
	GetSizer()->Add(control, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 2);
	return control;
}

wxComboBox *VisualToolBar::Choice(wxString const& name, std::initializer_list<wxString> values, int selection) {
	auto *choice = new wxComboBox(this, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, 0, nullptr, wxCB_READONLY);
	choice->SetName(name);
	for (auto const& value : values) choice->Append(value);
	choice->SetSelection(selection);
	GetSizer()->Add(choice, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
	return choice;
}

wxStaticText *VisualToolBar::Status() {
	auto *text = new wxStaticText(this, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize, wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE);
	text->SetMinSize(wxSize(1, -1));
	GetSizer()->Add(text, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, 3);
	return text;
}

wxButton *VisualToolBar::AddOverflow(std::function<void()> show) {
	more = Button(_("More actions"), std::move(show));
	return more;
}

void VisualToolBar::Arrange(bool extra, std::initializer_list<wxWindow *> priority) {
	extra_actions = extra;
	secondary.clear();
	for (auto *item : priority)
		if (item->IsShown()) secondary.push_back(item);
	Reflow();
}

void VisualToolBar::Reflow() {
	if (!more) return;
	for (auto *item : secondary) item->Show();
	more->SetLabel(_("More actions"));
	more->Show(extra_actions);
	auto fits = [&] { return GetSizer()->CalcMin().x <= GetClientSize().x; };
	if (!fits() && !secondary.empty()) {
		more->SetLabel(_("More"));
		more->Show();
		for (auto *item : secondary) {
			if (fits()) break;
			item->Hide();
		}
	}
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
		actions.emplace_back(entry->GetId(), [item, choice, toggle, index] {
			if (!item->IsEnabled()) return;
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
	for (auto *item : secondary) {
		if (item->IsShown()) continue;
		if (auto *choice = dynamic_cast<wxComboBox *>(item)) {
			auto *sub = new wxMenu;
			for (unsigned i = 0; i < choice->GetCount(); ++i) append(*sub, choice, i);
			menu.AppendSubMenu(sub, choice->GetName())->Enable(choice->IsEnabled());
		}
		else
			append(menu, item, -1);
	}
	id = GetPopupMenuSelectionFromUser(menu);
	for (auto& [key, action] : actions)
		if (key == id) return std::move(action);
	return {};
}
