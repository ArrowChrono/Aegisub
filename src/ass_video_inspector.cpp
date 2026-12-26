#include "ass_video_inspector.h"
#include "ass/workspace.h"
#include "ass_diagnostics.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_language_options.h"
#include "dialog_manager.h"
#include "subs_edit_box.h"
#include "ass_time_projection.h"
#include "compat.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "perf_trace.h"
#include "project.h"
#include "selection_controller.h"
#include "ass_language_actions.h"
#include "video_controller.h"
#include "video_display.h"
#include "video_frame_wx.h"
#include "video_overlay_draw_context.h"

#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <wx/app.h>
#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/display.h>
#include <wx/listctrl.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <tuple>

void PlaceAssDialogBesideVideo(wxDialog& dialog, agi::Context& context) {
	auto video = context.GetUI().videoDisplay;
	if (!video || !video->IsShownOnScreen()) return;
	auto screen = wxDisplay::GetFromWindow(video);
	if (screen == wxNOT_FOUND) return;
	auto area = wxDisplay(screen).GetClientArea();
	auto rect = video->GetScreenRect();
	auto size = dialog.GetSize();
	int gap = dialog.FromDIP(8);
	if (size.y > area.height || size.x > area.width) return;
	int y = std::clamp(rect.y, area.y, area.y + area.height - size.y);
	if (rect.GetRight() + gap + size.x <= area.GetRight())
		dialog.Move(rect.GetRight() + gap, y);
	else if (rect.x - gap - size.x >= area.x)
		dialog.Move(rect.x - gap - size.x, y);
	else if (rect.GetBottom() + gap + size.y <= area.GetBottom())
		dialog.Move(std::clamp(rect.x, area.x, area.x + area.width - size.x), rect.GetBottom() + gap);
}

namespace {
using namespace aegisub::ass;
using Clock = std::chrono::steady_clock;
constexpr auto output_mode = AssTimeOutputMode::LegacyRounding;

struct Geometry {
	std::optional<Anchor> anchor;
	std::optional<ClipRectangle> clip;
	std::string label;
	bool candidate;

	void Draw(VideoOverlayDrawContext& dc, VisualGuideViewport const& viewport, wxSize canvas) const {
		auto colour = candidate ? agi::Color(255, 192, 48) : agi::Color(40, 230, 255);
		dc.SetLineColour(colour, 1, 2);
		dc.SetFillColour(colour, 0);
		auto map = [&](double x, double y) { return VisualGuideToCanvas({.x = x, .y = y}, viewport); };
		auto mark = [&](Vector2D p) {
			if (!VisibleGuidePoint(p, viewport, canvas.x, canvas.y)) return;
			VideoOverlayTextStyle style{.colour = colour};
			auto size = dc.MeasureText(label, style);
			int x = static_cast<int>(p.X()), y = static_cast<int>(p.Y());
			x += x + 9 + size.width <= canvas.x ? 9 : -size.width - 9;
			y += candidate ? 9 : -size.height - 9;
			dc.DrawText(label, std::clamp(x, 0, std::max(0, canvas.x - size.width)), std::clamp(y, 0, std::max(0, canvas.y - size.height)), style);
		};
		if (clip) {
			auto [x1, y1, x2, y2] = clip->coordinates;
			auto a = map(x1, y1), b = map(x2, y2);
			if (!std::isfinite(a.X()) || !std::isfinite(a.Y()) || !std::isfinite(b.X()) || !std::isfinite(b.Y())) return;
			dc.DrawRectangle(a, b);
			if (!anchor) mark(a);
		}
		if (anchor) {
			auto p = map(anchor->x, anchor->y);
			if (!std::isfinite(p.X()) || !std::isfinite(p.Y())) return;
			if (candidate)
				dc.DrawCircle(p, 8);
			else {
				dc.DrawLine(p - Vector2D(10, 0), p + Vector2D(10, 0));
				dc.DrawLine(p - Vector2D(0, 10), p + Vector2D(0, 10));
			}
			mark(p);
		}
	}
};

wxString DescribeModel(Evaluation const& line, size_t byte) {
	wxString text = TargetName(line.target);
	if (auto hover = HoverAt(line, byte, HoverPosition::SourceByte)) {
		auto span = hover->tree->Tags().at(hover->node).span;
		text += wxS("   ") + SourceFragment(line.tree->Source(), span);
		if (hover->consumed != span) text += wxString::Format(_("\nRead as  %s"), SourceFragment(line.tree->Source(), hover->consumed));
		text += FormatLanguageWrites(*hover);
		if (hover->impact.state != ValueState::Known || (hover->impact.time_dependent && !line.relative_ms))
			text += _("\nThe effect is only partially known.");
		for (auto const& range : hover->impact.ranges) {
			text += wxS("\n") + SourceFragment(line.tree->Source(), range.text) + wxS("   ") + FieldLabel(range.field, false);
			if (range.coverage == Coverage::Point) text += _(" (sample only)");
			if (range.coverage == Coverage::Unresolved) text += _(" (unresolved)");
			if (range.start_cs && range.end_cs) text += wxString::Format(wxS("   %.12g - %.12g cs"), *range.start_cs, *range.end_cs);
			if (range.field == field::Karaoke && line.relative_ms) {
				auto sample = line.Sample(range.text.start, field::Karaoke);
				if (sample && sample->value.number) text += wxString::Format(wxS("   %.3g"), *sample->value.number);
			}
		}
	}
	if (auto p = line.position) {
		auto span = line.tree->Tags().at(p->source).span;
		text += wxString::Format(_("\nEffective anchor (%.12g, %.12g) from %s"), p->x, p->y, SourceFragment(line.tree->Source(), span));
	}
	else if (!line.runs.empty()) {
		auto p = line.Explain(line.runs.front().text.start, field::Position);
		text += _("\nNo reliable anchor.");
		if (p && p->value.reason == "missing_time") text += wxS(" ") + _("Needs video time");
	}
	if (auto rect = line.RectangleClip()) {
		auto [l, t, r, b] = rect->coordinates;
		text += wxString::Format(rect->inverse ? _("\nKeep outside (%.12g, %.12g, %.12g, %.12g)") : _("\nKeep inside (%.12g, %.12g, %.12g, %.12g)"), l, t, r, b);
	}
	return text;
}

wxString Observed(FrameDiff const& result) {
	auto text = wxString::Format(_("%zu changed pixels"), result.changed_pixels);
	if (auto b = result.bounds) text += wxString::Format(wxS("   [%d, %d) x [%d, %d)"), b->left, b->right, b->top, b->bottom);
	return text;
}

class PicturePanel final : public wxPanel {
	agi::Context& context;
	wxWeakRef<AssLanguageActions> editor;
	wxWeakRef<VideoDisplay> display;
	std::optional<SubtitlePresentation> frame;
	uint64_t owner = 0, generation = 0;
	std::stop_source stop;
	std::vector<agi::signal::Connection> connections;
	wxTextCtrl *model;
	wxStaticText *evidence;
	wxButton *sample, *jump;
	wxStaticBitmap *original, *candidate;
	std::optional<VideoSubtitleCandidate> edit;
	bool expired = false;
	bool same_anchor = false;

