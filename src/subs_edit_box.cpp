// Copyright (c) 2005, Rodrigo Braz Monteiro
// Copyright (c) 2010, Thomas Goyne <plorkyeran@aegisub.org>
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

/// @file subs_edit_box.cpp
/// @brief Main subtitle editing area, including toolbars around the text control
/// @ingroup main_ui

#include "subs_edit_box.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "automation/karaoke_line_classifier.h"
#include "base_grid.h"
#include "command/command.h"
#include "compat.h"
#include "theme/wx_theme_helpers.h"
#include "dialog_style_editor.h"
#include "dialogs.h"
#include "flyweight_hash.h"
#include "font_family_catalog_ui.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "include/aegisub/hotkey.h"
#include "initial_line_state.h"
#include "options.h"
#include "perf_trace.h"
#include "scoped_no_composited.h"
#include "project.h"
#include "placeholder_ctrl.h"
#include "selection_controller.h"
#include "status_sink.h"
#include "subtitle_edit_box_focus.h"
#include "subtitle_edit_box_input.h"
#include "subs_edit_ctrl.h"
#include "subs_controller.h"
#ifdef WITH_WXSTC
#include "subs_edit_ctrl_stc.h"
#include "ass_video_inspector.h"
#endif
#include "text_selection_controller.h"
#include "time_display_mode.h"
#include "timeedit_ctrl.h"
#include "tooltip_manager.h"
#include "utils.h"
#include "video_display.h"

#include <libaegisub/character_count.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <unordered_set>
#include <vector>

#include <wx/bmpbuttn.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/radiobut.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/wrapsizer.h>

#ifdef __WXMSW__
#include <windows.h>
#endif

namespace {
	constexpr int VISUAL_TOOL_TEXT_SYNC_INTERVAL_MS = 16;

#ifdef __WXMSW__
	std::int64_t ComboPaintTimingNowNs() noexcept {
		return std::chrono::duration_cast<std::chrono::nanoseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	double ComboPaintTimingDurationMs(std::int64_t started_ns, std::int64_t finished_ns) noexcept {
		return static_cast<double>(finished_ns - started_ns) / 1'000'000.0;
	}

	class TracedSubsEditStyleComboBox final : public wxOwnerDrawnComboBox {
		struct PendingPaintTiming {
			bool pending = false;
			std::uint64_t update_id = 0;
			int previous_selection = wxNOT_FOUND;
			int selection = wxNOT_FOUND;
			std::int64_t requested_ns = 0;
		};

		PendingPaintTiming pending_paint_timing;
		std::uint64_t next_paint_timing_id = 0;

		WXLRESULT MSWWindowProc(WXUINT message, WXWPARAM wParam, WXLPARAM lParam) override {
			if (message != WM_PAINT)
				return wxOwnerDrawnComboBox::MSWWindowProc(message, wParam, lParam);

			auto const timing = pending_paint_timing;
			pending_paint_timing.pending = false;
			auto const paint_started_ns = timing.pending ? ComboPaintTimingNowNs() : 0;
			auto const result = wxOwnerDrawnComboBox::MSWWindowProc(message, wParam, lParam);
			if (!timing.pending)
				return result;

			auto const paint_finished_ns = ComboPaintTimingNowNs();
			LOG_I("subtitle/editbox/style_paint_timing")
				<< "update_id=" << timing.update_id
				<< " phase=first_paint_complete"
				<< " previous_selection=" << timing.previous_selection
				<< " selection=" << timing.selection
				<< " paint_queue_wait_ms=" << ComboPaintTimingDurationMs(timing.requested_ns, paint_started_ns)
				<< " paint_ms=" << ComboPaintTimingDurationMs(paint_started_ns, paint_finished_ns);
			return result;
		}

	public:
		using wxOwnerDrawnComboBox::wxOwnerDrawnComboBox;

		void Select(int selection) override {
			auto const previous_selection = GetSelection();
			wxOwnerDrawnComboBox::Select(selection);
			if (perf_trace::IsCategoryEnabled(perf_trace::Category::Log)) {
				pending_paint_timing = {
					true,
					++next_paint_timing_id,
					previous_selection,
					selection,
					ComboPaintTimingNowNs(),
				};
			}
			else {
				pending_paint_timing.pending = false;
			}
		}
	};
#endif

template<typename ComboBox>
wxString new_value(ComboBox *ctrl, wxCommandEvent &evt) {
#ifdef __WXGTK__
	return ctrl->GetValue();
#else
	return evt.GetString();
#endif
}

void time_edit_char_hook(wxKeyEvent &event) {
	// Force a modified event on Enter
	if (event.GetKeyCode() == WXK_RETURN) {
		TimeEdit *edit = static_cast<TimeEdit*>(event.GetEventObject());
		edit->SetValue(edit->GetValue());
	}
	else
		event.Skip();
}

// Passing a pointer-to-member directly to a function sometimes does not work
// in VC++ 2015 Update 2, with it instead passing a null pointer
const auto AssDialogue_Actor = &AssDialogue::Actor;
const auto AssDialogue_Effect = &AssDialogue::Effect;

/// OS double-click interval; colour buttons defer single clicks by this much
/// so the second press can reroute to the pick-from-video command. MSW wraps
/// GetDoubleClickTime and GTK reads the user's gtk-double-click-time. Known
/// limitation: wxSYS_DCLICK_MSEC on Cocoa is a hardcoded 500 ms that ignores
/// the user's Double-Click Speed setting (wxWidgets' own comment there says
/// to rely on the system click count), so users with a slower system double
/// click see the dialog open before their second press arrives; reading the
/// com.apple.mouse.doubleClickInterval default behind NSEvent.doubleClick-
/// Interval would fix it once it can be verified on macOS. The constant only
/// backstops ports without the metric. The deferral runs from the click's
/// release while the OS window runs from its press, so the press hold time
/// absorbs any boundary jitter between the two clocks.
int ColorDoubleClickIntervalMs() {
	int const ms = wxSystemSettings::GetMetric(wxSYS_DCLICK_MSEC);
	return ms > 0 ? ms : 400;
}

wxSizer *MakeControlRow() {
#ifdef __WXGTK3__
	// A fixed row can leave trailing controls at zero width beside the video.
	// wxGTK skips those allocations and GTK reuses its initial 1x1 size.
	return new wxWrapSizer(wxHORIZONTAL, wxREMOVE_LEADING_SPACES);
#else
	return new wxBoxSizer(wxHORIZONTAL);
#endif
}
}

SubsEditBox::SubsEditBox(wxWindow *parent, agi::Context *context)
	: c(context), command_session(context->GetCore().ass.get()), undo_timer(GetEventHandler()), visual_tool_text_sync_timer(GetEventHandler()), color_click_timer(GetEventHandler())
#ifdef WITH_WXSTC
	  ,
	  use_stc(OPT_GET("Subtitle/Use STC")->GetBool())
#endif
{
	using std::bind;

	{
#ifdef _WIN32
		ScopedWxNoComposited no_composited;
#endif
		Create(parent, -1, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL | wxRAISED_BORDER | wxCLIP_CHILDREN, wxS("SubsEditBox"));
	}
#ifndef _WIN32
	SetDoubleBuffered(true);
#endif

	// Top controls
	top_sizer = MakeControlRow();

	comment_box = new wxCheckBox(this,-1,_("&Comment"));
	comment_box->SetToolTip(_("Comment this line out. Commented lines don't show up on screen."));
#ifdef __WXGTK__
	// Only supported in wxgtk
	comment_box->SetCanFocus(false);
#endif
	top_sizer->Add(comment_box, wxSizerFlags().Expand().Border(wxRIGHT, 5));

	style_box = MakeStyleComboBox(wxS("Default"), &SubsEditBox::OnStyleChange, _("Style for this line"));

	style_edit_button = new wxButton(this, -1, _("Edit"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	style_edit_button->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) {
		if (!row_borrows_ready) return;
		if (active_style) {
			auto font_model = BuildFontFamilyCatalogUiModel();
			DialogStyleEditor(this, active_style, c, nullptr, std::string(), font_model).ShowModal();
		}
	});
	top_sizer->Add(style_edit_button, wxSizerFlags().Expand().Border(wxRIGHT));
	style_issue = new wxButton(this, -1, _("Inspect style..."), wxDefaultPosition, FromDIP(wxSize(160, -1)));
	style_issue->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ShowStyleManagerDialog(c); });
	style_issue->Hide();
	top_sizer->Add(style_issue, wxSizerFlags().Expand().Border(wxRIGHT));

	actor_box = new Placeholder<wxComboBox>(this, _("Actor"), wxDefaultSize, wxCB_DROPDOWN | wxTE_PROCESS_ENTER, _("Actor name for this speech. This is only for reference, and is mainly useless."));
	Bind(wxEVT_TEXT, &SubsEditBox::OnActorChange, this, actor_box->GetId());
	Bind(wxEVT_COMBOBOX, &SubsEditBox::OnActorChange, this, actor_box->GetId());
	top_sizer->Add(actor_box, wxSizerFlags(2).Expand().Border(wxRIGHT));

	effect_box = new Placeholder<wxComboBox>(this, _("Effect"), wxDefaultSize, wxCB_DROPDOWN | wxTE_PROCESS_ENTER, _("Effect for this line. This can be used to store extra information for karaoke scripts, or for the effects supported by the renderer."));
	Bind(wxEVT_TEXT, &SubsEditBox::OnEffectChange, this, effect_box->GetId());
	Bind(wxEVT_COMBOBOX, &SubsEditBox::OnEffectChange, this, effect_box->GetId());
	top_sizer->Add(effect_box, wxSizerFlags(3).Expand());

	char_count = new wxTextCtrl(this, -1, wxS("0"), wxDefaultPosition, wxDefaultSize, wxTE_READONLY | wxTE_CENTER);
	theme_connection = aegisub::theme::Themes().Subscribe(aegisub::theme::Domain::Ui, [this] { ApplyCountColours(); });
	char_count->SetInitialSize(char_count->GetSizeFromText(wxS("000")));
	char_count->SetToolTip(_("Number of characters in the longest line of this subtitle."));
	top_sizer->Add(char_count, wxSizerFlags().Expand());

	// Middle controls
	middle_left_sizer = MakeControlRow();

	layer = new wxSpinCtrl(this,-1,wxEmptyString,wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS | wxTE_PROCESS_ENTER,0,0x7FFFFFFF,0);
