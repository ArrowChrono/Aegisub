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

#include "ass_language_actions.h"
#include "subtitle_character_markers.h"
#include "subtitle_edit_ops.h"

#include <libaegisub/signal.h>
#include "theme/theme_palette.h"
#include <cstdint>
#include <memory>
#include <optional>
#include <functional>
#include <set>
#include <string>
#include <vector>
#include <wx/stc/stc.h>
#include <wx/timer.h>

namespace aegisub::ass {
struct Evaluation;
struct Diagnostic;
struct LineVersion;
class EditBatch;
struct LanguageHover;
struct Completion;
struct TextSpan;
class Workspace;
}

namespace agi {
	struct Context;
	namespace ass { struct DialogueToken; }
}

class AssFile;
class SelectionController;
class wxDialog;
class wxSizer;
wxString FormatLanguageHints(std::vector<aegisub::ass::Evaluation> const& models, size_t pos, std::vector<aegisub::ass::TextSpan> *scope);

/// @class SubsStyledTextEditCtrl
/// @brief A Scintilla control with syntax highlighting
class SubsStyledTextEditCtrl final : public wxStyledTextCtrl {
#if wxUSE_DRAG_AND_DROP
	class DropTarget;
#endif

#ifdef __WXMSW__
	struct PendingPaintTiming {
		std::uint64_t update_id = 0;
		std::uint64_t updates = 0;
		bool from_change = false;
		std::int64_t first_requested_ns = 0;
		std::int64_t requested_ns = 0;
	};

	PendingPaintTiming pending_paint_timing;
	void TracePaintRequest(bool from_change);

	WXLRESULT MSWWindowProc(WXUINT message, WXWPARAM wParam, WXLPARAM lParam) override;
#endif

	/// Project context, for splitting lines
	agi::Context *context;
	bool code_mode = false;
	bool InsertCodeText(std::string const& text);

	/// Text of the currently shown calltip, to avoid flickering from
	/// pointlessly reshowing the current tip
	std::string calltip_text;

	/// Position of the currently show calltip
	size_t calltip_position = 0;

	/// Last caret position handled by the idle calltip check, including dismissed hints
	int cursor_pos = -1;

	aegisub::subtitle_edit_ops::DialogueAnalysis analysis;
	bool styles_applied = false;
	bool composing = false;
	void UpdateLanguageHints();
	bool TryBefore(wxEvent& event) override;
	std::vector<aegisub::ass::Completion> completions;
	std::function<bool()> completion_current;
	int completion_list = 0;
	bool applying_completion = false;
	bool context_menu_active = false;
	void CancelCompletion();
	void AcceptCompletion(int index);
	bool CompleteParameter();
	bool HoverLanguage(int pos);
	/// Tag name armed for whole-tag selection on the next double-click.
	std::pair<int, int> repeat_tag_name_bounds{-1, 0};

	/// Last configured face reported missing by SetStyles; dedupes the LOG_D
	/// across the many option subscriptions that trigger a restyle.
	wxString last_missing_font_logged;

	std::string drag_source_text;
	int drag_source_start = 0;
	int drag_source_end = 0;
	int drag_preview_drop = 0;
	bool drag_preview_active = false;
	bool drag_preview_copy = false;
	bool drag_preview_changed = false;

	void OnContextMenu(wxContextMenuEvent &);
	void OnDoubleClick(wxStyledTextEvent&);
	void OnLoseFocus(wxFocusEvent &event);
	void OnChar(wxKeyEvent &event);
	void OnKeyDown(wxKeyEvent &event);

	/// Nudge the ASS block under the caret one step through the line.
	/// Returns false when the caret has nothing movable under it.
	bool MoveBlockUnderCaret(aegisub::subtitle_edit_ops::BlockMoveDirection direction);

	void OnStartDrag(wxStyledTextEvent &event);
	void OnDragOver(wxStyledTextEvent &event);
	void OnDoDrop(wxStyledTextEvent &event);

	void CancelTextDragPreview();
	int MapTextDragPreviewPosition(int position) const;
	void SetTextDragPreview(std::string const& text, int selection_start, int selection_end);

