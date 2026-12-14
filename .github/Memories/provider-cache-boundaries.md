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
