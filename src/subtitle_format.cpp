// Copyright (c) 2006, Rodrigo Braz Monteiro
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

/// @file subtitle_format.cpp
/// @brief Base class for subtitle format handlers
/// @ingroup subtitle_io
///

#include "subtitle_format.h"

#include "ass_dialogue.h"
#include "ass_file.h"
#include "options.h"
#include "subtitle_fps_choice.h"
#include "subtitle_format_ass.h"
#include "subtitle_format_ebu3264.h"
#include "subtitle_format_encore.h"
#include "subtitle_format_microdvd.h"
#include "subtitle_format_mkv.h"
#include "subtitle_format_srt.h"
#include "subtitle_format_ssa.h"
#include "subtitle_format_transtation.h"
#include "subtitle_format_ttxt.h"
#include "subtitle_format_txt.h"
#include "ui_services.h"

#include <libaegisub/fs.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/string_utils.h>
#include <libaegisub/vfr.h>

#include "translation_service.h"

#include <algorithm>

namespace {
	std::vector<std::unique_ptr<SubtitleFormat>> formats;
}

SubtitleFormat::SubtitleFormat(std::string name)
: name(std::move(name))
{
}

bool SubtitleFormat::CanReadFile(agi::fs::path const& filename, std::string const&) const {
	auto wildcards = GetReadWildcards();
	return any_of(begin(wildcards), end(wildcards),
		[&](std::string const& ext) { return agi::fs::HasExtension(filename, ext); });
}

bool SubtitleFormat::CanWriteFile(agi::fs::path const& filename) const {
	auto wildcards = GetWriteWildcards();
	return any_of(begin(wildcards), end(wildcards),
		[&](std::string const& ext) { return agi::fs::HasExtension(filename, ext); });
}

void SubtitleFormat::WriteFileWithCleanExtradata(AssFile const& src, agi::fs::path const& filename, agi::vfr::Framerate const& fps, std::string const& encoding, std::shared_ptr<agi::SingleChoiceInteractionSink> choice_sink) const {
	std::unique_ptr<AssFile> copy;
	if (!src.Extradata.empty()) {
		copy = std::make_unique<AssFile>(src);
		copy->CleanExtradata();
	}
	WriteFile(copy ? copy.get() : &src, filename, fps, encoding, std::move(choice_sink));
}

bool SubtitleFormat::CanSaveText(AssDialogue const& line) const {
	return line.GetStrippedText() == line.Text;
}

bool SubtitleFormat::CanSaveInPlace(const AssFile *subs) const {
	if (!SupportsInPlaceSave() || !subs->Attachments.empty())
		return false;

	auto def = boost::flyweight<std::string>("Default");
	for (auto const& line : subs->Events) {
		if (line.Comment || line.Style != def || line.Text.get().empty() || line.Layer != 0
			|| !line.Actor.get().empty() || !line.Effect.get().empty()
			|| std::ranges::any_of(line.Margin, [](int margin) { return margin != 0; })
			|| !line.ExtradataIds.get().empty() || !CanSaveText(line))
			return false;
	}

	return true;
}

agi::vfr::Framerate SubtitleFormat::AskForFPS(bool allow_vfr, bool show_smpte, agi::vfr::Framerate const& fps, std::shared_ptr<agi::SingleChoiceInteractionSink> choice_sink) {
	auto model = BuildSubtitleFpsChoiceModel(allow_vfr, show_smpte, fps);
	auto choice = choice_sink ? choice_sink->RequestSingleChoice(BuildSubtitleFpsChoiceRequest(model)) : std::nullopt;
	// optional has_value alone is not enough: a list-based chooser can surface
	// wxNOT_FOUND (-1). Treat out-of-range like cancel rather than throwing in
	// ResolveSubtitleFpsChoiceSelection.
	if (!choice || *choice < 0 || static_cast<size_t>(*choice) >= model.choices.size())
		throw agi::UserCancelException("Frame rate selection cancelled");
	return ResolveSubtitleFpsChoiceSelection(model, *choice, fps);
}

