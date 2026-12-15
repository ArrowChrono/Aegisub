#include "options.h"
#include "perf_trace.h"
#include "subs_edit_ctrl_stc.h"
#include "text_selection_controller.h"
#include "thesaurus.h"
#include "command/command.h"

#include <libaegisub/ass/dialogue_parser.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/json.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>

#include <boost/locale/generator.hpp>

#include <wx/app.h>
#include <wx/frame.h>
#include <wx/init.h>
#include <wx/menu.h>
#include <wx/utils.h>

#include <chrono>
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

// Build the real popup without entering a modal menu loop.
struct SubsEditMenuSmoke {
	static bool Ready(SubsStyledTextEditCtrl& control) {
		return !control.thesaurus->Lookup("orbit").empty();
	}

	static void Populate(SubsStyledTextEditCtrl& control, wxMenu& menu) {
		control.SetTextTo("orbit");
		control.currentWordPos = control.GetBoundsOfWordAtPosition(1);
		control.currentWord = "orbit";
		control.AddThesaurusEntries(menu);
	}
};

class SubsEditSmokeApp final : public wxApp {
	public:
	bool OnInit() override { return true; }
};

wxIMPLEMENT_APP_NO_MAIN(SubsEditSmokeApp);

// Null-context SetTextTo must never invoke application commands. Keep this
// boundary fail-fast instead of hosting the unrelated application controllers.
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
		config::path = &paths;
		paths.SetToken("?data", std::filesystem::current_path());
		paths.SetToken("?user", std::filesystem::temp_directory_path());
		OPT_SET("Tool/Thesaurus/Language")->SetString("");
		OPT_SET("Tool/Spell Checker/Language")->SetString("");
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
		config::opt = nullptr;
		options.reset();
		agi::log::log = nullptr;
	}
};

class Fixture final {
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

	void DrainPaintWithoutRefresh() const {
		control->Update();
		wxTheApp->ProcessPendingEvents();
	}
};

void RequireCaret(SubsStyledTextEditCtrl const& control, int expected) {
	Require(control.GetCurrentPos() == expected, "caret byte offset is not the old character index");
	Require(control.GetSelectionStart() == expected && control.GetSelectionEnd() == expected,
			"changed text must collapse selection at the restored caret");
}

