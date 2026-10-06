# Manager HTTP automation trial

The independently repeatable first milestone verifies the real
StyleManagerDialog transfer/collision boundary. The representative full scenario
is also implemented and passed a fresh real-HTTP run against corrected frozen
production inputs, followed by an independent pilot regression. The first full
run's production owner Undo state defect and subsequent fixture-wiring failure
remain preserved as failures. The normal CMake target subsequently passed both
registered Manager scenes and the existing Color HTTP/direct and Style HTTP
regressions. The existing color/style scenarios retain their defaults and
behavior; HTTP remains opt-in and is not started by the ordinary application.

With the normal opt-in GacUI automation smoke configuration, build
`gacui-manager-windows-automation-smoke`, then run from the repository root:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-manager-windows-automation-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Scenario manager -DecisionProbe `
  -Transport http -Port 8888
```

## Deliberate service boundary

The production Manager constructor uses the production InteractionSink. On
Windows that sink normally calls the native DialogService ShowMessageBox, which
is not a GacUI control-tree surface. Only this fixture installs a mandatory
owned SDK FakeDialogService, in an extra plugin depending on the existing
automation fixture plugin. Load does not request service getters. GuiMain checks
dialog, automation, and process-local clipboard identity after Utilities.

The SDK creates its existing GacUI MessageBoxWindow from the real request view
model. The fixture observes its window, title, text and actual buttons; it does
not supply decision answers or call a view-model action. The HTTP driver reads
the actual control tree and sends native button IO. This is explicitly a test
native-service substitution, not Win32 native-message-box acceptance.

The pilot loads the repository Unicode ASS copy and prepares independent
private storage before any tested input. Its current Default style is 24 points,
while the private catalog Default definition is 36 points. Setup explicitly checks
the actual current style name and 24-point size against independent constants,
publishes both observed baseline sizes, and saves `pilot-baseline.json`; a changed
repository fixture cannot silently turn this into an equal-definition collision.
Through the production
EditorWindow.OpenStyleManager entry, the driver opens a modeless Manager, selects
the actual current list row, and transfers it to storage. The production collision
path enters a synchronous SDK MessageBox. HTTP Controls must remain answerable
inside that modal loop, and the driver must choose the actual No button through
WindowsAutomationService IO. Complete current/storage definitions, dialogue IDs
and serialization, revision, undo/redo availability and clean checkpoint must
remain unchanged. Freshly loaded redo availability is independently expected to
be false and is checked initially, while the question is open, after No, and at
fixture completion.
The Manager then closes and the owner exits normally.

## Observation and lifetime constraints

This fixture uses an owned INativeControllerListener GlobalTimer observer rather
than the color/style delayed-tick dispatcher. The unadapted upstream release
SharedAsyncService removes due delay callbacks into an outer execution snapshot
before executing IO tasks; a synchronous modal wait can strand that snapshot on
its outer stack. This repository's `cmake/GacuiAsyncDelay.cmake` does not compile
that upstream implementation unchanged: its fingerprint-checked local copy keeps
unstarted delays pending and claims each immediately before dispatch, allowing
nested modal loops to execute them. The upstream risk is not a claim about the
actual adapted binary. This pilot independently verifies HTTP and native-heartbeat
observation in the real synchronous modal loop; validation must identify the
compiled adapted source and library inputs as well as upstream sources.

MessageBox action geometry is withheld until the actual native client size meets
`nativeWindow->Convert(cachedMinimumDIP)`, the SDK's native setter contract. Both
the DIP client/minimum and native client/converted minimum are recorded. Comparing
the DIP round-trip values directly is not equivalent: at 120 DPI the observed
minimum 658×145 DIP converts to 822×181 native pixels and reads back as 657×144
DIP. The pilot records the native transition from 300×150 to 822×181 before
offering the actual No target. This uses the real native sizing boundary, not a
hand-written one-DIP tolerance or a stability delay. Tree bounds remain exact.

The heartbeat observes real state and layout only. It does not execute an owned
IO barrier, flush application jobs, or call CaptureWindow. A single-layer
in-observation guard prevents recursion. Observation uses the existing immutable
numbered-snapshot publisher; requests and waits still have five-second deadlines
within the ninety-second supervisor limit. The observer is stopped before child
cleanup and uninstalled while its object and controller remain alive.

An active synchronous MessageBox request means its Manager call stack has not
returned. The fixture must not destroy that Manager in such a state. This initial
pilot treats an unrecoverable observation/owner-close failure during a request as
a recorded, bounded failed process rather than silently returning success or
destroying live call-stack state. Successful exit requires one real SDK No result,
the request's return, unchanged independent data, and actual process exit.