std::string SubtitleFormat::ResolveWriteEncoding(std::string encoding) {
	if (encoding.empty())
		encoding = config::GetStringOptionOrDefault("App/Save Charset", "UTF-8");
	return encoding;
}

void SubtitleFormat::PreparePlainText(AssFile& file, std::string const& newline) {
	StripComments(file);
	RecombineOverlaps(file);
	MergeIdentical(file);
	for (auto& current : file.Events)
		current.StripTags();
	ConvertNewlines(file, newline);
}

void SubtitleFormat::ConvertNewlines(std::string& repl, std::string const& newline, bool mergeLineBreaks) {
	agi::util::strings::replace_all_inplace(repl, "\\h", " ");
	agi::util::strings::ireplace_all_ascii_inplace(repl, "\\n", newline);
	if (mergeLineBreaks) {
		std::string dbl(newline + newline);
		size_t pos = 0;
		while ((pos = repl.find(dbl, pos)) != std::string::npos) {
			agi::util::strings::replace_all_inplace(repl, dbl, newline);
		}
	}
}

void SubtitleFormat::ConvertNewlines(AssFile &file, std::string const& newline, bool mergeLineBreaks) {
	for (auto& current : file.Events) {
		std::string repl = current.Text;
		ConvertNewlines(repl, newline, mergeLineBreaks);
		current.Text = repl;
	}
}

void SubtitleFormat::StripComments(AssFile &file) {
	file.Events.remove_and_dispose_if([](AssDialogue const& diag) {
		return diag.Comment || diag.Text.get().empty();
	}, [](AssDialogue *e) { delete e; });
}

std::string SubtitleFormat::Cue::Text() const {
	std::string text = sources.front()->Text;
	for (size_t i = 1; i < sources.size(); ++i) {
		text += "\\N";
		text += sources[i]->Text.get();
	}
	return text;
}

namespace {
	std::list<SubtitleFormat::Cue> SplitOverlaps(AssFile const& file, bool strip_comments) {
		std::list<SubtitleFormat::Cue> cues;
		for (auto const& line : file.Events) {
			if (strip_comments && (line.Comment || line.Text.get().empty())) {
				continue;
			}
			cues.push_back({.start = line.Start.GetMillisecond(), .end = line.End.GetMillisecond(), .sources = {&line}});
		}
		cues.sort([](auto const& a, auto const& b) { return a.start < b.start; });
		if (cues.empty()) {
			return cues;
		}
		for (auto next = std::next(cues.begin()); next != cues.end();) {
			if (next == cues.begin() || std::prev(next)->end <= next->start) {
				++next;
				continue;
			}
			auto before = std::prev(next) == cues.begin() ? cues.end() : std::prev(next, 2);
			auto previous = std::move(*std::prev(next));
			auto current = std::move(*next);
			next = cues.erase(std::prev(next), std::next(next));
			auto insert = [&](SubtitleFormat::Cue cue) {
				auto pos = std::find_if(next, cues.end(), [&](auto const& other) { return other.start >= cue.start; });
				cues.insert(pos, std::move(cue));
			};
			if (previous.start < current.start) {
				insert({.start = previous.start, .end = current.start, .sources = previous.sources});
			}
			int end = std::min(previous.end, current.end);
			auto sources = current.sources;
			sources.insert(sources.end(), previous.sources.begin(), previous.sources.end());
			insert({.start = current.start, .end = end, .sources = std::move(sources)});
			if (previous.end != current.end) {
				auto& tail = previous.end > current.end ? previous : current;
				tail.start = end;
				insert(std::move(tail));
			}
			next = before == cues.end() ? std::next(cues.begin()) : std::next(before);
		}
		return cues;
	}
}

std::list<SubtitleFormat::Cue> SubtitleFormat::FormattedCues(AssFile const& file) {
	auto cues = SplitOverlaps(file, true);
	for (auto it = cues.begin(); it != cues.end();) {
		auto next = std::next(it);
		if (next != cues.end() && it->end == next->start &&
			std::equal(it->sources.begin(), it->sources.end(), next->sources.begin(), next->sources.end(),
				[](auto x, auto y) { return x->Text == y->Text && x->Style == y->Style; })) {
			it->end = next->end;
			cues.erase(next);
		}
		else {
			++it;
		}
	}
	return cues;
}

