# TTXT ordinary subtitle intake (FILE-02)

## Audited scope and selected batch

The FILE-02–04/06 audit selects the TTXT subset of FILE-02, not all registered
readers and not a new import framework. Shared TTXT parsing already handles
TextStream 1.0 attribute samples and 1.1 text samples, XML encoding declarations,
entities, newlines and empty samples. It needs no options, FPS choice, track
selection or background-runner interaction. Gac previously both omitted TTXT
from the ordinary picker and rejected it in the document extension gate; the
non-SRT branch would otherwise use the ASS parser. The batch must connect both
gate and reader dispatch, then use the existing replacement owner.

TXT still requires import options, MicroDVD may require FPS choice, and Matroska
requires track/background-runner integration. FILE-03 explicit charset and
embedded video input remain missing. FILE-04 discovery/selection remains
missing, although writing recovery copies and backups already exists. FILE-06
startup filename and native drop remain missing consumers; neither was executed
in this batch. Reader availability alone is not a completed user workflow.

## Replacement, adoption and saving

Ordinary Open and FILE-05 Recent use the same editor-owned OpenPath: target by
value before dirty/save choice, one detached reader, weak UI lifetime, loading
refusal and cancellation before UI publication. Successful completion performs
Backup then Adopt, resets document-scoped history/selection/pin/draft, and
records the accepted source in MRU. Failed/cancelled input retains the previous
owner; a successful explicit Save before a later input failure remains real.
This batch does not duplicate or change those boundaries.

TTXT uses its existing shared pugixml reader, not the ASS parser. XML declares
its own encoding; this is not a FILE-03 charset-picker implementation. The
reader's header/styling limitations and conversion semantics are inherited, not
promised as lossless TTXT fidelity. Empty samples end preceding text without
creating a visible event; an unterminated last sample has the shared reader's
terminal End, and a stream with no text creates its existing default event.

The adopted source remains the TTXT filename and its fingerprint. Model CanSave
stays false for TTXT, preventing an in-place Save; the ordinary editor Save
command remains available and requests ASS Save As. Cancelling that chooser is
before ApplyDraft and preserves pending timing. Accepted conversion records the
actual ASS destination and leaves source bytes unchanged. No TTXT writer or
original-source overwrite is enabled by this input batch.

TTXT parsing is a synchronous XML reader call inside the staging worker. It does
not observe stop_token during XML parsing; cancellation is checked after that
call and before adoption. No parser-preemption or large-file latency claim is
made. Existing backup policy may copy eligible sources to `.ORIGINAL.ttxt`;
FILE-04's current wx picker only discovers ASS suffixes and is not extended here.

## Lineage

`677d68b07` separated the shared TTXT reader from wx XML using pugixml and added
focused reader tests. The Gac SRT consumer/gate is `2d0237fce5`; staging/adoption
ownership comes from `4d97e00c3` and `65ae9211fe`; copied-path Recent/MRU input is
`f4ff5683e`. This is a missing Gac reader consumer, not a change to shared reader
algorithms. History and final implementation are reviewed before submission.

## Acceptance protocol

Component tests precede the corresponding implementation. Native acceptance is
a bounded complete workflow rather than an extension-list check: both TTXT
versions, independent text/timing oracles, dirty refusal, malformed input,
explicit ASS conversion, Recent and same-profile restart. At most three actual
native attempts are allowed for this task, without scene retries or discarded
failures. Deadlines remain worker 600 / supervisor 610 / CTest 625 seconds.
Actual results and failures will be appended from retained receipts.

## Retained execution failures and corrections

The preimplementation editor binary builds successfully. Its actual red run
`red-editor.xml` fails in 2.13 seconds at the new model TTXT input, with the old
`Choose an ASS, SSA or SRT subtitle file` gate; worker exit is 1, not timed out.
The source snapshot preceding implementation is retained. This is executed
failure evidence, not a claimed green run of the new contract.

`directed-1.xml` runs two direct regressions: grid passes in 4.66 seconds; editor
fails in 3.11 seconds after the new model case passes. The new editor case's final
conversion used raw two-decimal text in an Exact-mode field, so the existing
strict timing parser correctly rejected commit. This is a component test input
error, not an importer/adoption defect.

`native-1.xml`, run `628ccc4afa0f425680f08e11fdc127b9`, fails in 41.03 seconds
after four exact cases. Its final fresh observation has the correct TTXT path,
body, modified/draft state and Exact mode, with End `0:00:04.750`; the scene
incorrectly waited for ASS centiseconds `0:00:04.75`. TTXT inherits the existing
non-ASS millisecond display default. The directed correction uses three-decimal
TTXT input/oracles and asserts Exact mode, then checks two-decimal Ass mode after
conversion/reopen. It changes neither product behavior nor timeout/identity
checks; both failed runs remain retained.

Independent static review also identified that finding `*.ttxt` anywhere in the
picker descriptor would miss a regression in the actual filter. The existing
component case now checks the right side of `|` exactly, including all three
previous formats; the localized display label is not compared. This was an
unexecuted counterfactual coverage finding, not an observed product defect.

The subsequent `component-build-2.log` and corresponding analysis attempt fail
because the added mode assertions mistakenly qualified the global time-mode enum
as a Gac namespace member. This test-only compile error is retained and corrected
without changing the assertions or production API. `component-build-3.log` builds
the corrected final component successfully.

## Accepted results

