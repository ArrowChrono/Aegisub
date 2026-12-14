# Provider cache boundaries

- SceneChange uses a backend-specific filename suffix. Keep the manifest
  mutex around the entire read-modify-write operation because foreground
  recording and asynchronous pruning share the file. Read both legacy
  objects with an `entries` array and the current root array.
- Explicitly close the staged manifest and cancel on failure. The destructor
  alone cannot report a failed replacement. A manifest failure must leave
  the previous file intact and must not invalidate usable keyframes.
- Only a keyframe format error warrants discarding a SceneChange cache.
  Publish successfully read frames before best-effort maintenance. A failed
  timestamp update must not cause deletion or prompt for regeneration.
  Changing the backend must leave manually loaded keyframes alone.
- Keep both FFMS2 and LsmasNative providers. FFMS2 audio and video share
  the same index files and budget. Touch and schedule cleanup after either
  provider obtains its index, including audio-only sessions.
- Resolve cache paths and quotas before submitting value snapshots to the
  shared serial queue. Run completion once even without eviction or after
  a recoverable failure. Prune the captured SceneChange directory under
  the manifest mutex and drop only confirmed missing records.
- Count regular primary files only. Keep at least one entry even over
  budget. Count a .lwi.dovi companion toward its .lwi index's bytes and
  remove it first. Credit only successful removals, including partial pairs.
  Stop on incomplete scans or changed candidates and report an unknown
  budget. Rechecking metadata does not lock files against concurrent use.
- Keep BuildFilename's optional parts for the SceneChange backend token.
  FallbackCachePath supports core callers without a configured path resolver.
- Keep the per-provider size and file count keys. Without configuration,
  use 42 MiB and 20 files. A configured count of zero disables only the
  count limit.