void LargeThesaurusMenuRoutesSuggestions() {
	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-menu-%%%%%%%%");
	std::filesystem::create_directory(root);
	auto cleanup = agi::make_scope_exit([&] { std::filesystem::remove_all(root); });
	config::path->SetToken("?user", root);
	config::path->SetToken("?data", root);
	OPT_SET("Path/Dictionary")->SetString("?user");
	std::ofstream(root / "th_en_US.idx", std::ios::binary) << "UTF-8\n1\norbit|6\n";
	{
		std::ofstream data(root / "th_en_US.dat", std::ios::binary);
		data << "UTF-8\norbit|2\n(noun)|orbit";
		for (int i = 1; i <= 998; ++i) {
			data << "|word" << i;
		}
		data << "\n(verb)|orbit|circle|revolve|rotate\n";
	}
	Fixture fixture;
	auto& control = *fixture.control;
	OPT_SET("Tool/Thesaurus/Language")->SetString("en_US");
	auto wait_for_dictionary = [&] {
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
		while (!SubsEditMenuSmoke::Ready(control)) {
			Require(std::chrono::steady_clock::now() < deadline, "test thesaurus did not load");
			wxTheApp->ProcessPendingEvents();
			wxMilliSleep(1);
		}
	};
	wait_for_dictionary();
	wxMenu menu;
	wxMenuInvokingWindowSetter invoking(menu, &control);
	SubsEditMenuSmoke::Populate(control, menu);
	auto *suggestions = menu.FindItemByPosition(0)->GetSubMenu();
	Require(suggestions != nullptr && suggestions->GetMenuItemCount() == 2, "missing thesaurus groups");
	auto *verbs = suggestions->FindItemByPosition(1)->GetSubMenu();
	Require(verbs != nullptr && verbs->GetMenuItemCount() == 3, "truncated thesaurus suggestions");
	size_t index = 0;
	for (auto const *expected : {"circle", "revolve", "rotate"}) {
		control.SetTextTo("orbit");
		auto const id = verbs->FindItemByPosition(index++)->GetId();
		Require(verbs->SendEvent(id), "unhandled suggestion " + std::string(expected));
		Require(Text(control) == expected, "wrong replacement for " + std::string(expected));
		Require(OPT_GET("Tool/Spell Checker/Language")->GetString().empty(), "suggestion changed spelling language");
		Require(OPT_GET("Tool/Thesaurus/Language")->GetString() == "en_US", "suggestion changed language");
	}
	auto *languages = menu.FindItemByPosition(1)->GetSubMenu();
	Require(languages != nullptr && languages->GetMenuItemCount() == 2, "missing language commands");
	Require(languages->SendEvent(languages->FindItemByPosition(0)->GetId()), "disable was not handled");
	Require(OPT_GET("Tool/Thesaurus/Language")->GetString().empty(), "disable did not clear language");
	Require(languages->SendEvent(languages->FindItemByPosition(1)->GetId()), "language was not handled");
	Require(OPT_GET("Tool/Thesaurus/Language")->GetString() == "en_US", "wrong language selected");
	wait_for_dictionary();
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
	control.SetIndicatorCurrent(0);
	control.IndicatorFillRange(0, control.GetTextLength());
	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
	OPT_SET("Subtitle/Highlight/Syntax")->SetBool(true);
	for (int byte = 0; byte < control.GetTextLength(); ++byte) {
		Require(control.IndicatorValueAt(0, byte) == 0, "stale spelling indicator");
		Require((control.IndicatorValueAt(15, byte) != 0) == (byte >= 1 && byte < 4), "unrelated indicator changed");
	}
	control.SetTextTo("");
	RequireStyles(control, {});
}

