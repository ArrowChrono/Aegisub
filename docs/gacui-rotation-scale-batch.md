# GacUI Z rotation and X/Y scale batch

## Delivered scope

This batch starts at `920c25f8a`. The user explicitly cancelled UI-10 after the
SDK lifetime audit. No same-process or separate-process New Window, SDK change,
gitlink update or application-owner refactor is delivered. The source audit is
retained in [the UI-10 record](gacui-ui10-sdk-lifetime-gate.md).

Z rotation and X/Y scale are implemented and accepted for the Windows x64,
RelWithDebInfo, OpenGL (including forced fixed-function compatibility) and
libplacebo native-automation workflows below. This is a narrow
VIS-02 extension, not approval of XY rotation, vector Clip, perspective,
measurement, tracking, Static Shear, Geometry Linking, Best Fit, drawing or
ASSDraw. It is not a default-host switch, wx retirement, Skia visual migration
or cross-platform certification.

## Ownership and behavior

- Framework-free gesture and projected-overlay helpers are extracted from the
  actual wx rotation/scale implementations and consumed by wx and the shared
  controller. `ReadLine` shares style/default/override resolution, including
  legacy `\fr` precedence.
- Gac adds `video/tool/rotate/z` and `video/tool/scale`, localized labels and the
  existing icons. The rail preserves supported wx relative order: None, Drag,
  Rotate Z, Scale, rectangular Clip. No product default hotkeys are added.
- Rotation applies the active absolute angle to selected targets. Origin drag
  translates each target's own origin or position fallback. Scaling uses logical
  display displacement, Shift constraint, Ctrl snapping and Alt ratio locking.
- A gesture owns immutable active-source and preview geometry. Active lines
  outside selection do not implicitly join it. A snapshot can follow their
  gesture geometry without committing the unselected active line.
- Gac restores exact original text on return to initial geometry and removes an
  empty draft, including aliases and fractional scales. This no-op transaction
  policy does not claim identical wx returned-gesture normalization bytes.
- Existing composited surface, actual-drawn snapshot admission, preview session,
  revision/generation guards and one-transaction Finish remain the owners. No
  child presentation window, second swap chain, normal-path CPU readback or
  implicit renderer fallback is added.
- Stored selection contains source rows, not only displayed fold rows. Both
  transform modes process all selected IDs; only the active line must be
  frame-visible. Folded/hidden participation is source-confirmed, not a new-mode
  collapsed-fold runtime certification in this batch.

## Defects and retained failed evidence

### Shared zero-axis Alt ratio

Dominant-axis ratio divisions introduced in `e57035c832` could divide by zero
after a scale reaches zero. The shared policy rejects undefined updates and
retains the last valid preview rather than inventing fallback geometry.
Exp-first repair `301bc1619` was verified in exp's unchanged RelWithDebInfo
configuration: 2867 passed, two skipped; all ten focused scale-policy tests
passed. The new Gac consumer is not backported to exp.

### Final presentation and pointer admission

The Gac context-only admission/Finish ordering originated in `cce3f883c2`.
`EndVisualPreview` can notify synchronously before the caller clears `preview`,
while presentation still awaits the exact Final draw. New presses now check
actual controller interaction plus active presentation, not the late-cleared
boolean. Move/Release and legal Finish are not mechanically changed to Cancel.

A1/A2 stopped at a compound test assertion that confused SDK native capture
with visual-owner capture. GacUI automatically captures native mouse Down
before composition dispatch. Those failures do not empirically prove visual
reentry; the earlier interpretation was too strong and is superseded.

The corrected observation checks real controller interaction, visual capture,
stable Final interaction ID, upload/frame identity and document invariants
separately. It expects SDK native capture until Up while requiring visual owner
retirement. Every Down operand is saved before assertions. The diagnostic
accessor is read-only: no state mutation, callback, synchronization or pumping.
A3 and A4 passed this owner-specific boundary and subsequent new-owner admission.