	void SetSyntaxStyle(int id, wxFont const& font, std::string const& name);
	aegisub::theme::EditorPalette editor_palette;

	void UpdateCallTip();
	void UpdateBraceHighlight();
	void SetStyles();
	/// Apply experimental MSW STC rendering technology (DirectWrite opt-in).
	/// Does not re-apply styles; call SetStyles() after technology changes.
	void ApplyScintillaTuning();
#ifdef __WXMSW__
	/// DirectWrite family for StyleSetFaceName (must not go through wxFont::SetFaceName).
	wxString directwrite_face;
	/// Non-zero when DirectWrite styles should use this weight after StyleSetBold.
	int directwrite_style_weight = 0;
	/// True when the resolved DirectWrite face is a software-italic face
	/// (StyleSetFont would flatten it to upright once the face is remapped).
	bool directwrite_style_italic = false;
	/// Cache key for the last successful GDI→DWrite face resolve.
	wxString directwrite_resolve_request_face;
	/// Long-lived system DWrite bridge for edit-box face resolve (lazy).
	std::unique_ptr<class DWriteBridge> dwrite_face_bridge;
#endif

	aegisub::subtitle_edit_ops::DialogueAnalysis AnalyzeText(std::string text) const;
	void PrepareStyles(aegisub::subtitle_edit_ops::DialogueAnalysis& line) const;
	void ApplyStyles(bool rebound = false);
	void UpdateStyle();
	void StyleCurrentText(bool force);

	void UpdateColorSwatches();
	void ClearColorSwatchIndicators();
	void OnIndicatorRelease(wxStyledTextEvent& event);

	bool marker_indicators_active = false;
	/// Encoded characters currently installed via SetRepresentation for this feature
	std::set<std::string> installed_character_representations;
	enum class HoverTip { None, Marker, Language };
	HoverTip hover_tip = HoverTip::None;
	int hover_pos = wxSTC_INVALID_POSITION;
	wxTimer hover_timer{this};
	/// Coalesce multiple option callbacks into one CallAfter refresh
	bool character_marker_refresh_queued = false;
	bool syncing_commit = false;
	bool hints_pending = false;
	// Disconnect options first, then document callbacks, before their view state dies.
	AssLanguageActions actions;
	std::vector<agi::signal::Connection> language_options;

	aegisub::CharacterMarkerShowConfig ReadCharacterMarkerShowConfig() const;
	aegisub::CharacterMarkerErrorConfig ReadCharacterMarkerErrorConfig() const;
	void SubscribeCharacterMarkerOptions();
	void QueueCharacterMarkerRefresh();
	void ApplyCharacterMarkerSettings();
	void UpdateCharacterMarkers();
	void ClearCharacterMarkerIndicators();
	void OnHoverMotion(wxMouseEvent& event);
	void OnHoverTimer(wxTimerEvent& event);
	void CancelHover();
	wxString BuildCharacterMarkerTooltip(aegisub::CharacterMarkerSpan const& span) const;

public:
	SubsStyledTextEditCtrl(wxWindow* parent, wxSize size, long style, agi::Context *context);
	~SubsStyledTextEditCtrl();

	AssLanguageActions& Language() { return actions; }
	bool IsComposing() const { return composing; }
	bool ApplyingCompletion() const { return applying_completion; }
	void RefreshLanguageTime();
	// Return false from synchronize while visual tools defer the text update.
	void SyncCommit(int type, std::function<bool()> const& synchronize);
	void SetTextTo(std::string const& text, std::string const& effect = {}, bool has_extradata = false);
#ifdef __WXMSW__
	void TraceCommittedChange() { TracePaintRequest(true); }
#endif
	size_t MaxLineLength(std::string const& text, int ignore_mask);
	void RefreshEventMode(std::string const& effect, bool has_extradata = false);
	void SetCodeMode(bool enabled);
	void Paste() override;
	/// Apply a UTF-8 clipboard payload to the live selection.
	void PasteText(std::string data);

	std::pair<int, int> GetBoundsOfWordAtPosition(int pos);

	DECLARE_EVENT_TABLE()
};
