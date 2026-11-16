#pragma once

#include <fstream>

namespace vl::presentation::controls {
class GuiWindow;
}

namespace aegisub::gacui::smoke {
void RunBodyTextDragGate(vl::presentation::controls::GuiWindow& parent, std::ofstream& report);
}
