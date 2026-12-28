#include "../support/ass_language_cases.h"
#include "options.h"
#include "theme/wx_theme_helpers.h"
#include "ass/workspace.h"
#include "ass/output_export.h"
#include "ass_diagnostics.h"
#include "dialog_ass_problems.h"
#include <wx/listctrl.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <deque>
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "selection_controller.h"
#include "subtitle_history.h"
#include "subtitle_grid_folding.h"
#include <algorithm>
#include <wx/menu.h>
#include <wx/modalhook.h>
#include <wx/msgdlg.h>
#include <wx/filedlg.h>
#include "../../src/ass_io_core.h"
#include <wx/textctrl.h>
#include <wx/textdlg.h>
#include "perf_trace.h"
#include "subs_edit_ctrl_stc.h"
#include "text_selection_controller.h"
#include "command/command.h"
#include "include/aegisub/context.h"

#include <libaegisub/ass/dialogue_parser.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/json.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>


#include <wx/app.h>
#include <wx/evtloop.h>
#include <wx/frame.h>
#include <wx/init.h>
#include <wx/utils.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <locale>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

class SubsEditSmokeApp final : public wxApp {
	public:
	std::unique_ptr<aegisub::theme::ThemeService> themes;
	bool OnInit() override { return true; }
};

wxIMPLEMENT_APP_NO_MAIN(SubsEditSmokeApp);

aegisub::theme::ThemeService& aegisub::theme::Themes() { return *wxGetApp().themes; }

// Null-context SetTextTo must never invoke application commands. Keep this
// boundary fail-fast instead of hosting the unrelated application controllers.
void agi::Context::ShowStatus(std::string const&, int) const {
	throw std::runtime_error("unexpected application status in null-context STC smoke");
}

agi::fs::path agi::Context::RequestSaveFile(agi::SaveFileDialogRequest const&) const {
	throw std::runtime_error("unexpected application save dialog in null-context STC smoke");
}

namespace cmd {
void call(std::string const&, agi::Context *) {
	throw std::runtime_error("unexpected application command in null-context STC smoke");
}

Command *get(std::string const&) {
	throw std::runtime_error("unexpected command lookup in null-context STC smoke");
}
}

namespace {
void Require(bool condition, std::string const& message) {
	if (!condition)
		throw std::runtime_error(message);
}

std::string Text(SubsStyledTextEditCtrl& control) {
	auto const text = control.GetTextRaw();
	return {text.data(), text.length()};
}

class Runtime final {
	agi::log::LogSink log;
	agi::Path paths;
	std::unique_ptr<agi::Options> options;

	public:
	Runtime() {
		agi::log::log = &log;
		std::ifstream input("src/libresrc/default_config.json", std::ios::binary);
		Require(input.good(), "run the smoke test from the repository root");
		std::string defaults{std::istreambuf_iterator<char>(input), {}};
		options = std::make_unique<agi::Options>(
			std::filesystem::path{}, std::pair{defaults.data(), defaults.size()}, agi::Options::FLUSH_SKIP);
		config::opt = options.get();
		wxGetApp().themes = std::make_unique<aegisub::theme::ThemeService>(*options, aegisub::theme::ThemeTone::Light, false, aegisub::theme::SystemColorInputs{});
		config::path = &paths;
		paths.SetToken("?data", std::filesystem::current_path());
		paths.SetToken("?user", std::filesystem::temp_directory_path());
		OPT_SET("App/Call Tips")->SetBool(false);
		OPT_SET("Subtitle/Edit Box/Use DirectWrite")->SetBool(false);
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
		OPT_SET("Subtitle/Highlight/Color Swatches")->SetBool(true);
		OPT_SET("Subtitle/Edit Box/Character Markers/Show/Space")->SetBool(true);
		OPT_SET("Subtitle/Edit Box/Character Markers/Error/Enabled")->SetBool(false);
		agi::dispatch::Init([](agi::dispatch::Thunk const& thunk) { wxTheApp->CallAfter(thunk); });
	}

	~Runtime() {
		agi::dispatch::Shutdown();
		config::path = nullptr;
		wxGetApp().themes.reset();
		config::opt = nullptr;
		options.reset();
		agi::log::log = nullptr;
	}
};

class Fixture final {
	std::ostringstream paint_log;
	bool trace_paint = false;
	std::unique_ptr<wxFrame> frame;

	public:
	struct PaintedSnapshot {
		std::string text;
		std::vector<int> styles;
		std::vector<int> indicators;
		std::vector<int> swatches;

		bool operator==(PaintedSnapshot const&) const = default;
	};

	SubsStyledTextEditCtrl *control = nullptr;
	int text_modifications = 0;
	int paints = 0;
	std::vector<PaintedSnapshot> painted_snapshots;

	Fixture()
		: frame(std::make_unique<wxFrame>(nullptr, wxID_ANY, wxS("Subtitle edit smoke"),
										  wxPoint(-32000, -32000), wxSize(600, 200), wxFRAME_NO_TASKBAR)) {
		control = new SubsStyledTextEditCtrl(frame.get(), wxSize(580, 160), 0, nullptr);
		control->Bind(wxEVT_STC_MODIFIED, [this](wxStyledTextEvent& event) {
			if (event.GetModificationType() & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT))
				++text_modifications;
			event.Skip();
		});
		control->Bind(wxEVT_STC_PAINTED, [this](wxStyledTextEvent& event) {
			++paints;
			if (trace_paint) {
				RecordPaintState("PAINTED");
			}
			PaintedSnapshot snapshot;
			snapshot.text = Text(*control);
			for (int byte = 0; byte < control->GetTextLength(); ++byte) {
				snapshot.styles.push_back(control->GetStyleAt(byte));
				snapshot.indicators.push_back(control->IndicatorAllOnFor(byte));
				snapshot.swatches.push_back(control->IndicatorValueAt(10, byte));
			}
			painted_snapshots.push_back(std::move(snapshot));
			event.Skip();
		});
		frame->ShowWithoutActivating();
		// Initial window setup is the only explicit invalidation in this fixture.
		control->Refresh(false);
		DrainPaintWithoutRefresh();
	}

	~Fixture() {
		if (trace_paint && (std::uncaught_exceptions() != 0 || wxGetEnv(wxS("AEGISUB_STC_SMOKE_TRACE"), nullptr))) {
			std::cerr << paint_log.str();
		}
	}

	void TracePaintEvents() {
		trace_paint = true;
		control->Bind(wxEVT_STC_UPDATEUI, [this](wxStyledTextEvent& event) {
			paint_log << "updated=" << event.GetUpdated() << ' ';
			RecordPaintState("UPDATEUI");
			event.Skip();
		});
	}

	// WrapCount can force layout. Record only the values already queried by the test.
	void RecordPaintState(char const *phase, int wraps = -1) {
		paint_log << phase << " paints=" << paints << " bytes=" << control->GetTextLength()
			<< " first=" << control->GetFirstVisibleLine() << " caret=" << control->GetCurrentPos()
			<< " frozen=" << control->IsFrozen();
		if (wraps >= 0) {
			paint_log << " wraps=" << wraps;
		}
#ifdef __WXMSW__
		auto *hwnd = static_cast<HWND>(control->GetHWND());
		paint_log << " dirty=" << ::GetUpdateRect(hwnd, nullptr, FALSE)
			<< " visible=" << ::IsWindowVisible(hwnd)
			<< " SysSetRedraw=" << (::GetPropW(hwnd, L"SysSetRedraw") != nullptr);
#endif
		paint_log << '\n';
	}

	void DrainPaintWithoutRefresh() const {
		int const before = paints;
		control->Update();
		wxTheApp->ProcessPendingEvents();
		// wxSTC 3.2 can abandon a partial paint when wrapping changes line heights.
		// Update consumes its queued full repaint without invalidating the control.
		if (paints == before) control->Update();
	}
};

void RequireCaret(SubsStyledTextEditCtrl const& control, int expected) {
	Require(control.GetCurrentPos() == expected, "unexpected caret byte offset");
	Require(control.GetSelectionStart() == expected && control.GetSelectionEnd() == expected,
			"changed text must collapse selection at the restored caret");
}

void Utf8CaretAndNoopSelection() {
	Fixture fixture;
	auto& control = *fixture.control;
	std::string const first = "A\xE4\xB8\xAD\xF0\x9F\x98\x80"
							  "B";
	control.SetTextTo(first);
	TextSelectionController selection;
	selection.SetControl(&control);
	auto const anchor = control.GetAnchor();
	selection.SetInsertionPoint(4);
	Require(control.GetCurrentPos() == 4 && control.GetAnchor() == anchor, "STC caret must move in bytes without shifting the anchor");
	selection.SetSelection(1, 8);
	Require(control.GetSelectionStart() == 1 && control.GetSelectionEnd() == 8, "STC must receive UTF-8 byte offsets");
	selection.SetControl(static_cast<wxTextCtrl *>(nullptr));
	wxStyledTextEvent update(wxEVT_STC_UPDATEUI);
	control.GetEventHandler()->ProcessEvent(update);
	Require(selection.GetInsertionPoint() == 4, "detached STC updated the caret");
	std::string const longer = "XY\xE4\xB8\xAD\xF0\x9F\x98\x80"
							   "B";
	control.SetTextTo(longer);
	Require(Text(control) == longer, "UTF-8 prefix insertion corrupted the control text");
	RequireCaret(control, 5); // Same character index, now before the emoji.

	control.SetSelection(0, 9); // Four characters before B.
	std::string const shorter = "\xE4\xB8\xAD\xF0\x9F\x98\x80";
	control.SetTextTo(shorter);
	Require(Text(control) == shorter, "UTF-8 shortening corrupted the control text");
	RequireCaret(control, 7); // Out-of-range old character index clamps to end.

	control.SetSelection(0, 3);
	control.SetTextTo(shorter);
	Require(control.GetSelectionStart() == 0 && control.GetSelectionEnd() == 3,
			"identical cached text must leave a nonempty selection unchanged");
	control.SetTextTo("");
	Require(Text(control).empty(), "deleting all text did not empty the control");
	RequireCaret(control, 0);
	Require(fixture.text_modifications == 0, "SetTextTo emitted a text-edit notification");
}

void RepeatedSelectionAfterReload() {
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("uvwxyz");
	TextSelectionController selection;
	selection.SetControl(&control);
	selection.SetInsertionPoint(4);
	selection.SetSelection(4, 4);

	// The standalone editor restores the character index without updating the
	// controller until STC_UPDATEUI. Both byte offsets are character boundaries.
	control.SetTextTo("\xE4\xB8\xADvwxyz");
	RequireCaret(control, 6);
	Require(selection.GetSelectionStart() == 4 && selection.GetSelectionEnd() == 4,
			"the deferred selection changed before STC_UPDATEUI");

	int notifications = 0;
	agi::signal::Connection listener = selection.AddSelectionListener([&] {
		++notifications;
		RequireCaret(control, 4);
	});
	selection.SetSelection(4, 4);
	Require(notifications == 1, "repeated selection must notify once after restoring the native caret");
	wxStyledTextEvent update(wxEVT_STC_UPDATEUI);
	control.GetEventHandler()->ProcessEvent(update);
	Require(notifications == 1, "unchanged STC_UPDATEUI repeated the selection notification");
}

struct StyledChunk {
	std::string_view text;
	int style;
};

void RequireStyles(SubsStyledTextEditCtrl& control, std::initializer_list<StyledChunk> chunks) {
	int position = 0;
	std::string expected;
	for (auto const& chunk : chunks) {
		expected += chunk.text;
		for (std::size_t byte = 0; byte < chunk.text.size(); ++byte, ++position)
			Require(control.GetStyleAt(position) == chunk.style,
					"incorrect syntax style at byte " + std::to_string(position));
	}
	Require(Text(control) == expected, "style oracle does not describe the exact final text");
	Require(control.GetEndStyled() == control.GetTextLength(), "styling did not reach the final byte");
}

void RequireNaturalPaints(Fixture const& fixture, int previous_paints,
						  std::initializer_list<StyledChunk> chunks) {
	Require(fixture.paints > previous_paints, "synchronized text did not naturally invalidate and paint");
	std::string expected_text;
	std::vector<int> expected_styles;
	for (auto const& chunk : chunks) {
		expected_text += chunk.text;
		expected_styles.insert(expected_styles.end(), chunk.text.size(), chunk.style);
	}
	Require(!fixture.painted_snapshots.empty(), "native paint produced no captured snapshot");
	for (auto const& snapshot : fixture.painted_snapshots) {
		Require(snapshot.text == expected_text, "native paint observed stale or partial synchronized text");
		Require(snapshot.styles == expected_styles, "native paint observed stale or partial syntax styles");
	}
}

void RequireIndicators(SubsStyledTextEditCtrl& control, int swatch_begin, int swatch_end,
					   int swatch_color, int space) {
	for (int byte = 0; byte < control.GetTextLength(); ++byte) {
		int const expected_swatch = byte >= swatch_begin && byte < swatch_end
										? wxSTC_INDICVALUEBIT | swatch_color
										: 0;
		Require(control.IndicatorValueAt(10, byte) == expected_swatch,
				"stale or incorrect color swatch at byte " + std::to_string(byte));
		int const space_indicators = control.IndicatorAllOnFor(byte) & ((1 << 4) | (1 << 7));
		Require(space_indicators == (byte == space ? 1 << 4 : 0),
				"stale or incorrect space marker at byte " + std::to_string(byte));
	}
}

void NumericAndStructuralStyles() {
	namespace style = agi::ass::SyntaxStyle;
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("{\\pos(1,2)\\c&H0000FF&}A B");
	RequireStyles(control, {{.text = "{", .style = style::OVERRIDE}, {.text = "\\", .style = style::PUNCTUATION}, {.text = "pos", .style = style::TAG}, {.text = "(", .style = style::PUNCTUATION}, {.text = "1", .style = style::PARAMETER}, {.text = ",", .style = style::PUNCTUATION}, {.text = "2", .style = style::PARAMETER}, {.text = ")\\", .style = style::PUNCTUATION}, {.text = "c", .style = style::TAG}, {.text = "&H0000FF&", .style = style::PARAMETER}, {.text = "}", .style = style::OVERRIDE}, {.text = "A B", .style = style::NORMAL}});
	RequireIndicators(control, 14, 20, 0x0000FF, 23);

	control.SetTextTo("{\\pos(120,-24)\\c&H00FF00&}A B");
	std::initializer_list<StyledChunk> const numeric_styles = {{.text = "{", .style = style::OVERRIDE}, {.text = "\\", .style = style::PUNCTUATION}, {.text = "pos", .style = style::TAG}, {.text = "(", .style = style::PUNCTUATION}, {.text = "120", .style = style::PARAMETER}, {.text = ",", .style = style::PUNCTUATION}, {.text = "-24", .style = style::PARAMETER}, {.text = ")\\", .style = style::PUNCTUATION}, {.text = "c", .style = style::TAG}, {.text = "&H00FF00&", .style = style::PARAMETER}, {.text = "}", .style = style::OVERRIDE}, {.text = "A B", .style = style::NORMAL}};
	RequireStyles(control, numeric_styles);
	RequireIndicators(control, 18, 24, 0x00FF00, 27);

	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
	RequireStyles(control, {{.text = "{\\pos(120,-24)\\c&H00FF00&}A B", .style = style::NORMAL}});
	RequireIndicators(control, 18, 24, 0x00FF00, 27);
	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
	RequireStyles(control, numeric_styles);
	RequireIndicators(control, 18, 24, 0x00FF00, 27);

	control.SetTextTo("{\\b1}A\\NB");
	RequireStyles(control, {{.text = "{", .style = style::OVERRIDE}, {.text = "\\", .style = style::PUNCTUATION}, {.text = "b", .style = style::TAG}, {.text = "1", .style = style::PARAMETER}, {.text = "}", .style = style::OVERRIDE}, {.text = "A", .style = style::NORMAL}, {.text = "\\N", .style = style::LINE_BREAK}, {.text = "B", .style = style::NORMAL}});
	RequireIndicators(control, 0, 0, 0, -1);
	control.SetTextTo("A B");
	RequireStyles(control, {{.text = "A B", .style = style::NORMAL}});
	RequireIndicators(control, 0, 0, 0, 1);
	Require(fixture.text_modifications == 0, "styling exposed a text-edit notification");
}

void Utf8StylesAndIndependentIndicators() {
	namespace style = agi::ass::SyntaxStyle;
	Fixture fixture;
	auto& control = *fixture.control;
	std::string const sample = "A\xe4\xb8\xad" "e\xcc\x81\xf0\x9f\x98\x80";
	control.SetTextTo(sample + "\\N{\\b1");
	RequireStyles(control, {{.text = sample, .style = style::NORMAL}, {.text = "\\N", .style = style::LINE_BREAK}, {.text = "{\\b1", .style = style::NORMAL}});
	control.SetIndicatorCurrent(15);
	control.IndicatorFillRange(1, 3);
	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
	for (int byte = 0; byte < control.GetTextLength(); ++byte) {
		Require((control.IndicatorValueAt(15, byte) != 0) == (byte >= 1 && byte < 4), "unrelated indicator changed");
	}
	control.SetTextTo("");
	RequireStyles(control, {});
}

void FirstPaintAfterSplice() {
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("color colour");
	fixture.DrainPaintWithoutRefresh();
	// Compare the first natural paint after a splice with a full restyle of the same bytes.
	auto splice = [&](int start, int length, std::string const& inserted) {
		auto const expected = Text(control).replace(start, length, inserted);
		fixture.painted_snapshots.clear();
		control.SetTargetRange(start, start + length);
		control.ReplaceTargetRaw(inserted.c_str(), static_cast<int>(inserted.size()));
		fixture.DrainPaintWithoutRefresh();
		Require(!fixture.painted_snapshots.empty(), "no natural paint after replacement");
		auto const first = fixture.painted_snapshots.front();
		Require(first.text == expected, "first paint has stale UTF-8 bytes");
		Require(control.GetEndStyled() == control.GetTextLength(), "replacement left an unstyled suffix");
		if (expected.empty()) {
			Require(first.styles.empty() && first.indicators.empty(), "empty paint retained styles");
			return;
		}
		fixture.painted_snapshots.clear();
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
		fixture.DrainPaintWithoutRefresh();
		Require(!fixture.painted_snapshots.empty(), "no reference paint after full restyle");
		Require(first == fixture.painted_snapshots.back(), "first paint differs from full styles or indicators");
	};
	std::string const prefix = "{\\c&H123456&}e\xcc\x81\xf0\x9f\x98\x80 ";
	splice(0, 0, prefix);
	splice(control.GetTextLength(), 0, " colour");
	splice(static_cast<int>(prefix.size()), 5, "colour");
	splice(0, static_cast<int>(prefix.size()), "");
	splice(control.GetTextLength() - 7, 7, "");
	splice(0, control.GetTextLength(), "");
}

