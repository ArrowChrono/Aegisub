#include "preferences_options.h"
#include "options.h"
namespace aegisub::gacui {
namespace {
constexpr std::array<char const *, 6> flag_options{
	"Subtitle/Font/Prefer Localized Family Names",
	"Subtitle/Font/Use Contains Matching",
	"Subtitle/Font/Auto Expand List On Input",
	"Subtitle/Font/Compact Vertical Font List",
	"Subtitle/Character Counter/Ignore Whitespace",
	"Subtitle/Character Counter/Ignore Punctuation"};
}
PreferencesOptions ReadPreferencesOptions() {
	PreferencesOptions result;
	for (std::size_t index = 0; index < flag_options.size(); ++index)
		result.flags[index] = OPT_GET(flag_options[index])->GetBool();
	result.font_face = OPT_GET("Subtitle/Edit Box/Font Face")->GetString();
	result.font_size = OPT_GET("Subtitle/Edit Box/Font Size")->GetInt();
	result.find_history = OPT_GET("Limits/Find Replace")->GetInt();
	return result;
}
void ResetPreferencesOptions() {
	for (auto const *option : flag_options)
		OPT_SET(option)->Reset();
	for (auto const *option : {"Subtitle/Edit Box/Font Face", "Subtitle/Edit Box/Font Size", "Limits/Find Replace"})
		OPT_SET(option)->Reset();
	config::opt->Flush();
}
void WritePreferencesOptions(PreferencesOptions const& options) {
	for (std::size_t index = 0; index < flag_options.size(); ++index)
		if (OPT_GET(flag_options[index])->GetBool() != options.flags[index])
			OPT_SET(flag_options[index])->SetBool(options.flags[index]);
	if (OPT_GET("Subtitle/Edit Box/Font Face")->GetString() != options.font_face)
		OPT_SET("Subtitle/Edit Box/Font Face")->SetString(options.font_face);
	if (OPT_GET("Subtitle/Edit Box/Font Size")->GetInt() != options.font_size)
		OPT_SET("Subtitle/Edit Box/Font Size")->SetInt(options.font_size);
	if (OPT_GET("Limits/Find Replace")->GetInt() != options.find_history)
		OPT_SET("Limits/Find Replace")->SetInt(options.find_history);
	config::opt->Flush();
}
}
