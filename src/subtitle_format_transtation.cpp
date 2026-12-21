// Copyright (c) 2007, Rodrigo Braz Monteiro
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

#include "subtitle_format_transtation.h"

#include "ass_text_emphasis.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "text_file_writer.h"

#include <libaegisub/ass/smpte.h>
#include <libaegisub/ass/time.h>
#include <libaegisub/character_count.h>
#include <libaegisub/format.h>

TranStationSubtitleFormat::TranStationSubtitleFormat()
: SubtitleFormat("TranStation")
{
}

std::vector<std::string> TranStationSubtitleFormat::GetWriteWildcards() const {
	return {"transtation.txt"};
}

void TranStationSubtitleFormat::WriteFile(const AssFile *src, agi::fs::path const& filename, agi::vfr::Framerate const& vfps, std::string const& encoding, std::shared_ptr<agi::SingleChoiceInteractionSink> choice_sink) const {
	auto fps = AskForFPS(false, true, vfps, choice_sink);

	auto cues = FormattedCues(*src);
	agi::SmpteFormatter ft(fps);
	TextFileWriter file(filename, ResolveWriteEncoding(encoding));
	for (auto it = cues.begin(); it != cues.end(); ++it) {
		auto next = std::next(it);
		file.WriteLineToFile(ConvertLine(*src, *it, fps, ft, next == cues.end() ? -1 : next->start));
		if (next != cues.end()) {
			file.WriteLineToFile("");
		}
	}

	// Every file must end with this line
	file.WriteLineToFile("SUB[");
	file.Close();
}

std::string TranStationSubtitleFormat::ConvertLine(AssFile const& file, Cue const& cue, agi::vfr::Framerate const& fps, agi::SmpteFormatter const& ft, int nextl_start) const {
	// TranStation has one emphasis flag per cue. Only visible italic spans count.
	bool italic = false;
	std::string text;
	for (auto const *source : cue.sources) {
		if (source != cue.sources.front()) {
			text += "\\N";
		}
		aegisub::ass::VisitStyledText(file, *source, [&](auto const& plain, auto const& emphasis) {
			if (!italic && emphasis.italic) {
				italic = agi::RenderedTextCharacterCount(plain, agi::IGNORE_WHITESPACE) != 0;
			}
			text += plain;
		});
	}
	ConvertNewlines(text, "\r\n");
	int valign = 0;
	const char *halign = " "; // default is centered
	const char *type = italic ? "I" : "N";
	if (auto const *style = aegisub::ass_style_resolution::ResolveEventStyle(file, cue.sources.back()->Style.get())) {
		if (style->alignment >= 4) valign = 4;
		if (style->alignment >= 7) valign = 9;
		if (style->alignment == 1 || style->alignment == 4 || style->alignment == 7) halign = "L";
		if (style->alignment == 3 || style->alignment == 6 || style->alignment == 9) halign = "R";
	}

	// Write header
	agi::Time end = cue.end;

	// Subtract one frame if the end time of the current line is equal to the
	// start of next one, since the end timestamp is inclusive and the lines
	// would overlap if left as is.
	if (nextl_start > 0 && end == nextl_start)
		end = fps.TimeAtFrame(fps.FrameAtTime(end, agi::vfr::END) - 1, agi::vfr::END);

	std::string header = agi::format("SUB[%i%s%s %s>%s]\r\n", valign, halign, type, ft.ToSMPTE(cue.start), ft.ToSMPTE(end));
	return header + text;
}
