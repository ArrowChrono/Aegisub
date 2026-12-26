// Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

#include "include/aegisub/subtitles_provider.h"

#include "subtitles_provider_input.h"
#include "ass_dialogue.h"
#include "ass_time_projection.h"
#include "ass_attachment.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"

#include <string_view>

namespace {
void AppendEvent(std::vector<char>& buffer, AssDialogue const& line, agi::vfr::Framerate const *fps) {
	auto text = SerializeAssDialogueForOutput(line, AssTimeOutputMode::LegacyRounding, fps);
	buffer.insert(buffer.end(), text.begin(), text.end());
	buffer.push_back('\n');
}
}

std::shared_ptr<const std::vector<char>> SubtitlesProvider::SerializedFrameInput(
	std::span<AssDialogueBase const> visible, agi::vfr::Framerate const& fps) const {
	if (!serialized) return {};
	auto frame = std::make_shared<std::vector<char>>(serialized->data(), serialized->data() + events_offset);
	for (auto const& line : visible)
		AppendEvent(*frame, AssDialogue(line), &fps);
	return frame;
}

std::vector<char> const& SubtitlesProvider::SerializeInput(AssFile *subs, int time, agi::vfr::Framerate const *fps) {
	// An in-flight sample or a recently delivered packet can still own the
	// previous bytes. Reuse the allocation only while it is private.
	if (!serialized || serialized.use_count() != 1)
		serialized = std::make_shared<std::vector<char>>();
	events_offset = SerializeSubtitleInput(*subs, time, fps, *serialized);
	return *serialized;
}

size_t SerializeSubtitleInput(AssFile const& file, int time, agi::vfr::Framerate const *fps,
	std::vector<char>& buffer, std::vector<SerializedDialogue> *emitted) {
	if (emitted) emitted->clear();
	buffer.clear();

	auto push_header = [&](std::string_view str) {
		buffer.insert(buffer.end(), str.begin(), str.end());
	};
	auto push_line = [&](std::string const& str) {
		buffer.insert(buffer.end(), str.begin(), str.end());
		buffer.push_back('\n');
	};

	push_header("\xEF\xBB\xBF[Script Info]\n");
	for (auto const& line : file.Info)
		push_line(line.GetEntryData());

	// libass requires PlayRes for all coordinate mapping (\pos, \move, \fs,
	// margins). If only LayoutRes is set, libass falls back to PlayRes=384x288
	// (Gabest default), which causes a preview mismatch with Aegisub's visual
	// tools that use LayoutRes as the effective resolution. Inject synthetic
	// PlayRes headers so libass renders with the correct coordinate space.
	// See libass ass_render.c: init_font_scale() — screen_scale always uses
	// PlayRes; x2scr_pos/y2scr_pos always use PlayRes.
	if (file.GetScriptInfo("PlayResX").empty() && file.GetScriptInfo("PlayResY").empty()) {
		int w = 0, h = 0;
		// Prefer LayoutRes if available, otherwise use effective resolution
		if (file.GetScriptInfoAsInt("LayoutResX") > 0 && file.GetScriptInfoAsInt("LayoutResY") > 0) {
			w = file.GetScriptInfoAsInt("LayoutResX");
			h = file.GetScriptInfoAsInt("LayoutResY");
		}
		else {
			file.GetResolution(ScriptResolutionType::PlayRes, w, h);
		}
		if (w > 0 && h > 0) {
			push_line("PlayResX: " + std::to_string(w));
			push_line("PlayResY: " + std::to_string(h));
		}
	}

	push_header("[V4+ Styles]\n");
	for (auto const& line : file.Styles)
		push_line(line.GetEntryData());

	if (!file.Attachments.empty()) {
		// TODO: some scripts may have a lot of attachments,
		// so ideally we'd want to write only those actually used on the requested video frame,
		// but this would require some pre-parsing of the attached font files with FreeType,
		// which isn't probably trivial.
		push_header("[Fonts]\n");
		for (auto const& attachment : file.Attachments)
			if (attachment.Group() == AssEntryGroup::FONT)
				push_line(attachment.GetEntryData());
	}

	push_header("[Events]\n");
	auto const offset = buffer.size();
	for (auto const& line : file.Events) {
		if (!line.Comment && (time < 0 || IsAssDialogueVisibleAtTimeForOutput(line.Start, line.End, time, AssTimeOutputMode::LegacyRounding, fps))) {
			auto begin = buffer.size();
			AppendEvent(buffer, line, fps);
			if (emitted) {
				auto [start, end] = GetAssDialogueTimesForOutput(line.Start, line.End, AssTimeOutputMode::LegacyRounding, fps);
				emitted->push_back({.id = line.Id, .layer = line.Layer, .start = start, .end = end,
					.begin = begin, .length = buffer.size() - begin - 1});
			}
		}
	}

	return offset;
}