#ifdef __WXGTK3__
	// GTK3 has a bug that we cannot shrink the size of a widget, so do nothing here. See:
	//  http://gtk.10911.n7.nabble.com/gtk-widget-set-size-request-stopped-working-with-GTK3-td26274.html
	//  https://trac.wxwidgets.org/ticket/18568
#else
	layer->SetInitialSize(layer->GetSizeFromText(wxS("00")));
#endif
	layer->SetToolTip(_("Layer number"));
	// Same as the margin spin controls: keep Ctrl+C/X/V inside the field.
	layer->Bind(wxEVT_CHAR_HOOK, [](wxKeyEvent& event) {
		TextControlClipboardCharHook(event, true);
	});
	middle_left_sizer->Add(layer, wxSizerFlags().Expand());
	middle_left_sizer->AddSpacer(5);

	start_time = MakeTimeCtrl(_("Start time"), TIME_START);
	end_time   = MakeTimeCtrl(_("End time"), TIME_END);
	middle_left_sizer->AddSpacer(5);
	duration   = MakeTimeCtrl(_("Line duration"), TIME_DURATION);
	middle_left_sizer->AddSpacer(5);

	margin[0] = MakeMarginCtrl(_("Left Margin (0 = default from style)"), 0, _("left margin change"));
	margin[1] = MakeMarginCtrl(_("Right Margin (0 = default from style)"), 1, _("right margin change"));
	margin[2] = MakeMarginCtrl(_("Vertical Margin (0 = default from style)"), 2, _("vertical margin change"));
	middle_left_sizer->AddSpacer(5);

	// Middle-bottom controls
	middle_right_sizer = MakeControlRow();
	MakeButton("edit/style/bold");
	MakeButton("edit/style/italic");
	MakeButton("edit/style/underline");
	MakeButton("edit/style/strikeout");
	MakeButton("edit/font");
	middle_right_sizer->AddSpacer(5);
	MakeColorButton("edit/color/primary", "edit/color/primary/pick/video");
	MakeColorButton("edit/color/secondary", "edit/color/secondary/pick/video");
	MakeColorButton("edit/color/outline", "edit/color/outline/pick/video");
	MakeColorButton("edit/color/shadow", "edit/color/shadow/pick/video");
	middle_right_sizer->AddSpacer(5);
	MakeButton("grid/line/next/create");
	middle_right_sizer->AddSpacer(10);

	by_ass = MakeRadio(_("A&SS"), true, _("Display ASS storage timestamps (h:mm:ss.cs)"));
	by_exact = MakeRadio(_("E&xact"), false, _("Display exact timestamps (h:mm:ss.mmm)"));
	by_frame = MakeRadio(_("F&rame"), false, _("Time by frame number"));
	by_frame->Enable(false);

	split_box = new wxCheckBox(this,-1,_("Show Original"));
	split_box->SetToolTip(_("Show the contents of the subtitle line when it was first selected above the edit box. This is sometimes useful when editing subtitles or translating subtitles into another language."));
	split_box->Bind(wxEVT_CHECKBOX, &SubsEditBox::OnSplit, this);
	middle_right_sizer->Add(split_box, wxSizerFlags().Expand());

	// Main sizer
	wxSizer *main_sizer = new wxBoxSizer(wxVERTICAL);
	main_sizer->Add(top_sizer, wxSizerFlags().Expand().Border(wxALL, 3));
	main_sizer->Add(middle_left_sizer, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 3));
	main_sizer->Add(middle_right_sizer, wxSizerFlags().Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 3));

	// Text editor
#ifdef WITH_WXSTC
	if (use_stc) {
		edit_ctrl_stc = new SubsStyledTextEditCtrl(this, wxDefaultSize, wxBORDER_SUNKEN, c);
		BindAssVideoInspector(edit_ctrl_stc->Language(), *c);
		edit_ctrl_stc->Language().SetStyleOpener([this](int index) {
			auto& styles = c->GetCore().ass->Styles;
			if (!row_borrows_ready || index < 0 || static_cast<size_t>(index) >= styles.size()) return;
			auto font_model = BuildFontFamilyCatalogUiModel();
			DialogStyleEditor(this, &*std::next(styles.begin(), index), c, nullptr, std::string(), font_model).ShowModal();
		});
		edit_ctrl_stc->Bind(wxEVT_CHAR_HOOK, &SubsEditBox::OnKeyDown, this);
		edit_ctrl_stc->Bind(wxEVT_AUX1_DOWN, &SubsEditBox::OnMouse, this);
		edit_ctrl_stc->Bind(wxEVT_AUX2_DOWN, &SubsEditBox::OnMouse, this);
	}
	else {
#endif
		edit_ctrl_tc = new SubsTextEditCtrl(this, wxDefaultSize, wxBORDER_SUNKEN, c);
		edit_ctrl_tc->Bind(wxEVT_CHAR_HOOK, &SubsEditBox::OnKeyDown, this);
		edit_ctrl_tc->Bind(wxEVT_AUX1_DOWN, &SubsEditBox::OnMouse, this);
		edit_ctrl_tc->Bind(wxEVT_AUX2_DOWN, &SubsEditBox::OnMouse, this);
#ifdef WITH_WXSTC
	}
#endif

	secondary_editor = new SubsTextEditCtrl(this, wxDefaultSize, wxBORDER_SUNKEN | wxTE_MULTILINE | wxTE_READONLY, nullptr);
	secondary_editor->Bind(wxEVT_AUX1_DOWN, &SubsEditBox::OnMouse, this);
	secondary_editor->Bind(wxEVT_AUX2_DOWN, &SubsEditBox::OnMouse, this);
#ifdef WITH_WXSTC
	if (use_stc) {
		// Here we use the height of secondary_editor as the initial size of edit_ctrl_stc,
		// which is more reasonable than the default given by wxWidgets.
		// See: https://trac.wxwidgets.org/ticket/18471#ticket
		//      https://github.com/wangqr/Aegisub/issues/4
		edit_ctrl_stc->SetInitialSize(secondary_editor->GetSize());
	}
#endif

	main_sizer->Add(secondary_editor, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 3));
#ifdef WITH_WXSTC
	if (use_stc) {
		main_sizer->Add(edit_ctrl_stc, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 3));
	}
	else {
#endif
		main_sizer->Add(edit_ctrl_tc, wxSizerFlags(1).Expand().Border(wxLEFT | wxRIGHT | wxBOTTOM, 3));
#ifdef WITH_WXSTC
	}
#endif
	main_sizer->Hide(secondary_editor);

	bottom_sizer = MakeControlRow();
	bottom_sizer->Add(MakeBottomButton("edit/revert"), wxSizerFlags().Border(wxRIGHT));
	bottom_sizer->Add(MakeBottomButton("edit/clear"), wxSizerFlags().Border(wxRIGHT));
	bottom_sizer->Add(MakeBottomButton("edit/clear/text"), wxSizerFlags().Border(wxRIGHT));
	bottom_sizer->Add(MakeBottomButton("edit/insert_original"));
	main_sizer->Add(bottom_sizer);
	main_sizer->Hide(bottom_sizer);

#ifdef __WXGTK3__
	SetSizer(main_sizer);
#else
	SetSizerAndFit(main_sizer);
#endif

