# Gac single-project multi-input boundaries

- Multiple input operands do not imply multiple editable document owners. wx
  aggregates resources into one project; recursive directories and multi-document
  sessions need separate product requirements.
- Sole startup now aggregates recognized non-Matroska audio/video extensions.
  MKV/MKA retain ordinary subtitle-track intake, and MKS/text/unknown/timeline
  operands retain the ordinary reader/error boundary. This is deliberate
  cardinality-sensitive compatibility, not content sniffing or a claim that a
  container has only one resource kind. Multiple operands and drops still use
  unchanged first-per-kind classification. Keep Matroska/TXT startup tests;
  do not rewrite them as media tests or open a second subtitle owner.
- Classify without mutating active readers. Own normalized paths, preserve
  subtitle candidates/order/duplicates and choose at most one media/timeline
  input per kind. A bounded header probe is not successful body parsing; malformed
  or unknown text stays with the selected ordinary reader's error boundary.
- Reuse one options/FPS/worker preparation seam and exactly-once live-host terminal
  outcomes. A secondary destination is request-owned read-only publication, not
  main adoption, dirty confirmation, backup, history or main Subtitle MRU.
- wx-style cancellation is staged: cancelled/failed subtitles do not suppress
  independent explicit media. Stale owner identity is different: abort the old
  request instead of applying its assets to a new document.
- Explicit media must merge into the actual associated-file state machine, not
  race it after subtitle completion. Wait matching accepted video before timeline;
  explicit audio wins even when equal to the current audio path. Failed new video
  must not bind its timeline or pending secondary source to the previous provider.
- An aggregate reservation must not block the post-open property/scene-change work
  that it awaits. Separate local interaction/automation gates from the owning
  resource reservation, without bypassing unrelated modal work. Reject fresh
  aggregates during an ordinary subtitle worker before classification or any
  generation/path publication; consumed competing inputs must never replay.
- Synchronous media refresh can run during workspace construction before the
  automation owner exists, and during teardown after its retirement. Busy-state
  queries must model that real lifetime; an initialization-wide barrier instead
  creates a separate resumption obligation for startup/associated work.
- Resource settlement and retained secondary redraw are different boundaries.
  A failed main replacement can retain the source while advancing its open
  revision; wait its actual new secondary draw before inspecting paired stamps.
- MicroDVD's subtitle-first preparation snapshots current-video FPS, not a later
  aggregate video. State that dependency instead of relabeling old FPS as new.
- A second subtitle object is not a rendered secondary destination. Bind owned
  source/video/open/timing/frame identities to actual independent upload/draw;
  hide/close/replace must retire stale work. Reopen the accepted track using owned
  exact choice receipts, never guess index zero or silently cancel a missing sink.
- A media-only frame can be fully drawn while subtitle-renderer readiness is
  false because no primary source exists. Test that explicit empty-owner state
  separately; never require a nonexistent renderer or globally relax readiness
  for later adopted subtitle sources.
- Test oracles belong to the published boundary: AudioSession exposes normalized
  provider rate/count, not raw WAV header values; expected video-open failures
  publish structured `last_open` and activity text, not the generic exception
  callback. Construct real profile-directory owners before settings can flush.
- Clean ordinary adoption is not necessarily the aggregate terminal state:
  owned post-open matrix publication can add one legitimate script-info undo.
  Save As marks a checkpoint without clearing history; fresh-process re-adoption
  resets it. Committed revision is not the saved checkpoint. Keep matrix/full
  content and each history boundary explicit rather than disabling that policy.
- Preserve historical records as history when contracts change; do not leave
  current instructions claiming that a now-supported second operand is rejected.
- Reconcile HEAD, overlapping source changes and the actual EXE before spending
  scarce native attempts. A concurrent fast-forward after a build invalidates
  current-tree attribution even if the task patch itself is unchanged. Preserve
  the old result; do not silently rebuild/retry beyond the authorized allowance.
- Native body binding must follow the actual editor owner. A shared viewer
  migration invalidates `MultilineTextBox` topology assumptions; migrate strict
  unique-text/native binding checks rather than accepting any visible text.
  Audit inherited folding/selection/bookmark callers too, not only the entry
  helper. Preserve stock document whitespace tokens in one decoder available
  before optional scenario modules; a Tree-only caller must not acquire a grid
  observation dependency.
- A GUI main queue is not a loader completion queue. Viewer focus notifications
  can legitimately coexist with one reader result. Pump FIFO under one absolute
  deadline until the owned loader's synchronous publication returns, then leave
  later jobs queued; neither global queue cardinality nor emptiness is identity.

- Native workflows load different helper sets. Reuse a strict grid matcher only
  where grid observations/imports exist; otherwise preserve the consumer's real
  Sample API and the one always-loaded body decoder. Keep independent literal
  body oracles separate from serialized ASS extradata and exact UTF-16 bookmarks.
- Do not infer main-client geometry from video-host geometry after detachment.
  Host rebinding, resource settlement and a fresh actual paired draw are separate
  boundaries; source-reviewed cancellation is not executed teardown evidence.
- Observe both panes' actual allocations and ancestor clipping, not just a shared
  HWND and drawn flag. Hidden readiness, current visible presentation and glyph
  appearance are distinct checks; rehosting may preserve content/upload revisions.
- A dirty prompt can restore an owner or terminate it. Keep explicit terminal
  expectations: verify the same native/UIA decision, then bounded zero exit and
  window retirement without an alive-process check. Publish final case completion
  only after the terminal/source/settings assertions, not at the pre-close capture.
- For Resources teardown, gate actual worker entry after reader completion and
  release cooperatively from the supplied cancellation sink: GUI destruction joins
  that worker. Check no early publication, factory-owner release and exact primary
  state across late queue/timer work; do not call factory expiry proof of a private
  pending document's destruction.

Evidence and limits: [project input](../../docs/gacui-project-input.md),
[viewer intake validation](../../docs/gacui-intake-viewer-validation.md),
[detached/lifecycle acceptance](../../docs/gacui-detached-secondary-lifecycle.md).

- Media-only startup is resource adoption, not subtitle adoption. Keep empty
  primary/history/draft/Subtitle MRU exact, test drawn video without a subtitle
  renderer, and audition audio only after a real subtitle draft range exists.
  Subsequent Open/Recent media retention depends on linked-file policy; verify
  separate Subtitle/Video/Audio MRUs after normal exit, not before settings flush.
- Shared Recent helpers capture menu transitions too. Validate the complete
  ordered capture inventory and popup owner chains instead of assuming one
  screenshot per scenario ID. Freeze after all writers acknowledge readiness.
- A published capture result can still encounter a Windows sharing conflict.
  Preserve the failure and identify the actual handle before attributing a cause;
  a later bounded unchanged pass is not a repair or proof of nonrecurrence.
  Sole-media evidence: [bounded CLI batch](../../docs/gacui-sole-media-cli.md).
