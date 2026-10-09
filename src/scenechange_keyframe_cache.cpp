#include "scenechange_keyframe_cache.h"

#include "provider_index_cache.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/cajun/reader.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/log.h>

#include <algorithm>
#include <exception>
#include <mutex>
#include <utility>
#include <vector>

namespace scenechange::cache {
namespace {

char const *kSceneChangeKeyframeCacheToken = "?local/scenechangekeyframes/";
char const *kSceneChangeKeyframeManifestName = "manifest.json";

struct SceneChangeKeyframeCacheManifestEntry {
	std::string keyframes_filename;
	std::string video_path;
	std::string video_name;
};

agi::fs::path GetSceneChangeKeyframeCacheDirectory() {
	return aegisub::provider_index_cache::CacheDirectory(kSceneChangeKeyframeCacheToken);
}

agi::fs::path GetSceneChangeKeyframeManifestPath() {
	return GetSceneChangeKeyframeCacheDirectory() / kSceneChangeKeyframeManifestName;
}

std::mutex& SceneChangeKeyframeManifestMutex() {
	static std::mutex mutex;
	return mutex;
}

std::string JsonStringValue(json::Object const& object, char const *key) {
	auto it = object.find(key);
	if (it == object.end())
		return {};

	try {
		return static_cast<json::String const&>(it->second);
	}
	catch (json::Exception const&) {
		return {};
	}
}

json::Array const& SceneChangeKeyframeManifestEntries(json::UnknownElement const& root) {
	try {
		return static_cast<json::Array const&>(root);
	}
	catch (json::Exception const&) {
		json::Object const& root_object = root;
		auto entries_it = root_object.find("entries");
		if (entries_it == root_object.end())
			throw;
		return static_cast<json::Array const&>(entries_it->second);
	}
}

std::vector<SceneChangeKeyframeCacheManifestEntry> LoadSceneChangeKeyframeManifest() {
	auto manifest_path = GetSceneChangeKeyframeManifestPath();
	if (!agi::fs::FileExists(manifest_path))
		return {};

	try {
		auto stream = agi::io::Open(manifest_path);
		json::UnknownElement root;
		json::Reader::Read(root, *stream);

		json::Array const& entries_array = SceneChangeKeyframeManifestEntries(root);
		std::vector<SceneChangeKeyframeCacheManifestEntry> entries;
		entries.reserve(entries_array.size());
		for (auto const& item : entries_array) {
			json::Object const& object = item;
			SceneChangeKeyframeCacheManifestEntry entry;
			entry.keyframes_filename = JsonStringValue(object, "keyframes");
			entry.video_path = JsonStringValue(object, "video_path");
			entry.video_name = JsonStringValue(object, "video_name");
			if (!entry.keyframes_filename.empty())
				entries.push_back(std::move(entry));
		}
		return entries;
	}
	catch (json::Exception const& err) {
		LOG_W("project/scenechange")
			<< "Ignoring invalid SceneChange keyframe manifest "
			<< agi::fs::PathToString(manifest_path)
			<< ": " << err.what();
	}
	catch (agi::Exception const& err) {
		LOG_W("project/scenechange")
			<< "Ignoring unreadable SceneChange keyframe manifest "
			<< agi::fs::PathToString(manifest_path)
			<< ": " << err.GetMessage();
	}
	catch (std::exception const& err) {
		LOG_W("project/scenechange")
			<< "Ignoring unreadable SceneChange keyframe manifest "
			<< agi::fs::PathToString(manifest_path)
			<< ": " << err.what();
	}

	return {};
}

void SaveSceneChangeKeyframeManifest(std::vector<SceneChangeKeyframeCacheManifestEntry> const& entries) {
	auto manifest_path = GetSceneChangeKeyframeManifestPath();

	try {
		json::Array root;
		root.reserve(entries.size());
		for (auto const& entry : entries) {
			json::Object object;
			object["keyframes"] = entry.keyframes_filename;
			object["video_path"] = entry.video_path;
			object["video_name"] = entry.video_name;
			root.emplace_back(std::move(object));
		}

		agi::JsonWriter::Write(root, agi::io::Save(manifest_path).Get());
	}
	catch (agi::Exception const& err) {
		LOG_W("project/scenechange")
			<< "Failed to write SceneChange keyframe manifest "
			<< agi::fs::PathToString(manifest_path)
			<< ": " << err.GetMessage();
	}
	catch (std::exception const& err) {
		LOG_W("project/scenechange")
			<< "Failed to write SceneChange keyframe manifest "
			<< agi::fs::PathToString(manifest_path)
			<< ": " << err.what();
	}
}

template <typename Update>
void UpdateSceneChangeKeyframeManifest(Update&& update) {
	std::scoped_lock lock(SceneChangeKeyframeManifestMutex());
	auto entries = LoadSceneChangeKeyframeManifest();
	if (update(entries))
		SaveSceneChangeKeyframeManifest(entries);
}

void PruneSceneChangeKeyframeManifest() {
	auto directory = aegisub::provider_index_cache::CacheDirectory(kSceneChangeKeyframeCacheToken);
	UpdateSceneChangeKeyframeManifest([&](auto& entries) {
		if (entries.empty())
			return false;

		auto const old_size = entries.size();
		entries.erase(
			std::remove_if(entries.begin(), entries.end(), [&](auto const& entry) {
				auto cache_filename = agi::fs::PathFromString(entry.keyframes_filename).filename();
				return cache_filename.empty() || !agi::fs::FileExists(directory / cache_filename);
			}),
			entries.end());
		return entries.size() != old_size;
	});
}

}

agi::fs::path GetFilename(agi::fs::path const& filename,
						  std::string const& backend_cache_token) {
	return aegisub::provider_index_cache::BuildFilename(filename,
														kSceneChangeKeyframeCacheToken,
														".kf.txt",
														{backend_cache_token});
}

bool IsCachePath(agi::fs::path const& path) {
	if (path.empty())
		return false;

	auto const name = agi::fs::PathToString(path.filename());
	if (!name.ends_with(".kf.txt"))
		return false;

	try {
		auto const cache_dir = agi::fs::Canonicalize(GetSceneChangeKeyframeCacheDirectory());
		auto const file = agi::fs::Canonicalize(path);
		return file.parent_path() == cache_dir;
	}
	catch (...) {
		return false;
	}
}

void Record(agi::fs::path const& cache_path, agi::fs::path const& video_path) {
	auto const keyframes_filename = agi::fs::PathToGenericString(cache_path.filename());
	auto const video_path_text = agi::fs::PathToGenericString(video_path);
	auto const video_name = agi::fs::PathToString(video_path.filename());

	UpdateSceneChangeKeyframeManifest([&](auto& entries) {
		auto existing = std::find_if(entries.begin(), entries.end(), [&](auto const& entry) {
			return entry.keyframes_filename == keyframes_filename;
		});

		if (existing == entries.end())
			entries.push_back({keyframes_filename, video_path_text, video_name});
		else if (existing->video_path != video_path_text || existing->video_name != video_name)
			*existing = {keyframes_filename, video_path_text, video_name};
		else
			return false;
		return true;
	});
}

void Clean() {
	aegisub::provider_index_cache::Clean(kSceneChangeKeyframeCacheToken,
										 "*.kf.txt",
										 "Provider/SceneChange/Cache/Size",
										 "Provider/SceneChange/Cache/Files",
										 [] { PruneSceneChangeKeyframeManifest(); });
}

void RemoveInvalid(agi::fs::path const& path) {
	try {
		if (!path.empty())
			agi::fs::Remove(path);
		PruneSceneChangeKeyframeManifest();
	}
	catch (...) {
	}
}

}
