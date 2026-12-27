#pragma once

#include "../draft_history_target.h"
#include "../editing/draft_history.h"
#include "../video_subtitle_preview.h"
#include <libaegisub/signal.h>
#include <wx/dialog.h>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

namespace agi {
struct Context;
}
class wxBoxSizer;
class wxCheckBox;
class wxSizer;

void PositionDraftDialog(wxDialog& dialog, agi::Context *context);

class DraftDialog : public wxDialog, public DraftHistoryTarget {
	wxButton *original = nullptr, *apply = nullptr;
	PreviewLease lease;
	enum class Candidate : std::uint8_t { None,
										  Unchanged,
										  Changed } candidate = Candidate::None;
	bool held = false, closing = false;

	// Record only fields affected by a user action. Samples filled later by a
	// measurement must not be rolled back by undoing an unrelated checkbox.
	struct Parameter {
		std::size_t index;
		wxString text;
		int option = 0;
		bool modified = false;
		void Read(wxWindow *field);
		void Write(wxWindow *field) const;
	};
	using Edit = std::vector<Parameter>;
	aegisub::editing::DraftHistory<Edit> history;
	std::vector<wxWindow *> controls;
	Edit parameters;
	std::optional<Parameter> typing;
	bool restoring = false;
	void FinishTyping();
	void OnEdit(wxCommandEvent& event);
	void OnFocus(wxChildFocusEvent& event);
	void OnKey(wxKeyEvent& event);
	void OnHold(wxMouseEvent& event);
	void OnRelease(wxMouseEvent& event);
	void OnLost(wxMouseCaptureLostEvent& event);
	void OnActivate(wxActivateEvent& event);
	void EndComparison(bool restore);
	void ReleasePreview();
	void Shutdown();
	bool Destroy() override;

	virtual void RequestPreview(bool force) = 0;
	virtual void RestorePreview() = 0;
	virtual void Publish() = 0;
	virtual void StopRequests() = 0;
	virtual void ParametersChanged(wxWindow *) { RequestPreview(false); }

	protected:
	agi::Context *context;
	wxCheckBox *live = nullptr;
	std::vector<agi::signal::Connection> connections;
	DraftDialog(agi::Context *context, wxString const& title);
	~DraftDialog() override;
	void TrackParameters(std::initializer_list<wxWindow *> fields);
	void AddActions(wxSizer& body, wxBoxSizer *buttons = nullptr);
	[[nodiscard]] bool HasPreview() const;
	void CandidateShown(bool changed);
	void DiscardCandidate(bool keep_picture = false);
	void SyncParameters(std::initializer_list<wxWindow *> replaced = {});
	void ResetHistory();
	[[nodiscard]] bool Closing() const { return closing; }

	public:
	bool CanStepHistory(bool forward) const override;
	void StepHistory(bool forward) override;
	wxString HistoryLabel(bool forward) const override;
};
