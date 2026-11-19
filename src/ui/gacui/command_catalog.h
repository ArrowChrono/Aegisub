#pragma once

#include <map>
#include <string>
#include <string_view>

namespace aegisub::gacui {

struct NativeBitmapFrames;

struct CommandDescriptor {
	std::string id;
	std::string label;
	std::string help;
	bool repeat = false;
	NativeBitmapFrames const *toolbar_icon = nullptr;
};

// Keys are serialized IDs. Aliases carry the same canonical descriptor.
using CommandCatalog = std::map<std::string, CommandDescriptor, std::less<>>;

CommandDescriptor DescribeGacCommand(std::string_view id, std::string label, bool repeat = false, std::string help = {});

struct EditorCommandState {
	bool exists = false;
	bool enabled = false;
	bool checked = false;
};

} // namespace aegisub::gacui
