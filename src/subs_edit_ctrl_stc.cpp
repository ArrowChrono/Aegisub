// Copyright (c) 2005, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include "subs_edit_ctrl_stc.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "ass_language_options.h"
#include "ass_diagnostics.h"
#include <map>
#include "project.h"
#include "video_controller.h"
#include "subs_controller.h"
#include "command/command.h"
#include "compat.h"
#include "options.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "perf_trace.h"
#include "perf_trace_log.h"
#include "selection_controller.h"
#include "automation/lua_source_tools.h"
#include "theme/wx_theme_helpers.h"
#include "theme/refresh_counts.h"
#include "text_selection_controller.h"
#include "subtitle_character_markers.h"
#include "subtitle_edit_ops.h"
#include "utils.h"

#include <libaegisub/ass/dialogue_parser.h>
#include <libaegisub/ass/text.h>
#include <libaegisub/calltip_provider.h>
#include <libaegisub/character_count.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <chrono>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/dnd.h>
#include <wx/intl.h>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/filedlg.h>
#include <libaegisub/fs.h>
#include <libaegisub/exception.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>
#include <wx/textdlg.h>
#include <wx/utils.h>
#include <wx/wupdlock.h>
#include <wx/weakref.h>

#ifdef __WXMSW__
#include <windows.h>
#include "font_file_lister_dwrite.h"
#undef ERROR // agi::ass::SyntaxStyle::ERROR
#endif

namespace {
	constexpr int BRACE_HIGHLIGHT_INDICATOR = 2;
	constexpr int BRACE_BAD_INDICATOR = 3;
	// Character markers own indicators 4–9; keep numbers centralized.
	// Primary/alt pairs share style so consecutive same-kind ranges paint as
	// separate units (Scintilla merges runs of a single indicator).
	constexpr int CHAR_MARKER_SPACE_INDICATOR = 4;           // U+0020 / U+3000 dashed box
	constexpr int CHAR_MARKER_SPACE_ALT_INDICATOR = 7;
	constexpr int CHAR_MARKER_OTHER_SPACE_INDICATOR = 5;     // other whitespace dashed underline
	constexpr int CHAR_MARKER_OTHER_SPACE_ALT_INDICATOR = 8;
	constexpr int CHAR_MARKER_ERROR_INDICATOR = 6;           // solid error box
	constexpr int CHAR_MARKER_ERROR_ALT_INDICATOR = 9;
	// Colour swatch indicator over the hex digits of \c-family parameters:
	// a box stroked and tinted in the tag's colour. The colour comes from the
	// per-range indicator value (INDICFLAG_VALUEFORE); the value must carry
	// wxSTC_INDICVALUEBIT or a pure-black swatch would vanish.
	constexpr int COLOR_SWATCH_BOX_INDICATOR = 10;
	constexpr int COLOR_SWATCH_FRAME_INDICATOR = 17;
	constexpr int ASS_DIAGNOSTIC_INDICATOR = 11;
	constexpr int ASS_RELATED_INDICATOR = 12;
	constexpr int ASS_SCOPE_INDICATOR = 13;
	constexpr int ASS_WARNING_INDICATOR = 14;
	constexpr int ASS_INCOMPLETE_INDICATOR = 16;
	constexpr int HOVER_DELAY_MS = 250;
	constexpr int HOVER_DURATION_MS = 5000;

#ifdef __WXMSW__
	std::int64_t PaintTimingNowNs() noexcept {
		return std::chrono::duration_cast<std::chrono::nanoseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	double PaintTimingDurationMs(std::int64_t started_ns, std::int64_t finished_ns) noexcept {
		return static_cast<double>(finished_ns - started_ns) / 1'000'000.0;
	}

	const char *FaceSourceName(DWriteBridge::TextFormatFace::Source source) {
		switch (source) {
			case DWriteBridge::TextFormatFace::Source::None: return "none";
			case DWriteBridge::TextFormatFace::Source::Raw: return "raw";
			case DWriteBridge::TextFormatFace::Source::LogFont: return "logfont";
			case DWriteBridge::TextFormatFace::Source::Typographic: return "typographic";
			case DWriteBridge::TextFormatFace::Source::GdiFallback: return "gdi-fallback";
		}
		return "?";
	}
#endif

	void ConfigureCharacterMarkerIndicator(wxStyledTextCtrl* ctrl, int indicator, int style, wxColour const& colour, int fill_alpha, int outline_alpha) {
		ctrl->IndicatorSetStyle(indicator, style);
		ctrl->IndicatorSetForeground(indicator, colour);
		ctrl->IndicatorSetUnder(indicator, true);
		ctrl->IndicatorSetAlpha(indicator, fill_alpha);
		ctrl->IndicatorSetOutlineAlpha(indicator, outline_alpha);
	}

	std::string Utf8EncodeCodepoint(char32_t cp) {
		std::string out;
		if (cp <= 0x7F) {
			out.push_back(static_cast<char>(cp));
		} else if (cp <= 0x7FF) {
			out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		} else if (cp <= 0xFFFF) {
			out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		} else {
			out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
		}
		return out;
	}

	wxString KindTitle(aegisub::CharacterMarkerKind kind, char32_t cp) {
		using K = aegisub::CharacterMarkerKind;
		if ((cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xE0100 && cp <= 0xE01EF))
			return _("Variation Selector");
		switch (cp) {
		case 0x0020: return _("Space");
		case 0x3000: return _("Ideographic Space");
		case 0x00A0: return _("No-Break Space");
		case 0x0009: return _("Tab");
		case 0x000A: return _("Line Feed");
		case 0x000D: return _("Carriage Return");
		case 0x200B: return _("Zero Width Space");
		case 0x200C: return _("Zero Width Non-Joiner");
		case 0x200D: return _("Zero Width Joiner");
		case 0x200E: return _("Left-to-Right Mark");
		case 0x200F: return _("Right-to-Left Mark");
		case 0xFEFF: return _("Byte Order Mark");
		case 0x2060: return _("Word Joiner");
		default:
			break;
		}
		switch (kind) {
		case K::Space: return _("Space");
		case K::IdeographicSpace: return _("Ideographic Space");
		case K::NoBreakSpace: return _("No-Break Space");
		case K::UnicodeWhitespace: return _("Unicode Whitespace");
		case K::CarriageReturn: return _("Carriage Return");
		case K::LineFeed: return _("Line Feed");
		case K::Tab: return _("Tab");
		case K::Control: return _("Control Character");
		case K::BidiControl: return _("Bidirectional Control Character");
		case K::JoinControl: return _("Join Control Character");
		case K::Invisible: return _("Invisible Character");
		}
		return _("Invisible Character");
	}

	wxString CategoryDescription(std::string const& code) {
		if (code == "Zs") return _("Space Separator (Zs)");
		if (code == "Zl") return _("Line Separator (Zl)");
		if (code == "Zp") return _("Paragraph Separator (Zp)");
		if (code == "Cc") return _("Control (Cc)");
		if (code == "Cf") return _("Format (Cf)");
		if (code == "Cn") return _("Unassigned (Cn)");
		if (code == "Co") return _("Private Use (Co)");
		if (code == "Cs") return _("Surrogate (Cs)");
		if (!code.empty())
			return wxString::Format(_("General Category (%s)"), to_wx(code).wx_str());
		return _("General Category");
	}

	bool IsHighlightableBrace(int character) {
		return character == '{' || character == '}' || character == '(' || character == ')';
	}

	int ScintillaColourOf(agi::Color const& color) {
		// Scintilla colours are 0x00BBGGRR.
		return (color.b << 16) | (color.g << 8) | color.r;
	}

	// UPDATEUI must not copy the entire Scintilla buffer for a brace check.
	bool IsEscapedOpenBrace(wxStyledTextCtrl const& ctrl, int position) {
		return ctrl.GetCharAt(position) == '{' && agi::ass::EscapedOpening(position,
			[&ctrl](size_t i) { return ctrl.GetCharAt(static_cast<int>(i)); });
	}

	int FindMatchingCurlyBrace(wxStyledTextCtrl const& ctrl, int brace_position) {
		int const direction = ctrl.GetCharAt(brace_position) == '{' ? 1 : -1;
		int const brace = ctrl.GetCharAt(brace_position);
		int const opposite = brace == '{' ? '}' : '{';
		int depth = 1;

		for (int pos = brace_position + direction; pos >= 0 && pos < ctrl.GetTextLength(); pos += direction) {
			int const character = ctrl.GetCharAt(pos);
			if (character == '{' && IsEscapedOpenBrace(ctrl, pos))
				continue;
			if (character == brace)
				++depth;
			else if (character == opposite && --depth == 0)
				return pos;
		}

		return wxSTC_INVALID_POSITION;
	}
}

/// Event ids
// Check menu.h for id range allocation before editing this enum
enum {
	EDIT_MENU_SPLIT_PRESERVE = (wxID_HIGHEST + 1) + 4000,
	EDIT_MENU_SPLIT_ESTIMATE,
	EDIT_MENU_SPLIT_VIDEO,
	EDIT_MENU_CUT,
	EDIT_MENU_COPY,
	EDIT_MENU_PASTE,
	EDIT_MENU_SELECT_ALL,
};

static bool GetAutoCloseCharacterKey(wxKeyEvent const& event, aegisub::subtitle_edit_ops::AutoCloseKey& key) {
	if (event.CmdDown() || event.AltDown())
		return false;

	int unicode_key = event.GetUnicodeKey();
	if (unicode_key == WXK_NONE)
		return false;

	switch (unicode_key) {
	case '{':
		key = aegisub::subtitle_edit_ops::AutoCloseKey::OpenBrace;
		return true;
	case '}':
		key = aegisub::subtitle_edit_ops::AutoCloseKey::CloseBrace;
		return true;
	case '(':
		key = aegisub::subtitle_edit_ops::AutoCloseKey::OpenParen;
		return true;
	case ')':
		key = aegisub::subtitle_edit_ops::AutoCloseKey::CloseParen;
		return true;
	default:
		return false;
	}
}

static bool GetAutoCloseKeyDownKey(wxKeyEvent const& event, aegisub::subtitle_edit_ops::AutoCloseKey& key) {
	if (event.CmdDown() || event.AltDown())
		return false;

	if (event.GetKeyCode() == WXK_BACK) {
		key = aegisub::subtitle_edit_ops::AutoCloseKey::Backspace;
		return true;
	}

	return false;
}

void ApplyAutoCloseEdit(wxStyledTextCtrl *ctrl, aegisub::subtitle_edit_ops::AutoCloseEdit const& edit) {
	if (edit.replace_start != edit.replace_end || !edit.replacement.empty()) {
		ctrl->BeginUndoAction();
		ctrl->SetSelection(edit.replace_start, edit.replace_end);
		ctrl->ReplaceSelection(wxString::FromUTF8Unchecked(edit.replacement.c_str()));
		ctrl->SetSelection(edit.caret, edit.caret);
		ctrl->EndUndoAction();
	}
	else {
		ctrl->SetSelection(edit.caret, edit.caret);
	}
}

#if wxUSE_DRAG_AND_DROP
class SubsStyledTextEditCtrl::DropTarget final : public wxTextDropTarget {
	SubsStyledTextEditCtrl *ctrl;

public:
	explicit DropTarget(SubsStyledTextEditCtrl *ctrl) : ctrl(ctrl) { }

	bool OnDropText(wxCoord x, wxCoord y, wxString const& data) override {
		if (ctrl->code_mode && (data.Find('\r') != wxNOT_FOUND || data.Find('\n') != wxNOT_FOUND)) {
			ctrl->CancelTextDragPreview();
			int const position = ctrl->PositionFromPoint(wxPoint(x, y));
			if (position < 0)
				return false;
			int const anchor = ctrl->GetAnchor(), caret = ctrl->GetCurrentPos();
			ctrl->SetSelection(position, position);
			if (ctrl->InsertCodeText(from_wx(data)))
				return true;
			ctrl->SetAnchor(anchor);
			ctrl->SetCurrentPos(caret);
			return false;
		}
		return ctrl->DoDropText(x, y, data);
	}

	wxDragResult OnEnter(wxCoord x, wxCoord y, wxDragResult result) override {
		return ctrl->DoDragEnter(x, y, result);
	}

	wxDragResult OnDragOver(wxCoord x, wxCoord y, wxDragResult result) override {
		return ctrl->DoDragOver(x, y, result);
	}

