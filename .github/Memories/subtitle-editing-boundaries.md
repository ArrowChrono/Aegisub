# Subtitle editing boundaries

- SubtitleHistory owns document revisions independently of wx and file I/O.
  SubsController owns file monitoring and autosave. Undo moves the current
  revision while the allocator stays monotonic across branches and documents.
  Opening a document binds its saved baseline to the next allocated revision.
  An amended entry must carry its newly allocated revision through undo and redo.
- Keep PreparedRecord for preflight before Motion Track installation. Keep
  AssDialogueBase snapshots to preserve IDs across replacement. Copying an
  AssDialogue directly creates a new identity.
- SelectionController owns the active dialogue. Its cached ID survives the
  removal of a borrowed row. Reordering preserves identity but changes the
  row saved in ASS project properties and exposed to automation. Refresh the
  position before autosave without adding a selection or history event.