void LanguageWrites() {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Start = 500;
	line.End = 2500;
	line.Text = ass_cases::SplitBorder;
	auto event = InspectEvent(file, line, ParseDialogueText(line.Text.get()), Target::Libass);
	auto writes = [](Evaluation const& evaluation, size_t node) {
		return FormatLanguageWrites(HoverAt(evaluation, evaluation.tree->Tags().at(node).name.start).value());
	};
	auto const reset = ParseDialogueText(R"({\rAbsent}A)");
	Require(writes(InspectEvent(file, line, reset, Target::Libass).At(1000), 0).Contains(wxS("event style")), "missing reset fallback not explained");
	Require(writes(Evaluate(reset, {.target = Target::Libass}), 0).Contains(wxS("incomplete")), "partial table treated as a missing style");
	Require(writes(Evaluate(reset, {.target = Target::Libass, .unknown_styles = {"Absent"}}), 0).Contains(wxS("ambiguous")), "ambiguous reset not explained");
	auto border = writes(event.At(1000), 3);
	Require(border.Contains(wxS("X = 8")) && border.Contains(wxS("Y = 6")) && border.Contains(wxS("\\xbord6")) && border.Contains(wxS("\\bord2")),
		"missing separate border writes or sources: " + std::string(border.utf8_str()));
	Require(writes(event.At({}), 3).Contains(wxS("video time")), "missing animation time not explained");
	line.Text = R"({\alpha&H80&\1a&H20&\alpha&H40&}A)";
	auto alpha = InspectEvent(file, line, ParseDialogueText(line.Text.get()), Target::Libass).At(1000);
	auto tip = writes(alpha, 2);
	Require(tip.Contains(wxS("1a = 64")) && tip.Contains(wxS("2a = 64")) && tip.Contains(wxS("3a = 64")) && tip.Contains(wxS("4a = 64"))
		&& tip.Contains(wxS("32")) && tip.Contains(wxS("128")) && tip.Contains(wxS("\\1a&H20&")) && tip.Contains(wxS("\\alpha&H80&")), "alpha sources missing");
	Require(writes(alpha, 0).Contains(wxS("overridden")), "superseded write presented as final");
	auto same = Evaluate(ParseDialogueText(R"({\bord2\xbord2\bord4}A)"), {.target = Target::Libass});
	auto equal = writes(same, 2);
	Require(equal.Contains(wxS("X = 4")) && equal.Contains(wxS("Y = 4")) && equal.Contains(wxS("\\xbord2"))
		&& equal.Contains(wxS("\\bord2")), "equal values concealed different sources");
	auto colors = Evaluate(ParseDialogueText(R"({\1c&HFFFFFF&\1c&HFFFFFE&}A)"), {.target = Target::Libass});
	auto color = writes(colors, 1);
	Require(color.Contains(wxS("= &HFFFFFE&")) && color.Contains(wxS("previous value &HFFFFFF&")), "adjacent colors lost precision");
	auto recovered = Evaluate(ParseDialogueText(R"({\bord(8)}A)"), {.target = Target::Libass});
	auto axes = writes(recovered, 0);
	Require(axes.Contains(wxS("X = 8")) && axes.Contains(wxS("Y = 8")), "parenthesized border lost its recovered axes");
	auto unknown = Evaluate(ParseDialogueText(R"({\bord((8))}A)"), {.target = Target::Libass});
	Require(writes(unknown, 0).Contains(wxS("could not be evaluated")), "unsupported border presented as known");
}

void TemplateCallTip() {
	AssFile file;
	file.LoadDefault();
	auto first = &file.Events.front();
	first->Text = R"({\pos(1,2)})";
	auto other = new AssDialogue;
	other->Text = first->Text;
	other->Comment = true;
	other->Effect = "template line";
	file.Events.push_back(*other);
	SelectionController selection(&file);
	selection.SetSelectionAndActive({first}, first);
	Fixture fixture;
	auto& control = *fixture.control;
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	OPT_SET("App/Call Tips")->SetBool(true);
	wxIdleEvent idle;
	for (auto line : {first, other, first}) {
		selection.SetSelectionAndActive({line}, line);
		control.SetTextTo(line->Text.get(), line->Effect.get());
		control.GetEventHandler()->ProcessEvent(idle);
		Require(!control.CallTipActive(), "switching template mode opened a tip at the restored caret");
		control.GotoPos(line == first ? 6 : 7);
		control.GetEventHandler()->ProcessEvent(idle);
		Require(control.CallTipActive() == (line == first), line == first ? "legacy tip missing" : "template retained legacy tip");
	}
}

void MouseAt(SubsStyledTextEditCtrl& control, wxPoint point) {
	wxMouseEvent move(wxEVT_MOTION);
	move.SetPosition(point);
	control.GetEventHandler()->ProcessEvent(move);
}

void LeaveEditor(SubsStyledTextEditCtrl& control) {
	wxMouseEvent leave(wxEVT_LEAVE_WINDOW);
	control.GetEventHandler()->ProcessEvent(leave);
}

bool WaitForTip(SubsStyledTextEditCtrl& control, bool visible, std::chrono::milliseconds timeout) {
	wxEventLoop loop;
	wxEventLoopActivator activate(&loop);
	auto deadline = std::chrono::steady_clock::now() + timeout;
	while (control.CallTipActive() != visible && std::chrono::steady_clock::now() < deadline) {
		loop.DispatchTimeout(20);
	}
	return control.CallTipActive() == visible;
}

void HoverOver(SubsStyledTextEditCtrl& control, int byte) {
	MouseAt(control, control.PointFromPosition(byte));
	Require(!control.CallTipActive(), "another tip was already visible before hover");
	Require(WaitForTip(control, true, std::chrono::milliseconds(1500)), "hover did not open at byte " + std::to_string(byte));
}

void SignatureHints() {
	using namespace aegisub::ass;
	Fixture fixture;
	auto& control = *fixture.control;
	OPT_SET("App/Call Tips")->SetBool(true);
	std::string const source = R"({\fade(,1000,0)}A)";
	control.SetTextTo(source);
	control.GotoPos(9);
	auto const edits = fixture.text_modifications;
	wxIdleEvent idle;
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "legacy fade tip missing");
	control.CallTipCancel();
	Require(!control.CallTipActive() && Text(control) == source && !control.CanUndo(), "legacy cancel edited text");
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetReadOnly(true);
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "caret hint missing before hover");
	control.CallTipCancel();
	HoverOver(control, 9);
	LeaveEditor(control);
	Require(!control.CallTipActive(), "read-only hover remained after leaving the editor");
	control.GetEventHandler()->ProcessEvent(idle);
	Require(!control.CallTipActive(), "leaving a hover reopened a dismissed caret hint");
	Require(Text(control) == source && control.GetCurrentPos() == 9
		&& fixture.text_modifications == edits && !control.CanUndo(), "hover cancel changed the buffer");

	auto check = [](std::string const& text, size_t pos, wxString const& signature) {
		auto tree = ParseDialogueText(text);
		for (auto target : LanguageTargets{.mod = true}.Models()) {
			std::vector<TextSpan> scope;
			auto result = FormatLanguageHints({Evaluate(tree, {.target = target})}, pos, &scope);
			Require(result.Contains(signature), "wrong signature at " + std::to_string(pos) + ": " + std::string(result.utf8_str()));
		}
	};
	check(source, 9, wxS("\\fade(Fade-in duration (ms),Fade-out duration (ms)) [Fade-in duration (ms)]"));
	check(R"({\fad(10,20)})", 9, wxS("\\fad(Fade-in duration (ms),Fade-out duration (ms)) [Fade-out duration (ms)]"));
	check(R"({\fad(255,0,128,0,100,200,300)})", 10, wxS("\\fad(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out) [Middle Alpha]"));
	check(R"({\fade(255,0,128,0,100,200,300)})", 11, wxS("\\fade(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out) [Middle Alpha]"));
	check(R"({\t(,2,,\bord3)}A)", 5, wxS("\\t(Acceleration,Tags) [Acceleration]"));
	std::string const nested = R"({\t(0,1000,\clip(0,0,80,80))}ABC)";
	for (auto pos : {6, 7, 8, 9, 10})
		check(nested, pos, wxS("\\t(Start Time,End Time,Tags) [End Time]"));
	check(nested, 11, wxS("\\t(Start Time,End Time,Tags) [Tags]"));
	check(nested, 5, wxS("\\t(Start Time,End Time,Tags) [Start Time]"));
	check(nested, 18, wxS("\\clip(X1,Y1,X2,Y2) [X1]"));
	check(nested, 19, wxS("\\clip(X1,Y1,X2,Y2) [Y1]"));
	check(nested, 20, wxS("\\clip(X1,Y1,X2,Y2) [Y1]"));
	check(nested, 21, wxS("\\clip(X1,Y1,X2,Y2) [X2]"));
	check(nested, 23, wxS("\\clip(X1,Y1,X2,Y2) [X2]"));
	check(nested, 24, wxS("\\clip(X1,Y1,X2,Y2) [Y2]"));
	check(R"({\fad(1,2,3)})", 10, wxS("\\fad(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out) [End Alpha]"));
	check(R"({\fade(1,2,3)})", 11, wxS("\\fade(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out) [End Alpha]"));
	check(R"({\clip(1,2,3)})", 11, wxS("\\clip(X1,Y1,X2,Y2) [X2]"));
	check(R"({\fad(1,2,3})", 10, wxS("\\fad(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out) [End Alpha]"));
	check(R"({\fade(1)})", 7, wxS("\\fade(Fade-in duration (ms),Fade-out duration (ms)) [Fade-in duration (ms)]"));
	check(nested, 12, wxS("\\clip(X1,Y1,X2,Y2) [X1]"));
	check(nested, 26, wxS("[Y2]"));
	check(R"({\move(1,2,3,4,5,6)})", 17, wxS("[End Time]  ms"));
	check(R"({\kt20})", 4, wxS("start  cs"));
	check(R"({\bord})", 5, wxS("leave empty to reset"));
	check(nested, 27, wxS("\\t(Start Time,End Time,Tags) [Tags]"));
	check(R"({\t(0,1000, \clip(0,0,80,80))})", 12, wxS("\\t(Start Time,End Time,Tags) [Tags]"));
}

void LineSwitchCallTip() {
	AssFile file;
	file.LoadDefault();
	auto *plain = &file.Events.front();
	plain->Text = "甲乙丙丁戊己庚辛";
	auto *tagged = new AssDialogue;
	tagged->Text = R"({\pos(1,2)}A)";
	file.Events.push_back(*tagged);
	auto *same = new AssDialogue;
	same->Text = tagged->Text;
	file.Events.push_back(*same);
	SelectionController selection(&file);
	Fixture fixture;
	auto& control = *fixture.control;
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	agi::signal::Connection active = selection.AddActiveLineListener([&](AssDialogue *line) { control.SetTextTo(line->Text.get()); });
	wxIdleEvent idle;
	auto switch_line = [&](AssDialogue *line, int pos) {
		selection.SetSelectionAndActive({line}, line);
		RequireCaret(control, pos);
		Require(!control.CallTipActive(), "line change opened a synchronous tip");
		fixture.DrainPaintWithoutRefresh();
		control.GetEventHandler()->ProcessEvent(idle);
		Require(!control.CallTipActive(), "restoring the caret opened a tip on idle");
	};
	OPT_SET("App/Call Tips")->SetBool(true);
	for (bool hints : {false, true}) {
		OPT_SET("App/ASS Language Hints")->SetBool(hints);
		selection.SetSelectionAndActive({plain}, plain);
		control.GotoPos(18);
		switch_line(tagged, 6);
		control.GotoPos(7);
		control.GetEventHandler()->ProcessEvent(idle);
		Require(control.CallTipActive(), "moving the caret into a parameter lost its signature");
		switch_line(same, 7);
	}
	HoverOver(control, 3);
	switch_line(tagged, 7);
	// Clicking the restored position requests help even when the caret does not move.
	wxMouseEvent down(wxEVT_LEFT_DOWN);
	wxMouseEvent up(wxEVT_LEFT_UP);
	down.SetPosition(control.PointFromPosition(7));
	down.SetLeftDown(true);
	up.SetPosition(down.GetPosition());
	control.ProcessWindowEvent(down);
	control.ProcessWindowEvent(up);
	RequireCaret(control, 7);
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "clicking the restored caret did not show the signature");
	OPT_SET("App/Call Tips")->SetBool(false);
	plain->Text = R"({\bord8px}A)";
	switch_line(plain, 7);
	Require(control.IndicatorValueAt(11, 7) != 0, "line switch hid the diagnostic marker");
	control.GotoPos(8);
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "moving into a diagnostic lost its explanation");
}

void MouseHover() {
	using namespace std::chrono_literals;
	AssFile file;
	file.LoadDefault();
	SelectionController selection(&file);
	auto *line = &file.Events.front();
	selection.SetSelectionAndActive({line}, line);
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("甲 乙");
	fixture.DrainPaintWithoutRefresh();
	auto left = control.PointFromPosition(3);
	auto right = control.PointFromPosition(4);
	// The right half of the space has the next caret position, but is still part of the marker.
	auto point = wxPoint(right.x - 1, left.y + (control.TextHeight(0) / 2));
	Require(point.x > left.x && control.PositionFromPoint(point) == 4, "space has no trailing hit area");
	MouseAt(control, point);
	Require(!control.CallTipActive(), "passing over a marker opened a tip immediately");
	Require(WaitForTip(control, true, 1500ms), "right half of a marked space missed the hover");
	MouseAt(control, {left.x + 1, point.y});
	Require(control.CallTipActive(), "motion within the same marker dismissed the tip");
	LeaveEditor(control);
	Require(!control.CallTipActive(), "marker tip survived leaving the editor");

	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1, .video_ms = 24}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetTextTo(R"({\bord5}甲{\r}乙\N丙)");
	auto tag = control.PointFromPosition(3);
	MouseAt(control, tag);
	LeaveEditor(control);
	Require(!WaitForTip(control, true, 650ms), "pending hover opened after leaving the editor");
	MouseAt(control, tag);
	Require(WaitForTip(control, true, 1500ms) && control.IndicatorValueAt(13, 8) != 0, "tag hover missing after re-entry");
	MouseAt(control, control.PointFromPosition(control.GetTextLength() - 3));
	Require(!control.CallTipActive() && control.IndicatorValueAt(13, 8) == 0, "moving to plain text retained a tag or its scope");
	Require(!WaitForTip(control, true, 650ms), "plain dialogue after a reset showed a style-only tip");
	HoverOver(control, 8);
	Require(control.IndicatorValueAt(13, 8) == 0, "text hover retained tag scope");
	HoverOver(control, 3);
	Require(control.IndicatorValueAt(13, 8) != 0, "returning to the tag lost its scope");
	Require(WaitForTip(control, false, 6500ms) && control.IndicatorValueAt(13, 8) == 0, "stationary hover or scope did not expire");
}

void TextHover() {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	file.Styles.front().outline_w = 2;
	auto *alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 5;
	file.Styles.push_back(*alt);
	auto& line = file.Events.front();
	line.End = 2000;
	auto hint = [&](std::string const& text, size_t from_end, std::optional<int> time = {}) {
		auto events = InspectTargets(file, line, ParseDialogueText(text), LanguageTargets{}.Models());
		std::vector<Evaluation> models;
		for (auto const& event : events) models.push_back(event.At(time));
		return FormatTextHover(models, events, text.size() - from_end);
	};
	for (size_t end : {1U, 2U}) {
		auto tip = hint(R"({\rAlt\bord9\bord}ABC)", end);
		Require(tip.Contains(wxS("libass  5")) && tip.Contains(wxS("VSFilter  2")) && tip.Contains(wxS("\\rAlt"))
			&& tip.Contains(wxS("\\bord")) && !tip.Contains(wxS("\\bord9")), "wrong final border: " + std::string(tip.utf8_str()));
	}
	alt->outline_w = 2;
	auto equal = hint(R"({\rAlt\bord9\bord}ABC)", 1);
	Require(equal.Contains(wxS("libass  2")) && equal.Contains(wxS("VSFilter  2")), "equal values hid different style sources");
	Require(hint(R"({\fs42\bord4\shad6\fsp3\fscx120\fscy130\frz30\i1\b1}A)", 1).Contains(wxS("more fields")), "long hover did not fold");
	Require(hint("ABC", 1).empty() && hint(R"(甲\N乙)", 3, 24).empty(), "plain text showed only the event style or time");
	Require(hint(R"({\fs40\r}ABC)", 2).empty(), "reset text kept a redundant hover");
	auto changed = hint(R"({\fs40}ABC)", 1, 24);
	Require(changed.Contains(wxS("Default")) && changed.Contains(wxS("40")) && changed.Contains(wxS("24 ms")), "changed text lost its style context");
	Require(hint(R"({\fad(1000,0)}ABC)", 1).Contains(wxS("video time")), "unsampled fade was static");
	auto fade = hint(R"({\fad(1000,0)}ABC)", 1, 0);
	Require(fade.Contains(wxS("255")) && fade.Contains(wxS("0 ms")), "composed alpha missing");
	Require(hint(R"({\p1}m 0 0 l 10 20)", 1).empty(), "drawing received a text hover");
	file.Styles.front().name = "Alt";
	alt->outline_w = 5;
	line.Style = "Alt2";
	auto alias = hint("ABC", 1);
	Require(alias.Contains(wxS("libass  Cannot resolve style Alt2")) && alias.Contains(wxS("VSFilter  Event style  Alt2")),
		"target-specific style alias hidden: " + std::string(alias.utf8_str()));
	line.Style = "Absent";
	auto missing = hint("ABC", 1);
	Require(missing.Contains(wxS("Cannot resolve style Absent")) && !missing.Contains(wxS("more fields")), "missing style repeated for every field");
}

