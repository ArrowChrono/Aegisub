#pragma once

#include <windows.h>
#include <usp10.h>

#include <string>
#include <string_view>

namespace font_collector::gdi {
HRESULT AppendMissingGlyphs(HDC dc, std::wstring_view text, std::string& missing,
							decltype(&ScriptGetCMap) get_cmap = ScriptGetCMap,
							decltype(&GetGlyphIndicesW) get_indices = GetGlyphIndicesW);
}
