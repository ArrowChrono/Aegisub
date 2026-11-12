# Motion Apply publication fault native probe

Run from the repository root with an empty artifacts directory:

```powershell
dotnet run --file tests/gui-automation/motion-apply-publication-fault.cs -- build-dir/RelWithDebInfo/Aegisub.exe build-dir/artifacts/motion-apply-publication-fault
```

The default all-case invocation requires an ON build with actual Skia audio
support. A build without it may run supported selectors individually, but cannot
claim the default suite passed. Every case other than `motion-apply-skia-audio`
explicitly disables Skia audio in its process.

The driver starts one real isolated GUI-test FrameMain process per fault case,
loads dummy video/audio and a two-row subtitle document, and sends a native
WM_COMMAND to the existing wx boundary host. Each process has a 60-second total
supervisor. Individual startup and publication waits are also bounded. Test-only
startup enables the existing wx assertion channel. Each request in the four
active-visual cases, STC case and actual Skia audio case rejects any recorded wx
assertion; historical exhausted cases retain their previous assertion policy.

- `motion-apply-early`: Exact replacement installs twenty target events; the
  latest-connected commit observer throws before normal commit observers run.
- `motion-apply-selection`: a successful Exact Apply first establishes the
  twenty-row group; Compact replaces it with one target event, normal commit
  observers run, then the latest-connected selection observer throws.

Each case also runs with Karaoke timing enabled (`-karaoke` suffix).

Two additional `-grid` variants run the same publication boundaries with pending
Grid capture instead of AudioDisplay capture.

The original six cases call the same private installation/publication function used by the
real Motion Track dialog. The test seam supplies deterministic planner input,
not a duplicate apply algorithm. It establishes the real grid, edit box, Drag,
managed modeless Styling Assistant and AudioKaraoke. A deferred edit-text timer
is queued before the fault. A native audio marker mouse-down establishes an
AudioDisplay marker interaction borrowing timing-controller markers. After
retirement, ordinary native mouse-up must release capture; the test does not
force ReleaseCapture to conceal an incomplete owner cleanup. Borrowed row addresses are compared against live
Events membership without dereferencing retired addresses. A null borrow is
safe; a stale nonnull borrow fails independently of any proposed ready API.
The receipt also records whether the stale edit control can still take focus,
whether pending text survives, committed row count and undo availability.

After the fault, the native driver sends bounded EM_SETSEL/EM_REPLACESEL messages
to the real multiline subtitle editor, and WM_SETTEXT to Styling followed by
Styling Enter. EM_REPLACESEL generates the native edit change notification;
WM_SETTEXT alone does not do so for this multiline editor. This exercises native
message editing, not physical keyboard input. A fresh
sequence/token receipt proves text arrived while document rows and revision
remain unchanged. Focus eligibility and ready flags are diagnostic only, not a
substitute for that behavior check.

An optional case name argument runs any listed case in isolation for
diagnosis without changing the process deadline or assertions.

The driver observes the native Undo menu command, posts it, and checks that
borrowers rebind to live rows. Native subtitle input must then commit to the
rebound row and advance document revision. Undo restores the original clean
fixture before a normal close request; exit code zero is required. Forced
termination is used only for failure cleanup, not accepted shutdown evidence.

The original six cases use the native text editor (STC disabled), both Dialogue
and Karaoke timing modes, a pending AudioDisplay marker interaction, Drag, and
the real modeless Styling Assistant. The independent STC and actual Skia audio
cases are documented below; historical six-case results do not cover them.
Drag uses VisualToolEditAdapter: its ID-to-AssDialogue map is checked against
live Events membership before any borrowed pointer is dereferenced, then each
live row ID is checked against its map key. Setup requires an initialized,
nonempty, live map plus selected and active IDs in the owned Controller.
A stale map fails immediately after the fault receipt, before any further
native input; failure cleanup terminates the isolated host and retains evidence.
An early commit-observer failure requires an uninitialized, empty adapter map.
The later selection-observer failure occurs after normal commit observers have
rebuilt it and instead requires a ready initialized live map containing the
Controller's selected and active IDs. The Controller owns its
line values and may retain its old session while retired; diagnostics report its
interaction, drafts, selection and active ID honestly rather than treating them
as AssFile row borrows. Successful rebind requires a live initialized map and a
reset Controller with no interaction or draft changes before recovered input. AudioKaraoke presence is required,
not optional passing coverage. Those limitations must remain explicit until
representative native interactions and direct observations are added.