A3 then exposed an independent rotation-oracle defect. It used integer native
input `PointAt` as geometric origin, whereas production projects a continuous
logical origin. Recorded allocation and delivered points independently yield
299.5472950605 degrees, serialized to four significant figures as 299.5, exactly
the actual result. The old rounded-origin oracle incorrectly expected
299.596515. The corrected test uses continuous allocation and exact serialized
comparison with zero tolerance, not a larger tolerance.

I1 completed the docked/detached interactions but failed a later draft guard.
Fresh pre-key Controls already contained the wrong body: brace-prefixed typing
wrapped a nonempty ASS selection, following intended smart typing. The fixture
now uses actual HTTP focus/Ctrl+A/Delete, proves empty text before typing, and
checks the original exact draft/caret/history invariants before and after keys.
No production typing behavior was changed. I2 passed the corrected workflow.

All A1/A2/A3/I1 failures remain retained; later passes do not replace them.

## Actual verification

Configuration: Windows x64, VS 18 2026, RelWithDebInfo; fresh integration build;
wx/GacUI, automation trial, tests and smokes enabled; GacUI Skia audio enabled,
Skia visual rendering disabled. Installed dependencies are referenced read-only.
The original main-workspace build configuration is not modified.

| Requirement | Evidence |
| --- | --- |
| Shared rotation and per-line origin fallback | `visual_edit_controller.rotate_z_uses_active_angle_for_selection_and_replaces_legacy_alias`, `visual_edit_controller.rotate_origin_uses_each_lines_fallback_and_anisotropic_viewport`: passed |
| Scale modifiers, active/selection and no-op snapshots | `visual_edit_controller.scale_preserves_selection_and_uses_display_delta_with_snap_and_ratio`, `visual_edit_controller.transform_empty_interactions_and_invisible_active_lines_do_not_edit`, `visual_edit_controller.transform_active_outside_selection_tracks_preview_without_editing_active`, `visual_edit_controller.transform_return_to_press_restores_exact_source_and_erases_drafts`: passed |
| Zero-axis ratio policy | All ten `visual_tool_scale_policy.*` cases passed |
| Complete integration C++ suite | 2889 total, 2857 passed, 32 skipped, zero failures/errors/disabled; XML retained |
| Initial dependency-staging run | 2889 total, 2843 passed, 46 skipped, zero failures; preserved unchanged |
| Host/fixture builds | `AegisubGac`, `Aegisub`, `gacui-visual-tools-smoke`, `gacui-media-commands-smoke` built successfully |
| A4 directed native workflow | `gacui_visual_tools_smoke`: all 14 exact ordered cases passed, including `VisualToolsNativeRotateZPreservesPreviewIdentityAndExactHistory` and `VisualToolsNativeScaleUsesInheritedPercentagesAndExactHistory` |
| I2 real workspace combination | `gacui_small_commands_smoke`: all three exact ordered cases passed, including `SmallCommandsVisualHotkeysPreserveDraftsAndFinalizePreviewOnce` |

A4 verifies multilingual/multistyle ASS, explicit and inherited values, stable
selection/active identity, actual subtitle-only preview pixels and completed
snapshot identity, immutable committed baseline during preview, one transaction,
exact Undo/Redo, Save/reopen of complete Events/Styles/Info and absent attachment/
extradata sections for the controlled fixture. It also verifies rotation capture
loss, nondefault scale zoom/pan and, for both modes, frame changes, subtitle
rebind, held viewport changes, source generation, external revision and full
document replacement. Late input cannot add another commit or resurrect state.
The supplied-section oracle is not arbitrary-section or byte-exact whole-file
certification; generated project/UI metadata is separate.

I2 uses real XML rail and configured HTTP hotkeys, no-video/hidden/modal/source
busy guards, exact body/timing/caret draft preservation, docked rotation,
detached scale, tool-switch Finish, no duplicate late release and exact history.
HTTP callbacks drain, service stops and final UI barrier completes before normal
exit. The parent inspected both native and workspace transform preview images.

