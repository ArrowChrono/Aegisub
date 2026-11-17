# Ordinary TXT document intake (FILE-02)

## Selected batch and scope

This batch connects ordinary TXT import through the existing editor replacement
owner for Open, Subtitle Recent and one startup filename. It reuses the existing
text import options dialog and reader; it does not add explicit charset selection,
MicroDVD FPS, Matroska extraction, recovery discovery, native drop or multiple
documents. TXT remains an import/export format, not a lossless in-place Save
format: ordinary editing must use the existing explicit ASS Save As boundary.

## Options, cancellation and publication

The existing dirty decision precedes TXT options. Choosing No grants permission
to replace, but does not discard the old owner immediately; cancelling options
therefore keeps its document, timing draft, history, caret, selection and MRU.
Choosing Yes is an intentional Save before options and is not rolled back by a
later options cancellation. The options dialog updates its three shared defaults
in memory only when accepted; cancellation does not accept edited controls.
Shared Options keeps its existing normal-shutdown disk-flush boundary. A
successful import is not a promise that these settings are already on disk
before shutdown.

The editor owns the options dialog through open and deferred-completion pending.
Both intervals block competing commands and close. Accepted completion checks
lifetime and the original revision/path, then starts the existing loader in that
same callback without a second dirty prompt or main-queue hop. Cancellation never
starts a reader or adopts an empty document. Valid empty TXT input is distinct
from cancellation. Errors and cancelled workers retain the existing owner; only
successful adoption promotes the accepted path into MRU.

## Complete per-operation configuration snapshot

TXT reads actor separator, comment prefix and blank-line policy, but also default
resolution and the selected TXT style catalog's contents. Capture all of them on
the owning/UI thread using the existing default-file initializer to construct an
owned, dialogue-free AssFile seed. The explicit reader parses from that seed and
value settings without consulting mutable app configuration or catalog files.
The existing virtual reader wrapper captures settings and delegates to the same
parser; no duplicated parser, global override or generic input queue is added.

Ordinary loader Start captures the complete snapshot before spawning its worker;
external TXT reload captures the current settings for that new operation. It does
not promise to reuse the original import settings forever. Style Manager TXT
import uses the same snapshot before its worker; non-TXT readers retain their
existing behavior. The adopted subtitle document remains independent from later
configuration/catalog changes.

## Shared actor-separator repair

Shared fix `5947ebd4016fe3fca33519178aece359168ef2e6` consumes
`pos + separator.size()` after locating an actor separator. The matcher returns
a byte offset and the input/separator are UTF-8 byte strings, so the full byte
length must be removed. The inherited `pos + 1` behavior (`5199923a66`) left
multicharacter suffixes or orphan UTF-8 continuation bytes in the body.

The fix was implemented and verified in the exp workspace before integration.
Gac keeps its complete `TXTImportSettings` snapshot, owned initial-file seed
and per-line cancellation check; only consumption length changes in the same
parser used by the virtual wrapper and worker-facing explicit-settings entry.
No caller workaround, second parser or mutable worker configuration is added.

The nine imported direct-reader cases use literal Actor/Text/Comment oracles
for one-byte compatibility, complete multicharacter/multibyte delimiters,
unchanged no-match/indented rows, Actor inheritance, comment priority, disabled
splitting and a delimiter at end-of-line. The source fix's paired red/green
evidence is retained in its exp-workspace
`build-dir/artifacts/txt-actor-e84ab8/`; Gac integration evidence is under
`build-gacui/artifacts/txt-actor-integration-20261117/`.

### Integration verification (2026-11-17)

Windows x64 / VS18 MSVC / `RelWithDebInfo`, with GacUI Release 1.5.2.0:

| Check | Actual result |
| --- | --- |
| Real `AegisubGac` entry | Recompiled the shared TXT parser and linked successfully, exit 0. |
| `subtitle_format_txt.*` | Nine direct cases passed, none failed/skipped; the separate CTest data-setup fixture also passed. Imported test bytes match the source fix. |
| Full `test-aegisub` in the separate wx-enabled unit build | 3260 reported, 3208 passed, 52 skipped, zero failures; the XML includes all nine TXT cases. Skipped optional provider/platform cases are not passes. |
| Formatting and `clang-tidy` | New test file and changed parser line passed formatting checks. Both translation units passed analysis using a separately generated database; no new changed-range modernize/performance diagnostics. |

The exp-workspace old-parser red/green pair remains source-revision evidence;
it is not claimed as another paired experiment on the Gac snapshot wrapper.
The historical GUI acceptance below used single-byte actor separators or
disabled splitting. It is not retroactive Unicode/multicharacter GUI evidence;
this integration authorizes no new GUI run or budget reset.

