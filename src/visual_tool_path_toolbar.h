#pragma once

#include "visual_tool_vector_clip_shared.h"

#include <libaegisub/signal.h>
#include <wx/weakref.h>

#include <functional>

class VisualToolBase;
class wxCommandEvent;
class wxToolBar;

namespace aegisub::path_tools {
using visual_vector_clip::Mode;

enum class Tool : std::uint8_t { Clip,
								 Drawing,
								 Text };

struct ModeCommand {
	char const *id;
	char const *display;
	char const *help = nullptr;
	char const *label = nullptr;
	char const *tooltip = nullptr;
};

struct ModeSpec {
	Mode mode;
	std::span<unsigned char const> icon;
	ModeCommand clip;
	ModeCommand drawing{};
	ModeCommand text{};
	bool separate_workbench_group = false;

	[[nodiscard]] ModeCommand const& For(Tool tool) const {
		return tool == Tool::Clip ? clip : tool == Tool::Drawing ? drawing
																 : text;
	}
};

std::span<ModeSpec const> Modes();

class PathToolbar {
	VisualToolBase& owner;
	Tool tool;
	wxWeakRef<wxToolBar> bar;
	agi::signal::Connection hotkeys;
	std::function<void(wxCommandEvent&)> extra;

	int ButtonId(Mode mode) const;
	void OnTool(wxCommandEvent& event);
	void UpdateTooltips();
	void Sync();

	public:
	PathToolbar(VisualToolBase& owner, Tool tool, std::function<void(wxCommandEvent&)> extra = {});
	~PathToolbar();
	[[nodiscard]] char const *Context() const;
	[[nodiscard]] wxToolBar *Get() const { return bar.get(); }
	int Attach(wxToolBar& toolbar);
	bool Select(int value, Mode& current);
};
}
