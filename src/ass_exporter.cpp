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

/// @file ass_exporter.cpp
/// @brief Overall set-up and management of export operations
/// @ingroup export
///

#include "ass_exporter.h"

#include "ass_export_filter.h"
#include "ass_file.h"
#include "auto4_base.h"
#include "compat.h"
#include "frame_main.h"
#include "options.h"
#include "subs_controller.h"
#include "include/aegisub/context.h"
#include "include/aegisub/context_ui.h"
#include "project.h"
#include "subtitle_format.h"

#include <libaegisub/split.h>

#include <algorithm>
#include <wx/sizer.h>

AssExporter *AssExporter::active = nullptr;

AssExporter::AssExporter(agi::Context *c) : c(c) {
	for (auto& filter : *AssExportFilterChain::GetFilterList())
		entries.push_back({.filter = &filter});

	// Keep the first occurrence of each installed filter. The unselected
	// suffix stays in registry priority order.
	auto next = entries.begin();
	for (auto token : agi::Split(c->GetCore().ass->Properties.export_filters, '|')) {
		if (token.empty()) continue;
		auto it = std::ranges::find_if(entries, [&](Entry const& entry) { return entry.filter->GetName() == token; });
		if (it == entries.end())
			unavailable.emplace_back(next - entries.begin(), agi::str(token));
		else if (!it->checked) {
			it->checked = true;
			std::rotate(next, it, it + 1);
			++next;
		}
	}
	active = this;
}

bool AssExporter::DeferExternalChange(agi::Context *context) {
	if (!active) return false;
	active->pending_changes[context] = context->GetUI().frame->GetAsyncUiLifetime();
	return true;
}

AssExporter::~AssExporter() {
	// The dialog and its validators are gone. Release the models before any
	// nested event loop can replace the scripts that own these adapters.
	for (auto& entry : entries)
		entry.filter->ReleaseConfigDialog();
	active = nullptr;
	for (auto const& [context, lifetime] : pending_changes)
		agi::ui::MainAsyncIfAlive(lifetime, [project = context] {
			project->GetCore().subsController->ProcessPendingExternalChange();
		});
	if (config::global_scripts)
		config::global_scripts->ProcessPendingReload();
}

std::string AssExporter::SelectedNames() const {
	std::string names;
	auto append = [&](std::string const& name) {
		if (!names.empty()) names += '|';
		names += name;
	};
	auto missing = unavailable.begin();
	size_t selected = 0;
	for (auto const& entry : entries) {
		if (!entry.checked) continue;
		while (missing != unavailable.end() && missing->first == selected)
			append((missing++)->second);
		append(entry.filter->GetName());
		++selected;
	}
	for (; missing != unavailable.end(); ++missing)
		append(missing->second);
	return names;
}

void AssExporter::DrawSettings(wxWindow *parent, wxSizer *target_sizer) {
	for (auto& entry : entries) {
		auto& filter = *entry.filter;
		// Make sure to construct static box sizer first, so it won't overlap
		// the controls on wxMac.
		auto box = new wxStaticBoxSizer(wxVERTICAL, parent, to_wx(filter.GetName()));
		wxWindow *window = filter.GetConfigDialogWindow(parent, c);
		if (window) {
			box->Add(window, 0, wxEXPAND, 0);
			target_sizer->Add(box, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 5);
			target_sizer->Show(box, false);
			entry.settings = box;
		}
		else {
			delete box;
		}
	}
}

void AssExporter::Export(agi::fs::path const& filename, std::string const& charset, wxWindow *export_dialog) {
	auto *writer = SubtitleFormat::GetWriter(filename);
	auto core = c->GetCore();
	AssFile subs(*core.ass);
	subs.Properties.export_filters = SelectedNames();
	subs.Properties.export_encoding = charset;
	for (auto const& entry : entries)
		if (entry.checked) entry.filter->LoadSettings(c, subs);

	auto export_fps = core.project->Timecodes();

	for (auto const& entry : entries) {
		if (!entry.checked) continue;
		auto *filter = entry.filter;
		filter->ProcessSubs(&subs, export_dialog);
		filter->UpdateExportFramerate(export_fps);
	}

	writer->ExportFile(&subs, filename, export_fps, charset, c->GetSingleChoiceInteractionSink());
	auto& accepted = core.ass->Properties;
	accepted.export_filters.swap(subs.Properties.export_filters);
	accepted.export_encoding.swap(subs.Properties.export_encoding);
	accepted.automation_settings.swap(subs.Properties.automation_settings);
}
