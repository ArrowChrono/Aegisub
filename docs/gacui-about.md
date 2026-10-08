# GacUI About component

The source contract is `src/dialog_about.cpp` and the unconditional `app/about`
entry in `src/command/app.cpp`, at baseline `1f481f5e44c236ba20d573ba2b48dde179f369d7`.
The wx dialog contains the repository splash bitmap, selectable/read-only
multiline credits, and OK. It is modal and centred on its owner. There are no
web links, license tabs, or update checks in this dialog; none are added here.

`about_content.cpp` preserves the wx credits, copyright-symbol substitution,
translator-credit fallback and build-feature sections. The version comes from
the existing version module, not a hard-coded release. The existing splash is
decoded from the generated `bitmap.h` resource, with its natural 420 by 240 size.
The custom resource uses `ez:Layout`, a credits view-model property and a
scrollable, selectable DocumentViewer with explicit plain-text paragraph and wrapping behavior. A standard message component cannot
represent the splash plus long selectable credits without losing source behavior.

Help / About is registered as global `app/about` in the workspace command
adapter. Its availability has no subtitle-file or active-line predicate. It
uses the same modal command-blocking policy as other workspace dialogs. A repeat
while it is open is consumed, and a fresh invocation after close recreates the
dialog with scroll at the top. OK, Enter, Escape and native close dismiss it;
workspace destruction closes any active About before disposing its owner.

## Native HTTP scenario

Build target: `gacui-about-http-smoke`.
CTest name: `gacui_about_http_smoke` (requires the existing opt-in native
automation build configuration).

From the repository root, after building that target:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-about-http-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-about-http-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Port 8898
```

The scenario launches on an owned inactive desktop, uses the actual GacUI HTTP
automation service and resolves each target against the current native-window
title and exact control bounds. It neither sends global input nor uses the real
clipboard or browser. Total process/scenario/request timeouts are bounded.

There is no subtitle document in the fixture. Native input opens the production
component, confirms modal owner disabling, scrolls to the bottom, attempts an
edit of the read-only credits, and exercises repeat, Escape, OK, native dialog
close, reopen and owner shutdown while the modal is active. F9 is the fixture's
bounded repeated-invocation trigger; F10 captures the actual dialog window.
The fixture does not substitute the About UI or its behavior.

The version oracle uses `GetVersionNumber` from the version module, independently
of the About content builder. The checked-in credits oracle was captured from
the original wx literals, not from the new builder. It checks all 48 mandatory
nonblank credit lines in order, permitting source-defined optional dependency
sections between them. It does not exhaustively assert every compile-feature
combination or translated locale. Artifacts include full actual credits,
observations, HTTP requests/control trees, two dialog screenshots, process logs,
and supervisor/result summaries.

## Source-only validation boundary

This lane performs formatting, whitespace checks, PowerShell parsing, XML
structural parsing with a temporary namespace for GacUI's `ez:` DSL prefix, and
read-only SDK API checks only. It does not configure, build, run native UI,
perform clang-tidy, or claim visual acceptance. The native scenario and the
actual no-document workspace Help menu remain for integration validation.
The default configuration leaves `WITH_BUILD_CREDIT` off. About uses the
production version module in `aegisub_core`, which is already linked through
`aegisub_app_runtime`; it adds no wx UI dependency or placeholder version.
The optional `BUILD_CREDIT` contract retains the source guard; custom build-credit
configuration and its shared version-module linkage require separate confirmation.

## No-document workspace native scenario

The supplemental target `gacui-about-workspace-http-smoke` and CTest
`gacui_about_workspace_http_smoke` use the real `WorkspaceWindow`, its original
empty `SubtitleDocument`, and the production Help menu/command adapter. The
fixture never calls `Load`, `New`, `Execute(app/about)`, or `AboutDialog::Show`.
It observes `HasDocument()==false` throughout and exposes borrowed read-only
menu/dialog getters for inspection. The menu item's enabled state is the actual
control state; no query result is substituted.

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-about-workspace-http-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-about-workspace-http-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Port 8908
```

Native HTTP clicks first open the actual Help popup, then its actual About item.
The scenario confirms modal owner disabling, the same independent credits and
version oracle, Escape/OK/native close owner restoration, repeated menu reopen,
credits scrolling, and rejection of native owner close while About disables it.
The rejected-close observation is published only after the production editor
sets `WindowClosing.cancel`; a later timer tick alone is not completion evidence.
Native F9 in About then requests a fixture-owned deferred seam: on the next timer
the fixture destroys the real `WorkspaceWindow` while its About is still open,
checks owner restoration and writes `workspace-teardown.json`, then closes the
owner. This proves real object teardown, not successful native close of a disabled
production owner. The normal process-exit deadline remains five seconds. Three native
captures include the empty workspace, About at its beginning and scrolled end.
The direct component fixture is retained for its separate repeated-Show and
read-only interaction checks; it is not used as evidence of menu routing.

Both native targets passed under the current RelWithDebInfo automation trial.
The workspace result is retained in
`build-gacui/artifacts/gacui-about-workspace-http-3d02d4d485da49c397ffeee5b0fb6062`.
Visual inspection verified full-width credits, centred splash, long-line wrapping,
and the single right-aligned OK button. The Windows CSRI build retains both csri
and vsfilter credits using the native compiler platform macro. Optional custom
BUILD_CREDIT remains outside the validated default configuration.