	void OnLeave() override {
		ctrl->CancelTextDragPreview();
		ctrl->DoDragLeave();
	}
};
#endif

SubsStyledTextEditCtrl::SubsStyledTextEditCtrl(wxWindow* parent, wxSize wsize, long style, agi::Context *context)
: wxStyledTextCtrl(parent, -1, wxDefaultPosition, wsize, style)
, context(context)
, actions(*this, context, [this] { return composing; }, [this] { return code_mode; },
	[this] { CancelCompletion(); CancelHover(); }, [this] { UpdateLanguageHints(); })
{
	ApplyScintillaTuning();

#if wxUSE_DRAG_AND_DROP
	SetDropTarget(new DropTarget(this));
#endif

	// Set properties
	SetWrapMode(wxSTC_WRAP_WORD);
	SetMarginWidth(1,0);
	UsePopUp(wxSTC_POPUP_NEVER);
	SetStyles();

	// Set hotkeys
	CmdKeyClear(wxSTC_KEY_RETURN, wxSTC_KEYMOD_CTRL);
	CmdKeyClear(wxSTC_KEY_RETURN, wxSTC_KEYMOD_SHIFT);
	CmdKeyClear(wxSTC_KEY_RETURN, wxSTC_KEYMOD_NORM);
	CmdKeyClear(wxSTC_KEY_TAB, wxSTC_KEYMOD_NORM);
	CmdKeyClear(wxSTC_KEY_TAB, wxSTC_KEYMOD_SHIFT);
	CmdKeyClear('D', wxSTC_KEYMOD_CTRL);
	CmdKeyClear('L', wxSTC_KEYMOD_CTRL);
	CmdKeyClear('L', wxSTC_KEYMOD_CTRL | wxSTC_KEYMOD_SHIFT);
	CmdKeyClear('T', wxSTC_KEYMOD_CTRL);
	CmdKeyClear('T', wxSTC_KEYMOD_CTRL | wxSTC_KEYMOD_SHIFT);
	CmdKeyClear('U', wxSTC_KEYMOD_CTRL);
	CmdKeyClear(wxSTC_KEY_HOME, wxSTC_KEYMOD_NORM);
	CmdKeyClear(wxSTC_KEY_HOME, wxSTC_KEYMOD_SHIFT);
	CmdKeyClear(wxSTC_KEY_END, wxSTC_KEYMOD_NORM);
	CmdKeyClear(wxSTC_KEY_END, wxSTC_KEYMOD_SHIFT);

	using std::bind;

	Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& event) {
		CancelHover();
		int const key = event.GetKeyCode();
		bool const paste_shortcut =
			((key == 'V' || key == 'v' || key == WXK_CONTROL_V) && event.GetModifiers() == wxMOD_CMD) ||
			((key == WXK_INSERT || key == WXK_NUMPAD_INSERT) && event.GetModifiers() == wxMOD_SHIFT);
		if (paste_shortcut) {
			if (code_mode || CanPaste())
				Paste();
		}
		else
			event.Skip();
	});
	Bind(wxEVT_CHAR_HOOK, &SubsStyledTextEditCtrl::OnKeyDown, this);
	Bind(wxEVT_CHAR, &SubsStyledTextEditCtrl::OnChar, this);
	Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& event) {
		CancelHover();
		cursor_pos = -1;
		int const pos = PositionFromPoint(event.GetPosition());
		if (pos < repeat_tag_name_bounds.first ||
			pos >= repeat_tag_name_bounds.first + repeat_tag_name_bounds.second)
			repeat_tag_name_bounds = {-1, 0};
		event.Skip();
	});

	Bind(wxEVT_MENU, bind(&SubsStyledTextEditCtrl::Cut, this), EDIT_MENU_CUT);
	Bind(wxEVT_MENU, bind(&SubsStyledTextEditCtrl::Copy, this), EDIT_MENU_COPY);
	Bind(wxEVT_MENU, bind(&SubsStyledTextEditCtrl::Paste, this), EDIT_MENU_PASTE);
	Bind(wxEVT_MENU, bind(&SubsStyledTextEditCtrl::SelectAll, this), EDIT_MENU_SELECT_ALL);

	if (context) {
		auto core = context->GetCore();
		actions.BindLanguageDocument(*core.ass, *core.selectionController, [this] {
			auto now = this->context->GetCore();
			LanguageViewState state{.document = now.subsController->GetDocumentGeneration(), .revision = now.subsController->GetDocumentRevision()};
			if (now.project->VideoProvider() && now.project->Timecodes().IsLoaded())
				state.video_ms = now.project->Timecodes().TimeAtFrame(now.videoController->GetFrameN());
			return state;
		});
		actions.BindPlayback(core.videoController->AddSeekListener([this](int) { RefreshLanguageTime(); }),
			core.project->AddTimecodesListener([this] { RefreshLanguageTime(); }));
		Bind(wxEVT_MENU, bind(&cmd::call, "edit/line/split/preserve", context), EDIT_MENU_SPLIT_PRESERVE);
		Bind(wxEVT_MENU, bind(&cmd::call, "edit/line/split/estimate", context), EDIT_MENU_SPLIT_ESTIMATE);
		Bind(wxEVT_MENU, bind(&cmd::call, "edit/line/split/video", context), EDIT_MENU_SPLIT_VIDEO);
	}

	Bind(wxEVT_CONTEXT_MENU, &SubsStyledTextEditCtrl::OnContextMenu, this);
	Bind(wxEVT_IDLE, std::bind(&SubsStyledTextEditCtrl::UpdateCallTip, this));
	Bind(wxEVT_STC_CHARADDED, [this](wxStyledTextEvent& event) {
		event.Skip();
		// Only typed characters trigger a new query. MODIFIED also fires for paste and history edits.
		int const caret = GetCurrentPos();
		if (caret <= 0 || code_mode || composing || applying_completion || !actions.Bound()
			|| !OPT_GET("App/ASS Language Hints")->GetBool()) {
			return;
		}
		// Skip ordinary dialogue cheaply. The completion engine checks the actual ASS context.
		std::string_view prefix(GetRangePointer(0, caret), caret);
		auto brace = prefix.find_last_of("{}");
		if (brace != std::string_view::npos && prefix[brace] == '{' && prefix.find('\\', brace) != std::string_view::npos) {
			CompleteParameter();
		}
	});
	Bind(wxEVT_STC_UPDATEUI, [this](wxStyledTextEvent& event) {
		if (event.GetUpdated() & (wxSTC_UPDATE_V_SCROLL | wxSTC_UPDATE_H_SCROLL)) {
			CancelHover();
		}
		if (completion_current && (!AutoCompActive() || !completion_current())) CancelCompletion();
		UpdateBraceHighlight();
		event.Skip();
	});
	Bind(wxEVT_STC_USERLISTSELECTION, [this](wxStyledTextEvent& event) {
		if (event.GetListType() == completion_list && completion_current && AutoCompActive()
			&& event.GetText() == AutoCompGetCurrentText())
			AcceptCompletion(AutoCompGetCurrent());
		else event.Skip();
	});
	Bind(wxEVT_STC_DOUBLECLICK, &SubsStyledTextEditCtrl::OnDoubleClick, this);
	Bind(wxEVT_STC_INDICATOR_RELEASE, &SubsStyledTextEditCtrl::OnIndicatorRelease, this);
	Bind(wxEVT_STC_START_DRAG, &SubsStyledTextEditCtrl::OnStartDrag, this);
	Bind(wxEVT_STC_DRAG_OVER, &SubsStyledTextEditCtrl::OnDragOver, this);
	Bind(wxEVT_STC_DO_DROP, &SubsStyledTextEditCtrl::OnDoDrop, this);
	Bind(wxEVT_STC_STYLENEEDED, [this](wxStyledTextEvent&) {
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.style.needed");
		StyleCurrentText(false);
	});

	OPT_SUB("Subtitle/Edit Box/Font Face", &SubsStyledTextEditCtrl::SetStyles, this);
	OPT_SUB("Subtitle/Edit Box/Font Size", &SubsStyledTextEditCtrl::SetStyles, this);
	OPT_SUB("Subtitle/Edit Box/Use DirectWrite", [this](agi::OptionValue const&) {
		ApplyScintillaTuning();
		SetStyles();
	});
	language_options.push_back(aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Editor, [this] {
		SetStyles();
		UpdateColorSwatches();
	}));
	OPT_SUB("Subtitle/Highlight/Syntax", [this](agi::OptionValue const&) {
		if (code_mode)
			SetStyles();
		UpdateStyle();
	});
	OPT_SUB("Subtitle/Highlight/Color Swatches", &SubsStyledTextEditCtrl::UpdateStyle, this);
	language_options.emplace_back(OPT_SUB("App/Call Tips", [this](agi::OptionValue const&) {
		cursor_pos = -1;
		UpdateCallTip();
	}));
	for (auto key : {"App/ASS Language Hints", "App/ASS Language Targets/libass", "App/ASS Language Targets/VSFilter", "App/ASS Language Targets/VSFilterMod"})
		language_options.emplace_back(OPT_SUB(key, [this](agi::OptionValue const&) {
		actions.OptionsChanged();
		}));

	SubscribeCharacterMarkerOptions();
	Bind(wxEVT_MOTION, &SubsStyledTextEditCtrl::OnHoverMotion, this);
	Bind(wxEVT_TIMER, &SubsStyledTextEditCtrl::OnHoverTimer, this, hover_timer.GetId());
	for (auto type : {wxEVT_LEAVE_WINDOW, wxEVT_MOUSEWHEEL, wxEVT_RIGHT_DOWN, wxEVT_MIDDLE_DOWN}) {
		Bind(type, [this](wxMouseEvent& event) {
			CancelHover();
			event.Skip();
		});
	}
	ApplyCharacterMarkerSettings();
}

SubsStyledTextEditCtrl::~SubsStyledTextEditCtrl() = default;

void SubsStyledTextEditCtrl::SetCodeMode(bool enabled) {
	if (code_mode == enabled)
		return;
	CancelTextDragPreview();
	CancelHover();
	code_mode = enabled;
	styles_applied = false;
	analysis = {};
	repeat_tag_name_bounds = {-1, 0};
	CallTipCancel();
	calltip_text.clear();
	calltip_position = static_cast<size_t>(-1);
	cursor_pos = -1;
	ClearCharacterMarkerIndicators();
	marker_indicators_active = false;
	ApplyCharacterMarkerSettings();
	ClearColorSwatchIndicators();
	UpdateLanguageHints();
	BraceHighlight(wxSTC_INVALID_POSITION, wxSTC_INVALID_POSITION);
	SetLexer(code_mode ? wxSTC_LEX_LUA : wxSTC_LEX_CONTAINER);
	SetKeyWords(0, to_wx(code_mode ? "and break do else elseif end false for function goto if in local nil not or repeat return then true until while" : ""));
	SetStyles();
	UpdateStyle();
	UpdateBraceHighlight();
}

#ifdef __WXMSW__
void SubsStyledTextEditCtrl::TracePaintRequest(bool from_change) {
	if (!perf_trace::IsCategoryEnabled(perf_trace::Category::Log)) {
		return;
	}
	// Several committed edits can reach the same WM_PAINT. Its text is the
	// newest version, but the probe still needs the number of merged updates.
	++pending_paint_timing.update_id;
	pending_paint_timing.from_change = from_change;
	pending_paint_timing.requested_ns = PaintTimingNowNs();
	if (pending_paint_timing.updates == 0)
		pending_paint_timing.first_requested_ns = pending_paint_timing.requested_ns;
	++pending_paint_timing.updates;
}

WXLRESULT SubsStyledTextEditCtrl::MSWWindowProc(WXUINT message, WXWPARAM wParam, WXLPARAM lParam) {
	if (message == WM_IME_STARTCOMPOSITION) {
		composing = true;
		actions.InvalidateLanguageActions();
		CallTipCancel();
		cursor_pos = -1;
		actions.NotifyDiagnostics();
	}
	if (message == WM_IME_ENDCOMPOSITION) {
		auto result = wxStyledTextCtrl::MSWWindowProc(message, wParam, lParam);
		composing = false;
		StyleCurrentText(false);
		actions.NotifyDiagnostics();
		return result;
	}
	if (message == WM_SIZE) {
		perf_trace::VideoUiDurationScope trace("subs_edit_stc.resize");
		return wxStyledTextCtrl::MSWWindowProc(message, wParam, lParam);
	}
	if (message != WM_PAINT)
		return wxStyledTextCtrl::MSWWindowProc(message, wParam, lParam);

	perf_trace::VideoUiDurationScope trace("subs_edit_stc.paint");
	if (!perf_trace::IsCategoryEnabled(perf_trace::Category::Log)) {
		pending_paint_timing.updates = 0;
		return wxStyledTextCtrl::MSWWindowProc(message, wParam, lParam);
	}

	auto const paint_started_ns = PaintTimingNowNs();
	auto const timing = pending_paint_timing;
	pending_paint_timing.updates = 0;
	// BeginPaint consumes the update region. Read it without requesting an erase
	// or forcing layout. Query the wrap count only after Scintilla has painted.
	wxRegion dirty(0, 0, 0, 0);
	auto const region_type = ::GetUpdateRgn(static_cast<HWND>(GetHWND()), static_cast<HRGN>(dirty.GetHRGN()), FALSE);
	auto const first_visible = GetFirstVisibleLine();
	auto const result = wxStyledTextCtrl::MSWWindowProc(message, wParam, lParam);
	auto const paint_finished_ns = PaintTimingNowNs();
	std::int64_t pixels = 0;
	if (region_type != 0) {
		for (wxRegionIterator rect(dirty); rect; ++rect) {
			pixels += static_cast<std::int64_t>(rect.GetWidth()) * rect.GetHeight();
		}
	}
	auto const technology = GetTechnology();
	bool const requested = timing.updates != 0;
	char const *const source = timing.from_change ? "change" : "set_text";
	perf_trace::FrameLog("subtitle/editbox/stc_paint_timing").stream()
		<< "update_id=" << timing.update_id
		<< " updates=" << timing.updates
		<< (requested ? " phase=first_paint_complete" : " phase=paint")
		<< " source=" << (requested ? source : "none")
		<< " start_ns=" << paint_started_ns << " end_ns=" << paint_finished_ns
		<< (requested ? " requested_ns=" + std::to_string(timing.requested_ns) : "")
		<< (requested ? " first_requested_ns=" + std::to_string(timing.first_requested_ns) : "")
		<< (requested ? " first_paint_queue_wait_ms=" + std::to_string(PaintTimingDurationMs(timing.first_requested_ns, paint_started_ns)) : "")
		<< (requested ? " paint_queue_wait_ms=" + std::to_string(PaintTimingDurationMs(timing.requested_ns, paint_started_ns)) : "")
		<< (region_type != 0 ? " dirty_pixels=" + std::to_string(pixels) : "")
		<< " wrap_lines=" << WrapCount(0)
		<< " visible_before=" << first_visible << " visible_after=" << GetFirstVisibleLine()
		<< " text_bytes=" << GetTextLength()
		<< " technology=" << (technology == wxSTC_TECHNOLOGY_DIRECTWRITE ? "directwrite" : "default")
		<< " technology_code=" << technology
		<< " paint_ms=" << PaintTimingDurationMs(paint_started_ns, paint_finished_ns);
	return result;
}
#endif

void SubsStyledTextEditCtrl::ApplyScintillaTuning() {
#ifdef __WXMSW__
	// Experimental: default remains GDI (wxSTC_TECHNOLOGY_DEFAULT). DirectWrite
	// was tried then reverted on Win10 (fac78e6a9); keep it opt-in and log the
	// actual technology in case SetTechnology silently fails to initialise D2D.
	bool const want_directwrite = OPT_GET("Subtitle/Edit Box/Use DirectWrite")->GetBool();
	int const requested = want_directwrite
		? wxSTC_TECHNOLOGY_DIRECTWRITE
		: wxSTC_TECHNOLOGY_DEFAULT;
	SetTechnology(requested);
	int const actual = GetTechnology();
	if (perf_trace::IsCategoryEnabled(perf_trace::Category::Log) ||
	    (want_directwrite && actual != wxSTC_TECHNOLOGY_DIRECTWRITE)) {
		LOG_I("subtitle/editbox/stc_technology")
			<< "requested=" << (want_directwrite ? "directwrite" : "default")
			<< " actual=" << (actual == wxSTC_TECHNOLOGY_DIRECTWRITE ? "directwrite" : "default")
			<< " actual_code=" << actual;
	}
#endif
}

BEGIN_EVENT_TABLE(SubsStyledTextEditCtrl,wxStyledTextCtrl)
	EVT_KILL_FOCUS(SubsStyledTextEditCtrl::OnLoseFocus)
END_EVENT_TABLE()