	struct PendingJump {
		uint64_t document;
		int64_t revision;
		int id, target;
		std::string source;
		std::vector<Target> targets;
		std::pair<int, int> output;
		std::shared_ptr<TransientFontSet const> fonts;
		VisualGuideViewport viewport;
		wxSize canvas;
	};
	std::optional<PendingJump> waiting;
	agi::signal::Connection presented, viewport_changed;
	bool own_seek = false;
	size_t source_byte = 0;

	[[nodiscard]] bool JumpCurrent() const {
		if (!waiting || expired || !editor || editor->IsBeingDeleted() || !display || display->IsBeingDeleted()
			|| display.get() != context.GetUI().videoDisplay || GetParent()->IsBeingDeleted() || !IsShownOnScreen()) return false;
		auto const& request = *waiting;
		auto state = editor->LanguageState();
		auto *row = context.selectionController->GetActiveLine();
		auto const& fps = context.project->Timecodes();
		return state.document == request.document && state.revision == request.revision && row && row->Id == request.id
			&& row->Text.get() == request.source && editor->HasLanguageSource(state.document, row->Id, request.source)
			&& GetAssDialogueTimesForOutput(row->Start, row->End, output_mode, &fps) == request.output
			&& SelectedLanguageTargets().Models() == request.targets && context.ass->GetTransientFonts() == request.fonts
			&& display->GetClientSize() == request.canvas && display->GetVisualGuideViewport() == request.viewport;
	}
	void Jump() {
		if (!Current() || context.videoController->IsPlaying()) return Expire();
		auto *row = context.selectionController->GetActiveLine();
		auto state = editor->LanguageState();
		if (!row || !editor->HasLanguageSource(state.document, row->Id, row->Text.get())) return Expire();
		auto output = GetAssDialogueTimesForOutput(row->Start, row->End, output_mode, &context.project->Timecodes());
		int target = context.videoController->FrameAtTime(output.first, agi::vfr::START);
		PendingJump request{.document = state.document, .revision = state.revision, .id = row->Id, .target = target,
			.source = row->Text.get(), .targets = SelectedLanguageTargets().Models(), .output = output,
			.fonts = frame->fonts, .viewport = frame->viewport, .canvas = frame->canvas};
		Clear();
		jump->Disable();
		waiting = std::move(request);
		// Cache hits can present inside JumpToFrame. Defer drawing until the swap callback unwinds.
		presented = display->AddFramePresentedListener([this, token = generation, target](int number) {
			if (number != target || token != generation || !waiting) return;
			CallAfter([this, token] {
				if (token != generation || !waiting || IsBeingDeleted()) return;
				if (!JumpCurrent()) return Expire();
				auto shown = display->PresentedSubtitle();
				if (!shown || shown->packet.frame_number != waiting->target || !display->StillPresented(*shown)
					|| shown->packet.time < waiting->output.first || shown->packet.time >= waiting->output.second) return Expire();
				EventCapture capture(*context.ass);
				ShowSource(source_byte, capture);
			});
		});
		{
			own_seek = true;
			auto reset = agi::make_scope_exit([this] { own_seek = false; });
			context.videoController->JumpToFrame(target);
		}
		if (waiting && context.videoController->GetFrameN() != target) Expire();
	}

