# GacUI host probe

> Historical receipt for the first host/runtime increments, not a current feature
> inventory. Scope, follow-ups and validation describe those increments; the
> recorded validation has not been rerun for the dependency pin below.

## Scope and migration boundary

`AegisubGac` is an experimental second native C++20 host, not a replacement
editor yet. The wxWidgets executable remains the default build and the behavior
reference. Existing source files stay in place; new host code lives under
`src/ui/gacui`.

The first increment established a resizable window, the default GacUI skin and
a real call into `aegisub_core`. The current increment also initializes the shared
`AppRuntime`, using an isolated temporary profile. It does not create a `wxApp`,
read or write the user's editor settings, open a document, or add another
document/undo implementation. The file-selection button only displays a path;
it does not yet load that subtitle file.
GacUI types and compile definitions belong to the host and its private runtime,
not the shared core or Presentation interfaces.

## Pinned dependency

The current runtime uses the official `vczh-libraries/Release` **1.5.2.1** release:

- Commit: `95c674217fcf9767a96d522558ab86a61eae7ccf`
- Upstream: <https://github.com/vczh-libraries/Release/tree/95c674217fcf9767a96d522558ab86a61eae7ccf>

`vendor/gacui` is a Git submodule pinned to that commit. `cmake/Gacui.cmake`
wraps the official Lite source set as `aegisub_gacui_runtime`. A separate
`aegisub_gacgen` target compiles matching XML resources. Upstream tests are not
built, and generated vendor sources are not edited in place; fingerprint-guarded
[build-local adaptations](gacui-release-upgrade.md) remain explicit. Third-party
warnings and clang-tidy are kept separate from application code.
Initialize the subproject explicitly before enabling the host:

```powershell
git submodule update --init vendor/gacui
```

CMake does not download or update dependencies during configuration. The
recorded submodule commit, rather than a moving branch, determines the runtime.

