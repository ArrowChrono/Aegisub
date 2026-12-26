#include <gtest/gtest.h>
#include "../../src/automation/lua_ass.h"
#include "ass_language_cases.h"
#include <lua.hpp>
#include <memory>

namespace {
void RunAssScript(char const *script) {
	std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(), lua_close);
	auto L = state.get();
	ASSERT_NE(nullptr, L);
	luaL_openlibs(L);
	Automation4::PreloadAss(L);
	ASSERT_EQ(0, lua_gettop(L));
	lua_pushstring(L, ass_cases::E13);
	lua_setglobal(L, "damaged");
	lua_pushstring(L, ass_cases::O12);
	lua_setglobal(L, "nested");
	ASSERT_EQ(0, luaL_dostring(L, script)) << lua_tostring(L, -1);
}
}
TEST(lua_ass_module, snapshot_offsets_use_scalar_boundaries) {
	RunAssScript(R"lua(
 local ass = require'aegisub.ass'
 local doc = ass.parse([[甲😀{\blur2}e]] .. string.char(204,129))
 local tag = doc:find('blur')
 assert(tag.span.start == 8 and doc:utf16_offset(tag.span.start) == 4)
 assert(doc:byte_offset(4) == tag.span.start)
 assert(doc:utf16_offset(18) == 13 and doc:byte_offset(13) == 18)
 assert(doc:utf16_offset(0) == 0 and doc:byte_offset(0) == 0)
 assert(not pcall(function() doc:byte_offset(2) end))
 assert(not pcall(function() doc:utf16_offset(4) end))
 assert(not pcall(function() doc:byte_offset(14) end))
 assert(not pcall(function() doc:utf16_offset(-1) end))
 for _, convert in ipairs({doc.byte_offset, doc.utf16_offset}) do
   for _, offset in ipairs({-2147483649, 2147483648, 2^64}) do
     local ok, err = pcall(convert, doc, offset)
     assert(not ok and err:find('invalid_text_offset', 1, true), err)
   end
   local ok, err = pcall(convert, doc, 0.5)
   assert(not ok and err:find('expected_integer', 1, true), err)
 end
 local broken = ass.parse('a' .. string.char(255) .. 'x')
 assert(broken:byte_offset(1) == 1)
 assert(not pcall(function() broken:utf16_offset(3) end))
 )lua");
}

