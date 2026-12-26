#include "visual_tool_path.h"
#include <exception>
#include <limits>
#include <ranges>
#include "ass_dialogue.h"
#include "ass_file.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "libresrc/libresrc.h"
#include "options.h"
#include "project.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "subtitle_grid_folding.h"
#include "utils.h"
#include "frame_main.h"
#include "video_controller.h"
#include "video_display.h"
#include "video_overlay_draw_context.h"
#include "video_overlay_helpers.h"
#include <algorithm>
#include <numbers>
#include <cmath>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/menu.h>
#include <wx/tglbtn.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/toolbar.h>

namespace pl = aegisub::path_layout;
namespace vc = aegisub::visual_vector_clip;
using namespace agi::ass::drawing;
namespace {
using Mode = vc::Mode;
constexpr int base = wxID_HIGHEST + 320;
constexpr float handle_radius = 6;
constexpr Mode modes[] = {Mode::Drag, Mode::Line, Mode::Bicubic, Mode::Convert, Mode::Insert, Mode::Freehand, Mode::FreehandSmooth};
Point& Control(PathCommand& cmd, int n) { return n == 1 ? cmd.p1 : n == 2 ? cmd.p2
																		  : cmd.p3; }
Point End(PathCommand const& cmd) { return cmd.verb == PathVerb::CubicTo ? cmd.p3 : cmd.p1; }
Vector2D Display(Point p) { return {static_cast<float>(p.x), static_cast<float>(p.y)}; }
Point Script(Vector2D p) { return {.x = p.X(), .y = p.Y()}; }
std::pair<size_t, size_t> Range(PathData const& path, int selected) {
	size_t start = 0, i = 0;
	for (auto const& cmd : path.commands) {
		if (cmd.verb == PathVerb::MoveTo) {
			if (selected < 0) break;
			if (!selected--) start = i;
		}
		++i;
	}
	return {start, i};
}
}
VisualToolPath::VisualToolPath(VideoDisplay *display, agi::Context *context)
	: VisualToolBase(display, context), previous(DetectVisualTool(display)) {}
VisualToolPath::~VisualToolPath() {
	lifetime.reset();
	ending = true;
	timer.Stop();
	if (dragging && parent->HasCapture()) parent->ReleaseMouse();
	c->GetCore().videoController->ShowLayoutPreview({});
	if (panel) {
		panel->SetEvtHandlerEnabled(false);
		panel->Hide();
		panel->Destroy();
	}
	parent->Unbind(wxEVT_KEY_DOWN, &VisualToolPath::OnCanvasKeyDown, this);
	parent->Unbind(wxEVT_CONTEXT_MENU, &VisualToolPath::OnContextMenu, this);
	if (tools) tools->Unbind(wxEVT_TOOL, &VisualToolPath::OnSubTool, this);
}
void VisualToolPath::Focus() {
	panel->Show();
	panel->Raise();
	units->SetFocus();
}
VisualToolPath::Snapshot VisualToolPath::CaptureDraft() const {
	return {.path = path, .source = source, .contour = contour->GetSelection(), .reverse = reverse};
}

void VisualToolPath::RestoreDraft(Snapshot state) {
	path = std::move(state.path);
	source = std::move(state.source);
	reverse = state.reverse;
	selected.clear();
	RefreshPath(state.contour);
}

void VisualToolPath::RecordEdit(Snapshot state) {
	auto same = [](PathCommand const& a, PathCommand const& b) {
		return a.verb == b.verb && SamePoint(a.p1, b.p1, 0) && SamePoint(a.p2, b.p2, 0) && SamePoint(a.p3, b.p3, 0);
	};
	if (state.reverse == reverse && state.source == source && std::ranges::equal(state.path.commands, path.commands, same)) return;
	undo.push_back(std::move(state));
	if (undo.size() > 100) undo.pop_front();
	redo.clear();
}

bool VisualToolPath::HasDraftFocus() const {
	auto *focus = wxWindow::FindFocus();
	return !ending && focus && (focus == parent || (tools && (focus == tools.get() || tools->IsDescendant(focus))) || (panel && panel->IsDescendant(focus) && (focus == status || !dynamic_cast<wxTextCtrl *>(focus))));
}

bool VisualToolPath::CanStepHistory(bool forward) const {
	return !ending && !publishing && !dragging && !gesture && !(forward ? redo : undo).empty();
}

void VisualToolPath::StepHistory(bool forward) {
	if (!CanStepHistory(forward)) return;
	auto& from = forward ? redo : undo;
	auto& to = forward ? undo : redo;
	to.push_back(CaptureDraft());
	auto state = std::move(from.back());
	from.pop_back();
	RestoreDraft(std::move(state));
}

