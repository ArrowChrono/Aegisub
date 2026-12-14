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

#include "export_framerate.h"

#include "async_video_provider.h"
#include "compat.h"
#include "export_framerate_file.h"
#include "format.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "project.h"

#include <cmath>
#include <optional>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/panel.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

AssTransformFramerateFilter::AssTransformFramerateFilter()
: AssExportFilter(from_wx(_("Transform Framerate")),
	from_wx(_("Transform subtitle times, including those in override tags, from an input framerate to an output framerate.\n\nThis is useful for converting regular time subtitles to VFRaC time subtitles for hardsubbing.\nIt can also be used to convert subtitles to a different speed video, such as NTSC to PAL speedup.")),
	1000)
{
}

void AssTransformFramerateFilter::ProcessSubs(AssFile *subs, wxWindow *) {
	TransformAssFileFramerateForExport(*subs, source, destination);
}

wxWindow *AssTransformFramerateFilter::GetConfigDialogWindow(wxWindow *parent, agi::Context *c) {
	auto core = c->GetCore();
	auto provider = core.project->VideoProvider();
	auto const& timecodes = core.project->Timecodes();
	auto const& input = provider ? provider->GetFPS() : timecodes;

	wxWindow *base = new wxPanel(parent, -1);

	// Input sizer
	auto InputSizer = new wxBoxSizer(wxHORIZONTAL);
	wxString initialInput;
	auto FromVideo = new wxButton(base,-1,_("From &video"));
	if (input.IsLoaded()) {
		initialInput = fmt_wx("%2.3f", input.FPS());
		FromVideo->Bind(wxEVT_BUTTON, [=](wxCommandEvent&) {
			InputFramerate->SetValue(fmt_wx("%g", c->GetCore().project->Timecodes().FPS()));
		});
	}
	else {
		initialInput = wxS("23.976");
		FromVideo->Enable(false);
	}
	InputFramerate = new wxTextCtrl(base,-1,initialInput);
	InputSizer->Add(InputFramerate, 0, wxEXPAND);
	InputSizer->Add(FromVideo, 0, wxEXPAND | wxLEFT, 5);
	InputSizer->AddStretchSpacer(1);

	// Output sizers
	auto OutputSizerTop = new wxBoxSizer(wxHORIZONTAL);
	auto OutputSizerBottom = new wxBoxSizer(wxHORIZONTAL);
	auto OutputSizer = new wxBoxSizer(wxVERTICAL);

	// Output top line
	auto *RadioOutputVFR = new wxRadioButton(base,-1,_("V&ariable"),wxDefaultPosition,wxDefaultSize,wxRB_GROUP);
	OutputSizerTop->Add(RadioOutputVFR, wxEXPAND);

	// Output bottom line
	RadioOutputCFR = new wxRadioButton(base,-1,_("&Constant: "));
	wxString initialOutput = initialInput;
	if (!timecodes.IsVFR()) {
		RadioOutputVFR->Enable(false);
		RadioOutputCFR->SetValue(true);
	}
	OutputFramerate = new wxTextCtrl(base,-1,initialOutput);
	OutputSizerBottom->Add(RadioOutputCFR, wxEXPAND);
	OutputSizerBottom->Add(OutputFramerate, 0, wxEXPAND | wxLEFT, 5);
	OutputSizerBottom->AddStretchSpacer(1);

	// Reverse checkbox
	Reverse = new wxCheckBox(base,-1,_("&Reverse transformation"));

	// Output final
	OutputSizer->Add(OutputSizerTop,0,wxLEFT,5);
	OutputSizer->Add(OutputSizerBottom,0,wxLEFT,5);

	// Main window
	auto MainSizer = new wxFlexGridSizer(3,2,5,10);
	MainSizer->Add(new wxStaticText(base,-1,_("Input framerate: ")),0,wxEXPAND | wxALIGN_CENTER_VERTICAL,0);
	MainSizer->Add(InputSizer,0,wxEXPAND,0);
	MainSizer->Add(new wxStaticText(base,-1,_("Output: ")),0,wxALIGN_CENTER_VERTICAL,0);
	MainSizer->Add(OutputSizer,0,wxEXPAND,0);
	MainSizer->Add(Reverse,0,wxTOP|wxEXPAND,5);

	// Window
	base->SetSizerAndFit(MainSizer);
	return base;
}

void AssTransformFramerateFilter::LoadSettings(agi::Context *c, AssFile&) {
	auto read_rate = [](wxTextCtrl *control, wxString const& error) {
		double fps = 0;
		if (control->GetValue().ToDouble(&fps) && std::isfinite(fps) && fps > 0 && fps <= 1000) {
			agi::vfr::Framerate rate(fps);
			if (rate.IsLoaded()) return rate;
		}
		control->SetFocus();
		control->SelectAll();
		throw agi::InvalidInputException(from_wx(error));
	};

	// Hardsubbing maps output video frames back to input video timestamps.
	auto input = read_rate(InputFramerate, _("Invalid input framerate."));
	std::optional<agi::vfr::Framerate> constant;
	if (RadioOutputCFR->GetValue())
		constant = read_rate(OutputFramerate, _("Invalid output framerate."));
	auto const& output = constant ? *constant : c->GetCore().project->Timecodes();
	if (!output.IsLoaded())
		throw agi::InvalidInputException(from_wx(_("Variable timecodes are unavailable.")));
	bool const reverse = Reverse->IsChecked();
	source = reverse ? input : output;
	destination = reverse ? output : input;
}
