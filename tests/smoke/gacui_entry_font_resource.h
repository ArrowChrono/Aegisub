#pragma once

#include <libaegisub/cajun/elements.h>
#include <libaegisub/fs.h>

#include <Windows.h>

#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace aegisub::gacui::smoke {

class EntryPrivateFontResource final {
	agi::fs::path path;
	bool loaded = false;
	std::uint64_t load_count = 0;
	std::uint64_t remove_count = 0;

	public:
	explicit EntryPrivateFontResource(agi::fs::path const& artifacts)
		: path(artifacts / agi::fs::PathFromString("font-catalog/regular.ttf")) {}
	EntryPrivateFontResource(EntryPrivateFontResource const&) = delete;
	EntryPrivateFontResource& operator=(EntryPrivateFontResource const&) = delete;
	~EntryPrivateFontResource() {
		if (loaded)
			RemoveFontResourceExW(path.c_str(), FR_PRIVATE, nullptr);
	}

	void Apply(std::string_view action) {
		if (action == "font-add") {
			if (loaded)
				throw std::runtime_error("The owned private font is already registered");
			if (!AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr))
				throw std::runtime_error("Could not register the owned private font fixture");
			loaded = true;
			++load_count;
		}
		else if (action == "font-remove") {
			if (!loaded)
				throw std::runtime_error("The owned private font is not registered");
			if (!RemoveFontResourceExW(path.c_str(), FR_PRIVATE, nullptr))
				throw std::runtime_error("Could not unregister the owned private font fixture");
			loaded = false;
			++remove_count;
		}
		else
			throw std::runtime_error("Unknown private font resource action");
		GdiFlush();
	}

	void RequireReleased() const {
		if (loaded || load_count != remove_count)
			throw std::runtime_error("The entry exited without checked private font removal");
	}

	[[nodiscard]] json::Object Observe() const {
		json::Object result;
		result["loaded"] = loaded;
		result["load_count"] = static_cast<json::Integer>(load_count);
		result["remove_count"] = static_cast<json::Integer>(remove_count);
		result["system_install"] = false;
		return result;
	}
};

}