void VisualToolPath::Exit() {
	if (ending) return;
	if (previous.tool == SavedVisualTool::None) previous.tool = SavedVisualTool::Cross;
	ending = true;
	timer.Stop();
	apply->Disable();
	parent->CallAfter([this, weak = std::weak_ptr(lifetime)] {
		if (!weak.expired() && !parent->IsBeingDeleted()) RestoreVisualTool(parent, c, previous);
	});
}
void VisualToolPath::SetToolbar(wxToolBar *toolbar) {
	if (!toolbar) return;
	if (tools) tools->Unbind(wxEVT_TOOL, &VisualToolPath::OnSubTool, this);
	tools = toolbar;
	int size = GetVideoUiIconSize(toolbar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	tools->SetToolBitmapSize({size, size});
#define PATH_ICON(name) wxBitmapBundle::FromBitmap(CMD_ICON_GET(visual_vector_clip_##name, wxLayout_Default, size))
	auto add_tool = [&](Mode m, wxString const& label, wxBitmapBundle const& icon) {
		auto key = 1 + static_cast<int>(std::ranges::find(modes, m) - std::begin(modes));
		tools->AddCheckTool(base + static_cast<int>(m), label, icon, wxNullBitmap, wxString::Format(wxS("%s (%d)"), label, key));
	};
	add_tool(Mode::Drag, _("Drag"), PATH_ICON(drag));
	add_tool(Mode::Line, _("Line"), PATH_ICON(line));
	add_tool(Mode::Bicubic, _("Bicubic"), PATH_ICON(bicubic));
	tools->AddSeparator();
	add_tool(Mode::Convert, _("Convert"), PATH_ICON(convert));
	add_tool(Mode::Insert, _("Insert point"), PATH_ICON(insert));
	tools->AddSeparator();
	add_tool(Mode::Freehand, _("Freehand"), PATH_ICON(freehand));
	add_tool(Mode::FreehandSmooth, _("Freehand smooth"), PATH_ICON(freehand_smooth));
#undef PATH_ICON
	tools->Realize();
	tools->Show();
	tools->Bind(wxEVT_TOOL, &VisualToolPath::OnSubTool, this);
	SetSubMode(static_cast<int>(mode));
	if (panel) return;
	parent->Bind(wxEVT_KEY_DOWN, &VisualToolPath::OnCanvasKeyDown, this);
	parent->Bind(wxEVT_CONTEXT_MENU, &VisualToolPath::OnContextMenu, this);
	panel = new wxDialog(wxGetTopLevelParent(parent), wxID_ANY, _("Text on Path"), wxDefaultPosition, wxDefaultSize,
						 wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
	auto *layout = new wxBoxSizer(wxVERTICAL);
	panel->SetSizer(layout);
	auto *fields = new wxFlexGridSizer(2, 5, 10);
	fields->AddGrowableCol(1);
	layout->Add(fields, 0, wxEXPAND | wxALL, 10);
	auto add = [&](wxWindow *child) {
		fields->Add(child, 0, wxEXPAND);
	};
	auto choice = [&](const wxString& title, std::initializer_list<wxString> items) {
		add(new wxStaticText(panel, wxID_ANY, title));
		auto *item = new wxChoice(panel, wxID_ANY);
		item->SetName(title);
		for (auto const& s : items) item->Append(s);
		if (item->GetCount()) item->SetSelection(0);
		add(item);
		return item;
	};
	units = choice(_("Units"), {_("Whole lines"), _("Grapheme clusters")});
	method = choice(_("Placement"), {_("Equal spacing"), _("Nearest point"), _("Keep X"), _("Keep Y")});
	contour = choice(_("Contour"), {});
	auto check = [&](const wxString& text) {
		auto *item = new wxCheckBox(panel, wxID_ANY, text);
		add(item);
		return item;
	};
	all = check(_("Search all contours"));
	all->SetValue(true);
	order = check(_("Reverse text order"));
	rotate = check(_("Rotate along tangent"));
	link = check(_("Geometry Linking"));
	link->SetValue(parent->GeometryLinkingEnabled());
	auto field = [&](const wxString& label) {
		add(new wxStaticText(panel, wxID_ANY, label));
		auto *item = new wxTextCtrl(panel, wxID_ANY, wxS("0"));
		item->SetName(label);
		add(item);
		return item;
	};
	radius = field(_("Snap radius (0 for unlimited)"));
	offset = field(_("Normal offset"));
	spacing = choice(_("Grapheme spacing"), {_("Equal spacing"), _("Natural"), _("Justify"), _("Fit width")});
	reference = choice(_("Reference"), {_("Script anchor"), _("Layout center"), _("Baseline center")});
	start_offset = field(_("Start offset"));
	gap = field(_("Additional spacing"));
	auto history_key = [this](wxKeyEvent& e) {
		if (!HasDraftFocus() || !e.CmdDown() || !OnKeyDown(e)) e.Skip();
	};
	panel->Bind(wxEVT_CHAR_HOOK, history_key);
	status = new wxTextCtrl(panel, wxID_ANY, {}, wxDefaultPosition, panel->FromDIP(wxSize(320, 74)),
							wxTE_MULTILINE | wxTE_READONLY);
	layout->Add(status, 1, wxEXPAND | wxALL, 8);
	auto *row = new wxBoxSizer(wxHORIZONTAL);
	layout->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
	auto button = [&](wxString const& label) {
		auto *b = new wxButton(panel, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
		row->Add(b, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
		return b;
	};
	button(_("Import"))->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		wxMenu menu;
		menu.Append(base, _("Import clipping path"));
		menu.Append(base + 1, _("Import drawing"));
		auto weak = std::weak_ptr(lifetime);
		int id = panel->GetPopupMenuSelectionFromUser(menu);
		if (!weak.expired() && id != wxID_NONE) Import(id == base + 1);
	});
	closed = new wxToggleButton(panel, wxID_ANY, _("Closed"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	row->Add(closed, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
	closed->Bind(wxEVT_TOGGLEBUTTON, &VisualToolPath::OnPathAction, this);
	invert = new wxToggleButton(panel, wxID_ANY, _("Reverse"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	row->Add(invert, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
	invert->Bind(wxEVT_TOGGLEBUTTON, &VisualToolPath::OnPathAction, this);
	clear = button(_("Clear"));
	clear->Bind(wxEVT_BUTTON, &VisualToolPath::OnPathAction, this);
	row = new wxBoxSizer(wxHORIZONTAL);
	layout->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
	apply = button(_("Apply"));
	apply->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Apply(); });
	button(_("Cancel"))->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Exit(); });
	auto core = c->GetCore();
	if (core.selectionController->GetSelectedSet().size() == 1) units->SetSelection(1);
	std::optional<Point> first;
	for (auto& line : core.ass->Events)
		if (core.selectionController->GetSelectedSet().contains(&line)) {
			auto info = pl::Inspect(*core.ass, line, false);
			if (info.position) {
				if (first && !SamePoint(*first, *info.position)) method->SetSelection(1);
				first = info.position;
			}
		}
	panel->Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
		if (e.CanVeto()) e.Veto();
		Exit();
	});
	panel->Bind(wxEVT_CHOICE, [this](wxCommandEvent& e) {
		if (e.GetEventObject() == contour) {
			all->SetValue(false);
			RefreshPath();
		}
		else
			Preview();
	});
	panel->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent& e) {
		if (e.GetEventObject() == link) {
			parent->ToggleGeometryLinking();
			link->SetValue(parent->GeometryLinkingEnabled());
		}
		else
			Preview();
	});
	panel->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { DoRefresh(); });
	timer.SetOwner(panel);
	panel->Bind(wxEVT_TIMER, [this](wxTimerEvent&) { Preview(); }, timer.GetId());
	connections.emplace_back(core.selectionController->AddSelectionListener([this] { DoRefresh(); }));
	connections.emplace_back(core.videoController->AddLayoutPreviewInvalidatedListener([this] { DoRefresh(); }));
	connections.emplace_back(core.project->AddVideoProviderListener([this](AsyncVideoProvider *provider) {
		if (provider)
			DoRefresh();
		else
			Exit();
	}));
	RefreshPath();
	if (auto *frame = c->GetUI().frame)
		panel->Move(wxRect(panel->GetSize()).CentreIn(frame->GetScreenRect()).GetPosition());
	else
		panel->CentreOnParent();
	panel->Show();
}
void VisualToolPath::OnSubTool(wxCommandEvent& e) {
	SetSubMode(e.GetId() - base);
}
bool VisualToolPath::SetSubMode(int value) {
	if (!tools || value < 0 || value >= vc::kModeCount ||
		std::ranges::find(modes, static_cast<Mode>(value)) == std::end(modes)) return false;
	if (!dragging) mode = static_cast<Mode>(value);
	for (auto m : modes) tools->ToggleTool(base + static_cast<int>(m), m == mode);
	return !dragging;
}
void VisualToolPath::OnPathAction(wxCommandEvent& event) {
	if (ending || dragging) return;
	auto snapshot = CaptureDraft();
	if (event.GetEventObject() == closed) {
		auto [a, b] = Range(path, contour->GetSelection());
		if (b <= a + 1) return;
		if (path.commands[b - 1].verb == PathVerb::Close)
			path.commands.erase(path.commands.begin() + b - 1);
		else
			path.commands.insert(path.commands.begin() + b, PathCommand{.verb = PathVerb::Close});
	}
	else if (event.GetEventObject() == invert)
		reverse = invert->GetValue();
	else if (event.GetEventObject() == clear) {
		path.commands.clear();
		source.clear();
		reverse = false;
	}
	selected.clear();
	RecordEdit(std::move(snapshot));
	RefreshPath();
}
void VisualToolPath::Import(bool body) {
	auto core = c->GetCore();
	auto *line = core.selectionController->GetActiveLine();
	if (!line) return;
	try {
		auto imported = pl::Reference(*core.ass, *line, body);
		auto snapshot = CaptureDraft();
		path = std::move(imported.data);
		selected.clear();
		reverse = false;
		source = wxString::Format(_("Copied from line %d"), line->Row + 1);
		if (imported.different) source += _(" (libass differs)");
		RecordEdit(std::move(snapshot));
		RefreshPath(0);
	}
	catch (std::invalid_argument const& error) {
		SetStatus(std::string_view(error.what()) == "B-spline"
					  ? _("B-splines cannot be imported.")
					  : _("No supported static path. Check the drawing commands, scale and positioning."));
	}
}
void VisualToolPath::RefreshPath(int choice) {
	if (choice < 0) choice = contour->GetSelection();
	contour->Clear();
	for (auto const& cmd : path.commands)
		if (cmd.verb == PathVerb::MoveTo) contour->Append(wxString::Format(wxS("%u"), contour->GetCount() + 1));
	if (contour->GetCount()) contour->SetSelection(std::clamp(choice, 0, static_cast<int>(contour->GetCount()) - 1));
	auto [a, b] = Range(path, contour->GetSelection());
	closed->Enable(b > a + 1);
	closed->SetValue(b > a && path.commands[b - 1].verb == PathVerb::Close);
	invert->Enable(!path.empty());
	invert->SetValue(reverse);
	clear->Enable(!path.empty());
	Preview();
}
std::vector<vc::Feature> VisualToolPath::Features() const {
	std::vector<vc::Feature> result;
	size_t i = 0;
	for (auto cmd : path.commands) {
		if (cmd.verb != PathVerb::Close) {
			int last = cmd.verb == PathVerb::CubicTo ? 3 : 1;
			for (int n = 1; n <= last; ++n)
				result.push_back({.curve_index = i,
								  .point = n,
								  .position = FromScriptCoords(Display(Control(cmd, n))),
								  .square = n == last,
								  .selected = selected.contains({i, n})});
		}
		++i;
	}
	return result;
}
std::optional<pl::Hit> VisualToolPath::SegmentAt(Vector2D pointer) const {
	if (path.empty()) return {};
	auto screen = TransformPath(path, {.m11 = video_res.X() / script_res.X(),
									   .m12 = 0,
									   .m21 = 0,
									   .m22 = video_res.Y() / script_res.Y(),
									   .dx = video_pos.X(),
									   .dy = video_pos.Y()});
	auto hit = pl::Path(screen).Project(Script(pointer), pl::Axis::Nearest);
	if (hit && std::hypot(hit->point.x - pointer.X(), hit->point.y - pointer.Y()) > 12) return {};
	return hit;
}
void VisualToolPath::OnContextMenu(wxContextMenuEvent& event) {
	if (ending || dragging || !SubtitleRowsReady()) return;
	if (event.GetPosition() == wxDefaultPosition || path.empty() || video_res.X() <= 0 || video_res.Y() <= 0) {
		event.Skip();
		return;
	}
	auto pos = parent->ScreenToClient(event.GetPosition());
	Vector2D pointer(pos.x, pos.y);
	auto handles = Features();
	auto pick = vc::HitTest(handles, pointer, handle_radius);
	std::optional<pl::Hit> hit;
	try {
		hit = SegmentAt(pointer);
	}
	catch (std::invalid_argument const&) {
		SetStatus(_("Path exceeds the geometry limits."));
		return;
	}
	if (!hit && !pick) {
		event.Skip();
		return;
	}
	constexpr int convert = base + 10, insert = base + 11, remove = base + 12;
	wxMenu menu;
	if (hit) {
		bool cubic = path.commands[hit->command].verb == PathVerb::CubicTo;
		menu.Append(convert, cubic ? _("Convert to line") : _("Convert to curve"));
		if (!pick && hit->parameter > 0 && hit->parameter < 1) menu.Append(insert, _("Insert point"));
	}
	if (pick) menu.Append(remove, _("Remove point"));
	menu.AppendSeparator();
	menu.Append(wxID_UNDO, _("Undo path edit"))->Enable(CanStepHistory(false));
	menu.Append(wxID_REDO, _("Redo path edit"))->Enable(CanStepHistory(true));
	auto weak = std::weak_ptr(lifetime);
	int action = parent->GetPopupMenuSelectionFromUser(menu, pos);
	if (weak.expired() || ending || action == wxID_NONE) return;
	parent->SetFocus();
	if (action == wxID_UNDO || action == wxID_REDO) return StepHistory(action == wxID_REDO);
	auto snapshot = CaptureDraft();
	if (action == remove && pick) {
		auto const& h = handles[*pick];
		RemovePoint(h.curve_index, h.point);
		selected.clear();
		RefreshPath();
	}
	else if (hit && (action == convert || action == insert))
		EditSegment(*hit, action == convert ? Mode::Convert : Mode::Insert);
	RecordEdit(std::move(snapshot));
}
void VisualToolPath::EditSegment(pl::Hit const& hit, Mode operation) {
	auto& cmds = path.commands;
	size_t i = hit.command;
	auto& cmd = cmds[i];
	Point start = End(cmds[i - 1]);
	bool closing = cmd.verb == PathVerb::Close;
	auto a = i;
	if (closing)
		while (cmds[a].verb != PathVerb::MoveTo) --a;
	Point end = closing ? cmds[a].p1 : End(cmd);
	double t = hit.parameter;
	if (operation == Mode::Convert) {
		if (cmd.verb == PathVerb::CubicTo)
			cmd = {.verb = PathVerb::LineTo, .p1 = end};
		else {
			PathCommand curve{.verb = PathVerb::CubicTo,
							  .p1 = {.x = std::lerp(start.x, end.x, 1. / 3), .y = std::lerp(start.y, end.y, 1. / 3)},
							  .p2 = {.x = std::lerp(start.x, end.x, 2. / 3), .y = std::lerp(start.y, end.y, 2. / 3)},
							  .p3 = end};
			if (closing)
				cmds.insert(cmds.begin() + i, curve);
			else
				cmd = curve;
		}
	}
	else {
		if (!(t > 0 && t < 1)) return;
		if (cmd.verb == PathVerb::CubicTo) {
			auto [l, r] = pl::Split({start, cmd.p1, cmd.p2, cmd.p3}, t);
			cmd = {.verb = PathVerb::CubicTo, .p1 = r[1], .p2 = r[2], .p3 = r[3]};
			cmds.insert(cmds.begin() + i, PathCommand{.verb = PathVerb::CubicTo, .p1 = l[1], .p2 = l[2], .p3 = l[3]});
		}
		else
			cmds.insert(cmds.begin() + i,
						PathCommand{.verb = PathVerb::LineTo,
									.p1 = {.x = std::lerp(start.x, end.x, t), .y = std::lerp(start.y, end.y, t)}});
	}
	selected.clear();
	RefreshPath();
}
void VisualToolPath::RemovePoint(size_t i, int point) {
	auto& cmds = path.commands;
	if (cmds[i].verb == PathVerb::MoveTo) {
		if (i + 1 < cmds.size() && cmds[i + 1].verb != PathVerb::MoveTo && cmds[i + 1].verb != PathVerb::Close)
			cmds[i + 1] = {.verb = PathVerb::MoveTo, .p1 = End(cmds[i + 1])};
		else if (i + 1 < cmds.size() && cmds[i + 1].verb == PathVerb::Close)
			cmds.erase(cmds.begin() + i + 1);
	}
	else if (cmds[i].verb == PathVerb::CubicTo && point < 3) {
		cmds[i] = {.verb = PathVerb::LineTo, .p1 = cmds[i].p3};
		return;
	}
	cmds.erase(cmds.begin() + i);
	// Removing either endpoint can leave a lone move followed by a closing edge.
	if (i < cmds.size() && cmds[i].verb == PathVerb::MoveTo) ++i;
	if (i && i < cmds.size() && cmds[i - 1].verb == PathVerb::MoveTo && cmds[i].verb == PathVerb::Close)
		cmds.erase(cmds.begin() + i);
}

