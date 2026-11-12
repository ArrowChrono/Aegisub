# Startup subtitle filename intake (FILE-06)

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

> Historical batch record. The single-positional startup restriction and
> subtitle-only drop scope below are superseded by the current
> [single-project aggregation contract](gacui-project-input.md). Retained original
> failures and acceptance remain evidence for their original source version.

## Selected input batch and remaining inventory

This batch selects one positional startup subtitle filename for the Gac single
workspace. Native drop and multiple input lists remain separate consumers, not
silent extensions of this contract. FILE-02 TXT still needs import options,
MicroDVD needs FPS/cancellation choices, and Matroska needs track selection and
a runner. FILE-03 explicit charset/video and FILE-04 autosave discovery/version
selection remain missing. TTXT/Recent are delivered; writing backup/recovery
copies is not a recovery picker. wx already has startup and native-drop paths;
these are missing Gac consumers, not globally absent project capabilities.

## Argument and ownership contract

A single nonempty filename may occur before or after the existing profile/trial
options. `--` ends option parsing, permitting a dash-leading filename; all later
tokens are positional. No filename, including a final `--` alone, preserves the
existing empty-workspace startup. Multiple filenames, unknown options and invalid
existing option values are explicit syntax errors (stderr and exit 2 before
profile/UI creation), rather than guessed destinations or multiple documents.

The filename is copied and made absolute at argument parsing, relative to the
invocation working directory before runtime/profile/dialog activity. Resolution
is lexical, not canonical and not an existence check. File absence, unsupported
format and parse errors are normal document-load failures in an otherwise usable
workspace; they are not CLI syntax errors. Existing reader/encoding restrictions
remain unchanged.

Workspace owns the pending filename through initialization. Its initialization
callback is a real completion boundary: autoload and document script stages must
return before the same callback transfers the path once to `Editor::OpenPath`.
Native acceptance distinguishes two initialization progress modals from the third
document-adoption script modal on successful startup. Failed input has only the
two initialization stages, followed by its owned native load-error notification.
Posting another main-queue task is insufficient, because native modal loops may
re-enter queue draining before an earlier task returns. Pending input blocks
competing editor/Recent input through the existing command guard, then an adjacent
exchange-and-open transfers ownership without a message-pump gap. There is no
new loader, generic input queue, timer retry or speculative adoption.

The existing editor path owns dirty/save decisions, detached parsing, cancellation,
Backup/Adopt, accepted MRU and error notification. Initialization failure continues
its existing report-and-recover behavior; it does not silently discard the startup
intent. Deferred report-error return is not a notification-completion fence; the
notification owner remains responsible for native modal delivery. Successful close
cancels a still-pending startup intent, and workspace destruction invalidates queued
callbacks. A new WindowOpened is not a new editor lifetime or a reason to replay.

## Lineage and scope

The profile/trial-only Gac argument parser originates in `6134f79ce7`; shared Gac
staging/adoption is from `4d97e00c3` and `65ae9211fe`, with accepted copied-path
Recent behavior in `f4ff5683e`. wx ordinary launch files flow through
`ParseAppLaunchPlan` and `Project::LoadList`; wx drop has batch/media/secondary
subtitle semantics that this single-file Gac startup batch does not copy.

## Acceptance protocol

Tests are authored before the corresponding implementation. A preimplementation
native scene is intentionally executed against the old parser; its failure and
all later failures remain retained. The declared budget is at most three actual
startup native scene attempts including that red run. All three were retained;
after the third exposed a native button-ID assumption, the user explicitly
authorized one additional complete attempt and, after its separate zero-HWND
test defect was diagnosed, one final complete attempt (maximum five total), with no
unbounded retry or reset of successful cases. Worker/supervisor/CTest limits remain 600/610/625
seconds. Require exact safe case IDs, actual argument receipts, owned process
identities, typed normal exits and precise native error readiness distinct from
input-ready geometry. The actual results and limitations follow.

## Retained execution history

All attempts used the existing Windows x64 RelWithDebInfo trial configuration;
worker/supervisor/CTest limits were unchanged. The initial three-attempt budget
was exhausted, then the user explicitly authorized a fourth full attempt and,
after its separate helper-binding defect was diagnosed, a fifth. No case was removed and no successful-case counter was reset.

| Attempt | Actual result and interpretation |
| --- | --- |
| Native 1, baseline | Failed at `two-files`: the old parser returned `Unknown command-line argument`, not the new explicit multiple-file diagnostic. The first eleven existing CLI rejection probes passed. No GUI startup/adoption was reached; this is diagnostic-contract red evidence only. |
| Native 2, implemented | Fifteen CLI probes and five workflow cases passed; the first two application processes closed normally. Missing-file native readiness was correct, but the harness issued Controls HTTP while the native load-error MessageBox was still open. The existing three-second request timeout failed. Fixed the test's notification/service boundary, not the product or timeout. |
| Native 3 | Again reached five cases and two normal exits. The harness required child button ID 1, but the retained native inventory showed the sole localized OK direct-child button has ID 2 on this configuration. No prompt input or UIA request was issued. Corrected the exact observed native button set while retaining full message, native/UIA counterpart and ownership checks. |
| Native 4, separately authorized | The complete missing-file UIA message, exact button acknowledgement and same restored enabled main were proved. The scene then called Resize before its helper had bound the actual main window; `SetWindowPos` received the helper's zero cached HWND. Fixed only the test sequence: first post-ack Controls binds and verifies the original owner, then Resize. |
| Native 5, separately authorized | The native worker passed all eight ordered cases, fifteen CLI probes, four normal application exits and one three-request normal UIA lifecycle. Raw CTest still exited 8 because its generic report validator expected two launches before its stronger startup-specific exact-four check. Corrected only that expectation and replayed all 24 final supervisor validation statements against the unchanged result and native/spawn receipts: exit 0. No sixth native run; the original CTest failure remains retained. |

