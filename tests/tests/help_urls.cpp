#include "../../src/help_urls.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string_view>

TEST(help_urls, global_commands_preserve_exact_destinations) {
	EXPECT_EQ("https://mirimirim.github.io/aegisite/docs", aegisub::help::GlobalUrl("help/contents"));
	EXPECT_EQ("https://mirimirim.github.io/aegisite/changelog/", aegisub::help::GlobalUrl("help/changelog"));
	EXPECT_EQ("https://mirimirim.github.io/aegisite", aegisub::help::GlobalUrl("help/website"));
	EXPECT_EQ("https://github.com/AmusementClub/Aegisub/issues", aegisub::help::GlobalUrl("help/bugs"));
	EXPECT_EQ("http://docs.aegisub.org/3.2/Visual_Typesetting/", aegisub::help::GlobalUrl("help/video"));
}

TEST(help_urls, manual_pages_preserve_trailing_slash_without_anchor) {
	EXPECT_EQ("http://docs.aegisub.org/3.2/Visual_Typesetting/", aegisub::help::ManualPageUrl(aegisub::help::VisualTypesettingPage));
	EXPECT_EQ("http://docs.aegisub.org/3.2/Automation/Manager/", aegisub::help::ManualPageUrl("Automation/Manager"));
}

TEST(help_urls, manual_pages_insert_slash_before_first_anchor) {
	EXPECT_EQ("http://docs.aegisub.org/3.2/Video/#dummy-video", aegisub::help::ManualPageUrl("Video#dummy-video"));
	EXPECT_EQ("http://docs.aegisub.org/3.2/Script_Resolution/#automatic-resolution-change", aegisub::help::ManualPageUrl("Script_Resolution#automatic-resolution-change"));
	EXPECT_EQ("http://docs.aegisub.org/3.2/Video/#first#second", aegisub::help::ManualPageUrl("Video#first#second"));
}

TEST(help_urls, global_commands_reject_unknown_and_near_match_names) {
	for (std::string_view command : {"help/forums", "help/checkupdates", "help/video/", "Help/contents", "", "app/about"}) {
		SCOPED_TRACE(command);
		EXPECT_THROW(aegisub::help::GlobalUrl(command), std::invalid_argument);
	}
}
