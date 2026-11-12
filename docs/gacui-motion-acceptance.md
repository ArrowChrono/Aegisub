# Motion Track acceptance follow-up

## Scope

This follow-up distinguishes acceptance gaps from missing implementation.
Existing native Motion scenarios, planner model tests and geometry tests remain
valid within their recorded scope. Toolbar preference reload is not evidence
for Motion-specific settings reload.

## Independent serialized precision contracts

The existing contracts are not silently unified. Similarity position follows
`position_decimals`, Exact pose is serialized with two decimal places, and
Compact pose uses the existing 0.05 degree / 0.05 percentage-point channel
fit thresholds. These are not a promise of 0.05-pixel corner error. Affine and
Homography use the existing Exact 0.05 storage-pixel budget and Compact
`compact_epsilon`; insufficient representation precision must reject rather
than enlarge that budget.

| Boundary | Required independent acceptance | Original gap before this follow-up |
|---|---|---|
| Exact | Genuine rotation/scale for all three nontranslation models, shear for Affine and perspective for Homography; known drawing corners, nonuniform script/storage scales, position decimals 0/2/6; actual Apply then save/read ASS, select each event at the frame's EXACT timestamp | Existing model and position/geometry tests do not provide the complete independent serialized-output oracle |
| Compact | Finite VFR nonlinear motion with an interior failed hold; actual Apply and save/read ASS; independently evaluate event-relative move/t timing and all original sample timestamps, complete held pose and coverage | Existing pose/VFR/hold tests are not a complete independent serialized-output combination |
| Atomic reject / recovery | Affine/Homography two-target transaction with one unrepresentable nontranslation target; verify unchanged actual text/time, selection and commit count on failure; raise precision only and reapply original source in one transaction | Existing planner rejection tests do not close the real Apply/save/read combination; Similarity does not acquire a new pixel-budget rejection requirement |

Expected geometry must start from known original drawing coordinates and the
input matrix. Actual geometry must be decoded from saved/reloaded ASS without
reusing production `EvaluateEffectiveAssState`, `EvaluateAssBaseBounds`,
`ForwardQuad`, solver or formatter as its oracle. A narrow test-side numeric
consumer should reject unsupported geometry semantics explicitly. Equivalent
Affine/Homography tag representations need not have identical bytes. Raster
screenshots can supplement, but cannot alone prove 0.05-pixel numeric error.

Source references: `src/motion_track/geometry_apply.cpp` output-error selection;
`src/motion_track/apply_plan.cpp` Compact pose thresholds and Exact Similarity
formatting. Existing test evidence: `tests/tests/motion_track_apply_plan.cpp`,
`tests/tests/motion_track_geometry_apply.cpp`, and
`tests/tests/motion_track_apply_source.cpp`.

The table defines the acceptance contracts. The earlier Similarity slice and
the later independent matrix below record their respective evidence; gaps are
not claims of unimplemented model capabilities. No precision production behavior
was changed in either follow-up. Other platforms/backends remain separate
coverage boundaries. Motion tracking and Apply do not consume audio; physical
audio-device output is a host playback acceptance concern, not a Motion
completion requirement. Measure wx Best Fit Draw/Combined remains
deferred with root cause unknown.

## Fresh-process Motion options acceptance

Windows x64, RelWithDebInfo, private native desktop, 120 DPI (125%). The
`gacui-motion-track-smoke` target was built in the existing automation-trial
configuration. Final evidence:
`artifacts/motion-acceptance/motion-run-3/gacui-motion-track-fcd36c401d454827aac912c4d0d14494`.

The original six scenarios passed, followed by a distinct fresh-process case:
`MotionTrackFreshProcessReloadsPersistedOptionsIntoActualDialog`. First PID
42312 and reload PID 36236 exited normally with code 0 using the same profile.
The runner checked explicit normal-cleanup receipts and typed on-disk settings
both before and after the second process. Its reload budget comes from the
original supervisor deadline, not a new timeout.