The pinned release's `LICENSE.md` links to a moving License repository rather
than embedding a historical license. The [license text reviewed for this probe](https://github.com/vczh-libraries/License/blob/f84706b0e5eba19365f75139ed7c98091354a0f4/README.md)
states **Apache 2.0 with extra restrictions**, not plain Apache 2.0. In particular,
source redistribution must include those restrictions, and modifying GacUI or
implementing a native controller has an additional grant-back condition. Sample
images are not covered by the same permission. The original probe used
unmodified source and the code-only skin, without sample images or
installation/package rules.
The current host's build-local adaptations and
[portable packaging](gacui-windows-portable.md) require their own source and
license review before distribution.

## Build configurations

Run every command from the repository root, with CMake and the existing Windows
dependency/toolchain setup available. The Windows presets assume `VCPKG_ROOT`
points to the vcpkg installation. Existing optional media headers are still
required as documented by the main build; the new host does not replace the
core's dependency setup.

### Default wx host and full C++ unit tests

```powershell
cmake --preset release-x64
cmake --build build-dir --config RelWithDebInfo --target Aegisub test-aegisub font-collector-state-test --parallel
ctest --test-dir build-dir -C RelWithDebInfo -R '^font_collector_state$' --output-on-failure --timeout 120
```

### GacUI without wxWidgets

Use a separate build tree, rather than changing an existing user's build
configuration:

```powershell
cmake --preset release-x64 -B build-gacui `
  -DAEGISUB_BUILD_WX_HOST=OFF `
  -DAEGISUB_BUILD_GACUI_HOST=ON `
  -DWITH_TEST=OFF -DWITH_SMOKE=ON `
  -DWITH_PLUGIN_BRIDGE=OFF `
  -DWITH_SKIA_AUDIO_DISPLAY=OFF -DWITH_SKIA_SUBTITLE_GRID=OFF `
  -DWITH_DRAWING_SKIA=OFF `
  -DCMAKE_DISABLE_FIND_PACKAGE_wxWidgets=TRUE `
  '-DCMAKE_CXX_CLANG_TIDY='
cmake --build build-gacui --config RelWithDebInfo --target AegisubGac gacui-runtime-smoke test-core-smoke test-core-link-audit --parallel
ctest --test-dir build-gacui -C RelWithDebInfo -R '^gacui_runtime_smoke$' --output-on-failure
```

A fresh GacUI configuration enables `WITH_GACUI_SKIA_AUDIO` and adds `skia`
to the vcpkg manifest features. For a Direct2D-only configuration with the
command above, also pass `-DWITH_GACUI_SKIA_AUDIO=OFF` and
`'-DVCPKG_MANIFEST_FEATURES='` to clear the preset's Skia dependency.
Existing CMake caches retain their explicit option values.

The wx dependency is a default vcpkg feature (`wx-host`) for compatibility.
Disabling the wx host disables default manifest features unless the caller
explicitly chooses otherwise. Do not explicitly select `wx-host` when validating
a wx-free installation. `CMAKE_DISABLE_FIND_PACKAGE_wxWidgets=TRUE` makes an
accidental wx package lookup fail rather than silently using a local installation.
Callers that already disable all default manifest features but still build the
wx host must explicitly select `wx-host`.

The core smoke tests actually render subtitles and require an app-local libass
runtime, not just its headers. Supply a compatible runtime using a quoted CMake
argument such as `'-Dass_RUNTIME_LIBRARY:FILEPATH=runtimes/ass.dll'`. The existing
staging rule copies it into the executable's `runtimes` directory. The empty
GacUI window does not itself load libass or other media providers.

The existing full GoogleTest executable still contains wx-dependent tests and
production objects. Therefore `WITH_TEST=ON` requires the wx host; configuring it
without wx produces an error instead of silently dropping tests. The core C++
facade, static/shared C API smoke tests and whole-archive link audit remain
available with `WITH_SMOKE=ON`. A normal static link alone is not a sufficient
core dependency audit.

The initial whole-archive check exposed a DirectWrite core method querying the
wx host's tracing state. Diagnostic face capture is now a caller-selected flag;
wxSTC passes its existing log-category setting. This removes the reverse
dependency without adding an audit stub, altering font resolution, or disabling
the existing trace output.

Both host switches may be enabled in one build. The GacUI target does not inherit
the wx target's include directories, compile definitions, or compiler options.
The GacUI platform entry currently supports Windows only; enabling it on another
platform must produce an explicit unsupported-platform error.

## Shared runtime and GacUI services

`aegisub_app_runtime` owns the existing AppRuntime, locale selection, process
logging/perf support and generated default configuration. Both hosts link this
one implementation. Command/hotkey, Automation factory/global scripts, export
filters and crash-writer implementations remain in the wx host and are supplied
through the existing host structures. Requesting a capability without its
required hooks fails initialization instead of silently installing a stub.
The existing wx GUI and headless entry points supply their original facilities.

The GacUI probe currently enables:

- Real configuration, MRU, logging and English locale fallback through AppRuntime.
- A default temporary `AutomationRuntimeProfile`, with separate user/local roots
  and portable-config lookup disabled. Successful exit removes this owned
  profile; a startup failure retains it for diagnosis.
- GacUI main-thread scheduling, explicit queue draining and callback exception
  reporting. Closing seals the queue before draining accepted jobs, so a queued
  job cannot keep posting successors during destruction.
- Native GacUI one-shot/repeating timers. Weak state and generation checks reject
  late callbacks even after a native delay can no longer be cancelled.
- Existing notification, confirmation and file-dialog interfaces. UTF-8 display
  strings are converted at the boundary; paths remain native wide strings on
  Windows. Dialog directory preferences stay in the temporary configuration.

The official GacUI Windows entry initializes COM as MTA. The directory adapter
therefore uses the compatible classic Windows folder picker, not a new STA
thread or a changed third-party entry point. File dialogs restore the working
directory on success, cancellation and exception.

The probe explicitly disables commands, Automation registration, global scripts,
export filters, PNG-handler registration and media font warm-up until they have
real consumers. A cancellable progress dialog/`BackgroundRunnerFactory`, language
selection and full dialog interaction coverage remain pending. The current
shutdown sequence applies to this session-free probe; it does not solve arbitrary
future media workers waiting synchronously for UI work during application exit.

## Follow-up increments

1. **Runtime completion:** add cancellable background progress when the first
   real operation needs it, finish language selection, and validate positive
   native-dialog interactions. Continue using the existing service interfaces.
2. **Read-only subtitle grid:** feed existing visible-row queries, projection,
   layout and selection plans to a virtual grid. Keep UTF-8 documents in the
   core and bound converted display data to the visible window.
3. **Editing and history:** extract the current snapshot/history and neutral
   editor-position bookmarks before adding writable controls. Preserve undo
   lifetime guarantees; do not create a third undo stack or duplicate session.
4. **Media:** investigate the native video surface early, in parallel with the
   preceding increments. Preserve direct rendering without a per-frame
   GPU-to-CPU-to-GPU copy. Windows, Wayland and Cocoa need distinct platform
   evidence; a working HWND adapter proves nothing about the other two.
5. **Remaining tools and Automation:** migrate ordinary layouts and dialogs,
   then introduce pinned XML-to-C++ generation after the host boundary is stable.
   Do not remove the wx fallback until complete workflows are equivalent.

IME/composition, ASS syntax editing, video embedding, non-Windows backends,
accessibility, packaging and performance parity are not established by an empty
window. They remain explicit acceptance items, not implied capabilities.

## Validation recorded for the first increment

Validated on Windows x64 with Visual Studio 2026, MSVC 19.51.36257,
Windows SDK 10.0.28000.0, CMake 4.3 and the `RelWithDebInfo` configuration.
Existing vcpkg dependencies were reused read-only with manifest installation
disabled; this was not a clean dependency installation. A separate vcpkg
no-default-features dry run resolved a dependency plan without wxWidgets.
The core rendering smoke used app-local libass 0.17.5.

| Check | Result |
| --- | --- |
| wx `Aegisub` build | Passed |
| `test-aegisub` full C++ suite | 2,617 tests: 2,581 passed, 36 skipped, none failed |
| Separate `font_collector_state` CTest | Passed |
| wx-free `AegisubGac` build | Passed with wx package lookup disabled |
| Core / facade / static C API / shared C API / provider-registry CTests | 5 of 5 passed, 120-second per-test timeout |
| `test-core-link-audit` whole-archive link and execution | Passed; no stub or excluded object added |
| Isolated-desktop GacUI process check | Actual 960 x 640 and 1120 x 760 sizes, responsive event loop, `WM_CLOSE`, exit 0; 60-second total test deadline |
| wx + GacUI configuration | Generated successfully; compile-command audit found no wx-specific usage requirements on core or GacUI, or GacUI requirements on core |
| GacUI executable imports | No wx DLL imports |

The 36 unit-test skips are existing feature/platform or unavailable optional
runtime cases (including xy-VSFilter, libplacebo, LsmasNative and AviSynth), not
new skips introduced to accommodate this host. No real media-editing workflow
is claimed by these results.

All three changed `.cpp` files were checked with clang-tidy 22.1.3 using a
separately generated Ninja `compile_commands.json`. Existing files required
textual PCH analysis (`/Y-`), and the wx editor also used already-generated
resource headers. The final runs had no compiler errors and no new
modernize/performance warnings in changed code. Existing warnings remain.
The GacUI title expression also produces an upstream inline string/refcount
analyzer warning; its reported branch is unreachable for the fixed nonempty
prefix. No upstream code or checker suppression was added to hide it.

Detailed local execution logs and window-state results are under
`build-dir/artifacts`; analysis logs and the dual-host usage-requirement audit
are under `build-tidy`. These generated records are not source fixtures and are
not committed.

## Validation recorded for the runtime increment

The same Windows x64 / MSVC / `RelWithDebInfo` environment was used:

- `Aegisub`, `AegisubGac` and `gacui-runtime-smoke` built successfully.
- `test-aegisub`: **2,618 tests, 2,582 passed, 36 existing skips, zero failures**.
- Separate `font_collector_state`, `fontcollector_cli_smoke` and
  `aegisub_gui_test_command_smoke` CTests passed.
- `run-aegisub-gui-test-command-smoke` passed both the wx command and Lua
  automation scenarios using isolated profiles.
- A separate, bounded headless Lua run reused the existing simple automation
  fixture and verified the saved subtitle mutation. The broader
  `dependency-control-compat` scenario could not run because this checkout does
  not provide the `l0.DependencyControl` module; it is not reported as passed.
- Core smoke, C++ facade, static/shared C API and whole-archive core audit passed.
- The runtime-enabled GacUI executable passed the isolated-desktop resize and
  normal-exit check, and removed its successful temporary profile.

`gacui_runtime_smoke` runs a real AppRuntime and GacUI event loop, with a 60-second
process-tree deadline and a 75-second CTest deadline. The supervisor requires
exit code zero and every named assertion in order, not merely a successful link.

| Requirement | Named process assertion |
| --- | --- |
| Missing requested command/Automation hooks fail and clean up | `RuntimeRejectsRequestedCapabilitiesWithoutHostHooks` |
| Late initialization failure rolls back; the same runtime can restart | `RuntimeFailureRollsBackAndReinitializes` |
| Configuration comes from the isolated profile | `RuntimeUsesIsolatedProfile` |
| Duplicate initialization preserves the active state; shutdown allows restart | `RuntimeRejectsDuplicateInitializationAndRestartsAfterShutdown` |
| Worker callbacks arrive in order on the GUI thread and exceptions are contained | `MainQueueDispatchesAndContainsExceptions` |
| One-shot/repeating timers run on the GUI thread with correct running state | `UiTimersRunOnMainThreadAndContainExceptions` |
| Stop, restart and destruction suppress already-expired old callbacks | `UiTimerStopRestartAndDestructionRejectExpiredCallbacks` |
| Deactivated UI rejects queued work | `DeactivatedUiRejectsQueuedCallbacks` |
| Inactive dialog adapters do not use a destroyed owner or change state | `InactiveDialogServicesDoNotUseDestroyedOwnerOrMutateState` |
| Shutdown persists isolated settings and resets installed services | `RuntimeShutdownPersistsAndResets` |
| Queue closure drains accepted work, rejects successors and survives late native wakes | `ShutdownOrderDrainsThenClosesQueue` |

These dialog assertions test invalidated lifetimes, not actual native button
clicks, affirmative selections, overwrite confirmation or directory acceptance.
No such positive UI coverage is claimed. All modified C++ files were analyzed
using the separate `build-tidy` compilation database; existing diagnostics remain,
with no new modernize/performance warnings in changed code.