The pilot retains raw Controls replies, IO trace, immutable observed state,
final state summary and result files. The original pilot made no bitmap claim.
The optional Manager explicit F10 capture hook below has since been exercised;
only a real HTTP key event may trigger it, and no next mutation may be sent before
capture completion. Failure to capture must not weaken the modal Controls/No
boundary test or cause a production change.

HTTP is test-only, unauthenticated and restricted to the already usable localhost
fixture prefix. No URLACL, permissions, firewall, real clipboard, global input,
or interactive desktop changes are made. Do not expose it beside untrusted local
processes. No direct-service fallback counts as HTTP success. Experimental imports
must record the actual frozen production/resource/library identities, including
the normal `runtimes/ass.dll` layout, before validation.

## Recorded pilot execution

The frozen-input experiment completed the modal boundary with twelve real HTTP
requests (six Controls and six IO), a real SDK No result, normal process exit 0,
and unchanged independent current/storage definitions, event IDs/serialization,
revision, undo/redo availability and clean checkpoint. The run retains raw
Controls, command responses, immutable state transitions and result files. This
is pilot evidence only, not the full Manager scenario or screenshot acceptance.

The first failed run captured pre-autofit No-button bounds; the later Controls
reply correctly reported the fitted geometry, so the strict mapping check failed
before any No IO. A direct DIP client/minimum gate also failed because of the
SDK native conversion round trip. Those failed artifacts and their source/binary
versions remain separate. Native-sized readiness then allowed actual Controls and
No completion; a final ordinary runner correction used the actual tree MainWindow
title instead of a fixture caption changed by production EditorWindow. No bounds
assertion or timeout was relaxed.

Accepted production/resource sources were integrated at `eb881a9f1`, while the
producer built the byte-identical frozen XML candidate on `9fdcf89a1` before that
clean integration. Actual library/object/runtime hashes identify the imported
binary inputs. The accepted source commit is not a claim that those binaries'
generated version string contains that commit. No SDK/core rebuild was performed
solely to change version metadata.


## Representative full scenario

Omit `-DecisionProbe` for the full scenario. The runner adds an explicit HTTP Spare
28-point style to the copied Unicode ASS **before** document loading. It does not
commit a fixture setup edit into document history. The private Default catalog
contains independently specified full Default36 and HTTP Spare42 definitions.
The driver compares complete serialized definitions and order against literal
expected arrays, not values inferred from a tested mutation. It retains the six
loaded event IDs and full Unicode event serialization across every checkpoint.

The sequence opens through production EditorWindow.OpenStyleManager, checks its
same-open-instance singleton behavior, cancels a populated New catalog prompt,
creates HTTP Review, switches catalogs, then transfers noncontiguous current rows
0 and 2 to Review. Only storage changes. Default storage rows 0 and 1 then produce
two real SDK collision questions: Default No, HTTP Spare Yes. Only Spare's full
current definition changes. Actual owner HTTP Undo must return the complete clean
baseline in one step, and Redo must restore the transfer. Top, owner Undo and owner
Redo must maintain the modeless Manager and refresh its observed list order.

Nested current Edit changes the independently expected Spare42 draft to 99,
while Manager and owner are blocked. Cancel must leave all complete document,
catalog, event and history data unchanged. Manager closes until the production
EditorWindow has released it, then reopens through that same production entry;
this is not Show on a closed fixture-owned Manager. Catalog selection, both
catalogs and all definitions must persist. The dirty owner finally receives real
HTTP Exit, exposes the production Save/Discard SDK MessageBox, and receives real
HTTP No. The final fixture asserts three SDK requests returned and preserved
complete data/history before reporting normal process exit. The clean pilot
retains its independent one-collision/no-discard shutdown path.

The initial full run reached both catalog operations, noncontiguous storage
transfer and the complete two-collision transfer oracle. Its owner Undo native
click returned Queued but the production button remained disabled although the
document had undo history. The five-second observation deadline failed. No extra
row selection, forced command refresh, direct Undo, retry or assertion weakening
was used. This failure does not validate any later full-scenario steps.

## Optional explicit dialog capture trial

`-CaptureDialogs` enables a separate explicit F10 capture attempt for each actual
SDK MessageBox reached by the selected scenario. The fresh full run captured
both collision dialogs and the final Save/Discard dialog through this hook; an
independent pilot run captured its one collision dialog. These are owned SDK
dialog captures, not acceptance of the complete Manager window layout.

