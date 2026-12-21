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

#include "export_framerate_file.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "export_framerate_transform.h"

#include <vector>

namespace {
struct LineTransformer {
	agi::vfr::Framerate const& source;
	agi::vfr::Framerate const& destination;
	AssFramerateTransform times;
	int old_k = 0;
	int new_k = 0;

	void operator()(AssOverrideTag const&, AssOverrideParameter& param) {
		switch (param.classification) {
			case AssParameterClass::RELATIVE_TIME_START: {
				int value = param.Get<int>();
				param.Set(TransformRelativeStartTagTimeForExport(source, destination, times, value));
				break;
			}
			case AssParameterClass::RELATIVE_TIME_END:
				if (int value = param.Get<int>()) {
					param.Set(TransformRelativeEndTagTimeForExport(source, destination, times, value));
				}
				break;
			case AssParameterClass::KARAOKE_START:
				param.Set(TransformKaraokeStartForExport(source, destination, times, param.Get<int>(), old_k, new_k));
				break;
			case AssParameterClass::KARAOKE:
				param.Set(TransformKaraokeDurationForExport(source, destination, times, param.Get<int>(), old_k, new_k));
				break;
			default: break;
		}
	}
};
}

void TransformAssFileFramerateForExport(AssFile& subs,
                                       agi::vfr::Framerate const& source,
                                       agi::vfr::Framerate const& destination) {
	if (!source.IsLoaded() || !destination.IsLoaded()) {
		return;
	}
	struct EventEdit {
		AssDialogue *line;
		int start;
		int end;
		decltype(AssDialogue::Text) text;
	};
	std::vector<EventEdit> edits;
	for (auto& line : subs.Events) {
		LineTransformer transformer{
			.source = source,
			.destination = destination,
			.times = BuildAssFramerateTransform(source, destination, line.Start, line.End)};
		std::string text;
		for (auto const& block : line.ParseTags()) {
			if (block->GetType() == AssBlockType::OVERRIDE) {
				text += "{" + RewriteOverrideParameters(static_cast<AssDialogueBlockOverride&>(*block), std::ref(transformer)) + "}";
			}
			else {
				text += block->GetRawText();
			}
		}
		edits.emplace_back(&line, transformer.times.new_start_ms, transformer.times.new_end_ms, decltype(line.Text){std::move(text)});
	}
	// A late overflow must leave earlier rows at the source frame rate.
	for (auto const& edit : edits) {
		edit.line->Start = edit.start;
		edit.line->End = edit.end;
		edit.line->Text = edit.text;
	}
}
