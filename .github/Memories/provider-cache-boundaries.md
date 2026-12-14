# Provider cache boundaries

- SceneChange uses a backend-specific filename suffix. Keep the manifest
  mutex around the entire read-modify-write operation because foreground
  recording and asynchronous pruning share the file. Read both legacy
  objects with an `entries` array and the current root array.
- Explicitly close the staged manifest and cancel on failure. The destructor
  alone cannot report a failed replacement. A manifest failure must leave
  the previous file intact and must not invalidate usable keyframes.
