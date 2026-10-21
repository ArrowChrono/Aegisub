# Explicit charset Open (FILE-03)

## Accepted batch and source audit

This batch targets ordinary **ASS, SSA and SRT** files through
`subtitle/open/charset`. These readers consume the selected text encoding.
TXT and MicroDVD have separate options/FPS sequencing; TTXT delegates XML
encoding to its parser; Matroska is a binary container/track workflow. They remain
available through ordinary Open but are not advertised by this explicit route.
The explicit picker restricts its filter and typed unsupported paths fail before
charset/options loading rather than silently ignoring the requested encoding.

Existing ordinary behavior is intentionally preserved: ASS/SSA use UTF-8;
SRT/TXT/MicroDVD use existing detection, with the existing per-format fallback
choice behavior. Matroska bypasses text detection. This batch does not turn all
ordinary text loads into a different automatic-detection policy.

The shared wx explicit command asks for a filename, requests the full supported
encoding list and then invokes the common load path. The Gac route keeps its own
existing filename/dirty decision ordering and delegates charset selection to the
existing per-load worker choice owner. The request list follows shared platform
conversion support, defaults to Local, and cancellation is not success with an
empty document. The shared request wording/identity is retained; it is not a claim
that automatic detection failed during an explicitly requested choice.

The chosen encoding is **one request**, not a global preference or MRU field.
Ordinary Recent, startup and external reload retain their existing default policy.
ASS Save remains UTF-8; SSA requires ASS Save As. Representable SRT retains its existing native-save capability, and explicit ASS Save As remains available. Enabled source
backup copies original bytes to `.ORIGINAL`, not a reserialization in the chosen
encoding. SSA has no registered writer and is conversion-only: its ordinary backup lookup must skip that read-only source, just as the container boundary already does. ASS/SRT byte-copy backups remain enabled.

## Ownership and acceptance protocol

Before implementation, `build-gacui/artifacts/charset/protocol.txt` declares at
most three complete native scenes, four directed postimplementation CTest cycles,
and two final full-C++ runs. Native deadlines are 600 seconds worker, 610 seconds
supervisor and 625 seconds CTest, with no reset or input retry. All failures are
retained; exhausted budgets require new authorization.

The selected encoding and complete supported-choice list must be owned by the
request across worker dispatch. Existing queued-choice stop, open plus pending
modal gates, cancellation and adoption ownership must remain shared. Completed
worker parsing is not complete UI publication: exact mode, native editable Text,
fields, MRU and owner restoration form the final semantic readiness barrier.

## Retained meaningful baseline

Against parent `8d1f519e6`, the prewritten existing-API command test built
successfully and failed CTest with exit 8 at
`The explicit subtitle/open/charset command is not registered`.
Run `4d3d6b8413f64285aa42530b14fa4480` and its exact test sources remain retained.
The preceding ordinary Matroska cases passed; this is a missing command red, not
a build-only or synthetic failure.

## Results and limits

The selected batch passed the complete fifth native CTest after two separately
authorized additional attempts. Inherited UTF-8 pass-through behavior is not strict validation of every
incorrectly selected encoding; a wrong charset may decode to different text
rather than fail. Negative conversion acceptance must use a genuinely invalid
input/encoding combination, not assume every wrong choice is an exception.
Embedded-from-current-video Open, TXT/MicroDVD explicit charset sequencing,
TTXT XML encoding overrides and Matroska container encoding are not this batch.

The encoding-list snapshot is not an SRT default-style snapshot: the inherited
SRT reader still initializes application resolution/style defaults in its worker
path. This batch neither changes that behavior nor claims to have closed that
separate ownership gap. Cancellation/configuration assertions cover this request's
actual shared profile and explicitly selected encoding, not every concurrent
application-default mutation.


## Implementation and retained failures

The command and existing File-menu row now use the shared loader's explicit
encoding mode. The caller owns a copy of the platform-supported encoding list
before creating the worker; the worker reuses the existing per-job choice sink,
then passes the selected encoding into the ordinary document reader. No global
encoding preference, new MRU payload or second adoption owner is introduced.

Default-enabled SSA backup exposed a pre-existing source-boundary defect:
`381992a714` added `GetWriter(source)` before adoption, but the ASS format reads
ASS/SSA and registers only an ASS writer. Valid SSA therefore failed before
adoption. The narrow guard skips writer lookup for conversion-only SSA, retaining
its original bytes, while ASS and representable SRT retain exact byte-copy backup.
The test suite keeps backups enabled rather than hiding that dependency.

Static preflight corrected the initial assumption that all SRT input was
conversion-only. `SubtitleDocument::CanSave` and the shared SRT writer permit
representable SRT. The tests preserve that capability and explicitly request ASS
Save As for conversion/cancellation. Product save eligibility was not changed.

