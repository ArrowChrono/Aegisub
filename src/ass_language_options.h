#pragma once

#include "ass/binder.h"
#include "options.h"

#include <wx/string.h>
#include <wx/translation.h>

namespace aegisub::ass {
inline LanguageTargets SelectedLanguageTargets() {
	return {.libass = OPT_GET("App/ASS Language Targets/libass")->GetBool(),
			.vsfilter = OPT_GET("App/ASS Language Targets/VSFilter")->GetBool(),
			.mod = OPT_GET("App/ASS Language Targets/VSFilterMod")->GetBool()};
}

inline wxString TargetName(Target target) {
	switch (target) {
		case Target::Libass: return wxS("libass");
		case Target::VSFilter: return wxS("VSFilter");
		case Target::VSFilterMod: return wxS("VSFilterMod");
		case Target::Unspecified: return _("Syntax");
	}
	return {};
}
}
