#pragma once
#include "dialog_detached_video.h"
#include "geometry/layout_path.h"
#include "geometry/drawing_svg.h"
#include "drawing/document.h"
#include "ass/path_layout.h"
#include "typesetting/path_metrics.h"
#include "visual_tool.h"
#include "visual_tool_vector_clip_shared.h"
#include "draft_history_target.h"
#include "editing/draft_history.h"
#include <wx/timer.h>
#include <wx/weakref.h>
class wxToggleButton;
class wxContextMenuEvent;
class wxChoice;
class wxCheckBox;
class wxButton;
class wxTextCtrl;
class VisualToolPath final : public VisualToolBase, public DraftHistoryTarget {
	friend class GuiTestWxBoundary;
	using Mode = aegisub::visual_vector_clip::Mode;
	using Point = agi::ass::drawing::Point;
	using PathData = agi::ass::drawing::PathData;
	using Handle = aegisub::visual_vector_clip::Node;
	using Change = aegisub::path_layout::Change;
	SavedVisualToolState previous;
	bool drawing_mode, placing_shape = false, pen_drag = false;
	std::optional<Point> pen_handle;
	struct DrawingTarget {
		int id;
		std::string source;
		std::vector<int> selection;
		uint64_t generation;
		int64_t revision;
	};
	std::shared_ptr<DrawingTarget const> drawing_target;
	wxChoice *shape = nullptr;
	wxTextCtrl *corner = nullptr, *sides = nullptr;
	wxChoice *smooth = nullptr, *cap = nullptr, *join = nullptr;
	wxCheckBox *snap = nullptr;
	enum class Grip : uint8_t { None,
								Scale,
								Rotate,
								Radius };
	Grip grip = Grip::None;
	agi::ass::drawing::Rect bounds{};
	std::optional<aegisub::drawing::Shape> primitive;
	bool IsRectangle() const { return primitive && primitive->kind == aegisub::drawing::ShapeKind::Rectangle; }
	aegisub::visual_vector_clip::SnapSettings snap_settings;
	std::optional<aegisub::visual_vector_clip::SnapGuide> snap_guide;
	Point Snap(Point p, std::optional<size_t> append_at = {});
	void RoundRectangle(double radius);
	void PlaceShape();
	[[nodiscard]] bool GeneratesRows() const;
	[[nodiscard]] bool ExtractsClips() const;
	[[nodiscard]] size_t LocalCaret() const;
	wxCheckBox *batch = nullptr;
	wxChoice *svg_source = nullptr;
	bool RetainSource() const;
	void Presets();
	void ProcessGeometry();
	void SvgAction(int command);
	using Svg = std::shared_ptr<aegisub::drawing::SvgDocument const>;
	Svg svg;
	std::shared_ptr<PathData const> original_curves;
	using Operation = aegisub::drawing::Operation;
	std::optional<std::vector<Operation>> combination;
	std::vector<aegisub::drawing::Handle> constraints;
	std::optional<aegisub::drawing::LiveGroup> live_group;
	bool live_motion_pending = false;
	PathData OutputPath();
	std::optional<aegisub::drawing::Preset> custom_shape;
	struct Snapshot {
		std::shared_ptr<PathData const> path;
		wxString source;
		int contour;
		bool reverse;
		std::optional<Point> pen_handle;
		Svg svg;
		std::shared_ptr<PathData const> original_curves;
		std::optional<std::vector<Operation>> combination;
		std::vector<aegisub::drawing::Handle> constraints;
		int output;
		std::optional<aegisub::drawing::Shape> primitive;
		wxString radius;
		std::shared_ptr<DrawingTarget const> target;
	};
	// Keep only values while the other editor owns the canvas. No hidden
	// inspector, document listeners or borrowed subtitle rows survive the switch.
	struct SuspendedDraft {
		Snapshot state;
		aegisub::editing::DraftHistory<Snapshot> history;
		aegisub::visual_vector_clip::NodeSelection selected;
		std::optional<aegisub::drawing::Preset> preset;
		Mode mode;
		PreviewMode preview;
		wxRect inspector;
		uint64_t generation;
		PathData sent;
		int shape = 0, smooth = 0, cap = 0, join = 0, svg_source = 0;
		bool snap = false, batch = false;
		aegisub::visual_vector_clip::SnapSettings snap_settings;
		wxString sides;
		int method = 0, spacing = 0, reference = 0;
		bool all = false, order = false, rotate = false;
		wxString radius, offset, start_offset, gap;
	};
	std::unique_ptr<SuspendedDraft> origin;
	void SwitchEditor(std::optional<aegisub::drawing::ReferenceCopy> copy);
	void ResumeDraft(SuspendedDraft state);
	aegisub::editing::DraftHistory<Snapshot> history;
	std::optional<Snapshot> gesture;
	Snapshot CaptureDraft() const;
	void RestoreDraft(Snapshot state);
	void RecordEdit(Snapshot state);
	PathData path, before;
	aegisub::visual_vector_clip::NodeSelection selected, selection_start;
	std::optional<Handle> pressed;
	struct SplitPreview {
		int line_id;
		aegisub::path_layout::Inspection info;
		aegisub::path_layout::MeasuredRun original, fitted;
		double target = 0;
	};
	std::optional<SplitPreview> split_preview;
	std::vector<Change> changes;
	std::vector<Point> anchors;
	bool waiting_for_preview = false;
	std::shared_ptr<int> lifetime = std::make_shared<int>();
	wxDialog *panel = nullptr;
	wxChoice *method = nullptr, *contour = nullptr, *units = nullptr, *spacing = nullptr, *reference = nullptr;
	wxCheckBox *rotate = nullptr, *order = nullptr, *link = nullptr, *all = nullptr;
	wxTextCtrl *radius = nullptr, *offset = nullptr, *start_offset = nullptr, *gap = nullptr;
	wxButton *apply = nullptr, *clear = nullptr, *retarget = nullptr;
	wxToggleButton *closed = nullptr, *invert = nullptr;
	wxTextCtrl *status = nullptr;
	wxWeakRef<wxToolBar> tools;
	wxTimer timer;
	Mode mode = Mode::Line;
	bool reverse = false, box = false, additive_box = false, ending = false, publishing = false;
	int64_t revision = -1;
	uint64_t generation = 0;
	wxString source;
	void OnGeometryLinkingChanged() override;
	void DoRefresh() override;
	bool ShouldRefreshOnAnyExternalCommit() const override { return true; }
	bool RefreshPath(int choice = -1);
	void SetStatus(wxString const& report);
	bool Preview();
	std::vector<Change> Compute(wxString& report);
	void Apply();
	void Exit();
	void Import(int action);
	void OnPathAction(wxCommandEvent&);
	void OnSubTool(wxCommandEvent&);
	void OnCanvasKeyDown(wxKeyEvent&);
	void UpdateTooltips();
	void OnContextMenu(wxContextMenuEvent&);
	std::optional<aegisub::path_layout::Hit> SegmentAt(Vector2D pointer) const;
	void EditSegment(aegisub::path_layout::Hit const& hit, Mode operation);
	void RemovePoint(size_t i, int point);
	std::vector<aegisub::visual_vector_clip::Feature> Features() const;
	void Start();
	void Update(bool final);
	void UpdateGesture(bool final);
	bool InterruptGesture(bool release_capture) override;