#ifdef WITH_WXSTC
	if (use_stc) {
		edit_ctrl_stc->Bind(wxEVT_STC_MODIFIED, &SubsEditBox::OnChangeStc, this);
		edit_ctrl_stc->SetModEventMask(wxSTC_MOD_INSERTTEXT | wxSTC_MOD_DELETETEXT | wxSTC_STARTACTION);
	}
	else {
#endif
		edit_ctrl_tc->Bind(wxEVT_TEXT, &SubsEditBox::OnChangeTc, this);
#ifdef WITH_WXSTC
	}
#endif

	Bind(wxEVT_TEXT, &SubsEditBox::OnLayerEnter, this, layer->GetId());
	Bind(wxEVT_SPINCTRL, &SubsEditBox::OnLayerEnter, this, layer->GetId());
	Bind(wxEVT_CHECKBOX, &SubsEditBox::OnCommentChange, this, comment_box->GetId());

	Bind(wxEVT_CHAR_HOOK, &SubsEditBox::OnKeyDown, this);
	Bind(wxEVT_SIZE, &SubsEditBox::OnSize, this);
	Bind(wxEVT_TIMER,
		[this](wxTimerEvent&) { command_session.ResetCommitId(); },
		undo_timer.GetId());
	Bind(wxEVT_TIMER, [this](wxTimerEvent&) { ConfirmPendingColorClick(); }, color_click_timer.GetId());
	Bind(wxEVT_TIMER,
		&SubsEditBox::OnVisualToolTextSyncTimer,
		this,
		visual_tool_text_sync_timer.GetId());

	wxSizeEvent evt;
	OnSize(evt);

	auto core = context->GetCore();

	file_changed_slot = core.ass->AddCommitListener(&SubsEditBox::OnCommit, this);
	connections = agi::signal::make_vector({
		core.project->AddTimecodesListener(&SubsEditBox::UpdateFrameTiming, this),
		core.selectionController->AddActiveLineListener(&SubsEditBox::OnActiveLineChanged, this),
		core.selectionController->AddSelectionListener(&SubsEditBox::OnSelectedSetChanged, this),
		core.initialLineState->AddChangeListener(&SubsEditBox::OnLineInitialTextChanged, this),
		core.subsController->AddFileOpenListener([this](agi::fs::path const&, bool) { UpdateTimeDisplayModeFromFile(true); }),
		core.subsController->AddFileSaveListener([this] { UpdateTimeDisplayModeFromFile(false); }),
		OPT_SUB("Subtitle/Edit Box/Margin Spin Step", [this](agi::OptionValue const& option) {
			// Keep integer range fixed; only the arrow/key step size changes.
			int const step = static_cast<int>(std::clamp<int64_t>(
				option.GetInt(), 1, AssStyle::MaxMargin));
			for (auto *ctrl : margin)
				ctrl->SetIncrement(step);
		}),
	 });

#ifdef WITH_WXSTC
	if (use_stc) {
		core.textSelectionController->SetControl(edit_ctrl_stc);
		edit_ctrl_stc->SetFocus();
	}
	else {
#endif
		core.textSelectionController->SetControl(edit_ctrl_tc);
		edit_ctrl_tc->SetFocus();
#ifdef WITH_WXSTC
	}
#endif

	bool show_original = OPT_GET("Subtitle/Show Original")->GetBool();
	if (show_original) {
		split_box->SetValue(true);
		DoOnSplit(true);
	}

	UpdateFrameTiming(core.project->Timecodes());
	UpdateTimeDisplayModeFromFile(true);
}

#ifdef WITH_WXSTC
AssLanguageActions *SubsEditBox::LanguageActions() const {
	return use_stc ? &edit_ctrl_stc->Language() : nullptr;
}
#endif

SubsEditBox::~SubsEditBox() {
	CancelVisualToolTextSync();
	c->GetCore().textSelectionController->SetControl((wxTextCtrl*)nullptr);
}

void SubsEditBox::RetireSubtitleRowBorrows(bool keep_active_line) noexcept {
	active_style = nullptr;
	initial_times.clear();
	if (keep_active_line) {
		return;
	}
	row_borrows_ready = false;
	document_lists_dirty = true;
	line = nullptr;
	command_session.ResetCommitId();
	last_time_commit_type = -1;
	undo_timer.Stop();
	visual_tool_text_sync_timer.Stop();
	visual_tool_text_sync_pending = false;
	color_click_timer.Stop();
	color_click_sequencer = {};
	pending_color_open_command = nullptr;
}

bool SubsEditBox::CanFocusEditControl() const {
	if (!row_borrows_ready) return false;
#ifdef WITH_WXSTC
	if (use_stc)
		return aegisub::subtitle_edit_box_focus::CanFocusEditControl(
			line != nullptr,
			edit_ctrl_stc && edit_ctrl_stc->IsEnabled(),
			edit_ctrl_stc && edit_ctrl_stc->AcceptsFocusFromKeyboard());
#endif
	return aegisub::subtitle_edit_box_focus::CanFocusEditControl(
		line != nullptr,
		edit_ctrl_tc && edit_ctrl_tc->IsEnabled(),
		edit_ctrl_tc && edit_ctrl_tc->AcceptsFocusFromKeyboard());
}

void SubsEditBox::FocusEditControl() {
	if (!row_borrows_ready) return;
#ifdef WITH_WXSTC
	if (use_stc) {
		edit_ctrl_stc->SetFocus();
		return;
	}
#endif
	edit_ctrl_tc->SetFocus();
}

std::string SubsEditBox::GetEditControlSelectedText() const {
	if (!row_borrows_ready) return {};
#ifdef WITH_WXSTC
	if (use_stc) {
		if (!edit_ctrl_stc)
			return {};

		int sel_start = edit_ctrl_stc->GetSelectionStart();
		int sel_end = edit_ctrl_stc->GetSelectionEnd();
		if (sel_start == sel_end)
			return {};
		if (sel_start > sel_end)
			std::swap(sel_start, sel_end);

		auto data = edit_ctrl_stc->GetTextRaw();
		int text_len = static_cast<int>(data.length());
		sel_start = std::max(0, std::min(sel_start, text_len));
		sel_end = std::max(sel_start, std::min(sel_end, text_len));
		return std::string(data.data() + sel_start, sel_end - sel_start);
	}
#endif

	if (!edit_ctrl_tc)
		return {};

	long sel_start = 0;
	long sel_end = 0;
	edit_ctrl_tc->GetSelection(&sel_start, &sel_end);
	if (sel_start == sel_end)
		return {};
	if (sel_start > sel_end)
		std::swap(sel_start, sel_end);

	return from_wx(edit_ctrl_tc->GetRange(sel_start, sel_end));
}

std::optional<std::pair<int, int>> SubsEditBox::GetEditControlCaret() const {
	if (!CanFocusEditControl())
		return std::nullopt;

	std::string text;
	long sel_start = 0, sel_end = 0;
#ifdef WITH_WXSTC
	if (use_stc) {
		if (!edit_ctrl_stc)
			return std::nullopt;

		auto data = edit_ctrl_stc->GetTextRaw();
		text.assign(data.data(), data.length());
		sel_start = edit_ctrl_stc->GetSelectionStart();
		sel_end = edit_ctrl_stc->GetSelectionEnd();
	}
	else {
#endif
		if (!edit_ctrl_tc)
			return std::nullopt;

		text = from_wx(edit_ctrl_tc->GetValue());
		edit_ctrl_tc->GetSelection(&sel_start, &sel_end);
		// wxTextCtrl selection positions are in wxString units, convert to UTF-8 bytes
		sel_start = static_cast<long>(edit_ctrl_tc->GetRange(0, sel_start).utf8_str().length());
		sel_end = static_cast<long>(edit_ctrl_tc->GetRange(0, sel_end).utf8_str().length());
#ifdef WITH_WXSTC
	}
#endif

	// Normalize so sel_start <= sel_end
	if (sel_start > sel_end)
		std::swap(sel_start, sel_end);

	// Clamp to text bounds
	auto text_len = static_cast<long>(text.size());
	sel_start = std::clamp(sel_start, 0L, text_len);
	sel_end = std::clamp(sel_end, 0L, text_len);

	// Convert byte offsets to 0-based character offsets
	auto char_start = static_cast<int>(agi::CharacterCount(text.begin(), text.begin() + sel_start, 0));
	auto char_end = static_cast<int>(agi::CharacterCount(text.begin(), text.begin() + sel_end, 0));

	return std::make_pair(char_start, char_end);
}

