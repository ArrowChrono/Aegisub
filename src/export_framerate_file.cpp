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

#include <libaegisub/of_type_adaptor.h>

namespace {
struct LineTransformer {
	agi::vfr::Framerate const& source;
	agi::vfr::Framerate const& destination;
	AssFramerateTransform times;
	int old_k = 0;
	int new_k = 0;

	void Transform(AssDialogueBlockOverride& block) {
		for (auto& tag : block.Tags) {
			// Only a pair of zero move times means the whole line. A zero
			// transform end independently means the end of the line.
			auto& params = tag.Params;
			if (tag.Name == "\\move" && params.size() == 6 && params[4].Get<int>(1) == 0 && params[5].Get<int>(1) == 0)
				continue;
			bool const implicit_end = tag.Name == "\\t" && params.size() >= 2 && params[1].Get<int>(1) == 0;
			for (auto& param : params) {
				if (param.omitted || param.empty) continue;
				if (param.GetType() == VariableDataType::BLOCK) {
					Transform(*param.Get<AssDialogueBlockOverride*>());
					continue;
				}
				switch (param.classification) {
					case AssParameterClass::RELATIVE_TIME_START: {
						int value = param.Get<int>();
						if (!value && (tag.Name == "\\fad" || implicit_end))
							break;
						param.Set(TransformRelativeStartTagTimeForExport(source, destination, times, value));
						break;
					}
					case AssParameterClass::RELATIVE_TIME_END:
						if (int value = param.Get<int>())
							param.Set(TransformRelativeEndTagTimeForExport(source, destination, times, value));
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
		}
	}
};
}

void TransformAssFileFramerateForExport(AssFile& subs,
                                       agi::vfr::Framerate const& source,
                                       agi::vfr::Framerate const& destination) {
	if (!source.IsLoaded() || !destination.IsLoaded()) return;
	for (auto& line : subs.Events) {
		LineTransformer transformer{
			.source = source,
			.destination = destination,
			.times = BuildAssFramerateTransform(source, destination, line.Start, line.End)};
		auto blocks = line.ParseTags();
		for (auto block : blocks | agi::of_type<AssDialogueBlockOverride>())
			transformer.Transform(*block);
		line.Start = transformer.times.new_start_ms;
		line.End = transformer.times.new_end_ms;
		line.UpdateText(blocks);
	}
}
