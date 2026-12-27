#pragma once
#include "edit_source.h"
#include "tag_definition.h"
#include "../typesetting/ink.h"

namespace agi {
class BackgroundRunner;
}
namespace aegisub::ass {
[[nodiscard]] std::string PlainMatchSamples(std::string const& text);
[[nodiscard]] std::pair<std::string, std::string> MatchSamples(AssFile& file, int reference, std::optional<int> target,
															   std::set<AssDialogue *> const& selected, std::string source = {});
struct MatchRequest {
	int reference;
	std::vector<int> targets;
	double ratio = 1;
	Fields fields = field::Border | field::Blur | field::Colors | field::Alpha;
	bool new_styles = false;
	std::string from = "H|M|E", to = "H|M|E";
	ink::Canvas storage, output;
	std::int64_t revision = 0;
	std::uint64_t document_generation = 0;
	std::optional<double> pixel_aspect = 1.;
	ink::Axis axis = ink::Axis::Height;
	bool fit_width = false, vertical_margin = false;
	bool apply_inline = false;
	measure::Backend backend = measure::Backend::Libass;
	bool operator==(MatchRequest const&) const = default;
};
class MatchSource {
	protected:
	MatchSource(AssFile& file, MatchRequest const& options);
	MatchRequest request;
	EditScript script;
	std::vector<EditLine> lines;
	std::vector<AssStyle> styles;
	std::shared_ptr<TransientFontSet const> fonts;
	std::uint64_t generation;
	int version = 0;
	void CheckSource(AssFile& file, MatchRequest const& live) const;
};
class SharedStyleMatch : private MatchSource {
	int index;
	AssStyle reference, candidate;
	ink::Environment env;
	std::vector<int> starts, ends;
	size_t overrides = 0;
	std::string report, inline_tags;
	std::map<int, std::string> inline_edits;
	std::optional<std::pair<ink::InkMetrics, ink::InkMetrics>> masks;

	public:
	SharedStyleMatch(AssFile& file, MatchRequest const& options, int target);
	// Uses only owned snapshots. May run on a worker before preview or publication.
	struct MeasurementSession {
		ink::Environment environment;
		std::uint64_t generation = 0;
		int version = 0;
		std::unique_ptr<ink::Meter> meter;
	};
	void Measure(MeasurementSession& session);
	[[nodiscard]] std::string const& InlineTags() const { return inline_tags; }
	[[nodiscard]] auto const& Masks() const { return masks; }
	[[nodiscard]] size_t Total() const { return starts.size(); }
	[[nodiscard]] size_t Overrides() const { return overrides; }
	[[nodiscard]] size_t Visible(int milliseconds) const;
	[[nodiscard]] std::string const& Report() const { return report; }
	[[nodiscard]] bool Changed() const { return !inline_edits.empty() || candidate != styles.at(index); }
	std::unique_ptr<AssFile> Preview(AssFile& file, MatchRequest const& live) const;
	bool Publish(AssFile& file, MatchRequest const& live, std::string const& label) const;
};
class StyleMatchPreview : private MatchSource {
	std::vector<AssStyle> added;
	struct Change {
		size_t index;
		std::string text, style;
	};
	std::vector<Change> changes;
	std::string report;

	public:
	StyleMatchPreview(AssFile& file, MatchRequest const& options, agi::BackgroundRunner *runner = nullptr);
	[[nodiscard]] std::string const& Report() const { return report; }
	[[nodiscard]] bool Changed() const { return !changes.empty(); }
	bool Publish(AssFile& file, MatchRequest const& live, std::string const& label) const;
};
}
