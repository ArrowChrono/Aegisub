#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "gacui_owned_io.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "colorspace.h"
#include "options.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/runtime_host.h"
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <filesystem>
#include <chrono>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
void Require(bool value, char const *message) {
	if (!value)
		throw std::runtime_error(message);
}
HWND Handle(GuiWindow& window) { return windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle(); }
void DrainClose(GuiWindow& window) {
	MSG message{};
	auto handle = Handle(window);
	for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
		DispatchMessageW(&message);
	Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Owned color close exceeded finite dispatch bound");
}
void Mouse(OwnedKeyIo& io, wchar_t const *action, Point point) { io.Run(vl::WString(action) + vl::itow(point.x) + L"," + vl::itow(point.y)); }
Point Center(GuiControl *control) {
	auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
	Require(bounds.Width() > 0 && bounds.Height() > 0, "Color control has empty native layout");
	for (auto *parent = control->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
		auto const clip = parent->GetGlobalBounds();
		if (bounds.x1 < clip.x1 || bounds.y1 < clip.y1 || bounds.x2 > clip.x2 || bounds.y2 > clip.y2) {
			std::ofstream trace("color-ancestor-clip.txt");
			trace << "control=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << " ancestor=" << clip.x1 << ',' << clip.y1 << ',' << clip.x2 << ',' << clip.y2 << '\n';
			auto *host = control->GetRelatedControlHost();
			auto *native = host->GetNativeWindow();
			auto size = host->GetClientSize();
			trace << "client=" << size.x << ',' << size.y << " native=" << native->GetClientSize().x.value << ',' << native->GetClientSize().y.value << " dpi=" << GetDpiForWindow(windows::GetWindowsForm(native)->GetWindowHandle()) << '\n';
			for (GuiGraphicsComposition *node = control->GetBoundsComposition(); node; node = node->GetParent()) {
				auto rectangle = node->GetGlobalBounds();
				auto min = node->GetCachedMinSize();
				trace << "bounds=" << rectangle.x1 << ',' << rectangle.y1 << ',' << rectangle.x2 << ',' << rectangle.y2 << " min=" << min.x << ',' << min.y << '\n';
			}
			throw std::runtime_error("Color control is clipped by an ancestor composition");
		}
	}
	return Point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2);
}
void Click(GuiWindow& window, GuiControl *control) {
	window.ForceCalculateSizeImmediately();
	OwnedKeyIo io(window);
	Mouse(io, L"!LeftClick:", Center(control));
}
void Type(ColorPickerDialog& dialog, GuiSinglelineTextBox *field, wchar_t const *text) {
	auto& window = *dialog.GetWindow();
	Click(window, field);
	OwnedKeyIo io(window);
	io.Run(L"!KeyPress:Ctrl+A");
	io.Run(vl::WString(L"!Type:") + text);
}
[[nodiscard]] agi::Color CapturedPixel(char const *path, vl::vint x, vl::vint y) {
	std::ifstream image(path, std::ios::binary);
	BITMAPFILEHEADER file{};
	BITMAPINFOHEADER info{};
	image.read(reinterpret_cast<char *>(&file), sizeof(file));
	image.read(reinterpret_cast<char *>(&info), sizeof(info));
	Require(file.bfType == 0x4D42 && x >= 0 && y >= 0 && info.biWidth > x && info.biHeight < -y && info.biBitCount == 32, "Owned capture is not a complete top-down BGRA image at the requested pixel");
	image.seekg(file.bfOffBits + static_cast<std::streamoff>((y * info.biWidth + x) * 4));
	std::array<unsigned char, 4> pixel{};
	image.read(reinterpret_cast<char *>(pixel.data()), 4);
	Require(static_cast<bool>(image), "Owned capture did not contain the requested pixel");
	return agi::Color(pixel[2], pixel[1], pixel[0]);
}
class OwnedPixels final : public ColorPickerScreenSource {
	GuiWindow& window;