void LanguageComparison() {
	using namespace aegisub::ass;
	auto compare = [](std::string_view source, std::string_view tag, int time, bool mod = false) {
		auto tree = ParseDialogueText(std::string(source));
		std::vector<Evaluation> models;
		for (auto target : LanguageTargets{.mod = mod}.Models())
			models.push_back(Evaluate(tree, {.target = target, .event = {.border = 2, .scale_x = 100},
				.styles = {{"Alt", {.border = 5}}}, .relative_ms = time, .duration_ms = 2000}));
		std::vector<TextSpan> spans;
		auto result = FormatLanguageHints(models, source.rfind(tag), &spans);
		if (source == ass_cases::E14) Require(!spans.empty(), "compatible scale lost its scope");
		std::ranges::reverse(models);
		spans.clear();
		auto reversed = FormatLanguageHints(models, source.rfind(tag), &spans);
		Require(reversed.Contains(wxS("VSFilter")) && reversed.Contains(wxS("libass")), "reordering lost a target");
		return result;
	};
	auto check = [](wxString const& tip, wxString const& a, wxString const& b) {
		Require(tip.Contains(a) && tip.Contains(b), "wrong comparison: " + std::string(tip.utf8_str()));
	};
	check(compare(R"({\org(-1,2)}A)", "org", 0), wxS("Origin (-1, 2)"), wxS("libass / VSFilter"));
	check(compare(R"({\iclip(-1,2,30,40)}A)", "iclip", 0), wxS("Inverse rectangle"), wxS("(-1, 2, 30, 40)"));
	check(compare(R"({\clip(2,m 0 0 l 16 0 16 80 0 80)}A)", "clip", 0), wxS("Vector clip"), wxS("scale 2"));
	check(compare(R"({\org(1,no)}A)", "org", 0), wxS("coordinates"), wxS("libass / VSFilter"));
	auto motion = compare(R"({\move(80,80,400,80,999.9,1000.9)}A)", "move", 1000, true);
	auto origin = compare(ass_cases::R02, "rAlt", 500);
	auto outer = compare(ass_cases::O12, "t(", 1000, true);
	auto compatible = compare(ass_cases::E14, "fsc", 500, true);
	auto zero = compare(R"({\fe-0}A)", "fe", 0);
	auto bad = compare(R"({\fe-bad}A)", "fe", 0);
	Require(!zero.Contains(wxS("depend on")) && !bad.Contains(wxS("depend on")), "invalid or zero encoding treated as negative");
	check(motion, wxS("(400, 80)"), wxS("libass / VSFilter / VSFilterMod"));
	check(origin, wxS("libass  "), wxS("VSFilter  "));
	auto split = origin.find(wxS("VSFilter  "));
	check(origin.substr(0, split), wxS("xbord = 5"), wxS("ybord = 5"));
	Require(!origin.substr(split).Contains(wxS("xbord")), "VSFilter retained the reset as border source");
	auto mod_start = outer.find(wxS("VSFilterMod  "));
	Require(mod_start != wxString::npos && outer.substr(mod_start).Contains(wxS(" fscx")), "Mod lost the affected scale field");
	auto standard = outer.substr(0, mod_start);
	Require(standard.Contains(wxS("\\fscx200")) && !standard.Contains(wxS(" fscx")) && standard.Contains(wxS("Read as")),
		"transform source and affected fields disagree: " + std::string(outer.utf8_str()));
	check(compatible, wxS("X = 100"), wxS("X = 150"));
	Require(!compatible.Contains(wxS("bytes [")) && compatible.Contains(wxS("\\fsc")), "hover lost the tag source");
	check(zero, wxS("libass / VSFilter  "), wxS("fe = 0"));
	check(bad, wxS("libass / VSFilter  "), wxS("parameter format"));
	auto reset = compare(ass_cases::ResetBorder, "bord", 500);
	check(reset, wxS("X = 5"), wxS("X = 2 from the event style"));
	check(reset, wxS("\\rAlt"), wxS("\\bord9"));
	auto constant = compare(ass_cases::ConstantRed, "1c", 3, true);
	check(constant, wxS("= &H0000FE&"), wxS("= &H0000FF&"));
	Require(constant.Contains(wxS("VSFilter / VSFilterMod")), "equal channel models did not agree");
	check(compare(ass_cases::ConstantRed, "1c", 3), wxS("= &H0000FE&"), wxS("= &H0000FF&"));
	check(compare(R"(A{\fad(1000,0)}B)", "fad", 500), wxS("libass  "), wxS("VSFilter  "));
	auto scope = compare(ass_cases::O12, "fscx", 1000, true);
	check(scope, wxS("libass / VSFilter  "), wxS("VSFilterMod  "));
	check(scope, wxS("X = 200"), wxS("X = 150"));
	check(compare(ass_cases::SplitBorder, "bord", 500), wxS("libass / VSFilter  "), wxS("Y = 6"));
	check(compare(ass_cases::S03, "pos", 500), wxS("libass / VSFilter  "), wxS("earlier position"));
	check(compare(R"({\fe-1\bord3}A)", "fe", 0), wxS("VSFilter  "), wxS("depend on the VSFilter build"));
}

void ReferenceNavigation() {
	AssFile file;
	file.LoadDefault();
	auto style = new AssStyle;
	style->name = "中文 样式";
	file.Styles.push_back(*style);
	auto first = &file.Events.front();
	first->Text = R"(甲😀{\r中文 样式\bord2}乙{\r中文 样式}丙)";
	auto second = new AssDialogue;
	second->Style = style->name;
	second->Text = first->Text.get().substr(0, 7);
	file.Events.push_back(*second);
	auto third = new AssDialogue;
	third->Text = second->Text;
	file.Events.push_back(*third);
	file.Folding().Rebuild(file);
	Require(file.Folding().Create(file, 0, 2) && file.Folding().SourceToDisplay(1) == -1, "hidden reference setup");
	uint64_t document = 1;
	SelectionController selection(&file);
	selection.SetSelectionAndActive({first, third}, first);
	Fixture fixture;
	auto& control = *fixture.control;
	control.Language().BindLanguageDocument(file, selection, [&] { return LanguageViewState{.document = document, .revision = 1}; });
	agi::signal::Connection active = selection.AddActiveLineListener([&](AssDialogue *line) {
		// Exercise both the host Lua lexer and a code row excluded by the ASS analyzer alone.
		control.SetCodeMode(line->Comment && line->Effect.get() == "code once");
		control.SetTextTo(line->Text.get(), line->Effect.get());
	});
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetTextTo(first->Text.get());
	control.SetAnchor(23);
	control.SetCurrentPos(10);
	Require(control.GetAnchor() == 23 && control.GetCurrentPos() == 10, "reverse selection setup");
	auto run = [](wxMenu& menu, wxString const& label) {
		for (auto item : menu.GetMenuItems()) {
			if (!item->GetItemLabelText().StartsWith(label)) continue;
			wxCommandEvent event(wxEVT_MENU, item->GetId());
			menu.ProcessEvent(event);
			return true;
		}
		return false;
	};
	auto invoke = [&](wxString const& label) {
		wxMenu menu;
		control.Language().AppendLanguageActions(menu);
		Require(run(menu, label), "missing navigation action " + std::string(label.utf8_str()));
	};
	auto find = wxS("Select all lines referencing");
	auto next = wxS("Next style reference");
	auto back = wxS("Return to original position");
	invoke(find);
	Require(selection.GetSelectedSet() == Selection{first, second}, "reference group lost event style");
	invoke(next);
	Require(control.GetAnchor() == 10 && control.GetCurrentPos() == 23, "first reset range");
	invoke(next);
	Require(control.GetAnchor() == static_cast<int>(first->Text.get().rfind(style->name)), "second reset range");
	invoke(next);
	Require(selection.GetActiveLine() == second && control.GetAnchor() == control.GetCurrentPos(), "style column acquired text");
	wxMenu stale;
	control.Language().AppendLanguageActions(stale);
	OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(false);
	OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(true);
	Require(run(stale, next) && selection.GetActiveLine() == second, "target change revived stale results");
	invoke(back);
	Require(selection.GetActiveLine() == first && selection.GetSelectedSet() == Selection{first, third}, "lost original grid selection");
	Require(control.GetAnchor() == 23 && control.GetCurrentPos() == 10 && !control.CanUndo(), "lost selection direction");
	auto jump = [&] { control.Language().NavigateVideoSource(second->Id, second->Text.get(), {}, &control); };
	jump();
	Require(selection.GetActiveLine() == second && control.GetCurrentPos() == 0, "video row jump did not collapse selection");
	invoke(find);
	invoke(next);
	invoke(back);
	Require(selection.GetSelectedSet() == Selection{first, third} && control.GetAnchor() == 23 && control.GetCurrentPos() == 10, "style lookup replaced video origin");
	invoke(find);
	jump();
	OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(false);
	invoke(back);
	Require(selection.GetSelectedSet() == Selection{first, third} && control.GetAnchor() == 23 && control.GetCurrentPos() == 10, "video lookup replaced style origin");
	OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(true);
	for (auto effect : {"template line", "code once", "code line"}) {
		second->Comment = true;
		second->Effect = effect;
		file.Commit("karaoke", AssFile::COMMIT_DIAG_META, -1, second);
		invoke(find);
		invoke(next);
		invoke(next);
		invoke(next);
		Require(selection.GetActiveLine() == second, "missed karaoke reference");
		invoke(next);
		Require(selection.GetActiveLine() == first && control.GetAnchor() == 10, "could not leave karaoke reference");
		invoke(next);
		invoke(next);
		invoke(back);
		Require(selection.GetActiveLine() == first && control.GetAnchor() == 23 && control.GetCurrentPos() == 10,
			"could not return from karaoke reference");
	}
	second->Comment = false;
	second->Effect = "";
	file.Commit("restore", AssFile::COMMIT_DIAG_META, -1, second);
	invoke(find);
	invoke(next);
	invoke(next);
	invoke(next);
	wxMenu expired;
	control.Language().AppendLanguageActions(expired);
	file.Commit("metadata", AssFile::COMMIT_DIAG_META, -1, second);
	Require(run(expired, next) && run(expired, back) && selection.GetActiveLine() == second, "commit revived stale navigation");
	control.GotoPos(0);
	invoke(find);
	wxMenu replaced;
	control.Language().AppendLanguageActions(replaced);
	++document;
	Require(run(replaced, next) && selection.GetActiveLine() == second, "document change reused reference ids");

	// The third row has identical text but must not replace a deleted origin.
	control.SetTextTo(second->Text.get());
	control.GotoPos(0);
	invoke(find);
	invoke(next);
	Require(selection.GetActiveLine() == first, "failed to leave the origin before deletion");
	wxMenu removed;
	control.Language().AppendLanguageActions(removed);
	file.Events.erase_and_dispose(file.Events.iterator_to(*second), [](AssDialogue *row) { delete row; });
	file.Commit("remove origin", AssFile::COMMIT_DIAG_ADDREM);
	Require(run(removed, back) && run(removed, next) && selection.GetActiveLine() == first,
		"deleted origin reused a row with identical text");

	wxMenu detached;
	{
		Fixture temporary;
		auto& editor = *temporary.control;
		editor.Language().BindLanguageDocument(file, selection, [&] { return LanguageViewState{.document = document, .revision = 2}; });
		editor.SetTextTo(first->Text.get());
		editor.GotoPos(10);
		wxMenu lookup;
		editor.Language().AppendLanguageActions(lookup);
		Require(run(lookup, find), "missing lookup for detached control");
		editor.Language().AppendLanguageActions(detached);
	}
	selection.SetSelectionAndActive({third}, third);
	Require(run(detached, next) && run(detached, back) && selection.GetActiveLine() == third,
		"navigation outlived its editor");
}

void LanguageResetAlias() {
	AssFile file;
	file.LoadDefault();
	for (int width : {3, 7}) {
		auto *style = new AssStyle;
		style->name = "Foo";
		style->outline_w = width;
		style->UpdateData();
		file.Styles.push_back(*style);
	}
	auto *first = &file.Events.front();
	first->Text = R"({\rFoo2}A{\rFoo2}B)";
	auto *second = new AssDialogue;
	second->Style = "Foo2";
	file.Events.push_back(*second);
	file.Events.push_back(*new AssDialogue);
	SelectionController selection(&file);
	selection.SetSelectionAndActive({first}, first);
	Fixture fixture;
	auto& control = *fixture.control;
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1, .video_ms = 0}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	OPT_SET("App/ASS Language Targets/libass")->SetBool(true);
	OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(false);
	OPT_SET("App/ASS Language Targets/VSFilterMod")->SetBool(false);
	control.SetTextTo(first->Text.get());
	control.GotoPos(3);
	int opened = -1;
	control.Language().SetStyleOpener([&](int index) { opened = index; });
	wxMenu missing;
	control.Language().AppendLanguageActions(missing);
	OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(true);
	wxMenu both;
	control.Language().AppendLanguageActions(both);
	Require(both.GetMenuItemCount() == missing.GetMenuItemCount() + 3, "expected only VSFilter to resolve Foo2");
	for (size_t offset : {2U, 1U}) {
		auto *item = both.FindItemByPosition(both.GetMenuItemCount() - offset);
		wxCommandEvent event(wxEVT_MENU, item->GetId());
		both.ProcessEvent(event);
	}
	Require(opened == 1, "Foo2 did not open the displaced Foo definition");
	Require(selection.GetSelectedSet() == Selection{first, second}, "Foo2 references did not match the target index");
}

void AutomaticLanguageCompletion() {
	AssFile file;
	file.LoadDefault();
	auto *line = &file.Events.front();
	SelectionController selection(&file);
	selection.SetSelectionAndActive({line}, line);
	Fixture fixture;
	auto& control = *fixture.control;
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	control.Bind(wxEVT_STC_MODIFIED, [&](wxStyledTextEvent& event) {
		if (event.GetModificationType() & (wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT)) {
			line->Text = Text(control);
		}
		event.Skip();
	});
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	auto key = [&](int code) {
		wxKeyEvent event(wxEVT_CHAR_HOOK);
		event.m_keyCode = code;
		event.SetControlDown(code == WXK_SPACE);
		control.GetEventHandler()->ProcessEvent(event);
	};
	auto press = [&](int code) {
		key(code);
		wxKeyEvent event(wxEVT_KEY_DOWN);
		event.m_keyCode = code;
		control.GetEventHandler()->ProcessEvent(event);
	};
	auto type = [&](char ch) {
		press(ch);
		wxKeyEvent event(wxEVT_CHAR);
		event.m_keyCode = event.m_uniChar = ch;
		control.GetEventHandler()->ProcessEvent(event);
	};
	type('\\');
	Require(Text(control) == "\\" && !control.AutoCompActive(), "plain text triggered completion");
	auto reset = [&] {
		line->Text = "甲{}";
		control.SetTextTo(line->Text.get());
		control.GotoPos(4);
	};
	reset();
	type('\\');
	Require(control.AutoCompActive(), "backslash did not open tag list");
	type('b');
	Require(control.AutoCompActive(), "first prefix character closed list");
	type('o');
	Require(control.AutoCompActive() && control.AutoCompGetCurrentText().StartsWith(wxS("bord"))
		&& Text(control) == R"(甲{\bo})", "tag list did not filter or accepted without confirmation");
	key(WXK_ESCAPE);
	Require(!control.AutoCompActive() && Text(control) == R"(甲{\bo})", "Escape changed prefix");
	key(WXK_SPACE);
	key(WXK_TAB);
	Require(Text(control) == R"(甲{\bord})" && !control.AutoCompActive(), "Tab failed or reopened completion");
	OPT_SET("App/Call Tips")->SetBool(true);
	wxIdleEvent idle;
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "no signature after an empty outline width");
	type('2');
	type('.');
	type('5');
	Require(Text(control) == R"(甲{\bord2.5})" && !control.AutoCompActive(), "outline width interrupted decimal input");
	reset();
	type('\\');
	type('a');
	type('n');
	Require(control.AutoCompActive() && control.AutoCompGetCurrentText().StartsWith(wxS("1"))
		&& control.AutoCompGetCurrentText().Contains(wxS("Bottom left")), "missing alignment direction");
	press(WXK_DOWN);
	Require(control.AutoCompGetCurrent() == 1, "Down did not select second alignment");
	press(WXK_UP);
	Require(control.AutoCompGetCurrent() == 0, "Up did not return to first alignment");
	key(WXK_RETURN);
	Require(Text(control) == R"(甲{\an1})", "Enter failed to insert alignment");
	control.Undo();
	Require(!control.AutoCompActive() && Text(control) == R"(甲{\an})", "undo did not restore prefix alone");
	reset();
	type('\\');
	type('f');
	type('s');
	Require(control.AutoCompActive() && control.AutoCompGetCurrentText().StartsWith(wxS("fs "))
		&& control.AutoCompGetCurrentText().Contains(wxS("Font size")), "font size hidden by longer tags");
	auto edits = fixture.text_modifications;
	key(WXK_TAB);
	Require(!control.AutoCompActive() && Text(control) == R"(甲{\fs})" && fixture.text_modifications == edits,
		"confirming the exact tag edited the buffer");
	type('4');
	type('2');
	Require(Text(control) == R"(甲{\fs42})" && !control.AutoCompActive(), "incorrect font size insertion point");
	reset();
	type('\\');
	type('r');
	Require(control.AutoCompActive() && control.AutoCompGetCurrentText().StartsWith(wxS("Default")), "missing reset style for " + Text(control));
	key(WXK_ESCAPE);
	reset();
	control.PasteText(R"(\an)");
	Require(!control.AutoCompActive(), "paste opened completion");
	control.Undo();
	Require(!control.AutoCompActive(), "undo opened completion");
	control.Redo();
	Require(!control.AutoCompActive() && Text(control) == R"(甲{\an})", "redo opened completion or lost text");
#ifdef __WXMSW__
	reset();
	::SendMessage(control.GetHandle(), WM_IME_STARTCOMPOSITION, 0, 0);
	type('\\');
	Require(control.IsComposing() && Text(control) == R"(甲{\})" && !control.AutoCompActive(), "IME opened completion");
	::SendMessage(control.GetHandle(), WM_IME_ENDCOMPOSITION, 0, 0);
	Require(!control.IsComposing() && !control.AutoCompActive(), "IME end reopened completion");
#endif
	reset();
	OPT_SET("App/ASS Language Hints")->SetBool(false);
	type('\\');
	Require(!control.AutoCompActive(), "disabled hints opened completion");
}

