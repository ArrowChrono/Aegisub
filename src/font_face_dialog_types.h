#pragma once

#include <functional>
#include <cstdint>
#include <optional>
#include <string>

struct FontFaceDialogSelection {
	std::string face_name;
	std::optional<std::uint32_t> selected_family_id;
	int point_size = 10;
	int charset = 1;
	int effective_weight = 400;
	bool bold = false;
	bool italic = false;
	bool underline = false;
	bool has_explicit_weight = false;
	bool has_explicit_italic = false;
	bool face_modified = false;
	bool variant_modified = false;
	bool weight_modified = false;
	bool italic_modified = false;
	bool implicit_variant_pinned = false;
	bool allow_replace_explicit = false;
	bool from_native_dialog = false;
};

struct FontFaceDialogHooks {
	std::function<void(FontFaceDialogSelection const&)> on_preview;

	std::function<void(FontFaceDialogSelection const&)> on_commit;

	std::function<void()> on_revert;
};
