#include "../../src/provider_open_policy.h"

#include <libaegisub/fs.h>
#include <gtest/gtest.h>

TEST(media_load_precheck, reports_missing_files_and_accepts_real_and_virtual_media) {
	using aegisub::provider_catalog::TryCheckReadableMediaPath;
	std::string error;
	EXPECT_FALSE(TryCheckReadableMediaPath("data/nonexistent", error));
	EXPECT_NE(std::string::npos, error.find("File not found"));
	for (auto path : {"data/file", "?dummy:23.976:100:1280:720:0:0:0:", "dummy-audio:noise?sr=44100&bd=16&ch=1&ln=1000"}) {
		error = "stale";
		EXPECT_TRUE(TryCheckReadableMediaPath(path, error)) << path;
		EXPECT_TRUE(error.empty()) << path;
	}
}