All eleven persisted Motion options use nondefault sentinels: Model 1,
Direction 0, Apply Mode 1, Position Decimals 4, Search Radius 12, Smooth Frames 3,
Stabilize true, Scale Border Shadow Blur true, Apply Fad true, Template Refresh
false, and Compact Error 0.37. The second process verifies loaded options and
all ten corresponding real dialog controls; Search Radius has no dialog control
and is verified through loaded options and disk. Same-process reopen and host
reattach retain these values too.

Reproduce from the repository root:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-motion-track-smoke --parallel 4
pwsh -NoProfile -File tests/smoke/run-gacui-runtime-smoke.ps1 -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-motion-track-smoke.exe -ArtifactsRoot artifacts/motion-acceptance/motion-run -Suite motion-track -TimeoutSeconds 210
```

Failure evidence is retained. Run 1 passed the earlier smaller sentinel set but
did not cover every persisted option. Expanded run 2 failed because the new test
clicked Apply Fad after switching to Similarity, where that Translation-only
control is correctly disabled. Run 3 sets Smooth Frames, Template Refresh and
Apply Fad while Translation is selected, then switches to the final Similarity
sentinel; none of the final value checks were removed. This is a test-input
ordering correction, not a Motion production fix.

## Playback and acknowledged audio-clock composition

This is host playback lifecycle integration evidence: Analyze retires existing
playback before video analysis. Motion tracking and Apply do not consume audio.
Physical audio-device acceptance is not a prerequisite for Motion completion.

Final complete playback suite: **9/9**, process exit 0, isolated native desktop,
OpenGL, RelWithDebInfo. Evidence:
`artifacts/motion-acceptance/playback-run-4/gacui-playback-91733d217b1544f7a0ff963c9ca3651f`.
New case:
`MotionAnalyzeRetiresAcknowledgedPlaybackClockBeforeJobCompletion`.

The real workspace PlaybackController and AudioSession first reach Playing with
an acknowledged nonzero playback identity and sampled audio clock. Actual native
Analyze input starts a source-bound Motion job while a decode gate holds it
pending. The test immediately requires Stopped controller state, revoked
`audio_clock`, zero playback identity and epoch sample timestamp. It separately
waits for the asynchronous audio worker's stop acknowledgement while the same
Motion job remains pending. Only then does it release the gate and require the
same job's single terminal completion, completed tracking snapshot, unchanged
source/timing and untouched subtitle entries, revision and history. One absolute
30-second scenario deadline covers these stages. The TSV records actual states
before checks, including incomplete-exit evidence on failure.

The final TSV records acknowledged clock identity 1; pending job identity 1 with
clock identity 0; and one terminal completion with controller stopped, no clock,
no playing/stopping audio, no pending session job and document revision still 2.
The terminal snapshot has at least four tracked samples. Done/total are progress
publication counters, not the sample count or an end-to-end timing measurement.
The existing detached lifecycle scenario now also verifies all eleven main
buttons, the three actual column allocations and visible Vector/Measure/Scale
subtools at the real minimum-size detached host.

This uses a deterministic SilentPlayer with the actual audio-worker handshake,
not physical audio-device output. It proves clock retirement at the observed
pending/terminal boundaries; the static Analyze implementation stops playback
before capturing work, but the test does not dynamically instrument the exact
stop-before-capture instruction order. No new playback counterfactual was run.

Reproduce:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-playback-smoke --parallel 4
pwsh -NoProfile -File tests/smoke/run-gacui-runtime-smoke.ps1 -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-playback-smoke.exe -ArtifactsRoot artifacts/motion-acceptance/playback-run -Suite playback
```

Retained failures and corrections:

- Run 1's new oracle conflated synchronous clock cancellation with asynchronous
  device-stop acknowledgement. AudioSession clears identity/timestamp immediately
  but preserves `playing` until worker publication. Its original failure did not
  record enough fields to attribute the exact predicate retrospectively. The
  corrected test checks both boundaries separately without enlarging its budget.
- Run 2 passed the new Motion case but failed the old detached-rail selected
  state oracle. `cce3f883c2e` assumed slot zero was None; `14b89af851c` changed that
  slot to Cross, retaining programmatic None. Fresh None must have no selected
  main button; actual first-button input must select Cross.
