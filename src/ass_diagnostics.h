#pragma once

#include "ass/workspace.h"
#include <wx/string.h>

namespace aegisub::ass {
struct Diagnostic {
	Issue issue;
	bool syntax;
	std::optional<TextSpan> consumed;
	std::vector<Target> targets;
	[[nodiscard]] TextSpan Marker() const;
	bool operator==(Diagnostic const&) const = default;
};

// Collect one event and one source version at a time. Each target may have its own tree.
std::vector<Diagnostic> CollectDiagnostics(std::span<Evaluation const> models);
wxString SourceFragment(std::string_view source, TextSpan span);
wxString Explain(Issue const& issue);
wxString SeverityName(std::string_view severity);
bool ExcludedFromDiagnostics(AssDialogue const& line);
}
