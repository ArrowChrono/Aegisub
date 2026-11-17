# GacUI 1.5.2.0 upgrade

## Scope and source identity

The experimental Windows host moves from Release `1.5.1.2`
(`b5a92dce2df6052bea0875776b4d90d3f318245f`) to the official
[1.5.2.0 release](https://github.com/vczh-libraries/Release/releases/tag/1.5.2.0),
published on 2026-11-16 at 22:38:28 UTC. GitHub reported it as the latest
published release, neither draft nor prerelease, when checked on 2026-11-17
at 08:45:58 UTC. This is a release pin, not a move to `master`.

The annotated, unsigned tag object is `247e84988822e8635d4edbd53ab45886d06fe741`,
resolving to commit `5216547295da106812809b3820039663bf0658ee`. The submodule
checkout is clean. The upgrade started at application commit
`44045628bf3bdddc856c7537bb9f6cc4f634e4f6`, recorded in the baseline receipt.
Concurrent work is excluded from the upgrade patch, but the consumer build
includes the worktree's existing application sources.

Vendor files are not patched in place. The [current baseline](gacui-release-upgrade.md)
owns per-source fingerprints, BOM/line-ending policy and the complete
adaptation list. [Preparation](../cmake/GacuiAsyncDelay.cmake) still rejects
unknown source identities and substitutions that do not match exactly once.
Both reflection metadata binaries change in this release; GacGen and every XML
resource must be rebuilt from the matching SDK rather than copied from 1.5.1.2.

## Old-adaptation mapping

All 18 exact-once substitutions apply to the tagged sources. The retained
fragments below still contain the original preconditions; a matching fragment
is source evidence, not a fresh runtime reproduction.

| Existing adaptation | 1.5.2.0 source assessment and decision |
| --- | --- |
| Nested due delays | `SharedAsyncService::ExecuteAsyncTasks` still removes due delays before ordinary callbacks; retain claim-at-dispatch. |
| Tooltip lifetime and shared content | Delay ownership, disposal guards, destructor detach and native-retirement cache recreation remain necessary. The two detach transitions supplied upstream in 1.5.1.2 remain upstream; do not reintroduce duplicate patches. |
| Native-popup retirement | Retain the transition that clears popup registration and owner/placement state when the native window disappears. |
| Tooltip fitting | Stock `GuiTooltip::GlobalTimer` still reapplies the current size. Keep the local content-minimum request, without claiming that it resolves long-to-short shrink. |
| Combo selection and unmatched Return | Stock setter/Return fragments still leave the independent combo index stale or erase unmatched text; retain both scoped adaptations. |
| Picker paths and events | Retain Windows path composition and component-owned event retirement; extend retirement to the new file-operation event as described below. |
| Alt shortcuts | Stock dispatch order is unchanged; retain the application's priority/disposal policy, not a physical AltGr claim. |
| Fractional extents | Stock logical-to-native extent conversion still truncates; retain outward nonnegative extents without changing points, margins or reverse conversion. |
| Long native paths | `VlppOS.Windows.cpp` is unchanged; retain result-sized native buffers. |
| Windows min/max macros | Keep the private `/UNOMINMAX` compilation of the prepared Windows source. Application-wide macro policy is unchanged. |
| Buffered Unicode readiness | `pendingHighSurrogate` remains protected, with no public pending-input accessor identified. Keep the existing readiness adapter; compilation is not native IME acceptance. |

### File-picker subscription compatibility

The new file-dialog operations add `IFileDialogViewModel::FileOperationsChanged`.
The generated picker initialization changes its view-model slot from
`__vwsn_precompile_24` to `__vwsn_precompile_30`, and the relevant generated
callbacks from 42/43 to 50/51/52. These generated names belong only to the
fingerprint-guarded preparation, not to application code.

The local `FilePickerViewModelEvents` component now owns the three event
handlers: `SelectedFolderChanged`, `FileOperationsChanged`, and
`IsLoadingFilesChanged`. Its `Detach` retires all three before releasing the
view model. Keeping only the old two-event lifetime boundary would leave the
new callback outside the owning component's retirement. No runtime
post-destruction callback experiment is authorized in this upgrade.

## New APIs and simplification decision

A bounded, read-only SDK audit delivered its answer automatically. It performed
no build, test or GUI run. The parent did not repeat that assigned API reading.

The new raw interpretor/factory registration and renderer base provide named
drawing implementations and backend selection. Raw elements, `CreateRawElement()`
and `<Raw/>` already existed in 1.5.1.2; they are not new upgrade benefits. The
application still starts only the Windows Direct2D renderer.

The audit reviewed the seven direct D2D consumers: waveform, keyframe slider,
color picker, log viewer, search results, video color zoom and composited GL
surface. Moving them to interpretors would add factories/registration while
retaining their owner snapshots, render-target events and GPU interoperation
lifetimes. Serializing snapshots into the interpretor's string data is not a
simplification of the existing invalidation paths. No such refactor is included.

The release also changes document editable/focus attributes and when the
framework installs its document event handlers. This is not proof of native
Windows IME, clipboard or application focus acceptance. Existing readiness
contracts are preserved rather than replaced speculatively.

## Known-problem disposition

- **UIA terminal quit is not fixed upstream.** Both queue drains in
  `WindowsUIAutomationDispatcher::Stop` still interpret `message.lParam`
  without first checking the retrieved message type. The historical decision
  not to consume quit or patch this SDK boundary silently is unchanged.
- **Tooltip shrink remains unresolved.** The relevant stock fragment is
  unchanged. The retained local refit does not turn the historical failed
  long-to-short experiment into a pass.
- **Nonadjacent same-color backgrounds are not fixed upstream.** The D2D
  `BackgroundRenderer::SubmitBackground` still merges by brush and vertical
  position without checking horizontal adjacency. The existing follow-up
  remains separate from this upgrade.

See [SDK known issues](gacui-sdk-known-issues.md) and the
[historical measured matrix](gacui-1.5.1.2-upgrade.md#issue-119-shipped-behavior-and-local-adaptations).
No old GUI/capture failure is discarded or reclassified by a successful compile.

## Verification and evidence

Evidence root: `build-gacui/artifacts/gacui-1.5.2.0-upgrade-20261117/`.
The new host build is `build-gacui-1.5.2.0`, Windows x64 / VS18 MSVC /
`RelWithDebInfo`, using the already installed dependencies with
`VCPKG_MANIFEST_INSTALL=OFF`. It keeps `WITH_FFMS2=ON`,
`WITH_GACUI_SKIA_AUDIO=ON`, `AEGISUB_BUILD_WX_HOST=OFF`, and
`AEGISUB_GACUI_AUTOMATION_TRIAL=OFF`. Old caches/build products are not reused
as new SDK verification.

| Check | Actual result |
| --- | --- |
| Prepared runtime and three source guards | Passed; all 18 substitutions matched exactly once. |
| `aegisub_gacui_runtime` | Built successfully from the prepared 1.5.2.0 sources. |
| `AegisubGac` and matching XML resources | Matching GacGen rebuilt, all 45 resources freshly generated, and the actual entry compiled/linked successfully, exit 0. The first attempt's timeout remains recorded below. |
| Full `test-aegisub` | Separate wx-enabled `build-gacui-1.5.2.0-unit`: 3251 reported, 3199 passed, 52 skipped, zero failures; target exit 0. |
| New GUI/runtime acceptance | Not run: combined GUI budget remains 42/42, with no reset or transferred drag allowance. |

The unit suite requires the wx host and does not load GacUI. Its result checks
shared C++ behavior, not SDK lifecycle or GUI behavior. Skips include unavailable
libass, LsmasNative, AviSynth, libplacebo and xy-VSFilter runtime cases, plus
platform/feature exclusions; they are not passes. Its count must not be replaced
with the historical 3229/22 result from another configuration.

The first configuration attempt enabled units in a wx-free host and was
correctly rejected by `CMakeLists.test.txt`. `configure.log` preserves that
failure; `configure-host.log` and the separate unit configuration record the
correction. `entry-build.log` and `preferences-entry-failure/` preserve the
resource timeout. The only isolated Preferences diagnostic replay completed in
120.044 seconds under the same 300-second resource deadline. It finished before
the predeclared 150-second CDB sampling threshold, so no debugger was actually
invoked and no dump was captured. The final `AegisubGac` build then exited 0;
`entry-build-final.log` records that result.

At the upgrade checkpoint, the timeout had not been reproduced without another
build running, and its root cause and release attribution were unknown. The
first entry attempt, single isolated diagnostic and final incremental entry
attempt are the complete upgrade sequence; no timeout, assertion or source guard
was relaxed. The subsequent [bounded Preferences investigation](gacgen-preferences-timeout.md)
records a fresh idle timeout, native stacks and a compiler-only fix separately;
it does not turn the original failure into a pass.

### Test-value evidence

The tested upgrade starts from the application baseline above.
`verification.json` records the base, exact SDK pin and SHA-256 of the saved
`upgrade.patch`, including this new report. `baseline.json` and
`protected-tracked.patch` separately identify the preserved worktree changes
that were present in the consumer build; it was not a pristine checkout.
`preparation-checks-final/result.json` owns the three changed-source identities
and actual rejection exits. The first preparation verifier incorrectly selected
repeated adaptation rows as hash-table rows; its initial output remains in
`preparation-checks/`. Scoping the verifier to the source-identity table corrected
that harness error without changing product code or expected hashes.

| Contract | Counterfactual / evidence | Status and gap |
| --- | --- | --- |
| Only reviewed SDK sources reach the adapted runtime | All three correct sources accepted; append a marker to each owned source copy and the corresponding helper rejects it with exit 1 before output. Fresh prepared copies equal the actual compiled copies. | **Executed: detected** unreviewed source inputs; 3 accepted / 3 rejected as expected. This does not test runtime callback behavior. |
| Picker callbacks retire with their owning component | New operation handler is owned and detached alongside the two existing handlers in the prepared source. | Static ownership review only; paired post-destruction proof for the new event is **unverified** because GUI execution is not authorized. |
| Preserved shared C++ contracts | Full unit suite on the current worktree. | Preservation pass for executed cases; skipped providers and GacUI behavior remain outside that result. |

Packaging, clean-machine deployment, genuine different-DPI migration, other
platforms, physical audio/input, IME, clipboard and exceptional UIA teardown
remain unverified. The user deferred different-DPI migration; it is not passed.
Compilation compatibility is verified for this configuration, not SDK runtime
acceptance or universal concurrent cold-build reliability. The retained timeout
and the subsequent compiler investigation have separate evidence records.
