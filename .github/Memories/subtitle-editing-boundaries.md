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
- History bookmarks restore selection, active dialogue and editor caret.
  Selection changes alone update the current bookmark without adding a
  document transaction. For joins and recombination, install the surviving
  selection before recording history and publish it afterwards. Retain the
  removed objects through both document and selection notifications.
- Selection navigation history and the pinned dialogue ID are independent
  of document undo. Grid Shift selection uses a positional anchor. Rebind
  it to the active row after structural edits, preserving it across
  successive Shift gestures and ordinary metadata changes.
- Grid projections have their own revision for layout, selection and frame
  changes. Borrow the source row map for width projection. Keep display IDs
  for scroll restoration through folds and reorderings, skip full width
  measurement for pure sorts, and retire row borrows on document replacement.
  Keep the deferred reveal guard for pre-commit selection notifications.
  On Windows, test both measurement and paint failures against a direct wx
  start. A failed DirectWrite grid must rebuild wx geometry before editing.
