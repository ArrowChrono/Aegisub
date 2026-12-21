// Copyright (c) 2011, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "ass_karaoke.h"

#include "ass/karaoke.h"
#include "ass_dialogue.h"

#include <libaegisub/format.h>
#include <libaegisub/string_utils.h>

#include <stdexcept>
#include <utility>

namespace {
int CheckedTime(std::int64_t ms) {
	if (!std::in_range<int>(ms)) {
		throw std::overflow_error("Karaoke time is outside the supported range");
	}
	return static_cast<int>(ms);
}
}

std::string AssKaraoke::Syllable::GetText(bool k_tag) const {
	std::string ret;

	if (k_tag) {
		int duration_cs = duration < 0 ? duration / 10 : static_cast<int>((duration + 5LL) / 10);
		if (explicit_start)
			ret = agi::format("{\\kt%d%s%d}", explicit_start_cs, tag_type, duration_cs);
		else
			ret = agi::format("{%s%d}", tag_type, duration_cs);
	}

	size_t idx = 0;
	for (auto const& ovr : ovr_tags) {
		ret.append(text, idx, ovr.first - idx);
		ret.append(ovr.second);
		idx = ovr.first;
	}
	ret.append(text, idx);
	return ret;
}

AssKaraoke::AssKaraoke(const AssDialogue *line, bool auto_split, bool normalize) {
	if (line) SetLine(line, auto_split, normalize);
}

void AssKaraoke::SetLine(const AssDialogue *line, bool auto_split, bool normalize) {
	auto parsed = ParseSyllables(*line);
	int start = line->Start;
	int end = line->End;

	// Check before normalization can clip a gap or overlap out of sight.
	bool contiguous = true;
	long long expected_start = start;
	for (auto const& syl : parsed) {
		if (syl.duration < 0 || syl.start_time != expected_start) {
			contiguous = false;
			break;
		}
		expected_start = static_cast<long long>(syl.start_time) + syl.duration;
	}

	// Preserve discontinuous rows in the split editor. Exporters can request normalization.
	if (normalize && (contiguous || !auto_split)) {
		auto& last = parsed.back();
		int last_end = last.start_time + last.duration;
		if (last_end < end) {
			last.duration = CheckedTime(std::int64_t{end} - last.start_time);
		}
		else if (last_end > end) {
			for (auto& syl : parsed) {
				if (syl.start_time > end) {
					syl.start_time = end;
					syl.UpdateExplicitStart(start);
					syl.duration = 0;
				}
				else if (syl.start_time + syl.duration > end) {
					syl.duration = CheckedTime(std::int64_t{end} - syl.start_time);
				}
			}
		}
	}
	syls = std::move(parsed);
	continuous = contiguous;
	line_start = start;
	line_end = end;

	// Add karaoke splits at each space
	if (auto_split && continuous && syls.size() == 1) {
		size_t pos;
		no_announce = true;
		while ((pos = agi::util::strings::find(syls.back().text, ' ')) != agi::util::strings::npos)
			AddSplit(syls.size() - 1, pos + 1);
		no_announce = false;
	}

	pending_changes = false;
	AnnounceSyllablesChanged();
}

std::vector<AssKaraoke::Syllable> AssKaraoke::ParseSyllables(AssDialogue const& line) {
	using namespace aegisub::ass;
	std::vector<Syllable> parsed;
	Syllable syl{};
	syl.start_time = line.Start;
	syl.tag_type = "\\k";
	int end_ms = 0;
	for (auto const& block : line.ParseTags()) {
		if (block->GetType() == AssBlockType::PLAIN) {
			syl.text.append(block->GetText());
			continue;
		}
		if (block->GetType() != AssBlockType::OVERRIDE) {
			// Comments and drawings survive writeback without entering the lyric text.
			syl.ovr_tags[syl.text.size()].append(block->GetText());
			continue;
		}

		auto const& overrides = static_cast<AssDialogueBlockOverride const&>(*block);
		bool in_tag = false;
		auto close = [&] {
			if (in_tag) {
				syl.ovr_tags[syl.text.size()].push_back('}');
				in_tag = false;
			}
		};
		for (auto const& tag : overrides.Tags) {
			auto role = tag.IsValid() && !tag.Params.empty() ? tag.Params.front().classification : AssParameterClass::NORMAL;
			if (role != AssParameterClass::KARAOKE_START && role != AssParameterClass::KARAOKE) {
				auto& text = syl.ovr_tags[syl.text.size()];
				if (!in_tag) {
					text.push_back('{');
				}
				in_tag = true;
				text.append(static_cast<std::string>(tag));
				continue;
			}
			close();
			// Empty zero-duration syllables carry an explicit start into the next duration.
			bool split = syl.duration > 0 || !syl.text.empty();
			if (split) {
				parsed.push_back(syl);
				syl.text.clear();
				syl.ovr_tags.clear();
			}
			int value = tag.Params.front().Get(0);
			bool absolute = role == AssParameterClass::KARAOKE_START;
			auto interval = AdvanceKaraoke(end_ms, value * 10LL, absolute);
			auto origin = static_cast<int>(line.Start);
			syl.start_time = CheckedTime(origin + interval.start_ms);
			syl.duration = CheckedTime(interval.end_ms - interval.start_ms);
			end_ms = CheckedTime(interval.end_ms);
			CheckedTime(origin + interval.end_ms);
			if (absolute) {
				syl.explicit_start = true;
				syl.explicit_start_cs = value;
			}
			else {
				syl.tag_type = IsKaraokeSweep(std::string_view(tag.Name).substr(1)) ? "\\kf" : tag.Name;
				if (split) {
					syl.explicit_start = false;
					syl.explicit_start_cs = 0;
				}
			}
		}
		close();
	}
	parsed.push_back(std::move(syl));
	return parsed;
}

