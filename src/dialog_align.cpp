// Copyright (c) 2019, Charlie Jiang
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

#include "ass_dialogue.h"
#include "align_video/apply.h"
#include "include/aegisub/subtitles_provider.h"
#include "subs_controller.h"
#include "ass_file.h"
#include "compat.h"
#include "dialog_manager.h"
#include "dialog_progress.h"
#include "format.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "video_frame_wx.h"
#include "libresrc/libresrc.h"
#include "options.h"
#include "project.h"
#include "selection_controller.h"
#include "video_controller.h"
#include "async_video_provider.h"
#include "align_video_fade.h"
#include "colour_button.h"
#include "image_position_picker.h"

#include <libaegisub/ass/time.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>

#include <wx/dialog.h>
#include <wx/checkbox.h>
#include <wx/sizer.h>
#include <wx/textctrl.h>
#include <wx/spinctrl.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <stdexcept>

namespace {
	// Key-point alignment needs contiguous frame ranges, so do not skip over
	// short mismatch runs between two matching samples.
	constexpr int kKeyPointScanStep = 1;

	class DialogAlignToVideo final : public wxDialog {
		agi::Context* context;
		AsyncVideoProvider* provider;

		wxImage preview_image;
		int current_n_frame;

		ImagePositionPicker* preview_frame;
		ColourButton* selected_color;
		wxTextCtrl* selected_x;
		wxTextCtrl* selected_y;
		wxTextCtrl* selected_tolerance;
		wxCheckBox* detect_fade;
		wxCheckBox* detect_blur;
		RawVideoIdentity identity;
		bool expired = false;
		std::atomic<bool> closing{false};
		agi::signal::Connection timecodes_changed;
		wxCheckBox* round_fade_times;
		bool scan_in_progress = false;

		void update_from_textbox();
		void update_from_textbox(wxCommandEvent&);

		void process(wxEvent&);
	public:
		DialogAlignToVideo(agi::Context* context);
		~DialogAlignToVideo();
		void GuardClose(wxCloseEvent& event) {
			if (!scan_in_progress) { event.Skip(); return; }
			closing = true;
			if (event.CanVeto()) event.Veto();
		}
		void GuardCancel(wxCommandEvent& event) {
			if (scan_in_progress) closing = true;
			else event.Skip();
		}
	};

	DialogAlignToVideo::DialogAlignToVideo(agi::Context* context)
		: wxDialog(context->GetUI().parent, -1, _("Align subtitle to video by key point"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxMAXIMIZE_BOX | wxRESIZE_BORDER)
		, context(context), provider(context->GetCore().project->VideoProvider())
	{
		auto core = context->GetCore();
		auto add_with_label = [&](wxSizer * sizer, wxString const& label, wxWindow * ctrl) {
			sizer->Add(new wxStaticText(this, -1, label), 0, wxLEFT | wxRIGHT | wxCENTER, 3);
			sizer->Add(ctrl, 1, wxLEFT);
		};

		auto tolerance = OPT_GET("Tool/Align to Video/Tolerance")->GetInt();
		auto maximized = OPT_GET("Tool/Align to Video/Maximized")->GetBool();
		auto detect_fade_option = OPT_GET("Tool/Align to Video/Detect Fade")->GetBool();
		auto round_fade_times_option = OPT_GET("Tool/Align to Video/Round Fade Times")->GetBool();

		identity = provider->GetRawVideoIdentity();
		timecodes_changed = core.project->AddTimecodesListener([this] { expired = true; });
		current_n_frame = core.videoController->GetFrameN();
		auto frame = provider->GetFrameBgra(
			current_n_frame,
			core.project->Timecodes().TimeAtFrame(current_n_frame),
			true);
		if (!frame || frame->data.empty())
			throw agi::InternalError("Could not retrieve a BGRA preview frame for key-point alignment.");
		preview_image = GetImage(*frame);

		preview_frame = new ImagePositionPicker(this, preview_image, [&](int x, int y, unsigned char r, unsigned char g, unsigned char b) -> void {
			selected_x->ChangeValue(wxString::Format(wxT("%i"), x));
			selected_y->ChangeValue(wxString::Format(wxT("%i"), y));

			selected_color->SetColor(agi::Color(r, g, b));
			});
		selected_color = new ColourButton(this, wxSize(55, 16), true, agi::Color("FFFFFF"));
		selected_color->SetToolTip(_("The key color to be followed"));
		selected_x = new wxTextCtrl(this, -1, wxS("0"));
		selected_x->SetToolTip(_("The x coord of the key point"));
		selected_y = new wxTextCtrl(this, -1, wxS("0"));
		selected_y->SetToolTip(_("The y coord of the key point"));
		selected_tolerance = new wxTextCtrl(this, -1, wxString::Format(wxT("%i"), int(tolerance)));
		selected_tolerance->SetToolTip(_("Max tolerance of the color"));
		detect_fade = new wxCheckBox(this, -1, _("Enable fade detection"));
		detect_fade->SetValue(detect_fade_option);
		detect_fade->SetToolTip(_("Extend the aligned range and write ASS fade tags when a fade is detected"));
		round_fade_times = new wxCheckBox(this, -1, _("Round fade times to 10 ms"));
		round_fade_times->SetValue(round_fade_times_option);
		round_fade_times->Enable(detect_fade_option);
		round_fade_times->SetToolTip(_("Round generated fade control times to the nearest 10 milliseconds"));
		detect_fade->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) {
			round_fade_times->Enable(detect_fade->GetValue());
		});