void SubtitleFormat::RecombineOverlaps(AssFile &file) {
	AssFile result;
	for (auto const& cue : SplitOverlaps(file, false)) {
		auto line = std::make_unique<AssDialogue>(*cue.sources.back());
		line->Start = cue.start;
		line->End = cue.end;
		if (cue.sources.size() > 1) {
			line->Text = cue.Text();
		}
		result.Events.push_back(*line.release());
	}
	file.Events.swap(result.Events);
}

/// @brief Merge identical lines that follow each other
void SubtitleFormat::MergeIdentical(AssFile &file) {
	if (file.Events.empty()) return;
	auto next = file.Events.begin();
	auto cur = next++;

	for (; next != file.Events.end(); cur = next++) {
		if (cur->End.GetMillisecond() == next->Start.GetMillisecond() && cur->Text == next->Text && cur->Style == next->Style) {
			// Merge timing
			next->Start = cur->Start;

			// Remove duplicate line
			delete &*cur;
		}
	}
}

void SubtitleFormat::LoadFormats() {
	if (formats.empty()) {
		formats.emplace_back(agi::make_unique<AssSubtitleFormat>());
		formats.emplace_back(agi::make_unique<Ebu3264SubtitleFormat>());
		formats.emplace_back(agi::make_unique<EncoreSubtitleFormat>());
		formats.emplace_back(agi::make_unique<MicroDVDSubtitleFormat>());
		formats.emplace_back(agi::make_unique<MKVSubtitleFormat>());
		formats.emplace_back(agi::make_unique<SRTSubtitleFormat>());
		formats.emplace_back(agi::make_unique<SsaSubtitleFormat>());
		formats.emplace_back(agi::make_unique<TTXTSubtitleFormat>());
		formats.emplace_back(agi::make_unique<TXTSubtitleFormat>());
		formats.emplace_back(agi::make_unique<TranStationSubtitleFormat>());
	}
}

void SubtitleFormat::RegisterFormat(std::unique_ptr<SubtitleFormat> format) {
	LoadFormats();
	auto const& name = format->GetName();
	auto duplicate = std::find_if(formats.begin(), formats.end(), [&](std::unique_ptr<SubtitleFormat> const& existing) {
		return existing->GetName() == name;
	});
	if (duplicate == formats.end())
		formats.emplace_back(std::move(format));
	else
		*duplicate = std::move(format);
}

template<class Cont, class Pred>
SubtitleFormat *find_or_throw(Cont &container, Pred pred) {
	auto it = find_if(container.begin(), container.end(), pred);
	if (it == container.end())
		throw UnknownSubtitleFormatError("Subtitle format for extension not found");
	return it->get();
}

const SubtitleFormat *SubtitleFormat::GetReader(agi::fs::path const& filename, std::string const& encoding) {
	LoadFormats();
	return find_or_throw(formats, [&](std::unique_ptr<SubtitleFormat> const& f) {
		return f->CanReadFile(filename, encoding);
	});
}

const SubtitleFormat *SubtitleFormat::GetWriter(agi::fs::path const& filename) {
	LoadFormats();
	return find_or_throw(formats, [&](std::unique_ptr<SubtitleFormat> const& f) {
		return f->CanWriteFile(filename);
	});
}

std::string SubtitleFormat::GetWildcards(int mode) {
	LoadFormats();

	std::vector<std::string> all;
	std::string final;

	for (auto const& format : formats) {
		auto cur = mode == 0 ? format->GetReadWildcards() : format->GetWriteWildcards();
		if (cur.empty()) continue;

		for (auto& str : cur) str.insert(0, "*.");
		all.insert(all.end(), begin(cur), end(cur));
		final += "|" + format->GetName() + " (" + agi::util::strings::join(cur, ",") + ")|" + agi::util::strings::join(cur, ";");
	}

	return _("All Supported Formats") + " (" + agi::util::strings::join(all, ",") + ")|" + agi::util::strings::join(all, ";") + final;
}