void LanguageCompletion() {
	AssFile file;
	file.LoadDefault();
	auto first = &file.Events.front();
	auto second = new AssDialogue;
	file.Events.push_back(*second);
	SelectionController selection(&file);
	selection.SetSelectionAndActive({first}, first);
	Fixture fixture;
	auto& control = *fixture.control;
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	auto key = [&](int code) {
		wxKeyEvent event(wxEVT_CHAR_HOOK);
		event.m_keyCode = code;
		event.SetControlDown(code == WXK_SPACE);
		control.GetEventHandler()->ProcessEvent(event);
	};
	auto request = [&](std::string const& text, int caret) {
		first->Text = text;
		control.SetTextTo(text);
		control.GotoPos(caret);
		key(WXK_SPACE);
	};
	std::string const source = R"(甲😀{\bo\an7}乙)";
	request(source, 11);
	Require(control.AutoCompActive(), "no tag candidates at byte 11 of " + source);
	key(WXK_ESCAPE);
	Require(!control.AutoCompActive() && Text(control) == source && !fixture.text_modifications, "cancel edited prefix");
	key(WXK_SPACE);
	key(WXK_RETURN);
	Require(Text(control) == R"(甲😀{\bord\an7}乙)" && fixture.text_modifications == 1, "tag completion was not one edit");
	RequireCaret(control, 13);
	request(R"(甲😀{\po}乙)", 11);
	control.AutoCompSelect(wxS("pos()"));
	key(WXK_NUMPAD_ENTER);
	Require(Text(control) == R"(甲😀{\pos()}乙)", "snippet duplicated delimiters");
	RequireCaret(control, 13);
	request(R"(甲😀{\an}乙)", 11);
	Require(control.AutoCompGetMaxHeight() >= 9, "keypad directions require scrolling");
	int alignment = 1;
	for (auto label : {"Bottom left", "Bottom center", "Bottom right", "Middle left", "Center", "Middle right", "Top left", "Top center", "Top right"}) {
		control.AutoCompSelect(wxString::Format(wxS("%d"), alignment++));
		Require(control.AutoCompGetCurrentText().Contains(wxString::FromAscii(label)), "wrong keypad direction");
	}
	request(R"(甲😀{\q}乙)", 10);
	control.AutoCompSelect(wxS("2"));
	Require(control.AutoCompGetCurrentText().Contains(wxS("No automatic wrapping")), "wrong wrap mode");
	request(R"(甲😀{\i}乙)", 10);
	Require(control.AutoCompGetCurrentText().Contains(wxS("Italic")) && control.AutoCompGetCurrentText().Contains(wxS("Disabled")), "wrong switch value");
	request(R"(甲😀{\3a}乙)", 11);
	Require(control.AutoCompGetCurrentText().Contains(wxS("Opaque")), "wrong alpha direction");
	control.AutoCompSelect(wxS("&HFF&"));
	Require(control.AutoCompGetCurrentText().Contains(wxS("Transparent")), "wrong transparent alpha");
	request(R"(甲😀{\an}乙)", 11);
	control.AutoCompSelect(wxS("7"));
	control.AutoCompComplete();
	Require(Text(control) == R"(甲😀{\an7}乙)", "list selection did not insert alignment");
	request(Text(control), 11);
	Require(!control.AutoCompActive(), "offered a second alignment");
	auto style = new AssStyle;
	style->name = "中文 样式";
	file.Styles.push_back(*style);
	request(R"(甲😀{\r中\bord2}乙)", 13);
	Require(control.AutoCompActive(), "Unicode style candidate missing");
	control.AutoCompComplete();
	Require(Text(control) == R"(甲😀{\r中文 样式\bord2}乙)", "style split or swallowed following tag");
	RequireCaret(control, 23);
	for (Selection const& invalid : {Selection{}, Selection{second}, Selection{first, second}}) {
		selection.SetSelectedSet(invalid);
		request(source, 11);
		Require(!control.AutoCompActive(), "completion ignored grid selection");
	}
	selection.SetSelectedSet({first});
	request(source, 11);
	selection.SetSelectedSet({second});
	selection.SetSelectedSet({first});
	key(WXK_RETURN);
	Require(!control.AutoCompActive() && Text(control) == source && second->Text.get().empty(), "stale Enter changed rows");
	auto unchanged = fixture.text_modifications;
	int list_type = 0;
	wxString selection_text;
	// Hold the actual Scintilla notification, then replay it against a newer request.
	control.Bind(wxEVT_STC_USERLISTSELECTION, [&](wxStyledTextEvent& event) {
		if (event.GetListCompletionMethod() == wxSTC_AC_COMMAND) {
			list_type = event.GetListType();
			selection_text = event.GetText();
		}
		else event.Skip();
	});
	request(source, 11);
	control.AutoCompComplete();
	Require(list_type > 0 && !selection_text.empty() && Text(control) == source, "user list inserted a display string");
	for (int change = 0; change < 5; ++change) {
		request(source, 11);
		Require(control.AutoCompActive(), "completion did not reopen for change " + std::to_string(change));
		wxStyledTextEvent late(wxEVT_STC_USERLISTSELECTION, control.GetId());
		late.SetListType(list_type);
		late.SetText(selection_text);
		late.SetListCompletionMethod(wxSTC_AC_DOUBLECLICK);
		control.GetEventHandler()->ProcessEvent(late);
		Require(control.AutoCompActive() && Text(control) == source, "old double click accepted a new list");
		if (change == 0) {
			control.GotoPos(10);
			wxStyledTextEvent update(wxEVT_STC_UPDATEUI);
			control.GetEventHandler()->ProcessEvent(update);
			control.GotoPos(11);
		}
		else if (change == 1) {
			selection.SetSelectionAndActive({second}, second);
			selection.SetSelectionAndActive({first}, first);
		}
		else if (change == 2) {
			style->name = "Renamed";
			file.Commit("style", AssFile::COMMIT_STYLES);
		}
		else if (change == 3) {
			first->Effect = "Banner";
			file.Commit("effect", AssFile::COMMIT_DIAG_META, -1, first);
			first->Effect = "";
			file.Commit("restore", AssFile::COMMIT_DIAG_META, -1, first);
		}
		else {
			file.SetScriptInfo("Lua", "unknown.lua");
			file.Commit("script", AssFile::COMMIT_SCRIPTINFO);
		}
		control.GetEventHandler()->ProcessEvent(late);
		Require(!control.AutoCompActive() && fixture.text_modifications == unchanged && Text(control) == source,
			"stale list event edited text after change " + std::to_string(change));
	}
}

void LanguageActions() {
	AssFile file;
	SubtitleHistory history;
	agi::signal::Connection commits = file.AddUndoManager([&](AssFileCommit commit) { history.Record(file, commit, {}, 10); });
	file.LoadDefault();
	auto alt = new AssStyle;
	alt->name = "Alt";
	file.Styles.push_back(*alt);
	auto first = &file.Events.front();
	first->Text = R"({\rAlt}A)";
	auto second = new AssDialogue;
	second->Style = "Alt";
	file.Events.push_back(*second);
	file.Events.push_back(*new AssDialogue);
	SelectionController selection(&file);
	selection.SetSelectionAndActive({first}, first);
	file.Commit("initial", AssFile::COMMIT_NEW);
	Fixture fixture;
	auto& control = *fixture.control;
	int time = 500;
	control.Language().BindLanguageDocument(file, selection, [&] { return LanguageViewState{.document = 1, .revision = history.CurrentRevision(), .video_ms = time}; });
	OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(false);
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	first->Text = R"({\an})";
	control.SetTextTo(first->Text.get());
	control.GotoPos(4);
	wxKeyEvent completion(wxEVT_CHAR_HOOK);
	completion.m_keyCode = WXK_SPACE;
	completion.SetControlDown(true);
	control.GetEventHandler()->ProcessEvent(completion);
	OPT_SET("App/ASS Language Targets/libass")->SetBool(false);
	Require(!control.AutoCompActive(), "target change kept pending completion");
	control.GetEventHandler()->ProcessEvent(completion);
	Require(control.AutoCompActive(), "syntax-only mode lost parameter completion");
	OPT_SET("App/ASS Language Targets/libass")->SetBool(true);
	control.GetEventHandler()->ProcessEvent(completion);
	Require(control.AutoCompActive(), "completion did not open before selection change");
	selection.SetSelectedSet({first, second});
	Require(!control.AutoCompActive(), "selection retained a pending completion");
	selection.SetSelectedSet({first});
	first->Text = R"({\rAlt}A)";
	std::string const overlay = R"({\bord2\t(0,1000,\bord10)}A)";
	control.SetTextTo(overlay);
	HoverOver(control, 3);
	Require(control.CallTipActive() && control.IndicatorValueAt(13, overlay.find('A')), "temporary text lost its 500 ms input");
	time = 1000;
	control.RefreshLanguageTime();
	Require(!control.CallTipActive() && !control.IndicatorValueAt(13, overlay.find('A')), "seek retained previous hover");
	HoverOver(control, 3);
	Require(control.CallTipActive() && !control.IndicatorValueAt(13, overlay.find('A')), "hover reused the previous time");
	wxMenu pending;
	control.Language().AppendLanguageActions(pending);
	Require(!pending.GetMenuItemCount() && first->Text.get() == R"({\rAlt}A)", "buffer overlay granted committed actions");
	control.SetTextTo(first->Text.get());
	control.GotoPos(3);
	int opened = -1;
	control.Language().SetStyleOpener([&](int index) { opened = index; });
	auto invoke = [](wxMenu& menu, size_t offset) {
		auto item = menu.FindItemByPosition(menu.GetMenuItemCount() - offset);
		wxCommandEvent event(wxEVT_MENU, item->GetId());
		menu.ProcessEvent(event);
	};
	wxMenu actions;
	control.Language().AppendLanguageActions(actions);
	Require(actions.GetMenuItemCount() == 4, "style actions unavailable");
	++time;
	control.RefreshLanguageTime();
	invoke(actions, 2);
	Require(opened == 1, "seek cancelled a static style command");
	invoke(actions, 1);
	Require(selection.GetSelectedSet() == Selection{first, second}, "wrong style references");
	selection.SetSelectedSet({first});
	invoke(actions, 1);
	Require(selection.GetSelectedSet() == Selection{first}, "stale selection action ran");
	control.SetReadOnly(true);
	wxMenu readonly;
	control.Language().AppendLanguageActions(readonly);
	Require(readonly.GetMenuItemCount() == 6 && readonly.FindItem(wxS("Open referenced style...")) == wxNOT_FOUND,
		"read-only menu should keep navigation and exclude editing");
	control.SetReadOnly(false);
	first->Text = "changed";
	file.Commit("edit", AssFile::COMMIT_DIAG_TEXT, -1, first);
	Require(history.Undo(file, [&](SubtitleHistoryBookmark const&) {
		auto line = &file.Events.front();
		selection.SetSelectionAndActive({line}, line);
	}), "history did not undo text edit");
	invoke(readonly, 1);
	Require(selection.GetSelectedSet().size() == 1, "undo revived a stale action");
	auto restored = selection.GetActiveLine();
	Require(restored && restored->Text.get() == R"({\rAlt}A)", "undo did not restore the active row");
	restored->Comment = true;
	restored->Effect = "template line";
	control.SetTextTo(R"({\bord8px}A)", restored->Effect.get());
	Require(!control.IndicatorValueAt(11, 7), "template line retained ASS diagnostics");
}

struct PreviewDialogs final : wxModalDialogHook {
	wxString value = wxS("3"), preview, warning;
	int answer = wxID_OK;
	int warnings = 0;
	std::function<void()> on_confirm, on_path;
	std::function<void(wxDialog&)> before_close;
	wxString destination;
	int Enter(wxDialog *dialog) override {
		if (auto file = dynamic_cast<wxFileDialog *>(dialog)) {
			if (destination.empty()) return wxID_CANCEL;
			file->SetPath(destination);
			if (on_path) on_path();
			return wxID_OK;
		}
		if (auto input = dynamic_cast<wxTextEntryDialog *>(dialog)) {
			input->SetValue(value);
			return wxID_OK;
		}
		if (auto message = dynamic_cast<wxMessageDialog *>(dialog)) {
			warning = message->GetMessage();
			++warnings;
			return wxID_OK;
		}
		Require(!dialog->GetChildren().empty(), "unexpected empty modal dialog");
		auto text = dynamic_cast<wxTextCtrl *>(dialog->GetChildren().front());
		Require(text && !text->IsEditable(), "preview must be read-only");
		preview = text->GetValue();
		if (before_close) before_close(*dialog);
		if (on_confirm) on_confirm();
		return answer;
	}
};

