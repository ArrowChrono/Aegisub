#pragma once

#include <exception>
#include <functional>
#include <memory>

namespace vl::presentation::controls {
class GuiWindow;
class GuiControl;
}

namespace aegisub::gacui {

// Native popup over the same spectrum options used by wx and the Skia view.
// The owner and AppRuntime dispatch outlive this adapter.
class AudioSpectrumOptions final {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	AudioSpectrumOptions(vl::presentation::controls::GuiWindow& owner,
						 std::function<void(std::exception_ptr)> report_error);
	~AudioSpectrumOptions();
	AudioSpectrumOptions(AudioSpectrumOptions const&) = delete;
	AudioSpectrumOptions& operator=(AudioSpectrumOptions const&) = delete;
	void Show(vl::presentation::controls::GuiControl *anchor);
};

}
