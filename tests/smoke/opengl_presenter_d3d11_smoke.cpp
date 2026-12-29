#include "../../src/opengl_presenter_d3d11.h"
#include "../../src/video_render_opengl_proc_loader.h"

#include <windows.h>
#include <dwmapi.h>
#include <GL/gl.h>
#include <GL/glext.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;

void Require(bool condition, char const *message) {
	if (!condition) throw std::runtime_error(message);
}

struct Sample {
	char const *name;
	int x;
	int y;
	std::array<int, 3> rgb;
	int tolerance = 11;
	char const *failure = "mismatches";
};

using Samples = std::array<Sample, 6>;

Samples FrameSamples(int width, int height, int frame) {
	int const stamp = (frame * 7 % 240) + 8;
	return {{
		{.name = "top-left red quadrant", .x = width / 4, .y = height / 4, .rgb = {255, 0, 0}},
		{.name = "top-right green quadrant", .x = width * 3 / 4, .y = height / 4, .rgb = {0, 255, 0}},
		{.name = "bottom-left blue quadrant", .x = width / 4, .y = height * 3 / 4, .rgb = {0, 0, 255}},
		{.name = "bottom-right yellow quadrant", .x = width * 3 / 4, .y = height * 3 / 4, .rgb = {255, 255, 0}},
		{.name = "animated overlay", .x = (width / 3) + (frame % 30) + 10, .y = height - (height / 3) - 10, .rgb = {255, 255, 255}},
		{.name = "frame stamp", .x = width / 2, .y = height / 2, .rgb = {stamp, stamp, stamp},
		 .tolerance = 2, .failure = "is stale or its gray value mismatches"},
	}};
}

class Window {
	HWND parent = nullptr;
	HWND canvas = nullptr;
	HDC dc = nullptr;
	HGLRC context = nullptr;