For a startup load error, native readiness is deliberately not HTTP readiness:
the test first acknowledges the actual owned prompt using its native receipt,
then resumes fresh HTTP observations and proves the same empty workspace and
precise MRU state. It does not fabricate a pre-prompt grid/document observation.
The OK child-control ID is an observed Windows configuration detail, not inferred
from the Gac DisplayOK enum or generalized to other operating systems.

Raw run artifacts, console logs, source patch, key fingerprints and the
acceptance receipt are under `build-gacui/artifacts/startup`; per-process scenes
are under `build-gacui-preferences-validation/artifacts/entry-startup`. Both failed
and accepted attempts remain available. Source-discovery/command syntax errors
are separately retained in `tooling-failures.txt`; they are not product failures.

## Accepted behavior and verification scope

The final native scene is `gacui_entry_startup_http_smoke`, worker run
`c5b31f435d6a42d0bd9fd3d642668160`. Its worker exit is zero; the corrected
supervisor validator was replayed offline with explicit workflow selection,
unchanged result SHA and all actual four spawn/native receipts. This is **native
worker pass plus offline report-validator pass**, not a claim that the original
CTest invocation was green. The reproducible replay is
`build-gacui/artifacts/startup/revalidate-native-5.ps1` and its receipt is
`native-5-report-replay.json` in the same directory.

| Requirement | Evidence |
| --- | --- |
| Syntax rejection before profile/window; owned exit/stderr/drain | `EntryStartupCliSyntaxRejectsBeforeProfileOrWindow`: all fifteen exact probes |
| Relative Unicode ASS before options; complete 64-row source | `EntryStartupRelativeUnicodeAssBeforeOptionsAdoptsCompleteSource` |
| Tag simplify, body/timing edits, folded metadata and full saved content | `EntryStartupEditTagsTimingSaveRetainsCompleteFoldedAss` |
| `--`, dash-leading UTF-16 TTXT and Exact timing without picker | `EntryStartupTerminatorDashUtf16TtxtAdoptsWithoutPicker` |
| Persisted profile and actual Recent reopening of the previous saved ASS | `EntryStartupSameProfileRecentReopensSavedAss` |
| Missing startup: same empty owner, precise MRU prune and ordinary SRT recovery | `EntryStartupMissingFilePrunesOnlyAttemptedMruAndRecoversSrt` |
| Malformed startup: native parse error, empty owner/MRU retained, ASS recovery | `EntryStartupMalformedFileRetainsEmptyOwnerAndRecoversAss` |
| Recovery, multi-selection, pin/caret, pending timing, dirty Cancel and disk Save | `EntryStartupRecoveryDirtyCancelAndSaveComposeAcrossFourProcesses` |
| Pending intent rejects competing Open/direct path/Recent; pre-show destruction | `WorkspacePendingStartupRejectsCompetingInputsAndPreShowDestruction` in `gacui_workspace_smoke`: all 53 reported cases passed; supervisor worker exit 0, no timeout |

Trial application and workspace targets and the nontrial application built in
their existing RelWithDebInfo configurations. The full `test-aegisub` target
executed 2,947 tests: 2,925 passed and 22 skipped. The predecessor
`gacui_entry_ttxt_http_smoke` CTest passed on the integrated binary (29.88 seconds),
including its existing no-filename startup and default two-modal path.
Changed-line formatting and separate `build-tidy` analysis completed for all
three changed C++ translation units; no modernize-/performance-family diagnostics
were found on changed lines. Existing other diagnostics remain in the logs.
Primary visual review of the final TTXT and recovery/save screenshots confirmed
the filename, Exact/ASS fields, complete visible grid, retained selection and
usable editor; semantic and disk receipts, not screenshots alone, prove content.

Actual runtime coverage is Windows x64 RelWithDebInfo trial, English application
profile on this Windows native-dialog configuration. Nontrial is built, not
runtime-certified; other operating systems, DPI variants, script-initialization
failure, nested-input injection and accepted close while initialization is
actively modal were not dynamically exercised. Their ownership paths received
source review; pre-show destruction is the executed lifetime witness. A bare
final `--` and filesystem absolute-resolution errors are source-reviewed branches,
not additional native scenarios. No claim is made that these unexecuted paths
were empirically proved, or that startup provides native drop, multiple documents,
explicit charset/video extraction, TXT/MicroDVD/Matroska choices or recovery
file discovery.

## Subsequent clean CTest closeout

Before the next TXT implementation, the single newly authorized complete
`gacui_entry_startup_http_smoke` run on source `6c152ae8e` passed (42.87 seconds,
CTest exit 0). Its worker, supervisor and exact report checks completed together;
this closes the earlier raw-CTest acceptance gap without rewriting its five-run
history. This is pre-TXT evidence, not post-TXT integrated certification.
The run ID is `a36c81bc212045848f32c62fabda02cb`; the CTest log/JUnit and receipt
are in `build-gacui/artifacts/txt/startup-closeout.*`.
