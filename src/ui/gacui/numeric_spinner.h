#pragma once

#include <Vlpp.h>

namespace aegisub::gacui::generated {
class NumericSpinner;
}

namespace aegisub::gacui {
vl::Nullable<double> ParseNumericText(vl::WString const& text, vl::vint decimal_places);
void ConfigureNumericSpinner(generated::NumericSpinner& spinner);
}
