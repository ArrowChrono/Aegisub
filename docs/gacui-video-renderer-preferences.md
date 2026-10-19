# GacUI composited video renderer preferences

## Contract

Advanced Video selects the existing `Video/Renderer/Backend` preference using
an XML combo box, with stable identifiers `opengl` and `libplacebo`. OpenGL is
always listed; libplacebo is listed only when compiled into this Gac target.
Labels and help use the current gettext boundary; renderer brand names are not
translated. The separate `Subtitle/Provider` selector is live on Apply and uses
the real libass/CSRI factory catalog. It changes subtitle rendering, not this
startup-only video-renderer selection.

The selector participates in the current page-owned Preferences draft. Opening
or applying unrelated settings preserves an unknown stored renderer verbatim.
An explicit registered selection repairs it. Apply persists without replacing
the constructed surface, source, uploaded frame, editor selection or history.
Cancel discards only unapplied edits. Confirmed Restore persists the existing
OpenGL default; cancelling afterwards does not undo that baseline. Global
Restore also restores hotkeys and reapplies the existing automatic workspace
tracks. The resulting viewport reflow can advance the compositor content revision
without changing the decoded frame revision;
that is not renderer replacement.

`VideoWindow` copies the backend when constructing its surface. The primary
renderer is created lazily on the first valid BGRA frame; the independent
OpenGL overlay handles libass premultiplied subtitles. CSRI instead arrives as a
baked BGRA display frame, and its presentation hides the previous overlay.
An unknown video-renderer ID,
uncompiled implementation or unavailable runtime fails explicitly, without
silently selecting a different renderer. A failed GL surface is terminal, not
a same-surface retry boundary. The configured option is not a live subscription.

Unlike this no-fallback video-renderer contract, subtitle-provider selection
retains the shared factory fallback policy if a stored preference or plugin is
unavailable. The session exposes the actual activated subtitle provider
separately from the saved preference. Raw video-window capture still decodes a
subtitle-free source frame; omitting the overlay from a CSRI display texture
cannot remove its baked subtitles.

Both implementations share the existing parent-composition, natural-resolution
raw/subtitle capture and foreign-current-context restoration contracts. Renderer
owners remain alive until the GL surface retires them in their owning context.
Unsafe retirement with live GL resources terminates instead of destroying those
resources in an unrelated context. This corrects the callback introduced by
`5f04afb99`, which ignored the context-safety result. The shared libplacebo
renderer implementation is reused unchanged; no vendor source or gitlink changes
are required.

## Reproduce

Use the existing Windows RelWithDebInfo Gac build from the repository root.
The real libplacebo runtime must be present in the build's app-local `runtimes`
directory. Native positive tests and the renderer Preferences workflow are
opt-in through `AEGISUB_GACUI_LIBPLACEBO_SMOKE`; default and compatibility tests,
missing-runtime isolation and lost-context retirement do not require that opt-in.
They can also be invoked directly without changing an existing cache:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-video-smoke gacui-preferences-http-smoke --parallel
pwsh -NoProfile -File tests/smoke/run-gacui-runtime-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-video-smoke.exe `
  -ArtifactsRoot build-dir/artifacts/video-renderer/native `
  -Suite video -VideoRenderer libplacebo -TimeoutSeconds 60
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-dir/artifacts/video-renderer/preferences `
  -VideoRenderer -Port 8994
```

The Preferences scenario uses four process lifetimes and three normal restarts:
unknown startup, OpenGL, libplacebo and restored OpenGL. Its ten report-safe
cases verify exact configuration changes, complex owner drafts, Apply/Cancel,
constructor-time selection before the first video, Restore No/Yes and actual
backend identity with CPU-decoded raw and GPU-subtitle pixel captures.
A fourth same-process libplacebo capture verifies the global Restore reflow
without replacing the renderer or media. The native scenario additionally
verifies natural 32-by-16 captures, fixed pixel samples, unchanged preview and subsequent presentation, invalid inputs, terminal
failure and foreign WGL-context restoration. The retirement subprocess requires
both exact markers and exit code 86; an arbitrary crash is not a pass.

Live subtitle-provider switching has a separate `-SubtitleProvider` scenario;
see its [reproduction command, results and CSRI runtime prerequisite](gacui-advanced-media-preferences.md#live-subtitle-provider-workflow).
Its eight isolated cases pass with the frozen validation runtime. The video-renderer
acceptance below does not imply acceptance of libass/CSRI switching.

Acceptance is recorded from the current binaries under
`build-dir/artifacts/video-provider-contracts-integration/`, not inferred from
the original worktree's historical reports. The bounded scenarios use private
inactive desktops and no global input. Windows x64 and the tested GPU/configuration
are the runtime scope. Other platforms/GPUs, a real libplacebo-OFF build, HDR,
device loss and full first-upload GUI-error recovery are not covered by these
scenarios. Normal process exit does not count individual renderer destructors.
