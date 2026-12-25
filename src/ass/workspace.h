#pragma once
#include "semantics.h"
#include "../ass_style_resolution.h"
#include "../video_frame_diff.h"
#include <stop_token>

class AssFile;
class AssStyle;
class AssDialogue;
namespace aegisub::ass {
[[nodiscard]] StyleValues ReadStyleValues(AssStyle const& style);
struct EventSnapshot {
	int id, start;
	std::string style;
	int event_style;
	// Keep unresolved names too, so adding a definition invalidates its users.
	std::map<std::string, int, std::less<>> resets;
	Snapshot tree;
	Context context;
	bool operator==(EventSnapshot const&) const = default;
	[[nodiscard]] Evaluation At(std::optional<int> video_ms, EvaluateMode mode = EvaluateMode::Full,
		BoundDialogue const* bound = nullptr) const;
	// Resolve a source location using this event style index and the matching target view.
	[[nodiscard]] std::optional<int> StyleDefinitionAt(Evaluation const& line, size_t byte) const;
};
// Playback uses the serialized event clock. The original snapshot stays in memory time.
Evaluation PictureAt(EventSnapshot const& event, std::pair<int, int> output, int video_ms, EvaluateMode mode = EvaluateMode::Full);
struct PicturePoint {
	double x, y, scale_x, scale_y;
};
enum class PictureRank { Anchor, Edge, Inside, Time };
enum class PictureReason { Time, Clipped, Transparent, Vector, Unresolved, Scrolling };
struct PictureMatch {
	PictureRank rank = PictureRank::Time;
	PictureReason reason = PictureReason::Time;
	double distance = 0;
	TextSpan source;
	std::optional<TextSpan> anchor, clip;
	bool inverse = false;
};
PictureMatch RankPicture(Evaluation const& line, PicturePoint point);
// Rows without named resets share their script and event style. Each row
// remains independently usable after its document has been superseded.
struct DocumentRow {
	int id, start, duration, event_style;
	std::string style, effect;
	EventInput input;
	Snapshot tree;
	std::map<std::string, int, std::less<>> resets;
	std::shared_ptr<Context const> base;
	[[nodiscard]] EventSnapshot Event() const;
	[[nodiscard]] Evaluation At(std::optional<int> video_ms) const;
};
struct DocumentSnapshot {
	uint64_t document;
	int64_t revision;
	Target target;
	std::vector<std::pair<std::string, StyleValues>> styles;
	std::vector<int> order;
	Context script;
	std::map<std::string, ass_style_resolution::Target> lookup;
	std::vector<std::shared_ptr<DocumentRow const>> rows;
	[[nodiscard]] std::shared_ptr<DocumentRow const> Find(int id) const;
	// Resolved style ordinal to distinct event ids, in display order.
	std::map<int, std::vector<int>> references;
};
using Document = std::shared_ptr<DocumentSnapshot const>;
struct EventQuery {
	Document source;
	int id;
	Evaluation line;
};
struct FrameObservation : FrameDiff {
	Document source;
	std::string renderer;
	int video_ms;
};
class Workspace {
	Document current;

	public:
	Document Update(AssFile& file, uint64_t document, int64_t revision, Target target, std::stop_token const& stop = {});
	// Synchronous on the owning thread. Recheck Current(result.source) before consuming deferred results.
	[[nodiscard]] std::optional<EventQuery> Query(Document const& source, int id, std::optional<int> video_ms,
		std::stop_token const& stop = {}) const;
	// The host supplies matched background and rendered frames. Neither is retained.
	[[nodiscard]] FrameObservation ObserveFrame(Document const& source, std::string renderer, int video_ms,
		VideoFrame const& background, VideoFrame const& composite) const;
	void Cancel() { current.reset(); }
	[[nodiscard]] bool Current(Document const& result) const { return result && result == current; }
};
// The source slot, effective parameter and trimmed value are different coordinates.
struct LanguageParameter {
	Snapshot tree;
	Target target;
	size_t node;
	TagDefinition const *definition;
	std::optional<TextSpan> source_slot; // Untrimmed byte range including padding, possibly empty.
	size_t parameter_count = 0;
	std::optional<size_t> active_parameter; // Zero-based in Operation::parameters, absent for an empty source slot.
	std::optional<TextSpan> value_span; // A single complete value, never a modifier list or drawing path.
	std::optional<EditorParameter> parameter;
	std::string_view unit;
	TextSpan consumed;
};
struct LanguageHover : LanguageParameter {
	Impact impact;
	std::vector<Write> writes;
	Fields overridden = 0;
	std::optional<Anchor> position, origin;
	std::optional<ClipRectangle> rectangle;
	std::optional<ClipPath> vector_clip;
	[[nodiscard]] bool SameResult(LanguageHover const& other) const {
		return node == other.node && consumed == other.consumed && tree->Source() == other.tree->Source()
			&& (tree == other.tree || tree->text_syntax == other.tree->text_syntax)
			&& definition == other.definition && parameter_count == other.parameter_count && active_parameter == other.active_parameter
			&& position == other.position && impact == other.impact
			&& origin == other.origin && rectangle == other.rectangle && vector_clip == other.vector_clip
			&& writes == other.writes && overridden == other.overridden;
	}
};
// Source queries include the command's backslash. A caret there precedes the command.
enum class HoverPosition { SourceByte, Caret };
std::optional<LanguageParameter> ParameterAt(Evaluation const& line, size_t byte, HoverPosition position = HoverPosition::Caret);
std::optional<LanguageHover> HoverAt(Evaluation const& line, size_t byte, HoverPosition position = HoverPosition::SourceByte);
std::vector<Issue> DiagnosticsAt(Evaluation const& line, size_t byte);
std::span<std::string_view const> ParameterChoices(SyntaxTree const& tree, size_t caret);

struct Completion {
	enum class Kind { Tag, Parameter, Style, Snippet } kind;
	TextSpan replace;
	std::string text;
	size_t caret;
	int style = -1;
	bool operator==(Completion const&) const = default;
};
// Only common edits across all target views. These confer no structured edit rights.
std::vector<Completion> Completions(AssFile& file, AssDialogue const& row, std::span<Evaluation const> models, size_t caret);
[[nodiscard]] bool CheckCompletion(AssFile& file, AssDialogue const& row, std::span<Evaluation const> models, size_t caret, Completion const& choice);

// Share definitions only for this call. Each target resolves its own aliases.
using EventModels = std::vector<EventSnapshot>;
EventModels InspectTargets(AssFile& file, AssDialogue const& row, Snapshot const& tree, std::span<Target const> targets);
std::vector<Context> TargetContexts(EventModels const& events);

// Active buffer overlays can differ from the last published document revision.
EventSnapshot InspectEvent(AssFile& file, AssDialogue const& line, Snapshot tree, Target target);
// Owner-thread only. Discard before the file or its style definitions change.
class EventCapture {
	ass_style_resolution::StyleResolutionGraph graph;
	Context script;
	bool mod_script;
	std::vector<std::optional<StyleValues>> styles;
	StyleValues const& Resolve(int row);

public:
	explicit EventCapture(AssFile& file);
	[[nodiscard]] EventModels CaptureTargets(AssDialogue const& row, Snapshot const& tree, std::span<Target const> targets);
	[[nodiscard]] EventSnapshot Capture(AssDialogue const& line, Snapshot tree, Target target, DocumentRow const *previous = nullptr);
	friend class Workspace;
};
}
