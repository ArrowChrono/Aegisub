#include "visual_tool_path.h"
#include "visual_tool_cross.h"
#include "drawing/document.h"
#include <exception>
#include <limits>
#include <ranges>
#include <utility>
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass/document_edit.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "include/aegisub/hotkey.h"
#include <libaegisub/hotkey.h>
#include "include/aegisub/context_ui.h"
#include "libresrc/libresrc.h"
#include "options.h"
#include "project.h"
#include "selection_controller.h"
#include "subs_controller.h"
#include "subs_edit_box.h"
#include "subtitle_grid_folding.h"
#include "utils.h"
#include "ui_services.h"
#include "frame_main.h"
#include "video_controller.h"
#include "video_display.h"
#include "video_overlay_draw_context.h"
#include "video_overlay_helpers.h"
#include <algorithm>
#include <numbers>
#include <cmath>
#include <libaegisub/cajun/reader.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/fs.h>
#include <libaegisub/character_count.h>
#include <libaegisub/io.h>
#include <libaegisub/path.h>
#include <wx/textdlg.h>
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
using vc::Control;
using vc::SamePath;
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
VisualToolPath::VisualToolPath(VideoDisplay *display, agi::Context *context, bool drawing)
	: VisualToolBase(display, context), previous(DetectVisualTool(display)), drawing_mode(drawing) {}
VisualToolPath::~VisualToolPath() {
	lifetime.reset();
	ending = true;
	timer.Stop();
	if (dragging) ReleaseGesture();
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
	return {.path = path, .source = source, .contour = contour->GetSelection(), .reverse = reverse, .pen_handle = pen_handle, .svg = svg, .original_curves = original_curves, .combination = combination, .constraints = constraints, .output = units->GetSelection(), .primitive = primitive, .radius = corner ? corner->GetValue() : wxString{}, .target = drawing_target};
}

void VisualToolPath::RestoreDraft(Snapshot state) {
	drawing_target = std::move(state.target);
	path = std::move(state.path);
	source = std::move(state.source);
	reverse = state.reverse;
	pen_handle = state.pen_handle;
	svg = std::move(state.svg);
	original_curves = std::move(state.original_curves);
	combination = std::move(state.combination);
	constraints = std::move(state.constraints);
	if (drawing_mode) {
		units->SetSelection(state.output);
		primitive = state.primitive;
		corner->ChangeValue(state.radius);
	}
	selected.clear();
	RefreshPath(state.contour);
}

void VisualToolPath::RecordEdit(Snapshot state) {
	auto same_shape = [&] {
		if (!state.primitive || !primitive) return state.primitive.has_value() == primitive.has_value();
		auto const& a = *state.primitive;
		auto const& b = *primitive;
		return a.kind == b.kind && a.width == b.width && a.height == b.height && a.sides == b.sides && std::ranges::equal(a.radii, b.radii, [](Point u, Point v) { return SamePoint(u, v, 0); });
	};
	bool geometry_changed = state.combination != combination || !SamePath(state.path, path);
	if (geometry_changed && original_curves == state.original_curves) original_curves.reset();
	if (state.original_curves == original_curves && state.target == drawing_target && same_shape() && !geometry_changed && state.constraints == constraints && state.svg == svg && state.reverse == reverse && state.source == source) return;
	if (svg && state.svg == svg && geometry_changed) {
		svg.reset();
		if (units->GetSelection() == 6) units->SetSelection(0);
		DoRefresh();
	}
	if (!drawing_mode && constraints.size() != path.commands.size()) constraints.clear();
	if (drawing_mode) {
		using aegisub::drawing::Layer;
		auto layer = combination ? Layer::Group(path, *combination) : Layer(path);
		if (constraints.size() != layer.handles.size()) constraints = layer.handles;
		layer.handles = constraints;
		document.Apply({std::move(layer)});
		state.path = {};
		state.constraints.clear();
	}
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
	auto current = CaptureDraft();
	if (drawing_mode) {
		current.path = {};
		current.constraints.clear();
		if (!(forward ? document.Redo() : document.Undo())) throw std::logic_error("Drawing history out of sync");
	}
	to.push_back(std::move(current));
	auto state = std::move(from.back());
	from.pop_back();
	if (drawing_mode && !document.Layers().empty()) {
		state.path = document.Layers().front().path;
		state.constraints = document.Layers().front().handles;
	}
	RestoreDraft(std::move(state));
}

bool VisualToolPath::ReturnToSource() {
	if (!origin || origin->generation != c->GetCore().subsController->GetDocumentGeneration()) return false;
	if (!dragging && !publishing) Exit();
	return true;
}

void VisualToolPath::Exit() {
	if (ending) return;
	if (previous.tool == SavedVisualTool::None) previous.tool = SavedVisualTool::Cross;
	ending = true;
	timer.Stop();
	apply->Disable();
	parent->CallAfter([this, weak = std::weak_ptr(lifetime)] {
		if (weak.expired() || parent->IsBeingDeleted()) return;
		if (parent->HasDrawingCanvas()) {
			auto *display = parent;
			display->EndDrawingCanvas();
			display->SetTool(std::make_unique<VisualToolCross>(display, c));
			return;
		}
		if (origin && c->GetCore().project->VideoProvider() && origin->generation == c->GetCore().subsController->GetDocumentGeneration()) {
			SwitchEditor(std::nullopt);
			return;
		}
		RestoreVisualTool(parent, c, previous);
	});
}
char const *VisualToolPath::ModeCommand(Mode m, bool drawing) {
	switch (m) {
		case Mode::Drag: return drawing ? "typesetting/vector_drawing/select" : "typesetting/text_on_path/select";
		case Mode::Line: return drawing ? "typesetting/vector_drawing/pen" : "typesetting/text_on_path/line";
		case Mode::Bicubic: return drawing ? "typesetting/vector_drawing/bicubic" : "typesetting/text_on_path/bicubic";
		case Mode::Convert: return drawing ? "typesetting/vector_drawing/convert" : "typesetting/text_on_path/convert";
		case Mode::Insert: return drawing ? "typesetting/vector_drawing/insert" : "typesetting/text_on_path/insert";
		case Mode::Freehand: return drawing ? "typesetting/vector_drawing/freehand" : "typesetting/text_on_path/freehand";
		case Mode::FreehandSmooth: return drawing ? "typesetting/vector_drawing/freehand_smooth" : "typesetting/text_on_path/freehand_smooth";
		case Mode::Move:
			if (drawing) return "typesetting/vector_drawing/shape";
			break;
		case Mode::Remove: break;
	}
	throw std::invalid_argument("Unsupported path tool mode");
}

void VisualToolPath::UpdateTooltips() {
	if (!tools) return;
	auto update = [&](Mode m) {
		int id = base + static_cast<int>(m);
		auto *button = tools->FindById(id);
		if (!button) return;
		auto key = hotkey::get_hotkey_str_first(GetHotkeyContext(), ModeCommand(m, drawing_mode));
		auto help = button->GetLabel();
		if (!key.empty()) help += wxS(" (") + to_wx(key) + wxS(")");
		tools->SetToolShortHelp(id, help);
	};
	for (auto m : modes) update(m);
	if (drawing_mode) update(Mode::Move);
}

