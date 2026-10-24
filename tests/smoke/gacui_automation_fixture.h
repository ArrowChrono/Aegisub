#pragma once

#include "gacui_owned_io.h"
#include <libaegisub/color.h>

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <system_error>

namespace aegisub::gacui::smoke {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;

class AutomationFixturePlugin : public Object, public IGuiPlugin {
	public:
	inline static AutomationFixturePlugin *instance = nullptr;
	FakeClipboardService clipboard;
	windows::WindowsAutomationService automation;
	GUI_PLUGIN_NAME(Custom_AutomationFixturePlugin) {
		GUI_PLUGIN_DEPEND(Custom_DefaultSkinPlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		GetNativeServiceSubstitution()->Substitute(&automation, false);
	}
	void Unload(bool, bool) override {
		GetNativeServiceSubstitution()->Unsubstitute(&automation);
		GetNativeServiceSubstitution()->Unsubstitute(&clipboard);
	}
};
#ifndef AEGISUB_AUTOMATION_FIXTURE_MANUAL_REGISTRATION
GUI_REGISTER_PLUGIN(AutomationFixturePlugin)
#endif

inline void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}
inline void WriteText(std::filesystem::path const& path, WString const& text) {
	auto utf8 = wtou8(text);
	std::ofstream output(path, std::ios::binary);
	output.write(reinterpret_cast<char const *>(utf8.Buffer()), utf8.Length());
	Require(static_cast<bool>(output), "Could not write automation response");
}
inline WString Wide(std::string const& text) {
	return u8tow(U8String(reinterpret_cast<char8_t const *>(text.c_str())));
}
inline std::string FailureText(std::exception_ptr const& failure) {
	try {
		std::rethrow_exception(failure);
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (Error const& e) {
		auto text = wtou8(WString(e.Description()));
		return {reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length())};
	}
	catch (...) {
		return "Unknown automation fixture exception";
	}
}
inline void WriteColor(std::ostream& output, agi::Color value) {
	output << '[' << static_cast<int>(value.r) << ',' << static_cast<int>(value.g) << ',' << static_cast<int>(value.b) << ',' << static_cast<int>(value.a) << ']';
}

inline void PublishObservation(int sequence, std::string const& observation) {
	std::ostringstream name;
	name << "state-" << std::setw(6) << std::setfill('0') << sequence;
	auto target = name.str() + ".json";
	auto temporary = name.str() + ".tmp";
	{
		std::ofstream output(temporary, std::ios::binary);
		output << observation;
		output.close();
		Require(static_cast<bool>(output), "Could not write owned observation snapshot");
	}
	if (!MoveFileExW(Wide(temporary).Buffer(), Wide(target).Buffer(), 0)) {
		auto error = GetLastError();
		throw std::system_error(static_cast<int>(error), std::system_category(), "Could not publish owned snapshot [win32=" + std::to_string(error) + "]");
	}
}

}