	public:
	int reads = 0, cancels = 0;
	int screen_x = 0, screen_y = 0;
	bool fail = false;
	std::function<void()> before_reply;
	explicit OwnedPixels(GuiWindow& window) : window(window) {}
	std::vector<agi::Color> ReadRegion(int x, int y, int extent) override {
		RequireIsolatedKeyDesktop();
		Require(extent == 7, "Screen sampler changed the wx magnifier region extent");
		screen_x = x;
		screen_y = y;
		++reads;
		if (fail)
			throw std::runtime_error("Owned pixel source unavailable");
		CaptureWindow(window, "owned-source.bmp");
		auto const color = CapturedPixel("owned-source.bmp", 20, 70);
		std::ofstream("sampler-trace.tsv", std::ios::app) << "owned-pixel\t" << color.GetAssStyleFormatted() << '\n';
		if (auto callback = std::move(before_reply))
			callback();
		return std::vector<agi::Color>(static_cast<std::size_t>(extent * extent), color);
	}
	void Cancel() override { ++cancels; }
};
class Smoke {
	std::ofstream report{"color-picker-result.txt"};
	std::string error;
	MainQueue queue{[this](std::exception_ptr const& failure) { try {std::rethrow_exception(failure);} catch(std::exception const& e){error=e.what();} }};
	AppRuntime runtime;
	FakeClipboardService& clipboard;
	GuiWindow *driver = nullptr;
	std::vector<agi::Color> previews;
	bool completed = false;
	void Identity() { Require(GetCurrentController()->ClipboardService() == &clipboard, "Color input bypassed the mandatory process-local clipboard"); }
	void Pass(char const *name) {
		Identity();
		report << "PASS " << name << '\n'
			   << std::flush;
	}
	void Close(ColorPickerDialog& dialog, ColorPickerAction action) {
		Click(*dialog.GetWindow(), dialog.GetButton(action));
		DrainClose(*dialog.GetWindow());
		queue.Flush();
		Require(!dialog.IsOpen() && driver->GetEnabled(), "Color picker close did not restore its modal owner");
	}
	std::unique_ptr<ColorPickerDialog> Dialog(agi::Color seed, std::function<void(std::optional<agi::Color>)> finish, bool alpha_enabled = true) {
		auto result = std::make_unique<ColorPickerDialog>(L"Color Picker", seed, std::move(finish));
		result->SetScreenSource(nullptr);
		result->SetAlphaEnabled(alpha_enabled);
		result->SetPreviewCallback([this](agi::Color color) { previews.push_back(color); });
		result->Show(*driver);
		for (int phase = 0; phase < 2; ++phase) {
			result->GetWindow()->ForceCalculateSizeImmediately();
			FlushOwnedWindowTasks(*result->GetWindow());
			result->GetWindow()->GetGraphicsHost()->RequestRender();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		Require(result->IsOpen() && !driver->GetEnabled(), "Color picker is not an owned native modal");
		return result;
	}
	void Layout(ColorPickerDialog& dialog, char const *scenario, bool alpha_enabled) {
		auto& window = *dialog.GetWindow();
		window.ForceCalculateSizeImmediately();
		FlushOwnedWindowTasks(window);
		window.GetGraphicsHost()->RequestRender();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		CaptureWindow(window, std::string(scenario) + ".bmp");
		std::ofstream trace(std::string(scenario) + "-bounds.tsv");
		auto const client = window.GetClientSize();
		auto const native = window.GetNativeWindow()->GetClientSize();
		trace << "dpi\t" << GetDpiForWindow(Handle(window)) << "\nclient\t" << client.x << ',' << client.y << "\nnative-client\t" << native.x.value << ',' << native.y.value << '\n';
		std::array<Rect, 4> groups{};
		std::array<bool, 4> found{};
		int arrows = 0, preview_count = 0;
		std::function<void(GuiGraphicsComposition *)> inspect = [&](GuiGraphicsComposition *node) {
			if (!node->GetVisible())
				return;
			if (auto *control = node->GetAssociatedControl(); control && control != &window && control->GetBoundsComposition() == node) {
				Center(control);
				auto const bounds = node->GetGlobalBounds();
				trace << "control\t" << vl::wtoa(control->GetText()).Buffer() << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n';
				for (auto *parent = node->GetParent(); parent; parent = parent->GetParent()) {
					auto const clip = parent->GetGlobalBounds();
					trace << "ancestor\t" << clip.x1 << ',' << clip.y1 << ',' << clip.x2 << ',' << clip.y2 << '\n';
				}
				std::array<vl::WString, 4> names{L"Color spectrum", L"RGB color", L"HSL color", L"HSV color"};
				for (std::size_t i = 0; i < names.size(); ++i)
					if (control->GetText() == names[i]) {
						groups[i] = bounds;
						found[i] = true;
					}
				if (control->GetText() == L"▲" || control->GetText() == L"▼") {
					Require(bounds.Width() >= 12 && bounds.Width() <= 18 && bounds.Height() >= 10 && bounds.Height() <= 16, "Spin arrows are stretched or too small for native pointer input");
					++arrows;
				}
				if (dynamic_cast<GuiCustomControl *>(control) && bounds.Width() == 40 && bounds.Height() == 40)
					++preview_count;
			}
			for (auto *child : node->Children())
				inspect(child);
		};
		inspect(window.GetContainerComposition());
		Require(std::ranges::all_of(found, [](bool present) { return present; }), "Picker lost a wx colour group box");
		Require(groups[0].x2 <= groups[1].x1 && groups[1].y2 <= groups[2].y1 && groups[2].x2 <= groups[3].x1, "Picker group boxes are not the wx horizontal/stacked structure");
		auto rect = [](GuiControl *control) { return control->GetBoundsComposition()->GetGlobalBounds(); };
		for (int row = 0; row < 3; ++row) {
			auto const rgb = rect(dialog.GetChannelEditor(ColorPickerSpace::RGB, row));
			auto const paired = rect(row == 0 ? dialog.GetValueEditor() : row == 1 ? dialog.GetHtmlEditor()
																				   : dialog.GetAlphaEditor(true));
			if (row != 2 || alpha_enabled)
				Require(rgb.x2 < paired.x1 && rgb.y1 == paired.y1 && rgb.y2 == paired.y2, "RGB numeric and ASS/HTML/Alpha entries are not paired in three rows");
			auto const hsl = rect(dialog.GetChannelEditor(ColorPickerSpace::HSL, row));
			auto const hsv = rect(dialog.GetChannelEditor(ColorPickerSpace::HSV, row));
			Require(hsl.x2 < hsv.x1 && hsl.y1 == hsv.y1 && hsl.y2 == hsv.y2, "HSL and HSV fields are not side by side");
		}
		auto const spectrum = rect(dialog.GetSpectrumControl());
		auto const slider = rect(dialog.GetSpectrumControl(1));
		Require(spectrum.Width() == 258 && spectrum.Height() == 258 && slider.Width() == 17 && slider.Height() == 258 && slider.x1 - spectrum.x2 == 5, "Fixed spectrum or narrow slider allocation no longer matches wx geometry");
		auto const grid = rect(dialog.GetDropperControl(true));
		auto const recent = rect(dialog.GetRecentControl());
		auto const ok = rect(dialog.GetButton(ColorPickerAction::Accept));
		auto const cancel = rect(dialog.GetButton(ColorPickerAction::Cancel));
		auto const help = rect(dialog.GetButton(ColorPickerAction::Help));
		Require(grid.Width() == 56 && grid.Height() == 56 && recent.Width() == 128 && recent.Height() == 64 && grid.y1 > groups[2].y2 && recent.y2 <= ok.y1 && ok.x2 < cancel.x1 && cancel.x2 < help.x1 && help.x2 == groups[1].x2, "Picker magnifier, recent cells or right-aligned action allocation differs from wx structure");
		Require(preview_count == 1 && arrows == (alpha_enabled ? 20 : 18), "Picker preview or visible spin affordances are missing");
	}
	void Structure() {
		OPT_SET("Tool/Colour Picker/Mode")->SetInt(4);
		auto dialog = Dialog(agi::Color(255, 255, 255, 0), [](auto) {});
		dialog->GetWindow()->SetText(L"Select Color");
		Layout(*dialog, "layout-white-hsv-alpha", true);
		auto step = [&](GuiControl *field, vl::WString symbol) {
			auto const bounds = field->GetBoundsComposition()->GetGlobalBounds();
			GuiButton *button = nullptr;
			std::function<void(GuiGraphicsComposition *)> find = [&](GuiGraphicsComposition *node) {
				if (auto *candidate = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); candidate && candidate->GetBoundsComposition() == node && candidate->GetText() == symbol) {
					auto const arrow = node->GetGlobalBounds();
					if (arrow.x1 >= bounds.x2 && arrow.x1 - bounds.x2 <= 2 && arrow.y1 >= bounds.y1 && arrow.y2 <= bounds.y2)
						button = candidate;
				}
				for (auto *child : node->Children())
					find(child);
			};
			find(dialog->GetWindow()->GetContainerComposition());
			Require(button != nullptr, "Numeric editor lost its adjacent spin arrow");
			Click(*dialog->GetWindow(), button);
		};
		step(dialog->GetChannelEditor(ColorPickerSpace::RGB, 0), L"▼");
		step(dialog->GetAlphaEditor(), L"▲");
		Require(dialog->GetColor() == agi::Color(254, 255, 255, 1), "Compact RGB/alpha spin arrows did not step their paired fields");
		Type(*dialog, dialog->GetHtmlEditor(), L"#4FABE1");
		Type(*dialog, dialog->GetAlphaEditor(), L"128");
		Layout(*dialog, "layout-chosen-alpha", true);
		Close(*dialog, ColorPickerAction::Cancel);
		auto disabled = Dialog(agi::Color(79, 171, 225, 128), [](auto) {}, false);
		disabled->GetWindow()->SetText(L"Select Color");
		Layout(*disabled, "layout-chosen-no-alpha", false);
		Close(*disabled, ColorPickerAction::Cancel);
		Pass("ColorPickerWxStructureAndEveryAncestorAllocation");
	}
	void Channels() {
		int finishes = 0;
		std::optional<agi::Color> accepted;
		auto dialog = Dialog(agi::Color(17, 34, 51, 128), [&](auto color) {++finishes;accepted=color; });
		Require(dialog->GetValueEditor()->GetText() == L"&H332211&" && dialog->GetAlphaEditor(true)->GetText() == L"&H80&", "ASS RGB seed and independent alpha were not separated");
		Type(*dialog, dialog->GetValueEditor(), L"&H0000FF&");
		Require(dialog->GetColor() == agi::Color(255, 0, 0, 128), "Six-digit ASS red edit overwrote independent alpha");
		CaptureWindow(*dialog->GetWindow(), "ass-rgb-independent-alpha.bmp");
		Type(*dialog, dialog->GetValueEditor(), L"&HFFFFFFFF");
		Require(dialog->GetColor() == agi::Color(255, 255, 255, 128), "Legacy high-bit ASS RGB input overwrote independent alpha");
		Type(*dialog, dialog->GetValueEditor(), L"&H80E1B24F");
		Require(dialog->GetColor() == agi::Color(79, 178, 225, 128), "High-bit ASS parser lost a color byte");
		Type(*dialog, dialog->GetHtmlEditor(), L"#4FABE1");
		Require(dialog->GetColor() == agi::Color(79, 171, 225, 128), "HTML RGB order or alpha preservation is wrong");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::RGB, 1), L"256");
		Require(dialog->GetChannelEditor(ColorPickerSpace::RGB, 1)->GetText() == L"256" && !dialog->GetButton(ColorPickerAction::Accept)->GetEnabled() && dialog->GetColor() == agi::Color(79, 25, 225, 128), "Invalid numeric draft was truncated, accepted or replaced the last valid preview");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::RGB, 1), L"169");
		Require(dialog->GetColor() == agi::Color(79, 169, 225, 128), "RGB channel did not update preview");
		OwnedKeyIo channel_io(*dialog->GetWindow());
		channel_io.Run(L"!KeyPress:Up");
		Require(dialog->GetColor() == agi::Color(79, 170, 225, 128), "Native RGB spin key did not increment the selected channel");
		channel_io.Run(L"!KeyPress:Down");
		Require(dialog->GetColor() == agi::Color(79, 169, 225, 128), "Native RGB spin key did not decrement the selected channel");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::HSL, 0), L"174");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::HSL, 1), L"123");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::HSL, 2), L"101");
		unsigned char r, g, b;
		hsl_to_rgb(174, 123, 101, &r, &g, &b);
		std::ofstream("channel-trace.tsv") << "hsl\t" << dialog->GetColor().GetAssStyleFormatted() << '\t' << agi::Color(r, g, b, 128).GetAssStyleFormatted() << '\n';
		CaptureWindow(*dialog->GetWindow(), "channel-draft.bmp");
		Require(dialog->GetColor() == agi::Color(r, g, b, 128), "HSL edit diverged from the shared conversion");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::HSV, 0), L"33");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::HSV, 1), L"211");
		Type(*dialog, dialog->GetChannelEditor(ColorPickerSpace::HSV, 2), L"193");
		hsv_to_rgb(33, 211, 193, &r, &g, &b);
		Require(dialog->GetColor() == agi::Color(r, g, b, 128), "HSV edit diverged from the shared conversion");
		Type(*dialog, dialog->GetAlphaEditor(true), L"&HFF&");
		Require(dialog->GetColor().a == 255, "ASS alpha FF is not transparent");
		Type(*dialog, dialog->GetAlphaEditor(), L"0");
		Require(dialog->GetColor().a == 0, "ASS alpha zero is not opaque");
		auto expected = dialog->GetColor();
		CaptureWindow(*dialog->GetWindow(), "channels.bmp");
		Require(finishes == 0 && !previews.empty() && previews.back() == expected, "Live preview committed before acceptance or was missing");
		Close(*dialog, ColorPickerAction::Accept);
		Require(finishes == 1 && accepted == expected, "Native acceptance did not publish exactly the selected color");
		auto recent = OPT_GET("Tool/Colour Picker/Recent Colours")->GetListColor();
		Require(recent.size() == 32 && recent.front() == expected, "Accepted color did not enter recent swatches");
		Pass("ColorPickerChannelsHexAlphaPreviewAndCommit");
	}
	void Spectra() {
		int finishes = 0;
		auto const initial = agi::Color(74, 123, 201, 64);
		auto dialog = Dialog(initial, [&](auto color) {++finishes;Require(!color,"Cancel published a color"); });
		for (int mode = 0; mode < 5; ++mode) {
			auto& window = *dialog->GetWindow();
			auto *choice = dialog->GetModeControl();
			Click(window, choice);
			auto *popup = choice->GetSubMenu();
			Require(popup && popup->GetOpening(), "Native spectrum mode did not open its owned popup");
			choice->GetContainedListControl()->EnsureItemVisible(mode);
			for (int phase = 0; phase < 2; ++phase) {
				popup->ForceCalculateSizeImmediately();
				FlushOwnedWindowTasks(*popup);
				popup->GetGraphicsHost()->RequestRender();
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			}
			CaptureWindow(*popup, "mode-popup-" + std::to_string(mode) + ".bmp");
			auto *item = choice->GetContainedListControl()->GetArranger()->GetVisibleStyle(mode);
			Require(item != nullptr, "Spectrum mode popup did not realize the requested choice");
			auto const item_bounds = item->GetGlobalBounds();
			OwnedKeyIo popup_io(*popup);
			Mouse(popup_io, L"!LeftClick:", Point((item_bounds.x1 + item_bounds.x2) / 2, (item_bounds.y1 + item_bounds.y2) / 2));
			std::ofstream("mode-trace.tsv", std::ios::app) << mode << '\t' << choice->GetSelectedIndex() << '\t' << popup->GetOpening() << '\t' << item_bounds.x1 << ',' << item_bounds.y1 << ',' << item_bounds.x2 << ',' << item_bounds.y2 << '\n';
			Require(choice->GetSelectedIndex() == mode, "Native spectrum mode did not select its exact owned item");
			DrainClose(*popup);
			FlushOwnedWindowTasks(window);
			Require(!popup->GetOpening(), "Native spectrum mode did not close its owned popup after finite close dispatch");
			static constexpr std::array captions{L"RGB/R", L"RGB/G", L"RGB/B", L"HSL/L", L"HSV/H"};
			Require(choice->GetText() == captions.at(static_cast<std::size_t>(mode)), "Native spectrum choice did not show the exact wx channel caption");
			auto const gradient_capture = "slider-" + std::to_string(mode) + ".bmp";
			CaptureWindow(window, gradient_capture);
			auto const gradient_bounds = dialog->GetSpectrumControl(1)->GetBoundsComposition()->GetGlobalBounds();
			auto gradient_pixel = [&](vl::vint y) {auto const point=window.GetNativeWindow()->Convert(Point((gradient_bounds.x1+gradient_bounds.x2)/2,y));return CapturedPixel(gradient_capture.c_str(),point.x.value,point.y.value); };
			auto const low = gradient_pixel(gradient_bounds.y1 + 2), high = gradient_pixel(gradient_bounds.y2 - 3), middle = gradient_pixel(gradient_bounds.y1 + gradient_bounds.Height() / 3);
			if (mode < 3) {
				std::array<int, 3> bottom{high.r, high.g, high.b}, top{low.r, low.g, low.b}, mid{middle.r, middle.g, middle.b};
				for (int channel = 0; channel < 3; ++channel)
					Require(channel == mode ? top[channel] <= 4 && bottom[channel] >= 250 && mid[channel] >= 80 && mid[channel] <= 90 : top[channel] == 0 && bottom[channel] == 0 && mid[channel] == 0, "RGB slider did not draw the independent pure-channel wx endpoint/gradient");
			}
			else if (mode == 3)
				Require(low.r == low.g && low.g == low.b && low.r <= 4 && high.r == high.g && high.g == high.b && high.r >= 250 && middle.r == middle.g && middle.g == middle.b && middle.r >= 80 && middle.r <= 90, "HSL luminance slider was tinted by current hue/saturation instead of grayscale");
			else
				Require(low.r == 255 && low.g <= 25 && low.b == 0 && high.r == 255 && high.g == 0 && high.b <= 25 && middle.g == 255 && middle.r <= 15 && middle.b <= 15, "HSV hue slider did not draw full-saturation/full-value wx red endpoints and green gradient");
			OwnedKeyIo io(window);
			auto const bounds = dialog->GetSpectrumControl()->GetBoundsComposition()->GetGlobalBounds();
			auto const start = Point(bounds.x1 + 22, bounds.y1 + 31);
			auto const finish = Point(bounds.x2 - 25, bounds.y2 - 42);
			Mouse(io, L"!LeftDown:", start);
			Mouse(io, L"!MouseMove:", finish);
			Mouse(io, L"!LeftUp:", finish);
			auto const color = dialog->GetColor();
			Require(color.a == 64 && color != initial, "Spectrum drag lost alpha or did not change a color");
			Click(window, dialog->GetSpectrumControl(1));
			Require(dialog->GetColor().a == 64, "Spectrum slider lost ASS alpha");
		}
		Click(*dialog->GetWindow(), dialog->GetSpectrumControl(2));
		Require(dialog->GetColor().a > 100 && dialog->GetColor().a < 155, "Alpha slider does not use 0 opaque / 255 transparent");
		CaptureWindow(*dialog->GetWindow(), "spectrum.bmp");
		auto const original_location = dialog->GetWindow()->GetLocation();
		dialog->GetWindow()->SetLocation(NativePoint(original_location.x.value + 17, original_location.y.value + 13));
		auto const saved_location = dialog->GetWindow()->GetLocation();
		Close(*dialog, ColorPickerAction::Cancel);
		Require(finishes == 1 && previews.back() == initial, "Cancel failed to restore initial live preview");
		auto other = Dialog(agi::Color(4, 5, 6, 192), [](auto) {});
		Require(other->GetWindow()->GetLocation() == saved_location, "Color picker did not restore its persisted native location");
		auto const recent_bounds = other->GetRecentControl()->GetBoundsComposition()->GetGlobalBounds();
		OwnedKeyIo recent_io(*other->GetWindow());
		Mouse(recent_io, L"!LeftClick:", Point(recent_bounds.x1 + recent_bounds.Width() / 16, recent_bounds.y1 + recent_bounds.Height() / 8));
		auto expected_recent = OPT_GET("Tool/Colour Picker/Recent Colours")->GetListColor().front();
		expected_recent.a = 192;
		Require(other->GetColor() == expected_recent, "Recent swatch did not select its exact RGB or preserve the current ASS alpha");
		other->SetAlphaEnabled(false);
		Type(*other, other->GetValueEditor(), L"&HFF102030");
		Require(other->GetColor() == agi::Color(48, 32, 16, 192), "Alpha-disabled picker changed the original alpha");
		Close(*other, ColorPickerAction::Cancel);
		Pass("ColorPickerSpectrumModesRecentsAndCancelRestore");
	}
	void Sampling() {
		GuiWindow source(theme::ThemeName::Window);
		source.SetClientSize(Size(120, 120));
		source.SetText(L"Owned pixel source");
		auto background = vl::Ptr(elements::GuiSolidBackgroundElement::Create());
		background->SetColor(Color(42, 131, 219));
		source.GetContainerComposition()->SetOwnedElement(background);
		source.ShowDeactivated();
		FlushOwnedWindowTasks(source);
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		auto pixels = std::make_shared<OwnedPixels>(source);
		auto dialog = Dialog(agi::Color(1, 2, 3, 128), [](auto) {});
		dialog->SetScreenSource(pixels);
		auto& window = *dialog->GetWindow();
		OwnedKeyIo io(window);
		auto const start = Center(dialog->GetDropperControl());
		Mouse(io, L"!LeftDown:", start);
		Mouse(io, L"!MouseMove:", Point(start.x + 12, start.y + 4));
		Mouse(io, L"!LeftUp:", Point(start.x + 12, start.y + 4));
		auto const origin = window.GetNativeWindow()->GetClientBoundsInScreen().LeftTop();
		auto const device = window.GetNativeWindow()->Convert(Point(start.x + 12, start.y + 4));
		auto const root = window.GetBoundsComposition()->GetGlobalBounds();
		auto const roundtrip = window.GetNativeWindow()->Convert(device);
		auto const old_device = window.GetNativeWindow()->Convert(Point(root.x1 + roundtrip.x, root.y1 + roundtrip.y));
		std::ofstream("sampler-geometry.tsv") << "start=" << start.x << ',' << start.y << " actual=" << pixels->screen_x << ',' << pixels->screen_y << " expected=" << origin.x.value + device.x.value << ',' << origin.y.value + device.y.value << " reads=" << pixels->reads << " cancels=" << pixels->cancels << " root=" << root.x1 << ',' << root.y1 << " dpi=" << GetDpiForWindow(Handle(window)) << " previous-path=" << origin.x.value + old_device.x.value << ',' << origin.y.value + old_device.y.value << '\n';
		Require(pixels->screen_x == origin.x.value + device.x.value && pixels->screen_y == origin.y.value + device.y.value, "Screen sampler did not convert the owned native pointer to exact screen pixels");
		Require(pixels->reads >= 2 && pixels->cancels == 1 && dialog->GetColor() == agi::Color(1, 2, 3, 128), "Dropper did not capture owned pixels without premature color mutation");
		Click(window, dialog->GetDropperControl(true));
		Require(dialog->GetColor() == agi::Color(42, 131, 219, 128), "Captured magnifier selection did not preserve alpha and exact owned pixel");
		Mouse(io, L"!LeftDown:", start);
		io.Run(L"!KeyPress:Esc");
		Mouse(io, L"!LeftUp:", start);
		DrainClose(window);
		queue.Flush();
		Require(!dialog->IsOpen() && driver->GetEnabled() && pixels->cancels == 2 && previews.back() == agi::Color(1, 2, 3, 128), "Escape did not cancel the whole modal picker, end sampling and restore its original preview");
		dialog = Dialog(agi::Color(42, 131, 219, 128), [](auto) {});
		dialog->SetScreenSource(pixels);
		auto& retry_window = *dialog->GetWindow();
		OwnedKeyIo retry_io(retry_window);
		auto const retry_start = Center(dialog->GetDropperControl());
		pixels->fail = true;
		Mouse(retry_io, L"!LeftDown:", retry_start);
		Mouse(retry_io, L"!LeftUp:", retry_start);
		Require(pixels->cancels == 3 && dialog->GetColor() == agi::Color(42, 131, 219, 128), "Sampler failure changed color or retained source capture");
		CaptureWindow(retry_window, "sampler-failure.bmp");
		pixels->fail = false;
		Mouse(retry_io, L"!LeftDown:", retry_start);
		auto const hwnd = Handle(retry_window);
		dialog.reset();
		queue.Flush();
		Require(pixels->cancels == 4 && !IsWindow(hwnd) && driver->GetEnabled(), "Destroying an armed picker leaked source, capture or modal ownership");
		std::filesystem::copy_file("owned-source.bmp", "owned-color-source.bmp");
		int late_finishes = 0;
		auto const late_seed = agi::Color(91, 73, 55, 192);
		dialog = Dialog(late_seed, [&](auto color) {++late_finishes;Require(!color,"Reentrant native close published a color"); });
		dialog->SetScreenSource(pixels);
		auto replacement = std::make_shared<OwnedPixels>(source);
		pixels->before_reply = [&] { dialog->SetScreenSource(replacement); };
		Click(*dialog->GetWindow(), dialog->GetDropperControl());
		Click(*dialog->GetWindow(), dialog->GetDropperControl(true));
		Require(dialog->IsOpen() && dialog->GetColor() == late_seed && pixels->cancels == 5 && replacement->reads == 0 && late_finishes == 0, "Retired source published its reentrant late grid into the replacement source");
		replacement->before_reply = [&] { SendMessageW(Handle(*dialog->GetWindow()), WM_CLOSE, 0, 0); };
		OwnedKeyIo late_io(*dialog->GetWindow());
		Mouse(late_io, L"!LeftDown:", Center(dialog->GetDropperControl()));
		queue.Flush();
		Require(!dialog->IsOpen() && driver->GetEnabled() && replacement->cancels == 1 && dialog->GetColor() == late_seed && previews.back() == late_seed && late_finishes == 1, "Owned native close during source read accepted a late reply or failed to restore preview/modal ownership");
		Pass("ColorPickerOwnedSamplingCancellationFailureAndLifetime");
	}
	void Editor() {
		SubtitleDocument document;
		document.Load("unicode.ass");
		SubtitleLoader loader;
		GuiWindow window(theme::ThemeName::Window);
		window.SetClientSize(Size(950, 700));
		auto editor = std::make_unique<EditorWindow>(window, document, loader, nullptr, nullptr, [this](std::exception_ptr const& failure) {try{std::rethrow_exception(failure);}catch(std::exception const& e){error=e.what();} });
		window.ShowDeactivated();
		window.ForceCalculateSizeImmediately();
		auto const original = document.ActiveText();
		auto const revision = document.Revision();
		auto await_picker = [&] {
			auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
			for (int attempt = 0; attempt < 300 && std::chrono::steady_clock::now() < deadline; ++attempt) {
				FlushOwnedWindowTasks(window);
				queue.Flush();
				if (auto *picker = editor->GetColorPickerDialog(); picker && picker->IsOpen())
					return picker;
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			throw std::runtime_error("Inline editor native button did not open picker before its finite deadline");
		};
		Click(window, editor->GetButton(EditorAction::ColorPrimary));
		auto *dialog = await_picker();
		Require(dialog && dialog->IsOpen(), "Inline editor native button did not open picker");
		dialog->SetScreenSource(nullptr);
		Type(*dialog, dialog->GetValueEditor(), L"&HC3B2A1&");
		Type(*dialog, dialog->GetAlphaEditor(true), L"&HFF&");
		Require(document.ActiveText() == original && document.Revision() == revision && !document.CanUndo(), "Inline preview polluted shared document or history");
		auto inline_pixels = std::make_shared<OwnedPixels>(window);
		dialog->SetScreenSource(inline_pixels);
		Click(*dialog->GetWindow(), dialog->GetDropperControl());
		OwnedKeyIo cancel_io(*dialog->GetWindow());
		cancel_io.Run(L"!KeyPress:Esc");
		DrainClose(*dialog->GetWindow());
		queue.Flush();
		Require(!dialog->IsOpen() && window.GetEnabled() && inline_pixels->reads > 0 && inline_pixels->cancels == 1 && document.ActiveText() == original && document.Revision() == revision && !document.CanUndo(), "Inline sampling Escape failed to close, leaked its source or mutated Unicode subtitle/history");
		Click(window, editor->GetButton(EditorAction::ColorPrimary));
		dialog = await_picker();
		dialog->SetScreenSource(inline_pixels);
		Type(*dialog, dialog->GetValueEditor(), L"&H332211&");
		Type(*dialog, dialog->GetAlphaEditor(true), L"&H80&");
		inline_pixels->before_reply = [&] { SendMessageW(Handle(*dialog->GetWindow()), WM_CLOSE, 0, 0); };
		OwnedKeyIo read_close_io(*dialog->GetWindow());
		Mouse(read_close_io, L"!LeftDown:", Center(dialog->GetDropperControl()));
		queue.Flush();
		Require(!dialog->IsOpen() && window.GetEnabled() && inline_pixels->cancels == 2 && document.ActiveText() == original && document.Revision() == revision && !document.CanUndo(), "Inline native close during sampler read changed the document or shared history");
		Click(window, editor->GetButton(EditorAction::ColorPrimary));
		dialog = await_picker();
		dialog->SetScreenSource(nullptr);
		Type(*dialog, dialog->GetValueEditor(), L"&HC3B2A1&");
		Type(*dialog, dialog->GetAlphaEditor(true), L"&HFF&");
		Click(*dialog->GetWindow(), dialog->GetButton(ColorPickerAction::Accept));
		DrainClose(*dialog->GetWindow());
		queue.Flush();
		Require(document.ActiveText().find("\\c&HC3B2A1&") != std::string::npos && document.ActiveText().find("\\1a&HFF&") != std::string::npos && document.Revision() == revision + 1, "Inline acceptance lost BGR/alpha or committed more than once");
		document.SaveAs("color-picker-accepted.ass");
		Require(document.Undo() && document.ActiveText() == original && !document.CanUndo(), "Inline color did not form a single shared undo transaction");
		Require(document.Redo(), "Inline color cannot redo");
		document.SaveAs("color-picker-redone.ass");
		editor.reset();
		loader.CancelAndWait();
		queue.Flush();
		Require(error.empty(), "Inline color editor reported an unexpected error");
		Pass("ColorPickerInlineUnicodeAcceptCancelHistoryAndSave");
	}

	public:
	explicit Smoke(FakeClipboardService& clipboard) : clipboard(clipboard) {}
	void Run() {
		RequireIsolatedKeyDesktop();
		Identity();
		auto profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](std::exception_ptr const& failure) {try{std::rethrow_exception(failure);}catch(std::exception const& e){error=e.what();} });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string runtime_error;
		Require(runtime.Initialize(std::move(options), runtime_error), "Color picker runtime initialization failed");
		GuiWindow owner(theme::ThemeName::Window);
		auto shutdown_picker = std::make_unique<ColorPickerDialog>(L"Shutdown colour picker", agi::Color(42, 131, 219), [](auto) {});
		shutdown_picker->SetScreenSource(nullptr);
		driver = &owner;
		owner.SetClientSize(Size(800, 600));
		GetApplication()->DelayExecuteInMainThread([&] { try{Structure();Channels();Spectra();Sampling();Editor();completed=true;}catch(std::exception const& e){error=e.what();}owner.Close(); }, 0);
		GetApplication()->Run(&owner);
		Require(error.empty(), error.c_str());
		Require(completed, "Color picker E2E did not finish");
		if (auto *native = shutdown_picker->GetWindow()->GetNativeWindow())
			GetCurrentController()->WindowService()->DestroyNativeWindow(native);
		Require(!shutdown_picker->GetWindow()->GetNativeWindow(), "Colour shutdown did not detach its native window");
		shutdown_picker.reset();
		std::ofstream("sampler-shutdown.txt") << "Native window detached before picker destruction\n";
		report << "STATUS passed\n"
			   << std::flush;
		queue.Flush();
		runtime.Shutdown();
	}
};
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto restore = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Mandatory process-local color clipboard substitution failed");
		Smoke smoke(clipboard);
		smoke.Run();
	}
	catch (std::exception const& error) {
		std::ofstream("color-picker-result.txt", std::ios::app) << "STATUS failed\n"
																<< error.what() << '\n';
	}
}