void VisualToolPath::Start() {
	auto& cmds = path.commands;
	auto handles = Features();
	auto pick = vc::HitTest(handles, mouse_pos, handle_radius);
	if (mode == Mode::Convert || mode == Mode::Insert) {
		if (mode == Mode::Insert && pick) return;
		if (auto hit = SegmentAt(mouse_pos)) EditSegment(*hit, mode);
		return;
	}
	auto p = Script(ToScriptCoords(mouse_pos));
	auto [a, b] = Range(path, contour->GetSelection());
	bool is_closed = b > a && cmds[b - 1].verb == PathVerb::Close;
	box = false;
	drag_start = mouse_pos;
	if (mode == Mode::Drag || (pick && (mode == Mode::Line || mode == Mode::Bicubic))) {
		if (pick) {
			auto& h = handles[*pick];
			auto part = std::count_if(cmds.begin(), cmds.begin() + h.curve_index + 1, [](auto const& cmd) {
				return cmd.verb == PathVerb::MoveTo;
			});
			contour->SetSelection(static_cast<int>(part) - 1);
			Handle key{h.curve_index, h.point};
			if (!ctrl_down && !selected.contains(key)) selected.clear();
			selected.insert(key);
		}
		else {
			box = true;
			if (!ctrl_down) selected.clear();
		}
	}
	else {
		selected.clear();
		if (mode == Mode::Freehand || mode == Mode::FreehandSmooth) {
			cmds = {{.verb = PathVerb::MoveTo, .p1 = p}};
			source.clear();
		}
		else if (cmds.empty()) {
			cmds.push_back({.verb = PathVerb::MoveTo, .p1 = p});
			selected.insert({cmds.size() - 1, 1});
		}
		else {
			size_t at = b - is_closed;
			bool cubic = mode == Mode::Bicubic;
			auto last = End(cmds[at - 1]);
			cmds.insert(
				cmds.begin() + at,
				cubic
					? PathCommand{.verb = PathVerb::CubicTo, .p1 = {.x = std::lerp(last.x, p.x, 1. / 3), .y = std::lerp(last.y, p.y, 1. / 3)},
					  .p2 = {.x = std::lerp(last.x, p.x, 2. / 3), .y = std::lerp(last.y, p.y, 2. / 3)}, .p3 = p}
					: PathCommand{.verb = PathVerb::LineTo, .p1 = p});
			selected.insert({at, cubic ? 3 : 1});
		}
	}
	before = path;
	dragging = true;
	apply->Disable();
	panel->Disable();
	parent->CaptureMouse();
}
void VisualToolPath::Update(bool final) {
	auto& cmds = path.commands;
	if (box) {
		if (final)
			for (auto& h : Features())
				if (vc::InBox(drag_start, mouse_pos, h.position)) selected.insert({h.curve_index, h.point});
	}
	else if (mode == Mode::Freehand || mode == Mode::FreehandSmooth) {
		auto delta = FromScriptCoords(Display(End(cmds.back()))) - mouse_pos;
		if ((final && delta.SquareLen() > 0) || delta.SquareLen() > 225)
			cmds.push_back({.verb = PathVerb::LineTo, .p1 = Script(ToScriptCoords(mouse_pos))});
		if (final && mode == Mode::FreehandSmooth) {
			for (size_t i = 1; i < cmds.size(); ++i) {
				auto p = End(cmds[i - 1]), q = End(cmds[i]), prev = End(cmds[i > 1 ? i - 2 : 0]),
					 next = End(cmds[std::min(i + 1, cmds.size() - 1)]);
				cmds[i] = {.verb = PathVerb::CubicTo,
						   .p1 = {.x = p.x + (q.x - prev.x) / 6, .y = p.y + (q.y - prev.y) / 6},
						   .p2 = {.x = q.x - (next.x - p.x) / 6, .y = q.y - (next.y - p.y) / 6},
						   .p3 = q};
			}
		}
	}
	else {
		auto d = (mouse_pos - drag_start) * script_res / video_res;
		for (auto [i, n] : selected) {
			auto p = Control(before.commands.at(i), n);
			Control(cmds.at(i), n) = {.x = p.x + d.X(), .y = p.y + d.Y()};
		}
	}
	if (final) {
		dragging = false;
		box = false;
		panel->Enable();
		if (parent->HasCapture()) parent->ReleaseMouse();
		if (mode == Mode::Freehand || mode == Mode::FreehandSmooth) SetSubMode(static_cast<int>(Mode::Drag));
		RefreshPath();
	}
	else if (!timer.IsRunning())
		timer.StartOnce(32);
}
void VisualToolPath::OnMouseCaptureLost(wxMouseCaptureLostEvent&) {
	if (dragging) {
		dragging = false;
		box = false;
		panel->Enable();
		if (gesture) RestoreDraft(std::move(*gesture));
		gesture.reset();
	}
}
void VisualToolPath::OnMouseEvent(wxMouseEvent& e) {
	if (ending || !panel || !SubtitleRowsReady() || video_res.X() <= 0 || video_res.Y() <= 0) return;
	auto pos = e.GetPosition();
	mouse_pos = Vector2D(pos.x, pos.y);
	ctrl_down = e.CmdDown();
	if (e.LeftDown() && !dragging) {
		parent->SetFocus();
		auto snapshot = CaptureDraft();
		try {
			Start();
			if (dragging) gesture = std::move(snapshot);
			else RecordEdit(std::move(snapshot));
		}
		catch (std::invalid_argument const&) {
			SetStatus(_("Path exceeds the geometry limits."));
		}
	}
	else if (dragging && e.LeftUp()) {
		auto snapshot = std::move(gesture.value());
		gesture.reset();
		Update(true);
		RecordEdit(std::move(snapshot));
	}
	else if (dragging && e.LeftIsDown())
		Update(false);
	parent->RenderToolFeedback();
}