void SubsEditBox::SetEditControlCaret(int character_index, bool after) {
	if (!row_borrows_ready) return;
	size_t character_offset = 0;
	if (character_index > 0)
		character_offset = static_cast<size_t>(character_index - 1) + (after ? 1 : 0);

	std::string text;
#ifdef WITH_WXSTC
	if (use_stc) {
		auto data = edit_ctrl_stc->GetTextRaw();
		text.assign(data.data(), data.length());
	}
	else {
#endif
		text = from_wx(edit_ctrl_tc->GetValue());
#ifdef WITH_WXSTC
	}
#endif

	auto const caret_position = static_cast<long>(agi::IndexOfCharacter(text, character_offset));
	auto core = c->GetCore();
	core.textSelectionController->SetSelection(caret_position, caret_position);
	core.textSelectionController->SetInsertionPoint(caret_position);
	FocusEditControl();
}

void SubsEditBox::SetEditControlSelection(int start, int stop) {
	if (!row_borrows_ready) return;
	if (start > stop)
		std::swap(start, stop);

	std::string text;
#ifdef WITH_WXSTC
	if (use_stc) {
		auto data = edit_ctrl_stc->GetTextRaw();
		text.assign(data.data(), data.length());
	}
	else {
#endif
	text = from_wx(edit_ctrl_tc->GetValue());
#ifdef WITH_WXSTC
	}
#endif

	auto const byte_start = static_cast<long>(agi::IndexOfCharacter(text, std::max(0, start)));
	auto const byte_stop = static_cast<long>(agi::IndexOfCharacter(text, std::max(0, stop)));
	auto core = c->GetCore();
	core.textSelectionController->SetSelection(byte_start, byte_stop);
	core.textSelectionController->SetInsertionPoint(byte_stop);
	FocusEditControl();
}

wxSpinCtrl *SubsEditBox::MakeMarginCtrl(wxString const& tooltip, int margin, wxString const& commit_msg) {
	// Integer-only control: range stays AssStyle ±10000; step is preferences-driven.
	// Manual entry may still set any integer in range (wxSpinCtrl SetIncrement contract).
	int const step = static_cast<int>(std::clamp<int64_t>(
		OPT_GET("Subtitle/Edit Box/Margin Spin Step")->GetInt(), 1, AssStyle::MaxMargin));
	wxSpinCtrl *ctrl = new wxSpinCtrl(this, -1, wxEmptyString, wxDefaultPosition, wxDefaultSize,
		wxSP_ARROW_KEYS | wxTE_PROCESS_ENTER | wxTE_CENTER,
		AssStyle::MinMargin, AssStyle::MaxMargin, 0);
	ctrl->SetIncrement(step);
#ifdef __WXGTK3__
	// GTK3 has a bug that we cannot shrink the size of a widget, so do nothing here.
#else
	ctrl->SetInitialSize(ctrl->GetSizeFromText(wxS("00000")));
#endif
	ctrl->SetToolTip(tooltip);
	middle_left_sizer->Add(ctrl, wxSizerFlags().Expand());

	auto commit = [=](wxCommandEvent&) {
		if (!row_borrows_ready) return;
		auto text = ctrl->GetTextValue();
		text.Trim(true);
		text.Trim(false);
		auto const input = aegisub::subtitle_edit_box_input::ResolveMarginInput(
			text.empty(), [=] { return ctrl->GetValue(); });
		if (input.normalize_control)
			ctrl->SetValue(input.value);

		SetSelectedRows([&](AssDialogue *d) { d->Margin[margin] = input.value; },
			commit_msg, AssFile::COMMIT_DIAG_META);
	};
	Bind(wxEVT_TEXT, commit, ctrl->GetId());
	Bind(wxEVT_SPINCTRL, commit, ctrl->GetId());
	// wxSpinCtrl is not a wxTextEntry, so the Default-context edit/line/*
	// hotkeys would cut/paste subtitle lines instead of the field text.
	ctrl->Bind(wxEVT_CHAR_HOOK, [](wxKeyEvent& event) {
		TextControlClipboardCharHook(event, true);
	});

	return ctrl;
}

TimeEdit *SubsEditBox::MakeTimeCtrl(wxString const& tooltip, TimeField field) {
	TimeEdit *ctrl = new TimeEdit(this, -1, c, std::string(), wxDefaultSize, field == TIME_END);
	ctrl->SetInitialSize(ctrl->GetSizeFromText(wxS("0:00:00.000")));
	ctrl->SetToolTip(tooltip);
	ctrl->SetDisplayMode(time_display_mode);
	Bind(wxEVT_TEXT, [=](wxCommandEvent&) {
		if (!row_borrows_ready) return;
		if (ctrl->ConsumeInputChanged())
			CommitTimes(field); }, ctrl->GetId());
	ctrl->Bind(wxEVT_CHAR_HOOK, time_edit_char_hook);
	middle_left_sizer->Add(ctrl, wxSizerFlags().Expand());
	return ctrl;
}

void SubsEditBox::MakeButton(const char *cmd_name) {
	cmd::Command *command = cmd::get(cmd_name);
#ifdef __WXMSW__
	wxBitmapButton* btn = new wxBitmapButton(this, -1, wxNullBitmap);
	aegisub::theme::BindButtonIcon(btn, [btn, command] { return command->IconBundle(btn->GetLayoutDirection()); });
#else
	wxBitmapButton *btn = new wxBitmapButton(this, -1, wxNullBitmap);
	aegisub::theme::BindButtonIcon(btn, [command] { return wxBitmapBundle::FromBitmap(command->Icon(OPT_GET("App/Toolbar Icon Size")->GetInt())); });
#endif
	btn->SetLabel(command->StrDisplay(c));
	btn->SetName(command->StrDisplay(c));
	ToolTipManager::Bind(btn, command->StrHelp(), "Subtitle Edit Box", cmd_name);

	middle_right_sizer->Add(btn, wxSizerFlags().Expand());
	btn->Bind(wxEVT_BUTTON, [this, cmd_name](wxCommandEvent&) { CallCommand(cmd_name); });
}

void SubsEditBox::MakeColorButton(const char *open_cmd_name, const char *pick_cmd_name) {
	cmd::Command *command = cmd::get(open_cmd_name);
#ifdef __WXMSW__
	wxBitmapButton *btn = new wxBitmapButton(this, -1, wxNullBitmap);
	aegisub::theme::BindButtonIcon(btn, [btn, command] { return command->IconBundle(btn->GetLayoutDirection()); });
#else
	wxBitmapButton *btn = new wxBitmapButton(this, -1, wxNullBitmap);
	aegisub::theme::BindButtonIcon(btn, [command] { return wxBitmapBundle::FromBitmap(command->Icon(OPT_GET("App/Toolbar Icon Size")->GetInt())); });
#endif
	btn->SetLabel(command->StrDisplay(c));
	btn->SetName(command->StrDisplay(c));
	ToolTipManager::Bind(btn, command->StrHelp(), "Subtitle Edit Box", open_cmd_name);
	btn->SetToolTip(btn->GetToolTipText() + to_wx("\n") + _("Double-click to pick this color straight from the video."));

	middle_right_sizer->Add(btn, wxSizerFlags().Expand());

	// The native button still reports every completed press/release as a
	// click; single clicks stay deferred until the double-click window closes
	// (see ConfirmPendingColorClick), and the port-paired second press
	// reroutes to the pick-from-video command instead. Gesture resolution
	// lives in subtitle_edit_box_color_click.h: only wxEVT_LEFT_DCLICK ever
	// reroutes. wxMSW delivers one physical double-click press to both
	// handlers — wxAnyButton::MSWWindowProc synthesizes a WM_LBUTTONDOWN for
	// the WM_LBUTTONDBLCLK before processing the real double click — so the
	// plain-down binding must stay pass-through; rerouting there would also
	// hijack two ordinary clicks whose second press landed past the system
	// double-click rectangle (ports report that as a plain down).
	btn->Bind(wxEVT_BUTTON, [this, open_cmd_name, pick_cmd_name](wxCommandEvent&) {
		if (!row_borrows_ready) return;
		if (color_click_sequencer.OnButtonClick(pick_cmd_name) !=
			aegisub::subtitle_edit_box_color_click::Action::DeferOpen)
			return;
		pending_color_open_command = open_cmd_name;
		color_click_timer.Start(ColorDoubleClickIntervalMs(), wxTIMER_ONE_SHOT);
	});
	btn->Bind(wxEVT_LEFT_DCLICK, [this, pick_cmd_name](wxMouseEvent& event) {
		if (!row_borrows_ready) return;
		if (color_click_sequencer.OnDoublePress(pick_cmd_name) ==
			aegisub::subtitle_edit_box_color_click::Action::RunPick) {
			// Swallow the whole press: passing it on would run the native
			// default handling (the BUTTON class treats the double click as
			// another press), which pushes the button again and pulls focus
			// back from the video display — the only control that answers the
			// Escape-cancel hint of the pick session.
			RunPendingColorQuickPick(pick_cmd_name);
			return;
		}
		// Not our double click (e.g. the third press of a triple click); on
		// Windows the press already ran the plain-down handler, which does
		// the stale-swallow cleanup for it.
		event.Skip();
	});
	btn->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& event) {
		if (!row_borrows_ready) return;
		color_click_sequencer.OnPlainPress();
		event.Skip();
	});
}