The 32 C++ skips are 11 disabled Skia drawing, three unavailable AviSynth runtime,
17 unavailable xy-VSFilter and one Unix-name case on Windows. They are not passes.

## Budgets and remaining limits

Original directed allocation: A1/A2 used 2/2. The user later authorized five
additional directed attempts; A3/A4 used 2/5. Original composition allocation:
I1/I2 used 2/2. UI-10 is cancelled and used zero. No category is borrowed.
The original 60-minute GUI deadline is not reset. A proposed compatibility run
was refused before process launch because its complete fixed window would no
longer fit; it consumed no attempt. No further GUI launch followed that original cutoff. The user subsequently authorized the three remaining directed starts in a new 60-minute window; the supplemental record below does not reset the earlier attempts.

Directed limits remain business150/native170/supervisor180/CTest195/outer240
seconds. Composition remains business90/native110/supervisor120/CTest135/
outer180, individual HTTP at most5 seconds; each inner wait is bounded by the
same scenario deadline. Private desktops are serial and use no global input.

The opt-in collector validates PID/path/start and owned HWND/PID/TID, uses local
symbols only, and attempts bounded stacks plus normal minidump. Its eight-second
maximum is best effort after cleanup reserve. Failed fixture processes exited
before collection; actual receipts say target_exited with no dump and null
completion/detach. No live debugger-capture success is claimed.

Remaining unverified configurations include Skia visuals, physical input/scan-out,
other GPU/DPI/platforms, GUI origin/modifier gestures and explicit new-mode
collapsed-fold scenarios.
Older Drag-only or other-renderer results do not close those limits.

## Evidence and delivery

Run directories: A4 `gacui-visual-tools-3937cbd011c2403d8a99f7a451aadcc9`;
I2 `gacui-media-commands-4ded9e5445cc4789bf3e0aef307a1102`. Raw failures,
source patches, small binary identities, candidate EXE/PDBs, ASS, pixel captures,
input/state chains, boundary TSVs and XML remain under build artifacts. A verified
copy is retained in the main workspace's ignored `artifacts/ui10-visual-session`.

The scoped capability is integrated only after A4/I2 and independent review.
Exact revision and final receipts are in Git and artifacts. Original eight dirty
files remain byte-for-byte unchanged and are not included in batch commits.
Protected migration ledger/roadmap content is not overwritten. No push occurs.
Managed archive rejects completed A/B trees because another task owns/uses them;
no manual deletion or bypass occurs. Integration build/evidence remain available.
## Supplemental renderer acceptance

The supplemental window starts at 2026-10-28 03:24:43 UTC and ends at
04:24:43 UTC, with three starts maximum shared between both renderer variants.
All original directed per-attempt deadlines remain unchanged. No other VIS-02
capability is included. Only the integration cache enables the existing optional
libplacebo smoke registration; the delivery-workspace cache is untouched.

R1, `gacui_visual_tools_libplacebo_smoke`, passes all 14 exact ordered cases on
production revision `21f1e6db3` without rebuilding or changing its visual binary.
Both requested and actual backend are `libplacebo`. Rotate/scale drawn snapshots,
Final-owner admission, all three boundary rows, exact history and saved ASS
assertions pass. Representative preview images were inspected. The continuous
preview uses actual `libass` / `PremultipliedOverlay`, with 120 samples, 48 selected
rows and 144 document rows; zero source uploads and full syncs are recorded.
This does not imply physical-input, scan-out or other GPU/platform acceptance.

R2, `gacui_visual_tools_compatibility_smoke`, fails during launch receipt
validation, before any of the 14 cases completes. The recorded executable path
is null. The consumer introduced by `21f1e6db3` reads `Process.MainModule`
immediately after `CreateProcessW`, which does not establish module-list
readiness. The failure is not evidence that the compatibility renderer failed.
The failure collector rejects the incomplete identity; no dump or successful
detach is claimed. The original failure remains retained.

