#pragma once
#include "../ass_style.h"
#include <boost/flyweight.hpp>
#include "../subtitle_grid_folding.h"
#include "structured_edit.h"
#include "workspace.h"

namespace aegisub::ass {
// Stage a private candidate with the original identity and metadata. When an
// output interval is supplied, evaluate it on the serialized ASS clock.
[[nodiscard]] AssDialogue StageDialogue(AssDialogue const& source, std::string const& text,
	std::optional<std::pair<int, int>> output_ms = {});

// The history owner assigns revision on installation, before notifying observers.
void PublishDialogueText(AssFile& file, AssDialogue& line, std::string const& text, std::string const& label, int& revision, int amend_id = -1);

// PrepareCommit can strip markers from surviving rows. Restore after reinserting
// the original rows, only when history installation failed.
class FoldRollback {
	SubtitleGridFolding view;
	std::vector<std::pair<AssDialogue *, boost::flyweight<std::vector<uint32_t>>>> references;

	public:
	explicit FoldRollback(AssFile& file);
	void Restore(AssFile& file);
};

struct StyleReference {
	int id, line;
	std::string text, style;
	bool comment;
	std::vector<size_t> resets;
	bool operator==(StyleReference const&) const = default;
};
class FontEdit {
	LineVersion version;
	std::vector<Target> targets;
	std::vector<int> selected;
	int index = -1;
	std::vector<std::vector<StyleReference>> references;
	AssStyle original, staged;

	public:
	FontEdit(AssFile& file, LineVersion version, std::vector<Target> targets, std::vector<int> selected, std::string_view font);
	[[nodiscard]] AssStyle const& Original() const { return original; }
	[[nodiscard]] AssStyle const& Proposed() const { return staged; }
	[[nodiscard]] auto const& References(size_t i) const { return references.at(i); }
	[[nodiscard]] bool Includes(StyleReference const& row) const;
	[[nodiscard]] bool Publish(AssFile& file, LineVersion current, std::span<Target const> models, std::span<int const> selection, std::string const& label) const;
};

struct EditConflict {
	int row = -1;
	std::optional<EventSnapshot> saved, live;
};

struct PositionEdits;

// The host supplies the active line, revision, context epoch and selected targets.
// No dialogue pointer survives a confirmation dialog. A failed request poisons the batch.
class EditBatch {
	struct Entry {
		EventModels events;
		std::string text;
	};
	LineVersion version;
	std::vector<Target> targets;
	std::vector<Entry> entries;
	bool failed = false;
	EventModels Capture(EventCapture& capture, AssDialogue const& row, Snapshot const& tree);
	void Append(EventModels events, std::string text);

	public:
	EditBatch(LineVersion version, std::vector<Target> targets);
	PropertyPreview Property(AssFile& file, AssDialogue const& row, Snapshot const& tree, TextSpan text, std::string_view name, std::string_view argument);
	PropertyPreview Property(EventCapture& capture, AssDialogue const& row, Snapshot const& tree, TextSpan text, std::string_view name, std::string_view argument);
	BorderPreview Border(AssFile& file, AssDialogue const& row, Snapshot const& tree, BorderIntent intent, double value);
	BorderPreview Border(EventCapture& capture, AssDialogue const& row, Snapshot const& tree, BorderIntent intent, double value);
	Snapshot BlurTransform(AssFile& file, AssDialogue const& row, Snapshot const& tree, std::string_view values);
	static std::optional<PositionEdits> Positions(AssFile& file, AssDialogue const& row, Snapshot const& tree, size_t caret, LineVersion version, std::vector<Target> targets, PositionRefusal refusal = PositionRefusal::Empty);
	[[nodiscard]] std::string const& Text(size_t i) const { return entries.at(i).text; }
	[[nodiscard]] bool Changed() const;
	[[nodiscard]] std::optional<EditConflict> Publish(AssFile& file, LineVersion current, std::span<Target const> models, std::span<int const> selection, std::string const& label) const;
};
// The host supplies grants and selected targets independently of proposed text.
struct ScalarRequest {
	int line;
	std::string source;
	TextSpan text;
	std::string name, argument;
};
EditBatch PlanScalars(AssFile& file, LineVersion version, std::vector<Target> targets, std::span<int const> selection,
					  std::span<ScalarGrant const> grants, std::span<ScalarRequest const> requests);
struct PositionEdits {
	TextSpan effective, ignored;
	EditBatch keep, adopt;
};
}