void VisualToolPath::SetToolbar(wxToolBar *toolbar) {
	if (!toolbar) return;
	if (tools) tools->Unbind(wxEVT_TOOL, &VisualToolPath::OnSubTool, this);
	tools = toolbar;
	int size = GetVideoUiIconSize(toolbar, OPT_GET("App/Toolbar Icon Size")->GetInt());
	tools->SetToolBitmapSize({size, size});
#define PATH_ICON(name) wxBitmapBundle::FromBitmap(CMD_ICON_GET(visual_vector_clip_##name, wxLayout_Default, size))
	auto add_tool = [&](Mode m, wxString const& label, wxBitmapBundle const& icon) {
		tools->AddCheckTool(base + static_cast<int>(m), label, icon, wxNullBitmap, label);
	};
	add_tool(Mode::Drag, _("Drag"), PATH_ICON(drag));
	add_tool(Mode::Line, drawing_mode ? _("Pen") : _("Line"), PATH_ICON(line));
	if (drawing_mode) add_tool(Mode::Move, _("Shape"), PATH_ICON(move));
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
	UpdateTooltips();
	if (panel) return;
	connections.emplace_back(hotkey::inst->AddHotkeyChangeListener(&VisualToolPath::UpdateTooltips, this));
	parent->Bind(wxEVT_KEY_DOWN, &VisualToolPath::OnCanvasKeyDown, this);
	parent->Bind(wxEVT_CONTEXT_MENU, &VisualToolPath::OnContextMenu, this);
	panel = new wxDialog(wxGetTopLevelParent(parent), wxID_ANY, drawing_mode ? _("Vector Drawing") : _("Text on Path"), wxDefaultPosition, wxDefaultSize,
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
	if (drawing_mode) {
		units = choice(_("Write to"), {_("New drawing line"), _("Replace drawing, pin screen geometry"), _("Replace drawing, keep position tags"), _("Vector clip"), _("Inverse vector clip"), _("Local drawing at caret"), _("SVG layers (new lines)"), _("Replace rectangle clip"), _("New drawing from each vector clip"), _("New drawing from each rectangle clip")});
		contour = choice(_("Contour"), {});
		shape = choice(_("Shape"), {_("Rectangle"), _("Ellipse"), _("Triangle"), _("Polygon"), _("Star")});
		add(new wxStaticText(panel, wxID_ANY, _("Polygon sides or star points")));
		sides = new wxTextCtrl(panel, wxID_ANY, wxS("5"));
		sides->SetName(_("Polygon sides or star points"));
		sides->Disable();
		add(sides);
		add(new wxStaticText(panel, wxID_ANY, _("Corner radius")));
		corner = new wxTextCtrl(panel, wxID_ANY, wxS("0"));
		add(corner);
		corner->Bind(wxEVT_TEXT, [this](wxCommandEvent& event) {
			event.Skip();
			double r;
			if (!IsRectangle() || dragging || !corner->GetValue().ToDouble(&r) || !(r >= 0 && r <= 4194304) || !TryGetBounds(path, bounds)) return;
			auto snapshot = CaptureDraft();
			snapshot.radius = wxString::Format(wxS("%.15g"), primitive->radii[0].x);
			RoundRectangle(r);
			RecordEdit(std::move(snapshot));
			RefreshPath();
		});
		smooth = choice(_("Freehand smoothing"), {_("Medium"), _("Low"), _("High")});
		cap = choice(_("Stroke cap"), {_("Butt"), _("Round"), _("Square")});
		join = choice(_("Stroke join"), {_("Miter"), _("Round"), _("Bevel")});
		snap = new wxCheckBox(panel, wxID_ANY, _("Snapping"));
		add(snap);
		auto targets = new wxButton(panel, wxID_ANY, _("Snap targets..."));
		add(targets);
		targets->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			wxMenu menu;
			auto& geo = snap_settings.geometry;
			std::pair<wxString, bool *> items[] = {
				{_("Canvas edges and center"), &snap_settings.canvas}, {_("Nodes and handles"), &snap_settings.nodes}, {_("10 px grid"), &snap_settings.grid}, {_("Curve extrema"), &geo.extrema}, {_("Intersections"), &geo.intersections}, {_("Tangents from the last pen point"), &geo.tangents}, {_("Inflection points"), &geo.inflections}};
			for (size_t i = 0; i < std::size(items); ++i) menu.AppendCheckItem(base + static_cast<int>(i), items[i].first)->Check(*items[i].second);
			auto weak = std::weak_ptr(lifetime);
			int id = panel->GetPopupMenuSelectionFromUser(menu);
			if (weak.expired() || id < base || id >= base + static_cast<int>(std::size(items))) return;
			bool& value = *items[id - base].second;
			value = !value;
		});
		batch = new wxCheckBox(panel, wxID_ANY, _("Apply to selected lines"));
		add(batch);
		add(new wxStaticText(panel, wxID_ANY, {}));
		svg_source = choice(_("SVG source line"), {_("Keep visible"), _("Comment out"), _("Replace with generated layers")});
	}
	else {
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
	}
	auto history_key = [this](wxKeyEvent& e) {
		if (!HasDraftFocus() || !e.CmdDown() || !OnKeyDown(e)) e.Skip();
	};
	panel->Bind(wxEVT_CHAR_HOOK, history_key);
	status = new wxTextCtrl(panel, wxID_ANY, {}, wxDefaultPosition, panel->FromDIP(wxSize(320, 74)),
							wxTE_MULTILINE | wxTE_READONLY);
	layout->Add(status, 1, wxEXPAND | wxALL, 8);
	if (drawing_mode) {
		retarget = new wxButton(panel, wxID_ANY, _("Preview this draft with the current selection"));
		layout->Add(retarget, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
		retarget->Hide();
		retarget->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			if (dragging || ending || publishing || !SubtitleRowsReady()) return;
			// Only an explicit new preview can authorize the changed document or selection.
			drawing_target.reset();
			Preview();
		});
	}
	auto *row = new wxBoxSizer(wxHORIZONTAL);
	layout->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
	auto button = [&](wxString const& label) {
		auto *b = new wxButton(panel, wxID_ANY, label, wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
		row->Add(b, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
		return b;
	};
	button(_("Import"))->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
		wxMenu menu;
		menu.Append(base, drawing_mode ? _("Vector clip to drawing") : _("Import clipping path"));
		menu.Append(base + 1, _("Import drawing"));
		if (drawing_mode) {
			menu.Append(base + 2, _("Local drawing at caret"));
			menu.Append(base + 3, _("Rectangle clip to drawing"));
		}
		else {
			menu.Append(base + 5, _("Import vector clip"));
			menu.Append(base + 3, _("Import rectangle clip"));
		}
		menu.AppendSeparator();
		menu.Append(base + 4, drawing_mode ? _("Use draft for text on path") : _("Copy path to vector drawing"))->Enable(!path.empty() && !ExtractsClips() && c->GetCore().project->VideoProvider());
		auto weak = std::weak_ptr(lifetime);
		int id = panel->GetPopupMenuSelectionFromUser(menu);
		if (weak.expired() || id == wxID_NONE) return;
		Import(id - base);
	});
	if (drawing_mode) {
		button(_("My presets"))->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Presets(); });
		button(wxS("SVG"))->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
			wxMenu menu;
			for (auto const& label : {_("Import SVG..."), _("Paste SVG"), _("Copy SVG"), _("Export SVG..."), _("Merge layers into one color"), _("Copy clip tag")})
				menu.Append(base + static_cast<int>(menu.GetMenuItemCount()), label);
			auto weak = std::weak_ptr(lifetime);
			int id = panel->GetPopupMenuSelectionFromUser(menu);
			if (!weak.expired() && id != wxID_NONE) SvgAction(id - base);
		});
		button(_("Geometry"))->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ProcessGeometry(); });
	}
	closed = new wxToggleButton(panel, wxID_ANY, _("Closed"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	row->Add(closed, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
	closed->Bind(wxEVT_TOGGLEBUTTON, &VisualToolPath::OnPathAction, this);
	invert = new wxToggleButton(panel, wxID_ANY, _("Reverse"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	row->Add(invert, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 3);
	invert->Bind(wxEVT_TOGGLEBUTTON, &VisualToolPath::OnPathAction, this);
	invert->Show(!drawing_mode);
	clear = button(_("Clear"));
	clear->Bind(wxEVT_BUTTON, &VisualToolPath::OnPathAction, this);
	row = new wxBoxSizer(wxHORIZONTAL);
	layout->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);
	apply = button(_("Apply"));
	apply->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Apply(); });
	button(_("Cancel"))->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Exit(); });
	auto core = c->GetCore();
	if (!drawing_mode) {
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
	}
	panel->Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
		if (e.CanVeto()) e.Veto();
		Exit();
	});
	panel->Bind(wxEVT_CHOICE, [this](wxCommandEvent& e) {
		if (e.GetEventObject() == contour) {
			if (all) all->SetValue(false);
			RefreshPath();
		}
		else if (shape && e.GetEventObject() == shape) {
			custom_shape.reset();
			sides->Enable(shape->GetSelection() >= 3);
			corner->Enable(IsRectangle() || shape->GetSelection() == 0);
			SetSubMode(static_cast<int>(Mode::Move));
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
	if (!SetSubMode(e.GetId() - base)) e.Skip();
}
bool VisualToolPath::SetSubMode(int value) {
	if (!tools || value < 0 || value >= vc::kModeCount ||
		(std::ranges::find(modes, static_cast<Mode>(value)) == std::end(modes) && !(drawing_mode && value == static_cast<int>(Mode::Move)))) return false;
	if (!dragging) {
		mode = static_cast<Mode>(value);
		if (mode != Mode::Line && pen_handle) {
			pen_handle.reset();
			parent->RenderToolFeedback();
		}
		parent->RefreshCursor();
	}
	for (auto m : modes) tools->ToggleTool(base + static_cast<int>(m), m == mode);
	if (drawing_mode) tools->ToggleTool(base + static_cast<int>(Mode::Move), mode == Mode::Move);
	return !dragging;
}
void VisualToolPath::OnPathAction(wxCommandEvent& event) {
	if (ending || dragging) return;
	auto snapshot = CaptureDraft();
	if (event.GetEventObject() == closed) {
		auto [a, b] = Range(path, contour->GetSelection());
		if (b <= a + 1) return;
		primitive.reset();
		if (path.commands[b - 1].verb == PathVerb::Close)
			path.commands.erase(path.commands.begin() + b - 1);
		else
			path.commands.insert(path.commands.begin() + b, PathCommand{.verb = PathVerb::Close});
	}
	else if (event.GetEventObject() == invert)
		reverse = invert->GetValue();
	else if (event.GetEventObject() == clear) {
		primitive.reset();
		combination.reset();
		path.commands.clear();
		drawing_target.reset();
		pen_handle.reset();
		source.clear();
		reverse = false;
	}
	selected.clear();
	RecordEdit(std::move(snapshot));
	RefreshPath();
}
size_t VisualToolPath::LocalCaret() const {
	auto *editor = c->GetUI().subsEditBox;
	auto *line = c->GetCore().selectionController->GetActiveLine();
	if (!editor || !line) throw std::invalid_argument("Caret");
	auto range = editor->GetEditControlCaret();
	if (!range) throw std::invalid_argument("Caret");
	return agi::IndexOfCharacter(line->Text.get(), range->first);
}
void VisualToolPath::ResumeDraft(SuspendedDraft saved) {
	undo = std::move(saved.undo);
	redo = std::move(saved.redo);
	document = std::move(saved.document);
	units->SetSelection(saved.state.output);
	if (drawing_mode) {
		shape->SetSelection(saved.shape);
		custom_shape = std::move(saved.preset);
		sides->ChangeValue(saved.sides);
		sides->Enable(saved.shape >= 3);
		smooth->SetSelection(saved.smooth);
		cap->SetSelection(saved.cap);
		join->SetSelection(saved.join);
		svg_source->SetSelection(saved.svg_source);
		snap->SetValue(saved.snap);
		snap_settings = saved.snap_settings;
		batch->SetValue(saved.batch);
	}
	else {
		method->SetSelection(saved.method);
		spacing->SetSelection(saved.spacing);
		reference->SetSelection(saved.reference);
		all->SetValue(saved.all);
		order->SetValue(saved.order);
		rotate->SetValue(saved.rotate);
		radius->ChangeValue(saved.radius);
		offset->ChangeValue(saved.offset);
		start_offset->ChangeValue(saved.start_offset);
		gap->ChangeValue(saved.gap);
	}
	preview_mode = saved.preview;
	SetSubMode(static_cast<int>(saved.mode));
	RestoreDraft(std::move(saved.state));
	panel->SetSize(saved.inspector);
	selected = std::move(saved.selected);
	parent->RenderToolFeedback();
}

void VisualToolPath::SwitchEditor(std::optional<aegisub::drawing::ReferenceCopy> copy) {
	auto *display = parent;
	auto next = std::make_unique<VisualToolPath>(display, c, !drawing_mode);
	auto *tool = next.get();
	auto saved = std::move(origin);
	if (saved && saved->generation != c->GetCore().subsController->GetDocumentGeneration()) saved.reset();
	if (!saved) {
		next->origin = std::make_unique<SuspendedDraft>();
		auto& draft = *next->origin;
		draft.state = CaptureDraft();
		draft.mode = mode;
		draft.preview = preview_mode;
		draft.inspector = panel->GetScreenRect();
		draft.generation = c->GetCore().subsController->GetDocumentGeneration();
		draft.sent = copy.value().path;
		if (drawing_mode) {
			draft.shape = shape->GetSelection();
			draft.sides = sides->GetValue();
			draft.smooth = smooth->GetSelection();
			draft.cap = cap->GetSelection();
			draft.join = join->GetSelection();
			draft.svg_source = svg_source->GetSelection();
			draft.snap = snap->GetValue();
			draft.snap_settings = snap_settings;
			draft.batch = batch->GetValue();
		}
		else {
			draft.method = method->GetSelection();
			draft.spacing = spacing->GetSelection();
			draft.reference = reference->GetSelection();
			draft.all = all->GetValue();
			draft.order = order->GetValue();
			draft.rotate = rotate->GetValue();
			draft.radius = radius->GetValue();
			draft.offset = offset->GetValue();
			draft.start_offset = start_offset->GetValue();
			draft.gap = gap->GetValue();
		}
		draft.preset = std::move(custom_shape);
		draft.selected = std::move(selected);
		draft.document = std::move(document);
		draft.undo = std::move(undo);
		draft.redo = std::move(redo);
	}
	// SetTool destroys this instance. Use only local values after this point.
	display->SetTool(std::move(next));
	if (saved) {
		// A round trip without geometry edits must retain SVG layers, original
		// conics, live operations and redo history instead of flattening them.
		if (copy && SamePath(copy->path, saved->sent)) copy.reset();
		tool->ResumeDraft(std::move(*saved));
	}
	if (copy) tool->LoadReference(std::move(*copy));
}

void VisualToolPath::LoadReference(aegisub::drawing::ReferenceCopy copy, bool excluded) {
	auto snapshot = CaptureDraft();
	path = std::move(copy.path);
	original_curves.reset();
	primitive.reset();
	combination.reset();
	svg.reset();
	if (drawing_mode && units->GetSelection() == 6) units->SetSelection(0);
	pen_handle.reset();
	constraints.clear();
	selected.clear();
	source = _("Copied reference path");
	if (excluded) source += _(" (extracted excluded contour)");
	if (copy.error > 0) source += wxString::Format(_(" Conic approximation within %.6g px."), copy.error);
	RecordEdit(std::move(snapshot));
	RefreshPath(static_cast<int>(copy.contour));
	SetSubMode(static_cast<int>(Mode::Drag));
}
void VisualToolPath::Import(int action) {
	auto core = c->GetCore();
	auto *line = core.selectionController->GetActiveLine();
	if (!line) return;
	try {
		if (action == 4) {
			if (ExtractsClips() || dragging || publishing || ending) return;
			parent->CallAfter([this, weak = std::weak_ptr(lifetime)] {
				if (weak.expired() || ending || dragging || publishing || !SubtitleRowsReady() || parent->IsBeingDeleted() || !c->GetCore().project->VideoProvider()) return;
				aegisub::drawing::ReferenceCopy copy;
				try {
					auto part = combination ? 0 : std::max(0, contour->GetSelection());
					if (original_curves)
						copy = aegisub::drawing::CopyReference(*original_curves, part);
					else
						copy = aegisub::drawing::CopyReference(svg ? svg->CombinedPath() : OutputPath(), part);
				}
				catch (std::invalid_argument const&) {
					SetStatus(_("Cannot copy this path. Check for empty contours or curves exceeding the geometry limits. The draft is unchanged."));
					return;
				}
				SwitchEditor(std::move(copy));
			});
			return;
		}
		bool inverse = false;
		auto slot = !drawing_mode && action == 0 ? pl::ClipSlot::Automatic : action == 3 ? pl::ClipSlot::Rectangle
																						 : pl::ClipSlot::Vector;
		auto imported = action == 2 ? pl::Imported{.data = pl::LocalDrawing(*core.ass, *line, LocalCaret()), .different = false} : pl::Reference(*core.ass, *line, action == 1, slot, &inverse);
		if (drawing_mode && imported.different) throw std::invalid_argument("Inconsistent drawing");
		auto snapshot = CaptureDraft();
		if (drawing_mode) units->SetSelection(action == 2 ? 5 : action == 1 ? 1
																			: 0);
		path = std::move(imported.data);
		original_curves.reset();
		svg.reset();
		primitive.reset();
		combination.reset();
		constraints.clear();
		drawing_target.reset();
		pen_handle.reset();
		selected.clear();
		reverse = false;
		source = wxString::Format(_("Copied from line %d"), line->Row + 1);
		if (inverse) source += _(" (extracted excluded contour)");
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
bool VisualToolPath::RefreshPath(int choice) {
	if (choice < 0) choice = contour->GetSelection();
	// The choices are ordinal labels. Moving a node can change the selected
	// contour's closure controls without changing any of those labels.
	auto count = static_cast<int>(std::ranges::count(path.commands, PathVerb::MoveTo, &PathCommand::verb));
	if (std::cmp_not_equal(count, contour->GetCount())) {
		contour->Clear();
		for (int i = 1; i <= count; ++i) contour->Append(wxString::Format(wxS("%d"), i));
	}
	if (count > 0) {
		choice = std::clamp(choice, 0, count - 1);
		if (choice != contour->GetSelection()) contour->SetSelection(choice);
	}
	auto [a, b] = Range(path, contour->GetSelection());
	closed->Enable(b > a + 1);
	closed->SetValue(b > a && path.commands[b - 1].verb == PathVerb::Close);
	invert->Enable(!path.empty());
	invert->SetValue(reverse);
	clear->Enable(!path.empty());
	return Preview();
}
std::vector<vc::Feature> VisualToolPath::Features() const {
	auto result = vc::MakeFeatures(path);
	if (drawing_mode && mode == Mode::Line && contour) {
		// HitTest breaks ties in favor of the last handle. The first cubic's
		// outgoing control can coincide with the open contour's closing target.
		auto [first, end] = Range(path, contour->GetSelection());
		if (end > first + 1 && path.commands[end - 1].verb != PathVerb::Close) {
			auto start = std::ranges::find(result, first, &vc::Feature::curve_index);
			if (start != result.end()) std::rotate(start, start + 1, result.end());
		}
	}
	for (auto& f : result) {
		f.position = FromScriptCoords(f.position);
		f.selected = selected.contains({f.curve_index, f.point});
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
	return vc::HitSegment(screen, pointer, 12);
}
void VisualToolPath::OnContextMenu(wxContextMenuEvent& event) {
	if (ending || dragging || !SubtitleRowsReady()) return;
	if (ExtractsClips() || event.GetPosition() == wxDefaultPosition || path.empty() || video_res.X() <= 0 || video_res.Y() <= 0) {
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
	if (!vc::EditSegment(path, hit.command, hit.parameter, operation)) return;
	primitive.reset();
	selected.clear();
	RefreshPath();
}
void VisualToolPath::RemovePoint(size_t i, int point) {
	auto& cmds = path.commands;
	auto removing_contour = combination && i < cmds.size() && cmds[i].verb == PathVerb::MoveTo &&
							(i + 1 == cmds.size() || cmds[i + 1].verb == PathVerb::MoveTo || cmds[i + 1].verb == PathVerb::Close);
	if (!vc::RemovePoint(path, i, point)) return;
	primitive.reset();
	if (removing_contour) {
		auto index = std::count_if(cmds.begin(), cmds.begin() + i, [](auto const& cmd) { return cmd.verb == PathVerb::MoveTo; });
		combination->erase(combination->begin() + std::max<std::ptrdiff_t>(0, index - 1));
		if (combination->empty()) combination.reset();
	}
}

void VisualToolPath::SvgAction(int command) try {
	namespace draw = aegisub::drawing;
	auto weak = std::weak_ptr(lifetime);
	auto filter = from_wx(_("SVG files (*.svg)|*.svg"));
	if (command == 5) {
		if (!path.empty()) SetClipboard(std::string(units->GetSelection() == 4 ? "\\iclip(" : "\\clip(") + SerializeAssFilled(OutputPath()) + ")");
		return;
	}
	if (command == 2 || command == 3) {
		if (path.empty()) return;
		auto text = svg ? draw::ExportSvg(svg->layers) : draw::ExportSvg(std::array{draw::SvgLayer{.path = OutputPath(), .color = {}}});
		if (command == 2) return SetClipboard(text);
		auto file = c->RequestSaveFile({.title = from_wx(_("Export SVG")), .option_name = {}, .default_filename = "drawing.svg", .default_extension = ".svg", .wildcard = filter, .default_path = {}});
		if (weak.expired() || file.empty()) return;
		agi::io::SaveWith(file, [&](std::ostream& out) { out << text; }, true);
		return;
	}
	std::shared_ptr<draw::SvgDocument const> loaded;
	if (command == 4) {
		if (!svg) return SetStatus(_("Import SVG layers first."));
		loaded = svg;
	}
	else {
		std::string xml;
		if (command == 1)
			xml = GetClipboard();
		else {
			auto file = c->RequestOpenFile({.title = from_wx(_("Import SVG")), .option_name = {}, .default_filename = {}, .default_extension = ".svg", .wildcard = filter, .default_path = {}});
			if (weak.expired() || file.empty()) return;
			auto size = agi::fs::Size(file);
			if (size > draw::SvgLimits{}.max_bytes) return SetStatus(_("SVG exceeds the input limit."));
			xml.resize(static_cast<size_t>(size));
			auto input = agi::io::OpenInputFileStream(file, std::ios::binary);
			if (!input.read(xml.data(), static_cast<std::streamsize>(size))) return SetStatus(_("Cannot read SVG file."));
		}
		loaded = std::make_shared<draw::SvgDocument const>(draw::ImportSvg(xml));
	}
	if (loaded->layers.empty()) return SetStatus(_("No visible SVG layers."));
	PathData combined;
	if (command == 4) {
		std::vector<PathData> operands;
		for (auto const& layer : loaded->layers) operands.push_back(layer.path);
		combined = draw::Combine(operands, draw::Operation::Union);
	}
	else
		combined = loaded->CombinedPath();
	double error = 0;
	auto editable = draw::EditablePath(combined, error);
	auto snapshot = CaptureDraft();
	path = std::move(editable);
	primitive.reset();
	combination.reset();
	constraints.clear();
	svg = command == 4 ? nullptr : loaded;
	original_curves = !svg && error > 0 ? std::make_shared<PathData const>(std::move(combined)) : nullptr;
	units->SetSelection(svg ? 6 : 0);
	selected.clear();
	pen_handle.reset();
	drawing_target.reset();
	source = wxString::Format(_("%d SVG layers. Editing nodes expands the drawing into one path."), static_cast<int>(loaded->layers.size()));
	if (error > 0) source += wxString::Format(_(" Conic approximation within %.6g px."), error);
	RecordEdit(std::move(snapshot));
	RefreshPath(0);
}
catch (agi::Exception const& e) {
	SetStatus(to_wx(e.GetMessage()));
}
catch (std::exception const& e) {
	SetStatus(to_wx(std::string(e.what())));
}
void VisualToolPath::Presets() try {
	auto filename = config::path->Decode("?user/drawing-presets.json");
	json::Object entries;
	if (agi::fs::FileExists(filename)) {
		json::UnknownElement root;
		json::Reader::Read(root, *agi::io::Open(filename));
		entries = std::move(static_cast<json::Object&>(root));
	}
	wxMenu menu;
	menu.Append(base, _("Save as preset..."));
	auto load = [](json::UnknownElement const& value) {
		auto const& entry = static_cast<json::Object const&>(value);
		return aegisub::drawing::ReadPreset(entry);
	};
	int id = base + 1;
	for (auto const& [name, value] : entries) {
		auto preview = aegisub::drawing::ExportSvg(std::array{aegisub::drawing::SvgLayer{.path = load(value).path, .color = agi::Color(48, 132, 202)}});
		auto *sub = new wxMenu;
		sub->Append(id++, _("Place"));
		sub->Append(id++, _("Replace draft"));
		sub->Append(id++, _("Rename..."));
		sub->Append(id++, _("Delete"));
		menu.AppendSubMenu(sub, to_wx(name))->SetBitmap(wxBitmapBundle::FromSVG(reinterpret_cast<wxByte const *>(preview.data()), preview.size(), {24, 24}));
	}
	auto weak = std::weak_ptr(lifetime);
	int action = panel->GetPopupMenuSelectionFromUser(menu);
	if (weak.expired() || action == wxID_NONE) return;
	std::string old_name;
	json::Object data;
	if (action == base) {
		auto output = OutputPath();
		if (output.empty()) {
			auto core = c->GetCore();
			auto *line = core.selectionController->GetActiveLine();
			if (!line) return;
			auto imported = pl::Reference(*core.ass, *line, true);
			if (imported.different) return SetStatus(_("The renderers disagree about the drawing."));
			output = std::move(imported.data);
		}
		data = aegisub::drawing::SavePreset(output, primitive);
	}
	else {
		auto it = std::next(entries.begin(), (action - base - 1) / 4);
		old_name = it->first;
		auto operation = (action - base - 1) % 4;
		if (operation < 2) {
			auto preset = load(it->second);
			auto show_parameters = [&] {
				if (!preset.shape) return;
				shape->SetSelection(static_cast<int>(preset.shape->kind));
				corner->Enable(IsRectangle() || shape->GetSelection() == 0);
				sides->ChangeValue(wxString::Format(wxS("%d"), preset.shape->sides));
				sides->Enable(shape->GetSelection() >= 3);
				if (preset.shape->kind == aegisub::drawing::ShapeKind::Rectangle) corner->ChangeValue(wxString::Format(wxS("%.15g"), preset.shape->radii[0].x));
			};
			if (operation == 1) {
				Rect b;
				if (!TryGetBounds(path, b)) return SetStatus(_("Select a draft to replace."));
				auto snapshot = CaptureDraft();
				path = TransformPath(std::move(preset.path), {.dx = b.x, .dy = b.y});
				primitive = preset.shape;
				custom_shape.reset();
				show_parameters();
				combination.reset();
				constraints.clear();
				selected.clear();
				RecordEdit(std::move(snapshot));
				RefreshPath(0);
				return;
			}
			show_parameters();
			custom_shape = std::move(preset);
			SetSubMode(static_cast<int>(Mode::Move));
			SetStatus(to_wx(old_name));
			return;
		}
		data = std::move(static_cast<json::Object&>(it->second));
		entries.erase(it);
	}
	if (action == base || (action - base - 1) % 4 == 2) {
		auto name = from_wx(wxGetTextFromUser(_("Preset name"), _("My presets"), to_wx(old_name), panel));
		if (weak.expired() || name.empty()) return;
		if (entries.contains(name)) return SetStatus(_("A preset with this name already exists."));
		entries[name] = std::move(data);
	}
	agi::io::SaveWith(filename, [&](std::ostream& out) { agi::JsonWriter::Write(entries, out); });
	SetStatus(_("Preset library updated."));
}
catch (agi::Exception const& e) {
	SetStatus(to_wx(e.GetMessage()));
}
catch (std::exception const&) {
	SetStatus(_("Cannot read or save the preset library."));
}
VisualToolPath::PathData VisualToolPath::OutputPath() {
	if (!combination) return path;
	if (live_group) return live_group->Evaluate(path, *combination);
	return aegisub::drawing::Layer::Group(path, *combination).Evaluate();
}
void VisualToolPath::ProcessGeometry() {
	if (path.empty()) return;
	wxMenu menu;
	for (auto const& label : {_("Union"), _("Subtract"), _("Intersect"), _("Exclude"), _("Stroke to path..."), _("Offset..."), _("Simplify fill"), _("Mirror horizontally"), _("Rotate 90 degrees"), _("Expand to path"), _("Swap subtraction order"), _("Ungroup"), _("Reverse selected contour"), _("Round line corners..."), _("Keep area outside contour"), _("Reduce polyline points...")}) menu.Append(base + static_cast<int>(menu.GetMenuItemCount()), label);
	auto weak = std::weak_ptr(lifetime);
	auto saved = combination;
	int selected_contour = contour->GetSelection();
	constexpr int per_contour = 16;
	if (saved && selected_contour > 0) {
		auto *choices = new wxMenu;
		int id = base + per_contour;
		for (auto const& label : {_("Union"), _("Subtract"), _("Intersect"), _("Exclude")}) choices->AppendRadioItem(id++, label);
		choices->Check(base + per_contour + static_cast<int>(saved->at(selected_contour - 1)), true);
		menu.AppendSubMenu(choices, _("Operation for selected contour"));
	}
	auto operations = [saved, selected_contour, count = contour->GetCount()](int index) {
		auto next = saved;
		if (index >= 0 && index < 4 && count >= 2)
			next.emplace(count - 1, static_cast<Operation>(index));
		else if (next && selected_contour > 0 && index >= per_contour && index < per_contour + 4)
			next->at(selected_contour - 1) = static_cast<Operation>(index - per_contour);
		return next;
	};
	menu.Bind(wxEVT_MENU_HIGHLIGHT, [this, weak, operations](wxMenuEvent& e) {
		e.Skip();
		if (weak.expired() || contour->GetCount() < 2 || svg) return;
		int index = e.GetMenuId() - base;
		auto next = operations(index);
		if (combination == next) return;
		combination = next;
		Preview();
		apply->Disable();
	});
	auto op = panel->GetPopupMenuSelectionFromUser(menu) - base;
	if (weak.expired()) return;
	if (combination != saved) {
		combination = saved;
		Preview();
	}
	if (op < 0) return;
	auto snapshot = CaptureDraft();
	PathData result;
	try {
		if (op < 4 || op == 10 || op == 11 || (op >= per_contour && op < per_contour + 4)) {
			auto next = combination;
			if (op == 11)
				next.reset();
			else if (op == 10) {
				if (!combination || !std::ranges::all_of(*combination, [](Operation value) { return value == Operation::Difference; })) return SetStatus(_("Choose subtraction first."));
				auto [a, b] = Range(path, 0);
				std::rotate(path.commands.begin() + a, path.commands.begin() + b, path.commands.end());
				constraints.clear();
			}
			else {
				if (contour->GetCount() < 2) return SetStatus(_("Add a second contour first."));
				next = operations(op);
			}
			combination = next;
			if (combination && OutputPath().empty()) {
				RestoreDraft(std::move(snapshot));
				return SetStatus(_("The result is empty. The draft is unchanged."));
			}
			selected.clear();
			RecordEdit(std::move(snapshot));
			RefreshPath(op >= per_contour ? selected_contour : 0);
			return;
		}
		if (op == 12) {
			primitive.reset();
			path = aegisub::drawing::ReverseContour(path, contour->GetSelection());
			constraints.clear();
			selected.clear();
			RecordEdit(std::move(snapshot));
			RefreshPath();
			return;
		}
		if (op == 9)
			result = OutputPath();
		else if (combination)
			return SetStatus(_("Expand the group before processing its outline."));
		else if (op == 15) {
			double tolerance;
			auto value = wxGetTextFromUser(_("Maximum deviation in script pixels"), _("Reduce polyline points"), wxS("0.5"), panel);
			if (weak.expired() || !value.ToDouble(&tolerance)) return;
			result = aegisub::drawing::SimplifyPolyline(path, tolerance);
		}
		else if (op == 13) {
			double r;
			auto value = wxGetTextFromUser(_("Corner radius"), _("Geometry"), corner->GetValue(), panel);
			if (weak.expired() || !value.ToDouble(&r)) return;
			result = aegisub::drawing::RoundCorners(path, r);
		}
		else if (op == 14) {
			auto canvas = aegisub::drawing::MakeShape({.width = script_res.X(), .height = script_res.Y()});
			result = aegisub::drawing::Combine({canvas, path}, Operation::Difference);
		}
		else if (op <= 5) {
			double amount = 0;
			auto input = wxGetTextFromUser(op == 4 ? _("Stroke width") : _("Offset distance"), _("Geometry"), wxS("2"), panel);
			if (weak.expired() || !input.ToDouble(&amount)) return;
			result = op == 4 ? aegisub::drawing::Stroke(path, amount, cap->GetSelection(), join->GetSelection()) : aegisub::drawing::Offset(path, amount);
		}
		else if (op == 6)
			result = aegisub::drawing::SimplifyFill(path, false);
		else {
			Rect b;
			if (!TryGetBounds(path, b)) return;
			double x = b.x + b.width / 2, y = b.y + b.height / 2;
			result = TransformPath(path, op == 7 ? Matrix3x2{.m11 = -1, .dx = 2 * x} : Matrix3x2{.m11 = 0, .m12 = 1, .m21 = -1, .m22 = 0, .dx = x + y, .dy = y - x});
		}
		if (result.empty()) return SetStatus(_("The result is empty. The draft is unchanged."));
		double error = 0;
		path = aegisub::drawing::EditablePath(result, error);
		original_curves = error > 0 ? std::make_shared<PathData const>(std::move(result)) : nullptr;
		if (error > 0) source = wxString::Format(_("Conic approximation within %.6g px."), error);
		primitive.reset();
		combination.reset();
		constraints.clear();
		selected.clear();
		RecordEdit(std::move(snapshot));
		RefreshPath(0);
	}
	catch (std::invalid_argument const&) {
		RestoreDraft(std::move(snapshot));
		SetStatus(_("Cannot process this geometry."));
	}
}
VisualToolPath::Point VisualToolPath::Snap(Point p, std::optional<size_t> append_at) {
	snap_guide.reset();
	if (!snap || !snap->GetValue() || (placing_shape && shift_down)) return p;
	// A shape under construction must not attract its own next update.
	auto const& reference = gesture && placing_shape ? gesture->path : path;
	std::optional<Point> anchor;
	if (append_at && *append_at && mode == Mode::Line && !shift_down && !pen_handle) anchor = End(path.commands[*append_at - 1]);
	vc::NodeSelection const none;
	snap_guide = vc::SnapTarget(reference, Display(p), video_res / script_res, script_res, snap_settings, append_at ? none : selected, anchor);
	if (!snap_guide) return p;
	auto target = snap_guide->position;
	snap_guide->position = FromScriptCoords(target);
	return Script(target);
}
void VisualToolPath::RoundRectangle(double radius) {
	aegisub::drawing::Shape preset{.width = bounds.width, .height = bounds.height};
	preset.radii.fill({.x = radius, .y = radius});
	auto data = ParseAss(SerializeAssFilled(aegisub::drawing::MakeShape(preset)));
	primitive = preset;
	path = TransformPath(std::move(data), {.dx = bounds.x, .dy = bounds.y});
	selected.clear();
}
void VisualToolPath::PlaceShape() {
	auto from = Snap(Script(ToScriptCoords(drag_start)));
	auto to = Snap(Script(ToScriptCoords(mouse_pos)));
	aegisub::drawing::Shape preset{.kind = static_cast<aegisub::drawing::ShapeKind>(shape->GetSelection())};
	if ((mouse_pos - drag_start).SquareLen() > 9) {
		if (shift_down) {
			snap_guide.reset();
			double side = std::max(std::abs(to.x - from.x), std::abs(to.y - from.y));
			to = {.x = from.x + std::copysign(side, to.x - from.x), .y = from.y + std::copysign(side, to.y - from.y)};
		}
		if (alt_down) from = {.x = 2 * from.x - to.x, .y = 2 * from.y - to.y};
		preset.width = std::max(1., std::abs(from.x - to.x));
		preset.height = std::max(1., std::abs(from.y - to.y));
		from = {.x = std::min(from.x, to.x), .y = std::min(from.y, to.y)};
	}
	bool resize = (mouse_pos - drag_start).SquareLen() > 9;
	if (custom_shape) {
		Rect b;
		if (!TryGetBounds(custom_shape->path, b) || !(b.width > 0 && b.height > 0)) throw std::invalid_argument("Preset bounds");
		if (!custom_shape->shape) {
			path = TransformPath(custom_shape->path, {.m11 = resize ? preset.width / b.width : 1, .m22 = resize ? preset.height / b.height : 1, .dx = from.x, .dy = from.y});
			return;
		}
		auto saved = *custom_shape->shape;
		if (resize) {
			saved.width = preset.width;
			saved.height = preset.height;
		}
		preset = saved;
	}
	if (preset.kind == aegisub::drawing::ShapeKind::Rectangle && std::ranges::all_of(preset.radii, [&](Point p) { return p.x == p.y && p.x == preset.radii[0].x; })) {
		double r;
		if (!corner->GetValue().ToDouble(&r) || !(r >= 0 && r <= 4194304)) throw std::invalid_argument("Radius");
		preset.radii.fill({.x = r, .y = r});
	}
	if (preset.kind == aegisub::drawing::ShapeKind::Polygon || preset.kind == aegisub::drawing::ShapeKind::Star) {
		long count = 0;
		if (!sides->GetValue().ToLong(&count) || count < 3 || count > 1024) throw std::invalid_argument("Polygon sides");
		preset.sides = static_cast<int>(count);
	}
	auto local = ParseAss(SerializeAssFilled(aegisub::drawing::MakeShape(preset)));
	Rect tight;
	if (!TryGetBounds(local, tight)) throw std::invalid_argument("Empty shape");
	path = TransformPath(std::move(local), {.dx = from.x - tight.x, .dy = from.y - tight.y});
	if (gesture ? gesture->path.empty() : contour->GetCount() == 0) primitive = preset;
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
	grip = Grip::None;
	if (drawing_mode && mode == Mode::Drag && TryGetBounds(path, bounds) && bounds.width > 0 && bounds.height > 0) {
		auto top = FromScriptCoords(Display({.x = bounds.x, .y = bounds.y}));
		auto bottom = FromScriptCoords(Display({.x = bounds.x + bounds.width, .y = bounds.y + bounds.height}));
		if ((mouse_pos - bottom - Vector2D(10, 10)).SquareLen() <= 36)
			grip = Grip::Scale;
		else if ((mouse_pos - top - Vector2D((bottom.X() - top.X()) / 2, -16.f)).SquareLen() <= 36)
			grip = Grip::Rotate;
		else if (IsRectangle() && (mouse_pos - top - Vector2D(12, 12)).SquareLen() <= 36)
			grip = Grip::Radius;
	}
	auto [a, b] = Range(path, contour->GetSelection());
	bool is_closed = b > a && cmds[b - 1].verb == PathVerb::Close;
	box = false;
	selection_start = selected;
	pressed.reset();
	drag_start = mouse_pos;
	placing_shape = drawing_mode && mode == Mode::Move;
	pen_drag = drawing_mode && mode == Mode::Line && !pick;
	if (drawing_mode && mode == Mode::Line && pick && handles[*pick].curve_index == a && b > a + 1 && !is_closed) {
		primitive.reset();
		cmds.insert(cmds.begin() + b, PathCommand{.verb = PathVerb::Close});
		pen_handle.reset();
		selected.clear();
		RefreshPath();
		return;
	}
	auto segment = drawing_mode && mode == Mode::Drag && !pick && grip == Grip::None && cmds.size() > 1 ? SegmentAt(mouse_pos) : std::optional<pl::Hit>{};
	if (grip != Grip::None)
		selected.clear();
	else if (placing_shape) {
		primitive.reset();
		PlaceShape();
		selected.clear();
		source.clear();
	}
	else if (mode == Mode::Drag || (pick && (mode == Mode::Line || mode == Mode::Bicubic))) {
		if (pick) {
			auto& h = handles[*pick];
			auto part = std::count_if(cmds.begin(), cmds.begin() + h.curve_index + 1, [](auto const& cmd) {
				return cmd.verb == PathVerb::MoveTo;
			});
			contour->SetSelection(static_cast<int>(part) - 1);
			pressed = Handle{h.curve_index, h.point};
			selected = vc::ClickSelection(selection_start, *pressed, ctrl_down, true);
		}
		else if (segment) {
			selected.clear();
			auto hit = segment;
			size_t first = 0, last = cmds.size();
			if (ctrl_down && cmds[hit->command].verb == PathVerb::CubicTo) {
				selected.emplace(hit->command, 1);
				selected.emplace(hit->command, 2);
				last = 0;
			}
			else if (combination) {
				first = hit->command;
				while (first && cmds[first].verb != PathVerb::MoveTo) --first;
				last = first + 1;
				while (last < cmds.size() && cmds[last].verb != PathVerb::MoveTo) ++last;
			}
			for (auto const& h : handles)
				if (h.curve_index >= first && h.curve_index < last) selected.emplace(h.curve_index, h.point);
		}
		else {
			box = true;
			additive_box = ctrl_down || alt_down;
			if (!additive_box) selected.clear();
		}
	}
	else {
		selected.clear();
		p = Snap(p, b - is_closed);
		if (mode == Mode::Freehand || mode == Mode::FreehandSmooth) {
			primitive.reset();
			combination.reset();
			cmds = {{.verb = PathVerb::MoveTo, .p1 = p}};
			source.clear();
		}
		else if (cmds.empty()) {
			cmds.push_back({.verb = PathVerb::MoveTo, .p1 = p});
			selected.insert({cmds.size() - 1, 0});
		}
		else {
			primitive.reset();
			size_t at = b - is_closed;
			bool cubic = mode == Mode::Bicubic;
			auto last = End(cmds[at - 1]);
			if (drawing_mode && mode == Mode::Line && shift_down) {
				double angle = std::round(std::atan2(p.y - last.y, p.x - last.x) * 4 / std::numbers::pi) * std::numbers::pi / 4;
				double length = std::hypot(p.x - last.x, p.y - last.y);
				snap_guide.reset();
				p = {.x = last.x + length * std::cos(angle), .y = last.y + length * std::sin(angle)};
			}
			vc::AppendAt(path, at, mode, p);
			selected.insert({at, cubic ? 3 : 1});
		}
	}
	if (pen_drag) {
		pen_handle.reset();
	}
	before = path;
	if (combination && !box && mode == Mode::Drag) live_group.emplace();
	dragging = true;
	apply->Disable();
	panel->Disable();
}
void VisualToolPath::Update(bool final) {
	auto& cmds = path.commands;
	if (grip != Grip::None) {
		auto delta = Script((mouse_pos - drag_start) * script_res / video_res);
		Point center{.x = bounds.x + bounds.width / 2, .y = bounds.y + bounds.height / 2};
		if (grip == Grip::Radius) {
			double initial = 0;
			if (!gesture->radius.ToDouble(&initial)) initial = 0;
			double r = std::clamp(initial + delta.x, 0., std::min(bounds.width, bounds.height) / 2);
			corner->ChangeValue(wxString::Format(wxS("%.15g"), r));
			RoundRectangle(r);
		}
		else if (grip == Grip::Scale) {
			auto origin = alt_down ? center : Point{.x = bounds.x, .y = bounds.y};
			double x = std::max(.001, 1 + delta.x * (alt_down ? 2 : 1) / bounds.width);
			double y = std::max(.001, 1 + delta.y * (alt_down ? 2 : 1) / bounds.height);
			if (shift_down) x = y = std::abs(x - 1) > std::abs(y - 1) ? x : y;
			path = TransformPath(before, {.m11 = x, .m22 = y, .dx = origin.x * (1 - x), .dy = origin.y * (1 - y)});
			if (gesture->primitive) {
				primitive = gesture->primitive;
				primitive->width *= x;
				primitive->height *= y;
				for (auto& radius_point : primitive->radii) {
					radius_point.x *= x;
					radius_point.y *= y;
				}
				if (IsRectangle()) corner->ChangeValue(wxString::Format(wxS("%.15g"), primitive->radii[0].x));
			}
		}
		else {
			auto angle = [&](Vector2D pos) {
				auto p = Script(ToScriptCoords(pos));
				return std::atan2(p.y - center.y, p.x - center.x);
			};
			double a = angle(mouse_pos) - angle(drag_start);
			if (shift_down) a = std::round(a * 4 / std::numbers::pi) * std::numbers::pi / 4;
			double cs = std::cos(a), sn = std::sin(a);
			path = TransformPath(before, {.m11 = cs, .m12 = sn, .m21 = -sn, .m22 = cs, .dx = center.x * (1 - cs) + center.y * sn, .dy = center.y * (1 - cs) - center.x * sn});
			primitive.reset();
		}
	}
	else if (placing_shape) {
		PlaceShape();
		auto const& prior = final ? before : gesture->path;
		path.commands.insert(path.commands.begin(), prior.commands.begin(), prior.commands.end());
		if (combination) {
			auto count = std::ranges::count(path.commands, PathVerb::MoveTo, &PathCommand::verb);
			combination->resize(count - 1, combination->back());
		}
	}
	else if (pen_drag && !selected.empty()) {
		primitive.reset();
		size_t i = selected.begin()->first;
		auto end = End(before.commands[i]);
		auto d = Script((mouse_pos - drag_start) * script_res / video_res);
		if (shift_down) {
			double angle = std::round(std::atan2(d.y, d.x) * 4 / std::numbers::pi) * std::numbers::pi / 4;
			double length = std::hypot(d.x, d.y);
			d = {.x = length * std::cos(angle), .y = length * std::sin(angle)};
		}
		bool curve = (mouse_pos - drag_start).SquareLen() > 9;
		// The previous anchor's outgoing control stays fixed while this one follows the drag.
		auto const& previous_handle = gesture->pen_handle;
		if (i != 0 && (curve || previous_handle)) {
			cmds[i] = {.verb = PathVerb::CubicTo, .p1 = previous_handle.value_or(End(cmds[i - 1])), .p2 = {.x = end.x - d.x, .y = end.y - d.y}, .p3 = end};
		}
		else {
			cmds[i] = before.commands[i];
		}
		if (curve) {
			pen_handle = Point{.x = end.x + d.x, .y = end.y + d.y};
		}
		else {
			pen_handle.reset();
		}
		if (final) {
			selected.clear();
		}
	}
	else if (box) {
		selected = vc::BoxSelection(Features(), drag_start, mouse_pos, additive_box ? selection_start : vc::NodeSelection{});
	}
	else if (mode == Mode::Freehand || mode == Mode::FreehandSmooth) {
		auto delta = FromScriptCoords(Display(End(cmds.back()))) - mouse_pos;
		vc::SampleFreehand(path, Script(ToScriptCoords(mouse_pos)), delta.SquareLen(), vc::FreehandSampling::Workbench, final);
		if (final && mode == Mode::FreehandSmooth) {
			double tension = !smooth || smooth->GetSelection() == 0 ? 6 : smooth->GetSelection() == 1 ? 12
																									  : 4;
			if (drawing_mode) {
				double tolerance = std::min(script_res.X() / video_res.X(), script_res.Y() / video_res.Y());
				path = aegisub::drawing::SimplifyPolyline(path, tolerance);
			}
			path = aegisub::drawing::SmoothPolyline(path, tension);
		}
	}
	else {
		auto delta = mouse_pos - drag_start;
		if (shift_down && pressed) delta = delta.SingleAxis();
		auto d = delta * script_res / video_res;
		if (pressed && !d.SquareLen()) {
			path = before;
			constraints = gesture->constraints;
			primitive = gesture->primitive;
			if (final) selected = vc::ClickSelection(selection_start, *pressed, ctrl_down, false);
		}
		if (primitive && !selected.empty() && selected.size() != Features().size() && d.SquareLen() > 0) primitive.reset();
		if (!pressed || d.SquareLen()) {
			for (auto [i, n] : selected) {
				auto p = Control(before.commands.at(i), n);
				Point target{.x = p.x + d.X(), .y = p.y + d.Y()};
				if (selected.size() == 1) {
					if (!shift_down || !pressed) target = Snap(target);
					if (!constraints.empty() && n <= 2 && cmds[i].verb == PathVerb::CubicTo) path = before;
					if (drawing_mode && constraints.size() != cmds.size()) constraints = aegisub::drawing::Layer(before).handles;
					vc::MoveNode(path, constraints, {i, n}, target, alt_down);
				}
				else
					Control(cmds.at(i), n) = target;
			}
		}
	}
	if (final) {
		// Keep the pre-drag snapshot available if evaluating a live group fails.
		if (combination) (void)OutputPath();
		dragging = false;
		box = false;
		panel->Enable();
		ReleaseGesture();
		if (placing_shape || mode == Mode::Freehand || mode == Mode::FreehandSmooth) SetSubMode(static_cast<int>(Mode::Drag));
	}
	else if (!drawing_mode && !timer.IsRunning())
		timer.StartOnce(32);
}
bool VisualToolPath::InterruptGesture(bool release_capture) {
	if (!dragging) return false;
	live_motion_pending = false;
	live_group.reset();
	CancelInteraction(release_capture);
	timer.Stop();
	box = false;
	panel->Enable();
	auto snapshot = std::move(gesture.value());
	gesture.reset();
	RestoreDraft(std::move(snapshot));
	selected = selection_start;
	parent->RenderToolFeedback();
	return true;
}
void VisualToolPath::OnMouseEvent(wxMouseEvent& e) {
	if (ExtractsClips() && !dragging) return;
	// A layout change can synthesize a hover during capture. It must not
	// overwrite the drag position or present an outline without its fill.
	if (dragging && e.Moving()) return;
	if (ending || !panel || !SubtitleRowsReady() || video_res.X() <= 0 || video_res.Y() <= 0) return;
	auto pos = e.GetPosition();
	snap_guide.reset();
	mouse_pos = e.Leaving() && !dragging ? Vector2D() : Vector2D(pos.x, pos.y);
	ctrl_down = e.CmdDown();
	shift_down = e.ShiftDown();
	alt_down = e.AltDown();
	if (e.LeftDClick() && !dragging) {
		auto handles = Features();
		if (auto pick = vc::HitTest(handles, mouse_pos, handle_radius)) {
			auto const& h = handles[*pick];
			auto i = h.curve_index;
			auto snapshot = CaptureDraft();
			if (vc::CycleConstraint(path, constraints, {i, h.point})) {
				using Constraint = aegisub::drawing::Handle;
				auto constraint = constraints[i];
				RecordEdit(std::move(snapshot));
				SetStatus(constraint == Constraint::Corner ? _("Corner") : constraint == Constraint::Smooth ? _("Smooth")
																											: _("Symmetric"));
			}
		}
	}
	else if (e.LeftDown() && !dragging) {
		parent->SetFocus();
		auto snapshot = CaptureDraft();
		try {
			Start();
			if (dragging) {
				gesture = std::move(snapshot);
				CaptureGesture();
			}
			else
				RecordEdit(std::move(snapshot));
		}
		catch (std::invalid_argument const& error) {
			RestoreDraft(std::move(snapshot));
			SetStatus(std::string_view(error.what()) == "Polygon sides" ? _("Enter a side count from 3 to 1024.") : _("Path exceeds the geometry limits."));
		}
	}
	else if (dragging && (e.LeftUp() || e.LeftIsDown())) {
		if (!live_group || e.LeftUp()) {
			UpdateGesture(e.LeftUp());
			return;
		}
		// A blocked swap can leave several moves queued. Only operand drags
		// use absolute offsets from the start, so freehand samples stay intact.
		if (!live_motion_pending) {
			live_motion_pending = true;
			parent->CallAfter([this, weak = std::weak_ptr(lifetime)] {
				if (weak.expired() || !std::exchange(live_motion_pending, false)) return;
				if (!ending && live_group && dragging && SubtitleRowsReady()) UpdateGesture(false);
			});
		}
		return;
	}
	parent->RenderToolFeedback();
}

void VisualToolPath::UpdateGesture(bool final) {
	try {
		if (final && placing_shape) before = gesture->path;
		live_motion_pending = false;
		Update(final);
		if (final) {
			auto snapshot = std::move(gesture.value());
			gesture.reset();
			RecordEdit(std::move(snapshot));
			// Reuse the evaluated geometry but always validate the final projection.
			bool requested = RefreshPath();
			if (live_group) {
				live_group.reset();
				if (requested) return;
			}
		}
		else if (drawing_mode && !box && Preview()) {
			return;
		}
	}
	catch (std::invalid_argument const&) {
		InterruptGesture(true);
		SetStatus(_("Path exceeds the geometry limits."));
	}
	// Wireframe and unchanged (e.g. rounded) geometry have no packet to wait for.
	parent->RenderToolFeedback();
}

// Some canvas key events reach wxEVT_KEY_DOWN without a preceding char hook.
void VisualToolPath::OnCanvasKeyDown(wxKeyEvent& e) {
	if (ending || !SubtitleRowsReady() || !parent->DispatchToolKey(e)) e.Skip();
}

bool VisualToolPath::OnKeyDown(wxKeyEvent& e) {
	int key = e.GetKeyCode();
	if (drawing_mode && key == 'V' && e.CmdDown() && !e.AltDown() && !dragging && HasDraftFocus()) {
		SvgAction(1);
		return true;
	}
	if (key == WXK_ESCAPE && !e.HasModifiers()) {
		if (InterruptGesture(true)) return true;
		Exit();
		return true;
	}
	if (e.CmdDown() && !e.AltDown() && (key == 'Z' || key == 'Y')) {
		StepHistory(key == 'Y' || e.ShiftDown());
		return true;
	}
	return false;
}

void VisualToolPath::DeleteSelection() {
	if (ending || dragging || publishing || selected.empty() || ExtractsClips() || !SubtitleRowsReady() || wxWindow::FindFocus() != parent) return;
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
}
void VisualToolPath::DrawOverlay(VideoOverlayDrawContext& target) {
	if (!panel || !contour || ExtractsClips()) return;
	auto const& colors = Palette();
	auto show = [&](Point p) {
		return FromScriptCoords(Display(p));
	};
	auto features = Features();
	std::optional<pl::Hit> hover;
	if (mouse_pos) {
		if (auto hit = vc::HitTest(features, mouse_pos, handle_radius))
			features[*hit].active = true;
		else if (!dragging && drawing_mode && mode == Mode::Line && !shift_down && snap->GetValue()) {
			auto [first, end] = Range(path, contour->GetSelection());
			if (end > first && path.commands[end - 1].verb == PathVerb::Close) --end;
			Snap(Script(ToScriptCoords(mouse_pos)), end);
			if (snap_guide) vc::DrawSnap(target, *snap_guide, video_res, colors.highlight_secondary, video_pos);
		}
		else if (!dragging && (mode == Mode::Insert || mode == Mode::Convert)) {
			try {
				hover = SegmentAt(mouse_pos);
			}
			catch (std::invalid_argument const&) {
				// Keep oversized drafts visible. The edit handler reports the geometry limit.
				hover.reset();
			}
		}
	}
	int part = -1;
	int const current = contour->GetSelection();
	Point first{}, last{};
	std::vector<float> lines;
	auto line = [&](Vector2D a, Vector2D b) { lines.insert(lines.end(), {a.X(), a.Y(), b.X(), b.Y()}); };
	auto flush = [&] {
		if (lines.empty()) return;
		target.DrawLines(2, lines.data(), lines.size() / 2);
		lines.clear();
	};
	auto closing_edge = [&] {
		flush();
		if (drawing_mode && part >= 0 && !SamePoint(last, first))
			video_overlay_helpers::DrawDashedLine(target, show(last), show(first), 6);
	};
	for (size_t index = 0; index < path.commands.size(); ++index) {
		auto const& cmd = path.commands[index];
		if (cmd.verb == PathVerb::MoveTo) {
			closing_edge();
			++part;
			first = last = cmd.p1;
			continue;
		}
		bool highlight = hover && hover->command == index;
		if (highlight) flush();
		if (lines.empty()) target.SetLineColour(highlight ? colors.highlight_secondary : part == current ? colors.highlight_primary
																										 : colors.primary,
												.9f, 2);
		auto end = cmd.verb == PathVerb::Close ? first : End(cmd);
		auto start = show(last);
		bool cubic = cmd.verb == PathVerb::CubicTo;
		int steps = cubic ? 64 : 1;
		if (cubic) {
			flush();
			video_overlay_helpers::DrawDashedLine(target, start, show(cmd.p1), 6);
			video_overlay_helpers::DrawDashedLine(target, show(cmd.p2), show(end), 6);
		}
		for (int j = 1; j <= steps; ++j) {
			auto next = show(cubic ? pl::Split({last, cmd.p1, cmd.p2, end}, static_cast<double>(j) / steps).first[3] : end);
			line(start, next);
			if (j == (steps + 1) / 2 && (next - start).SquareLen() > .01) {
				auto mid = (start + next) * .5f;
				auto v = (next - start) * ((reverse ? -7.f : 7.f) / std::sqrt((next - start).SquareLen()));
				auto n = Vector2D(-v.Y(), v.X()) * .5f;
				line(mid, mid - v + n);
				line(mid, mid - v - n);
			}
			start = next;
		}
		if (highlight) flush();
		last = end;
	}
	closing_edge();
	if (hover && mode == Mode::Insert) vc::DrawInsertMarker(target, Display(hover->point), colors.primary);
	// The outgoing handle is only a guide until the next segment consumes it.
	if (drawing_mode && mode == Mode::Line && pen_handle && !path.empty()) {
		auto [begin, end] = Range(path, std::max(0, current));
		if (end > begin && path.commands[end - 1].verb == PathVerb::Close) {
			--end;
		}
		if (end > begin) {
			auto const anchor = show(End(path.commands[end - 1]));
			auto const tip = show(*pen_handle);
			bool const active = dragging && pen_drag;
			target.SetLineColour(colors.highlight_secondary, 1.F, active ? 2 : 1);
			target.DrawLine(anchor, tip);
			target.SetLineColour(colors.primary, 1.F, 1);
			target.SetFillColour(colors.highlight_secondary, active ? 1.F : .7F);
			target.DrawRectangle(tip - 4, tip + 4);
		}
	}
	vc::DrawHandles(target, features, colors.primary, colors.highlight_primary, colors.highlight_secondary);
	target.SetLineColour(colors.highlight_secondary, 1.f, 1);
	target.SetFillColour(colors.highlight_secondary, .4f);
	for (auto p : anchors) target.DrawCircle(show(p), 4);
	Rect b;
	if (drawing_mode && mode == Mode::Drag && TryGetBounds(path, b) && b.width > 0 && b.height > 0) {
		auto top = show({.x = b.x, .y = b.y});
		auto bottom = show({.x = b.x + b.width, .y = b.y + b.height});
		target.DrawRectangle(bottom + 6, bottom + 14);
		target.DrawCircle(top + Vector2D((bottom.X() - top.X()) / 2, -16.f), 5);
		if (IsRectangle()) target.DrawCircle(top + Vector2D(12, 12), 5);
	}
	if (dragging && snap_guide) vc::DrawSnap(target, *snap_guide, video_res, colors.highlight_secondary, video_pos);
	if (box) {
		target.SetLineColour(colors.primary, .5f, 2);
		vc::DrawSelectionBox(target, drag_start, mouse_pos);
	}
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
			live_motion_pending = false;
			live_group.reset();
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
	if (drawing_mode) {
		auto *line = core.selectionController->GetActiveLine();
		bool extract = ExtractsClips();
		if (!line || (!extract && path.empty())) {
			report = _("Draw a shape or import a path.");
			return {};
		}
		if (!drawing_target) {
			auto target = std::make_shared<DrawingTarget>();
			target->id = line->Id;
			target->source = line->GetEntryData();
			for (auto *item : selection) target->selection.push_back(item->Id);
			target->generation = core.subsController->GetDocumentGeneration();
			target->revision = core.subsController->GetDocumentRevision();
			drawing_target = std::move(target);
		}
		if (line->Id != drawing_target->id || line->GetEntryData() != drawing_target->source || !std::ranges::equal(drawing_target->selection, selection, {}, std::identity{}, [](auto *item) { return item->Id; }) || drawing_target->generation != core.subsController->GetDocumentGeneration() || drawing_target->revision != core.subsController->GetDocumentRevision()) {
			report = _("The source or selection changed. Check the target and preview again before applying.");
			retarget->Show();
			return {};
		}
		int target = units->GetSelection();
		auto output = extract ? PathData{} : OutputPath();
		if (!extract && output.empty()) {
			report = _("The group has no filled area.");
			return {};
		}
		double rounding_error = 0;
		bool multi = batch->GetValue() && selection.size() > 1;
		if (multi && target == 5) {
			report = _("Local editing requires one selected line.");
			return {};
		}
		std::vector<Change> result;
		for (auto& row : file.Events) {
			if (multi ? !selection.contains(&row) : &row != line) continue;
			try {
				std::string text;
				switch (target) {
					case 6: {
						if (!svg || svg->layers.empty() || multi || row.Layer > std::numeric_limits<int>::max() - static_cast<int>(svg->layers.size())) {
							report = _("Import SVG layers and choose one source line.");
							return {};
						}
						Rect box;
						if (!TryGetBounds(path, box)) return {};
						Change change{.id = row.Id, .source = row.GetEntryData(), .texts = {}, .stack_layers = true};
						for (auto const& layer : svg->layers) change.texts.push_back(pl::NewDrawing(file, row, layer.path, Point{.x = box.x, .y = box.y}, &layer.color, &rounding_error));
						result.push_back(std::move(change));
						continue;
					}
					case 8:
					case 9: {
						auto own = pl::Reference(file, row, false, target == 8 ? pl::ClipSlot::Vector : pl::ClipSlot::Rectangle);
						if (own.different) throw std::invalid_argument(from_wx(_("The renderers disagree about the clip.")));
						text = pl::NewDrawing(file, row, own.data, {}, nullptr, &rounding_error);
						break;
					}
					case 0:
						text = dragging && combination ? pl::PreviewLiveDrawing(file, row, output) : pl::NewDrawing(file, row, output, {}, nullptr, &rounding_error);
						break;
					case 1:
					case 2: text = pl::ReplaceDrawing(file, row, output, target == 1); break;
					case 3:
					case 4: text = pl::SetVectorClip(row, output, target == 4); break;
					case 7: text = pl::SetRectangleClip(row, output); break;
					case 5: text = pl::ReplaceLocalDrawing(file, row, LocalCaret(), output); break;
					default: throw std::logic_error("Unknown drawing target");
				}
				result.push_back({.id = row.Id, .source = row.GetEntryData(), .texts = {std::move(text)}});
			}
			catch (std::invalid_argument const& error) {
				report = wxString::Format(_("Line %d cannot be written. %s"), row.Row + 1, to_wx(std::string(error.what())));
				return {};
			}
		}
		report = multi ? wxString::Format(_("%d lines - %s"), static_cast<int>(result.size()), units->GetStringSelection()) : wxString::Format(_("Line %d - %s"), line->Row + 1, units->GetStringSelection());
		if (rounding_error > 0) report += wxString::Format(_(" New drawing level 1, maximum coordinate rounding %.6g px."), rounding_error);
		if (target == 3 || target == 4) report += _(" Existing vector clips keep their polarity and scale.");
		return result;
	}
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
			if (dragging && cache.target != target && run->texts.size() >= 100) {
				report = _("Release to fit the text to the new length.");
				return {};
			}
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

bool VisualToolPath::ExtractsClips() const {
	return drawing_mode && units && (units->GetSelection() == 8 || units->GetSelection() == 9);
}
bool VisualToolPath::RetainSource() const {
	return drawing_mode && !(units->GetSelection() == 6 && svg_source->GetSelection() != 0);
}
bool VisualToolPath::GeneratesRows() const {
	int output = units->GetSelection();
	return drawing_mode ? output == 0 || output == 6 || output == 8 || output == 9 : output == 1;
}
bool VisualToolPath::Preview() {
	if (!panel || ending || publishing || !SubtitleRowsReady()) return false;
	timer.Stop();
	apply->Disable();
	changes.clear();
	anchors.clear();
	auto core = c->GetCore();
	bool split = GeneratesRows();
	bool const live_drag = dragging && combination.has_value();
	if (drawing_mode && !live_drag) {
		retarget->Hide();
		svg_source->Enable(units->GetSelection() == 6);
		corner->Enable(IsRectangle() || shape->GetSelection() == 0);
	}
	if (!drawing_mode) {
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
	}
	if (!dragging && !live_group) {
		panel->SetMinClientSize(panel->GetSizer()->GetMinSize());
		if (!panel->IsShown()) panel->Fit();
	}
	if (!live_drag && !live_group) panel->Layout();

	wxString report;
	try {
		if (revision != core.subsController->GetDocumentRevision() || generation != core.subsController->GetDocumentGeneration())
			split_preview.reset();
		changes = Compute(report);
	}
	catch (std::invalid_argument const&) {
		report = _("Path exceeds the geometry limits.");
	}
	Rect box;
	bool extraction = ExtractsClips();
	if (drawing_mode && !live_drag && !extraction && TryGetBounds(path, box)) report += wxString::Format(_("  Size %.2f x %.2f px"), box.width, box.height);
	if (!extraction && combination) report = _("Live group. Drag a contour to move an operand.") + wxS("\n") + report;
	if (!extraction && !source.empty()) report = source + wxS("\n") + report;
	if (dragging) report = _("Draft") + wxS("\n") + report;
	SetStatus(report);
	if (retarget && retarget->IsShown()) {
		panel->SetMinClientSize(panel->GetSizer()->GetMinSize());
		panel->Layout();
	}
	revision = core.subsController->GetDocumentRevision();
	generation = core.subsController->GetDocumentGeneration();
	auto visible = std::span<Change const>(changes);
	std::vector<Change> shaded;
	if (drawing_mode && !extraction && preview_mode == PreviewMode::Wire)
		visible = {};
	else if (drawing_mode && preview_mode == PreviewMode::Shaded) {
		shaded = changes;
		for (auto& change : shaded)
			for (auto& text : change.texts) text = pl::ShadedPreview(std::move(text));
		visible = shaded;
	}
	bool requested = false;
	bool blocked = false;
	if (parent->HasDrawingCanvas()) {
		auto *line = core.selectionController->GetActiveLine();
		auto preview = VideoController::LayoutPreviewCopy(*core.ass, visible, split, RetainSource());
		parent->DrawVirtualPreview(*preview, line ? line->Start.GetMillisecond() : 0);
	}
	else {
		requested = core.videoController->ShowLayoutPreview(visible, split, RetainSource());
		blocked = !visible.empty() && !core.videoController->HasLayoutPreview();
		if (blocked) SetStatus(_("Another tool is previewing subtitles."));
	}
	if (live_drag) changes.clear();
	apply->Enable(!blocked && !dragging && !changes.empty());
	return requested;
}
void VisualToolPath::Apply() {
	if (!apply->IsEnabled() || changes.empty() || dragging || publishing) return;
	auto core = c->GetCore();
	auto& file = *core.ass;
	auto& selection = *core.selectionController;
	auto split = GeneratesRows();
	bool retain_source = RetainSource();
	bool replace_source = drawing_mode && units->GetSelection() == 6 && svg_source->GetSelection() == 2;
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
	std::vector<AssDialogue *> originals;
	size_t index = 0;
	for (auto& line : file.Events) {
		if (index == changes.size()) break;
		if (line.Id != changes[index].id) continue;
		auto const& change = changes[index++];
		if (!split)
			replacements.push_back({.line = &line, .text = decltype(line.Text)(change.texts.front())});
		else {

			int layer = 0;
			for (auto const& text : change.texts) {
				auto unit = std::make_unique<AssDialogue>(line);
				unit->Text = text;
				if (change.stack_layers) unit->Layer += layer++;
				SubtitleGridFolding::StripMarkers(file, *unit);
				selected.insert(unit.get());
				originals.push_back(&line);
				generated.push_back(std::move(unit));
			}
		}
	}
	if (index != changes.size()) return DoRefresh();
	auto old = selection.PrepareSelectionAndActive(selection.GetSelectedSet(), selection.GetActiveLine());
	auto next = split ? selection.PrepareSelectionAndActive(std::move(selected), generated.front().get()) : old;
	auto message = from_wx(drawing_mode ? _("vector drawing") : _("text on path"));
	std::optional<aegisub::ass::FoldRollback> folds;
	if (replace_source) folds.emplace(file);
	publishing = true;
	apply->Disable();
	std::exception_ptr notification_error;
	int commit = -1;
	// Keep the displaced row alive until both document and selection observers have run.
	std::unique_ptr<AssDialogue> retired;
	try {
		for (auto& r : replacements) std::swap(r.line->Text, r.text);
		for (size_t i = generated.size(); i-- > 0;) {
			auto *original = originals[i];
			if (!retain_source && !replace_source) original->Comment = true;
			file.Events.insert(std::next(file.iterator_to(*original)), *generated[i]);
		}
		if (replace_source) {
			// Layer output is restricted to one source. Its first generated row marks the rollback position.
			file.Events.erase(file.iterator_to(*originals.front()));
			retired.reset(originals.front());
		}
		int type = file.PrepareCommit(AssFile::COMMIT_DIAG_FULL | (split ? AssFile::COMMIT_DIAG_ADDREM : 0));
		if (split) selection.InstallSelection(next);
		file.PublishCommit(
			{.message = message, .commit_id = &commit, .single_line = nullptr, .type = type, .changed_lines = {}});
	}
	catch (...) {
		if (core.subsController->GetDocumentRevision() == revision) {
			for (auto& r : replacements) std::swap(r.line->Text, r.text);
			if (!originals.empty()) {
				if (retired) {
					file.Events.insert(file.iterator_to(*generated.front()), *retired);
					retired.release();
				}
				else if (!retain_source)
					for (auto *original : originals) original->Comment = false;
				for (auto& unit : generated) file.Events.erase(file.iterator_to(*unit));
				if (folds)
					folds->Restore(file);
				else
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