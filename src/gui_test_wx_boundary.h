#pragma once

#include <libaegisub/fs_fwd.h>
#include <libaegisub/cajun/elements.h>
#include <libaegisub/dispatch.h>
#include <wx/weakref.h>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

template<class GetDisplay>
auto MakeWxBoundaryTarget(GetDisplay current) {
	auto read = [current] {
		if (!agi::dispatch::IsMainThread())
			throw std::runtime_error("wx boundary target accessed outside the GUI thread");
		return current();
	};
	auto *initial = read();
	// Both menu handlers must remember the same canvas, even after its weak reference expires.
	auto observed = std::make_shared<std::optional<decltype(wxWeakRef(initial))>>();
	if (initial)
		observed->emplace(initial);
	return [read, observed] {
		auto *display = read();
		if (*observed && !(*observed)->get())
			throw std::runtime_error("wx boundary canvas was destroyed");
		if (!display)
			throw std::runtime_error("wx boundary canvas is not available");
		if (!*observed)
			observed->emplace(display);
		else if (display != (*observed)->get())
			throw std::runtime_error("wx boundary canvas was replaced");
		return display;
	};
}

struct AppLaunchPlan;
class FrameMain;
class wxString;
namespace agi {
struct Context;
}
using WxBoundaryPublisher = std::function<void(std::string const&, json::Object)>;
void EnableWxBoundaryTestAssertions(AppLaunchPlan const& launch_plan);
void InstallWxBoundaryTestHost(FrameMain& frame, agi::Context& context, agi::fs::path const& artifacts, WxBoundaryPublisher const& publish);
bool RecordWxBoundaryTestAssertion(wxString const& file, int line, wxString const& function, wxString const& condition, wxString const& message);