void SubsStyledTextEditCtrl::OnLoseFocus(wxFocusEvent &event) {
	CancelCompletion();
	CancelHover();
	repeat_tag_name_bounds = {-1, 0};
	CallTipCancel();
	event.Skip();
}

void SubsStyledTextEditCtrl::OnChar(wxKeyEvent &event) {
	if (composing) {
		event.Skip();
		return;
	}
	if (code_mode) {
		event.Skip(event.GetKeyCode() != WXK_RETURN);
		return;
	}
	aegisub::subtitle_edit_ops::AutoCloseKey auto_close_key;
	if (!GetAutoCloseCharacterKey(event, auto_close_key)) {
		event.Skip();
		return;
	}

	wxCharBuffer old = GetTextRaw();
	auto const edit = aegisub::subtitle_edit_ops::BuildAutoCloseEdit(
		std::string_view(old.data(), old.length()),
		GetSelectionStart(),
		GetSelectionEnd(),
		auto_close_key);

	if (!edit.handled) {
		event.Skip();
		return;
	}

	ApplyAutoCloseEdit(this, edit);
}

bool SubsStyledTextEditCtrl::TryBefore(wxEvent& event) {
	// The host binds its shortcut dispatcher after construction. Give matching
	// completions priority, leaving Ctrl+Space alone everywhere else.
	if (!code_mode && !composing && event.GetEventType() == wxEVT_CHAR_HOOK) {
		auto& key = static_cast<wxKeyEvent&>(event);
		if (completion_current && AutoCompActive()) {
			auto code = key.GetKeyCode();
			if (!key.HasModifiers()) {
				if (code == WXK_RETURN || code == WXK_NUMPAD_ENTER || code == WXK_TAB) {
					AcceptCompletion(AutoCompGetCurrent());
					return true;
				}
				if (code == WXK_ESCAPE) {
					CancelCompletion();
					return true;
				}
				if (code == WXK_UP || code == WXK_DOWN || code == WXK_PAGEUP || code == WXK_PAGEDOWN) {
					key.DoAllowNextEvent();
					return true;
				}
			}
			CancelCompletion();
		}
		if (key.CmdDown() && !key.AltDown() && !key.ShiftDown() && key.GetKeyCode() == WXK_SPACE && CompleteParameter()) return true;
	}
	return wxStyledTextCtrl::TryBefore(event);
}

void SubsStyledTextEditCtrl::OnKeyDown(wxKeyEvent &event) {
	repeat_tag_name_bounds = {-1, 0};
	event.Skip();
	if (composing) return;
	if (code_mode) {
		if (event.GetKeyCode() == WXK_TAB && !event.CmdDown() && !event.AltDown()) {
			if (event.ShiftDown())
				CmdKeyExecute(wxSTC_CMD_BACKTAB);
			else
				ReplaceSelection(wxS("\t"));
			event.Skip(false);
		}
		else if ((event.GetKeyCode() == WXK_HOME || event.GetKeyCode() == WXK_END) && !event.CmdDown() && !event.AltDown()) {
			int const position = event.GetKeyCode() == WXK_HOME ? 0 : GetTextLength();
			if (event.ShiftDown())
				SetCurrentPos(position);
			else
				SetSelection(position, position);
			event.Skip(false);
		}
		else if ((event.GetKeyCode() == WXK_LEFT || event.GetKeyCode() == WXK_RIGHT) && event.GetModifiers() == wxMOD_ALT)
			event.Skip(false);
		return;
	}

	// Smart Home: navigate backward through ASS text blocks.
	if (event.GetKeyCode() == WXK_HOME && !event.CmdDown() && !event.AltDown()) {
		bool shift = event.ShiftDown();
		int anchor = GetAnchor();
		int pos = GetCurrentPos();
		StyleCurrentText(false);
		int target = aegisub::subtitle_edit_ops::GetPreviousBlockStart(analysis.tokens, pos);

		// Use CallAfter to set selection after all CHAR_HOOK handlers have run,
		// since the parent SubsEditBox::OnKeyDown re-skips the event via hotkey::check.
		if (shift)
			CallAfter([this, anchor, target] {
				SetAnchor(anchor);
				SetCurrentPos(target);
			});
		else
			CallAfter([this, target] { SetSelection(target, target); });

		event.Skip(false);
		return;
	}

	// Smart End: navigate forward through ASS text blocks.
	if (event.GetKeyCode() == WXK_END && !event.CmdDown() && !event.AltDown()) {
		bool shift = event.ShiftDown();
		int anchor = GetAnchor();
		int pos = GetCurrentPos();
		StyleCurrentText(false);
		int target = aegisub::subtitle_edit_ops::GetNextBlockEnd(analysis.tokens, pos);

		// Use CallAfter to set selection after all CHAR_HOOK handlers have run,
		// since the parent SubsEditBox::OnKeyDown re-skips the event via hotkey::check.
		if (shift)
			CallAfter([this, anchor, target] {
				SetAnchor(anchor);
				SetCurrentPos(target);
			});
		else
			CallAfter([this, target] { SetSelection(target, target); });

		event.Skip(false);
		return;
	}

	// Alt+Left/Right: walk the block under the caret through the line one step
	// at a time. Alt+Shift+arrow is Scintilla's rectangular selection, so this
	// requires Alt alone.
	if ((event.GetKeyCode() == WXK_LEFT || event.GetKeyCode() == WXK_RIGHT)
		&& event.GetModifiers() == wxMOD_ALT)
	{
		if (MoveBlockUnderCaret(event.GetKeyCode() == WXK_LEFT
			? aegisub::subtitle_edit_ops::BlockMoveDirection::Left
			: aegisub::subtitle_edit_ops::BlockMoveDirection::Right))
		{
			event.Skip(false);
			return;
		}
	}

	aegisub::subtitle_edit_ops::AutoCloseKey auto_close_key;
	if (GetAutoCloseKeyDownKey(event, auto_close_key)) {
		wxCharBuffer old = GetTextRaw();
		auto const edit = aegisub::subtitle_edit_ops::BuildAutoCloseEdit(
			std::string_view(old.data(), old.length()),
			GetSelectionStart(),
			GetSelectionEnd(),
			auto_close_key);

		if (edit.handled) {
			ApplyAutoCloseEdit(this, edit);
			event.Skip(false);
			return;
		}
	}

	// Workaround for wxSTC eating tabs.
	if (event.GetKeyCode() == WXK_TAB)
		Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
	else if (event.GetKeyCode() == WXK_RETURN && event.GetModifiers() == wxMOD_SHIFT) {
		auto sel_start = GetSelectionStart(), sel_end = GetSelectionEnd();
		wxCharBuffer old = GetTextRaw();
		std::string data(old.data(), sel_start);
		data.append("\\N");
		data.append(old.data() + sel_end, old.length() - sel_end);
		SetTextRaw(data.c_str());

		SetSelection(sel_start + 2, sel_start + 2);
		event.Skip(false);
	}
}

bool SubsStyledTextEditCtrl::MoveBlockUnderCaret(aegisub::subtitle_edit_ops::BlockMoveDirection direction) {
	// Tokenize the live text rather than reusing analysis.tokens: that pair is
	// refreshed from STYLENEEDED at paint time, and an edit spliced at byte
	// offsets from tokens a keystroke older would cut the wrong bytes.
	wxCharBuffer const buffer = GetTextRaw();
	std::string const text(buffer.data(), buffer.length());
	auto const tokens = agi::ass::ProjectDialogue(text, agi::ass::DialogueView::Raw, actions.IsTemplateLine());

	int const anchor = GetAnchor();
	int const caret = GetCurrentPos();
	auto const edit = aegisub::subtitle_edit_ops::MoveBlockAtPosition(
		text, tokens, caret, direction);
	if (!edit.handled)
		return false;

	auto in_block = [&](int position) {
		return position >= edit.block_start && position <= edit.block_end;
	};
	// A selection wholly inside the block rides along with it, so a selected
	// tag stays selected across a run of nudges; anything wider collapses to
	// the caret, which the block carries either way.
	bool const keep_selection = in_block(anchor) && in_block(caret);
	int const new_caret = in_block(caret) ? caret + edit.delta : caret;
	int const new_anchor = keep_selection ? anchor + edit.delta : new_caret;

	BeginUndoAction();
	SetSelection(edit.replace_start, edit.replace_end);
	ReplaceSelection(wxString::FromUTF8Unchecked(edit.replacement.c_str()));
	SetAnchor(new_anchor);
	SetCurrentPos(new_caret);
	EndUndoAction();
	return true;
}

void SubsStyledTextEditCtrl::OnStartDrag(wxStyledTextEvent &event) {
	CancelTextDragPreview();

	drag_source_start = GetSelectionStart();
	drag_source_end = GetSelectionEnd();
	if (drag_source_start == drag_source_end) {
		event.Skip();
		return;
	}

	wxCharBuffer text = GetTextRaw();
	drag_source_text.assign(text.data(), text.length());
	drag_preview_drop = drag_source_start;
	drag_preview_active = true;
	drag_preview_copy = false;
	drag_preview_changed = false;
	event.Skip();
}

int SubsStyledTextEditCtrl::MapTextDragPreviewPosition(int position) const {
	return aegisub::subtitle_edit_ops::MapTextDragPreviewPosition(
		position,
		static_cast<int>(drag_source_text.size()),
		drag_source_start,
		drag_source_end,
		drag_preview_drop,
		drag_preview_copy,
		drag_preview_changed);
}

void SubsStyledTextEditCtrl::SetTextDragPreview(std::string const& text, int selection_start, int selection_end) {
	int const mod_event_mask = GetModEventMask();
	bool const collecting_undo = GetUndoCollection();
	bool const event_handler_enabled = GetEvtHandlerEnabled();

	// Preview edits are transient UI state, not subtitle edits or undo steps.
	SetModEventMask(0);
	SetEvtHandlerEnabled(false);
	if (collecting_undo)
		SetUndoCollection(false);

	SetTargetRange(0, GetTextLength());
	ReplaceTargetRaw(text.data(), static_cast<int>(text.size()));
	SetSelection(selection_start, selection_end);

	if (collecting_undo)
		SetUndoCollection(true);
	SetEvtHandlerEnabled(event_handler_enabled);
	SetModEventMask(mod_event_mask);

	analysis = AnalyzeText(text);
	PrepareStyles(analysis);
	ApplyStyles();
	UpdateBraceHighlight();
	Refresh(false);
}

void SubsStyledTextEditCtrl::CancelTextDragPreview() {
	if (!drag_preview_active)
		return;

	SetTextDragPreview(drag_source_text, drag_source_start, drag_source_end);
	drag_preview_active = false;
	drag_preview_changed = false;
}

void SubsStyledTextEditCtrl::OnDragOver(wxStyledTextEvent &event) {
	if (!drag_preview_active) {
		event.Skip();
		return;
	}

	int const drop_position = MapTextDragPreviewPosition(event.GetPosition());
	bool const copy = event.GetDragResult() == wxDragCopy;
	bool const move = event.GetDragResult() == wxDragMove;
	if ((move || copy) && drop_position == drag_preview_drop && copy == drag_preview_copy) {
		event.SetPosition(drop_position);
		event.Skip();
		return;
	}
	if (!move && !copy) {
		SetTextDragPreview(drag_source_text, drag_source_start, drag_source_end);
		drag_preview_drop = drop_position;
		drag_preview_copy = copy;
		drag_preview_changed = false;
		event.Skip();
		return;
	}

	auto preview = aegisub::subtitle_edit_ops::BuildTextDragPreview(
		drag_source_text,
		drag_source_start,
		drag_source_end,
		drop_position,
		copy);
	SetTextDragPreview(preview.text, preview.selection_start, preview.selection_end);
	drag_preview_drop = drop_position;
	drag_preview_copy = copy;
	drag_preview_changed = preview.changed;
	event.SetPosition(drop_position);
	event.Skip();
}

void SubsStyledTextEditCtrl::OnDoDrop(wxStyledTextEvent &event) {
	if (!drag_preview_active) {
		event.Skip();
		return;
	}

	int const drop_position = MapTextDragPreviewPosition(event.GetPosition());
	SetTextDragPreview(drag_source_text, drag_source_start, drag_source_end);
	drag_preview_active = false;
	drag_preview_changed = false;
	event.SetPosition(drop_position);
	event.Skip();
}

void SubsStyledTextEditCtrl::SetSyntaxStyle(int id, wxFont const& font, std::string const& name) {
	// Size/encoding come from a valid GDI-facing wxFont. DirectWrite family
	// names must not pass through wxFont::SetFaceName — IsValidFacename only
	// knows GDI EnumFontFamiliesEx names and UnRef()s the font on failure.
	auto const& style = editor_palette.syntax.at(name);
	bool const syntax_bold = style.bold;
#ifdef __WXMSW__
	if (!directwrite_face.empty()) {
		// One StyleSetFontAttr instead of StyleSetFont (GDI face) followed by
		// StyleSetFaceName — each StyleSetFaceName sends SCI_STYLESETFONT with
		// its own InvalidateStyleRedraw. resolved.italic is threaded through so
		// an italic edit-box face is not flattened to upright by the remap.
		StyleSetFontAttr(id, font.GetPointSize(), directwrite_face,
		                 syntax_bold, directwrite_style_italic, false,
		                 font.GetEncoding());
		// StyleSetBold inside StyleSetFontAttr writes 400/700 only. Restore the
		// resolved weight for non-bold styles so Medium (500) etc. are kept;
		// bold styles keep 700 and let DirectWrite pick or synthesize a bold face.
		if (directwrite_style_weight > 0 && !syntax_bold)
			StyleSetWeight(id, directwrite_style_weight);
	}
	else
#endif
	{
		StyleSetFont(id, font);
		StyleSetBold(id, syntax_bold);
	}
	StyleSetForeground(id, to_wx(style.fg));
	StyleSetBackground(id, to_wx(style.bg));
}

