# Gac SRT document workflow

Scope: ordinary SRT Open, editing, Save, ASS Save As and reopening. Other input
formats and default-style preference editing are outside this change.

## Format and save decisions

Ordinary Open accepts ASS, SSA and SRT. ASS/SSA retain the core parser's stop
checks. SRT reuses `SubtitleFormat::GetReader` and the SRT format's configured
default style catalog. The loader detects the SRT source character set; ASS/SSA
keep their existing UTF8 interpretation. It prepares a separate document, checks the source fingerprint again, and publishes only a
successful result which has not been cancelled. A failed or cancelled load
retains the existing document, history, selection and editor drafts.

SRT parsing currently has no per-line stop-token interface. Cancellation is
observed around parsing, indexing, fingerprinting and before UI publication;
it does not claim to interrupt an individual shared parser iteration.

Save overwrites the current SRT only when its shared writer's `CanSave` permits
it. This rejects attachments, events with a non-Default style, and unsupported
ASS override tags. Bold, italic, underline and strikeout overrides are accepted.
Unused non-Default style definitions, comments, actor, effect, layer and margins
do not cause rejection by the wx predicate. The format can therefore discard
ASS-only metadata even when the predicate permits saving.

An unrepresentable edit sends ordinary Save to the existing ASS-only Save As
picker. Cancelling that picker retains both the live document/drafts and source
bytes. Explicit Save As keeps its ASS picker; SRT is not added as a new picker
choice. The document writer supports an explicit SRT destination consistently
with the shared writer.

The SRT writer transforms a copy: sort, remove comments, recombine overlapping
intervals, merge consecutive identical text and convert line endings/tags. It
leaves the live document and style definitions intact. SRT uses the existing
`App/Save Charset` configuration, including non-UTF8 output; ASS retains the
Gac UTF8/project/UI/extradata save contract. Transient font preview is evaluated
using the pristine save snapshot, while committing unsupported font tags makes
ordinary SRT Save require ASS Save As.

Every-change saving uses the same eligible current format and a worker-owned
snapshot for each committed revision. An unrepresentable revision remains dirty
and is not written over the source; it does not roll back an earlier eligible
revision which has already been published. Text input is live: a sequence of
typed characters is not one atomic edit. The shared parser intentionally treats
an unclosed override block as plain text, so that prefix can be saved before a
closing brace turns it into an unsupported SRT tag. A single native paste of a
complete unsupported edit must leave the last saved source bytes unchanged.
Periodic autosave continues to create ASS recovery copies. Own writes refresh
external-file fingerprints; external reload reads SRT through the same reader,
and Save As changes the watched target.

## Reproducible native verification

Run from the repository root, preserving the build directory configuration:

```powershell
cmake --build build-gacui --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe -ArtifactsRoot build-gacui/artifacts/srt-workflow -Srt
```

The runner uses an owned inactive desktop, actual file pickers and native input,
finite process/request deadlines, independent literal input/output oracles and
complete document/draft/style/attachment snapshots, including exact millisecond
intervals. JSON states, actual SRT/ASS
outputs, screenshots and supervisor exit/timeout records are retained.

Verification covers native font preview and every-change saving in separate
scenarios; it does not claim a combined preview/every-change write case. Empty
and comment-only SRT output is checked as a complete BOM-only file followed by
actual reopening with zero cues.

The SRT scenario has 31 stable case IDs. Native Open, editor changes, Save,
ASS Save As, font-picker preview/cancel/accept, reload and reopening use actual
native interaction. Extra style definitions, attachments and the comment used
for the writer normalization oracle are explicit fixture setup operations through
`RunAutomation` with actual `AssFile::Commit`; these setup operations are not
reported as ordinary UI commands.

The shared UTF8 detection repair was first committed in exp as `4d41f1d5658`
and integrated into Gac as `8cbd8c00148c`. It preserves valid UTF8 without a BOM
before statistical detection. The native SRT case checks actual Unicode Open;
the shared neutral-runtime cases independently exercise saving and reopening.

A representative cancellation uses 300,000 valid SRT cues (20,288,898 bytes).
The integrated native runs observed Cancel activation, a cancelling state,
then completion in 433 ms and 631 ms (after the Restore test-helper repair), with the old complete document, precise event times,
history, selection, media, source bytes and timing draft retained. This measured
sample is not a per-line parser cancellation guarantee.

Final evidence paths and counts are listed after the source and runner freeze.
Intermediate failed runs remain available, including the obsolete Restore scope
oracle and a native Preferences click which did not publish another state. The
Restore oracle is maintained independently of SRT: all five editable Automation
defaults are checked literally, while every other configuration key remains in
the complete comparison.

## Initial integration verification evidence

All configurations are `RelWithDebInfo`; native fixtures use `build-gacui` and
C++/neutral-runtime checks use `build-dir`. Final native results require
`status: passed`, `normal_exit: true`, supervisor exit code zero and no timeout.
The neutral runtime has its own schema (`success`, `passed_checks`, `failure`),
and the C++ result is read from the actual test summary plus process record.

