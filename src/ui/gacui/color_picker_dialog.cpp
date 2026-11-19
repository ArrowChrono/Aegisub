#include "color_picker_dialog.h"
#include "localization.h"
#include "AegisubColorPicker.h"
#include "colorspace.h"
#include "event_connections.h"
#include "native_bitmaps.h"
#include "libresrc/bitmap.h"
#include "options.h"
#include "tooltip_label.h"
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace vl::presentation::elements;

vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string ToNarrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string HexBody(std::string const& text) {
	std::string body;
	for (auto ch : text) {
		if (ch == ' ' || ch == '\t')
			continue;
		body.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
	}
	if (body.starts_with("&H") || body.starts_with("0X"))
		body.erase(0, 2);
	else if (body.starts_with('#'))
		body.erase(0, 1);
	if (body.ends_with('&'))
		body.pop_back();
	return body;
}
std::optional<std::uint32_t> HexValue(std::string const& body) {
	if (body.empty() || body.find_first_not_of("0123456789ABCDEF") != std::string::npos)
		return {};
	std::uint32_t value = 0;
	auto const result = std::from_chars(body.data(), body.data() + body.size(), value, 16);
	if (result.ec != std::errc{} || result.ptr != body.data() + body.size())
		return {};
	return value;
}
std::optional<int> Decimal(vl::WString const& text) {
	auto const body = ToNarrow(text);
	if (body.empty() || body.find_first_not_of("0123456789") != std::string::npos)
		return {};
	int value = 0;
	auto const result = std::from_chars(body.data(), body.data() + body.size(), value);
	if (result.ec != std::errc{} || result.ptr != body.data() + body.size() || value > 255)
		return {};
	return value;
}
agi::Color FromChannels(ColorPickerSpace space, std::array<int, 3> const& channels, unsigned char alpha) {
	agi::Color result(0, 0, 0, alpha);
	if (space == ColorPickerSpace::RGB) {
		result.r = static_cast<unsigned char>(channels[0]);
		result.g = static_cast<unsigned char>(channels[1]);
		result.b = static_cast<unsigned char>(channels[2]);
	}
	else if (space == ColorPickerSpace::HSL)
		hsl_to_rgb(channels[0], channels[1], channels[2], &result.r, &result.g, &result.b);
	else
		hsv_to_rgb(channels[0], channels[1], channels[2], &result.r, &result.g, &result.b);
	return result;
}
std::array<int, 3> Channels(agi::Color color, ColorPickerSpace space) {
	unsigned char x = color.r, y = color.g, z = color.b;
	if (space == ColorPickerSpace::HSL)
		rgb_to_hsl(color.r, color.g, color.b, &x, &y, &z);
	else if (space == ColorPickerSpace::HSV)
		rgb_to_hsv(color.r, color.g, color.b, &x, &y, &z);
	return {x, y, z};
}
std::string AlphaText(unsigned char alpha) {
	constexpr char hex[] = "0123456789ABCDEF";
	return std::string("&H") + hex[alpha >> 4] + hex[alpha & 15] + '&';
}
class NativeScreenSource final : public ColorPickerScreenSource {
	public:
	std::vector<agi::Color> ReadRegion(int x, int y, int extent) override {
		auto dc = GetDC(nullptr);
		if (!dc)
			throw std::runtime_error(_("Could not read the screen for the color dropper"));
		auto release=agi::make_scope_exit([dc] {ReleaseDC(nullptr,dc);});
		std::vector<agi::Color> colors;
		colors.reserve(static_cast<std::size_t>(extent * extent));
		for (int row = 0; row < extent; ++row)
			for (int column = 0; column < extent; ++column) {
				auto pixel = GetPixel(dc, x - extent / 2 + column, y - extent / 2 + row);
				if (pixel == CLR_INVALID) {
					throw std::runtime_error(_("The screen dropper is outside the readable screen"));
				}
				colors.emplace_back(GetRValue(pixel), GetGValue(pixel), GetBValue(pixel));
			}
		return colors;
	}
	void Cancel() override {}
};
class PickerWindow final : public generated::ColorPickerWindow {
	public:
	void FitClientSize(Size client_size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto target = native->Convert(client_size);
		auto const rounded = native->Convert(target);
		if (rounded.x < client_size.x)
			++target.x.value;
		if (rounded.y < client_size.y)
			++target.y.value;
		if (native->GetClientSize() != target)
			native->SetClientSize(target);
	}
	void UpdateClientSizeAfterRendering(Size, Size client_size) override { FitClientSize(client_size); }
	using generated::ColorPickerWindow::accept;
	using generated::ColorPickerWindow::alpha;
	using generated::ColorPickerWindow::alphaDown;
	using generated::ColorPickerWindow::alphaHex;
	using generated::ColorPickerWindow::alphaLabel;
	using generated::ColorPickerWindow::alphaRow;
	using generated::ColorPickerWindow::alphaSlider;
	using generated::ColorPickerWindow::alphaUp;
	using generated::ColorPickerWindow::ass;
	using generated::ColorPickerWindow::b;
	using generated::ColorPickerWindow::bDown;
	using generated::ColorPickerWindow::bUp;
	using generated::ColorPickerWindow::cancel;
	using generated::ColorPickerWindow::dropper;
	using generated::ColorPickerWindow::dropperGrid;
	using generated::ColorPickerWindow::g;
	using generated::ColorPickerWindow::gDown;
	using generated::ColorPickerWindow::gUp;
	using generated::ColorPickerWindow::help;
	using generated::ColorPickerWindow::hslH;
	using generated::ColorPickerWindow::hslHDown;
	using generated::ColorPickerWindow::hslHUp;
	using generated::ColorPickerWindow::hslL;
	using generated::ColorPickerWindow::hslLDown;
	using generated::ColorPickerWindow::hslLUp;
	using generated::ColorPickerWindow::hslS;
	using generated::ColorPickerWindow::hslSDown;
	using generated::ColorPickerWindow::hslSUp;
	using generated::ColorPickerWindow::hsvH;
	using generated::ColorPickerWindow::hsvHDown;
	using generated::ColorPickerWindow::hsvHUp;
	using generated::ColorPickerWindow::hsvS;
	using generated::ColorPickerWindow::hsvSDown;
	using generated::ColorPickerWindow::hsvSUp;
	using generated::ColorPickerWindow::hsvV;
	using generated::ColorPickerWindow::hsvVDown;
	using generated::ColorPickerWindow::hsvVUp;
	using generated::ColorPickerWindow::html;
	using generated::ColorPickerWindow::mode;
	using generated::ColorPickerWindow::modeItems;
	using generated::ColorPickerWindow::preview;
	using generated::ColorPickerWindow::r;
	using generated::ColorPickerWindow::rDown;
	using generated::ColorPickerWindow::recent;
	using generated::ColorPickerWindow::rUp;
	using generated::ColorPickerWindow::slider;
	using generated::ColorPickerWindow::spectrum;
};
}