void SubsStyledTextEditCtrl::SetStyles() {
	if (auto *probe = aegisub::theme::refresh_probe) ++probe->editor_styles;
	wxFont font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
	font.SetEncoding(wxFONTENCODING_DEFAULT); // this solves problems with some fonts not working properly
	wxString fontname = FontFace("Subtitle/Edit Box");
	if (!fontname.empty() && !font.SetFaceName(fontname)) {
		// The configured face was uninstalled or renamed. SetFaceName failed
		// and UnRef'd the shared refdata; the next SetPointSize would then
		// AllocExclusive a fresh default and silently drop the explicit
		// encoding above. Rebuild from the system default instead.
		// Many option subscriptions call SetStyles(); only log when the
		// missing face actually changes, not on every restyle.
		if (fontname != last_missing_font_logged) {
			last_missing_font_logged = fontname;
			LOG_D("subtitle/editbox/font")
				<< "configured edit-box font face is unavailable, using system default: "
				<< from_wx(fontname);
		}
		fontname.clear();
		font = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
		font.SetEncoding(wxFONTENCODING_DEFAULT);
	}
	else
		last_missing_font_logged.clear();
	font.SetPointSize(OPT_GET("Subtitle/Edit Box/Font Size")->GetInt());

#ifdef __WXMSW__
	// Map GDI face strings onto DirectWrite CreateTextFormat family+weight.
	// Do not write the DWrite family back into wxFont (SetFaceName would UnRef
	// when the name is not a GDI-enumerated facename).
	if (GetTechnology() != wxSTC_TECHNOLOGY_DIRECTWRITE || fontname.empty()) {
		directwrite_face.clear();
		directwrite_style_weight = 0;
		directwrite_style_italic = false;
		directwrite_resolve_request_face.clear();
	}
	else if (directwrite_resolve_request_face != fontname) {
		if (!dwrite_face_bridge)
			dwrite_face_bridge = std::make_unique<DWriteBridge>(DWriteBridgeMode::SystemOnly);
		auto resolved = dwrite_face_bridge->ResolveTextFormatFaceFromGdiFace(
			from_wx(fontname), FW_NORMAL, false,
			perf_trace::IsCategoryEnabled(perf_trace::Category::Log));
		directwrite_resolve_request_face = fontname;
		// GdiFallback returns the unproven GDI face together with weight/italic
		// measured from GDI's own substitution for it — DirectWrite substitutes
		// independently, so applying those to the same face name would be worse
		// than not remapping at all. Fall back to the plain GDI branch.
		bool const use_dwrite_face = resolved.ok &&
			resolved.source != DWriteBridge::TextFormatFace::Source::GdiFallback;
		if (use_dwrite_face) {
			directwrite_face = to_wx(resolved.family);
			directwrite_style_weight = resolved.weight;
			directwrite_style_italic = resolved.italic;
			if (perf_trace::IsCategoryEnabled(perf_trace::Category::Log)) {
				// gdi_selected only exists on the HDC probe, which the raw
				// short-circuit skips; omit it there so the log does not look
				// like a dropped field.
				std::string const gdi_log = resolved.gdi_selected_face.empty()
					? std::string()
					: " gdi_selected=" + resolved.gdi_selected_face;
				LOG_I("subtitle/editbox/stc_dwrite_face")
					<< "requested=" << from_wx(fontname)
					<< " source=" << FaceSourceName(resolved.source)
					<< gdi_log
					<< " dwrite_family=" << resolved.family
					<< " weight=" << resolved.weight
					<< " italic=" << (resolved.italic ? 1 : 0);
			}
		}
		else if (resolved.ok) {
			// DirectWrite present but the face name is not provable in the
			// system collection; keep GDI rendering for it.
			directwrite_face.clear();
			directwrite_style_weight = 0;
			directwrite_style_italic = false;
			if (perf_trace::IsCategoryEnabled(perf_trace::Category::Log)) {
				std::string const gdi_log = resolved.gdi_selected_face.empty()
					? std::string()
					: " gdi_selected=" + resolved.gdi_selected_face;
				LOG_I("subtitle/editbox/stc_dwrite_face")
					<< "requested=" << from_wx(fontname)
					<< " source=" << FaceSourceName(resolved.source)
					<< gdi_log
					<< " dwrite_face=unused";
			}
		}
		else {
			// ok == false ⟺ no DirectWrite at all: every resolvable branch
			// fills a family, so there is no second failure mode to report.
			directwrite_face.clear();
			directwrite_style_weight = 0;
			directwrite_style_italic = false;
			if (perf_trace::IsCategoryEnabled(perf_trace::Category::Log)) {
				LOG_I("subtitle/editbox/stc_dwrite_face")
					<< "requested=" << from_wx(fontname)
					<< " dwrite=unavailable";
			}
		}
	}
#endif

	editor_palette = aegisub::theme::Themes().Current().editor;

	namespace ss = agi::ass::SyntaxStyle;
	// STYLE_DEFAULT participates in line metrics (ascent/descent, tab width).
	// Keep it on the same face as syntax styles so row height matches the edit
	// font. Same single StyleSetFontAttr as SetSyntaxStyle — StyleSetFaceName
	// after StyleSetFont would send a second SCI_STYLESETFONT with its own
	// InvalidateStyleRedraw. Fields are set/cleared together inside the guard.
#ifdef __WXMSW__
	if (!directwrite_face.empty()) {
		StyleSetFontAttr(wxSTC_STYLE_DEFAULT, font.GetPointSize(), directwrite_face,
		                 false, directwrite_style_italic, false,
		                 font.GetEncoding());
		if (directwrite_style_weight > 0)
			StyleSetWeight(wxSTC_STYLE_DEFAULT, directwrite_style_weight);
	}
	else
#endif
	{
		StyleSetFont(wxSTC_STYLE_DEFAULT, font);
	}
	SetSyntaxStyle(ss::NORMAL, font, "Normal");
	SetSyntaxStyle(ss::COMMENT, font, "Comment");
	SetSyntaxStyle(ss::DRAWING_CMD, font, "Drawing Command");
	SetSyntaxStyle(ss::DRAWING_X, font, "Drawing X");
	SetSyntaxStyle(ss::DRAWING_Y, font, "Drawing Y");
	SetSyntaxStyle(ss::DRAWING_ENDPOINT_X, font, "Drawing X");
	SetSyntaxStyle(ss::DRAWING_ENDPOINT_Y, font, "Drawing Y");
	StyleSetUnderline(ss::DRAWING_ENDPOINT_X, editor_palette.underline_endpoint);
	StyleSetUnderline(ss::DRAWING_ENDPOINT_Y, editor_palette.underline_endpoint);
	SetSyntaxStyle(ss::OVERRIDE, font, "Brackets");
	SetSyntaxStyle(ss::PUNCTUATION, font, "Slashes");
	SetSyntaxStyle(ss::TAG, font, "Tags");
	SetSyntaxStyle(ss::ERROR, font, "Error");
	SetSyntaxStyle(ss::PARAMETER, font, "Parameters");
	SetSyntaxStyle(ss::LINE_BREAK, font, "Line Break");
	SetSyntaxStyle(ss::KARAOKE_TEMPLATE, font, "Karaoke Template");
	SetSyntaxStyle(ss::KARAOKE_VARIABLE, font, "Karaoke Variable");
	if (code_mode) {
		for (int style = wxSTC_LUA_DEFAULT; style <= wxSTC_LUA_WORD8; ++style) {
			SetSyntaxStyle(style, font, "Normal");
			StyleSetUnderline(style, false);
		}
		if (OPT_GET("Subtitle/Highlight/Syntax")->GetBool()) {
			for (int style : {wxSTC_LUA_COMMENT, wxSTC_LUA_COMMENTLINE, wxSTC_LUA_COMMENTDOC})
				SetSyntaxStyle(style, font, "Comment");
			for (int style : {wxSTC_LUA_STRING, wxSTC_LUA_CHARACTER, wxSTC_LUA_LITERALSTRING})
				SetSyntaxStyle(style, font, "Karaoke Variable");
			SetSyntaxStyle(wxSTC_LUA_WORD, font, "Tags");
			SetSyntaxStyle(wxSTC_LUA_NUMBER, font, "Parameters");
			SetSyntaxStyle(wxSTC_LUA_OPERATOR, font, "Brackets");
			SetSyntaxStyle(wxSTC_LUA_STRINGEOL, font, "Error");
		}
	}

	aegisub::theme::ApplyStcBaseTheme(this, editor_palette);

	// IME pending text indicator
	IndicatorSetStyle(1, wxSTC_INDIC_PLAIN);
	IndicatorSetUnder(1, true);

	// Matching brace indicators. Keep them separate from syntax
	// styles so the active pair does not overwrite the existing ASS colours.
	IndicatorSetStyle(BRACE_HIGHLIGHT_INDICATOR, wxSTC_INDIC_ROUNDBOX);
	IndicatorSetForeground(BRACE_HIGHLIGHT_INDICATOR, to_wx(editor_palette.syntax.at("Brackets").fg));
	IndicatorSetAlpha(BRACE_HIGHLIGHT_INDICATOR, 40);
	IndicatorSetOutlineAlpha(BRACE_HIGHLIGHT_INDICATOR, 180);
	IndicatorSetUnder(BRACE_HIGHLIGHT_INDICATOR, true);
	BraceHighlightIndicator(true, BRACE_HIGHLIGHT_INDICATOR);

	ConfigureCharacterMarkerIndicator(this, ASS_DIAGNOSTIC_INDICATOR, wxSTC_INDIC_SQUIGGLE,
		to_wx(editor_palette.syntax.at("Error").fg), 80, 220);
	ConfigureCharacterMarkerIndicator(this, ASS_WARNING_INDICATOR, wxSTC_INDIC_DOTS,
		to_wx(editor_palette.syntax.at("Error").fg), 80, 220);
	ConfigureCharacterMarkerIndicator(this, ASS_INCOMPLETE_INDICATOR, wxSTC_INDIC_DASH,
		to_wx(editor_palette.syntax.at("Brackets").fg), 80, 220);
	ConfigureCharacterMarkerIndicator(this, ASS_SCOPE_INDICATOR, wxSTC_INDIC_STRAIGHTBOX, to_wx(editor_palette.syntax.at("Brackets").fg), 50, 180);
	ConfigureCharacterMarkerIndicator(this, ASS_RELATED_INDICATOR, wxSTC_INDIC_ROUNDBOX,
									  to_wx(editor_palette.syntax.at("Brackets").fg), 40, 180);
	IndicatorSetStyle(BRACE_BAD_INDICATOR, wxSTC_INDIC_SQUIGGLE);
	IndicatorSetForeground(BRACE_BAD_INDICATOR, to_wx(editor_palette.syntax.at("Error").fg));
	IndicatorSetUnder(BRACE_BAD_INDICATOR, true);
	BraceBadLightIndicator(true, BRACE_BAD_INDICATOR);

	// Character marker indicators (independent of brace indicators).
	auto marker_colour = to_wx(editor_palette.marker);
	auto error_colour = to_wx(editor_palette.marker_error);

	ConfigureCharacterMarkerIndicator(this, CHAR_MARKER_SPACE_INDICATOR, wxSTC_INDIC_DOTBOX, marker_colour, 0, 200);
	ConfigureCharacterMarkerIndicator(this, CHAR_MARKER_SPACE_ALT_INDICATOR, wxSTC_INDIC_DOTBOX, marker_colour, 0, 200);
	// Bottom dash style distinguishes NBSP/other whitespace from U+0020/U+3000 boxes.
	ConfigureCharacterMarkerIndicator(this, CHAR_MARKER_OTHER_SPACE_INDICATOR, wxSTC_INDIC_DASH, marker_colour, 0, 200);
	ConfigureCharacterMarkerIndicator(this, CHAR_MARKER_OTHER_SPACE_ALT_INDICATOR, wxSTC_INDIC_DASH, marker_colour, 0, 200);
	ConfigureCharacterMarkerIndicator(this, CHAR_MARKER_ERROR_INDICATOR, wxSTC_INDIC_STRAIGHTBOX, error_colour, 40, 220);
	ConfigureCharacterMarkerIndicator(this, CHAR_MARKER_ERROR_ALT_INDICATOR, wxSTC_INDIC_STRAIGHTBOX, error_colour, 40, 220);

	// Colour swatch indicator. With INDICFLAG_VALUEFORE the box stroke and
	// fill come from each range's indicator value rather than a static
	// foreground, so every swatch carries its own colour and no static
	// IndicatorSetForeground is needed (Indicator::Draw overwrites it from the
	// range value). The parameter text keeps its syntax colour; the light tint
	// plus stroke is the swatch.
	IndicatorSetStyle(COLOR_SWATCH_BOX_INDICATOR, wxSTC_INDIC_STRAIGHTBOX);
	IndicatorSetFlags(COLOR_SWATCH_BOX_INDICATOR, wxSTC_INDICFLAG_VALUEFORE);
	// Under the text, like every other indicator here: the tint then sits
	// between the selection background and the glyphs instead of washing over
	// them (indicators draw after the selection background either way).
	IndicatorSetUnder(COLOR_SWATCH_BOX_INDICATOR, true);
	IndicatorSetAlpha(COLOR_SWATCH_BOX_INDICATOR, 40);
	IndicatorSetOutlineAlpha(COLOR_SWATCH_BOX_INDICATOR, 220);
	IndicatorSetStyle(COLOR_SWATCH_FRAME_INDICATOR, wxSTC_INDIC_STRAIGHTBOX);
	IndicatorSetUnder(COLOR_SWATCH_FRAME_INDICATOR, true);
	IndicatorSetForeground(COLOR_SWATCH_FRAME_INDICATOR, to_wx(editor_palette.swatch_frame_fallback));
	IndicatorSetAlpha(COLOR_SWATCH_FRAME_INDICATOR, 0);
	IndicatorSetOutlineAlpha(COLOR_SWATCH_FRAME_INDICATOR, 255);
}

aegisub::subtitle_edit_ops::DialogueAnalysis SubsStyledTextEditCtrl::AnalyzeText(std::string text) const {
	if (!std::in_range<int>(text.size())) throw std::length_error("Subtitle exceeds the editor byte range");
	if (code_mode) return {.text = std::move(text)};
	perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.style.parse", static_cast<int>(text.size()));
	return aegisub::subtitle_edit_ops::AnalyzeDialogue(std::move(text), actions.IsTemplateLine());
}

void SubsStyledTextEditCtrl::PrepareStyles(aegisub::subtitle_edit_ops::DialogueAnalysis& line) const {
	if (code_mode) return;
	perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.style.analysis", static_cast<int>(line.text.size()));
	bool const syntax = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
	line.PrepareStyles({
		.syntax = syntax,
		.markers = aegisub::CharacterMarkersEnabled(ReadCharacterMarkerShowConfig(), ReadCharacterMarkerErrorConfig()),
		.swatches = OPT_GET("Subtitle/Highlight/Color Swatches")->GetBool(),
	});
}