	public:
	VisualToolPath(VideoDisplay *, agi::Context *, bool drawing = false);
	std::string GetHotkeyContext() const override { return drawing_mode ? "Vector Drawing" : "Text on Path"; }
	[[nodiscard]] bool IsDrawing() const { return drawing_mode; }
	~VisualToolPath() override;
	SavedVisualToolState Previous() const { return previous; }
	void Focus();
	bool ReturnToSource();
	void LoadReference(aegisub::drawing::ReferenceCopy copy, bool excluded = false);
	wxStockCursor GetIdleCursor() const override { return mode == Mode::Drag ? wxCURSOR_ARROW : wxCURSOR_CROSS; }
	bool HasDraftFocus();
	DraftHistoryTarget *FocusedDraftHistory() override;
	wxString HistoryLabel(bool forward) const override;
	bool CanStepHistory(bool forward) const override;
	void StepHistory(bool forward) override;
	static char const *ModeCommand(Mode mode, bool drawing);
	void DeleteSelection();
	void SetToolbar(wxToolBar *) override;
	bool SetSubMode(int) override;
	int GetSubMode() const override { return static_cast<int>(mode); }
	void OnMouseEvent(wxMouseEvent&) override;
	bool OnKeyDown(wxKeyEvent&) override;
	bool SupportsPreview() const override { return drawing_mode; }
	void PreviewChanged() override { Preview(); }
	void DrawOverlay(VideoOverlayDrawContext&) override;
};
