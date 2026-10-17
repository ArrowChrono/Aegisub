#include "localization.h"

#include "options.h"

#include <boost/locale/generator.hpp>
#include <boost/locale/message.hpp>

#include <algorithm>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string_view>

#include <libaegisub/path.h>

namespace aegisub::gacui {
namespace {

constexpr char catalog_domain[] = "aegisub";

vl::WString Wide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

bool ValidLanguageCode(std::string_view language) {
	if (language.empty())
		return false;
	return std::ranges::all_of(language, [](unsigned char c) {
		return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '@';
	});
}

std::string PreferredLanguage(std::vector<std::string> const& languages) {
	if (languages.empty())
		return "en_US";
	auto preferred = Narrow(vl::Locale::UserDefault().GetName());
	std::ranges::replace(preferred, '-', '_');
	if (preferred == "sr_Latn_RS")
		preferred = "sr_RS@latin";
	if (std::ranges::find(languages, preferred) != languages.end())
		return preferred;
	auto const separator = preferred.find_first_of("_@");
	if (separator != std::string::npos) {
		auto const base_language = preferred.substr(0, separator);
		auto match = std::ranges::find_if(languages, [&](std::string const& language) {
			return language == base_language || language.starts_with(base_language + "_") || language.starts_with(base_language + "@");
		});
		if (match != languages.end())
			return *match;
	}
	return "en_US";
}

class GacuiTranslationService final : public TranslationService {
	mutable std::mutex mutex;
	std::locale locale = std::locale::classic();

	std::locale LocaleSnapshot() const {
		std::scoped_lock lock{mutex};
		return locale;
	}

	public:
	void SetLocale(std::locale const& value) {
		std::scoped_lock lock{mutex};
		locale = value;
	}

	std::string Translate(std::string const& msgid) const override {
		return boost::locale::translate(msgid).str(LocaleSnapshot());
	}

	std::string TranslatePlural(std::string const& msgid, std::string const& msgid_plural, unsigned long n) const override {
		using count_type = boost::locale::count_type;
		if constexpr (std::numeric_limits<unsigned long>::digits > std::numeric_limits<count_type>::digits) {
			if (n > static_cast<unsigned long>(std::numeric_limits<count_type>::max()))
				throw std::out_of_range("Plural count exceeds the Boost.Locale count range.");
		}
		return boost::locale::translate(msgid, msgid_plural, static_cast<count_type>(n)).str(LocaleSnapshot());
	}
};

GacuiTranslationService& TranslationServiceInstance() {
	static GacuiTranslationService service;
	return service;
}

std::vector<std::string> AvailableLanguages(agi::fs::path const& directory) {
	std::vector<std::string> languages{"en_US"};
	if (!std::filesystem::exists(directory))
		return languages;

	for (auto const& entry : std::filesystem::directory_iterator(directory)) {
		if (!entry.is_directory())
			continue;
		auto const language = agi::fs::PathToString(entry.path().filename());
		if (!ValidLanguageCode(language))
			continue;
		if (std::filesystem::is_regular_file(entry.path() / "LC_MESSAGES" / (std::string{catalog_domain} + ".mo")))
			languages.push_back(language);
	}
	std::ranges::sort(languages);
	languages.erase(std::ranges::unique(languages).begin(), languages.end());
	return languages;
}

bool HasCatalog(agi::fs::path const& directory, std::string const& language) {
	return ValidLanguageCode(language) && std::filesystem::is_regular_file(directory / language / "LC_MESSAGES" / (std::string{catalog_domain} + ".mo"));
}

RuntimeLocaleHost CreateRuntimeLocaleHost(std::function<agi::fs::path()> const& catalog_directory) {
	return {
		.get_available_languages = [catalog_directory] { return AvailableLanguages(catalog_directory()); },
		.find_preferred_language = [](std::vector<std::string> const& languages) { return PreferredLanguage(languages); },
		.initialize_language = [catalog_directory](std::string const& language) {
			auto const directory = catalog_directory();
			if (language != "en_US" && !HasCatalog(directory, language))
				throw std::invalid_argument("Cannot initialize an unsupported GacUI locale.");

			boost::locale::generator generator;
			generator.categories(boost::locale::category_t::message);
			generator.add_messages_path(agi::fs::PathToString(directory));
			generator.add_messages_domain(catalog_domain);
			auto locale_name = language;
			auto const modifier = locale_name.find('@');
			locale_name.insert(modifier == std::string::npos ? locale_name.size() : modifier, ".UTF-8");
			auto locale = generator.generate(locale_name);
			TranslationServiceInstance().SetLocale(locale);
			TranslationContext::SetDefault(&TranslationServiceInstance());
			TranslationContext::Set(&TranslationServiceInstance());

			if (auto application = vl::presentation::controls::GetApplication())
				application->SetLocale(vl::Locale{Wide(SdkLocaleName(language))}); },
		.has_language = [catalog_directory](std::string const& language) { return language == "en_US" || HasCatalog(catalog_directory(), language); }};
}

} // namespace

GacuiLocalizationHost::GacuiLocalizationHost(agi::fs::path directory)
	: catalog_directory([directory = std::move(directory)] { return directory; }) {}

GacuiLocalizationHost::GacuiLocalizationHost(std::function<agi::fs::path()> directory)
	: catalog_directory(std::move(directory)) {
	if (!catalog_directory)
		throw std::invalid_argument("A catalog directory provider is required.");
}

RuntimeLocaleHost GacuiLocalizationHost::BuildRuntimeLocaleHost() const {
	return CreateRuntimeLocaleHost(catalog_directory);
}

RuntimeLocaleHost BuildGacuiRuntimeLocaleHost() {
	return GacuiLocalizationHost{[] { return config::path->Decode("?data/locale/"); }}.BuildRuntimeLocaleHost();
}

std::string SdkLocaleName(std::string const& language) {
	if (!ValidLanguageCode(language))
		throw std::invalid_argument("Invalid application language code.");
	if (language == "sr_RS@latin")
		return "sr-Latn-RS";
	auto result = language;
	std::ranges::replace(result, '_', '-');
	return result;
}

vl::WString TranslateText(vl::WString const& text) {
	return Wide(TranslationContext::Get().Translate(Narrow(text)));
}

vl::WString Tr(char const *source) {
	if (!source)
		throw std::invalid_argument("A gettext msgid cannot be null.");
	return TranslateText(Wide(source));
}

} // namespace aegisub::gacui
