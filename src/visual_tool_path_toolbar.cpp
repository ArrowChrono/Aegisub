#include "visual_tool_path_toolbar.h"

#include "command/command.h"
#include "compat.h"
#include "include/aegisub/hotkey.h"
#include "options.h"
#include "utils.h"
#include "visual_tool.h"

#include <libaegisub/hotkey.h>
#include <wx/toolbar.h>

namespace aegisub::path_tools {
PathToolbar::PathToolbar(VisualToolBase& owner, Tool tool, std::function<void(wxCommandEvent&)> extra)
	: owner(owner), tool(tool), hotkeys(hotkey::inst->AddHotkeyChangeListener(&PathToolbar::UpdateTooltips, this)), extra(std::move(extra)) {}

PathToolbar::~PathToolbar() {
	if (bar) bar->Unbind(wxEVT_TOOL, &PathToolbar::OnTool, this);
}

char const *PathToolbar::Context() const {
	return tool == Tool::Clip ? "Visual Vector Clip" : tool == Tool::Drawing ? "Vector Drawing"
																			 : "Text on Path";
}

int PathToolbar::ButtonId(Mode mode) const {
	return (tool == Tool::Clip ? 1300 : wxID_HIGHEST + 320) + static_cast<int>(mode);
}

int PathToolbar::Attach(wxToolBar& toolbar) {
	if (bar) bar->Unbind(wxEVT_TOOL, &PathToolbar::OnTool, this);
	bar = &toolbar;
	int size = GetVideoUiIconSize(bar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	bar->SetToolBitmapSize({size, size});
	for (auto const& spec : Modes()) {
		auto const& item = spec.For(tool);
		if (!item.id) continue;
		if (tool != Tool::Clip && spec.separate_workbench_group) bar->AddSeparator();
		auto *command = cmd::get(item.id);
		auto label = item.label ? wxGetTranslation(item.label) : command->StrDisplay(nullptr);
		bar->AddCheckTool(ButtonId(spec.mode), label, wxBitmapBundle::FromBitmap(command->Icon(size, wxLayout_Default)));
	}
	bar->Bind(wxEVT_TOOL, &PathToolbar::OnTool, this);
	Sync();
	UpdateTooltips();
	return size;
}

void PathToolbar::UpdateTooltips() {
	if (!bar) return;
	for (auto const& spec : Modes()) {
		auto const& item = spec.For(tool);
		if (!item.id) continue;
		auto help = item.tooltip ? wxGetTranslation(item.tooltip) : bar->FindById(ButtonId(spec.mode))->GetLabel();
		auto key = hotkey::get_hotkey_str_first(Context(), item.id);
		if (!key.empty()) help += wxS(" (") + to_wx(key) + wxS(")");
		bar->SetToolShortHelp(ButtonId(spec.mode), help);
	}
}

void PathToolbar::OnTool(wxCommandEvent& event) {
	for (auto const& spec : Modes()) {
		if (spec.For(tool).id && event.GetId() == ButtonId(spec.mode)) {
			owner.SetSubMode(static_cast<int>(spec.mode));
			return;
		}
	}
	if (extra)
		extra(event);
	else
		event.Skip();
}

void PathToolbar::Sync() {
	if (!bar) return;
	// wx radio groups stop at separators. The editing modes form one group across them.
	for (auto const& spec : Modes()) {
		if (spec.For(tool).id) bar->ToggleTool(ButtonId(spec.mode), static_cast<int>(spec.mode) == owner.GetSubMode());
	}
}

bool PathToolbar::Select(int value, Mode& current) {
	for (auto const& spec : Modes()) {
		if (static_cast<int>(spec.mode) != value || !spec.For(tool).id) continue;
		bool const accepted = !owner.IsInteracting();
		if (accepted) current = spec.mode;
		Sync();
		return accepted;
	}
	return false;
}
}
