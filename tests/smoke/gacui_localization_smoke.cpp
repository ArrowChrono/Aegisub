#include "ui/gacui/localization.h"

#include "translation_service.h"

#include <libaegisub/fs.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <iostream>
#include <locale>
#include <stdexcept>
#include <string>
#include <thread>

void GuiMain() {
	throw std::logic_error("Localization smoke must not initialize the GacUI GUI.");
}

namespace {

void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}

std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

} // namespace

int main(int argc, char **argv) {
	try {
		if (argc != 2)
			throw std::runtime_error("Expected the locale catalog directory as the only argument.");

		auto runtime_locale_host = [&] {
			aegisub::gacui::GacuiLocalizationHost host{agi::fs::PathFromString(argv[1])};
			return host.BuildRuntimeLocaleHost();
		}();
		auto const languages = runtime_locale_host.get_available_languages();
		Require(runtime_locale_host.has_language("en_US"), "en_US must be supported without a catalog.");
		Require(runtime_locale_host.has_language("zh_CN"), "The provided zh_CN catalog must be supported.");
		Require(runtime_locale_host.has_language("sr_RS@latin"), "The provided Serbian Latin catalog must be supported.");
		Require(!runtime_locale_host.has_language("xx_YY"), "An absent catalog must not be reported as supported.");
		Require(std::ranges::find(languages, "zh_CN") != languages.end(), "The installed zh_CN catalog must be enumerated.");

		auto const global_locale_before = std::locale{};
		runtime_locale_host.initialize_language("zh_CN");
		Require(std::locale{} == global_locale_before, "Selecting a UI language must not change the process C++ locale.");
		TranslationContext::Reset();
		runtime_locale_host.initialize_language("sr_RS@latin");
		TranslationContext::Reset();
		Require(Narrow(aegisub::gacui::Tr("Cancel")) == "&Otkaži", "The Serbian Latin catalog must load with its POSIX locale modifier.");
		runtime_locale_host.initialize_language("zh_CN");
		TranslationContext::Reset();
		Require(Narrow(aegisub::gacui::Tr("Cancel")) == "取消", "Tr must use the selected gettext catalog.");
		Require(Narrow(aegisub::gacui::Tr("Missing GAC msgid")) == "Missing GAC msgid", "A missing msgid must fall back to its source text.");
		Require(TranslationContext::Get().TranslatePlural("Selection was set to one line", "Selection was set to %u lines", 1) == "所选被设为 %u 行",
				"The zh_CN catalog must translate the singular plural-form branch.");
		Require(TranslationContext::Get().TranslatePlural("Selection was set to one line", "Selection was set to %u lines", 3) == "所选被设为 %u 行",
				"The zh_CN catalog must translate the plural-form branch.");
		Require(aegisub::gacui::FormatTr("\nLoad audio file: {}", std::string{"sample.wav"}) == "\n加载音频文件：sample.wav",
				"FormatTr must translate a real catalog msgid before formatting its argument.");
		Require(aegisub::gacui::FormatTr("Missing formatted value {}", 3) == "Missing formatted value 3",
				"FormatTr must format an untranslated msgid after applying the source fallback.");
		Require(aegisub::gacui::SdkLocaleName("zh_CN") == "zh-CN", "The SDK locale must use the GacUI hyphenated locale name.");
		Require(aegisub::gacui::SdkLocaleName("en_US") == "en-US", "The English SDK locale must use the GacUI locale name.");
		Require(aegisub::gacui::SdkLocaleName("sr_RS@latin") == "sr-Latn-RS", "The Serbian Latin catalog must map to its SDK language tag.");

		auto worker_translation = std::string{};
		std::thread worker([&] {
			TranslationContext::Reset();
			worker_translation = Narrow(aegisub::gacui::Tr("Cancel"));
		});
		worker.join();
		Require(worker_translation == "取消", "Worker threads must use the process default translator after Reset.");

		NullTranslationService thread_override;
		TranslationContext::Set(&thread_override);
		Require(Narrow(aegisub::gacui::Tr("Cancel")) == "Cancel", "A thread-local translator must override the process default.");
		TranslationContext::Reset();
		Require(Narrow(aegisub::gacui::Tr("Cancel")) == "取消", "Reset must restore the process default translator.");

		TranslationContext::ResetDefault();
		TranslationContext::Reset();
		Require(Narrow(aegisub::gacui::Tr("Cancel")) == "Cancel", "ResetDefault must restore source-text translation.");
		runtime_locale_host.initialize_language("zh_CN");
		TranslationContext::Reset();
		Require(Narrow(aegisub::gacui::Tr("Cancel")) == "取消", "Initializing a catalog must restore the process default translator.");

		runtime_locale_host.initialize_language("en_US");
		TranslationContext::Reset();
		Require(Narrow(aegisub::gacui::Tr("Cancel")) == "Cancel", "The en_US source locale must return source text.");
		Require(TranslationContext::Get().TranslatePlural("Selection was set to one line", "Selection was set to %u lines", 1) == "Selection was set to one line",
				"The en_US plural service must select the singular source msgid.");
		Require(TranslationContext::Get().TranslatePlural("Selection was set to one line", "Selection was set to %u lines", 3) == "Selection was set to %u lines",
				"The en_US plural service must select the plural source msgid.");
		std::cout << "PASS GacuiLocalizationSharedGettextHost\n";
		return 0;
	} catch (std::exception const& error) {
		std::cerr << "FAIL GacuiLocalizationSharedGettextHost: " << error.what() << '\n';
		return 1;
	}
}
