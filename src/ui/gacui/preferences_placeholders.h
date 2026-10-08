#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace agi {
class Options;
}

namespace aegisub::gacui {
enum class PreferencesPlaceholderKind { Boolean,
										Integer,
										Decimal,
										Text,
										Choice,
										Directory,
										File,
										Color,
										FontFace,
										FontSize,
										Structure,
										Notice };
struct PreferencesPreviewPage {
	const char *id;
	const char *parent_id;
	const char *label;
	const char *source_guard;
};
struct PreferencesPlaceholderField {
	const char *page_id;
	const char *group;
	const char *label;
	const char *option_key;
	PreferencesPlaceholderKind kind;
	const char *source_guard;
	int source_line;
};
enum class PreferencesPlaceholderStatus { Available,
										  Missing,
										  ModelUnavailable };
struct PreferencesPlaceholderSnapshot {
	std::size_t field_index;
	PreferencesPlaceholderStatus status;
	std::string value;
};
inline constexpr char PreferencesPlaceholderTooltip[] = "编辑界面尚未移植，暂不能在此修改";
std::span<PreferencesPreviewPage const> PreferencesPreviewPages();
std::span<PreferencesPlaceholderField const> PreferencesPlaceholderFields();
std::vector<PreferencesPlaceholderSnapshot> ReadPreferencesPlaceholderSnapshot(agi::Options& options);
}