std::string FormatColorText(agi::Color color) { return color.GetAssOverrideFormatted(); }
std::optional<agi::Color> ParseColorText(std::string const& text) {
	auto const body = HexBody(text);
	if (body.size() != 6 && body.size() != 8)
		return {};
	auto const value = HexValue(body);
	if (!value)
		return {};
	auto byte = [value](int shift) { return static_cast<unsigned char>((*value >> shift) & 0xFF); };
	return agi::Color(byte(0), byte(8), byte(16), body.size() == 8 ? byte(24) : 0);
}

class ColorPickerDialog::Impl : public INativeWindowListener {
	public:
	std::unique_ptr<PickerWindow> window = std::make_unique<PickerWindow>();
	std::array<std::array<GuiSinglelineTextBox *, 3>, 3> channels;
	EventConnections connections;
	agi::ui::UiActivationScope activation;
	agi::Color initial, current;
	std::optional<agi::Color> result;
	std::function<void(std::optional<agi::Color>)> completed;
	std::function<void(agi::Color)> preview;
	std::shared_ptr<ColorPickerScreenSource> screen_source = std::make_shared<NativeScreenSource>();
	std::vector<agi::Color> recent;
	std::vector<agi::Color> sampled;
	GuiWindow *owner = nullptr;
	GuiGraphicsComposition *previous_focus = nullptr;
	bool open = false, closing = false, pending = false, syncing = false, alpha_enabled = true, sampling = false;
	bool click_armed = false;
	bool remember_state = true;
	Point grab;
	int drag_axis = -1;

	[[nodiscard]] HWND Handle() const {
		auto *native = window->GetNativeWindow();
		return native ? windows::GetWindowsForm(native)->GetWindowHandle() : nullptr;
	}
	[[nodiscard]] int Mode() const { return static_cast<int>(window->mode->GetSelectedIndex()); }

