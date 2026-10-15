# GacUI Translation Assistant whitespace preference

Interface → Translation Assistant now exposes **Skip over whitespace** as a native
checkbox. It edits the existing `Tool/Translation Assistant/Skip Whitespace` boolean;
the bundled default is `true`. Apply and OK write through the shared option
projection, Cancel discards only pending form changes, and confirmed Restore
persists the default and reconstructs Preferences from that effective state.

## Existing consumer, not a parallel implementation

The readonly migration preview originated in `293d3617e`. The actual modal
Translation Assistant and its live `BadBlock` option read originated in
`c30d284b6`. The missing link was Preferences projection/writeback, not navigation.
This change connects that link without modifying the assistant’s navigation
algorithm or inventing a second configuration store.

Subtitle → Translation Assistant uses the actual GacUI command/menu path. With
false, Next/Previous can stop on an all-space PLAIN block; with true they skip it.
Override, comment-only and drawing blocks remain excluded by the existing
consumer. Uncommitted assistant text is retired on navigation, not written into
the document. Preferences operations preserve the existing editor’s complete
pending metadata, invalid margin draft, body caret/selection, committed events,
styles, attachments, IDs and history state.

## Reproduce

Keep the existing build directory configuration. For the validation build used
here, Windows Unicode flags match the main build, `RelWithDebInfo` is retained,
and the HTTP trial is enabled in its own directory. The production main build
keeps the trial disabled. Run from the repository root:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo `
  --target gacui-preferences-http-smoke gacui-translation-assistant-http-smoke AegisubGac --parallel 4
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/translation-preferences -Port 8945 -TranslationPreferences
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/translation-generic -Port 8941
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-entry-persistence-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/AegisubGac.exe `
  -ArtifactsRoot build-gacui/artifacts/translation-entry -Port 8942
pwsh -NoLogo -NoProfile -File tests/smoke/run-gacui-translation-assistant-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-translation-assistant-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/translation-assistant -Port 8943
```

Repeat the final command with a separate artifacts root and `-LoadedMedia` for
the existing loaded-media scenario. Each run creates an isolated profile and
inactive desktop; it does not use the real clipboard or global input. The new
Preferences scenario retains the 110-second worker, 120-second supervisor and
five-second request bounds. No timeout increase or retry loop is introduced.

## Focused behavior oracles

The 15 report-safe cases cover native checkbox loading, exact complete-config
Cancel, exactly-one-key Apply, false-mode whitespace Insert/Next/Previous,
override/drawing exclusion, OK persistence, true-mode draft retirement and
Next/Previous, crossing a non-translatable Comment row, Restore No, Restore Yes,
Restore followed by Cancel, and complete final document/history preservation.

The fixture has four nontrivial ASS rows, Unicode and explicit line breaks,
override/comment/drawing blocks, an all-space PLAIN block and differing timing
and metadata. Complete final ASS events are checked against an independent
literal/fixture oracle. Navigation checks the actual modal assistant’s block,
original text, draft and line label, not a reimplementation of `BadBlock`.
Preferences snapshots remain exact; navigation separately requires unchanged
content/committed revision and exact selection revision/notification deltas:
zero within a row and two when visiting the intervening Comment row and final
row. This distinction preserves, rather than drops, the selection assertions.

Native F10 captures retain the actual assistant’s final Direct2D composition for
false-mode whitespace and true-mode skipping, paired with complete named JSON
states. Bitmap header, renderer dimensions, pixel byte count and non-flat
surface checks are required. Reports require exactly 15 unique case IDs and
assertions, normal fixture exit and an unchanged bounded zero-exit supervisor.

Diagnostic attempts are retained separately: the initial oracle incorrectly
classified selection revision/notifications as immutable content; PowerShell
readonly HOME naming and arithmetic grouping errors were corrected; the generic
scope comparator was corrected for legacy profiles lacking this optional config
group. These were test-harness/oracle defects, not navigation fixes. Unrelated
configuration remains fully compared; only this exact option is normalized.

See [remaining runtime-first inventory](gacui-preferences-remaining.md) for the
selection rationale and deferred groups. Visual Tools are not part of this work.


## Accepted final-version evidence

All five independent HTTP runs completed with normal exit, supervisor exit zero,
no timeout, an isolated inactive desktop, no global input and no real clipboard:

| Run | Accepted assertions | Worker duration | Supervisor/request bound |
| --- | --- | --- | --- |
| New Translation Preferences workflow | 15 unique named cases | 18.258 s | 120 s / 5 s (worker 110 s) |
| Complete generic Preferences | 13 behavior groups | 88.744 s | 120 s / 5 s (worker 110 s) |
| Real `AegisubGac` entry persistence | 27 assertions | 34.915 s | 310 s / 3 s |
| Existing Translation Assistant document workflow | 5 behavior groups | 16.036 s | 90 s / 5 s |
| Existing Translation Assistant loaded-media workflow | 3 behavior groups | 6.664 s | 90 s / 5 s |

The real-entry run includes two normal launches and fresh isolated-profile
persistence; it does not claim testing the user’s actual default profile. The
new behavior proves next-assistant navigation on the existing same-process owner,
not changing a second modal window while Preferences is open. Undo/redo
availability and complete document/history invariants are preserved; full
Undo-stack replay is not claimed by this preference scene.

The final production `AegisubGac` target built with trial disabled. All three
changed C++ sources completed clang-tidy against the separate compile database:
no owned modernize/performance diagnostics were reported. Existing dependency,
readability and unrelated analyzer diagnostics remain visible in the logs.

Accepted result/supervisor JSON, native images, complete snapshots, final ASS,
configuration before/after Restore and binary/source hashes are indexed by
`build-gacui/artifacts/translation-preferences-closure-manifest.json`. Diagnostic
attempts are separate from the accepted `translation-final-*` roots. All generated
artifacts remain in ignored build directories and can be reproduced by the
commands above.


The final complete `test-aegisub` target ran 2866 tests from 287 suites in
49.144 seconds: 2843 passed, 23 skipped and zero failed. Skipped cases remain
reported by the existing suite; they were not disabled for this change.
