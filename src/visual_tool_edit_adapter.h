// Copyright (c) 2011, 2013, Thomas Goyne <plorkyeran@aegisub.org>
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

#pragma once

#include "visual_edit_controller.h"
#include "visual_tool.h"

#include <unordered_map>
#include <utility>

class VisualToolEditAdapter : public VisualToolBase {
	friend class GuiTestWxBoundary;
	std::unordered_map<int, AssDialogue *> lines;
	bool synchronizing_selection = false;
	bool initialized = false;

	void RetireDerivedSubtitleRowBorrows() noexcept override;
	std::pair<std::set<int>, std::optional<int>> ReadLiveSelection() const;
	void SynchronizeSelection();
	void ApplyResult(aegisub::visual_edit::Result const& result, wxString message = {}, bool focus = true);
	void FinishCurrentInteraction();
	std::optional<std::vector<VisualTextEdit>> PlanOverrides(std::span<aegisub::visual_edit::OverrideEdit const> edits);
	void OnFrameChanged() override;
	void OnFileChanged() override;
	void OnFileChanged(int type, AssDialogue const *changed) override;
	void OnLineChanged() override;
	void OnCoordinateSystemsChanged() override;
	void OnDisplayAreaChanged() override;
	bool ShouldRefreshOnAnyExternalCommit() const override { return true; }

	protected:
	aegisub::visual_edit::Controller controller;
	VisualToolEditAdapter(VideoDisplay *parent, agi::Context *context, aegisub::visual_edit::Mode mode);
	virtual void UpdateToolbar() {}
	void ToggleMovePosition();
	void OnMouseCaptureLost(wxMouseCaptureLostEvent&) override;

	public:
	void OnMouseEvent(wxMouseEvent& event) override;
	void Draw() override;
	bool SupportsOverlayContext() const override { return true; }
	void DrawOverlay(VideoOverlayDrawContext& context) override;
	std::shared_ptr<const VisualToolRenderSnapshot> CaptureRenderSnapshot(
		std::shared_ptr<const VisualToolRenderContext> const& context) const override;
};