	Impl(vl::WString&& title, agi::Color color, std::function<void(std::optional<agi::Color>)> callback) : initial(color), current(color), completed(std::move(callback)) {
		BindLocalization(*window);
		window->SetText(title);
		InstallTooltip(window->alphaHex, window->alphaHex->GetTooltipControl());
		SetControlBitmap(*window->dropper, AEGISUB_NATIVE_BITMAP(eyedropper_tool), 2);
		channels = {{{window->r, window->g, window->b}, {window->hslH, window->hslS, window->hslL}, {window->hsvH, window->hsvS, window->hsvV}}};
		int mode = 3;
		if (config::opt) {
			mode = static_cast<int>(OPT_GET("Tool/Colour Picker/Mode")->GetInt());
			recent = OPT_GET("Tool/Colour Picker/Recent Colours")->GetListColor();
		}
		recent.resize(32);
		window->mode->SetSelectedIndex(mode >= 0 && mode <= 4 ? mode : 3);
		Sync();
		std::array<std::array<GuiButton *, 3>, 3> down{{{window->rDown, window->gDown, window->bDown}, {window->hslHDown, window->hslSDown, window->hslLDown}, {window->hsvHDown, window->hsvSDown, window->hsvVDown}}};
		std::array<std::array<GuiButton *, 3>, 3> up{{{window->rUp, window->gUp, window->bUp}, {window->hslHUp, window->hslSUp, window->hslLUp}, {window->hsvHUp, window->hsvSUp, window->hsvVUp}}};
		for (int space = 0; space < 3; ++space)
			for (int channel = 0; channel < 3; ++channel) {
				auto *field = channels[space][channel];
				connections.Listen(field->TextChanged, [this, space](GuiGraphicsComposition *, GuiEventArgs&) { UpdateChannels(space); });
				connections.Listen(field->GetFocusableComposition()->GetEventReceiver()->keyDown, [this, space, channel](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
					if (!args.ctrl && !args.alt && !args.shift && !args.osSuper && (args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN)) {
						Step(space, channel, args.code == VKEY::KEY_UP ? 1 : -1);
						args.handled = true;
					}
				});
				connections.Listen(down[space][channel]->Clicked, [this, space, channel](GuiGraphicsComposition *, GuiEventArgs&) { Step(space, channel, -1); });
				connections.Listen(up[space][channel]->Clicked, [this, space, channel](GuiGraphicsComposition *, GuiEventArgs&) { Step(space, channel, 1); });
			}
		connections.Listen(window->ass->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { UpdateText(0); });
		connections.Listen(window->html->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { UpdateText(1); });
		connections.Listen(window->alpha->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { UpdateText(2); });
		connections.Listen(window->alphaHex->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { UpdateText(3); });
		connections.Listen(window->alpha->GetFocusableComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (!args.ctrl && !args.alt && !args.shift && !args.osSuper && (args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN)) {
				StepAlpha(args.code == VKEY::KEY_UP ? 1 : -1);
				args.handled = true;
			}
		});
		connections.Listen(window->alphaUp->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { StepAlpha(1); });
		connections.Listen(window->alphaDown->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { StepAlpha(-1); });
		connections.Listen(window->mode->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			if (remember_state && config::opt)
				OPT_SET("Tool/Colour Picker/Mode")->SetInt(Mode());
			window->GetGraphicsHost()->RequestRender();
		});
		connections.Listen(window->accept->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
		connections.Listen(window->cancel->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
		connections.Listen(window->help->Clicked, [](GuiGraphicsComposition *, GuiEventArgs&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Colour_Picker/", nullptr, nullptr, SW_SHOWNORMAL); });
		connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.shift || args.alt || args.osSuper)
				return;
			if (args.code == VKEY::KEY_ESCAPE) {
				args.handled = true;
				Cancel();
			}
			else if (args.code == VKEY::KEY_RETURN) {
				args.handled = true;
				Accept();
			}
		});
		AttachGraphics(window->preview, 3);
		AttachGraphics(window->spectrum, 0);
		AttachGraphics(window->slider, 1);
		AttachGraphics(window->alphaSlider, 2);
		AttachGraphics(window->recent, 4);
		AttachGraphics(window->dropperGrid, 5);
		for (int axis = 0; axis < 3; ++axis) {
			auto *control = Spectrum(axis);
			connections.Listen(control->GetBoundsComposition()->GetEventReceiver()->mouseDown, [this, axis](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
				if (args.button != NativeMouseButton::Left)
					return;
				drag_axis = axis;
				PickSpectrum(axis, args.x, args.y);
				args.handled = true;
			});
			connections.Listen(control->GetBoundsComposition()->GetEventReceiver()->mouseMove, [this, axis](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
				if (drag_axis == axis && args.left) {
					PickSpectrum(axis, args.x, args.y);
					args.handled = true;
				}
			});
			connections.Listen(control->GetBoundsComposition()->GetEventReceiver()->mouseUp, [this](GuiGraphicsComposition *, GuiMouseEventArgs&) { drag_axis = -1; });
		}
		connections.Listen(window->recent->GetBoundsComposition()->GetEventReceiver()->mouseDown, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
			if (args.button != NativeMouseButton::Left)
				return;
			auto const size = window->recent->GetBoundsComposition()->GetCachedBounds().GetSize();
			if (args.x < 0 || args.y < 0 || args.x >= size.x || args.y >= size.y)
				return;
			auto color = recent.at(static_cast<std::size_t>((args.y * 4 / size.y) * 8 + args.x * 8 / size.x));
			color.a = current.a;
			current = color;
			Sync();
			Notify();
			args.handled = true;
		});
		connections.Listen(window->dropperGrid->GetBoundsComposition()->GetEventReceiver()->mouseDown, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
			if (args.button != NativeMouseButton::Left || sampled.size() != 49)
				return;
			auto const size = window->dropperGrid->GetBoundsComposition()->GetCachedBounds().GetSize();
			if (args.x < 0 || args.y < 0 || args.x >= size.x || args.y >= size.y)
				return;
			auto color = sampled.at(static_cast<std::size_t>((args.y * 7 / size.y) * 7 + args.x * 7 / size.x));
			color.a = current.a;
			current = color;
			StopSampling();
			Sync();
			Notify();
			args.handled = true;
		});
		connections.Listen(window->dropper->GetBoundsComposition()->GetEventReceiver()->mouseDown, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
			if (args.button != NativeMouseButton::Left)
				return;
			sampling = true;
			click_armed = false;
			auto const bounds = window->dropper->GetBoundsComposition()->GetGlobalBounds();
			grab = Point(bounds.x1 + args.x, bounds.y1 + args.y);
			SetCapture(Handle());
			SampleAt(window->dropper->GetBoundsComposition(), args.x, args.y);
			args.handled = true;
		});
		window->GetNativeWindow()->InstallListener(this);
		window->GetBoundsComposition()->ForceCalculateSizeImmediately();
		window->SetClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	}
	~Impl() override {
		bool const restore_focus = open || pending;
		activation.Deactivate();
		StopSampling();
		if (auto *native = window->GetNativeWindow())
			native->UninstallListener(this);
		auto const handle = Handle();
		completed = {};
		if (preview)
			preview(initial);
		preview = {};
		if (open && handle)
			SendMessageW(handle, WM_CLOSE, 0, 0);
		if (restore_focus && previous_focus && owner && owner->GetNativeWindow())
			owner->GetGraphicsHost()->SetFocus(previous_focus);
		connections.DisconnectAll();
	}
	void StepAlpha(int delta) {
		auto const value = Decimal(window->alpha->GetText());
		if (value)
			window->alpha->SetText(vl::itow(std::clamp(*value + delta, 0, 255)));
	}
	void LostFocus() override { StopSampling(); }
	void Moved() override {
		auto const minimum = window->GetGraphicsHost()->GetMainComposition()->GetCachedMinSize();
		auto const current_size = window->GetClientSize();
		if (current_size.x < minimum.x || current_size.y < minimum.y)
			window->FitClientSize(Size(std::max(current_size.x, minimum.x), std::max(current_size.y, minimum.y)));
		if (!open || !remember_state || !config::opt)
			return;
		auto const bounds = window->GetNativeWindow()->GetBounds();
		OPT_SET("Tool/Colour Picker/Last/X")->SetInt(bounds.x1.value);
		OPT_SET("Tool/Colour Picker/Last/Y")->SetInt(bounds.y1.value);
	}
	void MouseMoving(NativeWindowMouseInfo const& info) override {
		if (!sampling)
			return;
		if (GetCapture() != Handle()) {
			StopSampling();
			return;
		}
		SampleAtNative(NativePoint(info.x, info.y));
	}
	void MouseUp(NativeMouseButton button, NativeWindowMouseInfo const& info) override {
		if (!sampling || button != NativeMouseButton::Left)
			return;
		auto const weak = activation.GetLifetime();
		auto const point = window->GetNativeWindow()->Convert(NativePoint(info.x, info.y));
		SampleAtNative(NativePoint(info.x, info.y));
		if (weak.expired())
			return;
		if (!sampling)
			return;
		if (click_armed || std::abs(point.x - grab.x) + std::abs(point.y - grab.y) > 7)
			StopSampling();
		else {
			click_armed = true;
			window->GetNativeWindow()->RequireCapture();
		}
	}
	[[nodiscard]] GuiControl *Spectrum(int axis) const { return axis == 0 ? window->spectrum : axis == 1 ? window->slider
																										 : window->alphaSlider; }
	void Step(int space, int channel, int delta) {
		auto *field = channels.at(space).at(channel);
		auto const value = Decimal(field->GetText());
		if (value)
			field->SetText(vl::itow(std::clamp(*value + delta, 0, 255)));
	}
	void Notify() {
		if (preview)
			preview(current);
	}
	void Sync(GuiSinglelineTextBox *except = nullptr, int except_space = -1) {
		syncing = true;
		for (int space = 0; space < 3; ++space)
			if (space != except_space) {
				auto const values = Channels(current, static_cast<ColorPickerSpace>(space));
				for (int channel = 0; channel < 3; ++channel)
					channels[space][channel]->SetText(vl::itow(values[channel]));
			}
		if (window->ass != except)
			window->ass->SetText(ToWide(FormatColorText(current)));
		if (window->html != except)
			window->html->SetText(ToWide(current.GetHexFormatted()));
		if (window->alpha != except)
			window->alpha->SetText(vl::itow(current.a));
		if (window->alphaHex != except)
			window->alphaHex->SetText(ToWide(AlphaText(current.a)));
		syncing = false;
		Validate();
		window->GetGraphicsHost()->RequestRender();
	}
	bool Validate() {
		bool valid = true;
		for (auto const& fields : channels)
			for (auto *field : fields)
				valid = Decimal(field->GetText()).has_value() && valid;
		valid = ParseColorText(ToNarrow(window->ass->GetText())).has_value() && valid;
		auto html = ToNarrow(window->html->GetText());
		valid = html.size() == 7 && html.front() == '#' && HexValue(HexBody(html)).has_value() && valid;
		if (alpha_enabled) {
			auto const alpha_body = HexBody(ToNarrow(window->alphaHex->GetText()));
			valid = Decimal(window->alpha->GetText()).has_value() && !alpha_body.empty() && alpha_body.size() <= 2 && HexValue(alpha_body).has_value() && valid;
		}
		window->accept->SetEnabled(valid);
		return valid;
	}
	void UpdateChannels(int space) {
		if (syncing)
			return;
		std::array<int, 3> values;
		for (int channel = 0; channel < 3; ++channel) {
			auto const value = Decimal(channels[space][channel]->GetText());
			if (!value) {
				Validate();
				return;
			}
			values[channel] = *value;
		}
		current = FromChannels(static_cast<ColorPickerSpace>(space), values, current.a);
		Sync(nullptr, space);
		Notify();
	}
	void UpdateText(int kind) {
		if (syncing)
			return;
		GuiSinglelineTextBox *source = nullptr;
		if (kind == 0) {
			source = window->ass;
			auto const parsed = ParseColorText(ToNarrow(source->GetText()));
			if (!parsed) {
				Validate();
				return;
			}
			auto color = *parsed;
			color.a = current.a;
			current = color;
		}
		else if (kind == 1) {
			source = window->html;
			auto const text = ToNarrow(source->GetText());
			auto const body = HexBody(text);
			auto const value = HexValue(body);
			if (text.size() != 7 || text.front() != '#' || body.size() != 6 || !value) {
				Validate();
				return;
			}
			current = agi::Color(static_cast<unsigned char>(*value >> 16), static_cast<unsigned char>(*value >> 8), static_cast<unsigned char>(*value), current.a);
		}
		else if (kind == 2) {
			source = window->alpha;
			auto const value = Decimal(source->GetText());
			if (!value || !alpha_enabled) {
				Validate();
				return;
			}
			current.a = static_cast<unsigned char>(*value);
		}
		else {
			source = window->alphaHex;
			auto const body = HexBody(ToNarrow(source->GetText()));
			auto const value = HexValue(body);
			if (body.empty() || body.size() > 2 || !value || !alpha_enabled) {
				Validate();
				return;
			}
			current.a = static_cast<unsigned char>(*value);
		}
		Sync(source);
		Notify();
	}
	[[nodiscard]] std::array<int, 3> SpectrumCoordinates() const {
		auto const mode = Mode();
		if (mode < 3) {
			auto const values = Channels(current, ColorPickerSpace::RGB);
			return {values[2 - (mode == 2)], values[mode == 0], values[mode]};
		}
		if (mode == 3) {
			auto const values = Channels(current, ColorPickerSpace::HSL);
			return {values[1], values[0], values[2]};
		}
		auto const values = Channels(current, ColorPickerSpace::HSV);
		return {values[1], values[2], values[0]};
	}
	[[nodiscard]] agi::Color SpectrumColor(int x, int y, int z) const {
		auto const mode = Mode();
		if (mode < 3) {
			std::array<int, 3> values{};
			values[mode] = z;
			values[2 - (mode == 2)] = x;
			values[mode == 0] = y;
			return FromChannels(ColorPickerSpace::RGB, values, current.a);
		}
		if (mode == 3)
			return FromChannels(ColorPickerSpace::HSL, {y, x, z}, current.a);
		return FromChannels(ColorPickerSpace::HSV, {z, x, y}, current.a);
	}
	void PickSpectrum(int axis, vl::vint x, vl::vint y) {
		auto const size = Spectrum(axis)->GetBoundsComposition()->GetCachedBounds().GetSize();
		if (size.x <= 1 || size.y <= 1)
			return;
		auto values = SpectrumCoordinates();
		auto logical = [](vl::vint coordinate, vl::vint extent) { return std::clamp(static_cast<int>(coordinate * 255 / (extent - 1)), 0, 255); };
		if (axis == 0) {
			values[0] = logical(x - 1, size.x - 2);
			values[1] = logical(y - 1, size.y - 2);
		}
		else if (axis == 1)
			values[2] = logical(y - 1, size.y - 2);
		else {
			if (!alpha_enabled)
				return;
			current.a = static_cast<unsigned char>(logical(y - 1, size.y - 2));
			Sync();
			Notify();
			return;
		}
		current = SpectrumColor(values[0], values[1], values[2]);
		Sync();
		Notify();
	}
	void AttachGraphics(GuiControl *control, int kind) {
		auto element = vl::Ptr(GuiDirect2DElement::Create());
		control->GetBoundsComposition()->SetOwnedElement(element);
		connections.Listen(element->Rendering, [this, kind](GuiGraphicsComposition *, GuiDirect2DElementEventArgs& args) { Draw(args, kind); });
	}
	void Draw(GuiDirect2DElementEventArgs& args, int kind) {
		if (!args.rt || args.bounds.Width() <= 0 || args.bounds.Height() <= 0)
			return;
		Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
		if (FAILED(args.rt->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), &brush)))
			return;
		auto bounds = args.bounds;
		if (kind <= 2) {
			++bounds.x1;
			++bounds.y1;
			--bounds.x2;
			--bounds.y2;
		}
		if (kind == 1 || kind == 2)
			bounds.x2 -= 5;
		int const width = static_cast<int>(bounds.Width()), height = static_cast<int>(bounds.Height());
		auto const values = SpectrumCoordinates();
		int const rows = kind == 0 || kind == 1 || kind == 2 ? 256 : kind == 4 ? 4
																 : kind == 5   ? 7
																			   : 1;
		int const columns = kind == 0 ? 256 : kind == 2 ? 2
										  : kind == 4   ? 8
										  : kind == 5   ? 7
														: 1;
		std::vector<std::uint32_t> pixels(static_cast<std::size_t>(rows * columns));
		for (int row = 0; row < rows; ++row)
			for (int column = 0; column < columns; ++column) {
				auto color = current;
				if (kind == 0)
					color = SpectrumColor(column, row, values[2]);
				else if (kind == 1) {
					auto const mode = Mode();
					if (mode < 3) {
						std::array<int, 3> primary{};
						primary[mode] = row;
						color = FromChannels(ColorPickerSpace::RGB, primary, 0);
					}
					else if (mode == 3)
						color = agi::Color(static_cast<unsigned char>(row), static_cast<unsigned char>(row), static_cast<unsigned char>(row));
					else
						color = FromChannels(ColorPickerSpace::HSV, {row, 255, 255}, 0);
				}
				else if (kind == 2) {
					int const background = ((row / 5 + column) % 2) ? 128 : 255;
					color = agi::Color(static_cast<unsigned char>((current.r * (255 - row) + background * row) / 255), static_cast<unsigned char>((current.g * (255 - row) + background * row) / 255), static_cast<unsigned char>((current.b * (255 - row) + background * row) / 255));
				}
				else if (kind == 4)
					color = recent.at(static_cast<std::size_t>(row * 8 + column));
				else if (kind == 5)
					color = sampled.size() == 49 ? sampled.at(static_cast<std::size_t>(row * 7 + column)) : agi::Color(255, 255, 255);
				pixels[static_cast<std::size_t>(row * columns + column)] = 0xFF000000u | (static_cast<std::uint32_t>(color.r) << 16) | (static_cast<std::uint32_t>(color.g) << 8) | color.b;
			}
		Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
		auto const properties = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
		if (FAILED(args.rt->CreateBitmap(D2D1::SizeU(columns, rows), pixels.data(), columns * 4, properties, &bitmap)))
			return;
		args.rt->DrawBitmap(bitmap.Get(), D2D1::RectF(static_cast<float>(bounds.x1), static_cast<float>(bounds.y1), static_cast<float>(bounds.x2), static_cast<float>(bounds.y2)), 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
		brush->SetColor(D2D1::ColorF(0, 0, 0));
		args.rt->DrawRectangle(D2D1::RectF(static_cast<float>(bounds.x1), static_cast<float>(bounds.y1), static_cast<float>(bounds.x2), static_cast<float>(bounds.y2)), brush.Get());
		if (kind <= 2) {
			auto const y = bounds.y1 + (kind == 0 ? values[1] : kind == 1 ? values[2]
																		  : current.a) *
										   (height - 1) / 255;
			auto const x = bounds.x1 + values[0] * (width - 1) / 255;
			if (kind == 0) {
				auto const ring = D2D1::RectF(static_cast<float>(x - 3), static_cast<float>(y - 3), static_cast<float>(x + 3), static_cast<float>(y + 3));
				brush->SetColor(D2D1::ColorF(1, 1, 1));
				args.rt->DrawRectangle(ring, brush.Get(), 3);
				brush->SetColor(D2D1::ColorF(0, 0, 0));
				args.rt->DrawRectangle(ring, brush.Get(), 1);
			}
			else {
				Microsoft::WRL::ComPtr<ID2D1PathGeometry> arrow;
				Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
				if (FAILED(args.factoryD2D->CreatePathGeometry(&arrow)) || FAILED(arrow->Open(&sink)))
					return;
				auto const marker_y = static_cast<float>(std::clamp(y, bounds.y1 + 2, bounds.y2 - 2));
				sink->BeginFigure(D2D1::Point2F(static_cast<float>(bounds.x2 + 1), marker_y), D2D1_FIGURE_BEGIN_FILLED);
				sink->AddLine(D2D1::Point2F(static_cast<float>(args.bounds.x2), marker_y - 2));
				sink->AddLine(D2D1::Point2F(static_cast<float>(args.bounds.x2), marker_y + 2));
				sink->EndFigure(D2D1_FIGURE_END_CLOSED);
				if (SUCCEEDED(sink->Close()))
					args.rt->FillGeometry(arrow.Get(), brush.Get());
			}
		}
	}
	void StopSampling() {
		if (!sampling)
			return;
		auto source = screen_source;
		auto const handle = Handle();
		sampling = false;
		click_armed = false;
		if (handle && GetCapture() == handle)
			ReleaseCapture();
		if (source)
			source->Cancel();
	}
	void SampleAt(GuiGraphicsComposition *sender, vl::vint x, vl::vint y) {
		if (!sampling || !screen_source)
			return;
		auto const bounds = sender->GetGlobalBounds();
		SampleAtNative(window->GetNativeWindow()->Convert(Point(bounds.x1 + x, bounds.y1 + y)));
	}
	void SampleAtNative(NativePoint device) {
		if (!sampling || !screen_source)
			return;
		auto source = screen_source;
		auto const weak = activation.GetLifetime();
		auto *native_window = window->GetNativeWindow();
		auto const native = native_window->GetClientBoundsInScreen().LeftTop();
		try {
			auto colors = source->ReadRegion(static_cast<int>(native.x.value + device.x.value), static_cast<int>(native.y.value + device.y.value), 7);
			if (weak.expired())
				return;
			if (!sampling || source != screen_source)
				return;
			if (colors.size() != 49)
				throw std::runtime_error(_("The screen dropper returned an incomplete region"));
			sampled = std::move(colors);
			window->GetGraphicsHost()->RequestRender();
		}
		catch (std::exception const& error) {
			if (weak.expired())
				return;
			if (!sampling || source != screen_source)
				return;
			StopSampling();
			if (weak.expired())
				return;
			if (source != screen_source)
				return;
			LOG_E("gacui/colour") << error.what();
		}
	}
	void Accept() {
		if (!open || closing || !Validate())
			return;
		auto const weak = activation.GetLifetime();
		StopSampling();
		if (weak.expired())
			return;
		if (!open || closing)
			return;
		result = current;
		auto const found = std::ranges::find(recent, current);
		if (found != recent.end())
			std::rotate(recent.begin(), found, found + 1);
		else {
			recent.insert(recent.begin(), current);
			recent.resize(32);
		}
		if (remember_state && config::opt)
			OPT_SET("Tool/Colour Picker/Recent Colours")->SetListColor(recent);
		closing = true;
		window->Close();
	}
	void Cancel() {
		if (!open || closing)
			return;
		auto const weak = activation.GetLifetime();
		StopSampling();
		if (weak.expired())
			return;
		if (!open || closing)
			return;
		result.reset();
		closing = true;
		window->Close();
	}
	void Show(GuiWindow& modal_owner) {
		owner = &modal_owner;
		previous_focus = owner->GetGraphicsHost()->GetFocusedComposition();
		open = true;
		auto const parent = owner->GetNativeWindow()->GetBounds();
		auto const size = window->GetNativeWindow()->GetBounds().GetSize();
		auto const centered = NativePoint(parent.x1.value + (parent.Width().value - size.x.value) / 2, parent.y1.value + (parent.Height().value - size.y.value) / 2);
		auto location = centered;
		if (config::opt) {
			auto const x = OPT_GET("Tool/Colour Picker/Last/X")->GetInt();
			auto const y = OPT_GET("Tool/Colour Picker/Last/Y")->GetInt();
			if (x != -1 || y != -1)
				location = NativePoint(x, y);
		}
		window->SetLocation(location);
		auto *screens = GetCurrentController()->ScreenService();
		auto *screen = screens->GetScreen(window->GetNativeWindow());
		if (!screen) {
			window->SetLocation(centered);
			screen = screens->GetScreen(window->GetNativeWindow());
		}
		if (screen) {
			auto const work = screen->GetClientBounds();
			auto const position = window->GetLocation();
			window->SetLocation(NativePoint(std::clamp(position.x.value, work.x1.value, std::max(work.x1.value, work.x2.value - size.x.value)), std::clamp(position.y.value, work.y1.value, std::max(work.y1.value, work.y2.value - size.y.value))));
		}
		window->ShowModal(owner, [this] {
			auto const weak = activation.GetLifetime();
			StopSampling();
			if (weak.expired())
				return;
			open = false;
			if (!activation.IsActive())
				return;
			pending = true;
			agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
				pending = false;
				if (previous_focus)
					owner->GetGraphicsHost()->SetFocus(previous_focus);
				auto finish = std::move(completed);
				auto color = result;
				auto update = std::move(preview);
				if (!color && update)
					update(initial);
				if (finish)
					finish(color);
			});
		});
		window->ass->SetFocused();
	}
};

