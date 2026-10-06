#pragma once

#include "gacui_window_capture.h"

#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace aegisub::gacui::smoke {
inline void WriteAllocation(std::ostream& output, vl::presentation::compositions::GuiGraphicsComposition *node, int depth) {
	auto const bounds = node->GetGlobalBounds();
	auto const minimum = node->GetCachedMinSize();
	output << "node\t" << depth << '\t' << node->GetEventuallyVisible() << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\t' << minimum.x << ',' << minimum.y << '\t' << static_cast<int>(node->GetMinSizeLimitation()) << '\n';
	if (auto *control = node->GetAssociatedControl()) {
		auto bytes = vl::wtou8(control->GetText());
		std::string const caption(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()));
		output << "control\t" << std::quoted(caption) << '\t' << control->GetEnabled() << '\t' << node->GetEventuallyVisible() << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n';
	}
	for (vl::vint i = 0; i < node->Children().Count(); ++i)
		WriteAllocation(output, node->Children().Get(i), depth + 1);
}

inline void CaptureAllocation(vl::presentation::controls::GuiWindow& window, std::filesystem::path const& path) {
	CaptureWindow(window, path);
	auto const native = window.GetNativeWindow();
	auto const client = window.GetClientSize();
	auto const physical = native->GetClientSize();
	std::ofstream output(path.parent_path() / (path.stem().string() + "-bounds.tsv"));
	output << "dpi\t" << GetDpiForWindow(vl::presentation::windows::GetWindowsForm(native)->GetWindowHandle()) << "\nclient\t" << client.x << ',' << client.y << "\nnative-client\t" << physical.x.value << ',' << physical.y.value << '\n';
	WriteAllocation(output, window.GetBoundsComposition(), 0);
	if (!output)
		throw std::runtime_error("Could not retain native window allocation evidence");
}
}