| Check | Actual result | Repository-relative evidence |
| --- | --- | --- |
| SRT ordinary workflow | 29 assertions | `build-gacui/artifacts/srt-final-oracle-repair-srt/gacui-preferences-http-8df8e5497137408c8bd697d346d37a0b` |
| External changes | 43 assertions | `build-gacui/artifacts/srt-final-oracle-repair-external/gacui-preferences-http-d8f703b43d144cd8b399eefe732a28ac` |
| Every-change saving | 18 assertions | `build-gacui/artifacts/srt-integration-everychange-diagnostic/gacui-preferences-http-4b27f589e99b4b01b2fd0afb1f8935e7` |
| Periodic recovery | 12 assertions | `build-gacui/artifacts/srt-final-oracle-repair-periodic/gacui-preferences-http-058c8fba0c7d40dabd6a8da2c26730d2` |
| General Preferences | 13 assertions | `build-gacui/artifacts/srt-final-oracle-repair-generic/gacui-preferences-http-531ece69c42f428d9ad9285f311d977c` |
| Original backup | 14 assertions | `build-gacui/artifacts/srt-final-oracle-repair-backup/gacui-preferences-http-55a057fe895c4d4e9819476f3d543695` |
| Document operations | 14 PASS cases | `build-gacui/artifacts/srt-integration-documentops/gacui-document-ops-07fafdf93b024ea68e5c7d171adfc753` |
| Full C++ tests | 2,866 total; 2,843 passed; 23 conditional skips | `build-dir/artifacts/srt-integration-cpp-gate` |
| Neutral runtime | 28 cases; 193 passed checks | `build-dir/artifacts/srt-integration-neutral-runtime` |
| Changed C++ static analysis | Five files, no errors or new modernize/performance warnings in changed hunks | `build-tidy/artifacts/srt-workflow/results.json` |

The five static-analysis source hashes and all eight final source hashes match
those used by the gates. The runner source freeze is recorded in
`build-gacui/artifacts/srt-final-oracle-source-sha.json`. Exact stable SRT case IDs
are retained in the native `result.json`, with full documents and exact event
milliseconds in individual case artifacts.

The obsolete Restore scope failure remains under
`build-gacui/artifacts/srt-integration-related-periodic`; its precise repair adds
five literal Automation default assertions and only those five keys to the
approved Restore comparison mask. The first EveryChange run remains under
`build-gacui/artifacts/srt-integration-related-everychange`; a native click was
queued without a subsequent state publication, and its cause remains unknown.
One bounded diagnostic rerun completed the original 18 assertions without
changing the deadlines or predicates. This is not reported as a product fix.

## Per-commit input boundary correction

The original automatic rejection case was introduced by `2d0237fce5431`, which
also connected Gac SRT saving to the shared format predicate. Its native
`!Type` operation emitted multiple live commits but the case expected the whole
string to behave like one atomic edit. Live body commits came from
`dd245b37ace9`; every-change original-file saving came from `dc3dc356c656`.
The shared parser intentionally treats unclosed override blocks as plain text
since `bdf7a0ca8340`. Neither that compatibility rule nor the save policy changed
in this correction. The staged writer extraction `581519c1c9d7` was not the
cause. The corresponding shared parser, SRT format and wx save-controller files
were identical in the inspected exp and Gac revisions.

All original 29 cases and their assertions remain. The complete unsupported
edit is now supplied through the existing isolated clipboard service and a
single native Ctrl+V, with an explicit one-commit assertion and the original
source-byte preservation check. The clipboard seed cannot update the document
or the text control directly and does not use the system clipboard.

Two additional cases cover the separate live-input contract:

- `SrtEveryChangeSavesNativeUnclosedOverrideAsLiteralText`: native character
  input must save the complete two-cue SRT, including literal prefix, exact
  timestamps, tags, BOM and line endings, against an independent byte oracle.
- `SrtEveryChangeClosingNativeOverrideKeepsSavedBytesAndTime`: appending only
  the closing brace makes the document dirty/ineligible while preserving the
  last eligible source bytes and modification time.

On 2026-10-15, the RelWithDebInfo fixture was rebuilt in `build-dir`. The
unmodified `7529eea50` baseline reproduced the old failure after 12 assertions.
The corrected scenario passed all 31 unique cases and exited normally. A
bounded counterfactual restored only the old full-string `!Type` operation,
keeping the new assertions and binary unchanged: it failed the one-commit
assertion after 14 cases, with 37 observed commits instead of one. The runner
was then restored byte-for-byte and the complete 31-case scenario passed again.
This proves the input-boundary correction, not a production parser/save change.

Related native every-change and generic Preferences runs passed 18 and 13
assertions with normal exits. The configured full `test-aegisub` suite reported
2728 tests, with 2695 passed, 33 skipped and no failures or errors. Clang-tidy
completed for the changed fixture using the separate compilation database;
none of its eight changed C++ lines introduced a diagnostic.

The validation build retains baseline, candidate, counterfactual, restored
final results, exact patch/source/binary identities and root-cause evidence in
`artifacts/srt-investigation`. Native traces and the
`srt-native-input-boundaries.json` evidence are in `artifacts/srt-runs`.
From the configured validation repository root, the bounded
`artifacts/srt-investigation/validate.ps1` script under `build-dir` reproduces
`-Phase final` or `-Phase related` with freshly built fixture binaries. The
counterfactual patch is evidence only and is not part of the delivered code.
