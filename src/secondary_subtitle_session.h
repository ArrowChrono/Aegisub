// Copyright (c) 2026
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.

#pragma once

#include "secondary_subtitle_presentation_demand.h"
#include "ui_dispatch.h"

#include <libaegisub/fs_fwd.h>
#include <libaegisub/signal.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <wx/bitmap.h>

class AssDialogue;
class AssFile;
class AsyncVideoProvider;
class WatchedFile;
struct AssFileCommitDetails;
struct SecondarySubtitlePacketStream;
struct VideoRenderPacket;

struct SecondarySubtitleFpsSelection {
	bool follow_video = false;
	int64_t numerator = 0;
	int64_t denominator = 1;
	bool drop = false;
};

/// A secondary-subtitle source recorded for fast switching within the
/// current session. Never persisted to disk.
struct LoadedSecondarySource {
	enum class Kind { ExternalFile, VideoEmbedded };
	Kind kind;
	std::string label;     ///< Menu display name (filename / "video.mkv: embedded")
	std::string file_path; ///< Absolute path; empty for VideoEmbedded
	/// Held subtitle data. Only populated for VideoEmbedded (external sources
	/// are re-read from disk on activation); always non-null when present.
	std::unique_ptr<AssFile> held_subtitle;
	std::shared_ptr<const SecondarySubtitlePacketStream> held_bitmap_subtitle;
	std::string video_origin; ///< Video path the source was extracted from; empty for ExternalFile
	/// Whether this source's subtitles should be scaled to the video resolution
	/// on every resolve (true for formats without an intrinsic PlayRes, e.g.
	/// SRT). ASS/SSA carry their own PlayRes and set this false. Only meaningful
	/// for VideoEmbedded sources.
	bool follow_video_resolution = false;
};
namespace agi {
	struct Context;
	class BackgroundRunner;
	class OptionValue;
	namespace vfr { class Framerate; }
}

class SecondarySubtitleSession final {
	enum class SecondarySubtitleSourceMode : int {
		CurrentScript = 0,
		ExternalFile = 1,
		// Subtitles embedded in the currently-open video container (e.g. MKV).
		// Session-level only: never persisted, never file-watched.
		VideoEmbedded = 2
	};

	agi::Context *context;
	agi::ui::UiActivationScope ui_activation;
	agi::ui::Lifetime provider_lifetime;

	std::unique_ptr<agi::BackgroundRunner> background_runner;
	std::unique_ptr<AsyncVideoProvider> provider;
	std::unique_ptr<AssFile> external_subtitles;
	std::shared_ptr<const SecondarySubtitlePacketStream> bitmap_subtitles;
	std::unique_ptr<WatchedFile> external_subtitle_watch;
	std::unique_ptr<WatchedFile> external_subtitle_companion_watch;
	std::unique_ptr<WatchedFile> external_subtitle_alternate_companion_watch;
	std::unique_ptr<WatchedFile> external_style_catalog_watch;
	SecondarySubtitleSourceMode source_mode = SecondarySubtitleSourceMode::CurrentScript;
	std::string external_subtitle_path;
	std::string loaded_external_subtitle_path;
	std::optional<int> external_vobsub_track_index;
	bool external_subtitles_follow_video_resolution = false;
	// File changes detected while hidden are consumed on the next activation.
	bool external_subtitle_reload_pending = false;
	std::optional<SecondarySubtitleFpsSelection> external_subtitle_fps_selection;
	bool external_subtitles_follow_video_timecodes = false;
	bool external_subtitles_are_srt = false;
	// Guards the "video has embedded subtitles" auto-prompt so it asks at most
	// once per video. Reset whenever the video provider changes.
	bool video_embedded_auto_prompted = false;

	// Liveness token for the deferred auto-prompt. OnVideoHasSubtitlesAvailable
	// runs its modal dialog through CallAfter (so it never nests inside a
	// video-provider notification); the queued lambda captures a weak_ptr to
	// this and bails if the session was destroyed before it fired.
	std::shared_ptr<int> alive = std::make_shared<int>(0);
	// Monotonic id of the most recently queued auto-prompt. Bumped on every
	// queue; the deferred lambda captures its own id and bails if a newer
	// provider change has since superseded it, so rapidly opening two videos
	// before the event loop turns cannot stack up two dialogs.
	unsigned video_embedded_prompt_generation = 0;

	/// Session-level list of loaded secondary-subtitle sources for the
	/// "Loaded" quick-switch submenu. Not persisted. SIZE_MAX index means the
	/// current source is CurrentScript (nothing in the list is active).
	std::vector<LoadedSecondarySource> loaded_sources;
	size_t current_source_index = static_cast<size_t>(-1);

	void RegisterExternalSource(agi::fs::path const& path);
	void RegisterVideoEmbeddedSource(agi::fs::path const& video_path, std::string const& track_label, AssFile const& subtitles, bool follow_video_resolution);
	void RegisterVideoEmbeddedBitmapSource(agi::fs::path const& video_path, std::string const& track_label, std::shared_ptr<const SecondarySubtitlePacketStream> subtitles);
	void RemoveVideoEmbeddedSources(std::string const& except_video);

