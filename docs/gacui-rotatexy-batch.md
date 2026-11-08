# GacUI Rotate XY batch

## Scope and baseline

The batch starts at `e3bf38baf`. The delivered Z rotation and X/Y scaling
baseline is described in [the earlier batch](gacui-rotation-scale-batch.md).
Older roadmap and ledger entries that defer rotation/scale as a whole do not
withdraw that delivered scope. This topic does not overwrite those protected
working copies.

The requested extension is Rotate XY plus representative real-GUI origin,
modifier and collapsed-selected-source acceptance for XY/Z/Scale. None, Drag
and rectangular Clip remain supported. Vector Clip, Perspective UI, Static
Shear editing, Geometry Linking, Nudge/Reset/Normalize framework, new default
hotkeys, multi-document windows and host/platform migration are excluded.
`GeometryEditKind::Perspective` remains the wx edit classification, not a Gac
Perspective capability. Gac XY does not change clip tags or invoke linking.

## Frozen interaction and projection contract

- Shared XY policy takes initial X/Y angles and logical display displacement.
  It doubles displacement, applies Shift dominant-axis constraint, subtracts
  display Y from X rotation and adds display X to Y rotation. Ctrl rounds each
  result to a 30-degree multiple. The current wx `fmod(angle + 360, 360)`
  remainder and four-significant-figure serialization remain unchanged; large
  negative travel is not silently given a new normalization policy.
- Both angle tags use the active line's absolute gesture result for selected
  source IDs. Active outside selection supplies geometry but is not committed.
  Empty selection or a frame-invisible active line cannot begin an edit.
- Origin dragging translates each selected line's own explicit origin or own
  position fallback by the script-space delta. Shift constrains the logical
  display displacement before independent X/Y viewport conversion. XY and Z
  share that origin rule. No-op return restores exact initial text, including
  aliases and fractional values, and does not create document history.
- XY grid/axes use fixed logical display units, matching wx; glyph scale does
  not multiply that grid. Existing `fax`/`fay`, `frz`, `frx` and `fry` project
  the overlay without granting shear/Z editing to this mode. Projection applies
  shear, negative Z, negative X, negative Y and the existing LayoutRes-adjusted
  camera distance.
- The original 760ac1103 segment policy required both endpoints in front of
  the inclusive near plane (camera denominator at least one), omitting a whole
  crossing segment. The [shared-port follow-up](shared-visual-transform-port.md)
  supersedes that rule: one shared path retains endpoint order and clips finite
  crossing segments at the same plane. Fully hidden or invalid segments are
  omitted, not mapped to zero. An
  independently valid origin marker remains available. Nonfinite gesture data
  or nonpositive viewport/script allocation is rejected without changing the
  last valid state. Finite inputs whose canvas/delta/target computations overflow
  are also rejected before any selected row is changed. Invalid Release still
  retires the interaction and retains the last valid draft; it is not a capture
  leak or a blanket Cancel. Singular/edge-on projected grid is not itself a new
  handle.
- The existing immutable actual-drawn snapshot is the only GUI hit-test input.
  Pending/uploaded geometry does not authorize interaction. The established
  preview/session, revision/source-generation admission, Final ownership and
  legal Finish/Cancel transitions remain the owners; no second history,
  renderer, swap chain, child presentation window or CPU-readback path is added.
- Supported rail order is None, Drag, Rotate Z, Rotate XY, Scale, rectangular
  Clip. Command labels, icons, radio state and localization use existing routes.
  Configured test shortcuts are not product defaults. Body/timing/caret drafts
  remain owned by the shared document/editor.

wx already has XY Nudge routing. The Gac consumer deliberately does not add it
in this batch and is not claimed to provide complete wx operation parity.

The following verification is the original 760ac1103 delivery record. The later
[shared-port and clipping acceptance](shared-visual-transform-port.md) reports
its own source-bound CPU closure and single directed Gac GUI scope; it does
not turn this historical three-renderer result into a new certification.

## Actual verification

