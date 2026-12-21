#pragma once

namespace agi {
struct Context;
}
class AssLanguageActions;
class wxDialog;

void PlaceAssDialogBesideVideo(wxDialog& dialog, agi::Context& context);
void BindAssVideoInspector(AssLanguageActions& editor, agi::Context& context);