		selected_x->Bind(wxEVT_TEXT, &DialogAlignToVideo::update_from_textbox, this);
		selected_y->Bind(wxEVT_TEXT, &DialogAlignToVideo::update_from_textbox, this);
		update_from_textbox();

		wxFlexGridSizer* right_sizer = new wxFlexGridSizer(0, 2, 5, 5);
		add_with_label(right_sizer, _("X"), selected_x);
		add_with_label(right_sizer, _("Y"), selected_y);
		add_with_label(right_sizer, _("Color"), selected_color);
		add_with_label(right_sizer, _("Tolerance"), selected_tolerance);
		right_sizer->Add(new wxStaticText(this, -1, _("Fade")), 0, wxLEFT | wxRIGHT | wxCENTER, 3);
		auto fade_sizer = new wxBoxSizer(wxVERTICAL);
		detect_blur = new wxCheckBox(this, -1, _("Detect blur (pick a sharp frame)"));
		fade_sizer->Add(detect_fade);
		fade_sizer->Add(round_fade_times, wxSizerFlags().Border(wxTOP, 2));
		fade_sizer->Add(detect_blur, wxSizerFlags().Border(wxTOP, 4));
		right_sizer->Add(fade_sizer, 1, wxLEFT | wxEXPAND);
		right_sizer->AddGrowableCol(1, 1);

		wxSizer* main_sizer = new wxBoxSizer(wxHORIZONTAL);

		main_sizer->Add(preview_frame, 1, (wxALL & ~wxRIGHT) | wxEXPAND, 5);
		main_sizer->Add(right_sizer, 0, wxALIGN_LEFT, 5);

		wxSizer* dialog_sizer = new wxBoxSizer(wxVERTICAL);
		dialog_sizer->Add(main_sizer, wxSizerFlags(1).Border(wxALL & ~wxBOTTOM).Expand());
		dialog_sizer->Add(CreateButtonSizer(wxOK | wxCANCEL), wxSizerFlags().Right().Border());
		SetSizerAndFit(dialog_sizer);
		SetSize(1024, 700);
		CenterOnParent();