void SubsEditBox::RunPendingColorQuickPick(const char *pick_cmd_name) {
	if (!row_borrows_ready) return;
	pending_color_open_command = nullptr;
	color_click_timer.Stop();
	// Ports that hand the taken-over press back to the native button still
	// report one more click on release; the sequencer's swallow debt covers
	// it, and a debt left by a press released outside its button is retired
	// by the next plain press.
	// cmd::call drops commands failing Validate before their operator could
	// explain, but a double-click with no video open owes the user the hint,
	// so invoke the operator directly, the way hotkey dispatch does.
	cmd::Command *command = cmd::get(pick_cmd_name);
	auto sink = c->GetStatusSink();
	if (sink)
		sink->SetLastCommand(from_wx(command->StrDisplay(c)));
	(*command)(c);
}

void SubsEditBox::ConfirmPendingColorClick() {
	if (!row_borrows_ready) return;
	if (color_click_sequencer.OnWindowExpired() !=
		aegisub::subtitle_edit_box_color_click::Action::OpenDialog)
		return;
	auto const open_cmd = pending_color_open_command;
	pending_color_open_command = nullptr;
	if (open_cmd)
		CallCommand(open_cmd);
}

wxButton *SubsEditBox::MakeBottomButton(const char *cmd_name) {
	cmd::Command *command = cmd::get(cmd_name);
	wxButton *btn = new wxButton(this, -1, command->StrDisplay(c));
	ToolTipManager::Bind(btn, command->StrHelp(), "Subtitle Edit Box", cmd_name);

	btn->Bind(wxEVT_BUTTON, [this, cmd_name](wxCommandEvent&) { CallCommand(cmd_name); });
	return btn;
}

SubsEditStyleComboBox *SubsEditBox::MakeStyleComboBox(wxString const& initial_text, void (SubsEditBox::*handler)(wxCommandEvent&), wxString const& tooltip) {
	wxString styles[] = { wxS("Default") };
#ifdef __WXMSW__
	auto *ctrl = new TracedSubsEditStyleComboBox(
		this,
		-1,
		initial_text,
		wxDefaultPosition,
		wxDefaultSize,
		1,
		styles,
		wxCB_READONLY | wxODCB_STD_CONTROL_PAINT);
#else
	auto *ctrl = new wxComboBox(
		this,
		-1,
		initial_text,
		wxDefaultPosition,
		wxDefaultSize,
		1,
		styles,
		wxCB_READONLY | wxTE_PROCESS_ENTER);
#endif
	ctrl->SetToolTip(tooltip);
	top_sizer->Add(ctrl, wxSizerFlags(2).Expand().Border(wxRIGHT));
	Bind(wxEVT_COMBOBOX, handler, this, ctrl->GetId());
	return ctrl;
}

wxRadioButton *SubsEditBox::MakeRadio(wxString const& text, bool start, wxString const& tooltip) {
	wxRadioButton *ctrl = new wxRadioButton(this, -1, text, wxDefaultPosition, wxDefaultSize, start ? wxRB_GROUP : 0);
	ctrl->SetValue(start);
	ctrl->SetToolTip(tooltip);
	Bind(wxEVT_RADIOBUTTON, &SubsEditBox::OnFrameTimeRadio, this, ctrl->GetId());
	middle_right_sizer->Add(ctrl, wxSizerFlags().Expand().Border(wxRIGHT));
	return ctrl;
}

bool SubsEditBox::IsVisualToolInteracting() const {
	auto *display = c->GetUI().videoDisplay;
	return display && display->IsVisualToolInteracting();
}

void SubsEditBox::QueueVisualToolTextSync() {
	if (!row_borrows_ready) return;
	visual_tool_text_sync_pending = true;
	auto const text_bytes = line
		? static_cast<int>(std::min(
			line->Text.get().size(),
			static_cast<size_t>(std::numeric_limits<int>::max())))
		: 0;
	perf_trace::ObserveVideoUiDuration(
		"grid_select.editbox.text.deferred",
		0.0,
		text_bytes);
	if (!visual_tool_text_sync_timer.IsRunning())
		visual_tool_text_sync_timer.StartOnce(VISUAL_TOOL_TEXT_SYNC_INTERVAL_MS);
}

void SubsEditBox::CancelVisualToolTextSync() {
	visual_tool_text_sync_timer.Stop();
	visual_tool_text_sync_pending = false;
}

void SubsEditBox::FlushVisualToolTextSync() {
	if (!row_borrows_ready) return;
	if (!visual_tool_text_sync_pending)
		return;

	CancelVisualToolTextSync();
	if (!line)
		return;

	auto const text_bytes = static_cast<int>(std::min(
		line->Text.get().size(),
		static_cast<size_t>(std::numeric_limits<int>::max())));
	perf_trace::VideoUiDurationScope trace(
		"grid_select.editbox.text.coalesced_flush",
		text_bytes,
		IsVisualToolInteracting() ? 1 : 0);
	wxEventBlocker blocker(this);
#ifdef WITH_WXSTC
	if (use_stc) {
		edit_ctrl_stc->SyncCommit(AssFile::COMMIT_DIAG_TEXT, [this] {
			UpdateFields(AssFile::COMMIT_DIAG_TEXT, false);
			return true;
		});
		return;
	}
#endif
	UpdateFields(AssFile::COMMIT_DIAG_TEXT, false);
}

void SubsEditBox::OnVisualToolTextSyncTimer(wxTimerEvent&) {
	FlushVisualToolTextSync();
}

void SubsEditBox::OnCommit(int type, AssDialogue const* changed) {
#ifdef WITH_WXSTC
	if (use_stc && row_borrows_ready && type != AssFile::COMMIT_NEW) {
		edit_ctrl_stc->SyncCommit(type, [&] {
			SyncFields(type, changed);
			return !visual_tool_text_sync_pending;
		});
		return;
	}
#endif
	SyncFields(type, changed);
}

void SubsEditBox::SyncFields(int type, AssDialogue const* changed) {
	bool const local_commit = command_session.IsLocalCommitInProgress();
	if (local_commit && !command_session.ShouldObserveLocalCommit()) {
		if (row_borrows_ready && (type & AssFile::COMMIT_DIAG_META)) UpdateCodeMode();
		return;
	}

	initial_times.clear();
	if (type == AssFile::COMMIT_NEW || (type & AssFile::COMMIT_STYLES)) {
		if (type == AssFile::COMMIT_NEW)
			document_lists_dirty = true;
		PopulateDocumentLists(type == AssFile::COMMIT_NEW);
		if (type == AssFile::COMMIT_NEW)
			document_lists_dirty = false;
	}
	if (!row_borrows_ready) return;

	auto core = c->GetCore();
	bool const affects_current_line =
		type == AssFile::COMMIT_NEW
		|| (type & (AssFile::COMMIT_STYLES | AssFile::COMMIT_ORDER | AssFile::COMMIT_DIAG_ADDREM))
		|| (!changed && !!line)
		|| changed == line;
	bool const defer_text_sync =
		affects_current_line
		&& (type & AssFile::COMMIT_DIAG_TEXT)
		&& IsVisualToolInteracting();
	if (visual_tool_text_sync_pending && !defer_text_sync) {
		// Only a document replacement or an incoming text sync supersedes the queued text.
		if (type == AssFile::COMMIT_NEW || (affects_current_line && (type & AssFile::COMMIT_DIAG_TEXT)))
			CancelVisualToolTextSync();
		else
			FlushVisualToolTextSync();
	}

	if (type == AssFile::COMMIT_NEW)
		return;
	if (type & AssFile::COMMIT_STYLES)
		type |= AssFile::COMMIT_DIAG_META;

	if (!(type ^ AssFile::COMMIT_ORDER) || !affects_current_line)
		return;

	int update_type = type;
	if (defer_text_sync) {
		QueueVisualToolTextSync();
		update_type &= ~AssFile::COMMIT_DIAG_TEXT;
		if (!update_type)
			return;
	}

	wxEventBlocker blocker(this);
	SetControlsState(!!line);
	UpdateFields(update_type, true);
}