Charset request title/message are shared message IDs, while some FPS/video
requests are already localized/formatted. The Gac adapter now translates only
`charset_choice.detected_charsets`, leaving encoding data labels and other
requests unchanged. A prewritten real-dialog sentinel test proves both sides of
that boundary and translation-context restoration. Initial static-analysis
warnings in the tests were corrected without changing assertions or deadlines;
all original logs remain retained. The two final sentinel attributes were rebuilt
and exercised by the targeted second editor CTest.

Native attempt 1 failed after launching the first actual child, before HTTP
sequence 1 or any completed case. The retained spawn receipt contains a fixture
object where the HTTP base URL should be: the scene's local `$base` fixture name
shadowed the shared `$script:base` route through PowerShell dynamic scope.
The existing owned-route guard correctly rejected it. The fix is a scene-only
rename to `$baseFixture`, followed by an audit against all shared transport and
lifetime variables. The first child launch, zero completed launches/cases, original
failure stack, receipt, supervisor and CTest exit 8 remain preserved; this failed
attempt still consumes one of the three native slots.

Native attempt 2 passed the filename-picker and dirty-decision cancellation
cases, then failed to observe the third filename picker. Its retained final
input was `Ctrl+Alt+O`; the scene had assigned that chord despite the editor's
existing AltGr protection rejecting Ctrl+Alt before hotkey dispatch. Native
receipts show the original enabled owner and no picker, not an incorrectly owned
dialog. The test binding and its shared explicit-route input were corrected to
`Ctrl+Shift+O`, preserving the product's native AltGr boundary. The two completed
cases, original input/Controls receipts, failure stack and CTest exit 8 remain
retained; this consumes the second native slot, not a fresh budget.

Native attempt 3 completed all three cancellation cases and reached the actual
scrolled Windows-1252 choice. The first adopted-source observation contained the
correct four events and unique row identities, `modified=false`, but still had
the prior owner's disabled editor fields, timing draft and disabled old MRU.
The scene incorrectly treated that pending editor draft as a terminal source
failure before its final-publication readiness barrier could complete. The raw
observation, modal geometry/screenshots, three completed cases, supervisor and
CTest exit 8 remain retained. All three predeclared native slots are consumed;
at that point the charset/adoption/conversion/restart workflow was not yet accepted and no
completion commit was permitted without a newly authorized complete run.

The user authorized one additional complete run. Attempt 4 again completed the
three cancellation cases, then failed the End-navigation check before accepting
the ASS choice. Retained Controls response 90 contains all twelve viewport labels
temporarily overlapped at one position; the single requested label was contained
but the viewport had not completed arrangement. Responses 91/92 and the subsequent
GPU capture already show twelve distinct ordered rows, with Windows-1252 selected
at the bottom. This is a target-publication readiness error, not wrong navigation.
The repair must validate the full realized viewport's ordered nonoverlapping rows
and clipping, including the initial and Home/UTF-16 paths, within the original
five-second deadline before publishing targets. The End assertion, exact labels,
native ownership and all four failed runs remain retained. Four authorized runs
were consumed before the user authorized one final additional run.

## Final revision-bound acceptance

The fifth complete `gacui_entry_charset_http_smoke` passed with CTest exit 0 in
39.83 seconds. Its worker and supervisor both passed, with no timeout, failures,
aborted UIA client or excluded case. The same shared profile composed all nine
cases, five actual explicit filename pickers, three charset choices, four exact
original-byte backups, two distinct normal GUI exits (both 0), and one normal,
drained three-request dirty-decision UIA client. The ordinary positional startup
reopened the saved UTF-8 ASS; it did not inherit a request-local encoding override.

The parent inspected the actual scrolled charset dialog, adopted multilingual ASS
and final restarted/saved owner captures. Full literal events, styles, metadata,
extradata, editable bodies and raw SRT milliseconds are separate oracles; content
presence or a `loading=false` flag alone does not establish acceptance.