TEST(lua_ass_module, projection_and_lifetime) {
	for (int i = 0; i < 2; ++i) RunAssScript(R"lua(
 local ass=require'aegisub.ass'
 assert(ass==require'aegisub.ass')
 assert(not ass.marker)
 ass.marker=true
 local d=ass.parse(damaged)
 local b=d:blocks()
 assert(#b==6 and b[6].kind=='error' and b[6].span.start==27)
 local t=d:find('blur')
 assert(t.value==1 and t.span.start==4 and t.value_span.start==9 and t.block_index==2)
 assert(not d:find('blur',{block='initial'}))
 assert(not d:find('alpha') and #d:tags('blur')==1)
 assert(d:find('bord').status=='invalid' and not d:find('bord').value)
 assert(not pcall(function() t.value=2 end))
 t.span.start=9
 b[1].kind='error'
 assert(t.span.start==4 and d:blocks()[1].kind=='text')
 local errors=d:diagnostics()
 assert(errors[1].category=='value' and errors[1].severity=='error')
 assert(errors[2].category=='structure' and errors[2].severity=='incomplete')
 assert(errors[1].code=='trailing_characters' and errors[1].span.start==21 and errors[1].span.length==2)
 local e=d:edit()
 d=nil
 collectgarbage(); collectgarbage()
 assert(t.name=='blur' and t.raw==[[\blur1]] and t.raw_value=='1')
 e:set_value(t,1.2)
 assert(e:apply()==[[甲{\blur1.2}乙{\bord8px}丙{\blur2]])
 local n=ass.parse(nested)
 assert(#n:tags()==1 and #n:tags(nil,{transform='include'})==3)
 local inner=n:tags(nil,{transform='only'})
 assert(#inner==2 and inner[1].in_transform and inner[1].name=='clip')
 assert(n:diagnostics()[1].related_spans[1].length==8)
 assert(not pcall(function() n:tags(nil,{transform='typo'}) end))
 assert(not pcall(function() n:find('t',{blok=1}) end))
 assert(not pcall(ass.parse,42))
 )lua");
}

TEST(lua_ass_module, argument_slots_are_owned_and_keep_nested_commas) {
	RunAssScript(R"lua(
 local ass = require'aegisub.ass'
 local doc = ass.parse([[甲{\pos(80,, 100)\t(0,500,\clip(1,2,3,4)\blur3)\fnA, B}乙]])
 local pos = doc:find('pos')
 local args = pos.arguments
 assert(#args == 3 and args[1] == '80' and args[2] == '' and args[3] == ' 100')
 args[1] = '0'
 assert(pos.arguments[1] == '80' and #doc:find('fn').arguments == 0)
 local transform = doc:find('t').arguments
 doc = nil
 collectgarbage()
 assert(#transform == 3 and transform[3] == [[\clip(1,2,3,4)\blur3]])
 )lua");
}

TEST(lua_ass_module, scalar_families) {
	RunAssScript(R"lua(
 local ass=require'aegisub.ass'
 local d=ass.parse([[{\fsp -2.5 \an7\shad0\1a&h0f&\t(\fsp-3)}A|]])
 assert(d:find('fsp').value==-2.5 and d:find('an').value==7)
 local edit=d:edit()
 edit:set_value(d:find('fsp'),-1.25)
 edit:set_value(d:find('an'),9)
 edit:set_value(d:find('1a'),128)
 edit:set_value(d:find('shad'),1.5)
 assert(edit:apply()==[[{\fsp -1.25 \an9\shad1.5\1a&h80&\t(\fsp-3)}A|]])
 local add=ass.parse('B'):edit()
 add:prepend_tag('an',1)
 add:prepend_tag('fsp',-2)
 add:prepend_tag('shad',0)
 assert(add:apply()==[[{\an1\fsp-2\shad0}B]])
 )lua");
}

TEST(lua_ass_module, precise_edits_and_failures) {
	RunAssScript(R"lua(
 local ass=require'aegisub.ass'
 local function fails(code,fn)
   local ok,err=pcall(fn)
   assert(not ok and err:find(code,1,true),tostring(err))
 end
 local scoped=ass.parse([[{\t(\blur6)\bord1\blur2}甲]])
 local static=scoped:find('blur',{block='initial'})
 assert(static.raw==[[\blur2]] and static.span.start==17 and static.value_span.start==22)
 local input=[[{\blur1\t(0,500,\blur6)\bord2.000\vendor42}甲{备注}{\blur3}乙|]]
 local d=ass.parse(input)
 local e=d:edit()
 e:set_value(d:find('blur',{block='initial'}),1.2)
 e:set_value(d:find('bord'),2)
 assert(e:apply()==[[{\blur1.2\t(0,500,\blur6)\bord2.000\vendor42}甲{备注}{\blur3}乙|]])
 assert(e:apply()==e:apply() and d:serialize()==input)
 assert(d:find('vendor42').status=='opaque')
 fails('foreign_node',function() e:remove(ass.parse(input):find('blur')) end)
 fails('unsafe_span',function() e:remove(d:find('vendor42')) end)
 fails('invalid_value',function() e:prepend_tag('alpha',1.5) end)
 fails('unsupported_type',function() e:prepend_tag('fs',2) end)
 local axes=ass.parse([[{\bord2\xbord5\fs20}ABC]])
 fails('unsafe_span',function() axes:edit():set_value(axes:find('fs'),3) end)
 fails('unsafe_span',function() axes:edit():remove(axes:find('fs')) end)
 local change=axes:edit(); change:set_value(axes:find('xbord'),3)
 assert(change:apply()==[[{\bord2\xbord3\fs20}ABC]])
 local remove=axes:edit(); remove:remove(axes:find('xbord'))
 assert(remove:apply()==[[{\bord2\fs20}ABC]])
 assert(not pcall(function() e:prepend_tag('blur','2') end))
 local both=ass.parse([[{\blur1\blur2}]])
 local conflict=both:edit()
 fails('overlapping_edits',function() conflict:remove(both:find('blur')); conflict:set_value(both:find('blur'),3); conflict:apply() end)
 local f=ass.parse([[{\t(0,500,\blur2\bord1)}]])
 local children=f:tags(nil,{transform='only'})
 local cut=f:edit(); cut:remove(children[1]); assert(cut:apply()==[[{\t(0,500,\bord1)}]])
 fails('empty_transform',function() cut:remove(children[2]); cut:apply() end)
 local nul=ass.parse('x'..string.char(0)..'y')
 assert(nul:edit():apply()==nul:serialize() and #nul:serialize()==3 and nul:diagnostics()[1].code=='embedded_nul')
 fails('unsafe_span',function() local edit=nul:edit(); edit:prepend_tag('blur',1); edit:apply() end)
 for _,raw in ipairs{[[{\bord8px}]],[[{\bordabc}]],[[{\bord}]]} do
   local bad=ass.parse(raw)
   fails('unsafe_span',function() bad:edit():set_value(bad:find('bord'),1) end)
 end
 local mixed=ass.parse([[{\bord3\vendor42\blur4}X{\blur8px}Y{\pos(]])
 local patch=mixed:edit()
 patch:prepend_tag('alpha',128); patch:remove(mixed:find('blur')); patch:set_value(mixed:find('bord'),0.25)
 assert(patch:apply()==[[{\alpha&H80&\bord0.25\vendor42}X{\blur8px}Y{\pos(]])
 local uncertain=ass.parse([[{\t(0,500,\clip(0,0,3,4)\blur2)}]])
 fails('unsafe_span',function() uncertain:edit():set_value(uncertain:find('blur',{transform='only'}),3) end)
 local family=ass.parse([[{\t(0,1000,\fnA(B)\blur2)}A]])
 fails('unsafe_span',function() family:edit():set_value(family:find('blur',{transform='only'}),7) end)
 local nested=ass.parse([[{\t(\t(\bord2))}A]])
 fails('unsafe_span',function() nested:edit():remove(nested:find('bord',{transform='only'})) end)
 local alpha=ass.parse([[{\alpha&h7f&\1a&H00&}]])
 local update=alpha:edit(); update:set_value(alpha:find('alpha'),128)
 assert(update:apply()==[[{\alpha&h80&\1a&H00&}]])
 local only=ass.parse([[{\blur1}A]])
 local del=only:edit(); del:remove(only:find('blur')); assert(del:apply()=='{}A')
 for _,raw in ipairs{'text',[[{2\bord1}]],[[{备注\bord1}]],'{}',[[{\blur1}]]} do
   local insert=ass.parse(raw):edit()
   insert:prepend_tag('blur',0.6); insert:prepend_tag('alpha',255)
   local prefix=[[{\blur0.6\alpha&HFF&]]
   local inside=raw=='{}' or raw==[[{\blur1}]]
   assert(insert:apply()==prefix..(inside and raw:sub(2) or '}'..raw))
 end
 )lua");
}
