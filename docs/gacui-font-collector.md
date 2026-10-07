# GacUI Font Collector

The File menu and existing Font Collector toolbar command open an XML-defined
modal dialog. Its `ez:Layout` resource binds busy/destination/start availability
to generated view-model properties. The implementation uses the existing
`PrepareFontCollectionDestination` and `CollectFonts` APIs; it does not implement
another font resolver, change the C ABI, or depend on the wx host.

## wx parity boundary

The reference is `src/dialog_fonts_collector.cpp`:

- The first three wx actions retain their meaning: availability only, copy to a
  chosen folder, and copy to the current subtitle file's folder. The last action
  is disabled for an unsaved document.
- Platform and libass are independently selectable and use the existing
  collector matcher option. The action and destination use the existing options.
- The destination edit and Browse are disabled for availability/script-folder
  actions. A persisted `.zip` destination is normalized back to its parent when
  switching to folder copy, matching the wx folder transition.
- Start clears the previous log. Structured collector events produce read-only
  selectable diagnostics with the wx green/red/orange severity scheme. Close,
  Start, action, matcher and destination controls, including native system Close,
  are disabled during collection. There is no new Cancel button.
- Collection receives an immutable detached `AssFile` snapshot, not the live
  editor document. Owner destruction expires the callback lifetime and aborts at
  the next collector event. It does not roll back font files already copied and
  cannot interrupt an individual native font probe or filesystem operation.
- Folder Browse uses the existing production file-dialog service. Errors use
  the existing production notification service rather than an extra diagnostic
  panel. Help opens the Font Collector documentation page.

The ZIP action remains visible but disabled by explicit user decision. Portable
`CollectFonts` requires an archive factory; wx supplies a `wxZipOutputStream`
adapter. No new archive implementation or wx dependency has been introduced.
ZIP output, save-picker behavior and archive failure/finalization semantics are
deferred, not validated or claimed complete.

The wx Font Collector has no attach-to-subtitle action. Subtitle attachments are
preserved by the read-only snapshot boundary. The existing collector's memory-font
output is a native provider capability; this port does not register ASS font
attachments with the provider or promise to resolve them.

## Representative native HTTP scenario

The opt-in `gacui-font-collector-http-smoke` target and
`gacui_font_collector_http` CTest use the existing bounded private-desktop runner:

```powershell
cmake --build build-dir --config RelWithDebInfo --target gacui-font-collector-http-smoke --parallel
ctest --test-dir build-dir -C RelWithDebInfo -R '^gacui_font_collector_http$' --output-on-failure
```

The scenario drives actual production toolbar/dialog controls by HTTP IO and
verifies each target against the native multi-window control tree. It requires
real Windows Arial and Courier New font files; absent prerequisites fail rather
than substituting a fake resolver. Its ASS includes override variants, inline
family transitions, missing font/style diagnostics, drawing/comment lines and
four valid repository CC0 TTF attachments. Attachments are prepared through the
production `AssAttachment` serializer and verified unchanged, not asserted to
participate in resolution.

The native HTTP scenario covers read-only diagnostics, actual busy/native Close policy,
folder creation, multi-font output hashes against independently read source
files, repeated-copy existing-file diagnostics, libass selection, subtitle-folder
copy, option persistence, modal close/reopen, Escape and pristine document/history
and source ASS bytes. A passive post-Start observer increments a run counter
only after production enters its verified busy state; each completion wait
requires the new counter, so a previous run's completed log cannot satisfy it.
The runner has a 75-second scenario budget, a five-second request/state deadline,
an 85-second supervisor termination bound and a 95-second CTest timeout.
Artifacts include HTTP request/response evidence,
immutable observation JSON, captured dialog PNGs, real copied fonts and SHA256
manifests, fixture/supervisor status and normal-exit evidence.

## Integration validation

The RelWithDebInfo production host and native collector fixture were built.
The HTTP scenario passed on an inactive private desktop with normal exit,
without global input or the real clipboard. Fresh availability, folder-copy
and libass subtitle-folder screenshots were reviewed for full-width form
layout, footer order, disabled ZIP/destination policy and readable severity
colors on the dark skin. The final related regression gate passed all ten
registered tests: collector, font picker, shift, resample, manager, document
operations, workspace, editor and both translation scenarios. The full C++ gate
ran 2825 cases, with 2789 passed and 36 skipped. Changed C++ sources were checked
with the separate clang-tidy compilation database; new collector
modernize/performance findings were resolved without unrelated source cleanup.

Reproducible evidence is written under the configured build directory:
`font-collector-final-regression-tests.log`, `font-collector-core-gate.log`,
`font-collector-dialog-final-tidy.log` and
`artifacts/gacui-automation-font-collector-http-*/`. Each native run preserves
request traces, observations, output-font hashes and process-exit status.

The native shell folder picker, error message dialogs, unsaved-document policy,
live owner teardown while a collector is busy, unavailable font-provider failures
and missing-glyph visual severity remain outside the executed scenario's coverage.
ZIP remains an explicit deferred capability.