Configuration: Windows x64, VS 18 2026, RelWithDebInfo, fresh isolated Core
and Integration builds. wx/Gac, tests, smokes and Gac automation are enabled.
Gac Skia audio is enabled; Skia visual tools/drawing and wx Skia audio/grid are
disabled. Installed dependencies are read-only. The main checkout CMake cache
is not reconfigured. Exact source/configuration/binary identities are retained
with the external batch evidence; no whole-tree fingerprint inventory is used.

The reviewed and built tracked patch relative to `e3bf38baf` is
`a3de3112f13ff1328dbef6ab5e17156fe4ff121d880eb0eaffbe29b556ffa684`.
After the final build there are no production/test-source changes during GUI
acceptance. Documentation and delivery receipts are separate from that patch.
The independent reviewer found no unresolved source/assertion blocker, including
a follow-up comparison of all lint-only changes.

| Requirement | Evidence |
| --- | --- |
| wx direction, doubled logical delta, Shift ties, Ctrl and signed wrap | `visual_transform_policy.rotate_xy_matches_wx_axis_snap_and_signed_wrap`: passed |
| Nonzero X/Y/Z, shear and inherited/override scale reading | `visual_edit_controller.rotate_xy_reads_shear_and_preserves_style_and_override_pose`: passed |
| Nondefault/anisotropic viewport and invisible selected sources | `visual_edit_controller.rotate_xy_uses_active_display_delta_for_selected_invisible_sources`: passed |
| Per-source origins, position fallback and display-axis constraint | `visual_edit_controller.rotate_xy_origin_uses_per_source_fallback_and_display_axis_constraint`: passed |
| Modifiers, serialization and exact returned-source no-op | `visual_edit_controller.rotate_xy_modifiers_return_to_baseline_restores_exact_source`: passed |
| Empty selection, invisible active, nonfinite input and zero viewport | `visual_edit_controller.rotate_xy_rejects_empty_invisible_and_nonfinite_input_without_losing_last_preview`: passed |
| Independent numeric projection order and point admission (segment omission superseded by the shared-port follow-up) | `visual_transform_overlay.rotate_xy_projects_shear_before_rotation_and_omits_camera_degeneracy`: passed |
| Immutable constant-size XY overlay and edge-on valid origin | `visual_edit_controller.rotate_xy_snapshot_is_immutable_constant_size_and_retains_safe_origin_at_edge_on_pose`: passed |
| Unselected active preview and supplied-snapshot-only origin hit test | `visual_edit_controller.rotate_xy_unselected_active_preview_follows_hold_and_displayed_hit_test_only`: passed |
| Rejected Release retains exact last-valid draft/geometry and retires capture | `visual_edit_controller.rotate_xy_invalid_release_retires_capture_and_keeps_last_valid_draft`: passed |
| Canvas overflow and atomic per-target origin overflow rejection | `visual_edit_controller.rotate_xy_rejects_origin_projection_overflow_and_atomic_target_addition_overflow`: passed |
| Focused shared regression | `test-aegisub` with controller/transform-policy/transform-overlay/scale-policy filter: 43 passed, zero skips/failures/errors/disabled/incomplete |
| Complete final integration C++ suite | `test-aegisub`: 2900 discovered, 2868 passed, 32 skipped, zero failures/errors/disabled/incomplete; XML exactly matches compiled discovery |
| Required targets and static analysis | `Aegisub`, `AegisubGac`, `gtest-run`, `gacui-visual-tools-smoke`, `gacui-media-commands-smoke` built; all 11 changed cpp files analyzed; zero new modernize/performance diagnostics, existing warnings retained |
| Native XY actual subtitle preview, snapshot/Final admission, history and lifecycle | `VisualToolsNativeRotateXYUsesProjectedPreviewAndExactHistory`: passed on all three renderer runs |
| XY/Z origins, modifiers and actual selected hidden fold sources | `VisualToolsNativeTransformOriginsModifiersAndFoldedSources`: all eight subcases passed on all three renderer runs |
| Existing Z and Scale behavior | `VisualToolsNativeRotateZPreservesPreviewIdentityAndExactHistory`, `VisualToolsNativeScaleUsesInheritedPercentagesAndExactHistory`: passed on all three renderer runs |
| Drag, RectClip and established lifecycle regressions | All 14 prior native cases remain in the exact ordered 16-case passing manifest on each renderer |
| Real rail/configured keys, docked/detached, drafts, guards and single Finish | `SmallCommandsVisualHotkeysPreserveDraftsAndFinalizePreviewOnce`: passed, alongside `SmallCommandsToolbarHotkeyAndDynamicMenuPreserveDraftsWithoutMedia` and `SmallCommandsAspectAliasesShareRadioCustomCancelPlaybackAndBusyOwner` |