The SDK-created message window owns a dedicated key-up handler. Only the actual
HTTP `!KeyPress:F10` gesture can reach it in these scenarios; it captures the owned
window through the existing CaptureWindow helper and publishes completion or an
error. The driver sends F10 only after the preceding state/Controls boundary,
then sends **no additional Controls or IO** until the capture's completion is
observed. The handler runs on the final key-up event of that single F10 command;
there is no subsequent mutating command queued by the driver. It does not attach
capture work from the heartbeat or perform capture while inspecting state.
CaptureWindow's owned-task barriers and render-timer invocation remain confined
to that explicit handler. A capture error or a five-second missing completion is
a bounded failed capture trial, not a reason to change production code or relax
the behavioral scenario. Successful bitmap generation still requires visual
inspection before any screenshot acceptance claim.


## Fresh corrected-input trial evidence

The final representative run issued 58 actual HTTP Controls requests and 58 IO
requests. Every IO reply was Queued; the maximum request time was 130.152 ms.
Worker elapsed time was 6793.5 ms and the supervisor completed in 8035.5 ms, with
actual child exit 0 and normal exit true. The independent pilot regression issued
7 Controls and 7 IO requests, with a 79.5154 ms maximum and 2286.7 ms supervisor
elapsed time. Both used the same final fixture and frozen imported inputs.

The production input identity is the accepted source base plus explicitly hashed
working EditorWindow source/header fix and the actual rebuilt host/core library
hashes. It is not an assertion that the fix was already committed or that an old
library implements the corrected source. SDK, generated resources, actual adapted
GacUI source and recipe, normal runtime layout, and all linked binary identities
are retained in the input manifest.

Fresh full dialog captures are 803×181, 842×181 and 632×181 pixels. Visual inspection
confirmed complete Default/HTTP Spare collision texts, actual Yes/No buttons, and
the complete two-line Save/Discard text with Yes/No/Cancel. They were not blank or
clipped. The driver waits for each F10 capture completion before the next IO.
The observer only reports captures and capture errors; it never initiates them.

All fresh immutable snapshots and final summaries, baseline/result/supervisor
files, and raw Controls responses passed Python's standard strict JSON parser.
The fixture's string encoder escapes quotes, backslashes and every control byte
without changing underlying Unicode or multiline message text. This corrects
std::quoted's insufficient JSON escaping rather than making the parser permissive.

A separate failed full run completed the representative mutations and first two
BMP captures, then stopped at dirty Exit: the pilot fixture had passed a null
InteractionSink to EditorWindow. Production Workspace supplies that service.
The fixture now passes the real CreateInteractionSink with an owned active
lifetime, preserving SDK dialog-service substitution and actual HTTP decisions.
No production constructor fallback or mocked answer was introduced. Final owner
cleanup occurs only after the synchronous request has returned, then releases
the editor and deactivates the service lifetime while the native owner/controller
remain valid. No specific native crash diagnosis is claimed for the failed run.

## Normal integration acceptance

The primary RelWithDebInfo configuration built the Manager, Style and Color
automation targets. All five registered scenes passed with actual normal exit:
Color HTTP, Color direct, Style HTTP, Manager collision pilot and representative
Manager HTTP. A separate normal-target full run with `-CaptureDialogs` produced
three fresh BMPs; primary visual inspection confirmed the complete texts and
button rows. All six runs' snapshots, summaries and raw Controls responses passed
standard strict JSON parsing. The normal scenario does not require captures to
drive its behavior or synchronize its mutations.

The full scene exposed the owner history-command refresh gap introduced by
`1eb77f4d46e906088c09bc71a562b8a23dddc574`. Production fix `dd03a4d5a` updates the
existing Undo/Redo projections and modified caption on published content changes.
It does not reload body/timing/metadata drafts or invoke unrelated audio/video
refresh callbacks. Five directly related native suites passed, and the fresh
complete C++ gate reported 2825 cases, zero failures/errors and 36 existing skips.

The ignored build directory retains input/output hashes, exact sources, raw
requests, independent complete definition/history oracles, successful captures
and failed-run diagnostics. Preserved symbols are compressed and mapped by hash;
the first full failure's lost PDB is explicitly recorded as missing, not presented
as retained. Both changed C++ sources completed separate-database clang-tidy with
no new own modernize/performance warnings. The automation build option is restored
to its original disabled state after acceptance.