	public:
	Window(int x, int y, int width, int height) {
		WNDCLASSW cls{};
		cls.style = CS_OWNDC;
		cls.lpfnWndProc = DefWindowProcW;
		cls.hInstance = GetModuleHandleW(nullptr);
		cls.lpszClassName = L"AegisubDxgiPresentationSmoke";
		Require(RegisterClassW(&cls) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS, "Window class registration failed");
		parent = CreateWindowW(cls.lpszClassName, L"Aegisub DXGI presentation verification", WS_POPUP | WS_VISIBLE,
							   x, y, width, height, nullptr, nullptr, cls.hInstance, nullptr);
		Require(parent != nullptr, "Parent window creation failed");
		canvas = CreateWindowW(cls.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
							   0, 0, width, height, parent, nullptr, cls.hInstance, nullptr);
		Require(canvas != nullptr, "OpenGL child creation failed");
		dc = GetDC(canvas);
		PIXELFORMATDESCRIPTOR pfd{};
		pfd.nSize = sizeof(pfd);
		pfd.nVersion = 1;
		pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
		pfd.iPixelType = PFD_TYPE_RGBA;
		pfd.cColorBits = 24;
		pfd.cAlphaBits = 8;
		pfd.cStencilBits = 8;
		int format = ChoosePixelFormat(dc, &pfd);
		Require(format != 0 && SetPixelFormat(dc, format, &pfd), "OpenGL pixel format creation failed");
		context = wglCreateContext(dc);
		Require(context != nullptr, "OpenGL context creation failed");
		MakeCurrent();
		ShowWindow(parent, SW_SHOW);
		ShowWindow(parent, SW_SHOW);
		Require(IsWindowVisible(parent) != FALSE, "Verification window is not visible");
		SetForegroundWindow(parent);
	}
	~Window() {
		if (wglGetCurrentContext() == context) wglMakeCurrent(nullptr, nullptr);
		if (context) wglDeleteContext(context);
		if (dc) ReleaseDC(canvas, dc);
		if (parent) DestroyWindow(parent);
	}
	void MakeCurrent() { Require(wglMakeCurrent(dc, context) != FALSE, "OpenGL context activation failed"); }
	[[nodiscard]] void *Handle() const { return canvas; }
	void Resize(int width, int height) {
		Require(SetWindowPos(parent, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER), "Parent resize failed");
		Require(SetWindowPos(canvas, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER), "Canvas resize failed");
	}
	void Hide(bool hide) {
		ShowWindow(parent, hide ? SW_HIDE : SW_SHOW);
		Require((IsWindowVisible(canvas) != FALSE) == !hide, "Canvas visibility did not follow its parent");
		// Pumping the window queue alone can coalesce both transitions into one desktop frame.
		Require(SUCCEEDED(DwmFlush()), "Desktop composition failed during hide/show");
	}
	void NativePresent() { Require(SwapBuffers(dc) != FALSE, "Native OpenGL presentation failed"); }
	[[nodiscard]] POINT Origin() const {
		POINT point{};
		Require(ClientToScreen(canvas, &point) != FALSE, "Client origin query failed");
		return point;
	}
	[[nodiscard]] std::string VisibilityError(POINT origin, Samples const& samples) const {
		if (IsWindowVisible(canvas) == FALSE || IsIconic(parent) != FALSE) {
			return "Desktop capture unavailable: canvas hidden or minimized";
		}
		for (auto const& sample : samples) {
			POINT const point{.x = origin.x + sample.x, .y = origin.y + sample.y};
			if (MonitorFromPoint(point, MONITOR_DEFAULTTONULL) == nullptr) {
				return std::format("Desktop capture off-screen at {} ({}, {})", sample.name, point.x, point.y);
			}
			HWND const hit = WindowFromPoint(point);
			if (hit != canvas) {
				DWORD pid = 0;
				if (hit == nullptr || GetWindowThreadProcessId(hit, &pid) == 0) {
					return std::format("Desktop capture has no identifiable window at {} ({}, {})", sample.name, point.x, point.y);
				}
				return std::format("Desktop capture occluded at {} ({}, {}): hit hwnd={} pid={}, expected canvas={}",
						sample.name, point.x, point.y, static_cast<void *>(hit), pid, static_cast<void *>(canvas));
			}
		}
		return {};
	}
};

void Pump() {
	MSG message{};
	while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
}