## Acceptance protocol

Tests precede the corresponding implementation. The existing-API model witness
was built on the unchanged product, then failed because TXT was rejected by the
Gac extension gate; its raw result remains retained. A null-config test-harness
assumption was caught and corrected before that runtime red, not hidden as a
product failure. TXT native verification initially has a predeclared maximum of three
actual complete scene attempts, with no removed cases, reset counters or timeout
relaxation. Startup closeout is separately limited to the single run requested
by the user, which passed before this implementation.

All raw outcomes are retained. All artifacts
are under `build-gacui/artifacts/txt` and the corresponding test run directories;
no machine-specific source paths belong in the repository record.

## Retained failures and test-boundary corrections

No failure was removed or overwritten. The baseline red and all directed/native
CTest logs, exits and JUnit files are retained in the artifact root above.

| Run | Actual outcome and owning cause |
| --- | --- |
| Baseline red, `3cf404c386984de0be37b8e9f15eba3d` | Editor CTest exit 8 at the unchanged TXT extension gate, after the scoped test-config preflight correction. |
| Directed 1, `c35e99307325407d853c61c04de77b71` | TXT parsed, then the ASS reread oracle trimmed trailing spaces. Exact binary event-line validation replaces that normalizing rereader for the serialization claim; parse expectations remain independent. |
| Directed 2, `f748f4e404174bf2908c5f2679c3b45e` | Catalog fixture mutated public fields without `AssStyle::UpdateData()` before serializing its cached entry. Both fixture saves now update that cache; strict resolution, font and margins remain unchanged. |
| Directed 3, `c31e4900eac949c1aad04db85ce12986` | All three TXT model cases passed; the active UI fixture lacked unrelated real-grid options. It now layers the application's embedded common/platform defaults with explicit TXT fixture settings. |
| Directed 4, `17a3a45f90664219b1d04801760077db` | Editor process exceeded its finite deadline. A bounded CDB observation proved the original stored assertion was an exact-one-close-callback assumption: the queue actually contained focus notification, modal completion and another focus notification. The modal owner rejected failure-path close, masking the assertion as a timeout. The retained dump and named thunk types distinguish this from an unproven product hang. |
| Directed 5, `d8a4ec89284442c5a382ddd54a096da8` | TXT cancellation and adoption passed, then restoring ASS crashed in `BackupLoadedSubtitles` while copying the absent test `config::path`. CDB captured the actual AV stack: loading complete defaults enabled backups without supplying their Path owner. The fixture now owns/restores an isolated Path too; backups remain enabled and no production guard was added. |
| Native 1, `91f2d8d353b94d4db2b458b2136194da` | No completed case; a malformed target was reported as clipping without adequate target evidence. |
| Native 2, `3acd361ec79e4ed3a804a138d636fed0` | Instrumented evidence proved actor/comment targets were strings rather than Controls objects: a typed parameter/local name collision coerced target objects. Actual native client and other targets were correctly contained. Distinct local names and explicit target-shape assertions fix the test, without geometry tolerances or product layout changes. |
| Native 3, `7e0eaf02a0064db180fb5f21f12680eb` | Dirty-owner cancellation and independent complete primary parse passed; an immediate disk-options assertion incorrectly preceded normal shutdown. Live accepted settings and shutdown persistence are now checked at their actual boundaries. |
| Native 4, `5f223698943a4e36ac7f509f6216150a` | Five first-process cases, normal exit and all three changed persisted settings passed. The startup-pending helper incorrectly required enabled Recent routes while the options modal intentionally blocked them. Pending assertions now require exact disabled routes and unchanged live/disk MRU; postmodal checks still require enabled routes. |
| Native 5, `ea4b5b5316f041e38ace2b15fbc39977` | Six cases and two normal exits passed. The third process was resized from logical 1280 by 800 to 1920 by 1000, then evidence incorrectly reused the pre-resize Controls tree. Actual GPU/native dimensions were correct. A fresh same-window observation now verifies exact dimensions, content and MRU before capture and input. |

The first CDB collector hit its bounded deadline without a usable dump; the
second used non-invasive attachment and local symbols and retained the dump and
original assertion. The later AV debugger launch retained its first-chance stack;
its dump command failed path escaping, so no crash dump is claimed. A
generated-header include-path compile failure and one
invalid CMake command flag were also retained as tooling failures; neither is a
runtime result. The initial core clang-tidy attempt lacked the dedicated analysis
PCH; its explicit no-PCH rerun completed successfully.