ColorPickerDialog::ColorPickerDialog(vl::WString title, agi::Color initial, std::function<void(std::optional<agi::Color>)> completed) : impl(std::make_unique<Impl>(std::move(title), initial, std::move(completed))) {}
ColorPickerDialog::~ColorPickerDialog() = default;
void ColorPickerDialog::Show(GuiWindow& owner) { impl->Show(owner); }
void ColorPickerDialog::SetPreviewCallback(std::function<void(agi::Color)> preview) { impl->preview = std::move(preview); }
void ColorPickerDialog::SetAlphaEnabled(bool enabled) {
	impl->alpha_enabled = enabled;
	impl->window->alphaRow->SetVisible(enabled);
	impl->window->alphaLabel->SetVisible(enabled);
	impl->window->alphaSlider->SetVisible(enabled);
	if (!enabled) {
		impl->current.a = impl->initial.a;
		impl->Sync();
	}
}
void ColorPickerDialog::SetRememberState(bool remember) { impl->remember_state = remember; }
void ColorPickerDialog::SetScreenSource(std::shared_ptr<ColorPickerScreenSource> source) {
	auto const weak = impl->activation.GetLifetime();
	impl->StopSampling();
	if (weak.expired())
		return;
	impl->screen_source = std::move(source);
	impl->window->dropper->SetEnabled(static_cast<bool>(impl->screen_source));
}
GuiWindow *ColorPickerDialog::GetWindow() const { return impl->window.get(); }
GuiButton *ColorPickerDialog::GetButton(ColorPickerAction action) const { return action == ColorPickerAction::Accept ? impl->window->accept : action == ColorPickerAction::Cancel ? impl->window->cancel
																																												  : impl->window->help; }