- Run 3 again passed Motion, then exposed the old three-button adjacency oracle.
  The expanded XML rail from `14b89af851c`, `94bd7babd9c`, `f094a1aa1cad` and
  `dd5435c33375` includes the later tools, separators and secondary allocations.
  The final test checks the complete current layout and named native mode
  transitions, not measured compensating offsets. Production code was unchanged.

## Independent Similarity Exact serialized precision slice

Three parameter cases pass:

- `position_decimals/motion_track_similarity_serialized_precision.exact_apply_save_reload_preserves_every_sample_pose/Decimals0`
- `position_decimals/motion_track_similarity_serialized_precision.exact_apply_save_reload_preserves_every_sample_pose/Decimals2`
- `position_decimals/motion_track_similarity_serialized_precision.exact_apply_save_reload_preserves_every_sample_pose/Decimals6`

Each applies Exact to two targets with genuine rotation/scale, nonzero eccentric
positions, two-axis translation and nonuniform initial scale. Actual ASS file
save/read is followed by an independent strict static-tag numeric consumer at
all twenty original sample timestamps per target. Analytic inputs supply
expected position, rotation and scale; the oracle does not reuse production
ASS geometry evaluation, solver or formatter. Position uses its decimal
quantization budget; rotation/scale use their two-decimal channel budget.
Unknown/duplicate transform tags fail, rather than being silently ignored.
Event coverage/boundaries, target count, Style/Effect/Actor, escaped body content,
bold tag and the complete unselected event are also checked.

The focused selection passed 8/8 (five existing ApplySource cases plus the three
new parameter cases). The complete `test-aegisub` target passed **3035**, skipped
**12**, failed **0** (3047 tests / 295 suites). Skips are eleven unsupported Skia
checks and one Unix-specific library-name case. Build/test logs are under
`artifacts/motion-acceptance`. Invoke `test-aegisub` from the repository root:
it stages fixtures and selects the build-tree test runtime itself.

One earlier direct invocation of the full `gtest-run` executable from the
repository root used the wrong runtime: relative `data/options` fixtures were
absent, producing 37 reported failures before process exit 3. This is not a
passing full-suite result. Its logs and newly created runtime files are retained
under `wrong-runtime-data`; preexisting root runtime data was not removed. The
correct configured `test-aegisub` target supplies fixture setup and working
directory. No production change was made to hide this invocation error.

At that stage, this slice closed independent **Similarity Exact static-channel serialization**
coverage at 0/2/6 decimals only. It does not close corner/raster precision,
nonuniform script/storage scaling, Compact VFR/interior holds, Affine/Homography
or the atomic rejection/recovery matrix above. Those were remaining acceptance gaps,
not declarations of missing model functionality. Measure's previously deferred
performance failure remains unchanged, with root cause unknown.

## Earlier follow-up verification and source binding

The final test-only Motion patch and three key executable identities are in
`artifacts/motion-acceptance/final-identities.json`; the base is
`dd5435c33375c7afe8d56feb802df0c46c23fab6`. The reproducible patch is
`final-tested.patch`. The final post-analysis-fix C++ run is
`final-full-cpp-target-2.log` (3035 passed / 12 skipped / 0 failed), with the
narrow selection independently rerun in `precision-focused-final.log` (8/8).
All three changed Motion/playback/precision CPP files completed clang-tidy with
exit 0 and no modernize-/performance- findings in those files. Existing header
and readability diagnostics remain; this is not a zero-warning claim.
Independent read-only reviews found no blocking issue in the reload lifecycle,
revised playback clock/rail assertions, or Similarity serialized precision test.
No new Motion counterfactual was executed; its absent-behavior detection remains
a static assessment. Toolbar's separate subscription counterfactual is recorded
in its own report. No files were staged or committed by this follow-up.

## Independent serialized precision matrix (2026-11-11)

This later test-only stage adds twenty expanded cases in
`tests/tests/motion_track_apply_source.cpp`. The final focused selection is
28/28: the five original ApplySource tests, three earlier Similarity Exact
cases, and twenty new cases. It executes actual Apply, ASS file save, and read;
no production evaluator, bounds calculator, ForwardQuad, solver or formatter
is used by the new numeric oracle.

