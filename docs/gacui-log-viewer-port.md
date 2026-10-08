# GacUI Log Viewer source port

## Contract and ownership

The port follows `src/dialog_log.cpp`: All/Debug/Info/Warning/Assert/Exception cumulative severity thresholds, case-insensitive Filter and Find modes, Find Enter navigation with non-overlapping substring highlighting, entry/match status, read-only multiline output, implicit tail following, and a modeless OK/native-close/Escape window. wx has no Clear button or auto-follow toggle; this port does not invent either.

`app/log` is registered without a document-dependent predicate. The Help Log window item uses the existing editor-command menu binding. The editor owns the dialog; an already-open invocation raises the same window, while reopening a closed dialog reconstructs default filters/search and reloads session history. Closing invalidates the UI lifetime and synchronously unsubscribes; queued callbacks can no longer reach the closed adapter. The logger thread converts the entire message to owning strings before posting through the existing main queue. No shared logger/dispatch changes are included.

The optional history `file` field follows wx: absent or wrongly typed values are ignored, while missing/wrongly typed mandatory fields still reject the record. The adapter reads the last 4000 valid records from the current NDJSON session file, with the wx legacy concatenated-JSON compatibility path, and merges the sink's current ring snapshot using the same time/severity/metadata/message key. Subscription precedes history/snapshot reading so overlapping deliveries are deduplicated rather than lost. Metadata and timestamps are rendered in the existing Windows log format.

The XML resource uses `ez:Layout`; the generated observable `Status` property drives its label binding. The only dynamic layout adapter is a virtual text-list provider. Each physical line is a virtual row, while severity filters and status counts operate on log entries. Live messages append only their newly visible physical rows; full rebuilding is reserved for filter changes/history population. Like wx, a live Find append selects the first match only when none existed, rather than repeatedly scrolling back to an old active match. The local DirectWrite hit-test marker follows the accepted Search Results pattern and does not alter any shared rendering infrastructure. Rendering failures reach the existing owner error reporter rather than escaping the render callback.

## Native verification

Central integration on 2026-10-08 built `AegisubGac` and `gacui-log-viewer-http-smoke` in the established RelWithDebInfo x64 build. The bounded native HTTP scenario passed on an owned inactive desktop, including actual ComboBox display/index state, one Find step per Enter, live producers, detach/reopen, and persisted-history validation. Fresh original captures were reviewed for selector labels, match markers, list scrolling, and footer layout.

Target: `gacui-log-viewer-http-smoke`. Runner:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-log-viewer-http-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-log-viewer-http-smoke.exe `
  -ArtifactsRoot build/log-native-artifacts -CaptureDialogs -Port 8888
```

Run this from the repository root after building the target in the existing configured Gac build directory. The runner uses the repository-owned inactive-desktop supervisor and the real native HTTP automation endpoint. Requests resolve exact title, native ID, actual composition and target bounds with finite deadlines; keyboard escape uses `Esc`. Exit is checked as an integer zero. There is no global input, real clipboard use, or fake UI log insertion.

Four producer threads submit 360 real sink messages with static metadata, unique deterministic nanosecond timestamps, 72 messages per severity and 40 Unicode multiline continuations. The scenario exceeds the 250-message ring, closes during active publication, reopens through the production no-subtitle command, independently checks exact timestamps/severity/counts, uses native level/mode dropdowns, checks unique warning filtering and case-insensitivity, verifies empty/cleared search, traverses the virtual list, and checks Find navigation. A final history phase persists a valid shared-serializer record, a numeric optional-file record, and a malformed mandatory-message record to an owned session file; it requires exactly the first two messages to display with their independent severity/time/metadata oracle. Captures observe actual owned final compositions. Artifacts include immutable state snapshots, native control-tree/IO responses, request JSONL, captures, final state and bounded supervisor/result records.

Reproducible evidence is in `build-gacui/artifacts/gacui-log-viewer-http-1cecfc916e09489dbb06d7acf6184c4a`: result JSON, immutable states, native requests, and three original captures. The media-menu, workspace, and editor regressions passed. The full C++ gate ran 2825 tests: 2789 passed and 36 prerequisite-dependent tests skipped. Separate clang-tidy analysis completed; the new Log Viewer code introduces no modernize/performance findings. These results do not cover every DPI setting or arbitrary logger shutdown ordering.