// Some canvas key events reach wxEVT_KEY_DOWN without a preceding char hook.
void VisualToolPath::OnCanvasKeyDown(wxKeyEvent& e) {
	if (ending || !SubtitleRowsReady() || !OnKeyDown(e)) e.Skip();
}

bool VisualToolPath::OnKeyDown(wxKeyEvent& e) {
	int key = e.GetKeyCode();
	if (key == WXK_ESCAPE && !e.HasModifiers()) {
		Exit();
		return true;
	}
	if (e.CmdDown() && !e.AltDown() && (key == 'Z' || key == 'Y')) {
		StepHistory(key == 'Y' || e.ShiftDown());
		return true;
	}
	if (e.HasModifiers()) return false;
	if (wxWindow::FindFocus() != parent) return false;
	if (key >= '1' && key < '1' + static_cast<int>(std::size(modes))) {
		SetSubMode(static_cast<int>(modes[key - '1']));
		return true;
	}
	if (key == WXK_DELETE || key == WXK_NUMPAD_DELETE) {
		if (ending || dragging || publishing || selected.empty()) return true;
		auto snapshot = CaptureDraft();
		// Walk backwards so indices stay valid. An endpoint takes precedence over its control handles.
		size_t previous_index = path.commands.size();
		for (auto const& [index, point] : selected | std::views::reverse) {
			if (index == previous_index) continue;
			previous_index = index;
			RemovePoint(index, point);
		}
		selected.clear();
		RefreshPath();
		RecordEdit(std::move(snapshot));
		return true;
	}
	return false;
}
void VisualToolPath::DrawOverlay(VideoOverlayDrawContext& target) {
	if (!panel || !contour) return;
	auto const& colors = Palette();
	auto show = [&](Point p) {
		return FromScriptCoords(Display(p));
	};
	int part = -1;
	Point first{}, last{};
	for (auto const& cmd : path.commands) {
		if (cmd.verb == PathVerb::MoveTo) {
			++part;
			first = last = cmd.p1;
			target.SetFillColour(colors.highlight_primary, .8f);
			target.DrawCircle(show(first), 5);
			continue;
		}
		target.SetLineColour(part == contour->GetSelection() ? colors.highlight_primary : colors.primary, .9f, 2);
		auto end = cmd.verb == PathVerb::Close ? first : End(cmd);
		auto start = show(last);
		bool cubic = cmd.verb == PathVerb::CubicTo;
		int steps = cubic ? 64 : 1;
		if (cubic) {
			video_overlay_helpers::DrawDashedLine(target, start, show(cmd.p1), 6);
			video_overlay_helpers::DrawDashedLine(target, show(cmd.p2), show(end), 6);
		}
		for (int j = 1; j <= steps; ++j) {
			auto next = show(cubic ? pl::Split({last, cmd.p1, cmd.p2, end}, static_cast<double>(j) / steps).first[3] : end);
			target.DrawLine(start, next);
			if (j == (steps + 1) / 2 && (next - start).SquareLen() > .01) {
				auto mid = (start + next) * .5f;
				auto v = (next - start) * ((reverse ? -7.f : 7.f) / std::sqrt((next - start).SquareLen()));
				auto n = Vector2D(-v.Y(), v.X()) * .5f;
				target.DrawLine(mid, mid - v + n);
				target.DrawLine(mid, mid - v - n);
			}
			start = next;
		}
		last = end;
	}
	auto features = Features();
	if (auto hit = vc::HitTest(features, mouse_pos, handle_radius)) features[*hit].active = true;
	vc::DrawHandles(target, features, colors.primary, colors.highlight_primary, colors.highlight_secondary);
	target.SetLineColour(colors.highlight_secondary, 1.f, 1);
	target.SetFillColour(colors.highlight_secondary, .4f);
	for (auto p : anchors) target.DrawCircle(show(p), 4);
	if (box) target.DrawRectangle(drag_start.Min(mouse_pos), drag_start.Max(mouse_pos));
}
void VisualToolPath::OnGeometryLinkingChanged() {
	if (link) {
		link->SetValue(parent->GeometryLinkingEnabled());
		Preview();
	}
}
void VisualToolPath::DoRefresh() {
	split_preview.reset();
	if (!apply || ending || publishing) return;
	if (!dragging) {
		if (gesture) {
			RestoreDraft(std::move(*gesture));
			gesture.reset();
		}
		box = false;
		panel->Enable();
	}
	apply->Disable();
	changes.clear();
	timer.StartOnce(40);
}
std::vector<VisualToolPath::Change> VisualToolPath::Compute(wxString& report) {
	auto core = c->GetCore();
	auto& file = *core.ass;
	auto const& selection = core.selectionController->GetSelectedSet();
	bool split = units->GetSelection() == 1;
	int placement = split ? 0 : method->GetSelection();
	bool arrange = placement == 0;
	bool linked = parent->GeometryLinkingEnabled();
	size_t part = std::max(0, contour->GetSelection());
	double limit = 0, normal = 0;
	if ((!arrange && (!radius->GetValue().ToDouble(&limit) || !std::isfinite(limit) || limit < 0)) ||
		(placement <= 1 && (!offset->GetValue().ToDouble(&normal) || !std::isfinite(normal)))) {
		report = _("Invalid radius or offset.");
		return {};
	}
	pl::Path geometry(path);
	if (!geometry.Count() || part >= geometry.Count() || (arrange && !geometry.Length(part))) {
		report = _("Draw or import a path first.");
		return {};
	}
	if (split && selection.size() != 1) {
		report = _("Select one line to split.");
		return {};
	}
	struct Input {
		AssDialogue *line;
		pl::Inspection info;
	};
	std::vector<Input> inputs;
	size_t count = 0;
	wxString reason;
	bool automatic = false, fixedClip = false, origin = false;
	auto skip = [&](AssDialogue const& line, wxString const& message) {
		if (!reason.empty()) reason += wxS("\n");
		reason += wxString::Format(_("Line %d: %s"), line.Row + 1, message);
	};
	for (auto& line : file.Events) {
		if (!selection.contains(&line)) continue;
		if (split && (!split_preview || split_preview->line_id != line.Id))
			split_preview.emplace(SplitPreview{.line_id = line.Id, .info = pl::Inspect(file, line, true)});
		auto info = split ? split_preview->info : pl::Inspect(file, line, false);
		if (!info.error.empty()) {
			skip(line, to_wx(info.error));
			continue;
		}
		if (!arrange && !info.position) {
			skip(line, _("Snapping requires an explicit position."));
			continue;
		}
		if (split) {
			AssDialogue clean(line);
			SubtitleGridFolding::StripMarkers(file, clean);
			if (info.origin || (linked && info.clip) || !clean.ExtradataIds.get().empty()) {
				skip(line, _("Cannot split this origin, linked clip or metadata."));
				continue;
			}
		}
		if (rotate->GetValue() && info.origin) {
			skip(line, _("Tangent rotation is unavailable with an explicit origin."));
			continue;
		}
		if (linked && !info.position && (info.origin || info.clip)) {
			skip(line, _("Linking a clip or origin requires an explicit position."));
			continue;
		}
		automatic |= !info.position;
		fixedClip |= info.clip && !linked;
		origin |= info.origin;
		count += info.units.size();
		inputs.push_back({.line = &line, .info = std::move(info)});
	}
	double aspect =
		(static_cast<double>(layout_res.X()) * script_res.Y()) / (static_cast<double>(layout_res.Y()) * script_res.X());
	bool natural = split && spacing->GetSelection() != 0;
	bool measured = split && (natural || reference->GetSelection() != 0);
	pl::MeasuredRun const *run = nullptr;
	std::vector<double> distances;
	if (measured && !inputs.empty()) {
		auto& input = inputs.front();
		auto& info = input.info;
		double extra = 0, start = 0;
		if (natural && (!start_offset->GetValue().ToDouble(&start) ||
						(spacing->GetSelection() != 2 && !gap->GetValue().ToDouble(&extra)))) {
			report = _("Invalid spacing.");
			return {};
		}
		AssDialogue clean(*input.line);
		SubtitleGridFolding::StripMarkers(file, clean);
		auto& cache = *split_preview;
		if (cache.original.metrics.empty()) cache.original = pl::MeasureRun(file, clean, info.measurement_units);
		run = &cache.original;
		if (run->error.empty() && spacing->GetSelection() == 3 && !run->texts.empty()) {
			double target = geometry.Length(part) - start - extra * (run->texts.size() - 1);
			if (cache.fitted.metrics.empty() || cache.target != target) {
				cache.fitted = pl::FitWidth(file, clean, cache.original, target);
				cache.target = target;
			}
			run = &cache.fitted;
		}
		if (!run->error.empty()) {
			report = to_wx(run->error);
			return {};
		}
		for (size_t i = 0; i < info.units.size(); ++i)
			if (!info.units[i].empty()) info.units[i] = run->texts[i];
		if (natural) {
			std::vector<double> widths;
			widths.reserve(run->metrics.size());
			for (auto const& m : run->metrics) widths.push_back(m.advance);
			if (order->GetValue()) std::ranges::reverse(widths);
			try {
				distances = pl::Centers(widths, geometry.Length(part), start, extra, spacing->GetSelection() == 2);
			}
			catch (std::invalid_argument const&) {
				report = _("The measured text does not fit. Adjust the path or spacing.");
				return {};
			}
		}
	}
	std::vector<Change> result;
	size_t index = 0;
	size_t cursor = (reverse != order->GetValue()) ? std::numeric_limits<size_t>::max() : 0;
	for (auto const& input : inputs) {
		auto& line = *input.line;
		Change change{.id = line.Id, .source = line.GetEntryData(), .texts = {}};
		for (auto const& text : input.info.units) {
			auto n = order->GetValue() ? count - 1 - index : index;
			++index;
			if (text.empty()) continue;
			std::optional<pl::Hit> hit;
			if (arrange) {
				double ratio = geometry.Closed(part) ? static_cast<double>(n) / count
							   : count == 1          ? .5
													 : static_cast<double>(n) / (count - 1);
				hit = geometry.At(part, natural ? distances.at(n) : ratio * geometry.Length(part), reverse, &cursor);
			}
			else {
				auto anchor = *input.info.position;
				hit = geometry.Project(anchor,
									   placement == 2   ? pl::Axis::X
									   : placement == 3 ? pl::Axis::Y
														: pl::Axis::Nearest,
									   reverse, all->GetValue() ? std::nullopt : std::optional(part));
				if (!hit) {
					skip(line, _("No intersection."));
					continue;
				}
				if (limit && std::hypot(hit->point.x - anchor.x, hit->point.y - anchor.y) > limit) {
					skip(line, _("Outside snap radius."));
					continue;
				}
			}
			auto [x, y] = hit->direction;
			Point p{.x = hit->point.x - normal * y, .y = hit->point.y + normal * x};
			std::optional<double> angle;
			if (rotate->GetValue() && (x || y))
				angle = -std::atan2(y * layout_res.Y() / script_res.Y(), x * layout_res.X() / script_res.X()) * 180 /
						std::numbers::pi;
			AssDialogue unit(static_cast<AssDialogueBase const&>(line));
			if (measured && reference->GetSelection() != 0) {
				auto const& m = run->metrics.at(index - 1);
				unit.Text = text;
				auto pose = pl::Inspect(file, unit, false);
				if (!pose.error.empty() || (!angle && !pose.angle)) {
					report = _("A single rotation is required for layout alignment.");
					return {};
				}
				p = pl::Anchor(p, pose.alignment, m.advance, m.ascent, m.descent, reference->GetSelection() == 2,
							   angle.value_or(pose.angle.value_or(0)), aspect);
			}
			unit.Text = text;
			if (split) SubtitleGridFolding::StripMarkers(file, unit);
			auto placed = pl::Place(file, unit, p, placement == 2, placement == 3, angle, linked, aspect);
			if (!placed.error.empty()) {
				skip(line, to_wx(placed.error));
				change.texts.clear();
				break;
			}
			anchors.push_back(p);
			if (split || placed.text != text) change.texts.push_back(std::move(placed.text));
		}
		if (!change.texts.empty()) result.push_back(std::move(change));
	}
	report = wxString::Format(_("Changed: %d   Skipped or unchanged: %d"), static_cast<int>(result.size()),
							  static_cast<int>(selection.size() - result.size()));
	if (!reason.empty()) report += wxS("\n") + reason;
	if (split)
		report +=
			wxS("\n") + _("Splitting can change kerning and ligatures. Natural spacing requires verified font metrics.");
	if (automatic) report += wxS("\n") + _("Adding positions disables automatic collision handling.");
	if (fixedClip) report += wxS("\n") + _("Fixed clips may hide text.");
	if (origin) report += wxS("\n") + _("Independent origins can affect visible movement.");
	return result;
}
void VisualToolPath::SetStatus(wxString const& report) {
	if (status->GetValue() == report) return;
	status->ChangeValue(report);
	status->ShowPosition(0);
	status->SetToolTip(report);
}