| Requirement | Evidence |
|---|---|
| Fail-closed independent ASS geometry/timing consumer | `motion_track_independent_ass_consumer.calibrates_known_geometry_and_event_relative_clock_fail_closed` checks hand-computed identity, shear/aspect/nonuniform scale, explicit-origin rotation, X/Y perspective, event-relative move, acceleration and ordered/overlapping transforms. Unknown/duplicate tags, absent drawing alignment and unsupported nested/body semantics fail explicitly. |
| Similarity Compact nonlinear VFR and interior full-pose hold | `position_decimals/motion_track_similarity_serialized_precision.compact_vfr_failed_hold_save_reload_preserves_every_sample_pose/Decimals0`, `/Decimals2`, `/Decimals6`: two targets, eleven original timestamps each, failed frames 4-6, real move/t and nonzero event-relative windows. Position budget is 1 storage-pixel; pose budgets remain 0.05 degree / percentage point. |
| Affine/Homography Exact independent serialized corner precision | `models_and_position_decimals/motion_track_geometry_serialized_precision.exact_apply_save_reload_preserves_every_sample_corner/AffineDecimals0`, `/AffineDecimals2`, `/AffineDecimals6`, `/HomographyDecimals0`, `/HomographyDecimals2`, `/HomographyDecimals6`: two drawings, eight timestamps, all four corners, fixed 0.05 storage-pixel budget. |
| Affine/Homography Compact VFR, failed hold and serialized corner precision | The same six parameter suffixes of `models_and_position_decimals/motion_track_geometry_serialized_precision.compact_apply_save_reload_preserves_every_sample_corner`: VFR timestamps 0/43/99/157/233/311/397/499 ms, failed frames 3-4, real move/t, nonzero relative windows, and fixed 0.075 storage-pixel budget. |
| Two-target atomic rejection and original-source recovery | `models_and_modes/motion_track_geometry_atomic_serialized_precision.rejects_both_targets_then_recovers_from_original_source/AffineExact`, `/AffineCompact`, `/HomographyExact`, `/HomographyCompact`: first target alone can Apply at decimals 0; combined rejection preserves actual entries, selection and zero commits. Only decimals changes to 3 before one successful Apply from the same captured source, followed by save/read geometry checks. The single-target control is acceptance evidence, not a separately measured serialized-precision claim. |

Both geometry models use script 960x360, storage/LayoutRes 1920x1080,
nonuniform initial x/y scales, rotation and shear. Homography also has nonzero
projective terms. Expected corners come from known original drawing coordinates
and the raw input matrix. Actual corners come from the independently decoded
saved ASS. The narrow consumer supports only the tested alignment/drawing/tag
semantics; it is not a general ASS renderer. Calibration includes camera and
layout-aspect cases. These are script-coordinate/storage-corner checks, not
font-outline, libass raster or physical-display precision claims.

Every original timestamp has exactly one active target event. The tests also
check contiguous coverage and boundary-minus-one/boundary/boundary-plus-one
ownership/decodability; failed intervals retain the complete preceding good
pose without animation. Each A/H parameter case checks 64 storage corners;
recovery cases check 24. The final XML records the measured maximum errors:
Exact Affine 0.046292, Exact Homography 0.049057, Compact Affine 0.014569 and
Compact Homography 0.018684 storage pixels (reported rounded values).

Final RelWithDebInfo validation uses the existing build-tree runtime:

- `cmake --build build-postmerge-four-tasks --config RelWithDebInfo --target test-aegisub --parallel 4`: exit 0, **3055 passed / 12 skipped / 0 failed**, 3067 tests / 298 suites. Eleven skips concern unsupported Skia and one is Unix-specific.
- Final focused executable run: exit 0, 28/28; finite 120-second process deadline. `focused-final.xml` was parsed and all 28 discovered cases were run/completed, with no failures or errors.
- clang-tidy: exit 0, no modernize-/performance- diagnostics in the changed CPP. Sixteen newly reported designated-initializer findings were fixed and the final source was rebuilt/retested. Readability and header diagnostics remain; this is not zero-warning evidence.
- Independent read-only review found no blocking issue in the consumer calibration, timing/hold oracle or transaction checks. No production defect was revealed by these cases, and no precision implementation changed.