Artifacts retain all case requests/receipts, isolated profiles, startup logs and
`results.json`. Driver exit 1 means a behavioral invariant failed; setup errors
produce a case failure and retain failure.json rather than fabricating a pass.

## Captured Grid shutdown failure

The preserved pre-fix run in
`build-dir/artifacts/motion-apply-fault-final-06/motion-apply-selection-grid/host`
reported `grid_capture=true` in receipts 1 through 7. Receipt 2 follows the
ordinary native mouse-up; receipt 7 follows Undo restoring the clean fixture.
Retirement had cleared the Grid drag state, but normal commit publication rebuilt
its row caches before the selection observer threw. The ready mouse handler then
skipped its `holding`-conditional release, leaving native capture owned after the
interaction was retired. The early-commit Grid variant did not rebuild before
mouse-up and therefore exercised a different cleanup branch.

The isolated diagnostic retained
`build-dir/motion-fault-grid-debug-cdb-02.log`. Its main-thread stack shows
`FrameMain` teardown destroying `BaseGrid`, followed by a
`wxWindowBase` destructor assertion and a modal wx assertion dialog. Reentrant
native resize/layout during that partially destroyed-window state reaches
`wxWindowBase::DoGetBestSize`, `_purecall`, and `abort`. Together with the fresh
capture receipts, this identifies the stranded capture as the owning cleanup
failure; the clean-close timeout was not evidence of a slow background job.
The stack capture did not finish all threads before the immutable process
supervisor expired, so that diagnostic has no completed `results.json` and is not
an accepted shutdown run. Failure evidence is retained rather than replaced by
later acceptance output.
## Six-case validation before metadata correction

The isolated `motion-apply-selection-grid` case in
`build-dir/artifacts/motion-apply-fault-grid-final-01` passes after the Grid owner
moves retired-interaction mouse-up cleanup ahead of the row-readiness gate.
The subsequent full six-case run in
`build-dir/artifacts/motion-apply-fault-final-07` reports every case passed with
unchanged retired document state, delivered native text, successful rebind,
committed recovered input, clean Undo and exit code zero. No test-side capture
release or timeout extension is used.

The first receipt in each case still records two setup assertions from the
pre-existing Motion Track dialog grid-sizer declarations (`5 > 2*2`). Those
assertions are retained in the artifacts and are outside this row-borrow
retirement change. Passing these six cases does not claim an assertion-free
application or coverage of STC, actual Skia interactive input, non-Windows
platforms, or every visual-tool mode.

## File-load metadata recovery

`motion-apply-file-rebind` is an independent lifecycle case. After the early
publication fault and ordinary capture release, it loads a second two-row ASS
file through the normal `Project::LoadSubtitles` production path. The host seam
only bypasses the file chooser; this is not physical keyboard File Open input.
The loaded file has independent styles (`RebindOnly`, `RebindAlternate`), actor
(`LoadedActor`) and effect (`LoadedEffect`). The probe reads each real combobox's
`GetStrings()` candidate array and current value. Assertions require exact
candidate sets, active values, live borrows, ready owners, recovered native EDIT
commit, Undo to the clean loaded file and normal process exit.

The preserved RED baseline is
`build-dir/artifacts/motion-apply-metadata-red-01`: its load receipt
`motion-apply-file-rebind/host/wx-boundary-4.json` shows ready row owners and the
new actor/effect values, but the old style candidates and empty actor/effect
candidate arrays. `results.json` fails only `metadataRebound`; all other named
behavior checks pass and the process exits zero. The source/binary identity is
retained in that directory's `binding.json`, patch and driver copy. The six-case
acceptance above predates this metadata correction and is not a claim of having
rerun those cases against a later revision.


