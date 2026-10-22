#include <main.h>

#include "../../src/autosave_recovery.h"

#include <libaegisub/fs.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {

namespace recovery = aegisub::autosave_recovery;

class RecoveryFiles {
	std::filesystem::file_time_type timestamp_origin = std::filesystem::file_time_type::clock::now() -
													   std::chrono::duration_cast<std::filesystem::file_time_type::duration>(std::chrono::system_clock::now().time_since_epoch());

	public:
	agi::fs::path root = agi::fs::UniquePath(std::filesystem::current_path() / "artifacts" / "aegisub-recovery-%%%%%%%%");

	RecoveryFiles() { std::filesystem::create_directories(root); }
	~RecoveryFiles() {
		std::error_code error;
		std::filesystem::remove_all(root, error);
	}

	agi::fs::path Write(std::string const& name, int seconds = 1000000000) {
		auto path = root / agi::fs::PathFromString(name);
		std::filesystem::create_directories(path.parent_path());
		std::ofstream stream(path);
		stream.exceptions(std::ios::failbit | std::ios::badbit);
		stream << "recovery test";
		stream.close();
		std::filesystem::last_write_time(path, timestamp_origin + std::chrono::seconds(seconds));
		return path;
	}
};

std::time_t LocalTimestamp(int year, int month, int day, int hour, int minute, int second) {
	std::tm date{};
	date.tm_year = year - 1900;
	date.tm_mon = month - 1;
	date.tm_mday = day;
	date.tm_hour = hour;
	date.tm_min = minute;
	date.tm_sec = second;
	date.tm_isdst = -1;
	return std::mktime(&date);
}

}

TEST(autosave_recovery, EmptyAndMissingSourcesProduceNoCandidates) {
	RecoveryFiles files;
	EXPECT_TRUE(recovery::Discover({}).empty());
	std::array sources = {recovery::Directory{.path = files.root, .kind = recovery::Kind::Autosave, .suffix = ".AUTOSAVE.ass"},
						  recovery::Directory{.path = files.root / "missing", .kind = recovery::Kind::Recovered, .suffix = ".ass"}};
	EXPECT_TRUE(recovery::Discover(sources).empty());
}

TEST(autosave_recovery, TimestampOrdersVersionsAndGroupsWithoutRemovingSourceExtensions) {
	RecoveryFiles files;
	auto old = files.Write("chapter.ass.2024-02-28-12-34-56.AUTOSAVE.ass", 1800000000);
	auto newest = files.Write("chapter.ass.2024-02-29-12-34-56.AUTOSAVE.ass", 1000000000);
	files.Write("other.ass.2023-12-31-23-59-59.AUTOSAVE.ass", 1900000000);
	std::array sources = {recovery::Directory{.path = files.root, .kind = recovery::Kind::Autosave, .suffix = ".AUTOSAVE.ass"}};
	auto catalog = recovery::Discover(sources);
	ASSERT_EQ(2u, catalog.size());
	EXPECT_EQ("chapter.ass", catalog[0].name);
	EXPECT_EQ("other.ass", catalog[1].name);
	ASSERT_EQ(2u, catalog[0].versions.size());
	EXPECT_EQ(newest, catalog[0].versions[0].path);
	EXPECT_EQ(old, catalog[0].versions[1].path);
	EXPECT_EQ(LocalTimestamp(2024, 2, 29, 12, 34, 56), catalog[0].versions[0].time);
	EXPECT_EQ(recovery::Kind::Autosave, catalog[0].versions[0].kind);
}

TEST(autosave_recovery, InvalidAndIncompleteTimestampsKeepNamesAndUseModifiedTime) {
	RecoveryFiles files;
	std::array names = {"draft.2023-02-29-12-34-56", "draft.2024-13-01-12-34-56",
						"draft.2024-00-01-12-34-56", "draft.2024-02-00-12-34-56", "draft.2024-02-30-12-34-56",
						"draft.2024-02-29-24-00-00", "draft.2024-02-29-12-60-00", "draft.2024-02-29-12-34-60",
						"draft.2024-02-29-12-34-56junk", "draft.2024-2-29-12-34-56", "draft.2024-02-29-12-34"};
	for (auto name : names)
		files.Write(std::string(name) + ".AUTOSAVE.ass");
	std::array sources = {recovery::Directory{.path = files.root, .kind = recovery::Kind::Autosave, .suffix = ".AUTOSAVE.ass"}};
	auto catalog = recovery::Discover(sources);
	ASSERT_EQ(names.size(), catalog.size());
	for (auto const& file : catalog) {
		ASSERT_EQ(1u, file.versions.size());
		EXPECT_EQ(file.name + ".AUTOSAVE.ass", agi::fs::PathToString(file.versions[0].path.filename()));
		EXPECT_EQ(agi::fs::ModifiedTime(file.versions[0].path), file.versions[0].time);
	}
}