Evidence is in `artifacts/motion-precision-matrix`: `full-cpp-final.log`,
`focused-final.log`, `focused-final.xml`, `focused-summary.json`,
`tidy-final.log`, `final-tested.patch` and `final-identities.json`.
Earlier green runs and the pre-initializer tidy findings are retained; they
are not substituted for final-source results. The new patch/binary binding
supersedes only this test file's earlier precision evidence, not the separately
recorded native playback/reload or Toolbar runs.

Test-value assessment: static predictions indicate that wrong event-relative
clocks, interpolation across holds, pixel-budget violations or partial rejected
transactions reach concrete assertions. No new faulty-production counterfactual
was executed, so paired fault-detection evidence remains unverified.

This closes the representative Compact VFR/hold, A/H serialized geometry and
atomic rejection/recovery combinations above, not all ASS geometry semantics.
Similarity text output retains its channel contract, not an invented uniform
corner-pixel budget. Other platforms/backends and raster/font precision remain
untested here. Physical audio belongs to host playback acceptance, not the Motion
feature backlog. Measure wx Best Fit Draw/Combined remains
explicitly deferred, with root cause unknown. No files were staged or committed.


## Apply transaction and render follow-up (2026-11-12)

### Contract and root cause

This follow-up addresses the selected Apply exception boundary and representative
nontranslation raster precision, not physical audio, DPI or the deferred Measure
performance issue. Shared production changes were committed in exp first as
`37abf821333e8ac67ebc2e3aae6ba87080eb950c` and narrowly integrated into Gac.

The shared Apply introduced by `2913f462262b535b173e78ca9b483ae6c8ab1ee0`
replaced live rows before later allocation, snapshot capture and callbacks had
finished. History from `1dab96f4e62a6c0754133bb33be043caa029686f`
advanced revisions, removed amended entries and cleared redo before preparing
its replacement. The Gac adapter introduced by `dd5435c33375c7afe8d56feb802df0c46c23fab6`
also prepared host rows, folds and history after shared mutation.

The owner boundary is now prepare/install/publish. A candidate owns allocations,
folding, history, selection and the next captured source before live installation.
Installation uses the prepared state; removed rows remain alive through synchronous
publication. Observer failure after installation is explicitly **already committed**:
`MotionTrackApplyPublicationError` retains its original cause without allocating a
message. It must not be presented as rollback or automatically retried. The Gac
adapter installs its row projection, bookmarks, history and autosave generation
before observers; reentrant source clearing is deferred until publication unwinds.

The preserved red baseline includes the two shared Apply callback cases and two
history bookmark-capture cases, each failing before the fix. A real old Gac host
allocation sweep failed at site 71 with a changed live-row identity after
`bad_alloc` (`artifacts/motion-apply-transaction-red3/transaction-result.tsv`).
Earlier red1/red2 Undo comparisons incorrectly required the monotonic extradata
allocator to rewind; these are harness mistakes, not additional product failures.
The corrected interrupted-transaction assertion still requires exact allocator
preservation before installation.

### Gac transaction fault acceptance

The dedicated real `SubtitleDocument` runtime smoke was rebuilt with all normal
dependencies together with `gacui-motion-track-smoke` and shipping `AegisubGac`.
It is host-model transaction evidence, not a replacement for a real wx FrameMain
borrower test. The fixture has two split targets, untouched interior/exterior rows,
a collapsed fold, caret/bookmarks, empty/populated history and an embedded font.

| Requirement | Evidence |
|---|---|
| Every declared allocation failure is exercised with empty history | `MotionApplyAllocationFailurePreservesEmptyHistory`: two fresh counts 451/451; all sites 1–451 triggered, 447 preinstall failures and 4 postcommit publication failures |
| Preserve existing edit history and bookmarks | `MotionApplyAllocationFailurePreservesPopulatedHistory`: two fresh counts 451/451; all sites 1–451 triggered, 447 preinstall failures and 4 postcommit publication failures |
| Already committed observer failure is distinguishable | `MotionApplyObserverFailureLeavesCommittedTransactionInstalled`: passed; original exception retained and exactly one observer invocation |
| Reentrant clear retires capture only after publication unwinds | `MotionApplyReentrantClearRetiresCaptureAfterThrowingPublication`: passed; committed state and Undo/Redo retained |

