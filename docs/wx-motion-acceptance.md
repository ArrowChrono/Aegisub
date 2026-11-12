# wx Motion Apply acceptance

## Scope

This document records wx host lifecycle acceptance separately from the Gac
frontend. STC, wx grid/editor owners and the wx-hosted Skia audio widget are not
Gac components. Motion itself does not consume audio. Audio timing is covered
here only because it borrows subtitle rows replaced by Apply. Skia visual tools
are not maintained or extended by this work.

## Publication retirement and recovery (2026-11-12)

The shared model/history/selection transaction is not the whole wx UI lifecycle.
An interrupted publication can skip observers while editor, grid, visual-tool,
karaoke/timing or modeless Styling owners still borrow replaced rows. The shared
host now retires these borrows before installation, stops pending row-dependent
work, and gates retired input until normal Undo or file-load rebinding restores
live rows. Audio timing participates only as a subtitle-row borrower, not as a
Motion tracking/audio feature.

The wx visual editing adapter present in this development branch has a separate raw row map. The first
actual root RED retained two replaced rows; the fix clears that map and gates
its value-owned controller while retired. The first GREEN then exposed an Undo
termination. CDB traced it to `History::Entry::Apply` publishing `COMMIT_NEW`
before restoring the selection bookmark: old selection IDs were projected into
the new controller and its checked line lookup threw. `ReadLiveSelection` now
projects selection by comparing pointer identities against current document rows
before reading their IDs; the bookmark's later notification restores selection.
It does not weaken controller invariants or catch and hide the exception.
The adapter path originates in `cce3f883c2e`; the history ordering is from
`1dab96f4e62`. Both the initial stale-map RED and failed recovery/debugger logs
remain in `artifacts/motion-safety-visual/root-wx-adapter-*`.

The root `root-wx-seven-green/results.json` records seven passing cases, each with
live-borrow checks, ordinary native capture release, retired input rejection,
normal rebinding, real native EDIT commit, clean Undo and exit 0:
`motion-apply-early`, `motion-apply-selection`,
`motion-apply-early-karaoke`, `motion-apply-selection-karaoke`,
`motion-apply-early-grid`, `motion-apply-selection-grid`, and
`motion-apply-file-rebind`. The last case also checks the actual style/actor/effect
combobox candidates after normal document load. Early-fault adapters must be
retired and empty; selection-fault adapters may already have completed a valid
live rebuild. A retired controller may retain owned value state, but cannot use
it to edit or draw. The root source/binary/result receipt is
`root-wx-seven-binding.json`; it includes pre-existing dirty build inputs and is
not represented as a clean task-only commit.

A final review found a defect introduced by the retirement gate itself:
`BaseGrid::UpdateStyle` skipped independent font/brush caches while retired and
normal recovery never replayed the notification. The shared exp fix was verified
RED then GREEN in `build-dir/artifacts/motion-apply-style-{red,green}-01` and
included in the recomposed, unpushed commit
`f1f6ca70af7589aa5e7fbb789d64daf538595038`. Only row-dependent column/scrollbar
work now waits behind the ready gate; the cache updates happen immediately.
After narrow root integration, the additional exact case
`motion-apply-style-rebind` passed in `root-wx-style-green`: actual font size /
line height / background were 13 / 31 / 0 both while retired and after Undo,
against the pre-fix stale 8 / 20 / 16777215. This observes real font/brush caches,
not just the option store. The seven-case run above predates this cache-only
followup; it was not retried or relabelled as a later run. The final affected
shipping target build and new-case run both exited zero. This is not a dynamic
monitor-DPI or actual Skia-renderer acceptance claim.

Historical evidence above remains bound to its original source receipts.
New host-specific runtime results are recorded below separately.

### Separated wx host acceptance (2026-11-12)

The following independent cases passed with normal exit 0 in the existing
RelWithDebInfo `build-dir` build (wx STC, Skia audio and Skia grid compiled ON):