		Bind(wxEVT_BUTTON, &DialogAlignToVideo::process, this, wxID_OK);
		Bind(wxEVT_LEFT_DCLICK, &DialogAlignToVideo::process, this, preview_frame->GetId());
		SetIcon(GETICON(button_align_16));
		if (maximized)
			wxDialog::Maximize(true);
	}

	DialogAlignToVideo::~DialogAlignToVideo()
	{
		OPT_SET("Tool/Align to Video/Detect Fade")->SetBool(detect_fade->GetValue());
		OPT_SET("Tool/Align to Video/Round Fade Times")->SetBool(round_fade_times->GetValue());

		long lt;
		if (!selected_tolerance->GetValue().ToLong(&lt))
			return;
		if (lt < 0 || lt > 255)
			return;

		OPT_SET("Tool/Align to Video/Tolerance")->SetInt(lt);
	}

	void DialogAlignToVideo::process(wxEvent &)
	{
		if (scan_in_progress)
			return;

		auto core = context->GetCore();
		if (expired || provider != core.project->VideoProvider() || !identity.Matches(provider->GetRawVideoIdentity())) {
			wxMessageBox(_("The video has changed. Reopen the align tool and select the key point again."));
			return;
		}
		auto w = provider->GetWidth();
		auto h = provider->GetHeight();

		long lx, ly, lt;
		if (!selected_x->GetValue().ToLong(&lx) || !selected_y->GetValue().ToLong(&ly) || !selected_tolerance->GetValue().ToLong(&lt))
		{
			wxMessageBox(_("Bad x or y position or tolerance value!"));
			return;
		}
		if (lx < 0 || ly < 0 || lx >= w || ly >= h)
		{
			wxMessageBox(wxString::Format(_("Bad x or y position! Require: 0 <= x < %i, 0 <= y < %i"), w, h));
			return;
		}
		if (lt < 0 || lt > 255)
		{
			wxMessageBox(_("Bad tolerance value! Require: 0 <= torlerance <= 255"));
			return;
		}
		int x = int(lx), y = int(ly);
		unsigned char tolerance = (unsigned char)(lt);

		auto color = selected_color->GetColor();
		auto r = color.r;
		auto b = color.b;
		auto g = color.g;
		auto timecode = core.project->Timecodes();
		bool const detect_fade_enabled = detect_fade->GetValue();
		int max_fade_frames = 0;
		if (detect_fade_enabled) {
			try {
				int64_t const anchor_time = timecode.CheckedTimeAtFrame(current_n_frame, agi::vfr::EXACT);
				int64_t const before = int64_t{current_n_frame} - timecode.CheckedFrameAtTime(anchor_time - 2000, agi::vfr::EXACT);
				int64_t const after = int64_t{timecode.CheckedFrameAtTime(anchor_time + 2000, agi::vfr::EXACT)} - current_n_frame;
				max_fade_frames = static_cast<int>(std::clamp<int64_t>(std::max(before, after), 1, 240));
			}
			catch (std::overflow_error const&) {
				wxMessageBox(_("The aligned time is outside the supported range. No subtitles were changed."), _("Align subtitle to video"), wxOK | wxICON_ERROR, this);
				return;
			}
		}

		KeyPointRangeScanRequest request;
		request.frame = current_n_frame;
		request.x = x;
		request.y = y;
		request.r = r;
		request.g = g;
		request.b = b;
		request.tolerance = tolerance;
		request.scan_step = kKeyPointScanStep;
		request.bounds_tolerance = 5;
		request.detect_fade = detect_fade_enabled;
		request.max_fade_frames = max_fade_frames;

		request.clock = &timecode;
		request.detect_blur = detect_blur->GetValue();
		auto line = core.selectionController->GetActiveLine();
		if (!line) {
			wxMessageBox(_("No active subtitle line is selected."));
			return;
		}
		AssDialogueBase original = *line;
		auto revision = core.subsController->GetDocumentRevision();
		auto generation = core.subsController->GetDocumentGeneration();
		auto current = [&] {
			return !closing && !expired && provider == core.project->VideoProvider() && identity.Matches(provider->GetRawVideoIdentity())
				&& revision == core.subsController->GetDocumentRevision() && generation == core.subsController->GetDocumentGeneration()
				&& core.selectionController->GetActiveLine() == line && line->Id == original.Id && line->Row == original.Row
				&& line->Text == original.Text && line->Style == original.Style && line->Start == original.Start && line->End == original.End
				&& line->Layer == original.Layer && line->Margin == original.Margin && line->Comment == original.Comment && line->Effect == original.Effect;
		};
		KeyPointRangeScanResult scan;
		scan_in_progress = true;
		auto reset_scan_state = agi::make_scope_exit([this] {
			scan_in_progress = false;
			if (closing) Close();
		});
		DialogProgress progress(this, _("Align subtitle to video"), _("Scanning for the key point range..."), true);
		std::array stages{from_wx(_("Scanning for the key point range...")), from_wx(_("Calibrating the stroke...")),
			from_wx(_("Checking fade-in...")), from_wx(_("Checking fade-out...")), from_wx(_("Measuring defocus..."))};
		auto lease = core.project->AcquireVideoProviderLease();
		if (!lease) return;
		std::exception_ptr error;
		auto source = provider;
		try {
			progress.Run([&](agi::ProgressSink *sink) {
				auto guard = std::move(lease);
				try {
					request.cancelled = [&] { return closing || sink->IsCancelled() || guard.ChangeRequested(); };
					request.stage = [&](int n) {
						sink->SetMessage(stages.at(n - 1));
						sink->SetProgress(n - 1, 5);
					};
					request.progress = [sink](int n, int total) { sink->SetProgress(4LL * total + n, 5LL * total); };
					scan = source->FindKeyPointRange(request);
				}
				catch (...) { error = std::current_exception(); }
			});
			if (error) std::rethrow_exception(error);
		}
		catch (agi::UserCancelException const&) { return; }
		catch (agi::Exception const& e) { wxMessageBox(to_wx(e.GetMessage())); return; }
		catch (std::exception const& e) {
			wxMessageBox(to_wx(e.what()));
			return;
		}
		if (scan.status == KeyPointRangeScanStatus::Cancelled) return;
		if (scan.status == KeyPointRangeScanStatus::FrameUnavailable) {
			wxMessageBox(_("Could not retrieve a CPU-readable frame for key-point alignment."));
			return;
		}
		if (scan.status == KeyPointRangeScanStatus::AnchorMismatch) {
			wxMessageBox(_("Selected position and color are not within tolerance!"));
			return;
		}
		if (scan.status != KeyPointRangeScanStatus::Success) {
			wxMessageBox(_("Could not scan the requested key point range."));
			return;
		}

		auto stale = _("The video, timing or subtitle changed. Reopen Align to Video.");
		if (!current()) {
			wxMessageBox(stale);
			return;
		}
		AssFadeTiming fade_timing;
		try {
			fade_timing = aegisub::align_video_fade::BuildAssFadeTiming(
				timecode,
				scan.left,
				scan.right,
				scan.fade_in_end,
				scan.fade_out_start,
				scan.fade_in_detected,
				scan.fade_out_detected);
		}
		catch (std::overflow_error const&) {
			wxMessageBox(_("The aligned time is outside the supported range. No subtitles were changed."), _("Align subtitle to video"), wxOK | wxICON_ERROR, this);
			return;
		}

		using namespace aegisub::video_analysis;
		auto title = _("Align subtitle to video");
		wxDialog choices(this, -1, title);
		auto layout = new wxBoxSizer(wxVERTICAL);
		auto option = [&](wxString const& label, bool available) {
			auto box = new wxCheckBox(&choices, -1, label);
			box->Enable(available);
			box->SetValue(available);
			layout->Add(box, 0, wxALL, 5);
			return box;
		};
		auto timing = option(wxString::Format(_("Use timing %d–%d ms"), fade_timing.start_ms, fade_timing.end_ms), true);
		bool has_fade = scan.fade_in_detected || scan.fade_out_detected;
		auto fade = option(has_fade ? wxString::Format(_("Use fade (%d ms in, %d ms out)"), fade_timing.fade_in_ms, fade_timing.fade_out_ms) : _("No confirmed fade. Keep existing tags."), has_fade);
		bool has_blur = std::ranges::any_of(scan.blur, [](auto const& sample) { return sample.fit.failure == Failure::None && sample.fit.width > 0; });
		auto blur = option(has_blur ? _("Use measured blur") : _("No confirmed blur. Keep existing tags."), has_blur);
		auto outline = option(_("Blur outline only (create a fill layer)"), has_blur);
		outline->SetValue(false);
		blur->Bind(wxEVT_CHECKBOX, [=](wxCommandEvent&) { outline->Enable(blur->GetValue()); });
		auto preview = new wxSpinCtrl(&choices, -1, {}, wxDefaultPosition, wxDefaultSize, wxSP_ARROW_KEYS, 0, identity.frame_count - 1, current_n_frame);
		layout->Add(new wxStaticText(&choices, -1, _("Preview frame")), 0, wxALL, 5);
		layout->Add(preview, 0, wxALL | wxEXPAND, 5);
		layout->Add(new wxStaticText(&choices, -1, _("Changing the start shifts retained animations with the line.")), 0, wxALL, 5);
		layout->Add(choices.CreateButtonSizer(wxOK | wxCANCEL), 0, wxALL, 5);
		choices.FindWindow(wxID_OK)->SetLabel(_("Preview"));
		choices.SetSizerAndFit(layout);
		std::unique_ptr<SubtitlesProvider> renderer;
		while (choices.ShowModal() == wxID_OK) {
			if (!current()) { wxMessageBox(stale); return; }
			if (!timing->IsChecked() && !fade->IsChecked() && !blur->IsChecked()) {
				wxMessageBox(_("Select at least one result to preview."));
				continue;
			}
			try {
				if (!renderer) {
					renderer = SubtitlesProviderFactory::GetProvider({.background_runner = &progress, .transient_fonts = core.ass->GetTransientFonts()});
					renderer->OnActivated();
					if (!current()) { wxMessageBox(stale); return; }
				}
				int width, height;
				core.ass->GetResolution(ScriptResolutionType::LayoutRes, width, height);
				aegisub::align_video::Options options{.timing = timing->IsChecked(), .fade = fade->IsChecked(), .blur = blur->IsChecked(),
					.outline = outline->IsChecked(), .round = round_fade_times->GetValue(), .scale = BlurScale(renderer->GetDebugName(), height, identity.height)};
				auto layers = options.blur && options.outline
					? aegisub::align_video::OutlineLayers(*core.ass, *line, fade_timing, options.timing)
					: LayerPlan{};
				if (options.blur && options.outline && !layers.fill) {
					wxString affected;
					for (auto [row, layer] : layers.overlapping_rows) affected += wxString::Format(wxS(" #%d (L%d)"), row + 1, layer);
					wxTextEntryDialog choose(this, wxString::Format(_("Automatic placement may collide. Outline layer %d. Enter the fill layer or cancel. Overlapping rows: %s"), original.Layer, affected), title, wxString::Format(wxS("%d"), original.Layer));
					if (choose.ShowModal() != wxID_OK) continue;
					if (!current()) { wxMessageBox(stale); return; }
					long layer;
					if (!choose.GetValue().ToLong(&layer) || layer < original.Layer || layer > INT_MAX) throw _("Invalid fill layer.");
					options.fill_layer = static_cast<int>(layer);
				}
				auto output = aegisub::align_video::Plan(*core.ass, *line, fade_timing, scan.blur, options);
				AssFile copy(*core.ass);
				output.Install(copy, *std::next(copy.Events.begin(), original.Row), nullptr);
				int n = preview->GetValue(), ms = timecode.CheckedTimeAtFrame(n);
				auto raw = provider->GetFrameBgra(n, ms, true);
				if (!raw || raw->data.empty()) throw _("Could not capture the requested video frame.");
				auto image = *raw;
				renderer->LoadSubtitles(&copy, ms, &timecode);
				renderer->DrawSubtitles(image, ms / 1000.);
				wxDialog confirm(this, -1, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
				auto content = new wxBoxSizer(wxVERTICAL);
				auto composite = new ImagePositionPicker(&confirm, GetImage(image), [](auto...) {});
				composite->SetMinSize(wxSize(640, 360));
				content->Add(composite, 1, wxEXPAND);
				content->Add(new wxTextCtrl(&confirm, -1, to_wx(output.text + "\n" + output.fill), wxDefaultPosition, wxSize(-1, 65), wxTE_MULTILINE | wxTE_READONLY), 0, wxEXPAND);
				content->Add(confirm.CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxALL, 6);
				confirm.FindWindow(wxID_OK)->SetLabel(_("Apply"));
				confirm.FindWindow(wxID_CANCEL)->SetLabel(_("Adjust"));
				confirm.SetSizerAndFit(content);
				if (confirm.ShowModal() != wxID_OK) continue;
				if (!current()) { wxMessageBox(stale); return; }
				output.Commit(*core.ass, *line, nullptr, from_wx(_("Align to video by key point")));
				scan_in_progress = false;
				reset_scan_state.release();
				Close();
				return;
			}
			catch (agi::UserCancelException const&) { return; }
			catch (agi::Exception const& e) { wxMessageBox(to_wx(e.GetMessage())); }
			catch (wxString const& message) { wxMessageBox(message); }
			catch (std::string const& message) { wxMessageBox(to_wx(message)); }
			catch (std::exception const& e) {
				if (std::string_view(e.what()) == "animated_alpha") {
					wxMessageBox(_("Animated overall alpha conflicts with Fade. Keep the existing alpha or apply timing alone."));
					continue;
				}
				wxMessageBox(_("Cannot combine the selected results. Deselect the conflicting effect and retry.") + wxS("\n") + to_wx(e.what()));
			}
		}
	}
	void DialogAlignToVideo::update_from_textbox()
	{
		long lx, ly;
		int w = preview_image.GetWidth(), h = preview_image.GetHeight();
		if (!selected_x->GetValue().ToLong(&lx) || !selected_y->GetValue().ToLong(&ly))
			return;

		if (lx < 0 || ly < 0 || lx >= w || ly >= h)
			return;
		int x = int(lx);
		int y = int(ly);
		auto r = preview_image.GetRed(x, y);
		auto g = preview_image.GetGreen(x, y);
		auto b = preview_image.GetBlue(x, y);
		selected_color->SetColor(agi::Color(r, g, b));
	}

	void DialogAlignToVideo::update_from_textbox(wxCommandEvent & evt)
	{
		update_from_textbox();
	}

}


void ShowAlignToVideoDialog(agi::Context * c)
{
	auto& manager = c->GetUI().dialog;
	bool existing = manager->Get<DialogAlignToVideo>() != nullptr;
	if (auto dialog = manager->ShowOnce<DialogAlignToVideo>(c); dialog && !existing) {
		// The manager installs its destroy handlers after construction. Intercept
		// close first while the modal progress loop still owns the scan state.
		dialog->Bind(wxEVT_CLOSE_WINDOW, &DialogAlignToVideo::GuardClose, dialog);
		dialog->Bind(wxEVT_BUTTON, &DialogAlignToVideo::GuardCancel, dialog, wxID_CANCEL);
	}
}
