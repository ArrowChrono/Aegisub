# GacUI 1.5.2.1 upgrade

## Source and scope

The Windows host moves from official Release `1.5.2.0`
(`5216547295da106812809b3820039663bf0658ee`) to
[`1.5.2.1`](https://github.com/vczh-libraries/Release/releases/tag/1.5.2.1),
published on 2026-11-27 at 03:49:46 UTC, neither draft nor prerelease. The new
gitlink is `95c674217fcf9767a96d522558ab86a61eae7ccf`, not a moving branch.
The application baseline was `94041902f`, with a clean worktree.

The 2026-11-29 request explicitly authorizes this bounded SDK retest. Earlier
upgrade budgets and results remain historical; genuine different-DPI migration
remains deferred. No SDK sources are edited in place. The
[current baseline](gacui-release-upgrade.md) owns the normalized fingerprints,
preparation policy and complete retained-adaptation list.

## Issue 119 item 7: pending tooltip callbacks

Upstream commit
[`7e3519ed`](https://github.com/vczh-libraries/Release/commit/7e3519ed8b3aada249e072dd73b36af3ee1172ac)
adds `GuiControlHost` destructor cancellation for both `tooltipOpenDelay` and
`tooltipCloseDelay`. `DelayCloseTooltip` checks both the originating control's
and tooltip's disposal flags. The open callback clears its handle before
display and rechecks host/owner lifetime and current ownership afterward.
`GuiTooltip` now detaches borrowed content in its destructor.

The same unchanged public reproductions, pinned to
[`8dc3f451`](https://github.com/MIRIMIRIM/gacui_issues/tree/8dc3f451414ee51a21bdcafb7ebb179c17dea36b),
were built against separate stock SDK inputs and the application's adapted
runtime. No local cancellation patch is present in the stock executable.

| Reproduction | Stock 1.5.2.0, one round | Stock 1.5.2.1, three rounds | Final adapted 1.5.2.1, one round |
| --- | --- | --- | --- |
| `tooltip-cancel` | `Pending (0)`, exit 2 | `Canceled (3)`, all exits 0 | `Canceled (3)`, exit 0 |
| `tooltip-lifetime` | `Pending (0)`, exit 2 | `Canceled (3)`, all exits 0 | `Canceled (3)`, exit 0 |

This is **executed: detected** old behavior and **executed: passed** fixed
behavior for both pending-handle contracts. It is not merely a non-crash result.
All runs use Windows x64 MSVC `RelWithDebInfo`, the same test sources and
20-second per-process deadlines, with a separate five-second timeout cleanup
budget. No cancellation run timed out or required cleanup.

Three supplemental CDB probes execute a retained lifetime close after child
destruction, a queued mouse-leave close after owner destruction, and a tooltip
timer after origin-owner destruction. Stock and the initial adapted 1.5.2.1
candidate reached their respective callback-return markers without a second-chance fault or timeout.
This establishes **not reproduced in these scenarios**, not universal UAF
absence. The initial stock CDB harness did not capture target stdout; one
diagnostic replay corrected capture. Both attempts remain in the evidence.
These supplemental CDB runs precede the final handle-ownership retention;
they are not claimed as debugger reruns of that final build.
CDB exit 0 is recorded separately; the harness did not obtain a distinct target
exit code from these debugger runs, so that field remains null.

### Local adaptation disposition

The copied callback/destructor bodies for mouse-leave close guarding,
open/lifetime callback guarding, base-host cancellation and tooltip-destructor
content detachment are no longer substituted: 1.5.2.1 owns those protections.
The mouse-leave adapter now only stores the handle returned by upstream
`DelayCloseTooltip`, preserving the existing local cancellation contract.

Final self-review caught that deleting the old mouse-leave block wholesale
also removed this handle ownership. An isolated supplemental probe, derived
from the pinned reproduction's `TooltipCloseAfterOwnerDrop`, asserts a tracked
pending handle after mouse leave and a canceled handle after host destruction.
It failed against the initial adapted candidate with both observations false
(exit 2). The unchanged probe then passed against the final runtime with both
observations true (exit 0); its source hash is identical across the paired runs.
This is a targeted counterfactual for local behavior preservation, not a new
claim that the guarded stock callback dereferences a destroyed owner.
The original three passing adapted tooltip rounds remain intermediate evidence,
not three runs of the final runtime.

The following separate boundaries are retained:

- `GuiWindow` cancels its delays **before native teardown**. Upstream cancellation
  is later in the base-host destructor; `GuiWindow::~GuiWindow` remains unchanged.
- Native-popup retirement removes registration and clears placement/owner state.
  The stock `tooltip-reuse` probe still faults in `GuiApplication::CloseOwnedPopups`
  while destroying an owner after its tooltip's native window has gone. The CDB
  stack and minidump are retained. The adapted probe returns exit 0 with
  `old_cache_retired=1` and `replacement_native_live=1`.
- Cached tooltips are also recreated when the **same live owner** has lost the
  tooltip's native window. The condition is rebased onto upstream
  `ResetSharedTooltip`; its new disposal/reentrancy checks remain intact. The
  public reuse probe exercises replacement-owner storage reuse, not every
  possible same-live-owner interaction.
- Stock mouse-leave close still does not retain its delay handle. Its safe
  post-destruction behavior relies on disposal guards, not cancellation of that
  particular handle. The one-line local assignment retains cancellation without
  duplicating those guards.

## Other issue 119 boundaries

The first two result columns report one stock round and one adapted round of
each unchanged reproduction at upgrade time. Intermediate runs remain recorded.
These are contract results, not a general GUI suite. The default public runner accepts exit 2 as a
collected unmet contract; its own successful exit is not a passing product test.

| Contract / mode | Stock 1.5.2.1 | Adapted 1.5.2.1 at upgrade | Disposition |
| --- | --- | --- | --- |
| Nested due delay, `nested-delay` | Exit 2; order `132` | Exit 0; order `123` | Keep claim-at-dispatch adaptation. |
| Combo deselection, `combo-clear` | Exit 2; index remains 0 | Exit 0; index -1 | Keep combo-owned selection reset. |
| Unmatched Return, `combo-enter` | Exit 2; draft length 15 becomes 0 | Exit 0; length remains 15 | Keep unmatched-draft preservation. |
| Fractional extent, `extent` | Exit 2; round trip below minimum | Exit 0; minimum preserved | Keep outward extent rounding; observed native DPI 120 only. |
| Long path, `long-path` | Exit 2; `ArgumentException` | Exit 0 | Keep result-sized native buffers. |
| Alt conflict, `alt-shortcut` | Exit 2; mnemonic wins | Exit 0; shortcut wins | Keep application priority policy. |
| Canonical absolute picker path, `picker-absolute` | Exit 0 | Exit 0 | Already supported since 1.5.1.2; not a new fix. Stronger Windows path normalization remains local. |
| Borrowed placement, `tooltip-detach` | Exit 0 | Exit 0 | Already supplied upstream since 1.5.1.2. |
| Long-to-short tooltip, `tooltip-refit` | Exit 2 at 612 × 21 | Upgrade build exited 2 at 613 × 22 | After the local layout fix, exit 0. The client shrinks from 613 × 22 to its 22 × 22 minimum. |
| Retired native tooltip, `tooltip-reuse` | CDB access violation | Exit 0; new live native popup | Keep native-retirement/cache adaptations. |

The UIA `WM_QUIT` queue-drain defect is **not fixed**: both unchecked casts in
`WindowsUIAutomationDispatcher::Stop` remain unchanged. This upgrade does not
rerun that crash or patch it locally. The Direct2D nonadjacent-same-color
background merge still lacks a horizontal adjacency check. File-picker event
subscriptions still require the local owning component to detach all three
handlers; no new picker post-destruction experiment is claimed here.

### Tooltip refit follow-up

At 120 DPI the unchanged public probe replaces the text of a visible label with
`i`. Before the fix, the control reported a 22 × 22 logical minimum. CDB showed
that the timer requested the inner container's 20 × 20, while
`GuiGraphicsHost::Moving` still enforced the previous window minimum of 767 × 28
device pixels. `GuiControlHost::ForceCalculateSizeImmediately` had measured the
control subtree and reapplied the old client size. Its parent window composition,
which supplies the resize constraint, still held the long label's minimum.

The build-local adaptation starts synchronous host layout at the window
composition. The tooltip timer uses that root's measured minimum, including the
template insets, and compares the converted extent with the native client.
On the same probe the short request and the enforced minimum both measured
28 × 28 device pixels. The original stock and adapted failure receipts remain in
`build-dir/artifacts/gacui-1.5.2.1-20261129/{stock-other,adapted-other,adapted-final}/`.
The paired public runs and CDB traces are in `build-dir/artifacts/tooltip-refit-xs9t/`.

The runtime smoke replaces two label controls in the same visible tooltip twice
at each DPI. The long and short logical minima are 369 × 55 and 37 × 29.
The test reads the HWND client rectangle and checks that each axis uses the
smallest whole device extent that contains its logical minimum.

| DPI sent to the test HWND | Long client, device pixels | Short client, device pixels |
| --- | --- | --- |
| 120 (125%) | 462 × 69 | 47 × 37 |
| 144 (150%) | 554 × 83 | 56 × 44 |
| 168 (175%) | 646 × 97 | 65 × 51 |

Both passes produced the same sizes at each scale. The host display ran at
120 DPI. The smoke exercised the other scales through `WM_DPICHANGED` on its own
popup. Moving between physical monitors remains unverified. The workspace smoke
also passed its existing wrapped edit-box and toolbar tooltip checks. The two
smoke reports, the measured rectangles and the tested patch are identified in
`build-dir/artifacts/tooltip-refit-xs9t/verification.json`.

## Related upstream improvements

The 21-commit release comparison was reviewed read-only; relevant conclusions
were checked against the tagged sources. No performance benchmark was run.

| Change | Confirmed source / relevance | Acceptance boundary |
| --- | --- | --- |
| Theme refresh reaches previously missed controls | `GuiControl::RefreshThemes` includes detached tooltip content; `GuiMenuButton` tracks inherited versus explicitly assigned submenu templates. Ribbon groups/toolstrips refresh detached children. Commits `7e3519ed`, `a145b0b6`, `54af8467`, `dcfeddff`. | Relevant to stale popup/tooltip templates when switching skins. The app currently has no `RefreshThemes` call; no application theme-switch fix is claimed. |
| UIA theme-rebuild lifetime and cost | Commit `3d518383`: before/after rebuild events, attachment generations, invalidation of queued actions, lazy observation and notification work. | Useful ownership/performance improvement for accessible theme refresh; no measured speedup, and **not** the `WM_QUIT` fix. |
| Cached-bounds notification | New `GuiGraphicsHost::CompositionCachedBoundsChanged`, raised by composition bounds changes. | Potential geometry-observation hook; not evidence that native layout, ancestor clipping or readiness is complete. No observer is added here. |
| Chained Workflow observation | Commit `54af8467` avoids recording a duplicate direct dependency for an already-visited observe receiver. | Compiler/binding fix; rebuild matching GacGen and all resources. The separate lazy RPC diagnostic-map adaptation is still needed. |
| Vertical tabs | `<VTab/>`, theme support and compiler registration. | Optional future UI capability; no layout migration included. |
| Document and renderer fixes | Remote paragraph caret hits snap to valid renderer boundaries; RTF emits signed UTF-16 escapes; hyperlink removal preserves unselected portions. | Remote caret changes are not a fix for the native D2D character-marker limitation. No physical clipboard, rich-text export or remote-renderer acceptance is claimed. |

The release also changes Windows GDI paths; the app continues to use Direct2D.
No new API replaces the application's source/revision, presentation, layout or
async-worker ownership contracts. The shelved character-marker feature stays
shelved.

## Verification and evidence

Evidence root: `build-dir/artifacts/gacui-1.5.2.1-20261129/`.
Stock SDK binaries are built under `build-dir/gacui-1.5.2.0-stock` and
`build-dir/gacui-1.5.2.1-stock`; the old source comes from a separate `git archive`.
The adapted executable links the freshly built
`build-gacui-1.5.2.1/RelWithDebInfo/aegisub_gacui_runtime.lib`, not a second stock
SDK. Public reproductions create private non-input desktops; no global mouse,
keyboard or clipboard injection is used.

| Check | Result |
| --- | --- |
| Source preparation guards | All four reviewed sources accepted; four mutated copies rejected with exit 1 before output. Exact-once substitutions remain enforced. |
| Adapted runtime and linked reproductions | Built successfully; tooltip and other results above. |
| `AegisubGac`, matching GacGen and XML resources | Built successfully, exit 0; 49 matching resource stamps generated in the fresh host build. |
| Full `test-aegisub` | Rebuilt `gtest-run` and ran the full suite in the existing wx-enabled `build-dir`: 3263 reported, 3241 passed, 22 skipped, 0 failures/errors; target exit 0. |
| Application runtime/editor smoke | Initial and final candidates both passed `gacui_runtime_smoke` and `gacui_ass_semantics_smoke`, without timeout. Final raw fixture reports contain 18 runtime and 5 ASS checks, with native exit cleanup confirmed. |
| RPC compiler diagnostics | Passed: invalid RPC declaration rejected at XML `(15, 1)`, and no success stamp published. |

The new host uses Windows x64 / VS18 MSVC / `RelWithDebInfo`, FFMS2 and Skia
audio, with the wx host and production HTTP automation disabled. Installed
dependencies are reused with `VCPKG_MANIFEST_INSTALL=OFF`; existing caches are
not reconfigured for the upgrade. GacGen uses the matching changed reflection
metadata. Generated upstream C++ is not reformatted. `AegisubGac` itself is
built, while native consumer checks below use the runtime/editor smoke
executables; this is not an end-to-end workspace/save/restart acceptance run.

The 22 unit skips are not passes: 3 need unavailable AviSynth, 17 need
xy-VSFilter, 1 is Unix-specific, and 1 verifies the unavailable-Skia path in a
configuration where Skia is enabled. The final one-line runtime-only assignment
does not affect this wx-enabled unit target or the resource compiler; their
passed runs remain applicable. The complete unit XML and the two raw
fixture reports are retained; CTest's shortened stdout is not the case inventory.

Recorded verification commands, run from the repository root:

```powershell
cmake --build build-gacui-1.5.2.1 --config RelWithDebInfo --target AegisubGac gacui-runtime-smoke gacui-editor-smoke --parallel 3 -- /p:CL_MPCount=3
ctest --test-dir build-gacui-1.5.2.1 -C RelWithDebInfo -R '^(gacui_runtime_smoke|gacui_ass_semantics_smoke)$' --output-on-failure
cmake -DGACGEN=build-gacui-1.5.2.1/gacui-tools/RelWithDebInfo/aegisub_gacgen.exe -DARTIFACT_DIR=build-dir/artifacts/gacui-1.5.2.1-20261129/rpc-diagnostics -P tests/smoke/gacui_codegen_diagnostics_smoke.cmake
cmake --build build-dir --config RelWithDebInfo --target gtest-run test-aegisub --parallel 3 -- /p:CL_MPCount=3
```

Diagnostic reruns require a fresh artifact directory. Tests use the toolchain
resolved from the existing CMake cache; these commands do not install dependencies.

### Test-value evidence

`verification.json` in the evidence root binds the base revision, new SDK commit, saved patch and
key binaries. Existing public tests suffice for the changed pending-tooltip
contract; no duplicate application test or weakened assertion is added.

- **Executed: detected**: both old-version pending-tooltip statuses fail the
  same assertions that pass on stock and adapted 1.5.2.1.
- **Executed: detected**: the same supplemental mouse-leave ownership probe
  fails without handle retention and passes with the final one-line assignment.
- **Executed: detected**: altered source copies fail all four fingerprint guards.
- **Executed: preserved**: the retained adaptations pass their listed existing
  regressions other than `tooltip-refit` at upgrade time. The [follow-up](#tooltip-refit-follow-up) records the paired results for that case.
- **Static only**: theme-refresh/UIA performance, file-picker event lifetime,
  remote caret, rich-text and shelved marker capabilities.

Packaging, clean-machine deployment, other platforms, different-DPI migration,
physical audio/input, IME, system clipboard and equivalent-workflow performance
remain outside this verification. Shared C++ unit tests do not load GacUI and
cannot substitute for the native SDK or consumer checks.

Skills read and applied: `test-value-evidence` and `cdb-native-debugging`.
