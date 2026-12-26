#pragma once

#include <span>

class AssEntry;
class AssFile;
struct lua_State;
namespace Automation4 {
void PreloadAss(lua_State *L);
int ArrayLength(lua_State *L, int index);
int LanguageInteger(lua_State *L, int index);
int AssQuery(lua_State *L, AssFile& file);
int AssQueryBatch(lua_State *L, AssFile& file, std::span<AssEntry *const> lines);
int AssImpact(lua_State *L, AssFile& file);
int AssReferences(lua_State *L, AssFile& file, std::span<AssEntry *const> lines);
int AssCheck(lua_State *L, AssFile *file);
int AssPreview(lua_State *L, AssFile& file);
}