Preinstall failures compare exact document bytes, live row identities, extradata
and allocator, folds, history/revisions and selection/caret before allowing one
uninjected retry followed by Undo/Redo. Postcommit failures instead require the
committed state and Undo/Redo, without retrying Apply. The sweep has a fixed
60-second internal deadline, a 70-second external deadline and a 10000-site cap.
The single corrected final2 execution exited 0 without timeout: four cases and
902 real fault sites, with no missing or duplicate site. Evidence is
`artifacts/motion-safety-visual/transaction-final2/` including
`transaction-result.tsv`, `validated-summary.json` and `process-result.txt`.

The preceding `transaction-final/` failed at site 434: its successful baseline
fixture remained alive throughout the sweep, interning output text/extradata in
process-wide `boost::flyweight` entries that fault fixtures could reuse. The hook
correctly rejected an unreachable declared site rather than passing. The fix
ends each measuring fixture's lifetime before the next fixture and requires two
independent counts to agree; it does not lower the count or exclude sites. Both
fresh measurements and all sites are now 451. The exact composition of the old
18-allocation difference was not dynamically traced and is not claimed proven.
All earlier failed attempts remain available.

Changed transaction smoke and Gac production CPP were analyzed in separate
`build-tidy` using its own generated UI header: exit 0, no new
modernize-/performance- findings. Other readability/header warnings remain;
this is not a zero-warning claim.

### Representative independent render acceptance

The final test-only tidy changes preserve all original inputs, independent
oracles and gates. RelWithDebInfo `gtest-run` was rebuilt before
`render-final2.xml` and `full-cpp-final2.xml` were produced.

| Requirement | Evidence |
|---|---|
| A/H drawing and normal/inverse clip survive Apply and ASS save/read/save | `NonTranslation/motion_track_libass_render.saved_motion_matches_raw_matrix_polygon_reference/{Affine,Homography}{Exact,Compact}{NormalClip,InverseClip}`: all 8 cases passed, 4 frames each |
| Ordinary text matches an independent analytic ASS pose | `NonTranslation/motion_track_text_libass_render.saved_ordinary_text_matches_analytic_ass_reference/{Affine,Homography}{Exact,Compact}`: all 4 cases passed, 3 frames each |
| Metrics and artifacts agree | `aggregate-render-metrics.py`: 12 cases, 44 frames; maximum bidirectional boundary distance 1 render pixel, drawing eroded2 coverage 1.0, outside-dilated2 pixels 0, maximum normalized text alpha L1 0.0 |
| Shared regression checks remain green | `shared-related-final.xml`: 25 passed, no skips/failures |
| Complete C++ regression | `full-cpp-final2.xml`: 3083 selected, 3071 passed, 12 skipped, no failures; skips are 11 unavailable Skia cases and one Unix-specific library-name case |

Frozen gates are boundary distance <=2 render pixels; drawing eroded2 coverage
>=0.995 and zero outside-dilated2 pixels; text normalized alpha L1 <=0.02 and
nonempty glyph output. The drawing reference projects raw matrix polygons without
the production output conversion. The text reference uses prescribed analytic ASS
pose, not the produced tags. Actual, reference and diff PGM, ASS and per-frame TSV
are retained under
`build-postmerge-four-tasks/tests-runtime/artifacts/motion-render-precision/`.
Final XML, logs, aggregation and earlier failed oracle attempts are under
`artifacts/motion-safety-visual/`. The initial oracle's double translation and
half-frame boundary sampling were corrected as test defects; neither is evidence
of a production geometry defect. No rendering implementation changed.

This closes only the representative affine/homography cases above. It does not
prove animated transforms, curves, multirun/karaoke/multiline/vertical text,
font fallback, nonuniform storage scaling, GPU/DPI variants or other platforms.
Windows text rendering here uses Arial with the GDI provider.

### Final rebuilt native combination

After the final Gac designated-initializer-only changes, all dependencies for the
two smoke targets and shipping `AegisubGac` were rebuilt normally. The native
motion smoke SHA256 is
`9E95D012CB134DC7C4481C5930E595D888E86307BB0E73F521AC66CDC24DCC86`.
Both supervisors ran once, each with a fixed 210-second deadline, exit 0 and no
timeout. No source, threshold or retry-to-pass change was made during these runs.