void BorderActions() {
	AssFile file;
	file.LoadDefault({.set_resolution = true, .resolution_width = 640, .resolution_height = 360});
	auto first = &file.Events.front();
	first->Text = ass_cases::StaticBorder;
	auto second = new AssDialogue;
	second->Text = R"({note}{\bord4\xbord6}B)";
	file.Events.push_back(*second);
	SelectionController selection(&file);
	selection.SetSelectionAndActive({first, second}, first);
	SubtitleHistory history;
	bool fail = false;
	agi::signal::Connection commits = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, [&] {
			if (fail) throw std::bad_alloc();
			SubtitleHistoryBookmark bookmark;
			bookmark.active_line_id = selection.GetActiveLine()->Id;
			for (auto row : selection.GetSortedSelection()) bookmark.selected_line_ids.push_back(row->Id);
			return bookmark;
		}, 10);
	});
	file.Commit("initial", AssFile::COMMIT_NEW);
	Fixture fixture;
	auto& control = *fixture.control;
	uint64_t document = 1;
	control.Language().BindLanguageDocument(file, selection, [&] { return LanguageViewState{.document = document, .revision = history.CurrentRevision()}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	PreviewDialogs dialogs;
	dialogs.Register();
	auto invoke = [&](size_t action, int caret = 3) {
		control.SetTextTo(first->Text.get());
		control.GotoPos(caret);
		wxMenu menu;
		control.Language().AppendLanguageActions(menu);
		Require(menu.GetMenuItemCount() > action, "missing semantic command");
		dialogs.preview.clear();
		wxCommandEvent event(wxEVT_MENU, menu.FindItemByPosition(action)->GetId());
		menu.ProcessEvent(event);
	};
	control.SetTextTo(first->Text.get());
	control.GotoPos(3);
	selection.SetSelectedSet({first});
	for (int mask : {1, 5, 7, 6, 4, 2, 0, 3}) {
		OPT_SET("App/ASS Language Targets/libass")->SetBool(mask & 1);
		OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(mask & 2);
		OPT_SET("App/ASS Language Targets/VSFilterMod")->SetBool(mask & 4);
		wxMenu menu;
		control.Language().AppendLanguageActions(menu);
		int references = 0, previews = 0;
		for (auto item : menu.GetMenuItems()) {
			if (item->IsSeparator()) continue;
			if (item->GetItemLabelText().StartsWith(wxS("Select all lines referencing this style"))) ++references;
			else ++previews;
		}
		Require(previews == (mask >= 1 && mask <= 3 ? 5 : 0), "wrong static operation permissions");
		Require(references == !!(mask & 1) + !!(mask & 2) + !!(mask & 4), "missing target references");
	}
	selection.SetSelectedSet({first, second});
	auto original = second->Text;
	auto unchanged = [&] {
		Require(first->Text.get() == ass_cases::StaticBorder && second->Text == original && !history.CanUndo(), "partial or unexpected edit");
	};
	dialogs.answer = wxID_CANCEL;
	invoke(2);
	Require(dialogs.preview.Contains(wxS("libass")) && dialogs.preview.Contains(wxS("VSFilter")), "missing target names");
	Require(dialogs.preview.Contains(wxS("X = 3")) && dialogs.preview.Contains(wxS("Y = 3")) &&
		dialogs.preview.Contains(wxS("{note}{\\bord3\\xbord3}B")), "incomplete batch preview");
	unchanged();
	dialogs.answer = wxID_OK;
	second->Text = ass_cases::TimedBorder;
	invoke(2);
	Require(dialogs.warnings == 1 && dialogs.preview.empty() && second->Text.get() == ass_cases::TimedBorder, "invalid batch reached confirmation");
	second->Text = original;
	unchanged();
	dialogs.on_confirm = [&] { control.SetReadOnly(true); };
	invoke(2);
	control.SetReadOnly(false);
	unchanged();
	second->Comment = true;
	second->Effect = "template line";
	invoke(2);
	Require(dialogs.warnings == 2 && dialogs.preview.empty(), "template row reached confirmation");
	second->Comment = false;
	second->Effect = "";
	unchanged();
	dialogs.on_confirm = [&] {
		OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(false);
		OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(true);
	};
	invoke(2);
	unchanged();
	dialogs.on_confirm = [&] { ++document; };
	invoke(2);
	--document;
	unchanged();
	dialogs.on_confirm = [&] { ++file.Styles.front().fontsize; };
	invoke(2);
	--file.Styles.front().fontsize;
	Require(dialogs.warnings == 3, "stale style not detected");
	unchanged();
	dialogs.on_confirm = [&] { file.Styles.front().borderstyle = 3; };
	invoke(2);
	file.Styles.front().borderstyle = 1;
	Require(dialogs.warnings == 4, "stale border style accepted");
	unchanged();
	dialogs.on_confirm = [&] {
		file.SetScriptInfo("LayoutResX", "1920");
		file.SetScriptInfo("LayoutResY", "1080");
	};
	invoke(2);
	file.SetScriptInfo("LayoutResX", "640");
	file.SetScriptInfo("LayoutResY", "360");
	Require(dialogs.warnings == 5, "stale layout resolution accepted");
	unchanged();
	dialogs.on_confirm = [&] { file.SetScriptInfo("ScaledBorderAndShadow", "no"); };
	invoke(2);
	Require(dialogs.warnings == 6, "stale border scale accepted");
	unchanged();
	invoke(2);
	Require(dialogs.warnings == 7 && dialogs.preview.empty(), "unscaled border offered script pixels");
	file.SetScriptInfo("ScaledBorderAndShadow", "yes");
	unchanged();
	// Only VSFilter resolves the displaced style through its numbered alias.
	auto displaced = new AssStyle;
	displaced->name = "Outline";
	displaced->fontsize = 42;
	file.Styles.push_back(*displaced);
	auto winner = new AssStyle;
	winner->name = "Outline";
	winner->fontsize = displaced->fontsize + 10;
	file.Styles.push_back(*winner);
	second->Style = "Outline2";
	dialogs.on_confirm = [&] { ++displaced->fontsize; };
	invoke(2);
	Require(dialogs.warnings == 8 && !dialogs.preview.empty(), "changed VSFilter-only style was not rechecked");
	Require(dialogs.warning.Contains(wxS("VSFilter")) && dialogs.warning.Contains(wxS("fs")) &&
		dialogs.warning.Contains(wxS("42")) && dialogs.warning.Contains(wxS("43")), "missing style difference: " + std::string(dialogs.warning.utf8_str()));
	second->Style = "Default";
	delete winner;
	delete displaced;
	unchanged();
	dialogs.on_confirm = [&] { second->Text = "manual"; };
	invoke(2);
	Require(second->Text.get() == "manual", "manual edit overwritten");
	second->Text = original;
	unchanged();
	dialogs.on_confirm = [&] { selection.SetSelectedSet({first}); };
	invoke(2);
	unchanged();
	selection.SetSelectedSet({first, second});
	dialogs.on_confirm = {};
	fail = true;
	try {
		invoke(2);
		Require(false, "history failure not exercised");
	}
	catch (std::bad_alloc const&) { fail = false; }
	unchanged();
	invoke(2);
	auto edited = [&] {
		Require(first->Text.get() == R"({\bord3\xbord3}ABC)" && second->Text.get() == R"({note}{\bord3\xbord3}B)", "wrong batch result");
	};
	edited();
	auto restore = [&](SubtitleHistoryBookmark const& bookmark) {
		first = &file.Events.front();
		second = &file.Events.back();
		Require(bookmark.active_line_id == first->Id && bookmark.selected_line_ids == std::vector<int>{first->Id, second->Id}, "lost selection");
		selection.SetSelectionAndActive({first, second}, first);
	};
	Require(history.Undo(file, restore), "batch undo failed");
	unchanged();
	Require(history.Redo(file, restore), "batch redo failed");
	edited();
	auto revision = history.CurrentRevision();
	invoke(2);
	Require(dialogs.preview.empty() && history.CurrentRevision() == revision, "no-op recorded");
	selection.SetSelectedSet({first});
	dialogs.value = wxS("4");
	invoke(1);
	Require(first->Text.get() == R"({\bord4\xbord3}ABC)", "source intent changed X");
	dialogs.value = wxS("7");
	invoke(3);
	Require(first->Text.get() == R"({\bord4\xbord7}ABC)", "X intent changed Y");
	for (size_t choice : {1, 2}) {
		first->Text = ass_cases::S03;
		file.Commit("position", AssFile::COMMIT_DIAG_TEXT);
		invoke(choice, static_cast<int>(first->Text.get().rfind("pos")));
		Require(dialogs.preview.Contains(wxS("libass")) && dialogs.preview.Contains(wxS("VSFilter")), "missing position targets");
		Require(dialogs.preview.Contains(choice == 1 ? wxS("to \\pos(80,80)") : wxS("to \\pos(500,300)")), "wrong anchor preview");
		Require(first->Text.get() == (choice == 1 ? R"(A{\an7\pos(80,80)}B{\an3}C)" : R"(A{\an7\pos(500,300)}B{\an3}C)"), "wrong position result");
	}
	first->Text = ass_cases::Optimize;
	file.Commit("output", AssFile::COMMIT_DIAG_TEXT);
	revision = history.CurrentRevision();
	invoke(4);
	Require(dialogs.preview.Contains(wxS("libass")) && dialogs.preview.Contains(wxS("VSFilter")), "missing output targets");
	Require(dialogs.preview.Contains(wxS("{\\bord3\\blur0.5\\c&H12ABEF&}ABC")) &&
		dialogs.preview.Contains(wxS("{\\bord3\\xbord3\\blur0.5\\c&H12ABEF&}ABC")), "missing output alternatives");
	Require(first->Text.get() == ass_cases::Optimize && history.CurrentRevision() == revision, "output preview published a change");
	selection.SetSelectedSet({first, second});
	auto destination = std::filesystem::temp_directory_path() / agi::fs::UniquePath("output-%%%%%%%%%%%%.ass");
	auto cleanup = agi::make_scope_exit([&] { std::filesystem::remove(destination); });
	dialogs.destination = wxString::FromUTF8(agi::fs::PathToString(destination));
	auto export_copy = [&](int preset = 1) {
		wxMenu menu;
		control.Language().AppendLanguageActions(menu);
		auto id = menu.FindItem(wxS("Export optimized copy..."));
		Require(id != wxNOT_FOUND, "missing export command");
		dialogs.before_close = [&](wxDialog& review) {
			wxChoice *choice = nullptr;
			wxListCtrl *list = nullptr;
			wxTextCtrl *details = nullptr;
			for (auto child : review.GetChildren()) {
				if (auto *box = dynamic_cast<wxChoice *>(child)) choice = box;
				if (auto *rows = dynamic_cast<wxListCtrl *>(child)) list = rows;
				if (auto *text = dynamic_cast<wxTextCtrl *>(child)) details = text;
			}
			Require(choice && choice->GetCount() == 5 && choice->GetSelection() == 0 && list && details && !details->IsEditable(), "missing export controls");
			choice->SetSelection(preset);
			wxCommandEvent change(wxEVT_CHOICE, choice->GetId());
			choice->GetEventHandler()->ProcessEvent(change);
			if (preset == 3) {
				auto *budget = dynamic_cast<wxTextCtrl *>(wxWindow::FindWindowByName(wxS("blur-budget"), &review));
				Require(budget && budget->IsEnabled(), "missing blur budget");
				budget->SetValue(wxS("-1"));
				Require(!review.FindWindow(wxID_OK)->IsEnabled() && !list->GetItemCount(), "invalid budget retained export");
				budget->SetValue(wxS("1"));
				Require(review.FindWindow(wxID_OK)->IsEnabled() && details->GetValue().Contains(wxS("limit 1 px")), "budget did not rebuild preview");
			}
			Require(list->GetItemCount() == 2 && list->GetItemText(0) == wxS("#1"), "missing selected events");
			dialogs.preview = choice->GetStringSelection() + details->GetValue();
			list->SetItemState(1, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
			dialogs.preview += details->GetValue();
		};
		wxCommandEvent event(wxEVT_MENU, id);
		menu.ProcessEvent(event);
		dialogs.before_close = {};
	};
	dialogs.answer = wxID_CANCEL;
	auto saved_text = second->Text;
	auto saved_end = first->End;
	second->Text = first->Text;
	first->End = second->Start = 1000;
	export_copy(4);
	Require(!std::filesystem::exists(destination) && dialogs.preview.Contains(wxS("merge")), "missing merge authorization");
	Require(dialogs.preview.Contains(wxS("0-1000 ms -> 0-5000 ms")) && dialogs.preview.Contains(wxS("Merged into #1")), "missing merged timing");
	Require(first->End.GetMillisecond() == 1000 && history.CurrentRevision() == revision, "cancel changed timing");
	first->End = saved_end;
	second->Start = 0;
	second->Text = saved_text;
	export_copy(2);
	export_copy(3);
	export_copy();
	Require(!std::filesystem::exists(destination) && dialogs.preview.Contains(wxS("#2")), "cancelled selection export");
	dialogs.answer = wxID_OK;
	dialogs.on_confirm = [&] { selection.SetSelectedSet({first}); };
	export_copy();
	Require(!std::filesystem::exists(destination), "stale selection wrote a file");
	dialogs.on_confirm = {};
	selection.SetSelectedSet({first, second});
	dialogs.on_path = [&] { selection.SetSelectedSet({first}); };
	export_copy();
	Require(!std::filesystem::exists(destination), "selection change in path chooser wrote a file");
	dialogs.on_path = {};
	selection.SetSelectedSet({first, second});
	{
		using namespace aegisub::ass;
		auto reference = std::filesystem::temp_directory_path() / agi::fs::UniquePath("reference-%%%%%%%%%%%%.ass");
		auto remove_reference = agi::make_scope_exit([&] { std::filesystem::remove(reference); });
		auto bytes = [](auto const& path) {
			std::ifstream input(path, std::ios::binary);
			Require(input.good(), "missing output file");
			return std::string(std::istreambuf_iterator<char>(input), {});
		};
		std::vector<int> ids{first->Id, second->Id};
		for (int i : {0, 2, 3, 4, 1}) {
			ExportSettings settings{.targets = {Target::Libass, Target::VSFilter}};
			if (i == 1 || i == 3) settings.preset = OutputPreset::Compact;
			if (i == 2) settings.preset = OutputPreset::PreserveSources;
			if (i == 3) settings.budget = {.metric = OutputMetric::TotalBlurPixels, .limit = 1};
			if (i == 4) settings.preset = OutputPreset::Consolidate;
			OutputExport(file, {}, ids, settings).Publish(file, {}, ids, reference);
			export_copy(i);
			Require(bytes(reference) == bytes(destination), "dialog changed export bytes for preset " + std::to_string(i));
			std::filesystem::remove(reference);
			if (i != 1) std::filesystem::remove(destination);
		}
		auto saved = bytes(destination);
		auto warnings = dialogs.warnings;
		export_copy(0);
		Require(dialogs.warnings == warnings + 1 && bytes(destination) == saved, "existing destination overwritten");
	}
	Require(std::filesystem::exists(destination), "missing exported file");
	auto exported = ReadAssFileForCore(destination, "UTF-8");
	Require(exported.Events.size() == file.Events.size() && exported.Events.front().Text.get() == R"({\bord3\blur0.5\c&H12ABEF&}ABC)", "wrong exported copy");
	Require(first->Text.get() == ass_cases::Optimize && history.CurrentRevision() == revision, "export changed history");
	selection.SetSelectedSet({first});

	first->Text = "ABC";
	file.Commit("local", AssFile::COMMIT_DIAG_TEXT);
	auto property = [&](int start, int end, wxString const& label) {
		control.SetTextTo(first->Text.get());
		control.SetSelection(start, end);
		wxMenu menu;
		control.Language().AppendLanguageActions(menu);
		for (auto item : menu.GetMenuItems()) {
			if (item->IsSeparator() || !item->GetItemLabelText().StartsWith(label)) continue;
			dialogs.preview.clear();
			wxCommandEvent event(wxEVT_MENU, item->GetId());
			menu.ProcessEvent(event);
			return;
		}
		Require(false, "missing property preview");
	};
	auto edit = [&] { property(1, 2, wxS("Set final property")); };
	dialogs.value = wxS("\\blur3");
	dialogs.answer = wxID_CANCEL;
	edit();
	Require(first->Text.get() == "ABC" && dialogs.preview.Contains(wxS("VSFilter")) && dialogs.preview.Contains(wxS("libass")), "cancelled property");
	Require(!dialogs.preview.Contains(wxS("black bars")), "blur changed placement classification");
	dialogs.answer = wxID_OK;
	dialogs.on_confirm = [&] { control.SetSelection(0, 1); };
	edit();
	Require(first->Text.get() == "ABC", "selection changed during confirmation");
	dialogs.on_confirm = {};
	edit();
	Require(first->Text.get() == R"(A{\blur3}B{\blur0}C)", "lost local restoration");
	auto restore_one = [&](SubtitleHistoryBookmark const& bookmark) {
		first = &file.Events.front();
		second = &file.Events.back();
		Require(bookmark.active_line_id == first->Id && bookmark.selected_line_ids == std::vector<int>{first->Id}, "lost single selection");
		selection.SetSelectionAndActive({first}, first);
	};
	Require(history.Undo(file, restore_one) && first->Text.get() == "ABC", "property undo");
	Require(history.Redo(file, restore_one) && first->Text.get() == R"(A{\blur3}B{\blur0}C)", "property redo");
	Require(history.Undo(file, restore_one), "restore local property source");
	dialogs.value = wxS("\\4c&H112233&");
	edit();
	Require(first->Text.get() == R"(A{\4c&H112233&}B{\4c&H000000&}C)", "local shadow color restoration");
	Require(history.Undo(file, restore_one) && first->Text.get() == "ABC", "shadow color undo");
	first->Text = R"({\blur0\t(100,900,1,\blur4)}ABC)";
	file.Commit("timed", AssFile::COMMIT_DIAG_TEXT);
	dialogs.value = wxS("200,1000,2,8");
	property(10, 10, wxS("Edit blur transform"));
	Require(first->Text.get() == R"({\blur0\t(200,1000,2,\blur8)}ABC)", "transform edit");
	first->Text = "ABC";
	second->Text = R"({\rDefault}DEF)";
	file.Commit("style references", AssFile::COMMIT_DIAG_TEXT);
	dialogs.value = wxS("Courier New");
	auto font = [&] { property(1, 1, wxS("Change shared style font")); };
	font();
	Require(file.Styles.front().font == "Arial" && dialogs.warning.Contains(wxS("DEF")) && dialogs.warning.Contains(wxS("\\rDefault")) && dialogs.preview.empty(), "unselected reset reference changed or omitted");
	selection.SetSelectedSet({first, second});
	dialogs.on_confirm = [&] { second->Text = "changed"; };
	font();
	Require(file.Styles.front().font == "Arial", "stale reference accepted");
	second->Text = R"({\rDefault}DEF)";
	dialogs.on_confirm = {};
	fail = true;
	auto serialized = file.Styles.front().GetEntryData();
	try {
		font();
		Require(false, "shared font history failure not exercised");
	}
	catch (std::bad_alloc const&) { fail = false; }
	Require(file.Styles.front().font == "Arial" && file.Styles.front().GetEntryData() == serialized, "partial shared style update");
	font();
	Require(file.Styles.front().font == "Courier New" && first->Text.get() == "ABC", "shared font not applied");
	Require(history.Undo(file, restore_one) && file.Styles.front().font == "Arial", "shared font undo");
	Require(history.Redo(file, restore) && file.Styles.front().font == "Courier New", "shared font redo");
	auto batch = [&] { property(1, 1, wxS("Set final property")); };
	dialogs.value = wxS("\\fs60");
	second->Text = ass_cases::TimedBorder;
	batch();
	Require(first->Text.get() == "ABC" && dialogs.preview.empty(), "invalid row allowed partial batch");
	second->Text = R"({\rDefault}DEF)";
	batch();
	Require(first->Text.get() == R"({\fs60}ABC)" && second->Text.get() == R"({\rDefault}{\fs60}DEF)", "batch reset source");
	Require(dialogs.preview.Contains(wxS("black bars")), "missing VSFilter placement warning");
	revision = history.CurrentRevision();
	property(static_cast<int>(first->Text.get().size()), static_cast<int>(first->Text.get().size()), wxS("Set final property"));
	Require(history.CurrentRevision() == revision && dialogs.preview.empty(), "empty property edit reached confirmation");
	// Making the two Foo definitions identical removes the displaced Foo2 alias.
	file.Styles.front().font = "Arial";
	file.Styles.front().UpdateData();
	auto displaced_font = new AssStyle;
	displaced_font->name = "Foo";
	displaced_font->font = "Courier New";
	displaced_font->UpdateData();
	file.Styles.push_back(*displaced_font);
	auto current_font = new AssStyle;
	current_font->name = "Foo";
	current_font->UpdateData();
	file.Styles.push_back(*current_font);
	first->Style = "Foo";
	first->Text = "ABC";
	second->Style = "Foo2";
	second->Text = "DEF";
	selection.SetSelectedSet({first});
	file.Commit("alias", AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_FULL);
	auto alias_font = [&] {
		return aegisub::ass::InspectEvent(file, *second, aegisub::ass::ParseDialogueText(second->Text.get()), aegisub::ass::Target::VSFilter).context.event.family;
	};
	Require(alias_font() == "Courier New", "missing displaced alias");
	dialogs.value = wxS("Courier New");
	revision = history.CurrentRevision();
	font();
	Require(alias_font() == "Courier New" && current_font->font == "Arial" && history.CurrentRevision() == revision, "shared font redirected Foo2");
	displaced_font->font = "Times New Roman";
	displaced_font->UpdateData();
	dialogs.on_confirm = [&] {
		displaced_font->font = "Courier New";
		displaced_font->UpdateData();
	};
	font();
	Require(!dialogs.preview.empty() && alias_font() == "Courier New" && current_font->font == "Arial" && history.CurrentRevision() == revision,
		"shared font did not recheck aliases after confirmation");
}

void StaticMotionDiagnostics() {
	using namespace aegisub::ass;
	Fixture fixture;
	auto& control = *fixture.control;
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetTextTo(R"({\move(1,2,30,40)}ABC)");
	Require(control.Language().Diagnostics().empty() && !control.IndicatorValueAt(11, 2), "static motion reported a missing playback sample");
	Require(Issue{.code = "missing_time"}.Severity() == "info" && Issue{.code = "missing_resolution"}.Severity() == "info",
		"missing query context is not a source error");
	Require(Issue{.code = "occupied_line_property"}.Severity() == "warning", "line property conflict has the wrong severity");
	control.SetTextTo(R"({\move(1,2,30,40)\pos(3,4)}ABC)");
	Require(control.Language().Diagnostics().size() == 1 && control.Language().Diagnostics().front().issue.code == "occupied_position",
		"static motion lost the genuine position conflict");
}

void DiagnosticSources() {
	using namespace aegisub::ass;
	auto source = ParseDialogueText(R"(甲😀{\pos(1,2)\pos(3,4)}A)");
	for (int mask = 0; mask < 8; ++mask) {
		auto targets = LanguageTargets{.libass = (mask & 1) != 0, .vsfilter = (mask & 2) != 0, .mod = (mask & 4) != 0}.Models();
		std::vector<Evaluation> models;
		models.reserve(targets.size());
		for (auto target : targets) models.push_back(Evaluate(source, {.target = target}));
		auto problems = CollectDiagnostics(models);
		if (!mask) {
			Require(problems.empty(), "syntax-only analysis emitted a missing target");
			continue;
		}
		Require(problems.size() == 1 && problems.front().targets == targets, "duplicate position lost target membership");
		auto const& problem = problems.front();
		Require(!problem.syntax && problem.issue.code == "occupied_position" && problem.issue.Severity() == "warning"
			&& problem.Marker() == TextSpan{.start = 17, .length = 9} && problem.issue.related == TextSpan{.start = 8, .length = 9}, "wrong primary or related bytes");
		if (mask == 3) {
			models.back().issues.front().related.reset();
			Require(CollectDiagnostics(models).size() == 2, "merged different origins");
			models.back().issues.front().related = TextSpan{.start = 8, .length = 9};
			--models.back().operations.back().consumed.length;
			Require(CollectDiagnostics(models).size() == 2, "merged different consumption boundaries");
		}
	}
	Fixture fixture;
	auto& control = *fixture.control;
	AssFile file;
	file.LoadDefault();
	auto *row = &file.Events.front();
	SelectionController selection(&file);
	selection.SetSelectionAndActive({row}, row);
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	OPT_SET("App/ASS Language Targets/VSFilterMod")->SetBool(true);
	agi::signal::Connection sync = file.AddCommitListener([&](int type, AssDialogue const *) {
		control.SyncCommit(type, [&] {
			if (type & AssFile::COMMIT_DIAG_TEXT) control.SetTextTo(row->Text.get(), row->Effect.get());
			else if (type & AssFile::COMMIT_DIAG_META) control.RefreshEventMode(row->Effect.get());
			return true;
		});
	});
	control.SetTextTo(R"({\movevc(80,80,400,80)\pos(320,100)}ABC)");
	Require(std::ranges::any_of(control.Language().Diagnostics(), [](Diagnostic const& d) {
		return d.issue.code == "occupied_position" && d.targets == std::vector{Target::Libass, Target::VSFilter};
	}), "Mod incorrectly inherited the standard motion conflict");
	row->Text = R"({\rAlt}ABC)";
	control.SetTextTo(row->Text.get());
	SubtitleHistory history;
	agi::signal::Connection commits = file.AddUndoManager([&](AssFileCommit commit) { history.Record(file, commit, {}, 10); });
	file.Commit("initial", AssFile::COMMIT_NEW);
	control.SetTextTo(row->Text.get());
	file.SetScriptInfo("Lua", "unresolved.lua");
	file.Commit("script", AssFile::COMMIT_SCRIPTINFO);
	Require(std::ranges::any_of(control.Language().Diagnostics(), [](Diagnostic const& d) {
		return d.issue.code == "unsupported_renderer_script" && d.targets == std::vector{Target::VSFilterMod};
	}) && !control.IndicatorValueAt(11, 2), "unchanged reset ignored the Mod script header");
	{
		int updates = 0;
		agi::signal::Connection observed = control.Language().AddDiagnosticsListener([&] { ++updates; });
		auto restore = [&](SubtitleHistoryBookmark const&) {
			Require(updates == 0, "history published diagnostics before restoring the active row");
			row = &file.Events.front();
			selection.SetSelectionAndActive({row}, row);
			control.SetTextTo(row->Text.get());
		};
		Require(history.Undo(file, restore) && updates == 1 && control.Language().Diagnostics().empty()
			&& !control.IndicatorValueAt(11, 2), "undo retained the script diagnostic on unchanged text");
		updates = 0;
		Require(history.Redo(file, restore) && updates == 1 && !control.Language().Diagnostics().empty()
			&& !control.IndicatorValueAt(11, 2), "redo lost the script diagnostic on unchanged text");
	}
	file.SetScriptInfo("Lua", "");
	file.Commit("remove script", AssFile::COMMIT_SCRIPTINFO);
	Require(control.Language().Diagnostics().empty() && !control.IndicatorValueAt(11, 2), "stale script diagnostic survived removal");
	std::string const clip = R"(A{\clip(0,m 0 0 l 1 1)\bord3}B)";
	control.SetTextTo(clip);
	Require(std::ranges::any_of(control.Language().Diagnostics(), [&](Diagnostic const& d) {
		return d.issue.code == "invalid_coordinate" && clip.substr(d.Marker().start, d.Marker().length) == R"(\clip(0,m 0 0 l 1 1))";
	}), "vector clip acquired a fabricated inner range");
	control.SetTextTo(source->Source());
	Require(control.Language().Diagnostics().size() == 1, "live text was replaced by committed text");
	row->Effect = "Banner;10";
	file.Commit("effect", AssFile::COMMIT_DIAG_META, -1, row);
	Require(control.Language().Diagnostics().empty() && !control.IndicatorValueAt(14, 17), "effect commit retained stale markers");
	row->Comment = true;
	row->Effect = "";
	control.SetTextTo(R"(甲😀{\bord2)");
	auto const& problems = control.Language().Diagnostics();
	Require(problems.size() == 1 && problems.front().targets == std::vector{Target::Unspecified}
		&& problems.front().issue.span == TextSpan{.start = 14, .length = 0} && problems.front().Marker() == TextSpan{.start = 7, .length = 1}, "wrong comment diagnostics");
	row->Effect = "code once";
	file.Commit("code", AssFile::COMMIT_DIAG_META, -1, row);
	Require(control.Language().Diagnostics().empty(), "code comment was analyzed");

	row->Comment = false;
	row->Effect = "";
	row->Text = clip;
	control.SetTextTo(clip);
	std::vector<std::string> published;
	agi::signal::Connection diagnostics = control.Language().AddDiagnosticsListener([&] { published.push_back(control.Language().Text()); });
	row->Text = "replaced";
	file.Commit("replace", AssFile::COMMIT_DIAG_FULL, -1, row);
	Require(published == std::vector<std::string>{"replaced"}, "compound commit published diagnostics before the buffer was synchronized");
	published.clear();
	control.SyncCommit(AssFile::COMMIT_DIAG_FULL, [] { return false; });
	Require(published.empty(), "visual tool published before deferred text sync");
	control.SyncCommit(AssFile::COMMIT_DIAG_TEXT, [&] {
		control.SetTextTo(clip);
		return true;
	});
	Require(published == std::vector<std::string>{clip}, "deferred text did not publish once");

	auto const marker = static_cast<int>(clip.find(R"(\clip)"));
	Require(!control.Language().Diagnostics().empty() && control.IndicatorValueAt(11, marker), "missing clip diagnostic before document replacement");
	published.clear();
	AssFile displaced;
	displaced.Events.swap(file.Events);
	file.Commit("", AssFile::COMMIT_NEW);
	Require(published.empty(), "document replacement published before selection restoration");
	selection.SetSelectionAndActive({}, nullptr);
	Require(published.size() == 1 && control.Language().Models().empty() && control.Language().Diagnostics().empty()
		&& !control.IndicatorValueAt(11, marker), "empty selection retained the previous document's diagnostics");
}

// Intercept the real wx CallAfter events and deliver them in a controlled order.
class PausedProblems final : public AssProblemsDialog {
public:
	using AssProblemsDialog::AssProblemsDialog;
	std::deque<std::unique_ptr<wxAsyncMethodCallEvent>> queued;
	void QueueEvent(wxEvent *event) override {
		if (event->GetEventType() == wxEVT_ASYNC_METHOD_CALL)
			queued.emplace_back(static_cast<wxAsyncMethodCallEvent *>(event));
		else wxDialog::QueueEvent(event);
	}
	auto Take() {
		Require(!queued.empty(), "missing scheduled scan");
		auto event = std::move(queued.front());
		queued.pop_front();
		return event;
	}
	void Drain() {
		for (int i = 0; i < 2000; ++i) {
			if (!queued.empty()) Take()->Execute();
			wxIdleEvent idle;
			GetEventHandler()->ProcessEvent(idle);
			if (!idle.MoreRequested() && queued.empty()) return;
		}
		throw std::runtime_error("scan did not finish");
	}
};

void PositionActions() {
	AssFile file;
	file.LoadDefault({.set_resolution = true, .resolution_width = 640, .resolution_height = 360});
	auto& row = file.Events.front();
	std::string const source = std::string("甲😀") + ass_cases::S03;
	row.Text = source;
	row.End = 2000;
	SubtitleHistory history;
	agi::signal::Connection commits = file.AddUndoManager([&](AssFileCommit c) { history.Record(file, c, {}, 10); });
	file.Commit("initial", AssFile::COMMIT_NEW);
	SelectionController selection(&file);
	selection.SetSelectionAndActive({&row}, &row);
	Fixture fixture;
	auto& control = *fixture.control;
	TextSelectionController text;
	text.SetControl(&control);
	auto detach = agi::make_scope_exit([&] { text.SetControl(static_cast<wxTextCtrl *>(nullptr)); });
	control.Language().BindLanguageDocument(file, selection, [&] { return LanguageViewState{.document = 1, .revision = history.CurrentRevision()}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetTextTo(source);
	PreviewDialogs dialogs;
	dialogs.Register();
	auto unregister = agi::make_scope_exit([&] { dialogs.Unregister(); });
	dialogs.answer = wxID_CANCEL;
	int start = static_cast<int>(source.rfind("\\pos")), end = static_cast<int>(source.rfind('}'));
	auto preview = [&](int anchor, int caret, bool allowed) {
		control.SetAnchor(anchor);
		control.SetCurrentPos(caret);
		wxMenu menu;
		control.Language().AppendLanguageActions(menu);
		int id = menu.FindItem(wxS("Use the second position for the whole line..."));
		Require((id != wxNOT_FOUND) == allowed, "position authority disagrees with selection or targets");
		if (!allowed) return;
		dialogs.preview.clear();
		wxCommandEvent event(wxEVT_MENU, id);
		menu.ProcessEvent(event);
		Require(dialogs.preview.Contains(wxS("An earlier alignment")) && !dialogs.preview.Contains(wxS("occupied_alignment")) && dialogs.preview.Contains(wxS("ABC"))
			&& dialogs.preview.Contains(wxS("500,300")), "position review omitted remaining issue, affected text or anchor");
		Require(control.GetAnchor() == anchor && control.GetCurrentPos() == caret && !history.CanUndo() && row.Text.get() == source, "preview changed selection or history");
	};
	for (int mask : {1, 2, 4, 5, 6, 7, 0, 3}) {
		OPT_SET("App/ASS Language Targets/libass")->SetBool(mask & 1);
		OPT_SET("App/ASS Language Targets/VSFilter")->SetBool(mask & 2);
		OPT_SET("App/ASS Language Targets/VSFilterMod")->SetBool(mask & 4);
		preview(start, end, mask >= 1 && mask <= 3);
		PausedProblems problems(control.GetParent(), file, selection, text, control.Language());
		problems.Reload();
		problems.Drain();
		auto button = wxWindow::FindWindowByLabel(wxS("Quick fix..."), &problems);
		Require(button, "missing list quick fix");
		if (!mask) {
			Require(!button->IsEnabled(), "syntax-only analysis enabled a position fix");
			continue;
		}
		// Hide the Mod target in the list whenever a standard model is also active.
		auto filter = dynamic_cast<wxChoice *>(wxWindow::FindWindowByName(wxS("All targets"), &problems));
		Require(filter, "missing target filter");
		filter->SetSelection(mask & 1 ? 1 : mask & 2 ? 2 : 3);
		wxCommandEvent change(wxEVT_CHOICE, filter->GetId());
		filter->GetEventHandler()->ProcessEvent(change);
		control.GotoPos(start - 1);
		problems.Step(1);
		problems.Drain();
		Require(button->IsEnabled() == !(mask & 4) && control.GetSelectionStart() == start && control.GetSelectionEnd() == end, "filtered list lost position source or authorization");
		dialogs.preview.clear();
		wxCommandEvent click(wxEVT_BUTTON, button->GetId());
		button->GetEventHandler()->ProcessEvent(click);
		if (mask & 4) {
			bool explained = false;
			for (auto child : problems.GetChildren())
				if (auto *details = dynamic_cast<wxTextCtrl *>(child)) explained = details->GetValue().Contains(wxS("without other targets"));
			Require(explained && dialogs.preview.empty(), "filter authorized a Mod edit or lost the refusal");
		}
		else {
			Require(dialogs.preview.Contains(wxS("An earlier alignment")) && !dialogs.preview.Contains(wxS("occupied_alignment")), "filtered list omitted the preview");
			if (mask == 3) Require(dialogs.preview.Contains(wxS("libass / VSFilter")), "filter narrowed preview targets");
		}
		Require(!history.CanUndo() && row.Text.get() == source, "list review modified history");
	}
	preview(end, start, true);
	std::optional<size_t> inspected;
	control.Language().SetVideoInspector([&](wxWindow&, std::optional<size_t> byte) { inspected = byte; });
	control.SetSelection(start, end);
	wxMenu video;
	control.Language().AppendLanguageActions(video);
	wxCommandEvent view(wxEVT_MENU, video.FindItem(wxS("View in video...")));
	video.ProcessEvent(view);
	Require(inspected == static_cast<size_t>(start), "forward selection queried the insertion point after the command");
	control.Language().SetVideoInspector({});
	preview(start, start, true);
	preview(end, end, false);
	preview(start + 1, end, false);
	preview(0, start, false);
	control.SetReadOnly(true);
	preview(start, end, false);
	control.SetReadOnly(false);
	control.SetTextTo(source + "pending");
	preview(start, end, false);
	control.SetTextTo(source);
	dialogs.answer = wxID_OK;
	dialogs.on_confirm = [&] {
		OPT_SET("App/ASS Language Targets/VSFilterMod")->SetBool(true);
		OPT_SET("App/ASS Language Targets/VSFilterMod")->SetBool(false);
	};
	preview(start, end, true);
	dialogs.on_confirm = {};
	// A native selection change without a choice event has no reviewed text.
	dialogs.before_close = [](wxDialog& review) {
		for (auto child : review.GetChildren()) {
			if (auto choice = dynamic_cast<wxChoice *>(child)) {
				Require(choice->GetSelection() == 1, "adopt intent was not selected");
				choice->SetSelection(0);
				return;
			}
		}
		throw std::runtime_error("missing position choice");
	};
	preview(start, end, true);
	dialogs.before_close = {};
	dialogs.answer = wxID_CANCEL;
	PausedProblems dialog(control.GetParent(), file, selection, text, control.Language());
	dialog.Reload();
	dialog.Drain();
	control.GotoPos(start - 1);
	dialog.Step(1);
	dialog.Drain();
	auto button = wxWindow::FindWindowByLabel(wxS("Quick fix..."), &dialog);
	Require(button && button->IsEnabled(), "missing problem quick fix");
	auto click = [&] {
		wxCommandEvent event(wxEVT_BUTTON, button->GetId());
		button->GetEventHandler()->ProcessEvent(event);
	};
	dialogs.preview.clear();
	click();
	Require(dialogs.preview.Contains(wxS("An earlier alignment")) && !dialogs.preview.Contains(wxS("occupied_alignment")) && row.Text.get() == source && !history.CanUndo(), "list preview changed the document");
	dialogs.answer = wxID_OK;
	click();
	Require(row.Text.get() == R"(甲😀A{\an7\pos(80,80)}B{\an3}C)" && history.CanUndo(), "list confirmation did not keep first anchor");
	Require(history.Undo(file, [&](SubtitleHistoryBookmark const&) {
		auto *restored = &file.Events.front();
		selection.SetSelectionAndActive({restored}, restored);
		control.SetTextTo(restored->Text.get());
	}) && file.Events.front().Text.get() == source && !history.CanUndo(), "one undo did not restore the position source");
}

void LargeOutputReview() {
	AssFile file;
	file.LoadDefault();
	Selection rows{&file.Events.front()};
	for (int i = 1; i < 1000; ++i) {
		auto *row = new AssDialogue;
		row->Text = ass_cases::Optimize;
		file.Events.push_back(*row);
		rows.insert(row);
	}
	file.Commit("initial", AssFile::COMMIT_NEW);
	SelectionController selection(&file);
	selection.SetSelectionAndActive(rows, &file.Events.front());
	Fixture fixture;
	auto& control = *fixture.control;
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetTextTo(file.Events.front().Text.get());
	PreviewDialogs dialogs;
	dialogs.Register();
	auto unregister = agi::make_scope_exit([&] { dialogs.Unregister(); });
	dialogs.answer = wxID_CANCEL;
	dialogs.before_close = [&](wxDialog& review) {
		for (auto child : review.GetChildren()) {
			auto *list = dynamic_cast<wxListCtrl *>(child);
			if (!list) continue;
			Require(list->IsVirtual() && list->GetItemCount() == 1000, "large selection lost rows");
			list->SetItemState(999, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
			auto *details = dynamic_cast<wxTextCtrl *>(review.GetChildren().front());
			Require(details && details->GetValue().Contains(wxS("#1000")), "last row details unavailable");
			dialogs.preview = details->GetValue();
		}
	};
	wxMenu menu;
	control.Language().AppendLanguageActions(menu);
	wxCommandEvent event(wxEVT_MENU, menu.FindItem(wxS("Export optimized copy...")));
	menu.ProcessEvent(event);
	Require(dialogs.preview.Contains(wxS("#1000")), "missing large review");
}

void ProblemTiming() {
	using Clock = std::chrono::steady_clock;
	AssFile file;
	file.LoadDefault();
	auto& first = file.Events.front();
	first.Text = ass_cases::S03;
	for (int i = 1; i < 10000; ++i) {
		auto *row = new AssDialogue;
		row->Text = first.Text;
		file.Events.push_back(*row);
	}
	file.Commit("initial", AssFile::COMMIT_NEW);
	SelectionController selection(&file);
	selection.SetSelectionAndActive({&first}, &first);
	Fixture fixture;
	auto& control = *fixture.control;
	TextSelectionController text;
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetTextTo(first.Text.get());
	auto start = Clock::now();
	PausedProblems dialog(control.GetParent(), file, selection, text, control.Language());
	dialog.Drain();
	auto loaded = Clock::now();
	first.Text = "plain";
	file.Commit("edit", AssFile::COMMIT_DIAG_TEXT, -1, &first);
	control.SetTextTo(first.Text.get());
	dialog.Drain();
	auto updated = Clock::now();
	dialog.Reload();
	dialog.Drain();
	auto ms = [](auto duration) { return std::chrono::duration<double, std::milli>(duration).count(); };
	std::cout << "10000 rows: initial ms=" << ms(loaded - start) << " live edit ms=" << ms(updated - loaded)
		<< " manual rescan ms=" << ms(Clock::now() - updated) << '\n';
}

void ProblemNavigation() {
	AssFile file;
	file.LoadDefault();
	auto *first = &file.Events.front();
	first->Text = R"(甲😀{\pos(1,2)\pos(3,4)}A)";
	auto *second = new AssDialogue;
	second->Text = first->Text;
	file.Events.push_back(*second);
	auto *third = new AssDialogue;
	third->Text = R"(甲😀{\bord2)";
	file.Events.push_back(*third);
	for (auto effect : {"template line", "code once"}) {
		auto *excluded = new AssDialogue;
		excluded->Text = third->Text;
		excluded->Effect = effect;
		excluded->Comment = true;
		file.Events.push_back(*excluded);
	}
	SubtitleHistory history;
	agi::signal::Connection commits = file.AddUndoManager([&](AssFileCommit c) { history.Record(file, c, {}, 10); });
	file.Commit("initial", AssFile::COMMIT_NEW);
	auto baseline = history.CurrentRevision();
	uint64_t document = 1;
	SelectionController selection(&file);
	selection.SetSelectionAndActive({first, second}, first);
	Fixture fixture;
	auto& control = *fixture.control;
	TextSelectionController text;
	text.SetControl(&control);
	auto detach = agi::make_scope_exit([&] { text.SetControl(static_cast<wxTextCtrl *>(nullptr)); });
	control.Language().BindLanguageDocument(file, selection, [&] { return LanguageViewState{.document = document, .revision = history.CurrentRevision()}; });
	agi::signal::Connection active = selection.AddActiveLineListener([&](AssDialogue *line) { control.SetTextTo(line->Text.get()); });
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	control.SetTextTo(first->Text.get());
	text.SetSelection(0, 0);
	PausedProblems dialog(control.GetParent(), file, selection, text, control.Language());
	wxListCtrl *list = nullptr;
	std::vector<wxChoice *> filters;
	for (auto child : dialog.GetChildren()) {
		if (auto choice = dynamic_cast<wxChoice *>(child)) filters.push_back(choice);
		if (auto view = dynamic_cast<wxListCtrl *>(child)) list = view;
	}
	Require(list && filters.size() == 3, "missing problem controls");
	auto filter = [&](int which, int value) {
		auto box = filters.at(which);
		box->SetSelection(value);
		wxCommandEvent event(wxEVT_CHOICE, box->GetId());
		box->GetEventHandler()->ProcessEvent(event);
	};
	auto click = [&](wxString const& name) {
		auto button = wxWindow::FindWindowByLabel(name, &dialog);
		Require(button && button->IsEnabled(), "missing or disabled problem action");
		wxCommandEvent event(wxEVT_BUTTON, button->GetId());
		button->GetEventHandler()->ProcessEvent(event);
	};
	text.SetSelection(27, 27);
	dialog.Reload();
	dialog.Step(1);
	Require(control.GetSelectionStart() == 27, "F4 wrapped before the next event was scanned");
	dialog.Drain();
	Require(selection.GetActiveLine() == second && control.GetSelectionStart() == 17, "queued F4 missed the next event");
	text.SetSelection(0, 0);
	dialog.Reload();
	dialog.Step(-1);
	Require(control.GetSelectionStart() == 0, "reverse jump wrapped to a later issue during the first scan");
	dialog.Drain();
	Require(selection.GetActiveLine() == first && control.GetSelectionStart() == 17, "reverse jump missed the previous event");
	text.SetSelection(0, 0);
	dialog.Reload();
	dialog.Step(1);
	dialog.Step(1);
	dialog.Drain();
	Require(selection.GetActiveLine() == second && control.GetSelectionStart() == 17, "second F4 reselected the only live issue");
	selection.SetSelectionAndActive({first, second}, first);
	text.SetSelection(0, 0);
	dialog.Reload();
	dialog.Step(1);
	Require(control.GetSelectionStart() == 17, "first F4 waited despite a verified live result");
	dialog.Drain();
	Require(list->GetItemCount() == 4 && control.GetSelectionStart() == 17 && control.GetSelectionEnd() == 26,
		"first scan did not navigate to the rejected position");
	Require(selection.GetSelectedSet().size() == 2, "same-row navigation changed the grid selection");
	Require(!wxWindow::FindWindowByLabel(wxS("Quick fix..."), &dialog)->IsEnabled(), "multi-selection allowed a repair");
	click(wxS("Related source"));
	Require(control.GetSelectionStart() == 8 && control.GetSelectionEnd() == 17, "wrong related position");
	filter(1, 2);
	Require(list->GetItemCount() == 2, "warning filter did not retain both events");
	list->SetItemState(1, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
	auto *fix = wxWindow::FindWindowByLabel(wxS("Quick fix..."), &dialog);
	Require(fix && !fix->IsEnabled(), "inactive row enabled a quick fix");
	wxCommandEvent attempt(wxEVT_BUTTON, fix->GetId());
	fix->GetEventHandler()->ProcessEvent(attempt);
	Require(selection.GetActiveLine() == first && selection.GetSelectedSet() == Selection{first, second}
		&& control.GetSelectionStart() == 8 && control.GetSelectionEnd() == 17 && history.CurrentRevision() == baseline,
		"reviewing an inactive problem navigated or edited the selection");
	list->SetItemState(0, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
	dialog.Step(1);
	dialog.Drain();
	Require(selection.GetActiveLine() == second && control.GetSelectionStart() == 17, "identical text hid a different event");
	dialog.Step(1);
	dialog.Drain();
	Require(selection.GetActiveLine() == first, "filtered navigation did not wrap");
	filter(1, 3);
	Require(list->GetItemCount() == 1 && selection.GetActiveLine() == first, "filter navigated without activation");
	dialog.Step(-1);
	dialog.Drain();
	Require(selection.GetActiveLine() == third && control.GetSelectionStart() == 14 && control.GetSelectionEnd() == 14,
		"zero-width navigation selected a character");
	wxTextCtrl *details = nullptr;
	for (auto child : dialog.GetChildren())
		if (auto view = dynamic_cast<wxTextCtrl *>(child)) details = view;
	Require(details != nullptr, "missing problem details");
	Require(details->GetValue().Contains(wxS("甲😀{\\bord2▏")) && details->GetValue().Contains(wxS("Related source  {"))
		&& !details->GetValue().Contains(wxS("missing_close_brace")), "insertion context or opening delimiter missing");
	click(wxS("Related source"));
	Require(control.GetSelectionStart() == 7 && control.GetSelectionEnd() == 8, "opening delimiter not selected");
	filter(2, 3);
	Require(!list->GetItemCount() && control.IndicatorValueAt(16, 7), "target filter changed the active model");
	filter(2, 0);
	filter(0, 1);
	control.SetTextTo(third->Text.get() + "}");
	dialog.Drain();
	Require(!list->GetItemCount() && !control.IndicatorValueAt(16, 7), "stale committed issue covered the live buffer");
	selection.SetSelectionAndActive({first}, first);
	dialog.Drain();
	filter(0, 0);
	Require(list->GetItemCount() == 1, "leaving an overlay did not restore committed text");
	Require(history.CurrentRevision() == baseline && first->Text == second->Text && third->Text.get() == R"(甲😀{\bord2)", "navigation edited subtitles");

	dialog.Reload();
	auto old_targets = dialog.Take();
	dialog.Step(1);
	auto mod = OPT_SET("App/ASS Language Targets/VSFilterMod");
	mod->SetBool(true);
	mod->SetBool(false);
	dialog.Drain();
	dialog.Reload();
	auto old_document = dialog.Take();
	++document;
	control.SetTextTo(first->Text.get());
	dialog.Reload();
	dialog.Drain();
	dialog.Reload();
	auto old_revision = dialog.Take();
	file.Events.erase_and_dispose(file.Events.iterator_to(*third), [](auto p) { delete p; });
	file.Commit("remove", AssFile::COMMIT_DIAG_ADDREM);
	dialog.Reload();
	dialog.Drain();
	text.SetSelection(0, 0);
	old_revision->Execute();
	old_document->Execute();
	old_targets->Execute();
	Require(!list->GetItemCount() && control.IndicatorValueAt(14, 17) && control.GetSelectionEnd() == 0
		&& selection.GetActiveLine() == first && dialog.queued.empty(), "late result replaced the current view");
	filter(1, 0);
	control.SetTextTo("clean");
	dialog.Reload();
	dialog.Step(1);
	control.SetTextTo("temporary");
	dialog.Drain();
	Require(list->GetItemCount() == 1 && selection.GetActiveLine() == first, "typing did not cancel the queued jump");
	dialog.Reload();
	dialog.Step(1);
	selection.SetSelectionAndActive({second}, second);
	dialog.Drain();
	Require(selection.GetActiveLine() == second && control.GetSelectionEnd() != 26, "line switch did not cancel the queued jump");
	file.Events.splice(file.Events.begin(), file.Events, file.Events.iterator_to(*second));
	file.Commit("reorder", AssFile::COMMIT_ORDER);
	dialog.Reload();
	dialog.Drain();
	Require(list->GetItemCount() == 2 && second->Row == 0, "reordered rows not republished");
	wxListEvent activate(wxEVT_LIST_ITEM_ACTIVATED, list->GetId());
	activate.SetIndex(1);
	list->GetEventHandler()->ProcessEvent(activate);
	dialog.Drain();
	Require(selection.GetActiveLine() == first && control.GetSelectionStart() == 17, "activation followed a stale row number");
	control.SetTextTo("clean");
	dialog.Reload();
	dialog.Step(-1);
	dialog.Drain();
	Require(selection.GetActiveLine() == second && control.GetSelectionStart() == 17, "queued reverse jump missed the preceding event");
	second->Text = "clean";
	file.Commit("text", AssFile::COMMIT_DIAG_TEXT, -1, second);
	control.SetTextTo(second->Text.get());
	dialog.Drain();
	Require(list->GetItemCount() == 1 && list->GetItemText(0, 0) == wxS("2"), "edit lost the unaffected event during debounce");
	dialog.Step(1);
	Require(selection.GetActiveLine() == first, "retained result was not navigable");
	file.Styles.front().outline_w = 5;
	file.Commit("style", AssFile::COMMIT_STYLES);
	Require(!list->GetItemCount(), "style change retained stale results");
	dialog.Drain();
	dialog.Reload();
	auto cancelled = dialog.Take();
	click(wxS("Cancel scan"));
	cancelled->Execute();
	Require(!list->GetItemCount() && dialog.queued.empty(), "cancelled scan resumed");
	control.SetTextTo(std::string("A\x80" "B"));
	filter(0, 1);
	dialog.Reload();
	dialog.Drain();
	Require(list->GetItemCount() == 1 && list->GetItemText(0, 5) == wxS("The marked text (�) is not valid UTF-8."), "missing malformed byte diagnostic");
	dialog.Step(1);
	Require(control.GetSelectionStart() == 1 && control.GetSelectionEnd() == 2 && dialog.queued.empty(),
		"isolated continuation byte triggered a stale-source refresh");
	Require(details->GetValue().Contains(wxS("Affected text  �")), "invalid byte has no visible source");
	control.SetTextTo(std::string("A\xC0\xAF"));
	dialog.Drain();
	Require(list->GetItemCount() == 2, "adjacent malformed bytes merged");
	dialog.Step(1);
	Require(control.GetSelectionStart() == 2 && control.GetSelectionEnd() == 3 && dialog.queued.empty(), "could not select second malformed byte");
	dialog.Step(-1);
	Require(control.GetSelectionStart() == 1 && control.GetSelectionEnd() == 2 && dialog.queued.empty(), "could not select malformed prefix");
	dialog.Reload();
	auto disabled = dialog.Take();
	OPT_SET("App/ASS Language Hints")->SetBool(false);
	disabled->Execute();
	Require(!list->GetItemCount() && control.Language().Diagnostics().empty(), "disabled view accepted an old result");
}

void MissingDelimiterHints() {
	using namespace aegisub::ass;
	std::string long_text = std::string(39, 'a') + "😀甲";
	Require(SourceFragment(long_text, {.length = long_text.size()}) == wxString(wxUniChar('a'), 39) + wxS("😀…"), "source cut through a character");
	Require(SourceFragment(std::string_view("\xC0\xAF\0", 3), {.length = 3}) == wxS("��␀"), "damaged source lost a placeholder");
	Fixture fixture;
	auto& control = *fixture.control;
	OPT_SET("App/ASS Language Hints")->SetBool(true);
	auto check = [&](std::string const& text, size_t opening, size_t insertion) {
		control.SetTextTo(text);
		auto line = Evaluate(ParseDialogueText(text), {.target = Target::Libass});
		auto tip = FormatLanguageHints({line}, insertion, nullptr);
		Require(!tip.empty() && FormatLanguageHints({line}, opening, nullptr) == tip, "marked delimiter lost its insertion hint");
		Require(control.IndicatorValueAt(16, opening) != 0, "missing delimiter not marked");
		HoverOver(control, static_cast<int>(opening));
		control.CallTipCancel();
	};
	std::string const unfinished = R"(甲😀{\bord2)";
	check(unfinished, unfinished.find('{'), unfinished.size());
	control.SetTextTo(unfinished + "}");
	Require(control.IndicatorValueAt(16, unfinished.find('{')) == 0, "completed block retained its marker");
	std::string const position = R"({\pos(1,2}A)";
	check(position, position.find('('), position.find('}'));
	auto *libass = OPT_SET("App/ASS Language Targets/libass");
	auto *vsfilter = OPT_SET("App/ASS Language Targets/VSFilter");
	libass->SetBool(false);
	std::string const single = R"(\{\bord2)";
	control.SetTextTo(single);
	Require(std::ranges::any_of(control.Language().Diagnostics(), [](Diagnostic const& d) {
		return d.issue.code == "missing_close_brace" && d.targets == std::vector{Target::VSFilter} && d.Marker().start == 1;
	}), "the VSFilter delimiter did not reach the problem list source");
	auto vs = Evaluate(ParseDialogueText(single), {.target = Target::VSFilter});
	Require(!FormatLanguageHints({vs}, 1, nullptr).empty(), "VSFilter lost its opening delimiter hint");
	bool const vs_marked = control.IndicatorValueAt(16, 1) != 0;
	libass->SetBool(true);
	vsfilter->SetBool(false);
	std::string const doubled = R"(\\{\bord2)";
	control.SetTextTo(doubled);
	Require(control.Language().Diagnostics().empty(), "libass produced a problem for an escaped brace");
	auto lib = Evaluate(ParseDialogueText(doubled), {.target = Target::Libass});
	Require(FormatLanguageHints({lib}, 2, nullptr).empty(), "libass treated an escaped brace as a delimiter");
	bool const lib_marked = control.IndicatorValueAt(16, 2) != 0;
	vsfilter->SetBool(true);
	Require(vs_marked && !lib_marked, "delimiter markers disagree with selected target hints");
	auto duplicate = Evaluate(ParseDialogueText(ass_cases::S03), {.target = Target::Libass});
	Require(FormatLanguageHints({duplicate}, duplicate.tree->Source().find("pos"), nullptr).empty(), "winning position inherited a conflict");
	OPT_SET("App/ASS Language Hints")->SetBool(false);
}

void LanguageHints() {
	AssFile file;
	file.LoadDefault();
	SelectionController selection(&file);
	auto row = &file.Events.front();
	selection.SetSelectionAndActive({row}, row);
	Fixture fixture;
	auto& control = *fixture.control;
	auto hints = OPT_SET("App/ASS Language Hints");
	Require(!hints->GetBool(), "language hints must be opt-in");
	auto libass = OPT_SET("App/ASS Language Targets/libass");
	auto vsfilter = OPT_SET("App/ASS Language Targets/VSFilter");
	auto mod = OPT_SET("App/ASS Language Targets/VSFilterMod");
	Require(libass->GetBool() && vsfilter->GetBool() && !mod->GetBool(), "wrong analysis defaults");
	control.SetTextTo(R"({\pos()");
	Require(!control.IndicatorValueAt(16, 0), "disabled diagnostic");
	hints->SetBool(true);
	Require(control.IndicatorValueAt(16, 0), "unfinished block has no diagnostic");
	control.GotoPos(control.GetTextLength());
	for (auto c : std::string("1,2)}")) control.AddText(wxString(c));
	fixture.DrainPaintWithoutRefresh();
	Require(!control.IndicatorValueAt(16, 0), "completed input retains diagnostic");
	control.SelectAll();
	std::string const line = R"(A{\an7\pos(80,80)}B{\an3\pos(500,300)}C)";
	control.PasteText(line);
	auto check = [&] {
		Require(Text(control) == line, "language hints changed source");
		Require(control.IndicatorValueAt(14, line.rfind("pos")) && !control.IndicatorValueAt(11, line.rfind("pos")), "missing or misclassified ignored position");
		Require(control.IndicatorGetStyle(11) == wxSTC_INDIC_SQUIGGLE && control.IndicatorGetStyle(14) == wxSTC_INDIC_DOTS
			&& control.IndicatorGetStyle(16) == wxSTC_INDIC_DASH, "diagnostics depend on color alone");
		Require(control.IndicatorValueAt(14, line.rfind("an")), "missing ignored alignment");
		Require(!control.IndicatorValueAt(14, line.find("an")), "effective alignment marked as a problem");
		Require(control.IndicatorValueAt(12, line.find("pos")), "missing effective position");
		for (int index : {0, 18, 38}) Require(control.IndicatorValueAt(12, index), "incomplete line scope");
	};
	check();
	libass->SetBool(false);
	check();
	vsfilter->SetBool(false);
	Require(!control.IndicatorValueAt(14, line.rfind("pos")), "syntax-only mode retained a semantic diagnostic");
	control.SetTextTo(R"({\bord8px}A)");
	Require(control.IndicatorValueAt(11, 7), "syntax-only mode lost malformed arguments");
	control.SetTextTo(line);
	mod->SetBool(true);
	check();
	libass->SetBool(true);
	vsfilter->SetBool(true);
	check();
	mod->SetBool(false);
	auto const prefixed = "Banner;10" + line;
	control.SetTextTo(prefixed, "Banner;10");
	Require(control.IndicatorValueAt(14, prefixed.rfind("pos")) != 0, "file prefix did not clear the effect");
	control.RefreshEventMode("Banner;10", true);
	Require(control.IndicatorValueAt(14, prefixed.rfind("pos")) == 0, "extradata prefix did not restore scrolling");
	control.SetTextTo(prefixed, "Banner;10", false);
	Require(control.IndicatorValueAt(14, prefixed.rfind("pos")) != 0, "removing extradata retained scrolling");
	control.SetCodeMode(true);
	control.RefreshEventMode("Banner;10", true);
	control.SetCodeMode(false);
	Require(control.IndicatorValueAt(14, prefixed.rfind("pos")) == 0, "leaving code mode lost the extradata prefix");
	control.SetTextTo(line, "Banner,20,1");
	Require(control.IndicatorValueAt(14, line.rfind("pos")) == 0, "serialized effect retained a position conflict");
	control.SetTextTo(line, "Banner;20;1");
	Require(!control.IndicatorValueAt(14, line.rfind("pos")), "same text retained the previous event effect");
	control.RefreshEventMode("");
	check();
	control.RefreshEventMode("Scroll up;0;100;20");
	Require(!control.IndicatorValueAt(14, line.rfind("pos")), "effect edit retained a position conflict");
	control.SetTextTo(line);
	check();
	control.SetSelection(29, 30);
	control.PasteText("5");
	Require(!control.CallTipActive(), "native popup created synchronously during paste");
	wxIdleEvent idle;
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "position explanation missing after idle");
	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
	check();
	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
	hints->SetBool(false);
	Require(!control.IndicatorValueAt(14, line.rfind("pos")) && !control.IndicatorValueAt(12, 0), "disabled service retains hints");
	hints->SetBool(true);
	control.SetTextTo(R"({\bord8px}A)");
	Require(!control.IndicatorValueAt(11, 6) && control.IndicatorValueAt(11, 7) && control.IndicatorValueAt(11, 8)
		&& !control.IndicatorValueAt(11, 9), "diagnostic should cover only px");
	control.GotoPos(7);
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "trailing units need an explanation");
	control.GotoPos(control.GetTextLength());
	control.GetEventHandler()->ProcessEvent(idle);
	Require(!control.CallTipActive(), "leaving the diagnostic retained its explanation");
	control.GotoPos(7);
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "returning to the diagnostic lost its explanation");
	control.CallTipCancel();
	control.GetEventHandler()->ProcessEvent(idle);
	Require(!control.CallTipActive(), "idle reopened a dismissed explanation");
	for (char const *digit : {"7", "8"}) {
		control.SetSelection(6, 7);
		control.PasteText(digit);
		Require(!control.CallTipActive(), "editing reopened the explanation before idle");
	}
	control.GetEventHandler()->ProcessEvent(idle);
	Require(control.CallTipActive(), "final edit lost the diagnostic explanation");
	control.SetSelection(7, 9);
	control.PasteText("0");
	Require(!control.CallTipActive(), "correcting the diagnostic retained its explanation");
	control.SetTextTo(R"({\bord2}A{\bord4}B)");
	HoverOver(control, 3);
	Require(control.CallTipActive() && control.IndicatorValueAt(13, 8) && !control.IndicatorValueAt(13, 17), "hover crossed an overriding border");
	LeaveEditor(control);
	Require(!control.IndicatorValueAt(13, 8), "hover scope remained after leaving");
	std::string const song = ass_cases::Cumulative;
	control.SetTextTo(song);
	HoverOver(control, 3);
	Require(control.CallTipActive() && control.IndicatorValueAt(13, song.find('A')) && control.IndicatorValueAt(13, song.find('B'))
		&& !control.IndicatorValueAt(13, song.find('C')), "karaoke hover lost cumulative scope or crossed kt");
	LeaveEditor(control);
	std::string const timed = ass_cases::TimedBorder;
	control.SetTextTo(timed);
	HoverOver(control, 3);
	Require(control.CallTipActive() && control.IndicatorValueAt(13, timed.find('A')), "missing time hid a possible input");
	LeaveEditor(control);
	control.Language().BindLanguageDocument(file, selection, [] { return LanguageViewState{.document = 1, .revision = 1}; });
	row->Text = R"({\an})";
	control.SetTextTo(row->Text.get());
	control.GotoPos(4);
	wxKeyEvent completion(wxEVT_CHAR_HOOK);
	completion.m_keyCode = WXK_SPACE;
	completion.SetControlDown(true);
	// The host installs its shortcut dispatcher after the control constructor.
	control.Bind(wxEVT_CHAR_HOOK, [](wxKeyEvent& event) {
		if (!event.CmdDown() || event.GetKeyCode() != WXK_SPACE) event.Skip();
	});
	control.GetEventHandler()->ProcessEvent(completion);
	Require(control.AutoCompActive(), "alignment parameters missing");
	hints->SetBool(false);
	Require(!control.AutoCompActive(), "disabled service retained completion");
	hints->SetBool(true);
	control.SetReadOnly(true);
	control.GetEventHandler()->ProcessEvent(completion);
	Require(!control.AutoCompActive(), "read-only completion offered");
	control.SetReadOnly(false);
	control.SetTextTo("another line");
	Require(Text(control) == "another line", "stale text after switching rows");
	fixture.DrainPaintWithoutRefresh();
	Require(!control.IndicatorValueAt(12, 0), "stale position scope after row change");
	// Timings compare the same synchronous edits without a machine-specific pass threshold.
	for (int count : {0, 1, 2, 3}) {
		bool enabled = count != 0;
		vsfilter->SetBool(count >= 2);
		mod->SetBool(count == 3);
		hints->SetBool(enabled);
		control.SetTextTo(line);
		auto start = std::chrono::steady_clock::now();
		for (int i = 0; i < 200; ++i) {
			auto digit = static_cast<int>(line.find("500"));
			control.SetSelection(digit, digit + 1);
			control.PasteText(i % 2 ? "5" : "6");
		}
		auto elapsed = std::chrono::steady_clock::now() - start;
		std::cout << "STC single-byte replacement, models=" << count << " us/edit="
			<< std::chrono::duration<double, std::micro>(elapsed).count() / 200 << '\n';
		Require(Text(control) == line, "single-byte updates changed other text");
		if (enabled) {
			check();
			start = std::chrono::steady_clock::now();
			HoverOver(control, static_cast<int>(line.rfind("pos")));
			std::cout << "STC hover including dwell ms=" << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() << '\n';
			LeaveEditor(control);
		}
		else {
			MouseAt(control, control.PointFromPosition(static_cast<int>(line.rfind("pos"))));
			Require(!WaitForTip(control, true, std::chrono::milliseconds(650)), "disabled language hints showed a tag hover");
		}
		start = std::chrono::steady_clock::now();
		for (int i = 0; i < 40; ++i) mod->SetBool(i % 2 != 0);
		std::cout << "STC target switch us=" << std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 40 << '\n';
	}
	hints->SetBool(false);
}

void PasteAndImmediateLineSwitch() {
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("A old B");
	control.SetSelection(2, 5);
	control.PasteText("\xe4\xb8\xad\r\n{\\b1}hi");
	Require(Text(control) == "A \xe4\xb8\xad\\N{\\b1}hi B", "paste corrupted UTF-8 or newline conversion");
	RequireCaret(control, 14);
	Require(control.GetStyleAt(5) == agi::ass::SyntaxStyle::LINE_BREAK, "pasted line break lost styling");
	Require(control.GetStyleAt(9) == agi::ass::SyntaxStyle::TAG, "pasted tag lost styling");
	control.AddText(wxS("a"));
	control.AddText(wxS("b"));
	control.SetTextTo("{\\i1}new");
	fixture.DrainPaintWithoutRefresh();
	Require(Text(control) == "{\\i1}new", "queued paste or typing crossed a line switch");
	Require(control.GetStyleAt(2) == agi::ass::SyntaxStyle::TAG, "line switch retained the previous style");
}

void DeferredStylingAndWordSelection() {
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("one two");
	Require(control.GetBoundsOfWordAtPosition(5) == std::pair{4, 3}, "initial word boundaries");
	control.SetSelection(0, 3);
	control.ReplaceSelection(wxS("longer"));
	wxStyledTextEvent click(wxEVT_STC_DOUBLECLICK, control.GetId());
	click.SetPosition(8);
	control.ProcessWindowEvent(click);
	Require(control.GetSelectionStart() == 7 && control.GetSelectionEnd() == 10, "double-click used pre-edit offsets");
	Require(control.GetBoundsOfWordAtPosition(8) == std::pair{7, 3}, "word selection used pre-edit offsets");
	std::string const next = R"({\b1}next)";
	control.SetTextTo(next);
	fixture.DrainPaintWithoutRefresh();
	Require(Text(control) == next, "late notification replaced the new line");
	Require(control.GetStyleAt(2) == agi::ass::SyntaxStyle::TAG, "late notification applied stale styles");
	control.SetCodeMode(true);
	Require(control.GetLexer() == wxSTC_LEX_LUA, "code mode lost the Lua lexer");
	fixture.painted_snapshots.clear();
	control.SetTextTo("local value = 1");
	fixture.DrainPaintWithoutRefresh();
	Require(!fixture.painted_snapshots.empty(), "no Lua paint after switching mode");
	auto const& lua = fixture.painted_snapshots.front();
	Require(lua.text == "local value = 1" && lua.styles.at(0) == wxSTC_LUA_WORD, "first paint lost Lua styling");
	control.SetTextTo(next);
	control.SetCodeMode(false);
	Require(control.GetStyleAt(2) == agi::ass::SyntaxStyle::TAG, "same text did not regain ASS styling");
	control.SetTextTo("{\\p1}m 1 2{\\p0}word");
	Require(control.GetBoundsOfWordAtPosition(5).second == 0, "drawing command was treated as a word");
	Require(control.GetBoundsOfWordAtPosition(16) == std::pair{15, 4}, "text after a drawing was not selectable");
}

void EventAndUndoState() {
	Fixture fixture;
	auto& control = *fixture.control;
	for (bool const handlers_enabled : {false, true}) {
		for (bool const collect_undo : {false, true}) {
			control.SetEvtHandlerEnabled(handlers_enabled);
			control.SetUndoCollection(collect_undo);
			control.EmptyUndoBuffer();
			int const mask = wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT;
			control.SetModEventMask(mask);
			control.SetTextTo(handlers_enabled ? "{\\pos(20,3)}visible" : "{\\pos(2,3)}disabled");
			Require(control.GetEvtHandlerEnabled() == handlers_enabled, "event-handler state changed");
			Require(control.GetUndoCollection() == collect_undo, "undo-collection mode changed");
			Require(control.GetModEventMask() == mask, "modification event mask changed");
			Require(!control.CanUndo() && !control.CanRedo(), "external synchronization entered native undo history");
			// Ensure both iterations take the changed-text path.
			control.SetTextTo("reset");
		}
	}
	Require(fixture.text_modifications == 0, "external synchronization emitted insert/delete events");
	control.SetEvtHandlerEnabled(true);
	control.SetUndoCollection(true);
	control.SetTextTo("final");
	control.SetSelection(5, 5);
	control.AddTextRaw("!");
	Require(Text(control) == "final!" && control.CanUndo(), "native editing was not restored");
	Require(fixture.text_modifications > 0, "native editing notifications were not restored");
	control.Undo();
	Require(Text(control) == "final", "native undo did not restore the synchronized text");
}

void OuterFreezeAndFinalPaint() {
	namespace style = agi::ass::SyntaxStyle;
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("first");
	fixture.DrainPaintWithoutRefresh();
	fixture.painted_snapshots.clear();
	int const before = fixture.paints;
	control.Freeze();
	control.Freeze();
	control.SetTextTo("{\\b1}final");
	Require(control.IsFrozen(), "SetTextTo released the caller's freeze");
	control.Thaw();
	Require(control.IsFrozen(), "SetTextTo changed the outer nested freeze count");
	control.Thaw();
	Require(!control.IsFrozen(), "SetTextTo left an extra freeze outstanding");
	fixture.DrainPaintWithoutRefresh();
	RequireNaturalPaints(fixture, before, {{.text = "{", .style = style::OVERRIDE}, {.text = "\\", .style = style::PUNCTUATION}, {.text = "b", .style = style::TAG}, {.text = "1", .style = style::PARAMETER}, {.text = "}", .style = style::OVERRIDE}, {.text = "final", .style = style::NORMAL}});
}

void UnfrozenNaturalPaint() {
	namespace style = agi::ass::SyntaxStyle;
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("{\\b1}first");
	fixture.DrainPaintWithoutRefresh();
	// Prime the unchanged-text fast path before another real synchronization.
	control.SetTextTo("{\\b1}first");
	fixture.DrainPaintWithoutRefresh();
	fixture.painted_snapshots.clear();
	int const before = fixture.paints;
	control.SetTextTo("{\\b0}second");
	fixture.DrainPaintWithoutRefresh();
	RequireNaturalPaints(fixture, before, {{.text = "{", .style = style::OVERRIDE}, {.text = "\\", .style = style::PUNCTUATION}, {.text = "b", .style = style::TAG}, {.text = "0", .style = style::PARAMETER}, {.text = "}", .style = style::OVERRIDE}, {.text = "second", .style = style::NORMAL}});
	Require(!control.IsFrozen(), "unfrozen synchronization left redraw frozen");
}

#ifdef __WXMSW__
void ThemeIsolation() {
	using namespace aegisub::theme;
	auto& service = Themes();
	Fixture fixture;
	auto& ctrl = *fixture.control;
	ctrl.SetTextTo("{\\c&H000000&}\xe5\xad\x97\xe5\xb9\x95");
	ctrl.SetSelection(13, 19);
	auto const edits = fixture.text_modifications;
	SystemColorInputs system;
	system.highlight = {26, 235, 255};
	system.highlight_text = {};
	system.text = {255, 255, 255};
	service.RefreshSystemColors(ThemeTone::Dark, true, system);
	Require(service.Current().editor.selection_fg == system.highlight_text, "missing high contrast selection foreground");
	for (auto tone : {ThemeTone::Dark, ThemeTone::Light}) {
		service.RefreshSystemColors(tone, false, {});
		auto const revision = service.Current().revision;
		auto const dark = tone == ThemeTone::Dark;
		auto *inactive = OPT_SET(dark ? "Colour/Subtitle/Background" : "Colour/Dark/Subtitle/Background");
		inactive->SetColor(agi::Color(3, 4, 5));
		Require(service.Current().revision == revision, "inactive editor theme broadcast");
		auto *active = OPT_SET(dark ? "Colour/Dark/Subtitle/Background" : "Colour/Subtitle/Background");
		OPT_SET("Subtitle/Edit Box/Use DirectWrite")->SetBool(dark);
		auto const technology = ctrl.GetTechnology();
		std::cout << "STC technology " << technology << '\n';
		auto const background = dark ? agi::Color(44, 55, 66) : agi::Color(220, 230, 240);
		active->SetColor(background);
		Require(ctrl.GetTechnology() == technology, "palette edit changed rendering technology");
		Require(ctrl.StyleGetBackground(wxSTC_STYLE_DEFAULT) == wxColour(background.r, background.g, background.b), "editor theme did not refresh");
		RequireIndicators(ctrl, 5, 11, 0, -1);
		Require((ctrl.IndicatorValueAt(17, 5) != 0) == dark, "black ASS swatch frame did not follow contrast");
		Require(ctrl.GetSelectionStart() == 13 && ctrl.GetSelectionEnd() == 19 && fixture.text_modifications == edits,
			"theme changed text or selection");
	}
}

void CoalescedPaintRequests() {
	Fixture fixture;
	fixture.TracePaintEvents();
	auto& control = *fixture.control;
	auto const directory = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "stc-paint-%%%%%%%%");
	auto shutdown = agi::make_scope_exit([] { perf_trace::Shutdown(); });
	control.TraceCommittedChange(); // Tracing is off. The next exposure has no request.
	perf_trace::InitializeAt(directory, "stc-smoke", "log");
	auto paint = [&](char const *phase) {
		control.Refresh(false);
		fixture.RecordPaintState(phase);
		fixture.DrainPaintWithoutRefresh();
		fixture.RecordPaintState("drained");
	};
	paint("exposure-before");
	control.SetTextTo("first");
	paint("set-text");
	control.TraceCommittedChange();
	control.AppendText(wxS(" edit"));
	control.TraceCommittedChange();
	paint("merged-change");
	control.TraceCommittedChange();
	paint("single-change");
	paint("exposure-after");
	perf_trace::Shutdown();
	control.TraceCommittedChange();
	paint("trace-off");

	using Fields = std::map<std::string, std::string>;
	std::vector<Fields> requests;
	bool exposure_before = false, exposure_after = false;
	std::ifstream trace(directory / "trace.ndjson");
	Require(trace.good(), "missing STC trace");
	for (std::string line; std::getline(trace, line);) {
		std::istringstream input(line);
		auto const event = agi::json_util::parse(input);
		json::Object const& record = event;
		if (static_cast<json::String const&>(record.at("name")) != "subtitle/editbox/stc_paint_timing") continue;
		json::Object const& payload = record.at("payload");
		std::istringstream message(static_cast<json::String const&>(payload.at("message")));
		Fields fields;
		for (std::string token; message >> token;) {
			auto const split = token.find('=');
			fields.emplace(token.substr(0, split), token.substr(split + 1));
		}
		if (fields.at("source") == "none") {
			Require(fields.at("updates") == "0" && !fields.contains("requested_ns") && !fields.contains("first_requested_ns"), "exposure reused an edit request");
			exposure_before |= requests.empty();
			exposure_after |= requests.size() == 3;
		}
		else requests.push_back(std::move(fields));
	}
	if (!exposure_before || !exposure_after || requests.size() != 3) {
		std::cerr << "stc requests=" << requests.size() << " exposure_before=" << exposure_before
			<< " exposure_after=" << exposure_after << " trace=" << directory << '\n';
	}
	Require(exposure_before && exposure_after && requests.size() == 3, "expected three requested paints between unrequested exposures");
	for (size_t i = 0; i < requests.size(); ++i) {
		auto const& fields = requests[i];
		Require(fields.at("source") == (i == 0 ? "set_text" : "change"), "wrong paint source");
		Require(fields.at("updates") == (i == 1 ? "2" : "1"), "wrong merged request count");
		Require(fields.contains("first_requested_ns"), "first paint request timestamp missing");
		auto const first = std::stoll(fields.at("first_requested_ns"));
		auto const last = std::stoll(fields.at("requested_ns"));
		auto const first_wait = std::stod(fields.at("first_paint_queue_wait_ms"));
		auto const last_wait = std::stod(fields.at("paint_queue_wait_ms"));
		Require(i == 1 ? first_wait > last_wait : first_wait == last_wait, "queue waits disagree with coalescing");
		Require((i == 1 ? first < last : first == last) && last <= std::stoll(fields.at("start_ns")), "first and last request timestamps are inconsistent");
		if (i) Require(first >= std::stoll(requests[i - 1].at("end_ns")), "first request crossed paint boundaries");
	}
	trace.close();
	std::filesystem::remove_all(directory);
}
#endif

void WrapAndScrollbarThresholds() {
	Fixture fixture;
	fixture.TracePaintEvents();
	auto& control = *fixture.control;
	control.SetTextTo("short");
	fixture.DrainPaintWithoutRefresh();
	auto wraps = [&](char const *phase) {
		int const count = control.WrapCount(0);
		fixture.RecordPaintState(phase, count);
		return count;
	};
	Require(wraps("short") == 1, "short text unexpectedly wraps");
	std::string long_text;
	for (int word = 0; word < 600; ++word)
		long_text += "wrapped word ";
	fixture.painted_snapshots.clear();
	int const before = fixture.paints;
	control.SetTextTo(long_text);
	fixture.DrainPaintWithoutRefresh();
	RequireNaturalPaints(fixture, before, {{.text = long_text, .style = agi::ass::SyntaxStyle::NORMAL}});
	Require(Text(control) == long_text, "wrapping changed synchronized text");
	Require(wraps("long") > control.LinesOnScreen(),
			"long text did not cross the visible wrapped-line threshold");
	control.ScrollToEnd();
	fixture.DrainPaintWithoutRefresh();
	fixture.RecordPaintState("scrolled");
	Require(control.GetFirstVisibleLine() > 0, "wrapped text did not become scrollable");
	control.SetTextTo("short again");
	fixture.RecordPaintState("shrink");
	fixture.DrainPaintWithoutRefresh();
	fixture.RecordPaintState("drained");
	Require(Text(control) == "short again", "shrinking scrollable text left stale content");
	Require(wraps("shrunk") == 1, "shrinking text did not recompute wrapping");
	Require(control.GetFirstVisibleLine() == 0, "shrinking text left the viewport scrolled past the text");
	Require(!control.IsFrozen(), "wrap/scrollbar transitions left redraw frozen");
	Require(fixture.text_modifications == 0, "wrap/scrollbar transitions emitted editing events");
}
}

int main(int argc, char **argv) {
	if (!wxEntryStart(argc, argv)) {
		std::cerr << "wxWidgets initialization failed\n";
		return 1;
	}
	int result = 0;
	try {
		Require(wxTheApp->CallOnInit(), "wxApp initialization failed");
		for (auto const& test : {std::pair{"Utf8CaretAndNoopSelection", Utf8CaretAndNoopSelection},
								 std::pair{"RepeatedSelectionAfterReload", RepeatedSelectionAfterReload},
								 std::pair{"FirstPaintAfterSplice", FirstPaintAfterSplice},
								 std::pair{"NumericAndStructuralStyles", NumericAndStructuralStyles},
								 std::pair{"Utf8StylesAndIndependentIndicators", Utf8StylesAndIndependentIndicators},
								 std::pair{"LanguageWrites", LanguageWrites},
								 std::pair{"SignatureHints", SignatureHints},
								 std::pair{"LineSwitchCallTip", LineSwitchCallTip},
								 std::pair{"TemplateCallTip", TemplateCallTip},
								 std::pair{"LanguageComparison", LanguageComparison},
								 std::pair{"TextHover", TextHover},
								 std::pair{"MouseHover", MouseHover},
								 std::pair{"DiagnosticSources", DiagnosticSources},
								 std::pair{"LargeOutputReview", LargeOutputReview},
								 std::pair{"ProblemTiming", ProblemTiming},
								 std::pair{"ProblemNavigation", ProblemNavigation},
								 std::pair{"PositionActions", PositionActions},
								 std::pair{"StaticMotionDiagnostics", StaticMotionDiagnostics},
								 std::pair{"MissingDelimiterHints", MissingDelimiterHints},
								 std::pair{"LanguageHints", LanguageHints},
								 std::pair{"LanguageResetAlias", LanguageResetAlias},
								 std::pair{"ReferenceNavigation", ReferenceNavigation},
								 std::pair{"AutomaticLanguageCompletion", AutomaticLanguageCompletion},
								 std::pair{"LanguageCompletion", LanguageCompletion},
								 std::pair{"LanguageActions", LanguageActions},
								 std::pair{"BorderActions", BorderActions},
								 std::pair{"PasteAndImmediateLineSwitch", PasteAndImmediateLineSwitch},
								 std::pair{"DeferredStylingAndWordSelection", DeferredStylingAndWordSelection},
								 std::pair{"EventAndUndoState", EventAndUndoState},
								 std::pair{"OuterFreezeAndFinalPaint", OuterFreezeAndFinalPaint},
								 std::pair{"UnfrozenNaturalPaint", UnfrozenNaturalPaint},
#ifdef __WXMSW__
								 std::pair{"ThemeIsolation", ThemeIsolation},
								 std::pair{"CoalescedPaintRequests", CoalescedPaintRequests},
#endif
								 std::pair{"WrapAndScrollbarThresholds", WrapAndScrollbarThresholds}}) {
			// The control's unscoped option listeners must not survive into another case.
			Runtime runtime;
			std::cout << "RUN " << test.first << '\n';
			test.second();
			std::cout << "PASS " << test.first << '\n';
		}
	}
	catch (agi::Exception const& error) {
		std::cerr << "FAIL " << error.GetMessage() << '\n';
		result = 1;
	}
	catch (std::exception const& error) {
		std::cerr << "FAIL " << error.what() << '\n';
		result = 1;
	}
	wxTheApp->OnExit();
	wxEntryCleanup();
	return result;
}
