# GacUI Manager text import

## Historical boundary (2026-10-20)

This topic records the Style Manager's TXT import, not an ordinary subtitle Open
port. At this checkpoint, ordinary `EditorWindow::Open` and
`SubtitleDocument::Load` accepted **ASS/SSA/SRT**; the old ASS/SSA-only
description below was the initial Manager checkpoint. Ordinary TXT/other input,
explicit charset selection, embedded-subtitle input and recovery discovery were
outside this Manager batch, not capabilities supplied by periodic recovery-file
writing or Export. Later delivery is tracked separately in
[ordinary TXT intake](gacui-txt-intake.md),
[SRT input/save behavior](gacui-srt-workflow.md),
[autosave boundaries](gacui-preferences-port.md) and the
[current migration ledger](gacui-migration-ledger.md).

The Manager form, pre-worker decision and focused evidence recorded here remain
implemented. They do not prove Unicode/multicharacter delimiter parsing or the
two parent-teardown intervals explicitly excluded below. This source-only
reconciliation uses the previous Gac parent `d216071aa` plus exp `ee5e16ce8`,
integrated by the companion semantic merge. It adds no parser, input-format
implementation or runtime acceptance; selected merge regressions are separate
evidence, not broader Manager TXT acceptance.

## Manager import contract

Style Manager Import retains its file chooser and background subtitle reader.
A TXT decision first opens Text import options, matching the wx form: Actor
separator, Comment starter, Include blank lines, OK and Cancel. The generated
XML form owns layout and spacing; C++ owns option state and completion.

Defaults come from existing application getters (:, #, false). Empty and
multicharacter strings remain valid. Only OK writes the existing three
Tool/Import/Text keys. Normal AppRuntime shutdown saves them; no immediate
configuration flush is added.

The Manager captures the document revision before showing options, blocks its
editor owner during the modal child, and starts the existing worker only after
accepted settings and native modal closure. Cancel, Escape and window close
never start that worker or offer a styles prompt. Manager teardown closes the
child and expires pending callbacks. A single Manager import is supported.
At the initial Manager checkpoint, ordinary GacUI Open was ASS/SSA; its later SRT
extension is separate from Manager TXT import. The only supported GacUI UI mutation
of the three options is the pre-worker form, so this port adds no shared parser
snapshot or generic import service.

## Repeatable HTTP E2E

Enable AEGISUB_GACUI_AUTOMATION_TRIAL, build gacui-text-import-http-smoke, and
run the gacui_text_import_http_smoke CTest from the repository root using the
existing build-gacui directory and RelWithDebInfo configuration.

The dedicated runner uses the existing isolated inactive-desktop helper,
5-second HTTP/state deadlines and 90-second process-tree supervision.
Only the SDK FakeDialogService is substituted: the override records the
actual SDK file window/model and delegates creation unchanged. The driver
types a relative TXT filename and makes the actual Open/Cancel decision over
HTTP; it does not fake the application file-service return.

The source combines named speakers, speaker continuation, a comment and a
blank line. The ASS destination has Unicode, an override, hard line break,
comment, timing/layer/actor/effect/margins and untouched events.

Coverage:
- Actual SDK file Cancel and edited UTF-8 options Cancel preserve settings,
  complete styles/events/history and do not offer import styles.
- Empty fields, Escape, title-bar close and Manager close/reopen.
- Default and dedicated TXT catalog style offers; selected TXT style import
  is one transaction under accepted ASCII |, ! and Include blank lines.
- Fixture-owner buttons call SubtitleDocument Undo/Redo directly and compare
  full original events and independently specified complete style arrays.
  This is document-history coverage, not the production EditorWindow dispatcher.
- Accepted settings survive reopen and runtime-shutdown config persistence.
- An independent actual TXT reader observation checks actor persistence,
  comments and included blank events under the accepted ASCII settings.

Artifacts include result.json, supervisor.json, HTTP request/response logs,
versioned actual-state JSON, parser-result.json, final.ass, manager.bmp, explicit
TXT options/draft BMPs, input/file-request lifecycle traces and
isolated profile config. Style copying alone does not prove event parsing;
the independent reader observation supplies that separate evidence. It is a
second reader invocation after the UI session, not observation of the Manager
worker's parsed event list. It covers only accepted ASCII | / ! with blank=true.

Observation is passive: cached minimum/client bounds and actual target geometry
are read after natural layout, with bounded 16 ms state polling. No forced
layout, task flush or screenshot is used to make layout readiness pass.

Manager parent teardown while the TXT child is still open, and teardown in the
native-closed/pending-completion interval, are not exercised by this trial.
Those precise lifecycle behavior cases remain unverified; ordinary child
Cancel/X followed by Manager close/reopen is not equivalent coverage.

## Limits and origin

The shared parser's complete-separator consumption fix and direct-reader
evidence are recorded in [ordinary TXT intake](gacui-txt-intake.md#shared-actor-separator-repair).
That repair also reaches Manager import through the shared parser. The UTF-8
and empty-value UI round trips recorded here are still not multicharacter GUI
acceptance. The wx cancellation-empty-file wrapper bug is not changed.

The GacUI Manager previously rejected TXT after file selection; that missing
host capability originated in 1eb77f4d46e906088c09bc71a562b8a23dddc574, the
initial modeless Manager port.

## Recorded integration acceptance (historical)

The following records the original integration's actual build and runtime
evidence, not fresh verification of the companion exp merge. Later implementation
status is reconciled above; the retained failures and unverified limits are not
retroactively turned into passes.

The normal RelWithDebInfo App and TXT HTTP target build. Five related native
suites and four existing Color/Style/Font/Manager HTTP regressions passed.
The rebuilt complete C++ target and fresh 180-second private-desktop gate
reported 2825 cases, 2789 passes, 36 existing skips and no failures/errors.
Separate-database clang-tidy ran for the changed Manager/controller/fixture;
the fixture's new raw-string warning was corrected, and no own new
modernize/performance warnings remain in those runs.

The registered normal-speed TXT HTTP scenario now passes with normal exit.
Windows Application Error records and a matching crash dump identified the
previous picker cancellation/reopen access violations as SDK direct VM callbacks
outliving finalized FilePicker controls, not TXT settings or parser failures.
The separately documented runtime adaptation binds only those callbacks to
first Finalize; no production TXT or shared-parser workaround was added.

Fresh explicit TXT pixels exposed mixed form/footer column tracks stretching
OK. XML now separates their easy-layout owners; independent generation and
normal App/fixture build pass. Root reviewed final default and UTF-8 draft BMPs:
equal footer buttons, aligned fields and right-aligned blank-line checkbox.
The final result, supervisor, parser/config observations, seven actual SDK file
request entries/returns and strict JSON validation are retained under
build-gacui/artifacts/gacui-automation-txt-http-e7e9e97d2e4f49579c9520f3b29dc3b4.
The raw JSON gate parsed 66 JSON files, 154 request records, 77 Controls responses
and 41 input/lifecycle trace records, rejecting duplicate keys/nonfinite values.