	void DisableSample() {
		// Otherwise disabling the focused button can advance focus to OK.
		if (sample->HasFocus()) {
			if (auto *cancel = GetParent()->FindWindow(wxID_CANCEL)) {
				cancel->SetFocus();
			}
		}
		sample->Disable();
	}
	void Clear() {
		waiting.reset();
		presented.Disconnect();
		stop.request_stop();
		++generation;
		if (display && !display->IsBeingDeleted()) display->ClearSubtitleGeometry(owner);
		owner = 0;
		frame.reset();
		edit.reset();
		same_anchor = false;
		DisableSample();
		original->SetBitmap(wxNullBitmap);
		candidate->SetBitmap(wxNullBitmap);
		evidence->SetLabel(_("Model only. No matching frame sampled."));
	}
	void Expire() {
		if (expired) return;
		expired = true;
		Clear();
		jump->Disable();
		model->ChangeValue(_("The source or frame changed. Open a new preview."));
	}
	[[nodiscard]] bool Current() const {
		return !expired && editor && !editor->IsBeingDeleted() && display && !display->IsBeingDeleted() && frame && display->StillPresented(*frame);
	}
	void Sample() {
		if (!Current()) return Expire();
		DisableSample();
		stop = std::stop_source{};
		auto done = [view = wxWeakRef<PicturePanel>(this), token = ++generation](VideoSubtitleSample const& result) {
			if (!view || view->IsBeingDeleted() || token != view->generation || !view->Current()) return;
			if (!result.original || !result.original_observation) {
				view->evidence->SetLabel(_("Model only. No matching frame sampled."));
				return;
			}
			auto show = [](wxStaticBitmap *image, VideoFrame const& input) {
				auto bitmap = GetImage(input);
				if (!bitmap.IsOk()) return false;
				auto size = image->FromDIP(wxSize(250, 125));
				double scale = std::min(static_cast<double>(size.x) / bitmap.GetWidth(), static_cast<double>(size.y) / bitmap.GetHeight());
				auto scaled = bitmap.Scale(std::max(1, static_cast<int>(bitmap.GetWidth() * scale)), std::max(1, static_cast<int>(bitmap.GetHeight() * scale)));
				if (!scaled.IsOk()) return false;
				wxBitmap preview(scaled);
				if (!preview.IsOk()) return false;
				image->SetBitmap(preview);
				return true;
			};
			bool paired = view->edit && result.candidate && result.candidate_observation;
			if (!show(view->original, *result.original) || (paired && !show(view->candidate, *result.candidate))) {
				view->original->SetBitmap(wxNullBitmap);
				view->candidate->SetBitmap(wxNullBitmap);
				view->evidence->SetLabel(_("Invalid subtitle sample image."));
				view->Layout();
				return;
			}
			auto const& observed = *result.original_observation;
			auto label = wxString::Format(_("Independent libass sample at %d ms. Original  %s"), result.video_ms, Observed(observed));
			if (paired) {
				label += wxS("\n") + _("Candidate") + wxS("  ") + Observed(*result.candidate_observation);
				if (result.matching_pixels == true)
					label += wxS("\n") + _("The two sampled frames have identical BGR pixels.");
				else if (result.matching_pixels == false && view->same_anchor)
					label += wxS("\n") + _("The sampled pixels differ despite an unchanged model anchor.");
			}
			view->evidence->SetLabel(label);
			view->Layout();
		};
		if (context.videoController->RequestSubtitleSample(frame->packet, edit, stop.get_token(), std::move(done)))
			evidence->SetLabel(_("Sampling the paused frame..."));
		else
			evidence->SetLabel(_("No isolated sample is available for this frame or renderer."));
	}

