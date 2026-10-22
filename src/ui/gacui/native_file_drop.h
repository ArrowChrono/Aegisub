#ifndef AEGISUB_GACUI_NATIVE_FILE_DROP_H
#define AEGISUB_GACUI_NATIVE_FILE_DROP_H

#include <libaegisub/fs_fwd.h>

#include <exception>
#include <functional>
#include <memory>
#include <vector>

namespace vl::presentation::controls {
class GuiWindow;
}

namespace aegisub::gacui {

class NativeFileDropTarget {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	NativeFileDropTarget(vl::presentation::controls::GuiWindow& window,
						 std::function<void(std::vector<agi::fs::path>)> dropped,
						 std::function<void(std::exception_ptr)> report_error);
	~NativeFileDropTarget();
	NativeFileDropTarget(NativeFileDropTarget const&) = delete;
	NativeFileDropTarget& operator=(NativeFileDropTarget const&) = delete;
};

}

#endif