TEST(autosave_recovery, BoundedOriginalFormatsRetainActualCaseAndDistinctRawGroups) {
	RecoveryFiles files;
	std::array extensions = {"Ass", "SRT", "ttxt", "TXT", "sub"};
	std::vector<recovery::Directory> sources;
	for (auto extension : extensions) {
		files.Write(std::string("episode.ORIGINAL.") + extension);
		sources.push_back({.path = files.root, .kind = recovery::Kind::OriginalBackup, .suffix = std::string(".ORIGINAL.") + extension});
	}
	files.Write("episode.ORIGINAL.bin");
	files.Write("episode.ass.2024-02-29-12-34-56.AUTOSAVE.ass");
	sources.push_back({.path = files.root, .kind = recovery::Kind::Autosave, .suffix = ".AUTOSAVE.ass"});
	auto catalog = recovery::Discover(sources);
	ASSERT_EQ(2u, catalog.size());
	EXPECT_EQ("episode.ass", catalog[0].name);
	EXPECT_EQ("episode", catalog[1].name);
	ASSERT_EQ(5u, catalog[1].versions.size());
	for (auto const& version : catalog[1].versions) {
		EXPECT_EQ(recovery::Kind::OriginalBackup, version.kind);
		EXPECT_TRUE(std::filesystem::exists(version.path));
		EXPECT_NE(".bin", agi::fs::PathToString(version.path.extension()));
	}
	std::array lowercase = {recovery::Directory{.path = files.root, .kind = recovery::Kind::OriginalBackup, .suffix = ".ORIGINAL.ass"},
							recovery::Directory{.path = files.root, .kind = recovery::Kind::OriginalBackup, .suffix = ".ORIGINAL.srt"}};
	auto folded = recovery::Discover(lowercase);
	ASSERT_EQ(1u, folded.size());
	ASSERT_EQ(2u, folded[0].versions.size());
	EXPECT_EQ("episode.ORIGINAL.Ass", agi::fs::PathToString(folded[0].versions[0].path.filename()));
	EXPECT_EQ("episode.ORIGINAL.SRT", agi::fs::PathToString(folded[0].versions[1].path.filename()));
}

TEST(autosave_recovery, NonrecursiveDiscoveryIgnoresDirectoriesAndUnmatchedFiles) {
	RecoveryFiles files;
	auto kept = files.Write("visible.ass");
	files.Write("nested/hidden.ass");
	files.Write("visible.ass.tmp");
	std::filesystem::create_directory(files.root / "directory.ass");
	std::array sources = {recovery::Directory{.path = files.root, .kind = recovery::Kind::Recovered, .suffix = ".ass"}};
	auto catalog = recovery::Discover(sources);
	ASSERT_EQ(1u, catalog.size());
	EXPECT_EQ("visible", catalog[0].name);
	ASSERT_EQ(1u, catalog[0].versions.size());
	EXPECT_EQ(kept, catalog[0].versions[0].path);
	EXPECT_EQ(recovery::Kind::Recovered, catalog[0].versions[0].kind);
}

TEST(autosave_recovery, EqualTimeOrderingAndOverlapsAreDeterministicAndCategoryPreserving) {
	RecoveryFiles files;
	auto b = files.Write("b.ass");
	auto a = files.Write("a.ass");
	std::array sources = {recovery::Directory{.path = files.root / ".", .kind = recovery::Kind::Recovered, .suffix = ".ass"},
						  recovery::Directory{.path = files.root, .kind = recovery::Kind::Recovered, .suffix = ".ass"},
						  recovery::Directory{.path = files.root, .kind = recovery::Kind::OriginalBackup, .suffix = ".ass"}};
	auto catalog = recovery::Discover(sources);
	ASSERT_EQ(2u, catalog.size());
	EXPECT_EQ("a", catalog[0].name);
	EXPECT_EQ("b", catalog[1].name);
	for (auto const& file : catalog) {
		ASSERT_EQ(2u, file.versions.size());
		EXPECT_EQ(recovery::Kind::OriginalBackup, file.versions[0].kind);
		EXPECT_EQ(recovery::Kind::Recovered, file.versions[1].kind);
		EXPECT_EQ(file.name == "a" ? a : b, file.versions[0].path);
		EXPECT_EQ(file.versions[0].path, file.versions[1].path);
		EXPECT_TRUE(file.versions[0].path.is_absolute());
	}
}

TEST(autosave_recovery, RelativeSourceProducesOwnedAbsoluteSnapshot) {
	RecoveryFiles files;
	auto original = files.Write("owned.ass");
	std::array sources = {recovery::Directory{.path = std::filesystem::relative(files.root), .kind = recovery::Kind::Recovered, .suffix = ".ass"}};
	auto catalog = recovery::Discover(sources);
	sources[0].path = "unrelated";
	files.Write("later.ass");
	ASSERT_EQ(1u, catalog.size());
	EXPECT_EQ("owned", catalog[0].name);
	ASSERT_EQ(1u, catalog[0].versions.size());
	EXPECT_EQ(original, catalog[0].versions[0].path);
	EXPECT_TRUE(catalog[0].versions[0].path.is_absolute());
}

TEST(autosave_recovery, InvalidSourcesAndDirectoryIoFailuresRemainVisible) {
	RecoveryFiles files;
	auto not_directory = files.Write("file.ass");
	std::array file_source = {recovery::Directory{.path = not_directory, .kind = recovery::Kind::Recovered, .suffix = ".ass"}};
	EXPECT_THROW(recovery::Discover(file_source), std::filesystem::filesystem_error);
	std::array empty_suffix = {recovery::Directory{.path = files.root, .kind = recovery::Kind::Recovered, .suffix = ""}};
	EXPECT_THROW(recovery::Discover(empty_suffix), std::invalid_argument);
	std::array invalid_kind = {recovery::Directory{.path = files.root, .kind = static_cast<recovery::Kind>(255), .suffix = ".ass"}};
	EXPECT_THROW(recovery::Discover(invalid_kind), std::invalid_argument);
	std::array empty_directory = {recovery::Directory{.path = {}, .kind = recovery::Kind::Recovered, .suffix = ".ass"}};
	EXPECT_THROW(recovery::Discover(empty_directory), std::invalid_argument);
}
