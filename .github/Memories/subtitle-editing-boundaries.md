# Subtitle editing boundaries

- SubtitleHistory owns document revisions independently of wx and file I/O.
  SubsController owns file monitoring and autosave. Undo moves the current
  revision while the allocator stays monotonic across branches and documents.
  An amended entry must carry its newly allocated revision through undo and redo.
- Keep PreparedRecord for preflight before Motion Track installation. Keep
  AssDialogueBase snapshots to preserve IDs across replacement. Copying an
  AssDialogue directly creates a new identity.