| Requirement | Evidence |
| --- | --- |
| Complete ASS/SSA/SRT decoding and save contracts | `ModelCharsetAssSsaSrtExplicitDecodeConversionAndWrongEncodingPreserveContracts`; `EditorCharsetExplicitSsaAndBomlessUtf16SrtPreserveMetadataTimingAndConversion` |
| Supported choice list, default, invalid/null reply and format-default isolation | `CharsetLoaderPromptPreservesCompleteChoicesCancellationErrorsAndFormatDefaultIsolation` |
| Filename and dirty-decision cancellation | `EntryCharsetFilePickerCancelRetainsDirtyOwnerAndDoesNotPrompt`; `EntryCharsetDirtyDecisionCancelPreventsCharsetPrompt` |
| Charset cancellation retains full dirty owner, draft, caret, history, MRU and profile | `EntryCharsetChoiceCancelRetainsFullDirtyOwnerMruConfiguration`; `EditorCharsetCancelLoadReleasesWaitingWorkerAndModal` |
| Restricted explicit route and strict conversion failure | `EditorCharsetUnsupportedTxtTtxtAndMatroskaRejectBeforeAnyImportPrompt`; `EditorCharsetConversionFailureRetainsDirtyOwnerAndReportsError` |
| Actual scrolled Windows-1252 choice and final guarded adoption | `EntryCharsetLegacyAssScrolledChoiceAdoptsFullLiteralContent`; `EditorCharsetAcceptedAssAdoptsOnlyAtPublicationAndPreservesOriginalByteBackup` |
| BOM-less UTF-16LE selection and exact SRT timings | `EntryCharsetBomlessUtf16SrtChoiceUsesExactIndependentContent` |
| Cancelled/accepted Save As, UTF-8 ASS output and exact source backups | `EntryCharsetLegacyAssSaveAsCancelAndUtf8SavePreserveSourceBackup`; `EntryCharsetSrtSaveAsCancelAndAssSavePreserveSourceBackup` |
| Ordinary auto detection/Recent and same-profile startup/edit/save do not remember override | `EntryCharsetOrdinaryAutoDetectAndRecentDoNotInheritOverride`; `EntryCharsetRestartSavedAssEditSaveAndTwoNormalProcessesCompose` |
| Prompt localization without translating encoding data or other prelocalized requests | `CharsetChoiceDialogTranslatesSharedPromptWithoutTranslatingEncodingLabels` |
| Actual existing File menu command inventory and row identity | `EditorMenusUseXmlLeavesAndNativeSharedDocumentCommands` (95 exact mapped commands) |

Other final evidence:

- Directed CTest cycle 1: five targets passed: `gacui_progress_smoke` (15 cases),
  `gacui_media_commands_smoke` (15), `gacui_workspace_smoke` (53),
  `gacui_editor_smoke` (89), `gacui_style_manager_smoke` (5).
- Directed cycle 2: final attribute-only editor-test cleanup rebuilt and passed
  all 89 editor cases. No product change followed the accepted builds.
- Complete C++ `test-aegisub`: 2947 tests ran, 2925 passed and 22 existing optional
  renderer tests skipped; exit 0. One of two allowed full-C++ runs was used.
- Trial and nontrial `AegisubGac` RelWithDebInfo builds passed. All six changed
  C++ translation units received clang-tidy; final new-code
  modernize/performance warning delta is zero. Original candidate diagnostics
  remain retained, not overwritten by the final clean logs.
- Offline checks are explicitly not native acceptance: 54 report corruptions,
  18 content/readiness corruptions, 9 draft/immutable-state variants and 13
  viewport variants were rejected/not-ready; 105 PowerShell files parsed without
  errors. Actual collapsed Controls were rejected and subsequent arranged Controls
  accepted; valid partial non-target edges and offviewport overscan were retained.

### Retained runs and reproduction

All native artifacts are under
`build-gacui-preferences-validation/artifacts/entry-charset/`, in directories
`gacui-entry-persistence-<id>-profile Ω space`:

| Attempt | ID | Original result |
| --- | --- | --- |
| 1 | `a3887715b072430a8a4c38024c38a838` | CTest 8; local fixture shadowed HTTP route; no completed cases |
| 2 | `693932ea66ad430db305e4bd4eec5e63` | CTest 8; unsupported Ctrl+Alt test chord; two cases completed |
| 3 | `cf4d505adb594341839e9266c0573497` | CTest 8; premature old UI draft classification; three cases completed |
| 4 | `d6c68683a0a44080aa179364134485e8` | CTest 8; unarranged viewport snapshot; three cases completed |
| 5 | `60cf976e90284adeb06d2d1376d09f59` | CTest 0; all nine cases, two normal exits and complete UIA lifecycle |

The original three-attempt budget was not reset: the user separately authorized
attempts 4 and 5. Two of four directed cycles and one of two full-C++ runs were
used. The meaningful preimplementation missing-command red remains separate.
Protocol, original CTest/JUnit results, failure stacks, build/tidy logs, limited
binary/result fingerprints and final source-binding receipts are retained in
`build-gacui/artifacts/charset/`. Offline replay evidence is under
`artifacts/charset/`; it does not replace any failed original CTest result.

```powershell
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo `
  -R '^gacui_entry_charset_http_smoke$' --no-tests=error --output-on-failure
```

The accepted runtime is Windows RelWithDebInfo, Automation trial enabled,
isolated inactive desktop, OpenGL, 120 DPI. Native covers explicit ASS/SRT;
SSA is covered by the model/editor component sequence, not a native SSA scene.
No claim is made for every supported charset, a non-English native locale,
the default-profile runtime, concurrent SRT-default mutation, editor destruction
during an active charset modal, or Linux/macOS runtime.
