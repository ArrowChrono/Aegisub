// Copyright (c) 2010, Amar Takhar <verm@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

/// @file option.cpp
/// @brief Option interface.
/// @ingroup libaegisub

#include "libaegisub/option.h"
#include "libaegisub/command_button_config.h"

#include "libaegisub/cajun/reader.h"
#include "libaegisub/cajun/writer.h"
#include "libaegisub/cajun/elements.h"
#include "libaegisub/cajun/visitor.h"

#include "libaegisub/exception.h"
#include "libaegisub/fs.h"
#include "libaegisub/io.h"
#include "libaegisub/log.h"
#include "libaegisub/option_value.h"
#include "libaegisub/make_unique.h"
#include "libaegisub/string_utils.h"

#include <boost/interprocess/streams/bufferstream.hpp>
#include <algorithm>
#include <cassert>
#include <memory>

namespace {
using namespace agi;

DEFINE_EXCEPTION(OptionJsonValueError, Exception);

class ConfigVisitor final : public json::ConstVisitor {
	std::vector<std::unique_ptr<OptionValue>> values;

	/// Option name prefix to add to read names
	std::string name;

	/// Log errors rather than throwing them, for when loading user config files
	/// (as a bad user config file shouldn't make the program fail to start)
	bool ignore_errors;
	std::vector<std::unique_ptr<OptionValue>> const& defaults;

	void Error(const char *message) {
		if (ignore_errors)
			LOG_E("option/load/config_visitor") << "Error loading option from user configuration: " << message;
		else
			throw OptionJsonValueError(message);
	}

	template <class OptionValueType>
	void ReadArray(json::Array const& src) {
		typename OptionValueType::value_type arr;
		arr.reserve(src.size());
		for (json::Object const& obj : src)
			arr.push_back((typename OptionValueType::value_type::value_type)(obj.begin()->second));

		values.push_back(agi::make_unique<OptionValueType>(name, std::move(arr)));
	}

	void Visit(const json::Object& object) {
		auto old_name = name;
		for (auto const& obj : object) {
			name = old_name + (old_name.empty() ? "" : "/") + obj.first;
			obj.second.Accept(*this);
		}
		name = old_name;
	}

	void Visit(const json::Array& array) {
		if (array.empty()) {
			if (!ignore_errors)
				return Error("Cannot infer the type of an empty array");

			auto const existing = std::ranges::lower_bound(defaults, name, {}, &OptionValue::GetName);
			if (existing == defaults.end() || (*existing)->GetName() != name)
				return;

			switch ((*existing)->GetType()) {
				case OptionType::ListString: ReadArray<OptionValueListString>(array); break;
				case OptionType::ListInt: ReadArray<OptionValueListInt>(array); break;
				case OptionType::ListDouble: ReadArray<OptionValueListDouble>(array); break;
				case OptionType::ListBool: ReadArray<OptionValueListBool>(array); break;
				case OptionType::ListColor: ReadArray<OptionValueListColor>(array); break;
				default: break;
			}
			return;
		}

		json::Object const& front = array.front();
		if (front.size() != 1)
			return Error("Invalid array member");

		auto const& array_type = front.begin()->first;
		for (json::Object const& obj : array) {
			if (obj.size() != 1)
				return Error("Invalid array member");
			if (obj.begin()->first != array_type)
				return Error("Attempt to insert value into array of wrong type");
		}

		if (array_type == "string")
			ReadArray<OptionValueListString>(array);
		else if (array_type == "int")
			ReadArray<OptionValueListInt>(array);
		else if (array_type == "double")
			ReadArray<OptionValueListDouble>(array);
		else if (array_type == "bool")
			ReadArray<OptionValueListBool>(array);
		else if (array_type == "color")
			ReadArray<OptionValueListColor>(array);
		else
			Error("Array type not handled");
	}

	void Visit(int64_t number) {
		values.push_back(agi::make_unique<OptionValueInt>(name, number));
	}

	void Visit(double number) {
		values.push_back(agi::make_unique<OptionValueDouble>(name, number));
	}

	void Visit(const json::String& string) {
		// The retired spectrum palette has no HSL entries. Leave the active
		// default in place when an installer or user profile still selects it.
		if (!defaults.empty() && name == "Colour/Audio Display/Spectrum" && string == "Ember") {
			return;
		}
		// Only registered, inheritable backgrounds retain their literal spelling.
		if (!defaults.empty() && (name.starts_with("Colour/Subtitle/Syntax/Background/") ||
		                          name.starts_with("Colour/Dark/Subtitle/Syntax/Background/"))) {
			auto const existing = std::ranges::lower_bound(defaults, name, {}, &OptionValue::GetName);
			if (existing != defaults.end() && (*existing)->GetName() == name && (*existing)->GetType() == OptionType::String) {
				if (!string.empty() && !Color::ParseLiteral(string))
					return Error(("Invalid optional colour for " + name).c_str());
				values.push_back(agi::make_unique<OptionValueString>(name, string));
				return;
			}
		}
		if (name == "App/Light Theme" || name == "App/Dark Theme") {
			values.push_back(agi::make_unique<OptionValueString>(name, string));
			return;
		}
		size_t size = string.size();
		if ((size == 4 && string[0] == '#') ||
			(size == 7 && string[0] == '#') ||
			(size >= 10 && agi::util::strings::starts_with(string, "rgb(")) ||
			((size == 9 || size == 10) && agi::util::strings::starts_with(string, "&H")))
		{
			values.push_back(agi::make_unique<OptionValueColor>(name, string));
		} else {
			values.push_back(agi::make_unique<OptionValueString>(name, string));
		}
	}

