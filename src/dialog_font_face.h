#pragma once

#include "font_face_dialog_types.h"
#include <cstdint>
#include <optional>
#include <string>

struct FontFamilySelectionModel;
class wxWindow;

/// Show Aegisub's custom selector using localized or English catalog names as
/// configured. If the catalog is empty, the selector uses enumerated fallback
/// names. The displayed face name is also the exact face name returned for ASS
/// writing.
///
/// Returns the selection that was made permanent, or nullopt if the dialog was
/// cancelled. On OK the hooks have already committed it, so callers must not
/// apply the returned selection a second time.
std::optional<FontFaceDialogSelection> ShowFontFaceDialog(
	wxWindow *parent,
	FontFaceDialogSelection const& initial,
	FontFamilySelectionModel const& font_model,
	FontFaceDialogHooks hooks = {});