void VisualToolPath::Preview() {
	if (!panel || ending || publishing || !SubtitleRowsReady()) return;
	timer.Stop();
	apply->Disable();
	changes.clear();
	anchors.clear();
	auto core = c->GetCore();
	bool split = units->GetSelection() == 1;
	int placement = split ? 0 : method->GetSelection();
	auto showField = [](wxWindow *item, bool show) {
		item->Show(show);
		item->GetPrevSibling()->Show(show);
	};
	showField(method, !split);
	showField(radius, placement != 0);
	showField(offset, placement <= 1);
	showField(contour, contour->GetCount() > 1);
	all->Show(placement != 0 && contour->GetCount() > 1);
	order->Show(placement == 0);
	showField(spacing, split);
	showField(reference, split);
	showField(start_offset, split && spacing->GetSelection() != 0);
	showField(gap, split && (spacing->GetSelection() == 1 || spacing->GetSelection() == 3));
	if (!dragging) {
		panel->SetMinClientSize(panel->GetSizer()->GetMinSize());
		if (!panel->IsShown()) panel->Fit();
	}
	panel->Layout();

	wxString report;
	try {
		if (revision != core.subsController->GetDocumentRevision() || generation != core.subsController->GetDocumentGeneration())
			split_preview.reset();
		changes = Compute(report);
	}
	catch (std::invalid_argument const&) {
		report = _("Path exceeds the geometry limits.");
	}
	if (!source.empty()) report = source + wxS("\n") + report;
	if (dragging) report = _("Draft") + wxS("\n") + report;
	SetStatus(report);
	revision = core.subsController->GetDocumentRevision();
	generation = core.subsController->GetDocumentGeneration();
	core.videoController->ShowLayoutPreview(changes, split);
	apply->Enable(!dragging && !changes.empty());
	parent->RenderToolFeedback();
}
void VisualToolPath::Apply() {
	if (!apply->IsEnabled() || changes.empty() || dragging || publishing) return;
	auto core = c->GetCore();
	auto& file = *core.ass;
	auto& selection = *core.selectionController;
	auto split = units->GetSelection() == 1;
	wxString report;
	anchors.clear();
	// Revalidate the actual font and document inputs before publishing.
	split_preview.reset();
	if (revision != core.subsController->GetDocumentRevision() ||
		generation != core.subsController->GetDocumentGeneration() || changes != Compute(report)) {
		apply->Disable();
		SetStatus(_("Preview changed. Check the updated positions before applying."));
		DoRefresh();
		return;
	}
	struct Replacement {
		AssDialogue *line;
		decltype(AssDialogue::Text) text;
	};
	std::vector<Replacement> replacements;
	std::vector<std::unique_ptr<AssDialogue>> generated;
	Selection selected;
	AssDialogue *original = nullptr;
	size_t index = 0;
	for (auto& line : file.Events) {
		if (index == changes.size()) break;
		if (line.Id != changes[index].id) continue;
		auto const& change = changes[index++];
		if (!split)
			replacements.push_back({.line = &line, .text = decltype(line.Text)(change.texts.front())});
		else {
			original = &line;
			for (auto const& text : change.texts) {
				auto unit = std::make_unique<AssDialogue>(line);
				unit->Text = text;
				SubtitleGridFolding::StripMarkers(file, *unit);
				selected.insert(unit.get());
				generated.push_back(std::move(unit));
			}
		}
	}
	if (index != changes.size()) return DoRefresh();
	auto old = selection.PrepareSelectionAndActive(selection.GetSelectedSet(), selection.GetActiveLine());
	auto next = split ? selection.PrepareSelectionAndActive(std::move(selected), generated.front().get()) : old;
	auto message = from_wx(_("text on path"));
	publishing = true;
	apply->Disable();
	std::exception_ptr notification_error;
	int commit = -1;
	try {
		for (auto& r : replacements) std::swap(r.line->Text, r.text);
		if (original) {
			original->Comment = true;
			auto it = std::next(file.iterator_to(*original));
			for (auto& unit : generated) file.Events.insert(it, *unit);
		}
		int type = file.PrepareCommit(AssFile::COMMIT_DIAG_FULL | (split ? AssFile::COMMIT_DIAG_ADDREM : 0));
		if (split) selection.InstallSelection(next);
		file.PublishCommit(
			{.message = message, .commit_id = &commit, .single_line = nullptr, .type = type, .changed_lines = {}});
	}
	catch (...) {
		if (core.subsController->GetDocumentRevision() == revision) {
			for (auto& r : replacements) std::swap(r.line->Text, r.text);
			if (original) {
				original->Comment = false;
				for (auto& unit : generated) file.Events.erase(file.iterator_to(*unit));
				file.PrepareCommit(AssFile::COMMIT_DIAG_ADDREM);
				selection.InstallSelection(old);
			}
			publishing = false;
			SetStatus(_("Apply failed. Adjust the layout and try again."));
			return;
		}
		notification_error = std::current_exception();
	}
	// History owns the edit now, even if a document observer threw. Publish the installed selection once.
	for (auto& unit : generated) unit.release();
	Exit();
	if (notification_error) SetStatus(_("Layout applied, but a document notification failed."));
	if (split) selection.PublishSelection(next);
	if (notification_error) std::rethrow_exception(notification_error);
}