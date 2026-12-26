#pragma once
#include "dialog_detached_video.h"
#include "geometry/layout_path.h"
#include "ass/path_layout.h"
#include "typesetting/path_metrics.h"
#include "visual_tool.h"
#include "visual_tool_vector_clip_shared.h"
#include <deque>
#include <wx/timer.h>
#include <wx/weakref.h>
class wxToggleButton;
class wxContextMenuEvent;
class wxChoice;
class wxCheckBox;
class wxButton;
class wxTextCtrl;
class VisualToolPath final : public VisualToolBase {
	using Mode = aegisub::visual_vector_clip::Mode;
	using Point = agi::ass::drawing::Point;
	using PathData = agi::ass::drawing::PathData;
	using Handle = std::pair<size_t, int>;
	using Change = aegisub::path_layout::Change;
	SavedVisualToolState previous;
	struct Snapshot {
		PathData path;
		wxString source;
		int contour;
		bool reverse;
	};
	std::deque<Snapshot> undo, redo;
	std::optional<Snapshot> gesture;
	Snapshot CaptureDraft() const;
	void RestoreDraft(Snapshot state);
	void RecordEdit(Snapshot state);
	PathData path, before;
	std::set<Handle> selected;
	struct SplitPreview {
		int line_id;
		aegisub::path_layout::Inspection info;
		aegisub::path_layout::MeasuredRun original, fitted;
		double target = 0;
	};
	std::optional<SplitPreview> split_preview;
	std::vector<Change> changes;
	std::vector<Point> anchors;
	std::shared_ptr<int> lifetime = std::make_shared<int>();
	wxDialog *panel = nullptr;
	wxChoice *method = nullptr, *contour = nullptr, *units = nullptr, *spacing = nullptr, *reference = nullptr;
	wxCheckBox *rotate = nullptr, *order = nullptr, *link = nullptr, *all = nullptr;
	wxTextCtrl *radius = nullptr, *offset = nullptr, *start_offset = nullptr, *gap = nullptr;
	wxButton *apply = nullptr, *clear = nullptr;
	wxToggleButton *closed = nullptr, *invert = nullptr;
	wxTextCtrl *status = nullptr;
	wxWeakRef<wxToolBar> tools;
	wxTimer timer;
	Mode mode = Mode::Line;
	bool reverse = false, box = false, ending = false, publishing = false;
	int64_t revision = -1;
	uint64_t generation = 0;
	wxString source;
	void OnGeometryLinkingChanged() override;
	void DoRefresh() override;
	bool ShouldRefreshOnAnyExternalCommit() const override { return true; }
	void RefreshPath(int choice = -1);
	void SetStatus(wxString const& report);
	void Preview();
	std::vector<Change> Compute(wxString& report);
	void Apply();
	void Exit();
	void Import(bool body);
	void OnPathAction(wxCommandEvent&);
	void OnSubTool(wxCommandEvent&);
	void OnCanvasKeyDown(wxKeyEvent&);
	void OnContextMenu(wxContextMenuEvent&);
	std::optional<aegisub::path_layout::Hit> SegmentAt(Vector2D pointer) const;
	void EditSegment(aegisub::path_layout::Hit const& hit, Mode operation);
	void RemovePoint(size_t i, int point);
	std::vector<aegisub::visual_vector_clip::Feature> Features() const;
	void Start();
	void Update(bool final);
	void OnMouseCaptureLost(wxMouseCaptureLostEvent&) override;

	public:
	VisualToolPath(VideoDisplay *, agi::Context *);
	~VisualToolPath() override;
	SavedVisualToolState Previous() const { return previous; }
	void Focus();
	bool HasDraftFocus() const;
	bool CanStepHistory(bool forward) const;
	void StepHistory(bool forward);
	void SetToolbar(wxToolBar *) override;
	bool SetSubMode(int) override;
	int GetSubMode() const override { return static_cast<int>(mode); }
	void OnMouseEvent(wxMouseEvent&) override;
	bool OnKeyDown(wxKeyEvent&) override;
	void DrawOverlay(VideoOverlayDrawContext&) override;
};
