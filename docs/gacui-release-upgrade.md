# GacUI release baseline

The experimental Windows host uses the official **GacUI 1.5.0.0** release,
published on **2026-10-06 at 01:03:48 UTC**. The `vendor/gacui` gitlink pins the
peeled release commit `1351fc7fba67c467a058023a58abff1d1f4f6a83`, not upstream
`master`. The preceding baseline was release 1.4.1.2 at
`3f8b914a8f23d316314522871fa52cb532144e05`.

- [Official release](https://github.com/vczh-libraries/Release/releases/tag/1.5.0.0)
- [Pinned source](https://github.com/vczh-libraries/Release/tree/1351fc7fba67c467a058023a58abff1d1f4f6a83)

## Runtime adaptations

`cmake/GacuiAsyncDelay.cmake` still requires the exact LF-normalized source
SHA256 `0361dd8ca7967b7755d24ceabcf3ae1bc8f0a042ce87626b3403a287a1adc666` and
exactly one match for each of its twelve adaptations. The complete enclosing
functions and supporting delay, disposal, tooltip ownership and combo-selection
contracts were compared with 1.4.1.2 and are unchanged in 1.5.0.0. The local
nested-delay, tooltip lifetime/refit and combo-clear fixes therefore remain.
Vendor sources remain unmodified; CMake compiles a build-local adapted copy.

The Windows native extent adaptation has an independent LF-normalized source
SHA256 `09b7eba744eb21aec177f1e53a15cfdc6423460850b90d392fa680ec13abf074`
for `Import/GacUI.Windows.cpp` and exactly one replacement of
`WindowsForm::Convert(Size)`. `aegisub_prepare_gacui_windows_extents` uses the
same fail-closed fingerprint/exact-once mechanism, emitting
`gacui-patched/GacUI.Windows.cpp` under the build directory for compilation.
It rounds nonnegative logical extents up to the minimal device-pixel size, so
fractional-DPI conversion cannot undercut a logical minimum. Point, Margin and
reverse NativeSize-to-Size conversions are unchanged. The vendor source and
gitlink remain at the release commit above; this is a project-local adaptation,
not an SDK upgrade or upstream repair. Root cause, introducing history and scoped
evidence are recorded in
[SDK known issues](gacui-sdk-known-issues.md#fractional-dpi-native-extent-conversion-undercuts-minimum-size).

The released Windows UIA implementation uses Windows SDK `min`/`max` macros.
The build-local `GacUI.Windows.cpp` compilation still privately undefines the project's
global `NOMINMAX` setting. This source-specific compatibility option does not
change definitions for application code or alter the immutable vendor source.
The separate recorded UI Automation `WM_QUIT` shutdown issue remains unrepaired;
the extent adaptation does not touch its queue drains or teardown ordering.

The new composition-mutation and window-bounds events support native Windows
UI Automation. Tooltip detachment still occurs while borrowed content is alive,
which also permits the new UIA observers to retire the detached subtree.

## Native startup boundary

`src/ui/gacui/native_entry.cpp` retains the existing
`Custom_DefaultSkinPlugin` name, its `GacGen_DarkSkinResourceLoader` dependency,
DarkSkin registration and Direct2D renderer startup. It deliberately does not
inherit the release launcher's automatic Debug HTTP automation listener or
`/AsPort` parser. Normal application builds do not start an HTTP service, change
URL permissions, or alter the shared wx/plain-process command-line contract.
The upstream native Windows UIA provider remains part of renderer initialization.

HTTP automation experiments belong in a separate opt-in test executable. The
public service classes are available in RelWithDebInfo, but require explicit
mandatory service substitution before their first getter; normal Windows
startup only supplies an optional unavailable automation service.

## Resource compatibility

GacGen and the runtime use the same pinned release. Both architecture-specific
reflection metadata files changed from 1.4.1.2. Authored XML resources must be
regenerated with the matching metadata and new compiler; generated outputs from
the previous release are not a compatibility baseline.

Easy-layout conversion and a new HTTP/native UIA test harness are separate
follow-up work, not part of this dependency upgrade.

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