| Requirement | Evidence |
|---|---|
| Actual native affine tracking, Apply, new-document saved reload and drawn identity | `MotionTrackNativeAffinePrecisionApplyReloadDrawn`: 34 frames / 170 probes, maximum error 0.01096151655 storage pixels; maximum independent center error 0.00323299106 |
| Actual native homography tracking through the same lifecycle | `MotionTrackNativeHomographyPrecisionApplyReloadDrawn`: 34 frames / 170 probes, maximum error 0.01703684562 storage pixels; maximum independent center error 0.00386033289 |
| Existing ROI/job/cancel/reapply/stale-source/dialog combinations | All 6 cases in `native-regression-final2` passed: `MotionTrackNativeRoiUsesDrawnFrameAndPreservesCaptureLossEdits`, `MotionTrackNativeAnalyzeRunsFourModelsWithoutSubtitleMutation`, `MotionTrackNativeCancelContinueKeepsJobAndCommittedPrefix`, `MotionTrackNativeCompactExactReapplyPreservesOriginalsAndHistory`, `MotionTrackNativeStaleSourceTimingAndRowsRejectApply`, `MotionTrackNativeDialogOptionsAndReattachFollowCurrentHost` |
| Real cross-process settings reload | `MotionTrackFreshProcessReloadsPersistedOptionsIntoActualDialog`: same profile, distinct process IDs, both normal exits and runtime/window/video cleanup confirmed |

For each precision model, drawn frame IDs are exactly 2, 10, 20 and 35 and match
the requested frame; drawn/upload revisions agree and source/timing/document
identities are checked. Eight native BMPs, applied ASS and all TSVs remain in
`artifacts/motion-safety-visual/native-precision-final2/`. Lifecycle and regression
evidence remain in `artifacts/motion-safety-visual/native-regression-final2/`.
These native cases use an isolated desktop, owned native I/O and OpenGL, not the
compatibility pipeline. They do not establish all backend/platform behavior.

### Tested source identity

Final2 evidence is bound to root HEAD
`dd5435c33375c7afe8d56feb802df0c46c23fab6` plus
`artifacts/motion-safety-visual/tested-source-final2.patch` (SHA256
`ad9b9960400c168230090985416164e61fcf755527850634f1ab766bb8a4c1da`).
This is the relevant tracked source/test/CMake dirty diff plus the new transaction
smoke; it deliberately includes earlier dirty source consumed by the builds and
is not represented as a task-only commit. `final2-identities.json` records the
four key binaries and three result identities. Subsequent wx-only work must
obtain its own evidence; these results do not prove later edits automatically.

Latest Gac transaction acceptance is in `transaction-root-final`: the empty and
populated history sweeps each exercised all 451 measured allocation sites
(447 pre-install failures preserving state and 4 post-commit failures remaining
committed), 902 total. The exact cases are
`MotionApplyAllocationFailurePreservesEmptyHistory`,
`MotionApplyAllocationFailurePreservesPopulatedHistory`,
`MotionApplyObserverFailureLeavesCommittedTransactionInstalled`, and
`MotionApplyReentrantClearRetiresCaptureAfterThrowingPublication`. Post-commit
failure is not rolled back or automatically retried. Latest full C++ acceptance
is `root-final-cpp.xml`: 3071 passed, 12 skipped, zero failures. This final run
followed the style-cache integration; its fixed 240-second outer deadline was
not reached (38.35 seconds, exit 0).

The latest real native precision run, `native-precision-root-final`, passed
`MotionTrackNativeAffinePrecisionApplyReloadDrawn` and
`MotionTrackNativeHomographyPrecisionApplyReloadDrawn`. The full C++ run also
regenerated all 12 independent libass raster cases / 44 frames;
`render-root-final-closed-metrics-summary.json` reports maximum boundary distance 1 px,
minimum eroded drawing coverage 1.0, zero out-of-dilation pixels and text alpha
L1 difference 0. These remain representative input contracts, not universal ASS
font/animation/curve correctness.

### Host separation and native interrupted-interaction acceptance (2026-11-12)

