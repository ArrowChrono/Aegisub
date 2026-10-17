#pragma once

#include "runtime_locale_host.h"
#include "translation_service.h"

#include <GacUI.h>

#include <format>
#include <functional>
#include <string>
#include <utility>

#include <libaegisub/fs_fwd.h>

namespace aegisub::gacui {

class GacuiLocalizationHost {
	std::function<agi::fs::path()> catalog_directory;

	public:
	explicit GacuiLocalizationHost(agi::fs::path catalog_directory);
	explicit GacuiLocalizationHost(std::function<agi::fs::path()> catalog_directory);
	RuntimeLocaleHost BuildRuntimeLocaleHost() const;
};

RuntimeLocaleHost BuildGacuiRuntimeLocaleHost();
std::string SdkLocaleName(std::string const& language);
vl::WString TranslateText(vl::WString const& text);
vl::WString Tr(char const *source);

constexpr char const *N_(char const *source) {
	return source;
}

template <typename... Args>
std::string FormatTr(char const *msgid, Args&&...args) {
	return std::vformat(_(msgid), std::make_format_args(args...));
}

template <typename T>
void BindLocalization(T& layout) {
	layout.SetLocalize(TranslateText);
}

} // namespace aegisub::gacui