void SubsEditBox::UpdateFields(int type, bool repopulate_lists) {
	UpdateCodeMode((type & AssFile::COMMIT_DIAG_TEXT) != 0);
	if (!line) return;

	if (type & AssFile::COMMIT_DIAG_TIME) {
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.time");
		// Linked-time ASS projection is no longer needed; keep calls commented
		// as documentation of the historical paired-control relationship.
		// start_time->SetLinkedTime(line->End);
		// end_time->SetLinkedTime(line->Start);
		start_time->SetTime(line->Start);
		end_time->SetTime(line->End);
		SetDurationField();
	}

	if (type & AssFile::COMMIT_DIAG_TEXT) {
		auto const text_bytes = static_cast<int>(std::min(
			line->Text.get().size(),
			static_cast<size_t>(std::numeric_limits<int>::max())));
#ifdef WITH_WXSTC
		int const styled_text_control = use_stc ? 1 : 0;
#else
		int const styled_text_control = 0;
#endif
		perf_trace::VideoUiDurationScope text_trace(
			"grid_select.editbox.text",
			text_bytes,
			styled_text_control);

		{
			perf_trace::VideoUiDurationScope set_trace(
				"grid_select.editbox.text.set",
				text_bytes,
				styled_text_control);
#ifdef WITH_WXSTC
			if (use_stc) {
				edit_ctrl_stc->SetTextTo(line->Text, line->Effect.get(), !line->ExtradataIds.get().empty());
			}
			else
#endif
			{
				edit_ctrl_tc->SetValue(to_wx(line->Text));
				auto *selection = c->GetCore().textSelectionController.get();
				selection->SetSelection(selection->GetSelectionStart(), selection->GetSelectionEnd());
			}
		}
		{
			perf_trace::VideoUiDurationScope count_trace(
				"grid_select.editbox.text.count",
				text_bytes);
			UpdateCharacterCount(line->Text);
		}
	}

	if (type & AssFile::COMMIT_DIAG_META) {
		perf_trace::VideoUiDurationScope trace("grid_select.editbox.meta");
		auto core = c->GetCore();
		{
			perf_trace::VideoUiDurationScope meta_trace("grid_select.editbox.meta.layer_margin");
			// A cleared spin field can still report its previous numeric value.
			auto sync_spin = [](wxSpinCtrl *ctrl, int value) {
				if (ctrl->GetTextValue() != std::to_wstring(value)) ctrl->SetValue(value);
			};
			sync_spin(layer, line->Layer);
			for (size_t i = 0; i < margin.size(); ++i)
				sync_spin(margin[i], line->Margin[i]);
		}
		{
			perf_trace::VideoUiDurationScope meta_trace("grid_select.editbox.meta.comment");
			if (comment_box->GetValue() != line->Comment) comment_box->SetValue(line->Comment);
		}
		{
			perf_trace::VideoUiDurationScope style_trace(
				"grid_select.editbox.meta.style",
				style_box->GetCount());
			int style_index = -1;
			int const current_style_index = style_box->GetSelection();
			{
				perf_trace::VideoUiDurationScope find_trace(
					"grid_select.editbox.meta.style.find",
					style_box->GetCount(),
					current_style_index);
				auto const& raw = line->Style.get();
				auto choice = definitions.Choice(raw);
				style_index = choice.empty() ? wxNOT_FOUND : style_box->FindString(to_wx(choice), true);
				find_trace.SetDetails(style_box->GetCount(), style_index);
			}
			{
				perf_trace::VideoUiDurationScope select_trace(
					"grid_select.editbox.meta.style.select",
					current_style_index,
					style_index);
				wxString const target_style = style_index == wxNOT_FOUND
					? wxString{}
					: style_box->GetString(style_index);
				if (current_style_index != style_index || style_box->GetValue() != target_style)
					style_box->Select(style_index);
			}
			{
				perf_trace::VideoUiDurationScope resolve_trace(
					"grid_select.editbox.meta.style.resolve");
				UpdateStyleFeedback();
			}
			{
				perf_trace::VideoUiDurationScope button_trace(
					"grid_select.editbox.meta.style.button",
					active_style != nullptr ? 1 : 0);
				if (style_edit_button->IsThisEnabled() != (active_style != nullptr))
					style_edit_button->Enable(active_style != nullptr);
			}
		}

		auto sync_combo = [](Placeholder<wxComboBox> *ctrl, wxString const& value) {
			// ChangeValue also restores the placeholder when the raw field is empty.
			ctrl->ChangeValue(value);
			if (!value.empty() && ctrl->GetStringSelection() != value) ctrl->SetStringSelection(value);
		};
		if (repopulate_lists) {
			perf_trace::VideoUiDurationScope populate_trace(
				"grid_select.editbox.meta.populate.effect",
				static_cast<int>(core.ass->Events.size()));
			PopulateList(effect_box, AssDialogue_Effect);
		}
		{
			perf_trace::VideoUiDurationScope meta_trace("grid_select.editbox.meta.effect", effect_box->GetCount());
			sync_combo(effect_box, to_wx(line->Effect));
		}

		if (repopulate_lists) {
			perf_trace::VideoUiDurationScope populate_trace(
				"grid_select.editbox.meta.populate.actor",
				static_cast<int>(core.ass->Events.size()));
			PopulateList(actor_box, AssDialogue_Actor);
		}
		{
			perf_trace::VideoUiDurationScope meta_trace("grid_select.editbox.meta.actor", actor_box->GetCount());
			sync_combo(actor_box, to_wx(line->Actor));
		}
	}
}

void SubsEditBox::UpdateCodeMode(bool text_follows) {
	bool const enabled = line != nullptr && Automation4::IsKaraokeCodeLine(line->Comment, line->Effect.get());
#ifdef WITH_WXSTC
	if (use_stc && !text_follows && !enabled) {
		edit_ctrl_stc->RefreshEventMode(line != nullptr ? line->Effect.get() : std::string{}, line != nullptr && !line->ExtradataIds.get().empty());
	}
#endif
	if (code_mode == enabled) {
		return;
	}
	code_mode = enabled;
#ifdef WITH_WXSTC
	if (use_stc) {
		edit_ctrl_stc->SetCodeMode(enabled);
	}
	else {
#endif
		static_cast<SubsTextEditCtrl *>(edit_ctrl_tc)->SetCodeMode(enabled);
#ifdef WITH_WXSTC
	}
#endif
}

void SubsEditBox::PopulateDocumentLists(bool include_dialogue_fields) {
	wxEventBlocker blocker(this);
	wxString const style = style_box->GetValue();
	style_box->Clear();
	definitions = aegisub::ass_style_resolution::BuildStyleDefinitions(*c->GetCore().ass);
	style_box->Append(to_wx(definitions.Choices()));
	style_box->Select(style_box->FindString(style, true));
	if (include_dialogue_fields) {
		PopulateList(effect_box, AssDialogue_Effect);
		PopulateList(actor_box, AssDialogue_Actor);
	}
}

void SubsEditBox::PopulateList(wxComboBox *combo, boost::flyweight<std::string> AssDialogue::*field) {
	auto core = c->GetCore();
	wxEventBlocker blocker(this);

	std::unordered_set<boost::flyweight<std::string>> values;
	for (auto const& line : core.ass->Events) {
		auto const& value = line.*field;
		if (!value.get().empty())
			values.insert(value);
	}

	wxArrayString arrstr;
	arrstr.reserve(values.size());
	transform(values.begin(), values.end(), std::back_inserter(arrstr),
		(wxString (*)(std::string const&))to_wx);

	arrstr.Sort();

	combo->Freeze();
	long pos = combo->GetInsertionPoint();
	wxString value = combo->GetValue();

	combo->Set(arrstr);
	combo->ChangeValue(value);
	combo->SetStringSelection(value);
	combo->SetInsertionPoint(pos);
	combo->Thaw();
}

void SubsEditBox::OnActiveLineChanged(AssDialogue *new_line) {
	row_borrows_ready = false;
	perf_trace::VideoUiDurationScope trace("grid_select.editbox");
	wxEventBlocker blocker(this);
	CancelVisualToolTextSync();
	line = new_line;
	command_session.ResetCommitId();

	if (document_lists_dirty)
		PopulateDocumentLists(true);
	UpdateFields(AssFile::COMMIT_DIAG_FULL, false);
	document_lists_dirty = false;
	row_borrows_ready = line != nullptr;
}

void SubsEditBox::OnSelectedSetChanged() {
	initial_times.clear();
}

void SubsEditBox::OnLineInitialTextChanged(std::string const& new_text) {
	if (!row_borrows_ready) return;
	if (split_box->IsChecked())
		secondary_editor->SetValue(to_wx(new_text));
}

void SubsEditBox::UpdateFrameTiming(agi::vfr::Framerate const& fps) {
	if (fps.IsLoaded()) {
		by_frame->Enable(true);
	}
	else {
		by_frame->Enable(false);
		if (time_display_mode == SubtitleTimeDisplayMode::Frame)
			ApplyTimeDisplayMode(non_frame_display_mode);
	}
}