After the metadata owner correction, the same case passes in
`build-dir/artifacts/motion-apply-metadata-green-01`. Its load receipt
`motion-apply-file-rebind/host/wx-boundary-4.json` contains exactly the two loaded
styles and unique actor/effect candidates with the active loaded values.
`metadataRebound`, live/ready rebind, recovered native commit, clean Undo and
exit-zero checks all pass. This post-correction run intentionally executes only
the new independent case; it does not reset the bounded six-case run budget.

## Retired grid style cache recovery

Run only the independent `motion-apply-style-rebind` case by passing its name as
the optional third driver argument. It uses the early commit-observer fault,
changes the real grid font-size and background-color options while row borrows
remain retired, then restores the document through native Undo. The probe reads
the actual cached wxFont point size, measured line height and background wxBrush,
not just the requested option values. The assertions require those caches to
update before rebind and remain correct after ready recovery, alongside recovered
native edit, clean Undo and ordinary process exit. Real monitor DPI transitions
and compile-Skia rendering are not dynamically covered by this case.

The preserved RED baseline is `build-dir/artifacts/motion-apply-style-red-01`.
`wx-boundary-4.json` requests font size 13 and black background while the retired
grid keeps font size 8, line height 20 and white background. After native Undo,
`wx-boundary-5.json` is ready but still holds those stale caches. Both
`styleWhileRetired` and `styleRebound` fail; the other behavior checks and process
exit pass. The GREEN result in `build-dir/artifacts/motion-apply-style-green-01`
records font size 13, line height 31 and black background both before and after
rebind, with every named behavior check passing. Each directory retains its
source patch, driver copy, binary digest and result receipts. This isolated
RED/GREEN pair does not rerun or reset the earlier bounded case budgets.

## Active wx Drag and Clip workflows

Four separately selectable cases exercise actual captured visual sessions:
`motion-apply-active-drag-up`, `motion-apply-active-drag-capture-loss`,
`motion-apply-active-clip-up`, and `motion-apply-active-clip-capture-loss`.
They are wx-only and do not claim Gac frontend or physical hardware coverage.
Preparation creates Styling Assistant and Motion Track through DialogManager
before selecting Drag or Clip. DialogManager owns those dialogs across requests;
the active-fault request only borrows the prepared instances and must not show,
construct or reattach either dialog while the native gesture is held. Motion
Track construction selects its ROI overlay, so doing it after Down/Move would
replace the very adapter whose retirement is under test.

The first active-drag-up attempt exposed this harness ordering error before
publication; its failed receipt and consumed attempt remain retained. It also
recorded two independent existing Motion Track 2-by-2 grid-sizer overflow
assertions during dialog construction. Those assertions are not suppressed;
preconstruction can move their receipts into preparation but does not fix them.

The observed native canvas path uses `SendMessageW` with scoped GUI-thread button
state: move-to-handle, button-down, then a 24-by-16-client-pixel drag. Endpoints
come from current row geometry transformed by the actual tool allocation and
must both fit the native client. Receipts retain the actual native messages,
intermediate Down state, capture, interaction flag and owned draft texts.
Down/Move must establish capture and nonempty changed Controller drafts before
an early Motion Apply publication fault; selecting a tool alone cannot pass.

The wx adapter currently publishes incremental changes during the move while
retaining owned drafts until interaction completion. The driver records whether
the pre-fault document changed rather than imposing an uncommitted-draft model.
Motion Apply captures its source after this move. The fault path does not switch
tools or start an audio/grid capture that would cancel the visual interaction.

After retirement, ordinary mouse-up or native capture loss must release capture
without changing faulted document rows, revision, history or selection. Retained
owned Controller state is reported, not misclassified as dangling row borrows.
Undo must rebuild a live session with no drafts/interaction. Another native
gesture in the same tool must create drafts and commit; Undo must restore its
input rows, then the original clean fixture, followed by normal process exit.
Each new case retains its own maximum-four-attempt validation budget and the
unchanged 60-second process supervisor. Existing case budgets are not reset.


## Selected STC native editor