The 32 C++ skips are 11 disabled Skia drawing cases, three unavailable AviSynth
cases, 17 unavailable xy-VSFilter cases and one Unix-name case on Windows. They
are not passes, and there are no missing-libass/libplacebo staging skips.

### Real GUI runs and source-owned evidence

| Run | Actual backend | Exact result | Retained run directory |
| --- | --- | --- | --- |
| R1 | OpenGL | 16/16 native cases | `gacui-visual-tools-13cf635baf7a4da08e224a7163f9ded0` |
| R2 | libplacebo | 16/16 native cases | `gacui-visual-tools-db52d6eee03045ea962b405a453781f7` |
| R3 | OpenGL, forced fixed-function | 16/16 native cases | `gacui-visual-tools-4122a7f7be144b9090397dd9e24e1157` |
| I1 | Real workspace, OpenGL path | 3/3 ordered cases | `gacui-media-commands-bcfe24eaaa8845188e4e898c1497a8e0` |

R3's own renderer NDJSON log contains two `video/out/opengl` records from
`OpenGLVideoRenderer::LoadFunctions` line 136 explicitly executing the forced
fixed-function branch. This is stronger than the supervisor request flag and
is not an automatic shader-fallback observation. Actual continuous subtitle
provider is `libass` with `PremultipliedOverlay`. A requested CSRI provider that
falls back to libass does not certify CSRI/xy-VSFilter.

The new folded-source matrix has eight named subcases: XY Shift-origin, Z
origin, XY Shift+Ctrl, Z Ctrl, Scale Shift, Scale Ctrl, Scale Alt and Scale
Shift+Ctrl+Alt. Every subcase has four source rows, exactly two selected hidden
source rows in an actual collapsed projection, stable source IDs, each source's
own exact output, unchanged non-owned tags/body/Event metadata and an unselected
sentinel. Every transform adds exactly one revision and verifies exact Undo/Redo
and Save/reopen. Input receipts include the modifiers actually delivered to the
mouse listener, not only the requested IO string.

The XY lifecycle case carries nonzero X/Y/Z/shear and non-100 scales through
actual subtitle-only preview pixels and nonnull completed snapshots. The
committed baseline stays unchanged during preview. Frame/rebind/viewport rows
show one revision increment, matching upload/draw and retired owner/capture;
source generation, external revision, document replacement, capture loss and
late input retain their established explicit transition assertions. I1 uses
one real workspace/profile/document with docked and detached continuation;
it does not imply restart-persistence acceptance for unrelated settings.

The parent inspected original images for XY, XY/Z origin, Scale Alt and both
workspace hosts, including renderer variants. Pixel inequality proves changed
rendered preview, not pixel-perfect independent validation of every grid line.
Controlled Events/Styles/Info checks and exact event text do not establish
arbitrary ASS whole-file byte equivalence. Continuous 120-sample counters are
dispatch/update observations, not scan-out or end-to-end latency measurements.

## Retained failures and corrections

- Core build attempt 1 failed because new nonfinite test coordinates mixed
  float/int brace arguments, making the two Vector2D constructors ambiguous.
  Explicit float literals fix the fixture without removing cases or assertions.
  The failed patch/log/receipts remain retained; final focused and full runs are
  on the corrected source.
- Before acceptance, static review identified new-consumer finite-overflow
  rejection paths that could leave Release capture alive or mutate a target
  before discovering another invalid result. Two necessary tests were written
  before the correction. Updates now validate the complete candidate first and
  all rejected Release paths reach common retirement. This is a new consumer
  issue, not an exp-first repair of an existing shared wx defect.