The final component receipt `directed-2.xml` passes `gacui_editor_smoke` in 5.98
seconds; its editor report has both exact new PASS names and `STATUS passed`,
with worker exit 0 and no timeout. The directly affected `gacui_grid_smoke` already
passed in `directed-1.xml`; it was not re-run to erase that report's editor failure.
The full `test-aegisub` target passes: 2,947 tests from 293 suites, 2,925 passed,
22 explicit skips, zero failed. The target itself runs gtest, with its actual
43.01-second suite receipt retained in `full-unit.log`.

TTXT native attempt 2, `native-2.xml`, passes in 31.36 seconds (31.37 total), run
`f20ff8507ac142b4aa0904348d4f0240`. All seven exact cases and six ordered command
routes are present; failures are empty, both owned application processes exit
normally with typed integer zero, and the supervisor has no timeout. The one
six-request UIA client exits normally, drained, without abort or timeout. The
scenario's selection-menu readiness record is ready at DPI 120; all nine native
captures are at DPI 120. Only two of the declared maximum three native attempts
were used; there is no third run or scene-level retry.

| Requirement | Evidence |
| --- | --- |
| 1.0 quote groups, 1.1 UTF-16 BOM/XML encoding, entities/newlines, empty-sample boundaries and complete default metadata | `EntryTtxtLegacy10QuotedLinesAndEmptySamplesAdoptCompleteSource`, `EntryTtxtModern11Utf16EntitiesAndNewlinesAdoptCompleteSource` |
| Original folded ASS owner survives picker/dirty Cancel with exact selection, caret, pin, draft and history | `EntryTtxtDirtyPickerCancelRetainsCompleteFoldedOwner` |
| Malformed XML/unknown version preserve complete owner and MRU | `EntryTtxtMalformedXmlAndUnknownVersionRetainOwnerAndMru` |
| Ordinary Save requires cancellable ASS conversion, includes pending body/timing and does not alter either XML source | `EntryTtxtSaveRequiresCancellableAssConversionAndKeepsXmlSources` |
| Actual indexed hotkeys distinguish original 1.0, original 1.1 and converted ASS | `EntryTtxtRecentDistinguishesOriginalVersionsFromConvertedAss` |
| Same profile across two processes composes original/reconverted input, GRID-03 native text, timing commit and full ASS disk save | `EntryTtxtSameProfileRestartRecentTagsTimingAndFullAssSaveCompose` |
| Terminal time, empty stream default event, wrong root, in-place Save rejection and complete converted events | `ModelTtxtVersionsDecodeXmlAndRequireExplicitAssSaveAs` |
| Exact/Ass field modes, all four picker patterns, pending invalid draft preservation and deterministic cancel after posted completion | `EditorTtxtIntakePreservesGuardedOwnerUntilAdoption` |

The main reviewer inspected the four accepted native captures for both TTXT
versions, the first ASS conversion and the second-process final Save. They show
8/16 multilingual rows respectively, Exact millisecond fields on originals,
ASS centiseconds after conversion, then literal `◇😀` simplification and final
End 5.25. Screenshots supplement, not replace, complete live/disk oracles.

Trial and separate non-trial applications both build successfully. All three
changed C++ translation units are analysed in the separate `build-tidy` compile
database; final analysis results and retained diagnostics are bound in the
acceptance receipt. Independent assertion/gap/value review finds no remaining
blocking issue after its filter finding and the timing-oracle corrections. Its
counterfactual reasoning is static, not executed mutation evidence; the old-gate
red run above is separately actual execution.

## Reproduction and evidence ownership

Run from the repository root with the existing configurations; do not overwrite
another build directory's options:

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target AegisubGac gacui-editor-smoke gacui-grid-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^(gacui_editor_smoke|gacui_grid_smoke|gacui_entry_ttxt_http_smoke)$' --output-on-failure
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

`build-gacui/artifacts/ttxt/acceptance.json` binds the baseline and final source
commits, configurations, selected executable/result/JUnit fingerprints, both
native attempts, component failures and final results. Both accepted native
spawn records must match the current trial executable SHA-256. The application
was built before documentation and the final commit: its embedded baseline/wip
version is not a claim that it embeds the later commit ID. Runtime captures and
all failed runs remain in the build artifact directories. Planning and final
quality status are in non-stageable session scratch; tooling-only failures are
separately retained in `tooling-failures.txt`.

## Explicit limits

Certified native configuration: Windows x64, RelWithDebInfo, trial enabled,
English UI, 125% scaling, multilingual subtitle content, actual native controls
and AutomationService input on an isolated inactive desktop. Other platforms,
DPI values, real IME and physical OS input are not certified. The default TTXT
style catalog is empty and defaults are explicitly fixed; non-default catalogs
are not newly exercised. Same-path TTXT reload is not a native case in this
batch; current successful inputs change path/MRU. Posted-completion cancellation
is deterministic component evidence, not a native immediate-cancel race. No XML
parser preemption, large-file latency, lossless header/layout conversion,
recovery-picker discovery or additional FILE-02/03/04/06 completion is claimed.

The existing FILE-05 native predecessor is also executed once against the same
trial binary: `recent-regression.xml` passes in 56.99 seconds, with all eight
exact cases, empty failures, two distinct normal integer-zero exits and its
normal drained nine-request UIA client. It exercises ordinary ASS/SRT Open and
the preceding replacement/Save As/Recent contract; it is not a third TTXT run.
Final clang-tidy parses all three changed translation units with exit zero.
Five changed-line readability diagnostics remain visible (four braces, one
isolate-declaration); none introduces a modernize or performance-family warning.