	public:
	PicturePanel(wxDialog& parent, wxSizer& layout, agi::Context& c, AssLanguageActions& control, bool comparison)
		: wxPanel(&parent), context(c), editor(&control) {
		auto root = new wxBoxSizer(wxVERTICAL);
		model = new wxTextCtrl(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(590, comparison ? 90 : 240)), wxTE_MULTILINE | wxTE_READONLY);
		root->Add(model, 1, wxEXPAND);
		auto buttons = new wxBoxSizer(wxHORIZONTAL);
		sample = new wxButton(this, wxID_ANY, _("Sample paused frame"));
		buttons->Add(sample);
		jump = new wxButton(this, wxID_ANY, _("Jump to event start"));
		if (!comparison)
			buttons->Add(jump);
		else
			jump->Hide();
		root->Add(buttons, 0, wxTOP, FromDIP(4));
		evidence = new wxStaticText(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(570, 62)), wxST_NO_AUTORESIZE);
		root->Add(evidence, 0, wxEXPAND);
		auto images = new wxBoxSizer(wxHORIZONTAL);
		images->SetMinSize(FromDIP(wxSize(500, 125)));
		original = new wxStaticBitmap(this, wxID_ANY, wxNullBitmap);
		candidate = new wxStaticBitmap(this, wxID_ANY, wxNullBitmap);
		images->Add(original, 1, wxALIGN_CENTER_VERTICAL);
		images->Add(candidate, 1, wxALIGN_CENTER_VERTICAL);
		root->Add(images, 0, wxEXPAND);
		SetSizer(root);
		layout.Add(this, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(8));
		sample->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Sample(); });
		jump->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Jump(); });
		connections = agi::signal::make_vector({control.AddDiagnosticsListener([this] { Expire(); }),
												c.ass->AddCommitDetailsListener([this] { Expire(); }), c.selectionController->AddSelectionListener([this] { Expire(); }),
												c.project->AddVideoProviderListener([this] { Expire(); }), c.project->AddTimecodesListener([this] { Expire(); }),
												c.selectionController->AddActiveLineListener([this] { Expire(); }),
												c.videoController->AddSeekListener([this](int number) {
			// Cache adoption can fall back to a fresh request and signal the same seek twice.
			if (!own_seek || !waiting || number != waiting->target) Expire();
		})});
		for (auto key : {"App/ASS Language Hints", "App/ASS Language Targets/libass", "App/ASS Language Targets/VSFilter", "App/ASS Language Targets/VSFilterMod"})
			connections.emplace_back(OPT_SUB(key, [this](agi::OptionValue const&) { Expire(); }));
		Bind(wxEVT_IDLE, [this](wxIdleEvent& e) {
			if (waiting && !JumpCurrent()) Expire();
			if (frame && (!editor || editor->IsBeingDeleted() || !display || display->IsBeingDeleted() || !display->PresentationUnchanged(*frame))) Expire();
			e.Skip();
		});
	}
	~PicturePanel() override {
		stop.request_stop();
		if (display && !display->IsBeingDeleted()) display->ClearSubtitleGeometry(owner);
	}
	void CloseView() {
		viewport_changed.Disconnect();
		connections.clear();
		Expire();
	}
	void Inspect(size_t byte) {
		expired = false;
		EventCapture capture(*context.ass);
		ShowSource(byte, capture);
	}
	void ShowSource(size_t byte, EventCapture& capture, Snapshot const& next = {}) {
		if (expired || !editor) return;
		perf_trace::VideoUiDurationScope trace("ass_sources.preview");
		Clear();
		auto row = context.selectionController->GetActiveLine();
		auto source = editor->Text();
		if (!row || row->Comment || !editor->HasLanguageSource(editor->LanguageState().document, row->Id, source) || byte > source.size()) return Expire();
		viewport_changed.Disconnect();
		display = context.GetUI().videoDisplay;
		source_byte = byte;
		if (display) {
			frame = display->PresentedSubtitle();
			viewport_changed = display->AddBaseViewportChangedListener([this] { Expire(); });
		}
		auto const& fps = context.project->Timecodes();
		auto output = GetAssDialogueTimesForOutput(row->Start, row->End, output_mode, &fps);
		bool pending = source != row->Text.get();
		int ms = frame ? static_cast<int>(frame->packet.time) : 0;
		bool visible = frame && IsAssDialogueVisibleAtTimeForOutput(row->Start, row->End, ms, output_mode, &fps);
		jump->Enable(frame && !visible && !pending && !context.videoController->IsPlaying() && output.first < output.second);
		auto text = wxString::Format(_("Style %s   Event [%d, %d) ms   Output [%d, %d) ms"), to_wx(row->Style.get()), row->Start.GetMillisecond(), row->End.GetMillisecond(), output.first, output.second);
		if (pending)
			text += _("\nUncommitted buffer. Source model only.");
		else if (!frame)
			text += _("\nNo verified presentation. Showing static sources only.");
		else if (!visible)
			text += _("\nThe presented frame is outside this event.");
		else if (next)
			text += wxString::Format(_("\nFrame %d at %d ms. Cross = original, circle = candidate."), frame->packet.frame_number, ms);
		else
			text += wxString::Format(_("\nFrame %d at %d ms. The cross marks the original anchor."), frame->packet.frame_number, ms);
		auto targets = SelectedLanguageTargets().Models();
		auto tree = ParseDialogueText(source);
		std::vector<Geometry> shapes;
		for (auto target : targets) {
			auto event = capture.Capture(*row, tree, target);
			if (event.context.target == Target::Unspecified) {
				text += _("\nSelect an analysis target for geometry.");
				continue;
			}
			auto line = visible && !pending ? PictureAt(event, output, ms) : event.At({});
			text += wxS("\n") + DescribeModel(line, byte);
			if (!visible || pending) continue;
			auto add = [&](Evaluation const& model, bool proposed) {
				auto existing = std::ranges::find_if(shapes, [&](Geometry const& shape) {
					return shape.candidate == proposed && shape.anchor == model.position && shape.clip == model.RectangleClip();
				});
				if (existing != shapes.end())
					existing->label += " / " + from_wx(TargetName(model.target));
				else
					shapes.push_back({.anchor = model.position, .clip = model.RectangleClip(), .label = from_wx((proposed ? _("Candidate") : _("Original")) + wxS(" ") + TargetName(model.target)), .candidate = proposed});
			};
			add(line, false);
			if (next) {
				auto after = PictureAt(capture.Capture(*row, next, line.target), output, ms);
				if (line.target == Target::Libass && line.position && after.position)
					same_anchor = line.position->x == after.position->x && line.position->y == after.position->y;
				add(after, true);
			}
		}
		model->ChangeValue(text);
		if (!shapes.empty() && Current()) {
			owner = display->ShowSubtitleGeometry(*frame, [shapes = std::move(shapes), canvas = frame->canvas](VideoOverlayDrawContext& dc, VisualGuideViewport const& viewport) {
				for (auto const& shape : shapes) shape.Draw(dc, viewport, canvas);
			});
			if (next) edit.emplace(VideoSubtitleCandidate{.id = row->Id, .original = source, .replacement = next->Source()});
			sample->Enable(frame->packet.subtitle_sample_source && std::ranges::find(targets, Target::Libass) != targets.end() && !context.videoController->IsPlaying());
			if (!sample->IsEnabled()) evidence->SetLabel(_("No isolated sample is available for this frame or renderer."));
		}
	}
};