void Draw(int width, int height, int frame) {
	glViewport(0, 0, width, height);
	glDisable(GL_DITHER);
	glDisable(GL_BLEND);
	glDisable(GL_SCISSOR_TEST);
	glClearColor(0, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	glEnable(GL_SCISSOR_TEST);
	auto clear = [](int x, int y, int w, int h, float r, float g, float b) {
		glScissor(x, y, w, h);
		glClearColor(r, g, b, 1);
		glClear(GL_COLOR_BUFFER_BIT);
	};
	clear(0, height / 2, width / 2, height - height / 2, 1, 0, 0);
	clear(width / 2, height / 2, width - width / 2, height - height / 2, 0, 1, 0);
	clear(0, 0, width / 2, height / 2, 0, 0, 1);
	clear(width / 2, 0, width - width / 2, height / 2, 1, 1, 0);
	clear(width / 3 + frame % 30, height / 3, 20, 20, 1, 1, 1);
	float const stamp = static_cast<float>(frame * 7 % 240 + 8) / 255.0f;
	clear(width / 2 - 5, height / 2 - 5, 10, 10, stamp, stamp, stamp);
	glDisable(GL_SCISSOR_TEST);
}

std::vector<unsigned char> Capture(POINT origin, int width, int height) {
	HDC screen = GetDC(nullptr);
	Require(screen != nullptr, "Desktop capture DC failed");
	HDC memory = CreateCompatibleDC(screen);
	BITMAPINFO info{};
	info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	info.bmiHeader.biWidth = width;
	info.bmiHeader.biHeight = -height;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	void *bits = nullptr;
	HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	Require(memory && bitmap && bits, "Desktop capture bitmap failed");
	auto previous = SelectObject(memory, bitmap);
	bool copied = BitBlt(memory, 0, 0, width, height, screen, origin.x, origin.y, SRCCOPY | CAPTUREBLT) != FALSE;
	std::vector<unsigned char> pixels(static_cast<unsigned char *>(bits), static_cast<unsigned char *>(bits) + width * height * 4);
	SelectObject(memory, previous);
	DeleteObject(bitmap);
	DeleteDC(memory);
	ReleaseDC(nullptr, screen);
	Require(copied, "Desktop capture failed");
	return pixels;
}

std::string ColorError(std::vector<unsigned char> const& pixels, int width, Samples const& samples) {
	for (auto const& sample : samples) {
		auto const pos = static_cast<std::size_t>((sample.y * width) + sample.x) * 4;
		auto const& [red, green, blue] = sample.rgb;
		if (std::abs(pixels[pos + 2] - red) > sample.tolerance || std::abs(pixels[pos + 1] - green) > sample.tolerance ||
			std::abs(pixels[pos] - blue) > sample.tolerance) {
			return std::format("Displayed {} {}: expected RGB ({}, {}, {}), got ({}, {}, {})",
					sample.name, sample.failure, red, green, blue, pixels[pos + 2], pixels[pos + 1], pixels[pos]);
		}
	}
	return {};
}

void Save(std::filesystem::path const& path, std::vector<unsigned char> const& pixels, int width, int height) {
	std::ofstream stream(path, std::ios::binary);
	stream << "P6\n"
		   << width << " " << height << "\n255\n";
	for (std::size_t pos = 0; pos < pixels.size(); pos += 4) {
		char rgb[] = {static_cast<char>(pixels[pos + 2]), static_cast<char>(pixels[pos + 1]), static_cast<char>(pixels[pos])};
		stream.write(rgb, 3);
	}
	Require(stream.good(), "Presentation image artifact write failed");
}

void CheckFrame(Window const& window, int width, int height, int frame, bool native, std::filesystem::path const& path) {
	auto const samples = FrameSamples(width, height, frame);
	auto const origin = window.Origin();
	// The foreground request cannot guarantee that the canvas stays uncovered during the desktop copy.
	auto error = window.VisibilityError(origin, samples);
	auto const pixels = Capture(origin, width, height);
	if (error.empty()) {
		error = window.VisibilityError(origin, samples);
	}
	Save(path, pixels, width, height);
	if (!error.empty()) {
		throw std::runtime_error(error);
	}
	error = ColorError(pixels, width, samples);
	if (error.empty()) {
		return;
	}

	// Keep the first failure authoritative. A later desktop copy can only diagnose it.
	std::cerr << error << '\n';
	if (native) {
		glReadBuffer(GL_FRONT);
		for (auto const& sample : samples) {
			std::array<unsigned char, 4> rgba{};
			glReadPixels(sample.x, height - 1 - sample.y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
			Require(glGetError() == GL_NO_ERROR, "Native front buffer read failed");
			std::cerr << std::format("GL_FRONT {}: RGB ({}, {}, {})\n", sample.name, rgba[0], rgba[1], rgba[2]);
		}
	}
	Require(SUCCEEDED(DwmFlush()), "Desktop composition failed after mismatch");
	auto visibility = window.VisibilityError(origin, samples);
	auto const after = Capture(origin, width, height);
	if (visibility.empty()) {
		visibility = window.VisibilityError(origin, samples);
	}
	Save(path.parent_path() / (path.stem().string() + "-after-flush.ppm"), after, width, height);
	auto const mismatch = visibility.empty() ? ColorError(after, width, samples) : visibility;
	throw std::runtime_error(std::format("After DwmFlush: {}", mismatch.empty() ? "all samples match" : mismatch));
}
}

int main(int argc, char **argv) try {
	Require(SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) != FALSE, "Per-monitor DPI awareness setup failed");
	Require(argc == 3, "Usage: video-presenter-d3d11-smoke <dxgi|dxgi-immediate|native> <artifact-directory>");
	std::string const mode(argv[1]);
	bool const native = mode == "native";
	bool const immediate = mode == "dxgi-immediate";
	Require(native || immediate || mode == "dxgi", "Unknown presentation mode");
	std::filesystem::path directory(argv[2]);
	std::filesystem::create_directories(directory);
	auto started = Clock::now();
	std::vector<double> durations;
	int assertions = 0;
	for (int cycle = 0; cycle < 2; ++cycle) {
		int width = cycle == 0 ? 960 : 640;
		int height = cycle == 0 ? 540 : 480;
		Window window(100, 100, width, height);
		std::unique_ptr<OpenGLPresenterD3D11> presenter;
		if (!native) {
			Require(OpenGLPresenterD3D11::IsSupportedForCurrentContext(), "DXGI OpenGL interoperability is unavailable");
			presenter = std::make_unique<OpenGLPresenterD3D11>(window.Handle());
			Require(!presenter->IsCopyPending(), "New presenter has a pending copy");
		}
		for (int frame = 0; frame < 72; ++frame) {
			Require(Clock::now() - started < std::chrono::seconds(25), "Presentation smoke exceeded total timeout");
			Pump();
			if (frame == 24) {
				width += 160;
				height += 90;
				window.Resize(width, height);
			}
			if (frame == 48) {
				window.Hide(true);
				Pump();
				window.Hide(false);
				Pump();
			}
			window.MakeCurrent();
			glDisable(GL_FRAMEBUFFER_SRGB);
			Draw(width, height, frame);
			if (!native) glEnable(GL_FRAMEBUFFER_SRGB);
			GLint read_buffer = 0, draw_buffer = 0;
			glGetIntegerv(GL_READ_BUFFER, &read_buffer);
			glGetIntegerv(GL_DRAW_BUFFER, &draw_buffer);
			auto begin = Clock::now();
			if (native)
				window.NativePresent();
			else
				presenter->Present(width, height, immediate ? 0 : 1);
			if (!native) Require(glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE, "Presentation changed framebuffer sRGB state");
			durations.push_back(std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
			GLint restored_read = 0, restored_draw = 0;
			glGetIntegerv(GL_READ_BUFFER, &restored_read);
			glGetIntegerv(GL_DRAW_BUFFER, &restored_draw);
			Require(read_buffer == restored_read && draw_buffer == restored_draw, "Presentation changed GL read/draw buffer state");
			Require(glGetError() == GL_NO_ERROR, "Presentation left an OpenGL error");
			if (immediate) {
				while (presenter->IsCopyPending()) {
					Require(Clock::now() - started < std::chrono::seconds(25), "Interop copy never completed");
					Pump();
					Sleep(1);
				}
			}
			bool const capture = frame == 20 || frame == 44 || frame == 68;
			if (!immediate || capture) {
				Sleep(35);
			}
			if (capture) {
				CheckFrame(window, width, height, frame, native, directory / std::format("cycle-{}-frame-{}.ppm", cycle, frame));
				++assertions;
			}
		}
		presenter.reset();
	}
	std::ranges::sort(durations);
	std::ofstream report(directory / "result.json");
	report << R"({"passed":true,"mode":")" << argv[1] << R"(","frames":)" << durations.size()
		   << ",\"display_color_checks\":" << assertions << ",\"present_p95_ms\":" << durations[durations.size() * 95 / 100]
		   << ",\"present_max_ms\":" << durations.back() << "}\n";
	Require(report.good(), "Presentation report write failed");
	std::cout << "PASS: 144 presented frames, resize/hide/recreate, six displayed quadrant checks\n";
	return 0;
}
catch (std::exception const& error) {
	std::cerr << "FAIL: " << error.what() << '\n';
	return 1;
}