The runner now queries `QueryFullProcessImageNameW` through `SafeProcessHandle`
at all three identity reads, preserving exact PID, start-time and path checks.
It adds no delay, retry, expected-path fallback or relaxed scene assertion.
A single hidden, suspended console probe compiles the actual helper extracted
from the runner: MainModule is null while the kernel image query returns the
correct path, with matching PID and stable start time. Owned-handle termination
and bounded cleanup complete. This probe launches no GUI or Aegisub and is not
substituted for renderer acceptance. Independent review finds no blocking issue.

The third GUI start remained unused in that window: disk space fell below the 15 GiB reserve,
and no complete 240-second launch window remained after 04:20:43 UTC.
No timeout or reserve was relaxed. Compatibility acceptance was left open; the
later acceptance below requires actual OpenGL and the explicit forced pipeline
message, not only the request flag.

Supplemental run directories are R1
`gacui-visual-tools-af121917937a429b938112c819c7fe5f` and R2
`gacui-visual-tools-4a65eef972594d6b89ecaef0f2a82411`. The ignored
`artifacts/ui10-visual-session/renderer-acceptance` archive contains the budget,
CTest XML, identity diagnosis, patch and deterministic probe; the original
failure is retained in its sibling run directory.
Rebuildable OBJ/PCH files were removed to restore headroom. Duplicate failed
candidate EXE/PDB copies were removed from integration artifacts only after
matching their retained delivery-archive copies by hash; no failure was erased.

### Final forced-compatibility acceptance

The user authorized the remaining single start in a new window from
2026-10-28 04:42:53 UTC to 05:12:53 UTC. R3,
`gacui_visual_tools_compatibility_smoke`, passes all 14 exact ordered cases in
5.49 seconds under Windows x64 RelWithDebInfo, on source revision `f4283385c`.
The visual EXE still matches the production build at `21f1e6db3`; only the runner
identity fix and documentation changed after that build. No source, fixture or
assertion was modified during this final window.

The backend receipt reports requested and actual `opengl`. Its own renderer log
contains two explicit forced fixed-function compatibility pipeline messages,
confirming execution of the force branch rather than merely a request flag or
automatic shader fallback. The supervisor reports normal completion, exit zero,
no timeout, private-desktop native input and no global input. The owned process
is no longer present. This does not claim a per-instance pipeline snapshot field.

Both `VisualToolsNativeRotateZPreservesPreviewIdentityAndExactHistory` and
`VisualToolsNativeScaleUsesInheritedPercentagesAndExactHistory` pass, alongside
all original Drag/Clip/lifecycle cases. The parent inspected both preview images
and verified the drawn revisions, stable Final owner and unchanged document
while Final is pending. Each mode's frame/rebind/viewport boundary rows show
exactly one revision increment, upload matching draw, and retired captures and
interaction ID. Exact Undo/Redo and saved Events/Styles/Info assertions pass.
The controlled fixture still has no attachment/extradata sections; this is not
arbitrary whole-file byte-equivalence certification.

Continuous preview records actual `libass` / `PremultipliedOverlay`, 120 samples,
48 selected rows, 144 document rows, zero source uploads, zero full syncs, two
overlay uploads and two incremental syncs covering 96 rows. These are dispatch/
tick observations, not physical-input or scan-out latency measurements.

R3 is `gacui-visual-tools-256240fdb912407296e2504fddd04dd5`. Its complete raw
artifacts and the separate `compatibility-final` budget, CTest XML and acceptance
receipt are retained under the delivery archive. R2 and all earlier failures
remain unchanged. The final window uses one of one starts; no directed attempts
remain. Original business150/native170/supervisor180/CTest195/outer240-second
limits were retained, without retries. No other VIS-02 tool was added.