GuiSinglelineTextBox *ColorPickerDialog::GetValueEditor() const { return impl->window->ass; }
GuiSinglelineTextBox *ColorPickerDialog::GetHtmlEditor() const { return impl->window->html; }
GuiSinglelineTextBox *ColorPickerDialog::GetAlphaEditor(bool hexadecimal) const { return hexadecimal ? impl->window->alphaHex : impl->window->alpha; }
GuiSinglelineTextBox *ColorPickerDialog::GetChannelEditor(ColorPickerSpace space, int channel) const { return impl->channels.at(static_cast<std::size_t>(space)).at(static_cast<std::size_t>(channel)); }
GuiComboBoxListControl *ColorPickerDialog::GetModeControl() const { return impl->window->mode; }
GuiControl *ColorPickerDialog::GetSpectrumControl(int axis) const { return impl->Spectrum(axis); }
GuiControl *ColorPickerDialog::GetRecentControl() const { return impl->window->recent; }
GuiControl *ColorPickerDialog::GetDropperControl(bool grid) const { return grid ? static_cast<GuiControl *>(impl->window->dropperGrid) : impl->window->dropper; }
agi::Color ColorPickerDialog::GetColor() const { return impl->current; }
bool ColorPickerDialog::IsOpen() const { return impl->open || impl->pending; }
}
