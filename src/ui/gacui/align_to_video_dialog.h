#pragma once

#include <GacUI.h>
#include <libaegisub/color.h>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

struct VideoFrame;

namespace aegisub::gacui {
class ColorPickerDialog;
class SceneChangeProgressDialog;
struct AlignToVideoParameters {
	int x = 0, y = 0, tolerance = 0;
	agi::Color color{255, 255, 255};
	bool detect_fade = false, round_fade_times = false;
};
class AlignToVideoDialog {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	AlignToVideoDialog(std::shared_ptr<VideoFrame> preview,
					   std::function<bool(AlignToVideoParameters const&)> accept,
					   std::function<void()> closed, std::function<void(std::exception_ptr)> report);
	~AlignToVideoDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	void SetScanning(bool scanning);
	void Finish(std::string const& error);
	void Close();
	[[nodiscard]] bool IsOpen() const;
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string_view name) const;
	[[nodiscard]] vl::presentation::compositions::GuiGraphicsComposition *GetPreviewComposition() const;
	[[nodiscard]] ColorPickerDialog *GetColorDialog() const;
	[[nodiscard]] SceneChangeProgressDialog *GetScanProgressDialog() const;
};
}