std::string AssKaraoke::GetText() const {
	std::string text;
	text.reserve(size() * 10);

	for (auto const& syl : syls)
		text.append(syl.GetText(true));

	return text;
}

std::string AssKaraoke::GetTagType() const {
	return begin()->tag_type;
}

void AssKaraoke::SetTagType(std::string const& new_type) {
	if (!continuous) return;
	pending_changes = true;
	for (auto& syl : syls)
		syl.tag_type = new_type;
}

void AssKaraoke::AddSplit(size_t syl_idx, size_t pos) {
	if (!continuous) return;
	syls.insert(syls.begin() + syl_idx + 1, Syllable());
	Syllable &syl = syls[syl_idx];
	Syllable &new_syl = syls[syl_idx + 1];

	// If the syl is empty or the user is adding a syllable past the last
	// character then pos will be out of bounds. Doing this is a bit goofy,
	// but it's sometimes required for complex karaoke scripts
	if (pos < syl.text.size()) {
		new_syl.text = syl.text.substr(pos);
		syl.text = syl.text.substr(0, pos);
	}

	if (new_syl.text.empty())
		new_syl.duration = 0;
	else if (syl.text.empty()) {
		new_syl.duration = syl.duration;
		syl.duration = 0;
	}
	else {
		new_syl.duration = (syl.duration * new_syl.text.size() / (syl.text.size() + new_syl.text.size()) + 5) / 10 * 10;
		syl.duration -= new_syl.duration;
	}

	assert(syl.duration >= 0);

	new_syl.start_time = syl.start_time + syl.duration;
	new_syl.tag_type = syl.tag_type;

	// Move all override tags after the split to the new syllable and fix the indices
	size_t text_len = syl.text.size();
	for (auto it = syl.ovr_tags.begin(); it != syl.ovr_tags.end(); ) {
		if (it->first < text_len)
			++it;
		else {
			new_syl.ovr_tags[it->first - text_len] = it->second;
			syl.ovr_tags.erase(it++);
		}
	}

	if (!no_announce) {
		pending_changes = true;
		AnnounceSyllablesChanged();
	}
}

void AssKaraoke::RemoveSplit(size_t syl_idx) {
	// Don't allow removing the first syllable
	if (!continuous || syl_idx == 0) return;

	Syllable &syl = syls[syl_idx];
	Syllable &prev = syls[syl_idx - 1];

	prev.duration += syl.duration;
	for (auto const& tag : syl.ovr_tags)
		prev.ovr_tags[tag.first + prev.text.size()] = tag.second;
	prev.text.append(syl.text);

	syls.erase(syls.begin() + syl_idx);

	if (!no_announce) {
		pending_changes = true;
		AnnounceSyllablesChanged();
	}
}

void AssKaraoke::SetStartTime(size_t syl_idx, int time) {
	// Don't allow moving the first syllable
	if (!continuous || syl_idx == 0) return;

	Syllable &syl = syls[syl_idx];
	Syllable &prev = syls[syl_idx - 1];

	time = agi::Time(time);
	assert(time >= prev.start_time);
	assert(time <= syl.start_time + syl.duration);

	int delta = time - syl.start_time;
	if (!delta) return;
	pending_changes = true;
	syl.start_time = time;
	syl.UpdateExplicitStart(line_start);
	syl.duration -= delta;
	prev.duration += delta;
}

void AssKaraoke::SetLineTimes(int start_time, int end_time) {
	if (!continuous) return;
	start_time = agi::Time(start_time);
	end_time = agi::Time(end_time);
	assert(end_time >= start_time);
	pending_changes = true;
	line_start = start_time;
	line_end = end_time;

	size_t idx = 0;
	// Chop off any portion of syllables starting before the new start_time
	do {
		int delta = start_time - syls[idx].start_time;
		syls[idx].start_time = start_time;
		syls[idx].duration = std::max(0, syls[idx].duration - delta);
	} while (++idx < syls.size() && syls[idx].start_time < start_time);

	// And truncate any syllables ending after the new end_time
	idx = syls.size() - 1;
	while (syls[idx].start_time > end_time) {
		syls[idx].start_time = end_time;
		syls[idx].duration = 0;
		--idx;
	}
	syls[idx].duration = end_time - syls[idx].start_time;

	for (auto& syl : syls)
		syl.UpdateExplicitStart(start_time);
}