	void Visit(bool boolean) {
		values.push_back(agi::make_unique<OptionValueBool>(name, boolean));
	}

	void Visit(const json::Null& null) {
		Error("Attempt to read null value");
	}

public:
	ConfigVisitor(bool ignore_errors, std::vector<std::unique_ptr<OptionValue>> const& defaults)
		: ignore_errors(ignore_errors), defaults(defaults) {}
	std::vector<std::unique_ptr<OptionValue>> Values() { return std::move(values); }
};

/// @brief Write an option to a json object
/// @param[out] obj  Parent object
/// @param[in] path  Path option should be stored in.
/// @param[in] value Value to write.
void put_option(json::Object &obj, const std::string &path, json::UnknownElement value) {
	std::string::size_type pos = path.find('/');
	// Not having a '/' denotes it is a leaf.
	if (pos == std::string::npos) {
		assert(obj.find(path) == obj.end());
		obj[path] = std::move(value);
	}
	else
		put_option(obj[path.substr(0, pos)], path.substr(pos + 1), std::move(value));
}

template<class T>
void put_array(json::Object &obj, const std::string &path, const char *element_key, std::vector<T> const& value) {
	json::Array array;
	array.resize(value.size());
	for (size_t i = 0, size = value.size(); i < size; ++i)
		static_cast<json::Object&>(array[i])[element_key] = (json::UnknownElement)value[i];
	put_option(obj, path, std::move(array));
}

struct option_name_cmp {
	bool operator()(std::unique_ptr<OptionValue> const& a, std::unique_ptr<OptionValue> const& b) const {
		return a->GetName() < b->GetName();
	}

	bool operator()(std::unique_ptr<OptionValue> const& a, std::string const& b) const {
		return a->GetName() < b;
	}

	bool operator()(std::unique_ptr<OptionValue> const& a, const char *b) const {
		return a->GetName() < b;
	}
};

}

