# GacUI 1.5.1.2 upgrade

## Scope and source identity

The dependency moves from Release `1.5.0.0`
(`1351fc7fba67c467a058023a58abff1d1f4f6a83`) to `1.5.1.2`
(`b5a92dce2df6052bea0875776b4d90d3f318245f`).
The latter was the latest published release when checked on 2026-11-09,
published at 02:00 UTC that day.

The isolated upgrade started at application commit
`c54f591c3cdaef6502088cbf9067486dd2a42e38`; it was integrated by
`d8b60439c289eb3dd72019fc53466f57243af1e7`. Concurrent uncommitted editor,
preferences, visual-tool and documentation changes in the original worktree
were outside that upgrade-specific validation. The [current release baseline](gacui-release-upgrade.md)
owns the per-source fingerprint guards and current adaptation list;
[subsequent consumer evidence](#subsequent-consumer-evidence) has its own scope.
No vendor files are edited: the submodule remains the upstream tag, and the
existing exact-match adaptations produce build-local runtime sources.

Sources:

- [1.5.1.2 release](https://github.com/vczh-libraries/Release/releases/tag/1.5.1.2)
- [1.5.1.1 release](https://github.com/vczh-libraries/Release/releases/tag/1.5.1.1)
- [1.5.1.0 release](https://github.com/vczh-libraries/Release/releases/tag/1.5.1.0)
- [Issue 119 and the maintainer reply](https://github.com/vczh-libraries/GacUI/issues/119#issuecomment-6540397928)
- [Pinned standalone reproductions](https://github.com/MIRIMIRIM/gacui_issues/tree/8dc3f451414ee51a21bdcafb7ebb179c17dea36b)

## Issue 119: shipped behavior and local adaptations

The table separates the unmodified SDK from this application's adapted runtime.
Probe exit `2` means its contract was not met; a non-timeout process exit alone
is not success.

| Item | Unmodified 1.5.1.2 | Application decision and measured result |
|---|---|---|
| 1: nested due delays | Still produces `132` instead of `123` | Preserve claim-at-dispatch adaptation; probe passes |
| 2: clear combo selection | `SetSelectedIndex(-1)` leaves `0` | Preserve setter adaptation; probe passes |
| 3: Return with no highlight | Draft length changes from 15 to 0 | Preserve Return guard; probe and editor workflow pass |
| 4: extent conversion | At 120 DPI, `634x419 -> 792x523 -> 633x418` | Preserve outward logical-extent conversion; probe passes |
| 5: long paths | 380-character construction throws | Preserve dynamically sized native buffers; probe passes |
| 6: Alt conflict | Mnemonic wins over registered shortcut | Preserve application priority policy; focused probe passes |
| 7: tooltip delays | Open/lifetime delays remain pending after owner destruction | Preserve cancellation and disposal guards; both probes pass |
| 8: tooltip placement borrow | Content detach revokes placement (`popupType=-1`) | Remove duplicate local detach substitutions; probe passes |
| 9: tooltip fit/reuse | Shrink still fails; native-retirement reuse now crashes | Repair the introduced retirement regression; reuse passes. Shrink remains an existing failure |
| 10: picker subscriptions | CDB observes an access violation after picker destruction | Preserve owned event-detachment adaptation; same completion under CDB exits 0 |
| 11: absolute picker input | Canonical absolute input now passes | Retain stronger Windows path composition for normalization/root cases; canonical probe passes |
| 12: UIA quit | CDB observes `Stop+0x85`, `WM_QUIT`, null request | Remains unresolved; preserve the existing decision to reevaluate upstream, not silently consume quit |

The 2026-10-31 reply forecast item 11 for 1.5.3.0, but the actual fix shipped
earlier, in 1.5.1.2. Its `FilePath::IsAbsolutePath` implementation compares input
with its normalized full path. Forward slashes, dot segments and trimmed root
separators can therefore change classification. The existing `std::filesystem`
composition is retained; this upgrade does not claim new execution coverage for
every root-relative, drive-relative, UNC or device-path combination.

### Why the suggested list operation does not solve items 2 and 3

In `Import/GacUI.cpp`, the combo owns a separate `selectedIndex`.
Its constructor subscribes to item mouse events and item-provider changes,
but not the contained list's `SelectionChanged`.
The list's `ClearSelection()` therefore changes only the list highlight.
Opening the combo again selects the combo's cached index.

A supplemental probe starts with both indices at zero, clears the list and
observes `combo=0, list=-1`, instead of both being `-1`.
This dynamically confirms the source analysis and the boundary of the
maintainer's suggestion. It is not a supported replacement for the setter fix.

Return is a different transition: `OnKeyDown` still passes the list's `-1`
to `DisplaySelectedContent`, which calls `SetText(L"")`.
Clearing the list establishes that destructive precondition rather than
protecting a draft.

Application consumers include Actor/Effect suggestions, font family input and
custom video zoom. `EditorActorEffectChoicesPreserveDraftSelectionAndRebind`
already exercises real popup opening, keyboard navigation, unmatched Return,
draft/history preservation and document rebinding. It passed on the upgraded
binary. No new unit test was needed for these already-covered behaviors.

## Upgrade regression: retiring an open native popup

Release commit
[`588871c10e2fd87e034b7cf08cdee061414731c5`](https://github.com/vczh-libraries/Release/commit/588871c10e2fd87e034b7cf08cdee061414731c5)
introduced `GuiApplication::CloseOwnedPopups` and calls from window teardown.
Directly destroying a popup's native window leaves the surviving C++ popup in
`openingPopups` with `hasPopupOwner=true`. A later owner destructor traverses
that list and calls `popup->GetNativeWindow()->GetParent()`.

The unchanged `tooltip-reuse` reproduction on stock 1.5.1.2 faults at
`GuiApplication::CloseOwnedPopups+0x77`, reading address zero, called by
`GuiWindow::~GuiWindow`. CDB captured the second-chance exception, stack and dump.

The build-local adaptation retires the popup registration and placement/owner
state when `NotifyNativeWindowChanged` observes the native window becoming
null. This keeps the list consistent at the owning transition; it does not
skip a null entry in the later traversal or discard a failure.
The same reproduction then reports:

```text
same_host_address=1 cached_tooltip_alive=1 cached_native_missing=1
display_accepted=1 old_cache_retired=1 replacement_native_live=1
```

Existing tooltip delay cancellation still precedes native teardown.
The two detach substitutions removed from the old adaptation are now covered
by the upstream `GuiControl` destructor and `GuiTooltip` content setter.
The SDK's new event dispatcher also retains the executing handler and skips
detached handlers. This helps the previously recorded notification hazard,
but does not remove the application's separate modal-readiness and deferred
delivery requirements.

## Validation and retained limits

Platform: Windows x64, MSVC 19.51, RelWithDebInfo, native DPI 120.
Renderer probes and application smoke use owned inactive desktops. Automated
runners enforce bounded process deadlines; CDB sessions are separately owned
interactive investigations. No physical input, global clipboard or
input-desktop switch is used.

| Executed target or scenario | Result |
|---|---|
| `aegisub_gacui_runtime`, `aegisub_gacgen`, `AegisubGac` | Built successfully |
| `test-aegisub` in a separate wx-enabled build | 2935 reported, 2886 passed, 49 skipped, 0 failed |
| `gacui-runtime-smoke` | All 17 named checks passed, including nested delays and native file-dialog ownership |
| `gacui-editor-smoke` | All 129 named checks passed, including combo draft/rebind and font/color dialog workflows |
| Stock SDK reproduction runner | 12 modes: 2 passed, 9 unmet contracts, 1 access violation; no timeouts |
| Adapted runtime reproduction runner | Same 12 modes: 11 passed, tooltip shrink unmet; no timeouts |
| Supplemental stock `combo-list-clear` | Exit 2, `combo=0, list=-1` |
| Stock/adapted picker-lifetime under CDB | Stock callback access violation; adapted completion reports `loading=0`, exits 0 |
| Stock UIA quit under CDB | Access violation; `message={0x12,0x25,0}`, null request |
| Old 1.5.0.0 adapted tooltip comparison | Reuse passes; shrink fails identically to 1.5.1.2 adapted |

The isolated upgrade host configuration had Skia audio and media decoder
backends disabled. Those runs alone do not validate full media playback, IME,
physical touch, other DPI values, other platforms or the concurrent dirty
worktree. This is not a claim that every later consumer disables those backends
or that later media/editor workflows are unvalidated; their separate evidence
is below. The 49 unit skips remain skips, including unavailable optional
runtime/fixture cases; they are not counted as passes.

The first parallel host build hit the existing 300-second Preferences resource
generation limit. A subsequent isolated generation completed within the same
limit, and the final host build succeeded. The initial timeout is retained.
Initial ad-hoc configure attempts also omitted preset Unicode flags and failed
in existing Windows code; using the preset's flags resolved that setup error.

Clang-tidy uses a separate CMake-generated compilation database for the
build-local `GacUI.cpp`. The full analyzer exceeded the 600-second analysis
budget and was stopped. A run with analyzer checks disabled completed; the
changed-line results contain only previously existing modernization/performance
warnings in retained adaptations or adjacent upstream code. The new popup
retirement block has no reported modernization/performance warning. Full
path-sensitive analyzer coverage remains incomplete.

The hotkey smoke passed its first three checks, then failed
`HotkeysPreserveNativeInputAndTimingClipboardContract`: it expects every body
paste chord to bypass application handling. `EditorWindow::OnKey` has explicitly
handled body paste since `7052bef9cba`, while that assertion dates to
`c17d9fbe037`. This is a source-identified pre-existing contract mismatch; an
old-SDK application hotkey run was not performed. The failure is retained and
neither the assertion nor application paste policy is changed here.

Tooltip shrink remains unresolved:
`long_client=613,22 short_client=613,22 short_minimum=22,22` on both old and new
adapted SDKs. CDB confirms the timer receives the smaller content minimum and
requests a smaller native size; this does not establish the complete remaining
layout/native root cause. Do not report all of item 9 as fixed.

## Subsequent consumer evidence

The later Windows x64 RelWithDebInfo real-entry composition is a separate
acceptance boundary, not a rerun or extension of the isolated upgrade probes.
On accepted drag product base `8903469c8`, the fixture committed as `ab9937f97`
records correct 38, exact-restored 41 and actual-checkout 42, each passing
16 ordered checks and seven normal process lifetimes. The checks compose native
Unicode move/Ctrl-copy/cancel and exact global history with color editing,
secondary-source/provider presentation, simulated playback, Save, same-profile
restart and the retained reload-race gates. See
[real-entry drag composition](gacui-editor-text-drag.md#real-entry-composition)
and [secondary-source composition](gacui-secondary-sources.md#project-association-and-normal-restart).

The actual consumer uses `build-gacui-preferences-validation` with
`AEGISUB_BUILD_GACUI_HOST=ON`, `AEGISUB_GACUI_AUTOMATION_TRIAL=ON`,
`WITH_SMOKE=ON`, `WITH_FFMS2=ON` and `WITH_GACUI_SKIA_AUDIO=ON`. Its current
cache is byte-identical to the protected acceptance preflight cache. These are
compiled capabilities, not proof of every backend's activation or audio quality:
the composed fixture uses the owned silent player and in-process clipboard,
not physical audio or system clipboard transport.

The actual trial binary has 38 selected source/header PDB bindings and three
runtime-library identities. Its recorded affected build and actual main/header
static checks passed with no new changed-range modernize/performance diagnostics.
Full C++ ran separately in `build-dir`: 3251 total, 3229 passed, 22 skipped,
zero failures/errors; the trial host directory itself keeps `WITH_TEST=OFF`.
These counts do not replace the earlier upgrade suite's 2935 total/49 skips.
No-drop 39 and hidden-marker 40 retain raw CTest 8 at their intended assertions;
exact restoration returns the unchanged fixture to green. Wrapper success for
a declared red is not a passing scenario. Native pixels, receipts and visual
review are distinguished from state-only checks in the topic records.

The frozen [composition evidence](../build-gacui/artifacts/gac-single-document-20261115-remaining/drag-composition-candidate/test-value-evidence.md),
`integrated-build-identity.json`, `integrated-offline-verification.json` and
`commit-receipt.json` under that evidence directory bind the consumer, complete
counts and committed fixture patch. They identify the retained original mixed
checkout; they do not certify every dirty hunk or any later unrecorded change.
The 2026-11-17 documentation reconciliation checked those existing records and
the unchanged cache, without running another build, test or GUI scenario.

Neither this selected composition nor the upgrade probes repair UIA terminal-quit
or tooltip shrink. Genuine different-DPI migration was subsequently deferred
by the user, remaining unverified. Physical input/audio, other platforms, broad
accessibility and the [packaging/release obligations](gacui-migration-ledger.md#acceptance-and-release-obligations)
remain distinct gates; the selected single-document scope is not whole-application
release sign-off.

## Opportunities from the new mechanisms

1. **Context menus:** XML-configurable `ContextMenu` and
   `DisplayContextMenuOnRightClick` can simplify ordinary list/dialog menus.
   The property borrows its popup; keep ownership in a root control-host
   component. Automatic opening occurs on unhandled right mouse-up. Current
   video mouse-down routing also cancels color picking, and spelling menus
   depend on caret/revision identity, so neither should be replaced mechanically.
2. **Momentum scrolling:** an optional component for lists and document views,
   useful for subtitle rows, search results and logs. It is not enabled merely
   by upgrading. Validate point-input cancellation, selection preservation,
   native geometry and lifetime before adoption; mouse-wheel tests are
   insufficient. Audio timing and video manipulation need separate gesture
   ownership decisions.
3. **Text touch input:** short press, long press and double-click fallback can
   improve tablet use. Existing document controls gain the upstream behavior,
   but this work did not validate hardware touch or IME.
4. **Raw elements and remote services:** `Raw` identity/data and renderer
   notifications, plus explicit remote date/locale/filesystem service selection,
   are useful for future cross-platform or remote hosting. They do not replace
   the current frame upload/presentation ownership contract or solve the
   shelved zero-width character-marker geometry.
5. **Resource tooling:** the new GacBuild tooling is worth a separate
   incremental-build review. The existing project resource generator built
   successfully, so no unrelated pipeline migration is bundled here.

## Reproduction and evidence

The evidence bundle records the base revision, exact dependency commit,
source patch, key binary hashes, test counts, source analysis, independent
review, failed attempts and debugger receipts. Receipt references are relative;
archived text logs replace local workspace/toolchain prefixes with labels.
The reproductions are pinned to the public source commit above;
the supplemental combo-list probe is recorded as a separate patch.

Build the stock reproductions from the repository root:

```powershell
git clone https://github.com/MIRIMIRIM/gacui_issues.git build-dir/issue119
git -C build-dir/issue119 checkout 8dc3f451414ee51a21bdcafb7ebb179c17dea36b
cmake -S build-dir/issue119 -B build-dir/issue119-stock `
  -G "Visual Studio 18 2026" -A x64 `
  "-DGACUI_IMPORT_DIR=$((Get-Location).Path)/vendor/gacui/Import"
cmake --build build-dir/issue119-stock --config RelWithDebInfo
```

For the adapted comparison, compile the same two reproduction translation
units with the SDK Import headers and link the freshly built
`aegisub_gacui_runtime.lib`; do not compile an additional unmodified SDK into
that executable. The bundle includes the small CMake definition used.
Use the pinned `run.ps1` with a 20-second per-process deadline for non-crashing
modes. Run `picker-lifetime` and `uia-quit` under CDB, and retain crash evidence
before ending owned targets. Stock 1.5.1.2 `tooltip-reuse` also needs this
debugger treatment following the regression found here.

Skills actually applied: `read-docs` and `firecrawl` source-evidence workflow,
`cdb-native-debugging`, and `test-value-evidence`. Firecrawl scrape was not
exposed by tool discovery; GitHub API and exact tagged local sources supplied
the evidence instead.