size_t SubsStyledTextEditCtrl::MaxLineLength(std::string const& text, int ignore_mask) {
	if (code_mode) return agi::MaxLineLength(text, ignore_mask);
	// A user edit reaches the character counter before STYLENEEDED. Keep its
	// owned bytes as the version key, without writing styles during MODIFIED.
	if (text != analysis.text || analysis.template_line != actions.IsTemplateLine()) {
		analysis = AnalyzeText(text);
		styles_applied = false;
		repeat_tag_name_bounds = {-1, 0};
	}
	return analysis.MaxLineLength(ignore_mask);
}

void SubsStyledTextEditCtrl::RefreshEventMode(std::string const& effect, bool has_extradata) {
	bool const changed = actions.SyncEvent(effect, has_extradata);
	if (code_mode) return;
	if (analysis.template_line != actions.IsTemplateLine())
		StyleCurrentText(true);
	else if (changed && !actions.Models().empty())
		UpdateLanguageHints();
}

void SubsStyledTextEditCtrl::StyleCurrentText(bool force) {
	if (code_mode) return;
	auto const buffer = GetTextRaw();
	std::string_view const text(buffer.data(), buffer.length());
	if (text != analysis.text || analysis.template_line != actions.IsTemplateLine()) {
		if (text != analysis.text) repeat_tag_name_bounds = {-1, 0};
		analysis = AnalyzeText(std::string(text));
		styles_applied = false;
	}
	if (force || !styles_applied) PrepareStyles(analysis);
	else if (GetEndStyled() == GetTextLength()) return;
	ApplyStyles();
}

void SubsStyledTextEditCtrl::UpdateStyle() {
	if (code_mode) Colourise(0, -1);
	else StyleCurrentText(true);
}

void SubsStyledTextEditCtrl::ApplyStyles(bool rebound) {
	styles_applied = true;
	if (code_mode) {
		Colourise(0, -1);
		return;
	}
	auto const text_bytes = static_cast<int>(analysis.text.size());
	auto& styles = analysis.styles;
	if (text_bytes) {
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.style.write", text_bytes, 1);
		StartStyling(0);
		if (styles.bytes.empty()) SetStyling(text_bytes, styles.uniform_style);
		else SetStyleBytes(text_bytes, styles.bytes.data());
	}

	{
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.style.markers", text_bytes);
		UpdateCharacterMarkers();
	}

	{
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.style.swatches", text_bytes);
		UpdateColorSwatches();
	}
	UpdateLanguageHints();
	// Restoring the previous row's character offset is not a request for parameter help.
	cursor_pos = rebound ? GetCurrentPos() : -1;
	// The existing idle handler can show the final hint once a burst of edits
	// finishes. Creating a native popup during every splice blocks input.
	if (!rebound && actions.Models().empty()) {
		UpdateCallTip();
	}
}

void SubsStyledTextEditCtrl::UpdateBraceHighlight() {
	if (code_mode) {
		int const position = GetCurrentPos() - 1;
		int const character = position >= 0 ? GetCharAt(position) : 0;
		if (character > 0 && std::string_view("()[]{}").find(static_cast<char>(character)) != std::string_view::npos) {
			int const match = BraceMatch(position);
			if (match >= 0)
				BraceHighlight(position, match);
			else
				BraceBadLight(position);
		}
		else
			BraceHighlight(wxSTC_INVALID_POSITION, wxSTC_INVALID_POSITION);
		return;
	}
	int const caret = GetCurrentPos();
	int brace = wxSTC_INVALID_POSITION;
	if (caret > 0 && IsHighlightableBrace(GetCharAt(caret - 1)) && !IsEscapedOpenBrace(*this, caret - 1))
		brace = caret - 1;
	else if (caret < GetTextLength() && IsHighlightableBrace(GetCharAt(caret)) && !IsEscapedOpenBrace(*this, caret))
		brace = caret;

	if (brace == wxSTC_INVALID_POSITION) {
		BraceHighlight(wxSTC_INVALID_POSITION, wxSTC_INVALID_POSITION);
		return;
	}

	int const match = GetCharAt(brace) == '{' || GetCharAt(brace) == '}'
		? FindMatchingCurlyBrace(*this, brace)
		: BraceMatch(brace);
	if (match == wxSTC_INVALID_POSITION)
		BraceBadLight(brace);
	else
		BraceHighlight(brace, match);
}

void SubsStyledTextEditCtrl::CancelCompletion() {
	if (!completion_current) return;
	completion_current = {};
	completions.clear();
	if (AutoCompActive()) AutoCompCancel();
	cursor_pos = -1;
}

// An empty argument starts just outside the tag's half-open source span.
static std::optional<aegisub::ass::LanguageParameter> EmptyArgumentBefore(aegisub::ass::Evaluation const& model, size_t caret) {
	if (!caret) return {};
	auto parameter = ParameterAt(model, caret - 1);
	if (!parameter) return {};
	auto const& tag = model.tree->Tags()[parameter->node];
	if (tag.name.End() != caret || tag.argument.length) return {};
	return parameter;
}

static wxString TagDescription(aegisub::ass::TagDefinition const& def) {
	using namespace aegisub::ass;
	if (!def.editor) return to_wx(std::string(def.parameters));
	switch (def.writes) {
		case field::Size: return _("Font size");
		case field::Font: return _("Font");
		case field::Encoding: return _("Encoding");
		case field::Spacing: return _("Letter spacing");
		case field::Scale: return _("Scale");
		case field::ScaleX: return _("Horizontal scale");
		case field::ScaleY: return _("Vertical scale");
		case field::RotateX: return _("Rotation X");
		case field::RotateY: return _("Rotation Y");
		case field::RotateZ: return _("Rotation Z");
		case field::ShearX: return _("Horizontal shear");
		case field::ShearY: return _("Vertical shear");
		case field::Weight: return _("Font weight");
		case field::Italic: return _("Italic");
		case field::Underline: return _("Underline");
		case field::Strike: return _("Strikeout");
		case field::Alignment: return def.name == "a" ? _("Alignment (SSA)") : _("Alignment");
		case field::Wrap: return _("Wrap mode");
		case field::Drawing: return _("Drawing mode");
		case field::Baseline: return _("Drawing baseline");
		case field::Alpha: return _("Transparency");
		case field::Alpha1: return _("Primary transparency");
		case field::Alpha2: return _("Secondary transparency");
		case field::Alpha3: return _("Outline transparency");
		case field::Alpha4: return _("Shadow transparency");
		case field::Karaoke: return def.name == "kt" ? _("Karaoke start (cs)") : _("Karaoke duration (cs)");
		case field::Color1: return _("Primary color");
		case field::Color2: return _("Secondary color");
		case field::Color3: return _("Outline color");
		case field::Color4: return _("Shadow color");
		case field::Border: return _("Outline width");
		case field::BorderX: return _("Horizontal outline width");
		case field::BorderY: return _("Vertical outline width");
		case field::Shadow: return _("Shadow distance");
		case field::ShadowX: return _("Horizontal shadow offset");
		case field::ShadowY: return _("Vertical shadow offset");
		case field::Blur: return _("Gaussian blur");
		case field::Edge: return _("Edge blur");
		case field::Fade: return def.name == "fad" ? _("Fade in and out") : _("Fade with three alpha levels");
		case field::Position: return def.name == "pos" ? _("Set position") : _("Move");
		case field::Origin: return _("Rotation origin");
		case field::Clip: return def.name == "clip" ? _("Clip") : _("Inverse clip");
		case field::Style: return _("Reset style");
		default: return def.shape == Shape::Transform ? _("Transform") : _("Tag");
	}
}

static wxString ParameterDescription(aegisub::ass::TagDefinition const& def, std::string_view value) {
	auto name = def.name;
	if (name == "an") {
		switch (value.front()) {
			case '1': return _("Bottom left");
			case '2': return _("Bottom center");
			case '3': return _("Bottom right");
			case '4': return _("Middle left");
			case '5': return _("Center");
			case '6': return _("Middle right");
			case '7': return _("Top left");
			case '8': return _("Top center");
			case '9': return _("Top right");
		}
	}
	if (name == "q") {
		if (value == "0") return _("Smart wrap, wider top line");
		if (value == "1") return _("Wrap at the right margin");
		if (value == "2") return _("No automatic wrapping");
		if (value == "3") return _("Smart wrap, wider bottom line");
	}
	if (name == "b") return value == "1" ? _("Bold") : _("Normal weight");
	if (name == "i" || name == "u" || name == "s") {
		return TagDescription(def) + wxS(" — ") + (value == "1" ? _("Enabled") : _("Disabled"));
	}
	if (value == "&H00&") return _("Opaque");
	if (value == "&H40&") return _("25% transparent");
	if (value == "&H80&") return _("50% transparent");
	if (value == "&HC0&") return _("75% transparent");
	if (value == "&HFF&") return _("Transparent");
	return _("Parameter");
}

bool SubsStyledTextEditCtrl::CompleteParameter() {
	using namespace aegisub::ass;
	if (!actions.Bound() || composing || GetReadOnly() || GetAnchor() != GetCurrentPos() || GetSelections() != 1
		|| !OPT_GET("App/ASS Language Hints")->GetBool()) return false;
	CancelCompletion();
	StyleCurrentText(false);
	if (actions.Models().empty()) return false;
	auto current = actions.LanguageActionGuard(true);
	if (!current()) return false;
	auto choices = actions.CompletionChoices();
	if (choices.empty()) return false;
	wxString labels;
	auto targets = TargetNames(actions.Models());
	auto parameter = EmptyArgumentBefore(actions.Models().front(), GetCurrentPos());
	for (auto const& choice : choices) {
		wxString description;
		switch (choice.kind) {
			case Completion::Kind::Tag: description = TagDescription(*Lookup(choice.text)); break;
			case Completion::Kind::Snippet: description = _("Snippet"); break;
			case Completion::Kind::Parameter: description = ParameterDescription(*parameter.value().definition, choice.text); break;
			case Completion::Kind::Style: description = _("Style"); break;
		}
		if (!labels.empty()) labels += wxS("\n");
		labels += to_wx(choice.text) + wxS("    ") + description + wxS(" — ") + targets;
	}
	if (!current()) return false;
	CancelHover();
	CallTipCancel();
	completions = std::move(choices);
	completion_current = std::move(current);
	completion_list = completion_list == std::numeric_limits<int>::max() ? 1 : completion_list + 1;
	// Scintilla user lists notify the host without inserting the display string.
	AutoCompSetSeparator('\n');
	AutoCompSetTypeSeparator('\r');
	AutoCompSetOrder(wxSTC_ORDER_CUSTOM);
	AutoCompSetMaxHeight(9); // Show every keypad position without scrolling.
	UserListShow(completion_list, labels);
	if (AutoCompActive()) return true;
	CancelCompletion();
	return false;
}

void SubsStyledTextEditCtrl::AcceptCompletion(int index) {
	if (!completion_current || !AutoCompActive() || index < 0 || static_cast<size_t>(index) >= completions.size()) {
		CancelCompletion();
		return;
	}
	auto current = completion_current;
	auto choice = std::move(completions[index]);
	CancelCompletion();
	if (!current() || GetSelections() != 1 || !actions.Accepts(choice)) return;
	// Every choice extends the exact prefix before the caret. A single insertion
	// avoids publishing a partially deleted line to history and auto-save.
	auto prefix = actions.Models().front().tree->Slice(choice.replace);
	if (!choice.text.starts_with(prefix) || choice.replace.End() != static_cast<size_t>(GetCurrentPos()) || !current()) return;
	if (choice.text == prefix) return;
	applying_completion = true;
	BeginUndoAction();
	auto finish = agi::make_scope_exit([this] {
		EndUndoAction();
		applying_completion = false;
	});
	AddTextRaw(choice.text.c_str() + prefix.size(), static_cast<int>(choice.text.size() - prefix.size()));
	GotoPos(static_cast<int>(choice.caret));
	StyleCurrentText(false);
}

wxString FormatLanguageWrites(aegisub::ass::LanguageHover const& hover) {
	using namespace aegisub::ass;
	wxString tip;
	auto source = [&](size_t node) {
		auto span = hover.tree->Tags().at(node).span;
		return SourceFragment(hover.tree->Source(), span);
	};
	if (hover.position) {
		auto const& point = *hover.position;
		tip += wxString::Format(_("\nPosition (%.12g, %.12g) from %s"), point.x, point.y, source(point.source));
	}
	if (hover.origin) {
		auto const& point = *hover.origin;
		tip += wxString::Format(_("\nOrigin (%.12g, %.12g) from %s"), point.x, point.y, source(point.source));
	}
	if (hover.rectangle) {
		auto const& [x1, y1, x2, y2] = hover.rectangle->coordinates;
		tip += wxString::Format(hover.rectangle->inverse ? _("\nInverse rectangle (%.12g, %.12g, %.12g, %.12g)") : _("\nRectangle (%.12g, %.12g, %.12g, %.12g)"), x1, y1, x2, y2);
	}
	if (hover.vector_clip)
		tip += wxString::Format(hover.vector_clip->inverse ? _("\nInverse vector clip, scale %d") : _("\nVector clip, scale %d"), hover.vector_clip->scale);
	if (hover.definition->name == "r") {
		tip += wxString::Format(_("\nReset from %s"), source(hover.node));
		auto has_reason = [&](std::string_view reason) {
			return std::ranges::any_of(hover.writes, [&](auto const& write) { return write.reason == reason; });
		};
		if (has_reason("missing_reset_fallback")) {
			tip += _("\nStyle not found. Using the event style.");
		}
		else if (has_reason("incomplete_style_table")) {
			tip += _("\nThe style list is incomplete. The reset cannot be resolved.");
		}
		else if (has_reason("unknown_reset")) {
			tip += _("\nThe style name is ambiguous. The reset cannot be resolved.");
		}
		int column = 0;
		for (auto const& write : hover.writes) {
			if (!write.value || (hover.overridden & write.field)) continue;
			if (column++ % 4 == 0) tip += wxS("\n");
			tip += wxString::Format(wxS("  %s = %s"), FieldLabel(write.field, false), FieldValue(write.field, *write.value));
		}
		return tip;
	}
	for (auto const& write : hover.writes) {
		auto label = FieldLabel(write.field);
		if (write.value)
			tip += wxS("\n") + wxString::Format(_("Writes %s = %s"), label, FieldValue(write.field, *write.value));
		else if (write.reason == "encoding_fallback")
			tip += wxS("\n") + _("Negative encoding values depend on the VSFilter build.");
		else if (write.reason == "unsupported_transform")
			tip += wxS("\n") + wxString::Format(_("Interpolation for %s is unsupported."), label);
		else if (write.reason == "missing_style")
			tip += wxS("\n") + wxString::Format(_("%s needs a resolved style."), label);
		else if (write.reason == "missing_time")
			tip += wxS("\n") + wxString::Format(_("%s needs a video time."), label);
		else if (write.state != ValueState::Known)
			tip += wxS("\n") + wxString::Format(_("%s could not be evaluated."), label);
		else continue;
		if (write.style_source) tip += wxString::Format(_(" from %s"), source(*write.style_source));
		else if (write.reason == "style_fallback") tip += _(" from the event style");
		if (write.before.source)
			tip += wxString::Format(_(" (previous source %s)"), source(*write.before.source));
		else if (write.before.reason == "event_style")
			tip += _(" (event style)");
		if (write.before.number) tip += wxString::Format(_(" previous value %s"), FieldValue(write.field, *write.before.number));
		if (hover.overridden & write.field) tip += _(" (overridden before use)");
	}
	return tip;
}