class PictureDialog final : public wxDialog {
	PicturePanel *panel;
public:
	explicit PictureDialog(agi::Context *context)
	: wxDialog(context->GetUI().parent, wxID_ANY, _("View in video"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
		auto *layout = new wxBoxSizer(wxVERTICAL);
		panel = new PicturePanel(*this, *layout, *context, *context->GetUI().subsEditBox->LanguageActions(), false);
		layout->Add(CreateSeparatedButtonSizer(wxCLOSE), 0, wxEXPAND | wxALL, FromDIP(8));
		SetSizerAndFit(layout);
		Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Close(); }, wxID_CLOSE);
		PlaceAssDialogBesideVideo(*this, *context);
	}
	void Inspect(size_t byte) { panel->Inspect(byte); }
	bool Destroy() override {
		panel->CloseView();
		return wxDialog::Destroy();
	}
};

struct Candidate {
	int id, row;
	Target target;
	Snapshot tree;
	PictureMatch match;
};
wxString Basis(PictureMatch const& match) {
	auto side = match.inverse ? _("keep outside") : _("keep inside");
	switch (match.rank) {
		case PictureRank::Anchor: return wxString::Format(_("Near anchor (%.2f px)"), match.distance);
		case PictureRank::Edge: return wxString::Format(_("Clip edge (%.2f px), %s"), match.distance, side);
		case PictureRank::Inside: return _("Clip allows point") + wxS(" — ") + side;
		case PictureRank::Time: break;
	}
	switch (match.reason) {
		case PictureReason::Clipped: return _("Point clipped out");
		case PictureReason::Transparent: return _("All channels transparent");
		case PictureReason::Vector: return _("Vector clip unresolved");
		case PictureReason::Unresolved: return _("Geometry unresolved");
		case PictureReason::Scrolling: return _("Scrolling effect");
		default: return _("Time only");
	}
}

class SourceList final : public wxListCtrl {
	[[nodiscard]] wxString OnGetItemText(long index, long column) const override {
		if (index < 0 || static_cast<size_t>(index) >= rows.size()) return {};
		auto const& row = rows[index];
		switch (column) {
			case 0: return TargetName(row.target);
			case 1: return wxString::Format(wxS("%d"), row.row + 1);
			case 2: return Basis(row.match);
			default: return to_wx(row.tree->Source());
		}
	}

	public:
	std::vector<Candidate> rows;
	explicit SourceList(wxWindow *parent) : wxListCtrl(parent, wxID_ANY, wxDefaultPosition, parent->FromDIP(wxSize(800, 250)), wxLC_REPORT | wxLC_SINGLE_SEL | wxLC_VIRTUAL) {
		for (auto const& [name, width] : std::initializer_list<std::pair<wxString, int>>{{_("Target"), 100}, {_("Line number"), 85}, {_("Evidence"), 235}, {_("Text"), 465}})
			AppendColumn(name, wxLIST_FORMAT_LEFT, FromDIP(width));
	}
};

class SourceDialog final : public wxDialog {
	struct Scan {
		EntryList<AssDialogue>::iterator next;
		EventCapture capture;
		Clock::time_point published;
	};
	agi::Context& context;
	wxWeakRef<AssLanguageActions> editor;
	wxWeakRef<wxWindow> focus;
	wxWeakRef<VideoDisplay> display;
	std::optional<SubtitlePresentation> frame;
	std::vector<agi::signal::Connection> connections;
	std::optional<Scan> scan;
	std::vector<Target> targets;
	std::string owner;
	uint64_t generation = 0;
	VisualGuidePoint point;
	wxTextCtrl *x, *y;
	wxStaticText *status;
	SourceList *list;
	wxButton *go, *layout, *coverage;
	wxSpinCtrl *threshold;
	wxTextCtrl *details;
	wxStaticBitmap *preview;
	std::stop_source inspection_stop;
	bool closed = false;