`motion-apply-early-stc` starts a separate profile with `Subtitle/Use STC` true.
The probe branches on the actual configured editor backend and never examines
an inactive editor pointer or falls back to the native text control. Receipts
include actual backend, HWND, raw UTF-8 text and byte length, event-handler
state, modification-event mask and read-only state; the driver requires STC,
an enabled handler, a writable editor and insert/delete notifications.

Selection uses the target-process GUI-thread `motion-apply-stc-select-all`
request, calling the real selected STC control's `SetSelection(0, length)`.
The receipt reports readiness and actual selection start/end/byte length; the
driver requires `[0, length]`, the expected retired/rebound readiness and the
same observed HWND before typing. This selection seam is not physical keyboard
input. A raw OS `SCI_SELECTALL` message is not used: wxSTC does not generically
forward that message through its window procedure, so the initial STC attempt
selected nothing and correctly failed the unchanged full-text assertion. That
failed receipt and its consumed attempt remain retained; native characters had
arrived, and recovered characters had committed rather than being dropped.

Text delivery then sends ASCII `WM_CHAR` through `SendMessageTimeoutW`.
Each call is capped at three seconds and the whole character sequence has a
non-resettable five-second deadline, inside the existing 60-second process
supervisor. No cross-process Scintilla pointer messages, EDIT `EM_REPLACESEL`,
programmatic text replacement or disabled editor handlers are used for STC.

Retired raw text must change while subtitle rows, revision and history remain
unchanged. Undo must rebind raw STC text to the active row. Recovered input must
match both raw editor text and active document row and advance revision.

STC uses a fixed two-step native Undo oracle, not an Undo-until-clean loop.
Scintilla's `InsertCharacter` ends its nonempty-selection replacement UndoGroup
after the first `R`; the subsequent `e...` insertion starts another `STARTACTION`,
so `OnChangeStc` resets its amend ID. The first native Undo must therefore restore
exactly `R` in both raw editor and active document row, remain modified, and
retain live borrowers and ready adapters. The second native Undo must restore
exactly the pre-input fixture text and rows with modified=false. No synthetic
undo grouping is introduced; native EDIT cases retain their single-Undo oracle.
The process must then close normally.

The initial selection failure and the second attempt's one-Undo expectation
failure remain retained; two of this case's maximum four attempts are consumed.
Exhausted original cases stay exhausted.
These cases cover wx native controls only, not the Skia audio frontend or Gac UI.


## Actual wx-hosted Skia audio

`motion-apply-skia-audio` runs only in an ON build and explicitly enables the
Skia audio widget. Every other case explicitly disables it, even in ON builds.
Renderer failure injection is disabled. The new case rejects wx fallback and
requires the same actual Skia widget, native HWND and a presented content frame
throughout; it does not count Gac audio or Skia visual tools as coverage.

The driver sends native Down/Move/Up messages to the observed audio HWND. Public
view state and shared audio geometry determine the marker point. Capture plus
a changed timing range prove a real marker drag; internal Impl vectors are not
read. With auto-commit disabled, the initial draft must leave document/history
unchanged. An early Motion Apply publication fault must retire timing, publish
zero current markers, ignore further held-button movement, and release native
capture on ordinary mouse-up without altering the faulted document/history.

Native Undo must restore live timing. A fresh native marker drag must change
the draft, and native Enter must commit it through the Audio hotkey handler.
Undo must restore its input rows and the clean fixture before normal exit.
The process retains its non-resettable 60-second supervisor; this independent
case has an initial maximum-four-attempt budget, not a reset of previous cases.
The initial prepare request bootstraps the video observer identity only; all
subsequent requests require that exact observed video canvas.

## Recorded separated-host outcome (2026-11-12)

Final STC attempt `artifacts/host-motion-validation/wx/early-stc-03` passed the
fixed two-group Undo contract, with 9 dispatched receipts, zero assertions and
normal exit 0. The intermediate `R` state and exact original clean rows are
both present in the receipts. This consumes 3 of the original 4 STC attempts;
the earlier two failures remain retained. Other final wx runs and their distinct
attempt accounting are listed in `docs/wx-motion-acceptance.md`.
