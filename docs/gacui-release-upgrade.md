# GacUI release baseline

## Current dependency and source identity

The experimental Windows host pins **GacUI Release 1.5.2.1**, not upstream
`master`. The `vendor/gacui` gitlink and submodule checkout identify
`95c674217fcf9767a96d522558ab86a61eae7ccf`. The official non-prerelease
release was published on 2026-11-27 and checked on 2026-11-29. The
[dated upgrade assessment](gacui-1.5.2.1-upgrade.md) owns the source comparison,
compatibility checks and remaining limitations; this page describes the current
build baseline.

- [Official release](https://github.com/vczh-libraries/Release/releases/tag/1.5.2.1)
- [Pinned source](https://github.com/vczh-libraries/Release/tree/95c674217fcf9767a96d522558ab86a61eae7ccf)
- [Runtime target and source selection](../cmake/Gacui.cmake)
- [Runtime fingerprint guards and exact-once substitutions](../cmake/GacuiAsyncDelay.cmake)
- [Compiler diagnostic-map preparation](../cmake/GacuiCompiler.cmake)

Each preparation helper checks its own Import source before writing a build-local
copy. These SHA-256 values normalize CRLF to LF but retain the source UTF-8 BOM,
matching CMake `file(READ)` and `string(SHA256)`. A decoded-text hash that strips
the BOM, or a raw CRLF file hash, is not the same identity.

| Import source | LF-normalized SHA-256, BOM retained | Preparation helper | Build-directory output |
| --- | --- | --- | --- |
| `GacUI.cpp` | `41bb7f62e0bcb573a7f58b4529af7a00a10a24373fec65f6255011e1ea8a3b28` | `aegisub_prepare_gacui_async_delay` | `gacui-patched/GacUI.cpp` |
| `GacUI.Windows.cpp` | `7960cae2da1b303f95d4409ce54db0d0fe881264ee3b02fce868ec29c74ce8da` | `aegisub_prepare_gacui_windows` | `gacui-patched/GacUI.Windows.cpp` |
| `VlppOS.Windows.cpp` | `22c3826fa4a09bee10827ac5195f0a347f60a53f106f8b9c80c7ece95383a56d` | `aegisub_prepare_gacui_windows_paths` | `gacui-patched/VlppOS.Windows.cpp` |
| `GacUICompiler.cpp` | `73640378ba563af6acac57878caf8c4d8f3a133c75dca0798251b2248f33f110` | `aegisub_prepare_gacui_compiler` | `gacui-patched/GacUICompiler.cpp` |

Compare each source only with its corresponding guard. The helper rejects a
changed fingerprint or a substitution that does not match exactly once; do not
update a hash alone to bypass review. Vendor files and the gitlink remain
unchanged by these preparations.

## Runtime adaptations

The current helpers retain the following scoped adaptations. Their presence
does not mean every related upstream issue is fixed.

| Owning source | Retained adaptation and boundary |
| --- | --- |
| `GacUI.cpp` | Claim due delays immediately before dispatch, so nested modal loops can execute pending delays rather than strand them on an outer callback stack. |
| `GacUI.cpp` | Cancel tooltip delays before `GuiWindow` starts native teardown, earlier than the upstream base-host destructor. Recreate a cached tooltip after native retirement, including a still-live owner; retain the upstream reset and reentrancy checks. Host-destructor cancellation, borrowed-control guards and tooltip-destructor content detach now come from 1.5.2.1, not local substitutions. |
| `GacUI.cpp` | Retire popup registration and placement/owner state when its native window disappears. This adapts the 1.5.1.2 native-popup retirement regression at its owning transition, rather than skipping stale entries during later teardown. |
| `GacUI.cpp` | Request tooltip size from its content minimum. The retained refit adaptation does **not** close the measured long-to-short shrink failure. |
| `GacUI.cpp` | Clear the combo-owned selection as well as the contained list, and preserve an unmatched text draft when Return has no highlighted item. |
| `GacUI.cpp` | Compose selected picker paths with Windows filesystem semantics and detach all three picker view-model subscriptions with the owning component: `SelectedFolderChanged`, new `FileOperationsChanged`, and `IsLoadingFilesChanged`. Upstream canonical absolute-path support does not replace the stronger rooted/normalized-path handling. |
| `GacUI.cpp` | Give registered Alt shortcuts application priority before mnemonic handling, with disposal checks around dispatch. This is not a claim of physical AltGr/OEM-key acceptance. |
| `GacUI.Windows.cpp` | Round nonnegative logical extents outward to the minimal device-pixel size. Point, Margin and reverse NativeSize-to-Size conversions are unchanged; this is not all-DPI migration acceptance. |
| `GacUI.Windows.cpp` | Skip redundant native style updates on hidden menus when the style bits and applied custom frame mode match. A real style or frame-mode change still recalculates the native frame. |
| `GacUI.Windows.cpp` | Retry hardware D3D11 creation once with a temporary current WGL context after `E_OUTOFMEMORY`. This addresses the initialization order observed on AMD vGPU. The interop adapter checks still apply. |
| `VlppOS.Windows.cpp` | Size current-directory, full-path, short-name and long-name buffers from native API results instead of a fixed MAX_PATH buffer. This does not promise universal Windows filesystem or asynchronous-error recovery. |

The two content-detach transitions supplied in 1.5.1.2 remain upstream.
Release 1.5.2.1 supplies the mouse-leave and open/lifetime callback guards,
base-host cancellation and tooltip-destructor content detach. Their copied
bodies are removed; the mouse-leave adaptation retains only assignment of the
returned delay handle so the host can cancel it. The separate early-window
cancellation, popup-retirement and cache-recreation adaptations remain.
The [Issue 119 matrix](gacui-1.5.1.2-upgrade.md#issue-119-shipped-behavior-and-local-adaptations)
distinguishes stock behavior, retained adaptations and measured outcomes.

The released Windows UIA implementation uses Windows SDK `min`/`max` macros.
Only the build-local `GacUI.Windows.cpp` compilation privately undefines the
project-wide `NOMINMAX` setting; application sources retain their definitions.
The recorded UI Automation `WM_QUIT` shutdown defect remains unrepaired, and
tooltip shrink remains unresolved. Neither ordinary normal-exit acceptance nor
the extent/popup adaptations close those independent boundaries.

## Native startup boundary

`src/ui/gacui/native_entry.cpp` retains `Custom_DefaultSkinPlugin`, its
`GacGen_DarkSkinResourceLoader` dependency, DarkSkin registration and Direct2D
startup. It does not inherit the upstream launcher's automatic Debug HTTP
listener or `/AsPort` parser. Normal application builds do not start an HTTP
service or change URL permissions. The upstream Windows UIA provider remains
part of renderer initialization.

Development observation is explicit: a separate build with
`AEGISUB_GACUI_AUTOMATION_TRIAL=ON` enables the real `AegisubGac` entry's
`--automation-port` path, which also requires `--profile-dir`. That path installs
the test services before their first use; it is not restricted to a standalone
probe executable. The normal build rejects the option. See
[entry configuration and persistence](gacui-entry-persistence.md) and
[automation boundaries](gacui-private-desktop-automation.md). Using a localhost
HTTP prefix is not proof of loopback-only transport or external inaccessibility.

## Resource compatibility

GacGen and the runtime consume the same pinned release and matching reflection
metadata. Authored XML must be regenerated by that compiler; generated output
from an older release is not a compatibility baseline. The project keeps its
existing resource-generation pipeline; upgrading the SDK is not an implicit
migration to another resource tool.

The build-local compiler defers the RPC source-position map until validation
reports errors. RPC validation, diagnostic origin translation and output
validation remain enabled; the resource runner retains its 300-second timeout.
This is a compiler-only preparation, not a runtime or authored-XML change. See
the [Preferences timeout investigation](gacgen-preferences-timeout.md) for the
measured hotspot, preserved failures and bounded verification.

## Verification and release boundary

The [1.5.2.1 verification record](gacui-1.5.2.1-upgrade.md#verification-and-evidence)
separates build-local preparation, runtime/entry/resource compilation, shared
C++ unit tests and native SDK regressions. The new host configuration retains
FFMS2 and Skia audio; existing build directories and configurations are preserved.
The 2026-11-29 request authorizes a new bounded SDK regression run, including
stock-versus-adapted tooltip lifecycle checks. It does not reopen deferred
different-DPI migration or imply general GUI acceptance.

The [1.5.1.2 upgrade experiments](gacui-1.5.1.2-upgrade.md#validation-and-retained-limits)
and [later consumer evidence](gacui-1.5.1.2-upgrade.md#subsequent-consumer-evidence)
remain historical, revision-bound records. Their successful media/editor/save/restart
composition and runtime/PDB identities do not establish 1.5.2.1 runtime acceptance.

The remaining release obligations are distinct from those accepted workflows:

- The [GacUI Windows x64 portable package](gacui-windows-portable.md) defines the
  release payload and app-local VC++ runtime. Public distribution still requires
  review of corresponding source and license terms.
- Physical audio/A-V synchronization, IME/system clipboard, supported GPU/device
  environments, accessibility, localization and equivalent-workflow performance
  still require their own acceptance. Genuine different-DPI migration was
  explicitly deferred by the user on 2026-11-17; it is unverified, not passed.
- UIA terminal-quit and tooltip shrink retain their known limitations. Do not
  switch the default host or retire wx on the strength of the selected workflows.

See [release obligations](gacui-migration-ledger.md#acceptance-and-release-obligations)
and [SDK known issues](gacui-sdk-known-issues.md) for their separate ownership.

## Historical baselines

Release **1.5.2.0**, published on **2026-11-16 at 22:38:28 UTC**, was pinned to
`5216547295da106812809b3820039663bf0658ee`. Its
[upgrade record](gacui-1.5.2.0-upgrade.md) remains separate from this release.

Release **1.5.1.2**, published on **2026-11-09 at 02:00 UTC**, was pinned to
`b5a92dce2df6052bea0875776b4d90d3f318245f` by application commit
`d8b60439c289eb3dd72019fc53466f57243af1e7`. Its
[upgrade and subsequent consumer records](gacui-1.5.1.2-upgrade.md) remain
separate from the current SDK build.

Release **1.5.0.0**, published on **2026-10-06 at 01:03:48 UTC**, was an earlier
baseline, pinned to `1351fc7fba67c467a058023a58abff1d1f4f6a83` by application
commit `5aac6279fa297d108be87f6989c35fdca2f99913`. It was preceded by 1.4.1.2
at `3f8b914a8f23d316314522871fa52cb532144e05`. Both architecture-specific
reflection metadata files changed in that 1.4.1.2-to-1.5.0.0 transition. These
are historical migration facts, not the current pin or current fingerprint guards.
The original [1.5.0.0 release](https://github.com/vczh-libraries/Release/releases/tag/1.5.0.0)
and its retained experiments are not rewritten as later-release results.

## Buffered native Unicode input

Upstream commit `70286e9f73c8c100604b82006aea5eccd43730df` introduced buffered
UTF-16 high surrogates in `GuiDocumentCommonInterface::OnCharInput`. Its stock
text control now keeps the previous complete text until the low surrogate arrives,
so checking only `GetText()` no longer detects incomplete native input.

The editor's readiness adapter reads the pinned SDK's protected
`pendingHighSurrogate` field through a standard base pointer-to-member formed in
a legal derived scope. It operates on the real common-interface base reference
of both stock XML controls and the fallback control: no downcast, offset,
replacement visual tree, or duplicate surrogate buffer is involved. There is no
public pending-input accessor in this release. A future field/API change must
fail compilation and trigger review rather than silently treating input as ready.

Character and focus-loss readiness refreshes attach after the framework handlers.
The SDK appends handlers and executes them in attachment order, so these refreshes
observe the framework's updated pending state. Save and navigation use the same
readiness inspection; a completed pair remains one document/history transaction,
and focus loss cancels the native pending scalar without changing persisted text.
These readiness-only refreshes do not resynchronize style or dialogue metadata.
Rewriting those controls while native character/focus events are being dispatched
would discard unrelated drafts and enqueue redundant combo popup closes; ordinary
document and metadata refreshes retain their existing behavior.