void SubsEditBox::ApplyTimeDisplayMode(SubtitleTimeDisplayMode mode, bool update_radio_buttons) {
	if (mode == SubtitleTimeDisplayMode::Frame && !c->GetCore().project->Timecodes().IsLoaded())
		mode = non_frame_display_mode;

	if (mode != SubtitleTimeDisplayMode::Frame)
		non_frame_display_mode = mode;

	time_display_mode = mode;

	if (update_radio_buttons) {
		by_ass->SetValue(mode == SubtitleTimeDisplayMode::Ass);
		by_exact->SetValue(mode == SubtitleTimeDisplayMode::Exact);
		by_frame->SetValue(mode == SubtitleTimeDisplayMode::Frame);
	}

	start_time->SetDisplayMode(mode);
	end_time->SetDisplayMode(mode);
	duration->SetDisplayMode(mode);
	c->GetUI().subsGrid->SetDisplayMode(mode);

	if (line) {
		// Linked-time ASS projection is no longer needed.
		// start_time->SetLinkedTime(line->End);
		// end_time->SetLinkedTime(line->Start);
		start_time->SetTime(line->Start);
		end_time->SetTime(line->End);
		SetDurationField();
	}
	else {
		// start_time->ClearLinkedTime();
		// end_time->ClearLinkedTime();
	}
}

void SubsEditBox::UpdateTimeDisplayModeFromFile(bool force_apply) {
	auto core = c->GetCore();
	auto const filename = core.subsController->HasFile()
		? core.subsController->Filename()
		: agi::fs::path();
	auto const default_mode = DefaultTimeDisplayModeForFile(filename);

	bool const follow_current_default = time_display_mode == file_default_display_mode;
	bool const follow_frame_default = time_display_mode == SubtitleTimeDisplayMode::Frame
		&& non_frame_display_mode == file_default_display_mode;
	file_default_display_mode = default_mode;

	if (time_display_mode == SubtitleTimeDisplayMode::Frame) {
		if (force_apply || follow_frame_default)
			non_frame_display_mode = default_mode;
		return;
	}

	if (force_apply || follow_current_default)
		ApplyTimeDisplayMode(default_mode);
}

void SubsEditBox::OnKeyDown(wxKeyEvent &event) {
	if (!row_borrows_ready) return;
#ifdef WITH_WXSTC
	wxWindow const *editor = use_stc ? static_cast<wxWindow *>(edit_ctrl_stc) : edit_ctrl_tc;
	if (use_stc && edit_ctrl_stc->IsComposing()) {
		event.Skip();
		return;
	}
#else
	wxWindow const *editor = edit_ctrl_tc;
#endif
	if (code_mode && event.GetEventObject() == editor) {
#ifdef WITH_WXSTC
		if (hotkey::check_exact("Lua Code Edit Box", c, event))
			return;
#else
		if (event.GetKeyCode() == WXK_RETURN && event.GetModifiers() == wxMOD_SHIFT) {
			c->ShowError("Lua Workspace is unavailable in this build.", "Lua Workspace");
			return;
		}
#endif
#ifdef WITH_WXSTC
		if (use_stc && (event.GetKeyCode() == WXK_TAB || event.GetKeyCode() == WXK_HOME || event.GetKeyCode() == WXK_END || ((event.GetKeyCode() == WXK_LEFT || event.GetKeyCode() == WXK_RIGHT) && event.AltDown()))) {
			event.Skip();
			return;
		}
#endif
	}
	hotkey::check("Subtitle Edit Box", c, event);
}

void SubsEditBox::OnMouse(wxMouseEvent &event) {
	if (!row_borrows_ready) return;
	hotkey::check("Subtitle Edit Box", c, event);
}

#ifdef WITH_WXSTC
void SubsEditBox::OnChangeStc(wxStyledTextEvent &event) {
	perf_trace::VideoUiDurationScope trace("subs_edit_box.change");
	if (!row_borrows_ready || line == nullptr) {
		trace.Cancel();
		return;
	}
	auto const buffer = edit_ctrl_stc->GetTextRaw();
	std::string const text(buffer.data(), buffer.length());
	if (text == line->Text.get()) {
		trace.Cancel();
		return;
	}
	bool const completion = edit_ctrl_stc->ApplyingCompletion();
	if (completion || (event.GetModificationType() & wxSTC_STARTACTION))
		command_session.ResetCommitId();
	CommitText(text);
	if (completion) command_session.ResetCommitId();
#ifdef __WXMSW__
	edit_ctrl_stc->TraceCommittedChange();
#endif
}
#endif

void SubsEditBox::OnChangeTc(wxCommandEvent& event) {
	if (!row_borrows_ready || !line) return;
	auto const text = from_wx(edit_ctrl_tc->GetValue());
	if (text != line->Text.get()) CommitText(text);
}

template<class setter>
void SubsEditBox::SetSelectedRows(setter set, wxString const& desc, int type, bool amend) {
	if (!row_borrows_ready) return;
	auto const& sel = c->GetCore().selectionController->GetSelectedSet();
	std::optional<perf_trace::VideoUiDurationScope> metadata_commit;
	if (type == AssFile::COMMIT_DIAG_META) {
		metadata_commit.emplace("subs_edit_box.metadata.commit", static_cast<int>(sel.size()));
	}
	int const amend_id = amend && desc == last_commit_type ? command_session.GetCommitId() : -1;
	if (type == AssFile::COMMIT_DIAG_TEXT && sel.size() > 1) {
		std::vector<AssDialogue const *> changed;
		changed.reserve(sel.size());
		for (auto *dialogue : sel) {
			auto const previous = dialogue->Text;
			set(dialogue);
			if (previous != dialogue->Text)
				changed.push_back(dialogue);
		}
		command_session.Commit(from_wx(desc), type, amend_id, nullptr, changed);
	}
	else {
		command_session.Run(from_wx(desc), type, amend_id, sel.size() == 1 ? *sel.begin() : nullptr, [&] {
			for_each(sel.begin(), sel.end(), set);
		});
	}
	last_commit_type = desc;
	last_time_commit_type = -1;
	initial_times.clear();
	undo_timer.Start(30000, wxTIMER_ONE_SHOT);
}

template<class T>
void SubsEditBox::SetSelectedRows(T AssDialogueBase::*field, T value, wxString const& desc, int type, bool amend) {
	SetSelectedRows([&](AssDialogue *d) { d->*field = value; }, desc, type, amend);
}

template<class T>
void SubsEditBox::SetSelectedRows(T AssDialogueBase::*field, wxString const& value, wxString const& desc, int type, bool amend) {
	boost::flyweight<std::string> conv_value(from_wx(value));
	SetSelectedRows([&](AssDialogue *d) { d->*field = conv_value; }, desc, type, amend);
}

void SubsEditBox::CommitText(std::string const& text) {
	{
		perf_trace::VideoUiDurationScope trace("subs_edit_box.change.commit");
		SetSelectedRows(&AssDialogue::Text, boost::flyweight<std::string>(text), _("modify text"), AssFile::COMMIT_DIAG_TEXT, true);
	}
	perf_trace::VideoUiDurationScope trace("subs_edit_box.change.count");
	UpdateCharacterCount(line->Text);
}

void SubsEditBox::CommitTimes(TimeField field) {
	if (!row_borrows_ready) return;
	auto core = c->GetCore();
	auto const& sel = core.selectionController->GetSelectedSet();
	if (field != last_time_commit_type)
		command_session.ResetCommitId();

	last_time_commit_type = field;
	command_session.Run(
		from_wx(_("modify times")),
		AssFile::COMMIT_DIAG_TIME,
		command_session.GetCommitId(),
		sel.size() == 1 ? *sel.begin() : nullptr,
		[&] {
			for (AssDialogue *d : sel) {
				if (!initial_times.count(d))
					initial_times[d] = {d->Start, d->End};

				switch (field) {
					case TIME_START:
						initial_times[d].first = d->Start = start_time->GetTime();
						d->End = std::max(d->Start, initial_times[d].second);
						break;

					case TIME_END:
						initial_times[d].second = d->End = end_time->GetTime();
						d->Start = std::min(d->End, initial_times[d].first);
						break;

					case TIME_DURATION:
						if (time_display_mode == SubtitleTimeDisplayMode::Frame) {
							auto const& fps = core.project->Timecodes();
							d->End = fps.TimeAtFrame(fps.FrameAtTime(d->Start, agi::vfr::START) + duration->GetFrame() - 1, agi::vfr::END);
						}
						else {
							d->End = GetEndTimeForDisplayedDuration(
								d->Start,
								d->End,
								duration->GetTime(),
								time_display_mode,
								&core.project->Timecodes());
						}
						initial_times[d].second = d->End;
						break;
				}
			}
		});

	start_time->SetTime(line->Start);
	end_time->SetTime(line->End);
	// Linked-time ASS projection is no longer needed.
	// start_time->SetLinkedTime(line->End);
	// end_time->SetLinkedTime(line->Start);

	if (field != TIME_DURATION)
		SetDurationField();
}

