#include "composited_video_surface.h"
#include "resize_repaint.h"
#include "ui/gacui/ui_services.h"

#include "include/aegisub/video_provider.h"
#include "source_frame.h"
#include "ui_dispatch.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>

#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Use the existing deterministic, in-process decoder for this surface probe.
// General provider selection, indexing progress and asynchronous seeking belong
// to the subsequent media-session integration, not native-window validation.
std::unique_ptr<VideoProvider> CreateYUV4MPEGVideoProvider(
	agi::fs::path const&, std::string const&, agi::BackgroundRunner *);

namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::string DescribeException(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (...) {
		return "Unhandled video surface error";
	}
}

void RunProbe(GuiWindow& window, std::shared_ptr<agi::FileDialogService> const& files,
			  std::function<void(std::exception_ptr)> const& report_error) {
	auto make_button = [&](wchar_t const *text, int x, int width) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 12), Size(width, 32)));
		window.AddChild(button);
		return button;
	};
	auto *open = make_button(L"Open Y4M...", 12, 125);
	auto *previous = make_button(L"Previous frame", 145, 130);
	auto *next = make_button(L"Next frame", 283, 110);
	auto *close = make_button(L"Close video", 401, 110);
	auto *status = new GuiLabel(theme::ThemeName::Label);
	status->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 12));
	window.AddChild(status);
	auto *pane = new GuiBoundsComposition;
	pane->SetAlignmentToParent(Margin(12, 56, 12, 42));
	window.GetContainerComposition()->AddChild(pane);

	// The retained GL output is composited by the parent GacUI renderer. Keep its pane
	// dedicated to this experimental GPU-sharing adapter.
	aegisub::gacui::CompositedVideoSurface surface(window, *pane, report_error);
	std::unique_ptr<VideoProvider> provider;
	int frame_number = -1;
	auto refresh_status = [&] {
		previous->SetEnabled(provider && frame_number > 0);
		next->SetEnabled(provider && frame_number + 1 < provider->GetFrameCount());
		close->SetEnabled(static_cast<bool>(provider));
		if (!provider) {
			status->SetText(L"GL -> shared D3D11 texture -> GacUI D2D | Open an 8-bit 4:2:0 Y4M file");
			return;
		}
		auto snapshot = surface.DebugSnapshot();
		status->SetText(L"Frame " + vl::itow(frame_number + 1) + L" / " + vl::itow(provider->GetFrameCount()) + L" | " + vl::itow(provider->GetWidth()) + L" x " + vl::itow(provider->GetHeight()) + L" | GL " + ToGac(snapshot.gl_version));
	};
	auto present_frame = [&](VideoProvider& source, int index) {
		VideoFrame frame;
		source.GetFrame(index, frame);
		// The frame owns its bytes until the synchronous texture upload finishes.
		surface.Present(MakeSourceFrameView(frame), index);
	};
	auto guarded = [&](auto const& action) {
		try {
			action();
		}
		catch (...) {
			report_error(std::current_exception());
		}
	};
	std::vector<std::function<void()>> disconnect;
	auto detach = agi::make_scope_exit([&] {
		for (auto const& callback : disconnect)
			callback();
	});
	auto listen = [&](GuiButton *button, auto action) {
		auto handler = button->Clicked.AttachLambda([&, action](GuiGraphicsComposition *, GuiEventArgs&) { guarded(action); });
		disconnect.emplace_back([button, handler] { button->Clicked.Detach(handler); });
	};
	listen(open, [&] {
		agi::OpenFileDialogRequest request;
		request.title = "Open a YUV4MPEG video for the native GL surface probe";
		request.wildcard = "YUV4MPEG video (*.y4m)|*.y4m";
		auto path = files->RequestOpenFile(request);
		if (path.empty())
			return;
		auto loaded = CreateYUV4MPEGVideoProvider(path, "", nullptr);
		if (loaded->GetWidth() % 2 || loaded->GetHeight() % 2)
			throw agi::InvalidInputException("The Y4M probe requires even dimensions for 8-bit 4:2:0 video");
		present_frame(*loaded, 0);
		provider = std::move(loaded);
		frame_number = 0;
		window.SetText(L"AegisubGac Video Surface Probe | " + vl::WString(path.filename().c_str()));
		refresh_status();
	});
	listen(previous, [&] {
		if (provider && frame_number > 0) {
			present_frame(*provider, frame_number - 1);
			--frame_number;
			refresh_status();
		}
	});
	listen(next, [&] {
		if (provider && frame_number + 1 < provider->GetFrameCount()) {
			present_frame(*provider, frame_number + 1);
			++frame_number;
			refresh_status();
		}
	});
	listen(close, [&] {
		surface.Clear();
		provider.reset();
		frame_number = -1;
		window.SetText(L"AegisubGac Video Surface Probe");
		refresh_status();
	});
	refresh_status();
	aegisub::gacui::ResizeRepaint repaint(window, report_error);
	GetApplication()->Run(&window);
}

}

void GuiMain() {
	auto log = std::make_unique<agi::log::LogSink>();
	agi::log::log = log.get();
	auto cleanup = agi::make_scope_exit([&] {
		log.reset();
		agi::log::log = nullptr;
		agi::dispatch::Shutdown();
	});
	auto window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetText(L"AegisubGac Video Surface Probe");
	window->SetClientSize(Size(960, 640));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(600, 360));
	window->SetSizeBox(true);
	window->MoveToScreenCenter();
	agi::ui::UiActivationScope activation;
	auto notifications = aegisub::gacui::CreateNotificationSink(*window, activation.GetLifetime());
	auto files = aegisub::gacui::CreateFileDialogService(*window, activation.GetLifetime());
	auto report_error = [notifications](std::exception_ptr const& error) {
		// Rendering callbacks run inside the parent's BeginDraw/EndDraw pair.
		// Show modal UI only after that transaction has unwound.
		auto message = DescribeException(error);
		GetApplication()->DelayExecuteInMainThread([notifications, message] {
			notifications->ShowError("AegisubGac Video Surface Probe", message);
		},
												   0);
	};
	try {
		RunProbe(*window, files, report_error);
	}
	catch (...) {
		notifications->ShowError("AegisubGac Video Surface Probe", DescribeException(std::current_exception()));
	}
}