wx editor/grid/STC/audio-widget retirement evidence is recorded separately in
[wx Motion Apply acceptance](wx-motion-acceptance.md). Those components are not
prerequisites or remaining implementation gaps for the Gac frontend.

The Gac-only native cases passed individually in
`artifacts/host-motion-validation/gac/drag-03` and `rect-clip-03`:

- `VisualToolsNativeMotionApplyPublicationFailureRetiresDragAndRecovers`
- `VisualToolsNativeMotionApplyPublicationFailureRetiresRectClipAndRecovers`

Each case establishes an actual held AutomationService pointer interaction and
native capture. The old drawn snapshot cannot hit the moved endpoint; a newly
accepted, actually drawn preview must hit it with the same line/type/index while
document text/history remain unchanged. The case then replaces three selected
source rows with a 50-frame Exact
Motion plan. An early content observer throws after installation but before the
visual commit notification. The committed rows/history remain installed; ordinary
native release cannot change their text or revision and terminates interaction
and capture. Undo restores the original document and reaches actual drawn state;
a new same-tool gesture commits exactly one history transaction and one Undo
restores its source. No Gac production fix was needed for these cases.

This is release-driven safe termination, not immediate retirement at the throw:
the raw recovery TSV explicitly retains interaction/capture just after failure.
It does not directly count controller drafts or require the faulted Motion result
to be drawn before Undo. New-edit and after-save TSV rows are separate: SaveAs
increments the generic document revision, but not the committed revision.

Initial `drag-01` and `rect-clip-01` both stopped before any pointer/fault input:
the new harness incorrectly waited for another accepted video frame on a tool-only
overlay change. Actual upload/draw completed while the accepted-frame count
correctly remained unchanged. The new-case wait was corrected to require the newer
actual drawn overlay; both failures are retained, and the old suite was unchanged.
Attempt 02 passed; attempt 03 strengthened the held-preview oracle and also passed.
Each case used three of its initial four allowed attempts, not an unbounded retry.

Uncovered Gac boundaries remain non-Windows platforms and the complex
ASS/font/backend combinations listed above. The two cases do not claim physical
audio-device output or wx control coverage. Deferred wx Measure performance has
unknown root cause and is not a Gac Motion completion condition.

Final root evidence binding is `artifacts/motion-safety-visual/final-root-binding.json`,
with the tracked dirty source patch and relevant untracked test sources retained
beside it. No root commit or unrelated dirty cleanup was performed for that historical
binding. Shared exp was clean at the recorded commit; root's existing mixed work
remains intentionally uncommitted. New separated-host evidence is bound in
`artifacts/host-motion-validation/final-binding.json`.
Final independent review found no additional important blocker in
the adapter or style recovery changes. Changed-line format / clang-tidy checks
passed, with no new modernize-/performance- findings; existing warnings remain.
### Commit integration validation (2026-11-12)

The previously dirty changes were subsequently separated into commits. Shared
precision and raster tests were committed on exp as `546d83627` and merged into
Gac as `93f6ed21e`; Gac transaction installation is `baf556f03`, playback-clock
acceptance is `bd2c95819`, and toolbar-size consumption is `34407e833`.
The historical dirty-source bindings above remain historical; committing the
sources does not rebind their GUI runs to the upgraded SDK or these commits.

Fresh integration evidence is retained under `artifacts/dirty-commit-20261112/`:
the Gac host and five directly related smoke targets built successfully in
RelWithDebInfo, and the rebuilt transaction smoke passed 902 allocation-failure
sites and four cases. The first build invocation used the nonexistent `Aegisub`
target in the Gac build tree and failed; its logs are retained separately from
the successful `AegisubGac` invocation. On exp, the full C++ suite passed 3,083
of 3,085 tests with two skipped; the focused precision/render suite passed all
328 tests. These test additions were not freshly exercised against a defective
counterfactual during commit integration.

All 13 affected C++ translation units completed scoped clang-tidy checks with
`clang-analyzer-*` excluded and no changed-line modernize/performance warnings.
The default analyzer run did not complete within its bounded execution; full
analyzer coverage is not claimed. Native GUI scenarios were not rerun during
this integration, and physical audio-device, other-platform and backend coverage
remain limited as described above.