#ifdef WITH_HUNSPELL
void DictionarySwitchRestylesCurrentText() {
	auto root = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-stc-%%%%%%%%");
	std::filesystem::create_directory(root);
	auto cleanup = agi::make_scope_exit([&] { std::filesystem::remove_all(root); });
	config::path->SetToken("?user", root);
	OPT_SET("Path/Dictionary")->SetString("?user");
	for (auto const& word : {"color", "colour"}) {
		std::ofstream(root / (std::string(word) + ".aff")) << "SET UTF-8\n";
		std::ofstream(root / (std::string(word) + ".dic")) << "1\n" << word << '\n';
	}
	Fixture fixture;
	auto& control = *fixture.control;
	control.SetTextTo("color colour");
	control.SetSelection(1, 4);
	auto check = [&](std::string const& language, int error_begin, int error_end) {
		OPT_SET("Tool/Spell Checker/Language")->SetString(language);
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
		while (error_begin >= 0 && !control.IndicatorValueAt(0, error_begin)) {
			Require(std::chrono::steady_clock::now() < deadline, "dictionary not applied: " + language);
			wxTheApp->ProcessPendingEvents();
			wxMilliSleep(1);
		}
		for (int i = 0; i < control.GetTextLength(); ++i) {
			Require((control.IndicatorValueAt(0, i) != 0) == (i >= error_begin && i < error_end), "incorrect spelling range");
			Require(control.GetStyleAt(i) == agi::ass::SyntaxStyle::NORMAL, "spelling changed syntax style");
		}
		Require(control.GetSelectionStart() == 1 && control.GetSelectionEnd() == 4, "dictionary moved selection");
	};
	check("color", 6, 12);
	check("colour", 0, 5);
	check("", -1, -1);
	Require(fixture.text_modifications == 0, "dictionary change edited text");

	check("color", 6, 12);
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
		for (size_t pos = expected.find("colour"); pos != std::string::npos; pos = expected.find("colour", pos + 6)) {
			for (size_t byte = pos; byte < pos + 6; ++byte) {
				Require((first.indicators.at(byte) & 1) != 0, "first paint lost a spelling range");
			}
		}
		if (expected.empty()) {
			Require(first.styles.empty() && first.indicators.empty(), "empty paint retained styles");
			return;
		}
		fixture.painted_snapshots.clear();
		OPT_SET("Subtitle/Highlight/Syntax")->SetBool(false);
		for (int byte = 0; byte < control.GetTextLength(); ++byte) {
			Require(control.IndicatorValueAt(0, byte) == 0, "disabled syntax retained a spelling range");
		}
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
	OPT_SET("Tool/Spell Checker/Language")->SetString("");
}
#endif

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
void CoalescedPaintRequests() {
	Fixture fixture;
	auto& control = *fixture.control;
	auto const directory = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "stc-paint-%%%%%%%%");
	auto shutdown = agi::make_scope_exit([] { perf_trace::Shutdown(); });
	control.TraceCommittedChange(); // Tracing is off. The next exposure has no request.
	perf_trace::InitializeAt(directory, "stc-smoke", "log");
	auto paint = [&] {
		control.Refresh(false);
		fixture.DrainPaintWithoutRefresh();
	};
	paint();
	control.SetTextTo("first");
	paint();
	control.TraceCommittedChange();
	control.AppendText(wxS(" edit"));
	control.TraceCommittedChange();
	paint();
	control.TraceCommittedChange();
	paint();
	paint();
	perf_trace::Shutdown();
	control.TraceCommittedChange();
	paint();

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
	auto& control = *fixture.control;
	control.SetTextTo("short");
	fixture.DrainPaintWithoutRefresh();
	Require(control.WrapCount(0) == 1, "short text unexpectedly wraps");
	std::string long_text;
	for (int word = 0; word < 600; ++word)
		long_text += "wrapped word ";
	fixture.painted_snapshots.clear();
	int const before = fixture.paints;
	control.SetTextTo(long_text);
	fixture.DrainPaintWithoutRefresh();
	RequireNaturalPaints(fixture, before, {{.text = long_text, .style = agi::ass::SyntaxStyle::NORMAL}});
	Require(Text(control) == long_text, "wrapping changed synchronized text");
	Require(control.WrapCount(0) > control.LinesOnScreen(),
			"long text did not cross the visible wrapped-line threshold");
	control.ScrollToEnd();
	fixture.DrainPaintWithoutRefresh();
	Require(control.GetFirstVisibleLine() > 0, "wrapped text did not become scrollable");
	control.SetTextTo("short again");
	fixture.DrainPaintWithoutRefresh();
	Require(Text(control) == "short again", "shrinking scrollable text left stale content");
	Require(control.WrapCount(0) == 1, "shrinking text did not recompute wrapping");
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
		std::locale::global(boost::locale::generator().generate(""));
		for (auto const& test : {std::pair{"LargeThesaurusMenuRoutesSuggestions", LargeThesaurusMenuRoutesSuggestions},
								 std::pair{"Utf8CaretAndNoopSelection", Utf8CaretAndNoopSelection},
								 std::pair{"NumericAndStructuralStyles", NumericAndStructuralStyles},
								 std::pair{"Utf8StylesAndIndependentIndicators", Utf8StylesAndIndependentIndicators},
#ifdef WITH_HUNSPELL
								 std::pair{"DictionarySwitchRestylesCurrentText", DictionarySwitchRestylesCurrentText},
#endif
								 std::pair{"PasteAndImmediateLineSwitch", PasteAndImmediateLineSwitch},
								 std::pair{"DeferredStylingAndWordSelection", DeferredStylingAndWordSelection},
								 std::pair{"EventAndUndoState", EventAndUndoState},
								 std::pair{"OuterFreezeAndFinalPaint", OuterFreezeAndFinalPaint},
								 std::pair{"UnfrozenNaturalPaint", UnfrozenNaturalPaint},
#ifdef __WXMSW__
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