static wxString FormatSignature(aegisub::ass::LanguageParameter const& hover, size_t caret) {
	using namespace aegisub::ass;
	auto const& def = *hover.definition;
	wxString name = wxS("\\") + to_wx(std::string(def.name));
	if (def.scalar == ScalarType::Nonnegative)
		return name + wxS(" ") + TagDescription(def) + wxS(" ") + _("(0 or greater)");
	auto generic = name + wxS(" ") + to_wx(std::string(def.parameters));
	if (!def.editor || (def.shape != Shape::Function && def.shape != Shape::Transform)
		|| (def.name == "pos" && hover.parameter_count > 2) || (def.name == "org" && hover.parameter_count > 2))
		return generic;

	auto const& tag = hover.tree->Tags()[hover.node];
	// A partially typed overload can guide input even while its diagnostic remains active.
	auto signature = hover.parameter_count
		? agi::GetTagCalltip(def.name, tag.name.start, hover.parameter_count, hover.active_parameter)
		: agi::GetSourceCalltip(hover.tree->Source(), tag.name.start, tag.name.length, caret);
	if (!signature.text) return generic;

	// The static calltip strings are a compatibility API. Localize their labels only for hover.
	auto label = [&](std::string_view key) -> wxString {
		if (def.writes == field::Fade && key == "Start Time") return _("Fade-in duration (ms)");
		if (def.writes == field::Fade && key == "End Time") return _("Fade-out duration (ms)");
		if (key == "Start Alpha") return _("Start Alpha");
		if (key == "Middle Alpha") return _("Middle Alpha");
		if (key == "End Alpha") return _("End Alpha");
		if (key == "Start In") return _("Start In");
		if (key == "End In") return _("End In");
		if (key == "Start Out") return _("Start Out");
		if (key == "End Out") return _("End Out");
		if (key == "Acceleration") return _("Acceleration");
		return wxGetTranslation(to_wx(std::string(key)));
	};
	auto labels = signature.ParameterLabels();
	if (labels.empty()) return generic;
	wxString result = name + wxS("(");
	wxString active;
	for (auto key : labels) {
		if (key.data() != labels.front().data()) result += wxS(",");
		auto parameter = label(key);
		if (key.data() == signature.text + signature.highlight_start) active = parameter;
		result += parameter;
	}
	result += wxS(")");
	if (!active.empty()) result += wxS(" [") + active + wxS("]");
	return result;
}

wxString FormatTextHover(std::vector<aegisub::ass::Evaluation> const& models, aegisub::ass::EventModels const& events, size_t pos) {
	using namespace aegisub::ass;
	if (events.empty() || events.size() != models.size()) return {};
	std::vector<Run const *> runs;
	for (auto const& model : models) {
		auto it = std::ranges::find_if(model.runs, [pos](auto const& run) { return run.text.start <= pos && pos < run.text.End(); });
		runs.push_back(it != model.runs.end() && it->cursor.drawing.number == 0 ? &*it : nullptr);
	}
	if (std::ranges::all_of(runs, [](auto run) { return !run; })) return {};
	struct Reading {
		std::optional<double> number;
		std::string family;
		ValueState state;
		std::string_view reason;
		bool timed;
		std::vector<TextSpan> sources;
		bool operator==(Reading const&) const = default;
	};
	bool separate_styles = std::ranges::any_of(events, [&](auto const& event) { return event.event_style != events.front().event_style; });
	wxString tip;
	for (auto const& event : events) {
		if (!tip.empty()) tip += wxS("\n");
		if (separate_styles) tip += TargetName(event.context.target) + wxS("  ");
		tip += wxString::Format(event.event_style < 0 ? _("Cannot resolve style %s. Check for a missing or ambiguous definition.") : _("Event style  %s"), to_wx(event.style));
		if (!separate_styles) break;
	}
	if (models.front().relative_ms) tip += wxString::Format(_("  Event time %d ms"), *models.front().relative_ms);
	std::vector<wxString> priority, changed;
	for (Fields key = 1; key <= field::Style; key <<= 1) {
		std::vector<Reading> readings;
		bool differs = false, unknown = false;
		for (size_t i = 0; i < models.size(); ++i) {
			auto const& model = models[i];
			auto const& baseline = events[i].context.event;
			auto fact = runs[i] ? model.Sample(pos, key) : std::nullopt;
			if (!fact) {
				readings.push_back({.state = ValueState::Unsupported, .reason = "no_text"});
				continue;
			}
			auto const& value = fact->value;
			bool timed = (runs[i]->timed & key) != 0 || ((key & field::Alpha) && model.fade && std::ranges::find(fact->inputs, *model.fade) != fact->inputs.end());
			Reading reading{.number = value.number, .family = value.family.get(), .state = value.state, .reason = value.reason, .timed = timed};
			if (value.source) reading.sources.push_back(model.tree->Tags().at(*value.source).span);
			for (auto node : fact->inputs)
				if (!value.source || node != *value.source) reading.sources.push_back(model.tree->Tags().at(node).span);
			differs |= key == field::Font ? reading.family != baseline.family : reading.number != baseline.Number(key);
			// Missing event styles are explained once above. Keep explicit failed writes.
			unknown |= value.state != ValueState::Known && (events[i].event_style >= 0 || value.reason != "missing_style" || !reading.sources.empty());
			readings.push_back(std::move(reading));
		}
		bool split = std::ranges::any_of(readings, [&](auto const& r) { return r != readings.front(); });
		if (!split && !unknown && !differs) continue;
		wxString text = wxS("\n") + FieldLabel(key, false);
		for (size_t i = 0; i < readings.size(); ++i) {
			auto const& r = readings[i];
			text += wxS("  ") + (split ? TargetName(models[i].target) : TargetNames(models)) + wxS("  ");
			if (r.reason == "missing_time" || r.reason == "missing_video_time") text += _("Needs video time");
			else if (r.reason == "missing_style") text += _("Style unavailable");
			else if (r.state == ValueState::MissingContext) text += _("More context needed");
			else if (r.state == ValueState::Ambiguous) text += _("Ambiguous value");
			else if (r.state == ValueState::Unsupported) text += _("Unsupported value");
			else if (r.state == ValueState::Invalid) text += _("Invalid value");
			else text += r.number ? FieldValue(key, *r.number) : to_wx(r.family);
			for (auto span : r.sources) text += wxS("  ") + SourceFragment(models[i].tree->Source(), span);
			if (r.reason == "event_style" || (r.reason == "style_fallback" && r.sources.size() == 1)) text += _(" from the event style");
			if (r.state == ValueState::Known && !r.timed) text += _("  Static");
			if (!split) break;
		}
		(split || unknown ? priority : changed).push_back(std::move(text));
	}
	if (priority.empty() && changed.empty() && !separate_styles && events.front().event_style >= 0) {
		return {};
	}
	size_t total = 0;
	for (auto *fields : {&priority, &changed})
		for (auto const& text : *fields)
			if (++total <= 8) tip += text;
	if (total > 8) tip += wxString::Format(_("\n%zu more fields"), total - 8);
	return tip;
}

static wxString FormatHints(std::vector<aegisub::ass::Evaluation> const& models, size_t pos, std::vector<aegisub::ass::TextSpan> *scope,
	std::vector<aegisub::ass::Diagnostic> const& diagnostics, bool signature = false, bool dwell = false) {
	using namespace aegisub::ass;
	struct Group {
		wxString names;
		std::vector<Diagnostic const *> matches;
		std::optional<LanguageHover> info;
		wxString prototype;
	};
	std::vector<Group> groups;
	for (auto const& model : models) {
		std::vector<Diagnostic const *> matches;
		for (auto const& d : diagnostics) {
			if (std::ranges::find(d.targets, model.target) == d.targets.end()) continue;
			auto marker = d.Marker();
			if (pos == d.issue.span.start || (pos >= marker.start && pos < marker.End()))
				matches.push_back(&d);
		}
		// An opening delimiter and its insertion point share the same explanation.
		if (std::ranges::any_of(matches, [](auto d) { return !d->issue.span.length && d->Marker().length; }))
			std::erase_if(matches, [](auto d) { return d->issue.span.length != 0; });
		auto info = scope && model.target != Target::Unspecified
			? HoverAt(model, pos, dwell ? HoverPosition::SourceByte : HoverPosition::Caret) : std::nullopt;
		wxString prototype;
		auto describe = [&](LanguageParameter const& parameter) {
			prototype = FormatSignature(parameter, pos);
			if (!parameter.unit.empty()) prototype += wxS("  ") + to_wx(std::string(parameter.unit));
			auto const& tag = parameter.tree->Tags()[parameter.node];
			if (!tag.argument.length && parameter.definition->empty == EmptyMeaning::Reset)
				prototype += wxS(" — ") + _("leave empty to reset");
			auto span = tag.span;
			prototype += wxS("  ") + SourceFragment(parameter.tree->Source(), span);
			if (parameter.consumed != span)
				prototype += wxString::Format(_("\nRead as  %s"), SourceFragment(parameter.tree->Source(), parameter.consumed));
		};
		if (info) describe(*info);
		else if (signature && model.target != Target::Unspecified) {
			auto parameter = EmptyArgumentBefore(model, pos);
			if (!parameter) parameter = ParameterAt(model, pos);
			if (parameter) describe(*parameter);
		}
		if (prototype.empty() && matches.empty()) continue;
		auto group = std::ranges::find_if(groups, [&](Group const& item) {
			return item.prototype == prototype && item.matches == matches && item.info.has_value() == info.has_value()
				&& (!info || item.info->SameResult(*info));
		});
		if (group == groups.end()) groups.push_back({.names = TargetName(model.target), .matches = std::move(matches), .info = std::move(info), .prototype = std::move(prototype)});
		else group->names += wxS(" / ") + TargetName(model.target);
	}
	wxString tip;
	for (auto const& [names, matches, info, prototype] : groups) {
		wxString diagnostic;
		for (auto d : matches) {
			if (!diagnostic.empty()) diagnostic += wxS("\n");
			diagnostic += Explain(d->issue);
		}
		if (!tip.empty()) tip += wxS("\n");
		tip += names + wxS("  ") + diagnostic;
		if (!prototype.empty() && !diagnostic.empty()) tip += wxS("\n");
		tip += prototype;
		if (!info) continue;
		if (info->impact.relative_ms) tip += wxString::Format(_("  Event time %d ms"), *info->impact.relative_ms);
		else if (!info->impact.time_dependent) tip += _("  Static");
		if (info->impact.state == ValueState::MissingContext)
			tip += wxS("\n") + _("Some affected values need more context or a video time.");
		else if (info->impact.state != ValueState::Known)
			tip += wxS("\n") + _("Some affected values could not be evaluated.");
		tip += FormatLanguageWrites(*info);
		std::optional<TextSpan> previous;
		int fields = 0;
		for (auto const& range : info->impact.ranges) {
			if (previous != range.text) {
				previous = range.text;
				fields = 0;
				scope->push_back(range.text);
				tip += wxString::Format(_("\nAffected text  %s"), SourceFragment(info->tree->Source(), range.text));
			}
			if (++fields % 10 == 0) tip += wxS("\n");
			tip += wxS(" ") + FieldLabel(range.field, false);
		}
	}
	return tip;
}

wxString FormatLanguageHints(std::vector<aegisub::ass::Evaluation> const& models, size_t pos, std::vector<aegisub::ass::TextSpan> *scope) {
	return FormatHints(models, pos, scope, CollectDiagnostics(models));
}

bool SubsStyledTextEditCtrl::HoverLanguage(int pos) {
	using namespace aegisub::ass;
	if (composing || actions.Models().empty()) return false;
	auto tree = actions.Models().front().tree;
	auto buffer = GetTextRaw();
	if (std::string_view(buffer.data(), buffer.length()) != tree->Source()) return false;
	EventModels events;
	auto live = actions.HoverModels(events);
	auto const& models = live.empty() ? actions.Models() : live;
	std::vector<TextSpan> scope;
	auto tip = FormatHints(models, pos, &scope, actions.Diagnostics(), false, true);
	if (tip.empty()) tip = FormatTextHover(models, events, pos);
	if (tip.empty()) return false;
	SetIndicatorCurrent(ASS_SCOPE_INDICATOR);
	for (auto span : scope) IndicatorFillRange(static_cast<int>(span.start), static_cast<int>(span.length));
	CallTipShow(pos, tip);
	return true;
}

void SubsStyledTextEditCtrl::RefreshLanguageTime() {
	// A playback tick changes the hover sample, but static menu actions remain valid.
	if (hover_tip == HoverTip::Language) {
		CancelHover();
	}
}

void SubsStyledTextEditCtrl::SyncCommit(int type, std::function<bool()> const& synchronize) {
	// Changing the lexer, event metadata and text can each request a restyle.
	// Publish once, after the host has installed all three inputs.
	constexpr int inputs = AssFile::COMMIT_SCRIPTINFO | AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_META
		| AssFile::COMMIT_DIAG_TIME | AssFile::COMMIT_EXTRADATA | AssFile::COMMIT_DIAG_ADDREM;
	if ((type & inputs) && OPT_GET("App/ASS Language Hints")->GetBool()) hints_pending = true;
	if (syncing_commit) {
		synchronize();
		return;
	}
	{
		syncing_commit = true;
		auto reset = agi::make_scope_exit([this] { syncing_commit = false; });
		if (!synchronize()) return;
	}
	if (hints_pending) UpdateLanguageHints();
}

