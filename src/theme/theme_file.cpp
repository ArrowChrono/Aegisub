#include "theme_file.h"
#include <libaegisub/cajun/elements.h>
#include <libaegisub/cajun/reader.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/io.h>
#include <libaegisub/log.h>
#include <libaegisub/option.h>
#include <libaegisub/option_value.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/string_utils.h>
#include <algorithm>
#include <filesystem>
#include <sstream>

namespace aegisub::theme {
namespace {
namespace fs = std::filesystem;
std::optional<std::string> Contents(fs::path const& path) {
	if (!fs::exists(path)) return {};
	auto stream = agi::io::Open(path, true);
	return std::string(std::istreambuf_iterator<char>(*stream), {});
}
json::UnknownElement Parse(std::string const& bytes) {
	std::istringstream stream(bytes);
	json::UnknownElement root;
	json::Reader::Read(root, stream);
	return root;
}
constexpr std::string_view icon_keys[] = {"Colour/Icons/Foreground", "Colour/Icons/Disabled", "Colour/Icons/Selected", "Colour/Icons/Accent"};
void ReadColours(json::Object const& object, std::string const& prefix, ThemeFile& file) {
	for (auto const& [field, value] : object) {
		if (field.find('/') != std::string::npos) continue;
		auto key = prefix + field;
		auto const& roles = ColorSchemeKeyTable().paired;
		try {
			if (std::ranges::find(roles, key, &SchemeKey::light) != roles.end() || std::ranges::find(icon_keys, key) != std::end(icon_keys)) {
				auto const& literal = static_cast<json::String const&>(value);
				auto color = agi::Color::ParseLiteral(literal);
				if (!color && !(literal.empty() && key.starts_with("Colour/Subtitle/Syntax/Background/"))) throw json::Exception("Invalid colour");
				file.values.emplace(key, color);
			}
			else if (std::ranges::any_of(roles, [&](auto const& role) { return role.light.starts_with(key + "/"); }) || key == "Colour/Icons")
				ReadColours(static_cast<json::Object const&>(value), key + "/", file);
		}
		catch (json::Exception const& error) {
			LOG_W("theme/file") << file.name << "/" << key << ": " << error.what();
		}
	}
}
void WriteColour(json::Object& object, std::string const& key, Overrides const& values, size_t pos = 0) {
	auto end = key.find('/', pos);
	auto field = key.substr(pos, end - pos);
	auto it = values.find(key);
	if (end == std::string::npos) {
		if (it == values.end())
			object.erase(field);
		else {
			auto const& color = it->second;
			object[field] = !color ? std::string{} : color->a ? color->GetAssStyleFormatted()
															  : color->GetHexFormatted();
		}
		return;
	}
	if (!object.contains(field)) {
		if (it == values.end()) return;
		object[field] = json::Object{};
	}
	auto& child = static_cast<json::Object&>(object.at(field));
	WriteColour(child, key, values, end + 1);
	if (child.empty()) object.erase(field);
}
std::string Serialize(ThemeFile const& file) {
	auto root = Parse(file.original.value_or("{}"));
	auto& obj = static_cast<json::Object&>(root);
	obj["Dark"] = file.tone == ThemeTone::Dark;
	if (!file.Custom()) obj.erase("UseLegacyDefaults");
	for (auto const& key : ColorSchemeKeyTable().paired) WriteColour(obj, key.light, file.values);
	for (auto key : icon_keys) WriteColour(obj, std::string(key), file.values);
	std::ostringstream out;
	agi::JsonWriter::Write(obj, out);
	return out.str();
}
}
ColourValue OptionColour(agi::OptionValue const& value, bool builtin) {
	if (value.GetType() == agi::OptionType::Color)
		return builtin ? static_cast<agi::OptionValueColor const&>(value).GetDefault() : value.GetColor();
	auto const& text = builtin ? static_cast<agi::OptionValueString const&>(value).GetDefault() : value.GetString();
	if (text.empty()) return {};
	auto color = agi::Color::ParseLiteral(text);
	if (!color) LOG_W("theme") << "Invalid colour for " << value.GetName();
	return color;
}
ColourValue ThemeFile::Lower(agi::Options& options, SchemeKey const& key) const {
	return OptionColour(*options.Get(key.For(tone)), Custom());
}
ColourValue ThemeFile::Get(agi::Options& options, SchemeKey const& key) const {
	if (auto it = values.find(key.light); it != values.end()) return it->second;
	return Lower(options, key);
}
void ThemeFile::Set(agi::Options& options, SchemeKey const& key, ColourValue value) {
	if (!valid || Legacy()) throw std::logic_error("Theme file cannot be edited");
	if (value == Lower(options, key))
		values.erase(key.light);
	else
		values[key.light] = value;
	dirty = true;
}
ThemeFiles::ThemeFiles(fs::path const& directory, agi::Options *options) : options(options) {
	files.emplace("Light", ThemeFile{.name = "Light", .tone = ThemeTone::Light, .path = directory / "Light.json"});
	files.emplace("Dark", ThemeFile{.name = "Dark", .tone = ThemeTone::Dark, .path = directory / "Dark.json"});
	if (directory.empty()) return;
	std::map<std::string, std::string> names{{"light", "Light"}, {"dark", "Dark"}};
	try {
		if (!fs::exists(directory)) return;
		for (auto const& entry : fs::directory_iterator(directory)) {
			auto path = entry.path();
			if (path.extension() != ".json" || !entry.is_regular_file()) continue;
			auto name = agi::fs::PathToString(path.stem());
			auto folded = agi::util::strings::to_lower_copy(name);
			auto [it, added] = names.emplace(folded, name);
			if (!added && it->second != name) {
				LOG_W("theme/file") << "Ambiguous theme name " << name;
				files.at(it->second).valid = false;
				continue;
			}
			files.try_emplace(name, ThemeFile{.name = name, .tone = ThemeTone::Light, .path = path});
		}
	}
	catch (fs::filesystem_error const& error) {
		LOG_W("theme/file") << error.what();
	}
}
void ThemeFiles::Read(ThemeFile& file) {
	// Absence is a snapshot too. Re-reading it would accept an external creation as our baseline.
	if (file.loaded || !file.valid) return;
	file.loaded = true;
	try {
		file.original = Contents(file.path);
		if (!file.original && !file.Custom()) return;
		if (!file.original) throw json::Exception("File disappeared");
		auto const root = Parse(*file.original);
		auto const& obj = static_cast<json::Object const&>(root);
		if (file.Custom() && !obj.contains("Dark")) throw json::Exception("Missing Dark flag");
		if (obj.contains("Dark")) {
			auto tone = static_cast<json::Boolean const&>(obj.at("Dark")) ? ThemeTone::Dark : ThemeTone::Light;
			if (!file.Custom() && tone != file.tone) throw json::Exception("Dark flag conflicts with reserved name");
			file.tone = tone;
		}
		if (obj.contains("Colour")) ReadColours(static_cast<json::Object const&>(obj.at("Colour")), "Colour/", file);
		// In portable builds the shipped files share the user's theme directory.
		// Keep only intentional overrides before resolving, editing or subscribing.
		if (options != nullptr && !file.Custom() && obj.contains("UseLegacyDefaults") && static_cast<json::Boolean const&>(obj.at("UseLegacyDefaults"))) {
			for (auto const& key : ColorSchemeKeyTable().paired) {
				auto it = file.values.find(key.light);
				if (it != file.values.end() && it->second == OptionColour(*options->Get(key.For(file.tone)), true)) {
					file.values.erase(it);
				}
			}
		}
		return;
	}
	catch (agi::Exception const& error) {
		LOG_W("theme/file") << file.name << ": " << error.GetMessage();
	}
	catch (std::exception const& error) {
		LOG_W("theme/file") << file.name << ": " << error.what();
	}
	file.valid = false;
	file.values.clear();
}
ThemeFile& ThemeFiles::Select(std::string const& name, ThemeTone tone) {
	if (auto it = files.find(name); it != files.end()) {
		Read(it->second);
		if (it->second.valid && it->second.tone == tone) return it->second;
	}
	LOG_W("theme/file") << "Unavailable theme " << name << ", using default";
	auto& fallback = files.at(tone == ThemeTone::Dark ? "Dark" : "Light");
	Read(fallback);
	return fallback;
}
std::vector<ThemeFile *> ThemeFiles::Choices() {
	std::vector<ThemeFile *> result;
	for (auto name : {"Light", "Dark"}) {
		auto& file = files.at(name);
		Read(file);
		result.push_back(&file);
	}
	for (auto& [name, file] : files)
		if (file.Custom()) {
			Read(file);
			if (file.valid) result.push_back(&file);
		}
	return result;
}
void ThemeFiles::Save() {
	struct Write {
		ThemeFile& file;
		std::string bytes;
		std::unique_ptr<agi::io::Save> output;
		void Check() const {
			if (Contents(file.path) != file.original) throw std::runtime_error("Theme changed externally: " + file.name);
		}
	};
	std::vector<Write> writes;
	auto cancel = agi::make_scope_exit([&] { for (auto& w : writes) if (w.output) w.output->Cancel(); });
	for (auto& [name, file] : files)
		if (file.dirty) {
			if (!file.valid || file.Legacy()) throw std::runtime_error("Cannot overwrite theme: " + name);
			writes.push_back({.file = file, .bytes = Serialize(file), .output = {}});
			writes.back().Check();
		}
	for (auto& w : writes) {
		agi::fs::CreateDirectory(w.file.path.parent_path());
		w.output = std::make_unique<agi::io::Save>(w.file.path, true);
		w.output->Get() << w.bytes;
	}
	size_t committed = 0;
	try {
		for (auto& w : writes) {
			w.output->Close([&] { w.Check(); });
			++committed;
		}
	}
	catch (...) {
		std::string failed;
		while (committed) {
			auto& w = writes[--committed];
			try {
				if (Contents(w.file.path) != w.bytes) throw std::runtime_error("External modification");
				if (w.file.original)
					agi::io::SaveWith(w.file.path, [&](std::ostream& out) { out << *w.file.original; }, true);
				else
					fs::remove(w.file.path);
			}
			catch (...) {
				failed += " " + w.file.name;
			}
		}
		if (!failed.empty()) throw std::runtime_error("Could not restore themes:" + failed);
		throw;
	}
	for (auto& w : writes) {
		w.file.original = std::move(w.bytes);
		w.file.dirty = false;
	}
}
}
