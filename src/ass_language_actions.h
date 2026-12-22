#pragma once
#include "ass_diagnostics.h"
#include <libaegisub/signal.h>
#include <wx/weakref.h>
#include <functional>

namespace agi {
struct Context;
}
namespace aegisub::ass {
class EditBatch;
struct LineVersion;
}
class SelectionController;
class wxDialog;
class wxMenu;
class wxSizer;
class wxStyledTextCtrl;
class wxWindow;

struct LanguageViewState {
	uint64_t document;
	int64_t revision;
	std::optional<int> video_ms;
};

namespace aegisub::ass {
wxString FieldValue(Fields key, double value);
wxString FieldLabel(Fields key, bool axis = true);
wxString TargetNames(std::vector<Evaluation> const& models);
}

wxString FormatTextHover(std::vector<aegisub::ass::Evaluation> const& models, aegisub::ass::EventModels const& events, size_t pos);
wxString FormatLanguageWrites(aegisub::ass::LanguageHover const& hover);

class AssLanguageActions final : public wxTrackable {
	wxStyledTextCtrl& editor;
	agi::Context *context;
	std::function<bool()> composing, code_mode;
	std::function<void()> reset_view, refresh;
	std::vector<aegisub::ass::Evaluation> language;
	std::vector<aegisub::ass::Diagnostic> diagnostics;
	agi::signal::Signal<> diagnostics_changed, invalidated;
	uint64_t buffer_generation = 0;
	struct StyleNavigation;
	std::unique_ptr<StyleNavigation> navigation;
	uint64_t navigation_epoch = 0;
	void ClearNavigation();
	void InvalidateReferences();
	bool CanBrowseReferences();
	void NavigateStyle(bool back);
	void RememberOrigin(wxWindow *focus);
	void NavigateSource(int id, std::string const& source, int anchor, int caret, bool back);
	void SelectSource(int anchor, int caret);
	std::function<void(int)> open_style;
	std::string event_effect;
	bool event_has_extradata = false;
	AssFile *language_file = nullptr;
	SelectionController *language_selection = nullptr;
	std::function<LanguageViewState()> view_state;
	int buffer_line = -1;
	uint64_t buffer_document = 0;
	uint64_t language_epoch = 0;
	std::vector<agi::signal::Connection> language_connections;
	[[nodiscard]] aegisub::ass::LineVersion EditVersion() const;
	void PublishCandidates(aegisub::ass::EditBatch const& batch, wxString const& label);
	void AddStyleActions(wxMenu& menu, aegisub::ass::EventCapture& capture, aegisub::ass::Evaluation const& model);
	void AddPropertyPreviews(wxMenu& menu);
	void AddTransformPreview(wxMenu& menu);
	void AddSharedFontPreview(wxMenu& menu);
	void AddBorderPreviews(wxMenu& menu);
	wxString PositionActions(aegisub::ass::Diagnostic problem, wxMenu *menu, std::function<bool()> current);
	void AddOutputPreview(wxMenu& menu);
	void AddOutputExport(wxMenu& menu);
	std::function<bool()> ReportExpired(std::function<bool()> guard);

	public:
	AssLanguageActions(wxStyledTextCtrl& editor, agi::Context *context, std::function<bool()> composing, std::function<bool()> code_mode, std::function<void()> reset_view, std::function<void()> refresh);
	~AssLanguageActions();
	bool IsBeingDeleted() const;
	std::string Text() const;
	int Caret() const;
	void Reveal(int pos);
	// The document and selection controller must outlive the bound view.
	void BindLanguageDocument(AssFile& file, SelectionController& selection, std::function<LanguageViewState()> state);
	DEFINE_SIGNAL_ADDERS(diagnostics_changed, AddDiagnosticsListener)
	LanguageViewState LanguageState() const { return view_state(); }
	bool IsComposing() const { return composing(); }
	uint64_t BufferGeneration() const { return buffer_generation; }
	bool HasLanguageSource(uint64_t document, int id, std::string_view source);
	auto const& Diagnostics() const { return diagnostics; }
	void InvalidateLanguageActions();
	void OptionsChanged();
	void BindPlayback(agi::signal::UnscopedConnection seek, agi::signal::UnscopedConnection timecodes);
	bool Bound() const { return language_selection != nullptr; }
	bool SyncBuffer();
	bool SyncEvent(std::string const& effect, bool has_extradata);
	bool IsTemplateLine() const;
	void Analyze(std::string const& source, bool enabled);
	void NotifyDiagnostics() { diagnostics_changed(); }
	auto const& Models() const { return language; }
	std::vector<aegisub::ass::Evaluation> HoverModels(aegisub::ass::EventModels& events) const;
	std::vector<aegisub::ass::Completion> CompletionChoices() const;
	bool Accepts(aegisub::ass::Completion const& choice) const;
	std::function<bool()> LanguageActionGuard(bool edit, bool batch = false);
	void AddNavigationActions(wxMenu& menu);
	void AppendLanguageActions(wxMenu& menu);
	// Without a current-item guard, only check eligibility and return any refusal.
	wxString QuickFix(aegisub::ass::Diagnostic problem, std::function<bool()> current = {});
	void NavigateVideoSource(int id, std::string const& source, aegisub::ass::TextSpan span, wxWindow *focus);
	using Inspect = std::function<void(wxWindow&, std::optional<size_t>)>;
	// Installed by the desktop host. A new candidate replaces the previous observation.
	using VideoComparison = std::function<void(aegisub::ass::EventCapture&, aegisub::ass::Snapshot const&)>;
	using Compare = std::function<VideoComparison(wxDialog&, wxSizer&, size_t)>;
	void SetVideoInspector(Inspect inspect, Compare compare = {}) {
		inspect_video = std::move(inspect);
		compare_video = std::move(compare);
	}
	bool CanInspect() const { return !!inspect_video; }
	void InspectVideo(wxWindow& parent, std::optional<size_t> byte) const {
		if (inspect_video && !IsComposing()) inspect_video(parent, byte);
	}

	private:
	Inspect inspect_video;
	Compare compare_video;

	public:
	void SetStyleOpener(std::function<void(int)> callback) { open_style = std::move(callback); }
};