namespace agi {

Options::Options(agi::fs::path const& file, std::pair<const char *, size_t> default_config, const OptionSetting setting)
: config_file(file)
, setting(setting)
{
	LOG_D("agi/options") << "New Options object";
	boost::interprocess::ibufferstream stream(default_config.first, default_config.second);
	LoadConfig(stream);
}

Options::~Options() {
	if ((setting & FLUSH_SKIP) == FLUSH_SKIP)
		return;
	try {
		Flush();
	}
	catch (fs::FileSystemError const& error) {
		LOG_E("option/save") << error.GetMessage();
	}
}

void Options::ConfigUser() {
	try {
		LoadConfig(*io::Open(config_file), true);
	}
	catch (fs::FileNotFound const&) {
		return;
	}
}

void Options::LoadConfig(std::istream& stream, bool ignore_errors) {
	json::UnknownElement config_root;

	try {
		json::Reader::Read(config_root, stream);
	} catch (json::Reader::ParseException& e) {
		LOG_E("option/load") << "json::ParseException: " << e.what() << ", Line/offset: " << e.m_locTokenBegin.m_nLine + 1 << '/' << e.m_locTokenBegin.m_nLineOffset + 1;
		return;
	} catch (json::Exception& e) {
		LOG_E("option/load") << "json::Exception: " << e.what();
		return;
	}

	ConfigVisitor config_visitor(ignore_errors, values);
	config_root.Accept(config_visitor);

	auto new_values = config_visitor.Values();
	if (ignore_errors) {
		// Preserve rollback settings outside the registry. Remove moved entries
		// before sorting and searching the remaining values for migrations.
		inactive_values.clear();
		for (auto& value : new_values) {
			auto const& key = value->GetName();
			if (key != "App/Auto/Check For Updates" && key != "Version/Next Check" &&
				key != "Path/Dictionary" && !key.starts_with("Tool/Spell Checker/") && !key.starts_with("Tool/Thesaurus/")) {
				continue;
			}
			if (std::ranges::binary_search(values, key, {}, &OptionValue::GetName)) continue;
			inactive_values.push_back(std::move(value));
		}
		std::erase(new_values, nullptr);
	}
	if (new_values.empty()) return;

	sort(begin(new_values), end(new_values), option_name_cmp());

	if (values.empty()) {
		values = std::move(new_values);
		return;
	}

	auto src_it = begin(new_values), src_end = end(new_values);
	auto dst_it = begin(values), dst_end = end(values);

	while (src_it != src_end && dst_it != dst_end) {
		int cmp = (*src_it)->GetName().compare((*dst_it)->GetName());
		if (cmp < 0) // Option doesn't exist in defaults so skip
			++src_it;
		else if (cmp > 0)
			++dst_it;
		else {
			if (ignore_errors) {
				try {
					if ((*dst_it)->GetName() == "Subtitle/Edit Box/Command Buttons/Commands" &&
						(*dst_it)->GetType() == OptionType::ListString && (*src_it)->GetType() == OptionType::String)
						(*dst_it)->SetListString(command_buttons::LoadCommandButtonCommands(**src_it));
					else
						(*dst_it)->Set((*src_it).get());
				}
				catch (agi::InternalError const& e) {
					LOG_E("option/load/config_visitor") << "Error loading option from user configuration: " << e.GetMessage();
				}
			}
			else {
				*dst_it = std::move(*src_it);
			}
			++src_it;
			++dst_it;
		}
	}

	auto find = [](auto const& list, const char *name, OptionType type) -> OptionValue * {
		auto it = std::ranges::lower_bound(list, name, {}, &OptionValue::GetName);
		return it != list.end() && (*it)->GetName() == name && (*it)->GetType() == type ? it->get() : nullptr;
	};
	if (ignore_errors) {
		constexpr auto native_grid = "Subtitle/Grid/Native/Enabled";
		if (!find(new_values, native_grid, OptionType::Bool)) {
			auto const *legacy = find(new_values, "Subtitle/Grid/Skia/Enabled", OptionType::Bool);
			auto *native = find(values, native_grid, OptionType::Bool);
			if (legacy && native) native->SetBool(legacy->GetBool());
		}

		// Calibrated spectrum profiles kept the volume independent of vertical
		// zoom even with Link checked. Restore that volume when relinking, before
		// AudioLevels can interpret a stale zoom as the saved playback level.
		auto const *mode = find(new_values, "Audio/Renderer/Spectrum/Level Mode", OptionType::Int);
		if (mode && mode->GetInt() == 1) {
			auto const *spectrum = find(values, "Audio/Spectrum", OptionType::Bool);
			auto const *link = find(values, "Audio/Link", OptionType::Bool);
			auto const *volume = find(values, "Audio/Volume", OptionType::Int);
			auto *zoom = find(values, "Audio/Zoom/Vertical", OptionType::Int);
			if (spectrum && spectrum->GetBool() && link && link->GetBool() && volume && zoom) {
				zoom->SetInt(std::clamp<int64_t>(volume->GetInt(), 1, 100));
			}
		}
	}
}

OptionValue *Options::Get(const char *name) {
	auto index = lower_bound(begin(values), end(values), name, option_name_cmp());
	if (index != end(values) && (*index)->GetName() == name)
		return index->get();

	LOG_E("option/get") << "agi::Options::Get Option not found: (" << name << ")";
	throw agi::InternalError("Option value not found: " + std::string(name));
}

void Options::Flush() const {
	json::Object obj_out;

	auto write = [&](auto const& ov) {
		switch (ov->GetType()) {
			case OptionType::String:
				put_option(obj_out, ov->GetName(), ov->GetString());
				break;

			case OptionType::Int:
				put_option(obj_out, ov->GetName(), ov->GetInt());
				break;

			case OptionType::Double:
				put_option(obj_out, ov->GetName(), ov->GetDouble());
				break;

			case OptionType::Color: {
				auto const& color = ov->GetColor();
				put_option(obj_out, ov->GetName(), color.a == 0 ? color.GetRgbFormatted() : color.GetAssStyleFormatted());
				break;
			}

			case OptionType::Bool:
				put_option(obj_out, ov->GetName(), ov->GetBool());
				break;

			case OptionType::ListString:
				put_array(obj_out, ov->GetName(), "string", ov->GetListString());
				break;

			case OptionType::ListInt:
				put_array(obj_out, ov->GetName(), "int", ov->GetListInt());
				break;

			case OptionType::ListDouble:
				put_array(obj_out, ov->GetName(), "double", ov->GetListDouble());
				break;

			case OptionType::ListColor:
				put_array(obj_out, ov->GetName(), "color", ov->GetListColor());
				break;

			case OptionType::ListBool:
				put_array(obj_out, ov->GetName(), "bool", ov->GetListBool());
				break;
		}
	};
	for (auto const& value : values) write(value);
	for (auto const& value : inactive_values) write(value);

	io::Save file(config_file);
	try {
		JsonWriter::Write(obj_out, file.Get());
		file.Close();
	}
	catch (...) {
		file.Cancel();
		throw;
	}
}

} // namespace agi
