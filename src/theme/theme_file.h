#pragma once
#include "color_scheme_keys.h"
#include <libaegisub/color.h>
#include <libaegisub/fs.h>
#include <map>
#include <optional>

namespace agi {
class Options;
class OptionValue;
}
namespace aegisub::theme {
using ColourValue = std::optional<agi::Color>;
using Overrides = std::map<std::string, ColourValue, std::less<>>;
ColourValue OptionColour(agi::OptionValue const& value, bool builtin = false);
struct ThemeFile {
	std::string name;
	ThemeTone tone;
	agi::fs::path path;
	std::optional<std::string> original;
	Overrides values;
	bool valid = true, dirty = false, loaded = false;
	bool Custom() const { return name != "Light" && name != "Dark"; }
	bool Legacy() const { return name == "Light" && !original && valid; }
	ColourValue Lower(agi::Options& options, SchemeKey const& key) const;
	ColourValue Get(agi::Options& options, SchemeKey const& key) const;
	void Set(agi::Options& options, SchemeKey const& key, ColourValue value);
};
class ThemeFiles {
	agi::Options *options;
	std::map<std::string, ThemeFile, std::less<>> files;
	void Read(ThemeFile& file);

	public:
	explicit ThemeFiles(agi::fs::path const& directory, agi::Options *options = nullptr);
	ThemeFile& Select(std::string const& name, ThemeTone tone);
	std::vector<ThemeFile *> Choices();
	void Save();
};
}