void SubsStyledTextEditCtrl::UpdateLanguageHints() {
	using namespace aegisub::ass;
	if (syncing_commit) {
		hints_pending = true;
		return;
	}
	hints_pending = false;
	auto notify = agi::make_scope_exit([this] { actions.NotifyDiagnostics(); });
	CancelHover();
	if ((!actions.Models().empty() || analysis.template_line) && CallTipActive()) {
		CallTipCancel();
	}
	if (!actions.Models().empty()) {
		CancelCompletion();
		for (int indicator : {ASS_DIAGNOSTIC_INDICATOR, ASS_WARNING_INDICATOR, ASS_INCOMPLETE_INDICATOR, ASS_RELATED_INDICATOR}) {
			SetIndicatorCurrent(indicator);
			IndicatorClearRange(0, GetTextLength());
		}
	}
	bool const enabled = !code_mode && !analysis.template_line && OPT_GET("App/ASS Language Hints")->GetBool();
	actions.Analyze(analysis.text, enabled);
	if (!enabled) return;
	cursor_pos = -1;
	auto mark = [this](TextSpan span, int indicator) {
		SetIndicatorCurrent(indicator);
		IndicatorFillRange(static_cast<int>(span.start), static_cast<int>(span.length));
	};
	std::map<std::pair<size_t, size_t>, int> markers;
	for (auto const& d : actions.Diagnostics()) {
		auto severity = d.issue.Severity();
		if (severity == "info") continue;
		if (auto marker = d.Marker(); marker.length) {
			int indicator = severity == "error" ? ASS_DIAGNOSTIC_INDICATOR : severity == "warning" ? ASS_WARNING_INDICATOR : ASS_INCOMPLETE_INDICATOR;
			auto [it, inserted] = markers.try_emplace(std::pair{marker.start, marker.length}, indicator);
			if (!inserted) it->second = std::min(it->second, indicator);
		}
		if (d.issue.span.length && d.issue.related) mark(*d.issue.related, ASS_RELATED_INDICATOR);
	}
	for (auto const& [span, indicator] : markers) mark({.start = span.first, .length = span.second}, indicator);
	for (auto const& model : actions.Models()) {
		if (std::ranges::any_of(model.issues, [](Issue const& issue) { return issue.code == "occupied_position"; })) {
			for (auto const& run : model.runs) mark(run.text, ASS_RELATED_INDICATOR);
		}
	}
}

void SubsStyledTextEditCtrl::UpdateCallTip() {
	if (code_mode || composing || analysis.template_line)
		return;
	if (context_menu_active || hover_tip != HoverTip::None || AutoCompActive()) {
		return;
	}

	bool const tips = OPT_GET("App/Call Tips")->GetBool();
	if (!tips && actions.Models().empty()) {
		if (CallTipActive()) CallTipCancel();
		return;
	}
	int pos = GetCurrentPos();
	if (pos == cursor_pos) return;
	cursor_pos = pos;

	if (!actions.Models().empty() && pos >= 0) {
		auto const caret = static_cast<size_t>(pos);
		auto message = FormatHints(actions.Models(), caret, nullptr, actions.Diagnostics(), tips);
		if (!message.empty()) {
			CallTipShow(pos, message);
			calltip_text.clear();
			return;
		}
	}
	if (!tips) {
		CallTipCancel();
		return;
	}
	agi::Calltip new_calltip = agi::GetCalltip(analysis.tokens, analysis.text, pos);

	if (!new_calltip.text) {
		CallTipCancel();
		return;
	}

	if (!CallTipActive() || calltip_position != new_calltip.tag_position || calltip_text != new_calltip.text)
		CallTipShow(new_calltip.tag_position, wxString::FromUTF8Unchecked(new_calltip.text));

	calltip_position = new_calltip.tag_position;
	calltip_text = new_calltip.text;

	CallTipSetHighlight(new_calltip.highlight_start, new_calltip.highlight_end);
}

void SubsStyledTextEditCtrl::SetTextTo(std::string const& text, std::string const& effect, bool has_extradata) {
	bool const rebound = actions.SyncBuffer();
	if (rebound && CallTipActive()) {
		CallTipCancel();
	}
	wxCharBuffer const buffer = GetTextRaw();
	std::string const current_text(buffer.data(), buffer.length());
	bool const template_line = actions.IsTemplateLine();
	if (text == current_text && text == analysis.text && styles_applied && (code_mode || template_line == analysis.template_line) && GetEndStyled() == GetTextLength()) {
		RefreshEventMode(effect, has_extradata);
		if (rebound) {
			UpdateLanguageHints();
			cursor_pos = GetCurrentPos();
		}
		return;
	}
	actions.SyncEvent(effect, has_extradata);

	repeat_tag_name_bounds = {-1, 0};
	auto prepared = AnalyzeText(text);
	PrepareStyles(prepared);
	auto const text_bytes = static_cast<int>(text.size());

	size_t old_pos = 0;
	aegisub::subtitle_edit_ops::TextChangeRange text_change;
	{
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.caret_capture", text_bytes);
		auto insertion_point = GetInsertionPoint();
		// A deferred style request can leave the cached analysis behind the control.
		old_pos = agi::CharacterCount(current_text.begin(), current_text.begin() + insertion_point, 0);
		text_change = aegisub::subtitle_edit_ops::FindMinimalTextChange(current_text, text);
	}

#ifndef __WXMSW__
	// On MSW Scintilla invalidates the changed range and paints it after this
	// synchronous update. Leave any caller-owned redraw lock untouched.
	wxWindowUpdateLocker freeze(this);
#endif
	{
		bool const enabled = GetEvtHandlerEnabled();
		SetEvtHandlerEnabled(false);
		auto restore_handlers = agi::make_scope_exit([&] { SetEvtHandlerEnabled(enabled); });
		if (text_change.changed) {
			auto const removed_bytes = text_change.old_end - text_change.old_begin;
			auto const inserted_bytes = text_change.new_end - text_change.new_begin;
			perf_trace::VideoUiDurationScope trace(
				"grid_select.editbox.stc.replace_text_range",
				static_cast<int>(std::min(removed_bytes, static_cast<size_t>(std::numeric_limits<int>::max()))),
				static_cast<int>(std::min(inserted_bytes, static_cast<size_t>(std::numeric_limits<int>::max()))));

			int const mod_event_mask = GetModEventMask();
			bool const collecting_undo = GetUndoCollection();
			SetModEventMask(0);
			if (collecting_undo) SetUndoCollection(false);
			auto restore_mask = agi::make_scope_exit([&] {
				if (collecting_undo) SetUndoCollection(true);
				SetModEventMask(mod_event_mask);
			});

			SetTargetRange(
				static_cast<int>(text_change.old_begin),
				static_cast<int>(text_change.old_end));
			auto const replacement = std::string_view(text).substr(
				text_change.new_begin,
				inserted_bytes);
			ReplaceTargetRaw(replacement.data(), static_cast<int>(replacement.size()));
		}
		analysis = std::move(prepared);

		{
			perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.selection_restore", text_bytes);
			auto const pos = agi::IndexOfCharacter(text, old_pos);
			if (context != nullptr) {
				context->GetCore().textSelectionController->SetSelection(pos, pos);
			}
			else {
				SetSelection(pos, pos);
			}
		}
	}
	{
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.style", text_bytes);
		ApplyStyles(rebound);
	}
	{
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.stc.brace", text_bytes);
		UpdateBraceHighlight();
	}

#ifdef __WXMSW__
	TracePaintRequest(false);
#endif
}

bool SubsStyledTextEditCtrl::InsertCodeText(std::string const& text) {
	wxCharBuffer const buffer = GetTextRaw();
	std::string const original(buffer.data(), buffer.length());
	std::string candidate = original.substr(0, GetSelectionStart()) + text + original.substr(GetSelectionEnd());
	int caret = GetSelectionStart() + static_cast<int>(text.size());
	if (candidate.find_first_of("\r\n") != std::string::npos) {
		auto serialized = Automation4::SerializeLuaSource(candidate);
		if (!serialized.Succeeded()) {
			wxMessageBox(to_wx(serialized.diagnostic->message) + _("\n\nOpen the Lua Workspace (Shift+Enter) to edit multiline code."), _("Cannot paste Lua code"), wxOK | wxICON_ERROR, this);
			return false;
		}
		candidate = std::move(serialized.source);
		caret = static_cast<int>(candidate.size());
	}
	if (candidate != original) {
		BeginUndoAction();
		SetTargetRange(0, GetTextLength());
		ReplaceTargetRaw(candidate.data(), static_cast<int>(candidate.size()));
		EndUndoAction();
	}
	SetSelection(caret, caret);
	UpdateStyle();
	return true;
}

void SubsStyledTextEditCtrl::Paste() {
	wxTextDataObject text;
	auto *clipboard = wxClipboard::Get();
	wxLogNull disable_logging;
	bool read = false;
	for (int attempt = 0; attempt < 5 && !read; ++attempt) {
		if (clipboard->Open()) {
			read = clipboard->GetData(text);
			clipboard->Close();
		}
		if (!read && attempt < 4)
			wxMilliSleep(20);
	}
	if (!read) {
		if (code_mode)
			wxMessageBox(_("Could not read text from the clipboard. The code line was not changed."), _("Cannot paste Lua code"), wxOK | wxICON_ERROR, this);
		return;
	}
	PasteText(from_wx(text.GetText()));
}

void SubsStyledTextEditCtrl::PasteText(std::string data) {
	if (code_mode) {
		InsertCodeText(data);
		return;
	}

	agi::util::strings::replace_all_inplace(data, "\r\n", "\\N");
	agi::util::strings::replace_all_inplace(data, "\n", "\\N");
	agi::util::strings::replace_all_inplace(data, "\r", "\\N");

	wxCharBuffer old = GetTextRaw();
	data.insert(0, old.data(), GetSelectionStart());
	int sel_start = data.size();
	data.append(old.data() + GetSelectionEnd());

	SetTextRaw(data.c_str());

	SetSelectionStart(sel_start);
	SetSelectionEnd(sel_start);

	UpdateStyle();
}

void SubsStyledTextEditCtrl::OnContextMenu(wxContextMenuEvent&) {
	CancelCompletion();
	CancelHover();
	CallTipCancel();
	context_menu_active = true;
	auto finish = agi::make_scope_exit([this] {
		context_menu_active = false;
		cursor_pos = -1;
	});
	repeat_tag_name_bounds = {-1, 0};
	wxMenu menu;

	// Standard actions
	menu.Append(EDIT_MENU_CUT,_("Cu&t"))->Enable(GetSelectionStart()-GetSelectionEnd() != 0);
	menu.Append(EDIT_MENU_COPY,_("&Copy"))->Enable(GetSelectionStart()-GetSelectionEnd() != 0);
	menu.Append(EDIT_MENU_PASTE,_("&Paste"))->Enable(CanPaste());
	menu.AppendSeparator();
	menu.Append(EDIT_MENU_SELECT_ALL,_("Select &All"));

	// Split
	if (context && !code_mode) {
		menu.AppendSeparator();
		menu.Append(EDIT_MENU_SPLIT_PRESERVE, _("Split at cursor (preserve times)"));
		menu.Append(EDIT_MENU_SPLIT_ESTIMATE, _("Split at cursor (estimate times)"));
		cmd::Command *split_video = cmd::get("edit/line/split/video");
		menu.Append(EDIT_MENU_SPLIT_VIDEO, split_video->StrMenu(context))->Enable(split_video->Validate(context));
		if (!actions.Models().empty() && GetSelectionStart() == GetSelectionEnd() && actions.LanguageActionGuard(true)()) {
			auto item = menu.Append(wxID_ANY, _("Complete ASS tag or parameter (Ctrl+Space)"));
			auto current = actions.LanguageActionGuard(true);
			menu.Bind(wxEVT_MENU, [this, current](wxCommandEvent&) {
				if (current()) CompleteParameter();
			}, item->GetId());
		}
		actions.AppendLanguageActions(menu);
	}
	else if (context && code_mode) actions.AddNavigationActions(menu);

	PopupMenu(&menu);
}

void SubsStyledTextEditCtrl::OnDoubleClick(wxStyledTextEvent &evt) {
	if (code_mode) {
		evt.Skip();
		return;
	}
	StyleCurrentText(false);
	int pos = evt.GetPosition();
	auto const previous_tag_name_bounds = repeat_tag_name_bounds;
	repeat_tag_name_bounds = {-1, 0};
	if (pos == -1 && !analysis.tokens.empty()) {
		auto tok = analysis.Words().back();
		SetSelection(analysis.text.size() - tok.length, analysis.text.size());
	}
	else {
		// ASS text escapes are one editing unit even though Scintilla's word
		// selection treats the backslash as punctuation.
		auto escape_bounds = aegisub::subtitle_edit_ops::GetBoundsOfEscapeAtPosition(analysis.tokens, pos);
		if (escape_bounds.second != 0) {
			SetSelection(escape_bounds.first, escape_bounds.first + escape_bounds.second);
			return;
		}
		// Position tags use two-stage selection: name first, then the whole tag
		// when the same name is double-clicked again.
		auto const tag_plan = aegisub::subtitle_edit_ops::PlanTagDoubleClick(
			analysis.text, analysis.tokens, pos, previous_tag_name_bounds);
		if (tag_plan.selection.second != 0) {
			SetSelection(tag_plan.selection.first, tag_plan.selection.first + tag_plan.selection.second);
			repeat_tag_name_bounds = tag_plan.repeat_tag_name_bounds;
			return;
		}
		// Otherwise fall back to a plain WORD token.
		auto bounds = GetBoundsOfWordAtPosition(pos);
		if (bounds.second != 0)
			SetSelection(bounds.first, bounds.first + bounds.second);
		else
			evt.Skip();
	}
}

std::pair<int, int> SubsStyledTextEditCtrl::GetBoundsOfWordAtPosition(int pos) {
	if (code_mode) return {0, 0};
	StyleCurrentText(false);
	int len = 0;
	for (auto const& tok : analysis.Words()) {
		if (len + (int)tok.length > pos) {
			if (tok.type == agi::ass::DialogueTokenType::WORD)
				return {len, tok.length};
			return {0, 0};
		}
		len += tok.length;
	}

	return {0, 0};
}

aegisub::CharacterMarkerShowConfig SubsStyledTextEditCtrl::ReadCharacterMarkerShowConfig() const {
	aegisub::CharacterMarkerShowConfig cfg;
	cfg.space = OPT_GET("Subtitle/Edit Box/Character Markers/Show/Space")->GetBool();
	cfg.ideographic_space = OPT_GET("Subtitle/Edit Box/Character Markers/Show/Ideographic Space")->GetBool();
	cfg.unicode_whitespace = OPT_GET("Subtitle/Edit Box/Character Markers/Show/Unicode Whitespace")->GetBool();
	cfg.line_endings = OPT_GET("Subtitle/Edit Box/Character Markers/Show/Line Endings")->GetBool();
	cfg.control_characters = OPT_GET("Subtitle/Edit Box/Character Markers/Show/Control Characters")->GetBool();
	cfg.invisible_characters = OPT_GET("Subtitle/Edit Box/Character Markers/Show/Invisible Characters")->GetBool();
	return cfg;
}

