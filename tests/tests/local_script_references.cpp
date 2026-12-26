#include <main.h>

#include "../../src/automation/local_script_references.h"

#include <filesystem>

using namespace Automation4;

TEST(LocalScriptReferences, preserves_reference_order_and_diagnostic_input) {
	auto references = ParseLocalScriptReferences(" | \t~first.lua |$ second.lua||!bad.lua|/third.lua|~first.lua|$\r\n");
	ASSERT_EQ(6u, references.size());
	auto const subtitle_directory = agi::fs::path("project/subtitles");
	std::string const automation_directory = "automation/scripts";
	auto first = ResolveLocalScriptReference(references[0], subtitle_directory, automation_directory);
	ASSERT_TRUE(first);
	EXPECT_EQ(subtitle_directory, first->base_directory);
	EXPECT_EQ(subtitle_directory / "first.lua", first->filename);
	auto second = ResolveLocalScriptReference(references[1], subtitle_directory, automation_directory);
	ASSERT_TRUE(second);
	EXPECT_EQ(agi::fs::path(automation_directory) / " second.lua", second->filename);
	EXPECT_EQ('!', references[2].location);
	EXPECT_EQ("bad.lua", references[2].filename);
	EXPECT_FALSE(ResolveLocalScriptReference(references[2], subtitle_directory, automation_directory));
	auto third = ResolveLocalScriptReference(references[3], subtitle_directory, automation_directory);
	ASSERT_TRUE(third);
	EXPECT_TRUE(third->base_directory.empty());
	EXPECT_EQ(agi::fs::path("third.lua"), third->filename);
	EXPECT_EQ('~', references[4].location);
	EXPECT_EQ("first.lua", references[4].filename);
	auto bare = ResolveLocalScriptReference(references[5], subtitle_directory, automation_directory);
	ASSERT_TRUE(bare);
	EXPECT_EQ(agi::fs::path(automation_directory) / "", bare->filename);
	EXPECT_TRUE(ParseLocalScriptReferences(" |\t||\r\n").empty());
}