void SubsEditBox::SetDurationField() {
	if (!line)
		return;

	// With VFR, the frame count calculated from the duration in time can be
	// completely wrong (since the duration is calculated as if it were a start
	// time), so we need to explicitly set it with the correct units.
	if (time_display_mode == SubtitleTimeDisplayMode::Frame)
		duration->SetFrame(end_time->GetFrame() - start_time->GetFrame() + 1);
	else
		// Duration is already derived from the whole dialogue interval, so unlike
		// start/end it does not need linked-boundary ASS projection inside TimeEdit.
		duration->SetTime(agi::Time(GetDurationForDisplay(line->Start, line->End, time_display_mode, &c->GetCore().project->Timecodes())));
}

void SubsEditBox::OnSize(wxSizeEvent &evt) {
	perf_trace::VideoUiDurationScope trace("subs_edit_box.resize.layout");
#ifdef __WXGTK3__
	// The splitter catches up after this size event. Keep each wrapped row
	// and the text editor at their minimum heights during the first layout.
	int const width = GetClientSize().x;
	if (width > 0) {
		int height = 0;
		for (auto *item : GetSizer()->GetChildren()) {
			if (item->IsShown()) {
				height += item->InformFirstDirection(wxHORIZONTAL, width)
					? item->GetMinSizeWithBorder().y : item->CalcMin().y;
			}
		}
		SetVirtualSize(-1, height);
	}
#else
	int availableWidth = GetVirtualSize().GetWidth();
	int midMin = middle_left_sizer->GetMinSize().GetWidth();
	int botMin = middle_right_sizer->GetMinSize().GetWidth();

	if (button_bar_split) {
		if (availableWidth > midMin + botMin) {
			GetSizer()->Detach(middle_right_sizer);
			middle_left_sizer->Add(middle_right_sizer,0,wxALIGN_CENTER_VERTICAL);
			button_bar_split = false;
		}
	}
	else {
		if (availableWidth < midMin) {
			middle_left_sizer->Detach(middle_right_sizer);
			GetSizer()->Insert(2,middle_right_sizer,0,wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM,3);
			button_bar_split = true;
		}
	}
#endif

	evt.Skip();
}

#ifdef __WXMSW__
WXLRESULT SubsEditBox::MSWWindowProc(WXUINT message, WXWPARAM wParam, WXLPARAM lParam) {
	if (message == WM_SIZE) {
		perf_trace::VideoUiDurationScope trace("subs_edit_box.resize.native");
		return wxPanel::MSWWindowProc(message, wParam, lParam);
	}
	return wxPanel::MSWWindowProc(message, wParam, lParam);
}
#endif

void SubsEditBox::OnFrameTimeRadio(wxCommandEvent &event) {
	if (!row_borrows_ready) return;
	event.Skip();

	SubtitleTimeDisplayMode mode = SubtitleTimeDisplayMode::Ass;
	if (by_frame->GetValue())
		mode = SubtitleTimeDisplayMode::Frame;
	else if (by_exact->GetValue())
		mode = SubtitleTimeDisplayMode::Exact;
	ApplyTimeDisplayMode(mode, false);
}

void SubsEditBox::SetControlsState(bool state) {
	if (state == controls_enabled) return;
	controls_enabled = state;

	Enable(state);
	if (!state) {
		wxEventBlocker blocker(this);
		// start_time->ClearLinkedTime();
		// end_time->ClearLinkedTime();
#ifdef WITH_WXSTC
		if (use_stc) {
			edit_ctrl_stc->SetTextTo(std::string());
		}
		else {
#endif
			edit_ctrl_tc->Clear();
#ifdef WITH_WXSTC
		}
#endif
	}
}

void SubsEditBox::OnSplit(wxCommandEvent&) {
	if (!row_borrows_ready) return;
	bool show_original = split_box->IsChecked();
	DoOnSplit(show_original);
	OPT_SET("Subtitle/Show Original")->SetBool(show_original);
}

void SubsEditBox::DoOnSplit(bool show_original) {
	Freeze();
	GetSizer()->Show(secondary_editor, show_original);
	GetSizer()->Show(bottom_sizer, show_original);
#ifdef __WXGTK3__
	SendSizeEvent();
#else
	Fit();
	SetMinSize(GetSize());
#endif
	wxSizer* parent_sizer = GetParent()->GetSizer();
	if (parent_sizer) parent_sizer->Layout();
	Thaw();

	if (show_original)
		secondary_editor->SetValue(to_wx(c->GetCore().initialLineState->GetInitialText()));
}

void SubsEditBox::UpdateStyleFeedback() {
	auto const& raw = line->Style.get();
	active_style = definitions.Editable(raw);
	if (active_style) style_box->SetToolTip(_("Style for this line"));
	else {
		auto description = to_wx(raw + " — " + DescribeTargets(definitions.Event(raw)));
		style_box->SetToolTip(description);
		style_issue->SetToolTip(description);
		style_issue->SetName(description);
		style_issue->SetLabelText(to_wx(raw) + wxS(" · ") + _("Inspect..."));
	}
	if (style_issue->Show(!active_style)) Layout();
}

void SubsEditBox::OnStyleChange(wxCommandEvent &evt) {
	if (!row_borrows_ready) return;
	auto choice = from_wx(new_value(style_box, evt));
	if (!definitions.Matches(choice, choice)) return;
	auto const& selection = c->GetCore().selectionController->GetSelectedSet();
	auto needs_change = [&](AssDialogue *row) { return !definitions.Matches(row->Style.get(), choice); };
	if (!std::ranges::any_of(selection, needs_change)) return;
	SetSelectedRows([&](AssDialogue *row) {
		if (needs_change(row)) row->Style = choice;
	}, _("style change"), AssFile::COMMIT_DIAG_META);
	UpdateStyleFeedback();
	style_edit_button->Enable(active_style != nullptr);
}

void SubsEditBox::OnActorChange(wxCommandEvent &evt) {
	if (!row_borrows_ready) return;
	bool amend = evt.GetEventType() == wxEVT_TEXT;
	SetSelectedRows(AssDialogue_Actor, new_value(actor_box, evt), _("actor change"), AssFile::COMMIT_DIAG_META, amend);
	PopulateList(actor_box, AssDialogue_Actor);
}

void SubsEditBox::OnLayerEnter(wxCommandEvent &evt) {
	if (!row_borrows_ready) return;
	SetSelectedRows(&AssDialogue::Layer, evt.GetInt(), _("layer change"), AssFile::COMMIT_DIAG_META);
}

void SubsEditBox::OnEffectChange(wxCommandEvent &evt) {
	if (!row_borrows_ready) return;
	bool amend = evt.GetEventType() == wxEVT_TEXT;
	SetSelectedRows(AssDialogue_Effect, new_value(effect_box, evt), _("effect change"), AssFile::COMMIT_DIAG_META, amend);
	UpdateCodeMode();
	PopulateList(effect_box, AssDialogue_Effect);
}

void SubsEditBox::OnCommentChange(wxCommandEvent &evt) {
	if (!row_borrows_ready) return;
	SetSelectedRows(&AssDialogue::Comment, !!evt.GetInt(), _("comment change"), AssFile::COMMIT_DIAG_META);
	UpdateCodeMode();
}

void SubsEditBox::CallCommand(const char *cmd_name, bool refocus_edit_control) {
	if (!row_borrows_ready) return;
	cmd::call(cmd_name, c);
	if (!refocus_edit_control)
		return;
#ifdef WITH_WXSTC
	if (use_stc) {
		edit_ctrl_stc->SetFocus();
	}
	else {
#endif
		edit_ctrl_tc->SetFocus();
#ifdef WITH_WXSTC
	}
#endif
}

void SubsEditBox::UpdateCharacterCount(std::string const& text) {
	int ignore = agi::IGNORE_BLOCKS;
	if (OPT_GET("Subtitle/Character Counter/Ignore Whitespace")->GetBool())
		ignore |= agi::IGNORE_WHITESPACE;
	if (OPT_GET("Subtitle/Character Counter/Ignore Punctuation")->GetBool())
		ignore |= agi::IGNORE_PUNCTUATION;
	size_t length;
#ifdef WITH_WXSTC
	if (use_stc) length = edit_ctrl_stc->MaxLineLength(text, ignore);
	else
#endif
		length = agi::MaxLineLength(text, ignore);
	wxString const value = std::to_wstring(length);
	if (char_count->GetValue() != value) char_count->ChangeValue(value);
	auto const limit = static_cast<size_t>(OPT_GET("Subtitle/Character Limit")->GetInt());
	count_exceeded = limit && length > limit;
	ApplyCountColours();
}

void SubsEditBox::ApplyCountColours() {
	auto const& theme = aegisub::theme::Themes().Current();
	auto const& ui = theme.ui;
	auto const background = theme.high_contrast ? ui.window : ui.surface;
	char_count->SetBackgroundColour(to_wx(count_exceeded ? ui.error_bg : background));
	char_count->SetForegroundColour(to_wx(count_exceeded ? ui.error_fg : ui.text));
}
