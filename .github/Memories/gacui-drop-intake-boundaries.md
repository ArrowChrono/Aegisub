# Gac file-drop intake boundaries

- A list of inputs is not a multi-document owner. In the single workspace,
  explicitly choose one path before the dirty decision; do not silently replace
  documents in sequence. Preserve order and duplicates. Display filename first
  with the shortest distinguishing parent suffix for equal filenames; keep owned
  full paths and index mapping separate from labels. Leave format/existence errors
  to the selected ordinary reader.
  Startup and mixed-media drops now share the project-input owner; see the
  [aggregate boundaries](gacui-project-input-boundaries.md) for staged media
  continuation and main/secondary destinations.
- Normalize and own external paths before any modal or asynchronous handoff,
  including a singleton. An empty list is a no-op; an empty element must not
  accidentally become the current directory.
- The Windows adapter owns registration, subclass and HDROP consumption, not
  document loading. Copy all Unicode paths and release HDROP before delivery or
  error reporting. Own callback snapshots across reentrant UI and target teardown;
  reporting an error can pump messages too. Detach before owner teardown and
  handle native-window destruction without borrowing a stale HWND.
- Gate workspace delivery on actual initialization completion and the existing
  replacement owner. Keep the established report-and-recover initialization
  policy; do not add a success-only flag that permanently disables one consumer.
  Consume blocked drops without replay, but still release their native payload.
- Native post success proves transport, not selection or adoption. Bind receipts
  to actual PID/HWND/registration, then verify fresh owner/data publication and
  the same dirty/options/runner/adoption boundaries as ordinary Open. A native
  message-level test does not certify physical shell drag gestures or a DPI sweep.
- Label data and viewport-sized text bounds do not prove glyphs are visible.
  Full paths can clip to indistinguishable prefixes; review actual pixels for
  meaningful choice, even after a green CTest. Compact labels fix that observed
  failure, not universal arbitrary-path fit.
- A runner's exact ordered PASS inventory is another contract. Compare the full
  authored execution order, not only name presence/count, before spending a
  runtime attempt. Offline repair of an inventory does not turn the original
  failed CTest into a pass.

Shared ownership and UI waiting rules: [intake memory](gacui-intake-acceptance-boundaries.md).
Focused contract and evidence: [file-drop record](../../docs/gacui-file-drop.md).
