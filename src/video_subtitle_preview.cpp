#include "video_subtitle_preview.h"
#include "ass/path_layout.h"
#include "ass_dialogue.h"
#include "subtitle_grid_folding.h"

#include <iterator>
#include <utility>

using Result = VideoSubtitlePreview::Result;
using Update = VideoSubtitlePreview::Update;

bool VideoSubtitlePreview::Busy(Request request, bool bypass) const {
	return (lease.owner && lease.owner != request.owner) || (request.interaction && (!bypass || request.interaction != request.owner));
}

void VideoSubtitlePreview::Invalidate() {
	line_row = nullptr;
	changed.clear();
	copy.reset();
	lease.owner = nullptr;
}

Update VideoSubtitlePreview::Release(AssFile const *document, PreviewLease expected) {
	if (!document || !expected.owner || expected != lease) return {.result = Result::Unavailable};
	Invalidate();
	return {.result = Result::Updated, .track = document};
}

Update VideoSubtitlePreview::Interrupt(AssFile const *document, void const *caller) {
	if (kind == Kind::Clip && lease.owner == caller) return {.result = Result::Unchanged};
	return Release(document, lease);
}

Update VideoSubtitlePreview::Install(void const *caller, std::unique_ptr<AssFile> track, Kind type, AssDialogue *line) {
	if (!lease.owner) ++lease.generation;
	lease.owner = caller;
	line_row = line;
	changed.clear();
	copy = std::move(track);
	kind = type;
	return {.result = Result::Updated, .track = copy.get()};
}

Update VideoSubtitlePreview::Replace(Request request, std::unique_ptr<AssFile> track) {
	if (!request.owner || !track || !request.document) return {.result = Result::Unavailable};
	if (Busy(request)) return {.result = Result::Busy};
	return Install(request.owner, std::move(track), Kind::Full);
}

Update VideoSubtitlePreview::Line(Request request, AssDialogue const& line, std::string const& text) {
	if (!request.document || !request.owner || line.Row < 0) return {.result = Result::Unavailable};
	if (Busy(request)) return {.result = Result::Busy};
	if (line_row && line_row->Row == line.Row) {
		if (line_row->Id != line.Id) return {.result = Result::Unavailable};
		if (line_row->Text.get() == text) return {.result = Result::Unchanged};
		line_row->Text = text;
		return {.result = Result::Updated, .track = copy.get(), .rows = {&line_row, 1}};
	}
	auto const& events = request.document->Events;
	auto source = events.begin();
	std::ranges::advance(source, line.Row, events.end());
	if (source == events.end() || source->Id != line.Id) return {.result = Result::Unavailable};
	auto track = LayoutCopy(*request.document, {}, false, false);
	auto& row = *std::next(track->Events.begin(), line.Row);
	row.Text = text;
	return Install(request.owner, std::move(track), Kind::Full, &row);
}

Update VideoSubtitlePreview::Layout(Request request, Changes changes, bool split, bool retain_source, bool bypass) {
	if (!request.document || !request.owner || changes.empty()) return {.result = Result::Unavailable};
	if (Busy(request, bypass)) return {.result = Result::Busy};
	auto const type = bypass ? Kind::Clip : Kind::Layout;
	// Validate structure before mutating rows. A deselected row must get its document text back.
	if (copy && kind == type) {
		auto it = copy->Events.begin();
		auto end = copy->Events.end();
		std::vector<std::pair<AssDialogue *, std::string const *>> edits;
		auto update = [&](std::string const& text) {
			if (it->Text.get() != text) edits.emplace_back(&*it, &text);
			++it;
		};
		size_t index = 0;
		bool stable = true;
		for (auto const& line : request.document->Events) {
			bool const selected = index < changes.size() && line.Id == changes[index].id;
			bool const comment = selected && split ? !retain_source : line.Comment;
			if (it == end || it->Id != line.Id || it->Comment != comment) {
				stable = false;
				break;
			}
			if (!selected) {
				update(line.Text.get());
				continue;
			}
			auto const& change = changes[index++];
			if (!split) {
				update(change.texts.front());
				continue;
			}
			++it;
			int layer = line.Layer;
			for (auto const& text : change.texts) {
				if (it == end || it->Id >= 0 || it->Layer != layer) {
					stable = false;
					break;
				}
				update(text);
				if (change.stack_layers) ++layer;
			}
			if (!stable) break;
		}
		if (stable && it == end && index == changes.size()) {
			if (edits.empty()) return {.result = Result::Unchanged};
			changed.clear();
			changed.reserve(edits.size());
			for (auto [row, text] : edits) {
				row->Text = *text;
				changed.push_back(row);
			}
			return {.result = Result::Updated, .track = copy.get(), .rows = changed};
		}
	}
	return Install(request.owner, LayoutCopy(*request.document, changes, split, retain_source), type);
}

std::unique_ptr<AssFile> VideoSubtitlePreview::LayoutCopy(AssFile const& file, std::span<aegisub::path_layout::Change const> changes, bool split, bool retain_source) {
	auto copy = std::make_unique<AssFile>(file);
	auto it = copy->Events.begin();
	size_t index = 0;
	int row = 0;
	for (auto const& line : file.Events) {
		it->Row = row++;
		it->Id = line.Id;
		auto current = it++;
		if (index == changes.size() || line.Id != changes[index].id) continue;
		auto const& change = changes[index++];
		auto const& output = change.texts;
		if (!split)
			current->Text = output.front();
		else {
			current->Comment = !retain_source;
			int layer = 0;
			for (auto const& text : output) {
				auto generated = std::make_unique<AssDialogue>(line);
				generated->Text = text;
				if (change.stack_layers) generated->Layer += layer++;
				generated->Row = row++;
				generated->Id = -row;
				SubtitleGridFolding::StripMarkers(*copy, *generated);
				copy->Events.insert(it, *generated.release());
			}
		}
	}
	return copy;
}