aegisub::CharacterMarkerErrorConfig SubsStyledTextEditCtrl::ReadCharacterMarkerErrorConfig() const {
	aegisub::CharacterMarkerErrorConfig cfg;
	cfg.enabled = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Enabled")->GetBool();
	cfg.space = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Space")->GetBool();
	cfg.ideographic_space = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Ideographic Space")->GetBool();
	cfg.no_break_space = OPT_GET("Subtitle/Edit Box/Character Markers/Error/No-Break Space")->GetBool();
	cfg.other_unicode_whitespace = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Other Unicode Whitespace")->GetBool();
	cfg.line_endings = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Line Endings")->GetBool();
	cfg.tab = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Tab")->GetBool();
	cfg.other_control_characters = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Other Control Characters")->GetBool();
	cfg.bidi_controls = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Bidi Controls")->GetBool();
	cfg.join_controls = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Join Controls")->GetBool();
	cfg.other_invisible_characters = OPT_GET("Subtitle/Edit Box/Character Markers/Error/Other Invisible Characters")->GetBool();
	cfg.join_control_context_policy = static_cast<aegisub::JoinControlContextPolicy>(
		OPT_GET("Subtitle/Edit Box/Character Markers/Error/Join Control Context Policy")->GetInt());
	cfg.variation_selector_context_policy = static_cast<aegisub::VariationSelectorContextPolicy>(
		OPT_GET("Subtitle/Edit Box/Character Markers/Error/Variation Selector Context Policy")->GetInt());
	return cfg;
}

void SubsStyledTextEditCtrl::SubscribeCharacterMarkerOptions() {
	auto queue = [this](agi::OptionValue const&) { QueueCharacterMarkerRefresh(); };

	OPT_SUB("Subtitle/Edit Box/Character Markers/Show/Space", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Show/Ideographic Space", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Show/Unicode Whitespace", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Show/Line Endings", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Show/Control Characters", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Show/Invisible Characters", queue);

	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Enabled", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Space", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Ideographic Space", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/No-Break Space", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Other Unicode Whitespace", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Line Endings", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Tab", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Other Control Characters", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Bidi Controls", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Join Controls", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Other Invisible Characters", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Join Control Context Policy", queue);
	OPT_SUB("Subtitle/Edit Box/Character Markers/Error/Variation Selector Context Policy", queue);

}

void SubsStyledTextEditCtrl::QueueCharacterMarkerRefresh() {
	if (character_marker_refresh_queued)
		return;
	character_marker_refresh_queued = true;
	CallAfter([this] {
		character_marker_refresh_queued = false;
		// Re-apply indicator colours/styles and representations, then rescan.
		SetStyles();
		ApplyCharacterMarkerSettings();
		StyleCurrentText(true);
	});
}

void SubsStyledTextEditCtrl::ApplyCharacterMarkerSettings() {
	// Representations depend on the current line's context. Clear owned mappings
	// here; UpdateCharacterMarkers() rebuilds them from scanned spans only.
	for (auto const& encoded : installed_character_representations)
		ClearRepresentation(wxString::FromUTF8(encoded));
	installed_character_representations.clear();
}

void SubsStyledTextEditCtrl::ClearCharacterMarkerIndicators() {
	int const length = GetTextLength();
	if (length <= 0)
		return;

	for (int indicator : {
		CHAR_MARKER_SPACE_INDICATOR,
		CHAR_MARKER_SPACE_ALT_INDICATOR,
		CHAR_MARKER_OTHER_SPACE_INDICATOR,
		CHAR_MARKER_OTHER_SPACE_ALT_INDICATOR,
		CHAR_MARKER_ERROR_INDICATOR,
		CHAR_MARKER_ERROR_ALT_INDICATOR,
	}) {
		SetIndicatorCurrent(indicator);
		IndicatorClearRange(0, length);
	}
}

void SubsStyledTextEditCtrl::UpdateCharacterMarkers() {
	if (code_mode)
		return;
	auto const show = ReadCharacterMarkerShowConfig();
	auto const error = ReadCharacterMarkerErrorConfig();
	if (!aegisub::CharacterMarkersEnabled(show, error)) {
		if (marker_indicators_active || !installed_character_representations.empty()) {
			for (auto const& encoded : installed_character_representations)
				ClearRepresentation(wxString::FromUTF8(encoded));
			installed_character_representations.clear();
			ClearCharacterMarkerIndicators();
		}
		marker_indicators_active = false;
		return;
	}

	auto const render_plan = aegisub::BuildCharacterMarkerRenderPlan(analysis.markers, show, error);
	marker_indicators_active = !render_plan.indicators.empty();

	// Rebuild representations exactly from current-line spans with real context.
	// Error-only zero-width characters get a compact blob so the error indicator
	// and dwell hit target have non-zero width.
	std::set<std::string> needed;
	for (auto const& representation : render_plan.representations) {
		auto encoded = Utf8EncodeCodepoint(representation.codepoint);
		needed.insert(encoded);
		if (installed_character_representations.count(encoded))
			continue;
		SetRepresentation(wxString::FromUTF8(encoded), to_wx(representation.label));
	}

	for (auto const& encoded : installed_character_representations) {
		if (!needed.count(encoded))
			ClearRepresentation(wxString::FromUTF8(encoded));
	}
	installed_character_representations = std::move(needed);

	ClearCharacterMarkerIndicators();

	for (auto const& span : render_plan.indicators) {
		int indicator;
		switch (span.style) {
		case aegisub::CharacterMarkerIndicatorStyle::Error:
			indicator = CHAR_MARKER_ERROR_INDICATOR;
			break;
		case aegisub::CharacterMarkerIndicatorStyle::ErrorAlt:
			indicator = CHAR_MARKER_ERROR_ALT_INDICATOR;
			break;
		case aegisub::CharacterMarkerIndicatorStyle::OtherWhitespace:
			indicator = CHAR_MARKER_OTHER_SPACE_INDICATOR;
			break;
		case aegisub::CharacterMarkerIndicatorStyle::OtherWhitespaceAlt:
			indicator = CHAR_MARKER_OTHER_SPACE_ALT_INDICATOR;
			break;
		case aegisub::CharacterMarkerIndicatorStyle::SpaceAlt:
			indicator = CHAR_MARKER_SPACE_ALT_INDICATOR;
			break;
		case aegisub::CharacterMarkerIndicatorStyle::Space:
		default:
			indicator = CHAR_MARKER_SPACE_INDICATOR;
			break;
		}

		SetIndicatorCurrent(indicator);
		IndicatorFillRange(static_cast<int>(span.byte_start), static_cast<int>(span.byte_length));
	}
}

wxString SubsStyledTextEditCtrl::BuildCharacterMarkerTooltip(aegisub::CharacterMarkerSpan const& span) const {
	auto const title = KindTitle(span.kind, span.codepoint);
	auto const icu_name = aegisub::CharacterMarkerIcuName(span.codepoint);
	auto const cat_code = aegisub::CharacterMarkerGeneralCategoryCode(span.codepoint);
	auto const cat_desc = CategoryDescription(cat_code);

	wxString codepoint_line;
	if (!icu_name.empty())
		codepoint_line = wxString::Format(wxS("U+%04X %s"), static_cast<unsigned>(span.codepoint), to_wx(icu_name));
	else
		codepoint_line = wxString::Format(wxS("U+%04X"), static_cast<unsigned>(span.codepoint));

	auto const error = ReadCharacterMarkerErrorConfig();
	bool const is_error = aegisub::IsCharacterMarkerError(span, error);
	wxString status = is_error
		? _("Status: marked as error by current settings")
		: _("Status: shown as character marker");

	return wxString::Format(wxS("%s\n%s\n%s: %s\n%s"),
		title,
		codepoint_line,
		_("Category"),
		cat_desc,
		status);
}

void SubsStyledTextEditCtrl::OnHoverMotion(wxMouseEvent& event) {
	event.Skip();
	if (event.Dragging() || code_mode || composing || context_menu_active || AutoCompActive()
		|| (actions.Models().empty() && !marker_indicators_active)) {
		CancelHover();
		return;
	}

	// Scintilla's dwell position is the nearest caret. Track the character instead
	// so both halves of a glyph share one delay, even with small mouse movements.
	int const pos = CharPositionFromPointClose(event.GetX(), event.GetY());
	if (pos == hover_pos) {
		return;
	}
	CancelHover();
	hover_pos = pos;
	if (pos != wxSTC_INVALID_POSITION) {
		hover_timer.StartOnce(HOVER_DELAY_MS);
	}
}

void SubsStyledTextEditCtrl::OnHoverTimer(wxTimerEvent&) {
	if (hover_tip != HoverTip::None) {
		CancelHover();
		return;
	}
	if (hover_pos == wxSTC_INVALID_POSITION || AutoCompActive() || HasCapture()) {
		return;
	}

	bool const replacing_caret_tip = CallTipActive();
	if (auto const* span = aegisub::FindCharacterMarkerAtByte(analysis.markers, static_cast<size_t>(hover_pos))) {
		if (!aegisub::CharacterMarkerNeedsVisual(*span, ReadCharacterMarkerShowConfig(), ReadCharacterMarkerErrorConfig())) {
			return;
		}
		CallTipShow(static_cast<int>(span->byte_start), BuildCharacterMarkerTooltip(*span));
		hover_tip = HoverTip::Marker;
	}
	else {
		if (!HoverLanguage(hover_pos)) {
			return;
		}
		hover_tip = HoverTip::Language;
	}
	// Restore only a visible caret hint on idle. A dismissed one stays dismissed.
	if (replacing_caret_tip) {
		cursor_pos = -1;
	}
	hover_timer.StartOnce(HOVER_DURATION_MS);
}

void SubsStyledTextEditCtrl::CancelHover() {
	if (hover_pos == wxSTC_INVALID_POSITION) {
		return;
	}
	hover_timer.Stop();
	hover_pos = wxSTC_INVALID_POSITION;
	if (hover_tip == HoverTip::None) {
		return;
	}
	CallTipCancel();
	if (hover_tip == HoverTip::Language) {
		SetIndicatorCurrent(ASS_SCOPE_INDICATOR);
		IndicatorClearRange(0, GetTextLength());
	}
	hover_tip = HoverTip::None;
}

void SubsStyledTextEditCtrl::ClearColorSwatchIndicators() {
	int const length = GetTextLength();
	if (length <= 0)
		return;

	SetIndicatorCurrent(COLOR_SWATCH_BOX_INDICATOR);
	IndicatorClearRange(0, length);
	SetIndicatorCurrent(COLOR_SWATCH_FRAME_INDICATOR);
	IndicatorClearRange(0, length);
}

void SubsStyledTextEditCtrl::UpdateColorSwatches() {
	ClearColorSwatchIndicators();
	for (auto const& span : analysis.colors) {
		// Alpha swatches wait for an alpha write path; \t-nested tags have no
		// set_tag target either, and a swatch that cannot be clicked would
		// misrepresent the tag as editable here.
		if (span.is_alpha || span.nested)
			continue;

		// The swatch covers only the hex digits, so the &H prefix and trailing
		// & keep their syntax colour and stay free for caret placement.
		auto const value_bounds = aegisub::subtitle_edit_ops::GetColorValueBounds(analysis.text, span);
		if (value_bounds.second <= 0)
			continue;

		SetIndicatorCurrent(COLOR_SWATCH_BOX_INDICATOR);
		SetIndicatorValue(wxSTC_INDICVALUEBIT | ScintillaColourOf(span.rgb()));
		IndicatorFillRange(value_bounds.first, value_bounds.second);
		if (aegisub::theme::ResolveColourSwatchFrame(span.rgb(), editor_palette.bg, aegisub::theme::Themes().Current()) != span.rgb()) {
			SetIndicatorCurrent(COLOR_SWATCH_FRAME_INDICATOR);
			IndicatorFillRange(value_bounds.first, value_bounds.second);
		}
	}
}

void SubsStyledTextEditCtrl::OnIndicatorRelease(wxStyledTextEvent& event) {
	event.Skip();

	int const pos = event.GetPosition();
	// The notification arrives for every indicator at the released position
	// (IME, brace, character markers); only the swatch box acts.
	// Requiring the release point to still be on the swatch also discards
	// presses that dragged a selection off the value.
	if (pos < 0 || !(IndicatorAllOnFor(pos) & (1 << COLOR_SWATCH_BOX_INDICATOR)))
		return;
	if (!OPT_GET("Subtitle/Highlight/Color Swatches Click to Edit")->GetBool())
		return;
	if (!context)
		return;
	if (GetSelectionStart() != GetSelectionEnd())
		return;

	aegisub::subtitle_edit_ops::ColorSpan const *clicked = nullptr;
	for (auto const& span : analysis.colors) {
		if (span.is_alpha || span.nested)
			continue;
		auto const value_bounds = aegisub::subtitle_edit_ops::GetColorValueBounds(analysis.text, span);
		if (pos >= value_bounds.first && pos < value_bounds.first + value_bounds.second) {
			clicked = &span;
			break;
		}
	}
	// Mirror UpdateColorSwatches' paint filter: unclicked spans can't fire.
	if (!clicked)
		return;

	char const *command = nullptr;
	switch (clicked->slot) {
		case 1: command = "edit/color/primary"; break;
		case 2: command = "edit/color/secondary"; break;
		case 3: command = "edit/color/outline"; break;
		case 4: command = "edit/color/shadow"; break;
		default: return;
	}

	int const arg_start = clicked->byte_start;
	int const arg_length = clicked->byte_length;
	int const arg_slot = clicked->slot;
	// The command reads the override block at the selection start and restores
	// this range on cancel. Run it after Scintilla finishes handling the click.
	CallAfter([this, command, arg_start, arg_length, arg_slot] {
		if (!context)
			return;
		auto& selection = *context->GetCore().textSelectionController;
		selection.SetSelection(arg_start, arg_start + arg_length);
		cmd::call(command, context);

		// A preview can collapse the selection and trim whitespace before the
		// value. Match the rebuilt span by slot and overlap with the old start.
		for (auto const& span : analysis.colors) {
			if (span.is_alpha || span.nested || span.slot != arg_slot)
				continue;
			if (arg_start < span.byte_start || arg_start > span.byte_start + span.byte_length)
				continue;
			selection.SetSelection(span.byte_start, span.byte_start + span.byte_length);
			return;
		}
	});
}