| Exact case | Final directory under `artifacts/host-motion-validation/wx` | Dispatched receipts / assertions |
| --- | --- | --- |
| `motion-apply-active-drag-up` | `active-drag-up-02` | 10 / 0 |
| `motion-apply-active-drag-capture-loss` | `active-drag-capture-loss-01` | 10 / 0 |
| `motion-apply-active-clip-up` | `active-clip-up-01` | 10 / 0 |
| `motion-apply-active-clip-capture-loss` | `active-clip-capture-loss-01` | 10 / 0 |
| `motion-apply-early-stc` | `early-stc-03` | 9 / 0 |
| `motion-apply-skia-audio` | `skia-audio-02` | 12 / 0 |

The four visual cases establish captured native Down/Move and changed owned
drafts before the publication fault. Stale Up or capture loss cannot mutate the
installed document/history; normal Undo rebinds live rows and a fresh same-tool
edit commits and can be undone. Audio/grid preparation does not steal this
visual capture. These are wx visual controls, not Skia visual tools.

STC receives bounded native WM_CHAR input after a GUI-thread selection request
on the actual selected STC control. Retired text reaches the control but cannot
commit; Undo rebinds it to the active row; fresh input replaces the complete text
and commits exactly. Selected replacement plus character-by-character typing
creates two ordinary Scintilla action groups: first Undo restores `R` (still
modified), second restores the exact original rows/text and clean state. Both
steps are explicitly asserted, not retried until clean. This is not a physical
keyboard or clipboard-paste claim.

The Skia audio case requires the real wx-hosted Skia widget, the same HWND and
presented content throughout. It tests a timing-marker draft with auto-commit
off, retirement to empty markers/range, rejection of stale held movement,
native release, Undo rebind, fresh drag and native Enter commit, then clean Undo.
Other new wx cases explicitly disable the Skia audio runtime. This is neither
Gac audio coverage nor an audio-device playback/output test.

Failures remain retained. Visual Drag attempt 01 constructed a Motion dialog
after the held gesture and thus legitimately switched tools/cancelled capture;
the new harness prepares dialogs while idle and only borrows them during fault
injection. Skia audio attempt 01 had passing state checks but two layout asserts,
so it is not final assertion-free evidence. The underlying two fixed 2x2 option
grids contained 6 and 16 controls. Shared exp commit
`10d602de3c2f48943ff76a84c0902c81563e33aa` changes only their row count to automatic;
the root integration is the same two-line fix. The introducing commit is
`594607edcb660de3153c2c1eb842c919f1d5957a`, not the later formatting commit.

STC attempt 01 used an OS Scintilla select-all message not forwarded by the wx
HWND; attempt 02 exposed the incorrect one-Undo oracle above. Neither is erased
or counted as a pass. STC consumed 3/4 attempts, Drag-Up and Skia audio 2/4 each,
and the other three wx cases 1/4 each. Gac has its separate attempt accounting.
Old exhausted cases were not rerun. All new cases use immutable deadlines.

The affected wx target built successfully. The complete `test-aegisub` target
also exited 0 within its 240-second outer deadline: `full-cpp.xml` records 3221
tests, 3199 passed, 22 skipped, no failures/errors (41.169 seconds). The exp layout
fix separately passed all 289 `*motion_track*` tests. Skipped tests remain skips,
not acceptance of those configurations. Changed probe clang-tidy exited 0 with
no new modernize/performance findings; driver Slopwatch reported zero issues.
No runtime counterfactual/mutation campaign was performed for these new cases.

For reproduction, run one exact case at a time using the invocation in
`tests/gui-automation/motion-apply-publication-fault.md`, with an empty artifact
directory. Do not invoke all cases to bypass previously exhausted budgets.
The source, binary, configuration and result binding is
`artifacts/host-motion-validation/final-binding.json`; relevant source changes
are retained alongside it. Root's pre-existing mixed dirty work is not committed
or cleaned by this verification task.

Deferred wx Measure Best Fit Draw/Combined performance remains root-cause unknown.
Non-Windows platforms, physical input/audio output and the broader complex ASS
and backend matrix remain outside this acceptance. They are not Gac prerequisites.