The initial three complete TXT native attempts were exhausted before three
separately authorized single-run extensions. This is a total ceiling of six,
not a reset budget. Original failed CTest outcomes remain failed even after
correcting their test assumptions. Production code was unchanged throughout
these post-implementation test repairs.

## Final integrated acceptance

The final authorized `gacui_entry_txt_http_smoke` CTest passed in 36.53 seconds
(exit 0), run `4c428532717a4250b1460888bf524793`. Its worker and supervisor both
passed; all eight exact cases completed in order, with three distinct normal
application exits and one drained, normal, zero-exit UIA client serving exactly
two native dirty decisions. Both startup processes retired exactly two script
initialization modals, then stopped at enabled owned TXT options over the
same disabled, empty main window before adoption. JUnit records one passed test.

The same profile covers ordinary Open Cancel/accept, cancellable ASS conversion,
actual Recent Cancel/alternate accept, changed settings across normal shutdown,
startup Cancel with ASS recovery, and startup accept/edit/conversion. All three
persisted settings differ from the seed (`|`, `//`, true to `:`, `#`, false).
Primary and alternate parses have independent complete 12- and 11-row oracles,
including multilingual text, actor carry, comment prefixes, blank-line policy,
zero exact timing and unchanged original TXT bytes. Cancellation checks compare
complete configuration bytes, not just the three import keys.

The three spawn receipts bind this run to the same trial executable SHA-256
`3B031BDAB22E385616071F31503957E29C1569B7D3654D1C575AA6547D328210`.
`production.patch` and `production-final.patch` match: later test repairs did not
change the production sources validated by the retained builds. The final
acceptance receipt is `build-gacui/artifacts/txt/acceptance.json`.

Final directed CTest (`directed-6`) passed all three targets:
`gacui_workspace_smoke` (31.57 seconds), `gacui_editor_smoke` (5.23 seconds),
and `gacui_style_manager_smoke` (5.83 seconds). The editor report contains all
53 exact expected passes, including these six TXT behaviors:

| Requirement | Exact behavioral evidence |
| --- | --- |
| Import is conversion-only; source and exact saved events are preserved | `ModelTxtImportRequiresExplicitAssSaveAs` |
| Complete settings/default resolution/catalog contents are owned across reuse and independent documents | `ModelTxtSnapshotOwnsDefaultsAndCatalogAcrossReaderReuse` |
| Disabled separators, whitespace-only text and accepted empty files differ from cancellation | `ModelTxtEmptySettingsAndEmptyFilePreserveImportContract` |
| Dirty draft/history/caret/MRU/options remain unchanged through cancellation | `EditorTxtOptionsCancelPreservesDirtyDraftHistoryCaretMruAndConfig` |
| Accepted settings are captured before worker publication; old owner remains until adoption | `EditorTxtAcceptedOptionsPublishSnapshotOnlyAfterWorkerAdoption` |
| Save commits pending fields through explicit ASS conversion and preserves original TXT | `EditorTxtSaveCommitsDraftThroughExplicitAssConversion` |

The existing Style Manager composition case
`StyleManagerImportAndClipboardUseOwnedChoicesAndOneTransaction` also passed;
its shared TXT worker now uses the same owned settings path.

Trial and nontrial `AegisubGac` builds passed. The full C++ `test-aegisub` target
actually executed 2,947 tests: 2,925 passed and 22 skipped. All six changed C++
translation units completed separate `build-tidy` analysis; the final exact-file,
changed-line summary has zero new modernize or efficiency-family diagnostics.
Existing diagnostics and the earlier analysis-PCH failure remain retained.
Primary visual review of the startup options and final ASS screen confirmed the
usable controls, complete 11-row grid, multilingual text and ASS precision;
semantic/disk receipts, not pixels alone, establish full content.

## Coverage limits and next boundaries

Runtime certification is Windows x64 RelWithDebInfo trial, English profile,
120-DPI native configuration. Nontrial is build-only; other platforms, alternate
DPI configurations and explicit legacy charset selection are not runtime-certified.
External TXT reload's current-settings policy is source-reviewed, not a dedicated
native reload scenario. Accepted empty TXT and complete catalog snapshot reuse
are component-tested, not additional full-process scenes. Stale-request lifetime
and revision gates are source-reviewed; there is no adversarial native injection
claim. Existing worker-error/cancellation owner tests passed, but no new native
TXT-specific I/O failure injection is claimed.

The inherited multi-character actor-separator defect remains open. MicroDVD FPS,
Matroska track extraction, explicit charset/video input, recovery discovery,
native file drop and multiple-document ownership remain separate FILE-02/03/04/06
work. This TXT batch does not certify or implement them. Original failed runs
remain failures; the final clean run does not erase them or establish absence of
all concurrency/lifetime defects.