	void ResetInspection() {
		inspection_stop.request_stop();
		details->ChangeValue({});
		preview->SetBitmap(wxNullBitmap);
	}
	void SelectionChanged(bool selected) {
		ResetInspection();
		bool enabled = selected && !scan && Current();
		go->Enable(enabled);
		layout->Enable(enabled);
		coverage->Enable(enabled);
	}
	void ShowInspection(aegisub::kasane::Inspection const& result, int ms) {
		using Error = aegisub::kasane::InspectionError;
		switch (result.error) {
			case Error::Snapshot: return details->ChangeValue(_("The ASS input differs from the displayed frame."));
			case Error::Mapping: return details->ChangeValue(_("Kasane could not match the serialized events to the subtitle lines."));
			case Error::Layout: return details->ChangeValue(_("Kasane layout is unavailable in this build or runtime."));
			case Error::Coverage: return details->ChangeValue(_("Event masks require Kasane 1.4 or later. Try layout only."));
			case Error::Geometry: return details->ChangeValue(_("The output pixel coordinates could not be verified."));
			case Error::Render: return details->ChangeValue(_("Kasane could not render the selected event."));
			case Error::None: break;
		}
		auto text = wxString::Format(_("Kasane at %d ms  |  %s  |  system fonts (fallback may differ)\nEvent %u  |  lines %u  |  anchor (%.2f, %.2f) px"),
			ms, result.single_frame ? _("single frame") : _("full track"), result.event, result.lines, result.anchor_x, result.anchor_y);
		if (auto b = result.logical) text += wxString::Format(_("\nLogical (PlayRes)  %.2f, %.2f   %.2f x %.2f"), b->x, b->y, b->width, b->height);
		if (auto b = result.ink) text += wxString::Format(_("\nInk before clipping and effects (px)  %.2f, %.2f   %.2f x %.2f"), b->x, b->y, b->width, b->height);
		if (!result.alpha) text += _("\nPoint coverage not measured.");
		else {
			text += wxString::Format(_("\nSource alpha before occlusion at (%d, %d)  %d/255  |  %s"), result.x, result.y, *result.alpha,
				*result.alpha >= threshold->GetValue() ? _("hit") : _("below threshold"));
			if (result.mask.empty()) text += _("\nEmpty mask.");
			else {
				text += wxString::Format(_("\nMask at (%d, %d)  %d x %d px  |  %llu pixels at or above threshold"), result.left, result.top, result.width, result.height, static_cast<unsigned long long>(result.pixels));
				auto size = preview->GetMinSize();
				double scale = std::min(static_cast<double>(size.x) / result.width, static_cast<double>(size.y) / result.height);
				wxImage image(std::max(1, static_cast<int>(result.width * scale)), std::max(1, static_cast<int>(result.height * scale)));
				auto *pixel = image.GetData();
				for (int iy = 0; iy < image.GetHeight(); ++iy) {
					auto row = static_cast<size_t>(iy) * result.height / image.GetHeight() * result.width;
					for (int ix = 0; ix < image.GetWidth(); ++ix) {
						auto alpha = result.mask[row + static_cast<size_t>(ix) * result.width / image.GetWidth()];
						pixel = std::fill_n(pixel, 3, alpha);
					}
				}
				preview->SetBitmap(wxBitmap(image));
				Layout();
			}
		}
		details->ChangeValue(text);
	}
	void Inspect(bool mask) {
		ResetInspection();
		if (scan || !Current()) return Expire();
		auto index = list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
		if (index < 0 || static_cast<size_t>(index) >= list->rows.size()) return;
		auto const& selected = list->rows[index];
		auto const& v = frame->viewport;
		aegisub::kasane::InspectionQuery query{.id = selected.id, .x = point.x / v.script_width, .y = point.y / v.script_height,
			.mask = mask, .threshold = static_cast<unsigned>(threshold->GetValue())};
		inspection_stop = std::stop_source{};
		auto token = inspection_stop.get_token();
		auto done = [weak = wxWeakRef<SourceDialog>(this), token, index, id = selected.id, target = selected.target](VideoSubtitleSample const& sample) {
			if (token.stop_requested() || !weak || weak->IsBeingDeleted()) return;
			if (!weak->Current()) return weak->Expire();
			if (weak->list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED) != index) return;
			auto const& item = weak->list->rows[index];
			auto row = weak->context.selectionController->GetDialogueById(id);
			if (item.id != id || item.target != target || !row || row->Comment || row->Text.get() != item.tree->Source()) return weak->Expire();
			if (!sample.inspection || sample.input != weak->frame->packet.subtitle_input || sample.video_ms != weak->frame->packet.time)
				return weak->details->ChangeValue(_("No matching paused frame is available."));
			weak->ShowInspection(*sample.inspection, sample.video_ms);
		};
		if (!context.videoController->RequestSubtitleSample(frame->packet, query, token, std::move(done)))
			details->ChangeValue(_("Pause on a verified libass frame to inspect this line."));
	}

	void Cancel() {
		++generation;
		SelectionChanged(false);
		scan.reset();
		frame.reset();
		if (display && !display->IsBeingDeleted() && !owner.empty()) display->CancelPointSelection(owner, false);
		owner.clear();
		list->SetItemCount(0);
		list->rows.clear();
	}
	void Expire() {
		Cancel();
		status->SetLabel(_("The source or frame changed. Select a point again."));
	}
	[[nodiscard]] bool Current() const {
		return !closed && editor && !editor->IsBeingDeleted() && display && !display->IsBeingDeleted() && frame && display->StillPresented(*frame) && OPT_GET("App/ASS Language Hints")->GetBool() && targets == SelectedLanguageTargets().Models();
	}
	void Begin(bool mouse) {
		Cancel();
		targets = SelectedLanguageTargets().Models();
		if (targets.empty() || targets.front() == Target::Unspecified) return status->SetLabel(_("Select an analysis target for geometry."));
		display = context.GetUI().videoDisplay;
		auto shown = display ? display->PresentedSubtitle() : std::nullopt;
		if (!shown) return status->SetLabel(_("No verified video frame is available."));
		if (mouse) {
			owner = "ass-source-" + std::to_string(GetId()) + "-" + std::to_string(generation);
			auto callback = [weak = wxWeakRef<SourceDialog>(this), token = generation](std::optional<std::pair<SubtitlePresentation, VisualGuidePoint>> picked) {
				if (!weak || weak->IsBeingDeleted() || token != weak->generation) return;
				weak->owner.clear();
				if (!picked) return weak->CloseSelection();
				weak->Start(std::move(picked->first), picked->second);
			};
			if (display->TrySelectSubtitlePoint(owner, std::move(callback)))
				status->SetLabel(_("Click in the video. Escape or right-click cancels."));
			else {
				owner.clear();
				status->SetLabel(_("The video is busy. Finish the current interaction first."));
			}
			return;
		}
		VisualGuidePoint script;
		if (!x->GetValue().ToDouble(&script.x) || !y->GetValue().ToDouble(&script.y) || !std::isfinite(script.x) || !std::isfinite(script.y) || script.x < 0 || script.y < 0 || script.x >= shown->viewport.script_width || script.y >= shown->viewport.script_height || !VisibleGuidePoint(VisualGuideToCanvas(script, shown->viewport), shown->viewport, shown->canvas.x, shown->canvas.y))
			return status->SetLabel(_("Enter a point in the visible video area."));
		Start(std::move(*shown), script);
	}
	void Start(SubtitlePresentation shown, VisualGuidePoint script) {
		perf_trace::VideoUiDurationScope trace("ass_sources.start");
		frame = std::move(shown);
		if (!Current()) return Expire();
		point = script;
		x->ChangeValue(wxString::Format(wxS("%.12g"), script.x));
		y->ChangeValue(wxString::Format(wxS("%.12g"), script.y));
		scan.emplace(context.ass->Events.begin(), EventCapture(*context.ass), Clock::now());
		Raise();
		list->SetFocus();
		wxWakeUpIdle();
	}
	void Batch() {
		if (!Current()) return Expire();
		perf_trace::VideoUiDurationScope trace("ass_sources.batch");
		auto begin = Clock::now();
		auto ms = static_cast<int>(frame->packet.time);
		auto const& fps = context.project->Timecodes();
		auto const& v = frame->viewport;
		PicturePoint query{.x = point.x, .y = point.y, .scale_x = v.canvas_width / v.script_width, .scale_y = v.canvas_height / v.script_height};
		auto& rows = list->rows;
		while (scan->next != context.ass->Events.end()) {
			auto start = Clock::now();
			auto const& row = *scan->next++;
			if (!row.Comment && IsAssDialogueVisibleAtTimeForOutput(row.Start, row.End, ms, output_mode, &fps)) {
				auto tree = ParseDialogueText(row.Text.get());
				auto output = GetAssDialogueTimesForOutput(row.Start, row.End, output_mode, &fps);
				for (auto target : targets) {
					auto event = scan->capture.Capture(row, tree, target);
					auto line = PictureAt(event, output, ms, EvaluateMode::ValuesOnly);
					rows.push_back({.id = row.Id, .row = row.Row, .target = target, .tree = tree, .match = RankPicture(line, query)});
				}
			}
			auto now = Clock::now();
			if (now - start > std::chrono::milliseconds(5)) LOG_D("ass/sources") << "Slow row " << row.Row << " in ms " << std::chrono::duration<double, std::milli>(now - start).count();
			if (now - begin >= std::chrono::milliseconds(5)) break;
		}
		if (scan->next == context.ass->Events.end()) {
			scan.reset();
			auto order = [](Candidate const& c) { return std::tuple{c.target, c.match.rank, c.match.distance, c.row, c.match.source.start}; };
			std::ranges::stable_sort(rows, {}, order);
			list->SetItemState(-1, 0, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
		}
		trace.SetDetails(static_cast<int>(rows.size()), scan ? 0 : 1);
		if (scan) {
			auto now = Clock::now();
			if ((rows.empty() || list->GetItemCount()) && now - scan->published < std::chrono::milliseconds(60)) return;
			scan->published = now;
		}
		list->SetItemCount(static_cast<long>(rows.size()));
		list->Refresh();
		status->SetLabel(wxString::Format(_("Frame %d at %d ms   (%.12g, %.12g)   %zu candidates   %s"), frame->packet.frame_number, ms, point.x, point.y, rows.size(), scan ? _("Scanning...") : _("Scan complete")));
	}
	void Navigate() {
		if (scan || !Current()) return Expire();
		long index = list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
		if (index < 0 || static_cast<size_t>(index) >= list->rows.size()) return;
		auto result = list->rows[index];
		auto row = context.selectionController->GetDialogueById(result.id);
		if (!row || row->Comment || row->Text.get() != result.tree->Source() || std::ranges::find(targets, result.target) == targets.end()) return Expire();
		auto active = context.selectionController->GetActiveLine();
		if (editor->IsComposing() || !active || !editor->HasLanguageSource(editor->LanguageState().document, active->Id, active->Text.get()))
			return status->SetLabel(_("Finish editing the active line before jumping."));
		Cancel();
		auto origin = focus;
		focus = nullptr; // Navigation moves focus to the editor and remembers the origin itself.
		editor->NavigateVideoSource(result.id, result.tree->Source(), result.match.source, origin.get());
		Close();
	}
	void CloseSelection() {
		if (!closed) Close();
	}

	public:
	explicit SourceDialog(agi::Context *host)
		: wxDialog(host->GetUI().parent, wxID_ANY, _("Find subtitle sources"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
		  context(*host), editor(host->GetUI().subsEditBox->LanguageActions()), focus(wxWindow::FindFocus()) {
		auto& c = context;
		auto root = new wxBoxSizer(wxVERTICAL);
		auto bar = new wxBoxSizer(wxHORIZONTAL);
		auto button = [&](wxString const& name, auto invoke) {
			auto b = new wxButton(this, wxID_ANY, name);
			bar->Add(b, 0, wxRIGHT, FromDIP(6));
			b->Bind(wxEVT_BUTTON, [invoke](wxCommandEvent&) { invoke(); });
			return b;
		};
		button(_("Pick in video"), [this] { Begin(true); });
		auto coordinate = [&](wxString const& label) {
			bar->Add(new wxStaticText(this, wxID_ANY, label), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
			auto input = new wxTextCtrl(this, wxID_ANY, {}, wxDefaultPosition, FromDIP(wxSize(90, -1)), wxTE_PROCESS_ENTER);
			bar->Add(input, 0, wxRIGHT, FromDIP(8));
			input->Bind(wxEVT_TEXT, [this](wxCommandEvent&) {
				if (frame || !owner.empty()) {
					Cancel();
					status->SetLabel(_("Pick in video or enter script coordinates."));
				}
			});
			input->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { Begin(false); });
			return input;
		};
		x = coordinate(_("Script X"));
		y = coordinate(_("Script Y"));
		button(_("Find"), [this] { Begin(false); });
		go = button(_("Go to source"), [this] { Navigate(); });
		button(_("Cancel"), [this] { CloseSelection(); });
		root->Add(bar, 0, wxEXPAND | wxALL, FromDIP(8));
		status = new wxStaticText(this, wxID_ANY, _("Pick in video or enter script coordinates."), wxDefaultPosition, wxDefaultSize, wxST_NO_AUTORESIZE);
		root->Add(status, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(8));
		list = new SourceList(this);
		root->Add(list, 1, wxEXPAND | wxALL, FromDIP(8));
		bar = new wxBoxSizer(wxHORIZONTAL);
		layout = button(_("Kasane layout"), [this] { Inspect(false); });
		coverage = button(_("Check point and show mask"), [this] { Inspect(true); });
		bar->Add(new wxStaticText(this, wxID_ANY, _("Alpha threshold")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
		threshold = new wxSpinCtrl(this, wxID_ANY, {}, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 1, 255, 1);
		bar->Add(threshold, 0, wxALIGN_CENTER_VERTICAL);
		root->Add(bar, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(8));
		auto evidence = new wxBoxSizer(wxHORIZONTAL);
		details = new wxTextCtrl(this, wxID_ANY, {}, wxDefaultPosition, wxSize(-1, GetCharHeight() * 8), wxTE_MULTILINE | wxTE_READONLY);
		evidence->Add(details, 1, wxEXPAND | wxRIGHT, FromDIP(6));
		preview = new wxStaticBitmap(this, wxID_ANY, wxNullBitmap);
		preview->SetMinSize(FromDIP(wxSize(180, 100)));
		evidence->Add(preview, 0, wxALIGN_CENTER_VERTICAL);
		root->Add(evidence, 0, wxEXPAND | wxALL, FromDIP(8));
		SelectionChanged(false);
		threshold->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { ResetInspection(); });
		root->Add(new wxStaticText(this, wxID_ANY, _("Timing and geometry cannot confirm glyph coverage or rule out occlusion.")), 0, wxLEFT | wxBOTTOM, FromDIP(8));
		SetSizerAndFit(root);
		PlaceAssDialogBesideVideo(*this, context);
		list->Bind(wxEVT_LIST_ITEM_SELECTED, [this](wxListEvent&) { SelectionChanged(true); });
		list->Bind(wxEVT_LIST_ITEM_DESELECTED, [this](wxListEvent&) { SelectionChanged(false); });
		list->Bind(wxEVT_LIST_ITEM_ACTIVATED, [this](wxListEvent&) { if (!scan) Navigate(); });
		Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) {
			if (e.GetKeyCode() == WXK_ESCAPE)
				CloseSelection();
			else
				e.Skip();
		});
		Bind(wxEVT_IDLE, [this](wxIdleEvent& e) {
			if (!closed && (!editor || editor->IsBeingDeleted() || !OPT_GET("App/ASS Language Hints")->GetBool())) return CloseSelection();
			if (scan) Batch();
			else if (frame && (!display || display->IsBeingDeleted() || !display->PresentationUnchanged(*frame))) Expire();
			if (scan) e.RequestMore();
			e.Skip();
		});
		connections = agi::signal::make_vector({c.ass->AddCommitDetailsListener([this] { Expire(); }), c.project->AddVideoProviderListener([this] { Expire(); }),
												c.project->AddTimecodesListener([this] { Expire(); }), c.videoController->AddSeekListener([this](int) { if (frame) Expire(); })});
		for (auto key : {"App/ASS Language Hints", "App/ASS Language Targets/libass", "App/ASS Language Targets/VSFilter", "App/ASS Language Targets/VSFilterMod"})
			connections.emplace_back(OPT_SUB(key, [this](agi::OptionValue const&) { Expire(); }));
	}
	bool Destroy() override {
		if (closed) return wxDialog::Destroy();
		closed = true;
		connections.clear();
		Cancel();
		auto restore = focus;
		bool destroyed = wxDialog::Destroy();
		if (destroyed && restore && !restore->IsBeingDeleted() && restore->IsShownOnScreen()) restore->SetFocus();
		return destroyed;
	}
	~SourceDialog() override {
		inspection_stop.request_stop();
		if (display && !display->IsBeingDeleted() && !owner.empty()) display->CancelPointSelection(owner, false);
	}
};
}

void BindAssVideoInspector(AssLanguageActions& editor, agi::Context& context) {
	auto compare = [&context, &editor](wxDialog& dialog, wxSizer& layout, size_t byte) {
		dialog.Bind(wxEVT_SHOW, [&dialog, &context](wxShowEvent& event) {
			if (event.IsShown()) PlaceAssDialogBesideVideo(dialog, context);
			event.Skip();
		});
		auto panel = new PicturePanel(dialog, layout, context, editor, true);
		return [panel, byte](aegisub::ass::EventCapture& capture, aegisub::ass::Snapshot const& candidate) { panel->ShowSource(byte, capture, candidate); };
	};
	editor.SetVideoInspector([&context](wxWindow&, std::optional<size_t> byte) {
		if (!byte) {
			context.GetUI().dialog->ShowOnce<SourceDialog>(&context);
			return;
		}
		if (auto *dialog = context.GetUI().dialog->ShowOnce<PictureDialog>(&context)) dialog->Inspect(*byte);
	}, std::move(compare));
}