	wxBitmap current_bitmap;
	std::uint64_t bitmap_generation = 0;
	bool has_bitmap = false;
	bool active = false;
	// VideoBox may activate the session from the same provider-change signal
	// that this session observes. Remember that rebuild so the later callback
	// does not construct the secondary provider a second time.
	AsyncVideoProvider *last_rebuilt_main_provider = nullptr;
	SecondarySubtitlePresentationDemand presentation_demand;
	int current_frame = -1;
	agi::signal::Signal<> bitmap_updated;

	void NotifyBitmapUpdated();
	void ClearBitmap();
	void ClearExternalSubtitles();
	void ReleaseProvider();
	void OnDummyBackgroundColorChanged(agi::OptionValue const& opt);
	void OnDummyBackgroundPatternChanged(agi::OptionValue const& opt);
	void OnConfiguredProviderChanged(agi::OptionValue const& opt);
	void OnGlobalProviderChanged(agi::OptionValue const& opt);
	void OnSrtStyleCatalogChanged(agi::OptionValue const& opt);
	void OnMainSubtitlesFileChanged(agi::fs::path const& filename, bool is_reload);
	void OnUpdateProperties();
	void RestoreSourceFromProjectProperties();
	void SyncExternalSubtitleProjectProperty();
	void UpdateExternalSubtitleWatch();
	AssFile *ResolveSubtitlesForProvider(AsyncVideoProvider *main_provider);
	void RebuildProvider(AsyncVideoProvider *main_provider);
	void RequestFrame(int frame_number);
	void SyncConfiguredSubtitlesSource(AsyncVideoProvider *main_provider = nullptr);
	bool LoadConfiguredExternalSubtitles(bool show_errors, bool force_reload = false);
	bool LoadExternalSubtitlesFromPath(std::string const& path_string, bool show_errors);
	void RefreshProviderAfterExternalReload();
	void ReloadExternalSubtitlesAfterChange();
	void UpdateExternalSubtitleResolution(AsyncVideoProvider *main_provider);
	bool LoadVideoEmbeddedSubtitles(bool show_errors, std::string *selected_track_label = nullptr);
	void OnVideoHasSubtitlesAvailable();

	void OnVideoProviderChanged(AsyncVideoProvider *main_provider);
	void OnTimecodesChanged(agi::vfr::Framerate const& timecodes);
	void OnAssCommit(AssFileCommitDetails commit);
	void OnPrimaryFramePresented(int frame_number);
	void OnFrameReady(VideoRenderPacket packet, double time);
	void OnVideoError(std::string const& message);
	void OnSubtitlesError(std::string const& message);
	void OnExternalSubtitleFileChanged(agi::fs::path const& path);
	void OnExternalStyleCatalogFileChanged(agi::fs::path const& path);
	void OnExternalSubtitleWatchError(std::string const& message);

public:
	explicit SecondarySubtitleSession(agi::Context *context);
	~SecondarySubtitleSession();

	bool OpenExternalSubtitles();
	bool OpenExternalSubtitlesFromPath(agi::fs::path const& path, bool show_errors = true);
	bool OpenVideoEmbeddedSubtitles();
	bool CanOpenVideoEmbedded() const;
	bool ReloadSubtitles();
	bool IsFollowingGlobalSubtitlesProvider() const;
	std::string GetConfiguredSubtitlesProvider() const;
	std::string GetEffectiveSubtitlesProvider() const;
	void SetActive(bool value);
	/// Register whether a UI presenter currently needs rendered frames. This is
	/// independent of SetActive(): the provider stays warm while all
	/// presenters are hidden, but frame work is paused until one is visible.
	void SetPresentationDemand(void const *presenter, bool demanded);
	bool HasPresentationDemand() const { return presentation_demand.HasDemand(); }
	void UseGlobalSubtitlesProvider();
	void UseIndependentSubtitlesProvider(std::string const& provider_name);
	void UseCurrentScriptSource();

	/// Session-level "Loaded" quick-switch sources (see LoadedSecondarySource).
	std::vector<LoadedSecondarySource> const& GetLoadedSources() const { return loaded_sources; }
	/// Index of the currently active source in GetLoadedSources(), or
	/// SIZE_MAX when the active source is CurrentScript.
	size_t GetCurrentLoadedSourceIndex() const { return current_source_index; }
	/// Switch to a source in the "Loaded" list. External files are re-read from
	/// disk; VideoEmbedded sources reuse their held subtitle data.
	void ActivateLoadedSource(size_t index);

	bool HasBitmap() const { return has_bitmap && current_bitmap.IsOk(); }
	wxBitmap const& GetBitmap() const { return current_bitmap; }
	std::uint64_t GetBitmapGeneration() const { return bitmap_generation; }
	DEFINE_SIGNAL_ADDERS(bitmap_updated, AddBitmapUpdatedListener)
};