- The Gac fixture introduced by `21f1e6db3` compared two null drawn snapshots
  during an explicitly undrawn Final upload and described this as preservation
  of previous geometry. DebugSnapshot invalidates the drawn observation at that
  boundary. The fixture now explicitly records null/frame-minus-one invalidation,
  with separate positive owner/upload/document/capture checks; baseline/preview
  still independently require nonnull completed snapshots.
- Four Core-test and nine native-fixture new modernize diagnostics were removed
  using designated initializers/type inference without changing data/assertions.
  Separate Ninja analysis initially lacked same-source VS-generated resource/
  bitmap header paths; verified generated include paths resolved the tooling
  errors without changing the production cache or suppressing checks. Original
  failed analysis logs and diagnostic YAML remain retained.
- A temporary unit-launch preflight had a PowerShell parameter spelling error
  before any compiler/test process launched. Internal scratch paths also proved
  nonpersistent across sandbox calls and were moved to stable non-stageable
  external storage. These are tooling/setup failures, not product passes.
- R2 was refused before CTest/GUI startup by a temporary outer-launcher date
  bug: JSON automatically became a UTC DateTime, then culture-string reparsing
  lost Kind and applied the local offset again. The corrected launcher preserves
  strings and uses DateTimeOffset UTC conversion. Independent arithmetic checks
  and review confirmed the unchanged original deadline and retained refusal;
  no GUI start or budget reset occurred. Synthetic boundary arithmetic is not
  empirical near-deadline launch certification.
- The first R3 log query searched the wrong extension/wording. Reading the
  actual NDJSON records found both force-branch messages; no GUI rerun or source
  change was required. Other read-only observation preflight/parser mistakes
  are retained separately, not converted into product/GUI failures.

No GUI scene failed, no crash/dump success is claimed, and no product-source
change or GUI repair/retry followed the first GUI launch.

## Budget, retention and remaining limits

The GUI window was recorded before first startup at 2026-10-28 06:25:11 UTC
and retains the original deadline 07:55:11 UTC. Four of six starts were used;
two were not needed. One prelaunch refusal is retained and consumes no start.
The final workspace run completed at 06:37:35 UTC. Each actual CTest process
start plus its complete outer window fits before the original deadline.

Directed limits remained business150/native170/supervisor180/CTest195/outer240
seconds. Workspace limits remained business90/native110/supervisor120/CTest135/
outer180, individual HTTP at most five seconds under the same scenario deadline.
Private desktops used owned native IO or AutomationService HTTP Controls/IO,
with no global input. All supervisors completed normally, without timeout.

The primary archive is the user-selected external batch destination, independent
of managed source worktrees. It retains raw ASS, images, drawn/owner/state,
boundary/input/source-ID receipts, JUnit, supervisors, all failures, reviewed
patches, test-first patches and the two fixture EXE/PDB pairs with positively
matched GUID/age. Exact local links and managed archive results belong to the
final delivery receipt. The original eight main-checkout files are protected
by the before/after receipt and are excluded from commits. No push occurs.

Unverified/outside scope: other GPU/platform/physical-DPI configurations,
physical input/scan-out, Skia visual rendering, arbitrary ASS sections, full
wx/Gac operation parity and Gac XY Nudge. wx rendering/performance also remains
unmeasured: shared CPU-projected XY geometry replaces the old raw-3D GL batch
with approximately 1010 segment calls and midpoint-alpha fades. This is a known
acceptance boundary, not an observed slowdown or a claimed wx performance pass.

Reproduction uses the checked-in native/workspace fixtures and runner. From the
repository root, use the isolated configured build as `$BuildRoot` and retain
JUnit for `gacui_visual_tools_smoke`,
`gacui_visual_tools_libplacebo_smoke`,
`gacui_visual_tools_compatibility_smoke` and `gacui_small_commands_smoke`.
No default shortcuts or main-checkout CMake reconfiguration are needed. The
external bounded launcher
and budget ledger are retained with the receipt rather than installed as a
second product test framework.
