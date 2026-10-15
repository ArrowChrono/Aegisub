# GacUI component and logic reuse plan

## Scope and status

This plan records the accepted direction from the component and business-logic
review of the implemented GacUI port. It is not a claim that every dialog or
algorithm has been proven equivalent. The initial review was source-only;
implementation acceptance requires fresh behavior and, for UI changes, visual
evidence.

Gac UI controls and native adapters stay under `src/ui/gacui`. Cross-host business
logic must be implemented and reviewed on exp first, then imported into Gac.
Shared bug fixes follow the same exp-first rule. The withdrawn Exact timing
changes are outside this plan and must not be reintroduced by a refactor.

## Design boundaries

- Prefer XML properties, bindings and `ez:Layout` for appearance and layout.
- Share behavior with real consumers, not merely similar-looking forms.
- Pure preparation accepts values or immutable snapshots and returns proposed
  edits. It does not own windows, live selection, history or commit signals.
- Keep UTF-16/native-control conversion in the Gac adapter; use neutral data at
  a cross-host boundary.
- Preserve ordering, rounding, precision, file schemas and failure behavior.
  A proposed behavior change is a separate decision, not an incidental cleanup.
- Object lifetime, document revision and media source generation are distinct
  publication checks. A weak lifetime token does not replace the others.
- Avoid a universal dialog base, edit transaction, command registry or async
  framework. Existing services and shared history already provide useful seams.

## Event subscription placement decision

Keep `EventConnections` in the Gac layer. It is syntactically a template with only
standard-library includes, but its AttachLambda/Detach protocol and raw event
pointer require Gac event sources to outlive the collection. That contract is not
equivalent to the existing source-invalidated `agi::signal::Connection` token.

- Model, option and service signals continue to use shared `Connection` and
  `UiActivationScope`, including Gac consumers of those signals.
- Gac control events use the local collection after event-source lifetime and
  dispatch review. Deactivate-before-close and detach-after-close are distinct
  steps; moving Detach into `UiActivationScope::OnDeactivate` would change their
  timing and would use reverse disposal order rather than the retained forward
  registration order.
- wx control events retain Bind/Unbind in wx adapters. No same-contract wx
  consumer currently justifies moving this helper or adding a shared cleanup
  core plus adapter. Shared activation already provides generic disposal actions.
- Reconsider a neutral core only when an actual non-Gac consumer requires its
  contract. Any such cross-host change must start in exp and then be imported.
  Directory placement alone does not make a Gac-specific lifetime contract safe.

## Existing reuse to retain

| Capability | Current shared boundary and consumers |
| --- | --- |
| Numeric input | `resources/integer_spinner.xml` / `numeric_spinner.cpp`; Style Editor, Preferences, Resample, Dummy Video and EBU export options |
| Timing input | `timing_text_input.cpp`; Editor Start/End/Duration and Shift Times |
| Color chooser | `ColorPickerDialog`; Editor, Style Editor and Dummy Video |
| Font chooser | `FontPickerDialog`; Editor and Preferences |
| Tooltip wrapping | `tooltip_label.h`; Editor, Audio, Video and Color Picker |
| Native resize repaint | `resize_repaint.h`; docked and detached video hosts |
| UI services | `agi::FileDialogService`, notification/interaction sinks and native adapters |
| Subtitle edit primitives | `subtitle_edit_ops`, `subtitle_editor_ops`, `subtitle_grid_ops` |
| Timing primitives | `subtitle_timing_ops`; video snap, scene planning and frame-relative shift |
| Clipboard fields | `subtitle_clipboard::PreparePaste`, `paste_over_policy::ApplyFields` |
| Style cleanup / resampling | `ass_style_resolution`, `ResampleResolution` |
| History / safe dispatch | `SubtitleHistory`, `agi::ui::MainAsyncIfAlive` |

Numeric field ranges, defaults, empty defaults, step and decimal places belong
to the consumer's XML configuration. Their differences are not duplication to
remove. RGB ASS text and alpha remain separate in the color editor.

## Gac-local workstream

| Order | Item | Boundary | Current status |
| --- | --- | --- | --- |
| G1 | Font size uses NumericSpinner | Replace the Font Picker's manual buttons, parse/step and key handling with the existing XML control; preserve public test accessors | Implemented and E2E/visual accepted |
| G2 | ColorSwatchButton | XML color property and fill; dialog creation, alpha policy and preview callbacks remain with consumers | Implemented and E2E/visual accepted |
| G3 | Font family matching | Share matching/result and list-position behavior; keep complete XML fields host-specific while selection contracts differ | Implemented behavior and E2E/visual accepted |
| G4 | Timing input binding | Scoped input behavior for existing character, clipboard and delete handling; host retains key priority and document state | Implemented and E2E/visual accepted |
| G5 | Event connection collection | Small attach/detach collection with explicit teardown order; adopt remaining consumers incrementally | Implemented; per-dialog acceptance recorded below |

### G1: font-size migration

Before G1, Font Picker `StepSize()` in `font_picker_dialog.cpp` parsed an integer,
fell back to the current selected size on parse failure, clamped to 0..10000 and
stepped by one. NumericSpinner retains invalid text and refuses stepping; its
buttons disable when a step cannot produce a valid value. These are not identical
failure semantics. The accepted migration policy is to use NumericSpinner's strict behavior:
invalid original text remains visible and stepping is disabled until corrected.
Do not modify the common parser or accept invalid text as a valid selection.

Retain the existing chooser structure, intrinsic sizing, font/variant behavior,
preview and Cancel/commit semantics. Use the existing native and HTTP scenes,
including invalid input, range boundaries, button and keyboard input. Produce
fresh layout captures and inspect the original images.

### G2: color swatch

`StyleEditorDialog::RefreshColorSwatches()` and Dummy Video's color refresh both
construct a solid background element in C++. A small XML control can own that
appearance without owning picker or document policy. Preserve opaque RGB display;
do not invent an alpha checkerboard or alter the existing RGB/alpha contract.

### G3: font family matching

`FontPickerDialog::MatchFamilies()` and `StyleEditorDialog::MatchFamilies()` both
search an unfiltered family list, honor prefix/contains and expansion options,
and reveal the matched item. Style Editor also uses exact-name matching to recover
family identity. Keep that distinction, vertical-writing intent and explicit
variant replacement behavior. The parent ViewModel owns the resulting selection
and preview.

### G4/G5: keep the abstractions narrow

Timing input must not own Start/End/Duration coupling, document drafts, START/END
projection or Undo/Redo. Event connections must not grow into modal-window or
background-job ownership. Closing, preview revert and delayed completion remain
explicit responsibilities of each dialog.

## Exp-first workstream

| Order | Item | Proposed shared result | Risk / required distinction | Status |
| --- | --- | --- | --- | --- |
| E1 | Shift history codec and Timing Processor settings | Neutral DTO / JSON codec and option mapping | Preserve schema, malformed-file handling, localization boundary and disabled-keyframe preference writes | Settings and numeric history implemented and accepted in wx/Gac |
| E2 | Timing Processor preparation | Ordered dialogue values + settings + timecodes/keyframes -> prepared timing edits | Preserve equal-Start ordering, bias, rounding, end-keyframe boundary and host no-op commit policy | Implemented exp-first; wx/Gac acceptance recorded below |
| E3 | Shift Times preparation | Prepared edits + selected blocks | Preserve raw endpoints, zero-frame processing, original selected blocks and host publication policy | Implemented exp-first and accepted in wx/Gac |
| E4 | Selected-row override preparation | Byte-coordinate snapshots before operation-specific edits | Preserve active exact raw positions, nonactive ICU character-boundary mapping and host caret/preview/history policy | Data-only capture accepted exp-first and integrated in Gac; font preview/history remain hosts |

### E1: preference boundary and remaining codec work

`src/timing_processor_preferences.h` is a UI-neutral preferences DTO with explicit
`agi::Options&` load/save helpers. It retains the fourteen existing option names
and raw bias; it does not validate or normalize values. Integer input validation,
slider percentage conversion, style selection and keyframe availability remain
in each adapter. An unavailable keyframe control must not overwrite its stored
enable preference. Save still precedes processing; Cancel does not save.

The helper landed in exp first with wx as its initial consumer. Gac uses the same
mapping while keeping `TimingProcessorSettings` and `TimingProcessorReference`
local: these also carry styles, control percentages and current media inputs,
which are not persisted preferences. No timing algorithm or Exact projection
change belongs to this extraction.

Shift history now uses `ShiftHistoryEntry` / `ShiftHistory` and a shared codec
in `src/shift_times_history.h`. Numeric amounts are the source of truth. Existing
JSON still stores string amounts; parsing happens once on load, and formatting
only at serialization/presentation boundaries. The accepted policy normalizes
legacy millisecond text to the existing wx execution rounding, rather than
pretending to preserve text that is reinterpreted on restore. Strict required
fields and ordered one-based inclusive selection blocks prevent null/missing
fields from silently becoming defaults. Decode is all-or-nothing and does not
mutate JSON. Failed loads warn and prohibit overwriting until explicit Clear.

`docs/shift-times-history.md` records syntax, arithmetic, precision, publication
and failure contracts. The integer terminal time is preserved as `.647`, not
formatted down to `.64`; no shared Exact or rounding algorithm changed. Native
presentation, localization, subtitle algorithms and commit policy remain hosts.

### Evidence and ownership

- Timing Processor: `subtitle_document_timing_processor.cpp` and
  `src/dialog_timing_processor.cpp` now consume `PrepareTimingProcessor` from
  `src/timing_processor_plan.h`. Only ordered start/end values enter the shared
  calculation. Gac's revision and media generation checks remain at publication,
  not inside the pure algorithm.
- Shift history: `shift_times_dialog.cpp` and `src/dialog_shift_times.cpp` read and
  write the same history schema. UI labels and localized history text remain
  host-specific.
- Shift preparation: `subtitle_document_shift_times.cpp` and wx Shift Times
  implement the same normal modes but have different failure guarantees. A shared
  implementation requires an explicit exp-side decision and verification, not
  moving the wx in-place loop unchanged.
- Overrides: shared edit primitives already exist. Only the remaining batch
  preparation/orchestration is a candidate; offset conversion and final document
  publication remain adapters.

## Deliberate non-goals

- Do not unify Gac postponed drafts with wx live input commits.
- Do not remove Gac's history checkpoint/coalescing protections to reduce code.
- Do not merge Editor and workspace command owners or infer readiness only from
  a native button's enabled state.
- Do not combine all modal, modeless, preview and cancellable-job dialogs.
- Do not create a form framework solely for common OK/Cancel or two-column rows.
- Search, Spell, Translation and Karaoke need their own equivalence review before
  any claim that their complete orchestration is shareable.

## Delivery and verification

1. Keep Gac-local work and exp-first work in separate atomic changes. Reuse current
   dependency and compiler caches; avoid duplicate SDK/build trees.
2. Build affected targets and run directly related representative E2E. Prefer the
   existing HTTP automation and owned native input on inactive private desktops;
   never substitute old captures for the changed implementation.
3. Preserve strict invalid-input, preview/Cancel, commit-count, history and stale
   result assertions. Tests have bounded total deadlines.
4. Inspect current original UI captures, including intrinsic size and supported
   resize geometry. Passing automation alone is not visual acceptance.
5. Run changed-line formatting and separate-database clang-tidy. Cross-module or
   runtime-boundary changes also run the full C++ gate.
6. Record actual targets, configuration, producer logs and remaining limits below.
   No file hash or exhaustive artifact inventory is required for this workstream.
7. Commit accepted items independently and integrate into the Gac main branch.

## Progress log

- Initial plan: accepted direction documented after a read-only component and
  logic review. No implementation or new runtime acceptance is claimed here.

- G1: Font Picker now consumes NumericSpinner with 0..10000, integer precision
  and step one. Invalid text remains visible, a range/precision hint is shown,
  and step/accept actions stay disabled until correction. Empty input is not
  silently defaulted. Manual stepping, its duplicate key listener and the local
  integer parser were removed; existing native/HTTP accessors remain available.
- G1 acceptance: `gacui_font_picker_smoke` and
  `gacui_font_windows_http_automation` pass in RelWithDebInfo; the latter exercises
  invalid/empty/fractional/out-of-range input, boundary keys and recovery within
  the existing multi-row preview, Cancel, final commit and Undo/Redo scene.
  `build-gacui/component-reuse-font-ctest.log` records both runs. Six current HTTP
  BMPs received primary original-image review, including the error hint and
  disabled controls. The common NumericSpinner implementation was not changed.
- G1 analysis: changed C++ units have separate-database clang-tidy logs under
  `build-tidy/component-reuse-*.log`. The existing RelWithDebInfo `gtest-run` target
  was executed with a 180-second deadline and `build-dir/tests-runtime` cwd:
  2,806 passes, 23 conditional skips, no failures, recorded in
  `build-dir/component-reuse-font-cpp-results.xml`. No shared algorithms changed.

- G2: `resources/color_swatch.xml` owns the reusable color property and solid
  background binding. GacUI Lite cannot aggregate a GuiButton base, so the XML
  component wraps a standard Button in a CustomControl and exposes `GetButton()`.
  Existing control maps and native click targets still address that inner button;
  the consumer retains its original bounds, font and tooltip declarations.
  Style Editor's four style swatches and preview-background swatch, plus Dummy
  Video's RGB swatch, now set the component property instead of constructing
  graphics elements in C++. Consumers still convert only RGB to an opaque native
  color. Picker creation, alpha handling, live preview and commit/cancel policy
  are unchanged.
- G2 acceptance: RelWithDebInfo `gacui_style_editor_smoke`,
  `gacui_style_windows_automation_http_smoke` and `gacui_dummy_video_http_smoke`
  pass, recorded in `build-gacui/component-reuse-swatch-ctest.log`. Existing
  representative scenes exercise nested picker Cancel/Accept, independent alpha,
  full style Apply/Undo/Redo, Dummy parent rollback and actual checkerboard video
  publication. No new unit test or weakened assertion was introduced.
- G2 visual review: current native initial/edited/resized Style Editor originals,
  HTTP white/red/black/black and changed-primary swatches, plus the complete Dummy
  form with accepted RGB #123456 were inspected. Existing layout and opaque color
  presentation are retained; this is not an all-DPI acceptance claim.
- G2 gate: the existing RelWithDebInfo `gtest-run` ran with a 180-second deadline
  from `build-dir/tests-runtime`: 2,806 passes, 23 conditional skips, no failures.
  Results are in `build-dir/component-reuse-swatch-cpp-results.xml`. Changed
  consumer C++ has separate-database `build-tidy/component-reuse-swatch-*.log`
  diagnostics. Generated C++ remains compiler output, not maintained source.

- G3: `font_family_input.cpp/.h` now owns ordered case-insensitive prefix/contains
  matching, the first exact label's optional family identity, and popup list
  highlighting/reveal behavior. Both Font Picker and Style Editor use it without
  filtering the choices or replacing the typed query. Empty/no-match input does
  not change the popup/list. A zero fallback family identity remains a present
  optional value; it is not conflated with absence.
- G3 boundaries: only Style Editor consumes exact identity recovery, and it does
  not overwrite an existing selected identity. Each dialog still owns its guard,
  option lookup, explicit family commit, vertical intent, variants and preview.
  The helper is Gac-local and keeps the existing `vl::wlower` and UTF-8-to-wide
  conversion semantics. No platform-neutral font model or wx code changed.
  A complete common XML font field is not introduced: identity recovery and
  variant/preview contracts still differ, so parameterizing the entire field
  would add policy machinery beyond the duplication removed here.
- G3 acceptance: RelWithDebInfo Font Picker native/HTTP and Style Editor
  native/HTTP all pass, recorded in
  `build-gacui/component-reuse-family-ctest.log`. Existing representative native
  scenes exercise unfiltered contains/prefix highlight, typed query preservation,
  popup Escape/Enter, aliases and actual family/variant commitment; HTTP scenes
  retain full multi-row draft, preview, Cancel, commit and Undo/Redo checks. No
  unit tests or changed assertions were needed for this behavior-preserving cut.
- G3 visuals: current ambiguous-alias chooser, final Courier New Bold Italic HTTP
  form and edited Times New Roman Style Editor originals were inspected. No XML
  layout changed. Separate-database clang-tidy logs are under
  `build-tidy/component-reuse-family-*.log`; new C++ files were formatted with the
  repository configuration. The existing RelWithDebInfo `gtest-run` again passed
  2,806 cases with 23 conditional skips and no failures under a 180-second
  deadline; `build-dir/component-reuse-family-cpp-results.xml` records the run.

- G4: `TimingTextInput` in `timing_text_input.cpp/.h` owns one synchronous
  character-event subscription, a dynamic display-mode callback and an optional
  character-permission callback. Editor Start/End/Duration and Shift Times use
  it; existing input algorithms are private implementation details. Binding
  objects are nonmovable and detach while their controls still exist. Shift
  transfers the generated window into member ownership before creating its
  binding, so constructor unwinding also preserves detach-before-destruction.
- G4 boundaries: each host retains focus selection and native key routing.
  Clipboard remains tri-state: unrelated keys return no value, Frame paste
  returns false to native input, and timing copy/paste returns true when consumed.
  Editor clipboard still precedes Always hotkeys; Delete/Backspace still yields
  to an explicit Always chord. Shift Enter/Escape still precedes focused timing
  input. Dynamic Ass/Exact/Frame mode, insertion preference, draft linkage,
  timing projection and history algorithms are unchanged. No XML layout or
  shared exp code changed.
- G4 acceptance: six fresh RelWithDebInfo scenes pass in
  `build-gacui/component-reuse-timing-input-final-ctest.log`: Editor, Timing,
  Media Workflow, Hotkey, Media Commands and Shift Times HTTP. Existing scenes
  verify digit overwrite, separators, caret navigation, terminal limits,
  insertion/mode changes, whole-value private clipboard behavior, invalid paste,
  nondestructive Cut, shortcut priority, modal/draft guards and Undo/Redo. Current
  Shift HTTP, Editor ASS input and Exact clipboard-draft originals were inspected.
  The existing `gtest-run` passed 2,806 cases with 23 conditional skips and no
  failures under a 180-second deadline; results are in
  `build-dir/component-reuse-timing-input-cpp-results.xml`. Four changed C++ units
  have separate-database `build-tidy/component-reuse-timing-input-*.log` analysis.
- G4 verification exposed a separate existing Shift HTTP fixture shutdown bug
  introduced by `331e28637c`: synchronous workspace destruction from a later
  WindowReadyToClose handler freed an earlier handler node still referenced by
  SDK event iteration. The failed run remains failed in
  `build-gacui/component-reuse-timing-input-accepted-ctest.log`. WER fault offset
  and matching-PDB CDB inspection locate the event iteration; independent source
  review confirms the invalid node lifetime. The fixture now destroys workspace
  after the message loop returns, without changing assertions or patching SDK
  code. A debugger-attached diagnostic run is not used as acceptance; the final
  normal six-scene run includes actual successful native shutdown.

- G5: `event_connections.h` provides a small Gac-local connection collection.
  Font Picker, Style Editor, Dummy Video, Resample and Shift Times now use it
  instead of duplicating Listen templates and detach vectors. Registrations are
  detached in the original forward order. Explicit `DisconnectAll()` remains at
  each dialog's previous teardown point, after its existing close/revert/focus
  logic; the emptied collection makes subsequent destructor cleanup a no-op.
- G5 ownership: the collection owns registrations, not event sources or windows.
  Sources must outlive it. The five constructors now create their generated
  window directly in the first owning member and borrow a typed layout pointer,
  so constructor unwind cannot destroy a local layout before RAII detachment.
  If storing a successfully attached handler fails, Listen detaches that handler
  before rethrowing. Constructor/failure ordering and registration rollback were
  independently source-reviewed, not tested by artificial allocation failures.
- G5 boundaries: callback bodies, captures and registration order are unchanged.
  No XML, numeric policy, modal completion, preview, async job or shared exp code
  changed. This collection is not an event-dispatch-safe disposer: it must not
  be used to justify synchronous owner destruction from an SDK event callback.
  The native event iterator limitation documented by the G4 fixture investigation
  still applies. Existing modal completions remain lifetime-gated and deferred.
- G5 acceptance: eight fresh RelWithDebInfo scenes pass in
  `build-gacui/component-reuse-events-ctest.log`: Font Picker native/HTTP,
  Style Editor native/HTTP, Style Manager native, Shift Times HTTP, Resample HTTP
  and Dummy Video HTTP. They retain representative preview/Cancel/commit,
  child-dialog, close/reopen, stale-result, history and normal-exit assertions.
  Current original Font/Style/Dummy/Resample/Shift captures received primary
  visual review. Existing layout and field presentation remain unchanged; this
  is not a claim of all-DPI or all-failure-path coverage.
- G5 analysis: all five changed C++ consumers completed separate-database
  clang-tidy in `build-tidy/component-reuse-events-*.log` without new changed-line
  modernize/performance diagnostics or analysis errors. The new header passed
  repository clang-format checks. Existing RelWithDebInfo `gtest-run` passed
  2,806 tests with 23 conditional skips and no failures under a 180-second deadline;
  results are in `build-dir/component-reuse-events-cpp-results.xml`.
- Follow-up adoption remains incremental. Other dialogs, modeless tools and
  workspace adapters require their own event-source ownership and dispatch
  review before using the collection; they are not blindly migrated here.

- G5 follow-up: Paste Over, Video Aspect and Video Jump now use the existing Gac
  collection. Their windows were already member-owned before the first event
  subscription, so creation/ownership order did not need to change. Callback
  bodies, modal completion, parsing and explicit post-close detachment remain
  unchanged. Shared signal connections, activation scopes and wx bindings were
  not migrated or modified.
- Follow-up acceptance: RelWithDebInfo Paste Over native, Video Jump native,
  Media Commands native and Video Aspect HTTP pass in
  `build-gacui/component-reuse-events2-final-ctest.log`. The existing Paste Over
  scene now also produces `paste-over-fields.bmp` beside its measured geometry,
  preserving every field-mask, Cancel, apply, media and history assertion. Primary
  review inspected current Paste Over, VFR Jump and custom aspect form originals.
  No UI layout was changed as part of connection migration.
- Follow-up diagnostics: three production consumers and the capture producer
  have separate-database `build-tidy/component-reuse-events2-*.log` analysis.
  The existing RelWithDebInfo `gtest-run` completed with 2,806 passes,
  23 conditional skips and no failures under a 180-second deadline, recorded in
  `build-dir/component-reuse-events2-cpp-results.xml`.


- E1 settings: exp commit `603011ede` introduces the neutral preferences DTO and
  wx consumer; imported as `eb977c1c7` before Gac adapter changes. The Gac host
  retains its numeric/check ordering through explicit value mapping; styles,
  validation, media references and timing algorithms remain outside the helper.
  The helper uses wx's existing save order. Independent tracked-source review
  found no subscribers to this preference namespace observing intermediate
  writes; final serialized values and conditional keyframe writes are preserved.
- E1 wx acceptance: RelWithDebInfo `Aegisub` and `gtest-run` built on exp.
  `tests/gui-automation/timing-preferences-native.cs` passed freshly on an
  inactive private desktop: actual Cancel, four dialogue rows across three
  styles plus a comment sentinel, complete ASS preservation, lead processing,
  all fourteen flushed preferences and same-profile restart. Both exits were
  bounded normal exits with code zero. Original initial, canceled-edit, apply
  and restart PNGs were inspected. Artifacts are in
  `build-dir/artifacts/timing-preferences-native-e1-accepted`; the earlier
  harness exit-code failure remains recorded, not relabeled as acceptance.
  Exp's full C++ run had 2,762 passes and two conditional skips, with no failures,
  recorded in `build-dir/timing-preferences-shared-cpp-results.xml`.
- E1 Gac acceptance: RelWithDebInfo `AegisubGac` and
  `gacui-timing-processor-http-smoke` built. The fresh CTest HTTP scene passed in
  `build-gacui/component-reuse-preferences-ctest.log`. A separate capture-enabled
  run also passed under `build-gacui/artifacts/component-reuse-preferences-visual`;
  primary review inspected both original processor forms with available
  keyframes. Existing assertions retain unavailable-keyframe preference writes,
  all fourteen accepted options, literal timing oracles, integer validation,
  full unrelated-field preservation, atomic overflow, Cancel, Undo/Redo and
  normal shutdown. No XML layout changed; this is not all-DPI visual coverage.
- E1 diagnostics: wx and Gac changed units completed clang-tidy using their
  separate `build-tidy` databases, with no new changed-line modernize/performance
  diagnostics. Gac's freshly built full `gtest-run` had 2,806 passes and
  23 conditional skips with no failures/errors under a 180-second deadline;
  `build-dir/component-reuse-preferences-cpp-results.xml` records the run.
  Automation trials were restored OFF and the normal production `AegisubGac`
  target rebuilt. At that settings checkpoint, history codec and E2 algorithm extraction were
  still deferred; the subsequent history acceptance is recorded below.


- E1 numeric history: exp `6f00de5cc` lands the DTO/codec, wx adapter and accepted
  precision/error policy; Gac imports it as `2f1d51a51` before adapting its host.
  New wx records use the actual pre-direction execution amount. Gac parses only
  the edited amount on TextChanged; radio changes and Refresh read valid numeric
  state. Programmatic history restoration suppresses input parsing with a scoped
  guard, sets the numeric amount directly and formats for display once. Its
  existing string-based document frame API still validates at its own boundary;
  that is not reinterpretation of raw history JSON. Gac options persist once in
  modal completion, including native close and Cancel.
- History wx acceptance: the fresh private-desktop scenario in
  `build-dir/artifacts/shift-history-numeric-accepted` passed canonical old-format
  labels, native time/radio input, complete ASS oracles, Cancel, normal exit and
  restart preferences. A malformed second entry publishes no partial list and
  warns; subsequent valid processing preserves the unreadable history file.
  Actual Clear restores recording and the next exact full-ASS shift. Four current
  originals were visually inspected. Double-click itself remains a wx coverage
  limitation because its GetMessagePos hit test cannot be driven by inactive
  desktop control messages without global cursor input. No extra keyboard entry,
  button or SDK bypass was retained merely for automation. Earlier failed
  native attempts remain failed artifacts.
- History math: five necessary codec tests were written before implementation
  to fill precision/schema coverage not observable through ordinary GUI display.
  They cover .234/.235, carry to a minute/hour, signed frame limits, malformed
  types/ranges, overflow rejection and 2147483647ms round-trip identity. Exp's
  full fresh RelWithDebInfo gtest-run had 2,767 passes and two conditional skips,
  no failures/errors, within 180 seconds; results are in
  `build-dir/shift-history-numeric-final-cpp-results.xml`.
- History Gac acceptance: the expanded real HTTP scene passed in
  `build-gacui/shift-history-numeric-accepted-ctest.log`. Native first-row double
  click restores padded/comma legacy `00:00:01,254` as 1250ms without rewriting
  the source. Existing non-contiguous selection, frame-zero/time-zero,
  signed/overflow input, frame boundaries, complete event/identity/bookmark and
  Undo/Redo assertions remain. A terminal 2147483647ms record restores as `.647`,
  applies backward to the selected rows with literal clipping results, serializes
  without losing seven milliseconds and reopens with the same numeric preference.
  The added terminal checks use the literal zero bookmark produced by the earlier
  selection-reset phase; earlier checks retain their original 3,1,3 bookmark.
  The first terminal run failed this fixture-phase mismatch and remains failed.
- Gac visuals: the accepted ordinary and terminal original BMPs were inspected;
  the full terminal text and history label are visible. No XML layout changed.
  Gac's separate load/write warning UI was source-reviewed, not dynamically
  exercised in this HTTP scene; do not present wx failure coverage as native Gac
  message coverage. The shared decoder and wx failure/recovery scene cover the
  file contract, not every host-specific notification/lifecycle path.
- History diagnostics: wx, codec-bearing tests, Gac adapter and fixture producer
  completed separate-database clang-tidy, without new modernize/performance
  diagnostics. Gac's full freshly built gtest-run passed 2,811 cases with
  23 conditional skips and no failures/errors, recorded in
  `build-dir/shift-history-numeric-cpp-results.xml` under the 180-second limit.
  Its initial CMake LTO probe failed to load an MSBuild assembly; retry under the
  existing Visual Studio developer environment succeeded without changing LTO or
  build configuration. Automation trials were restored OFF and the production
  AegisubGac rebuilt. E2 algorithm preparation remains the next workstream.


### E1 follow-up: observable final history save failures

The missing Gac notification coverage exposed a real two-host persistence bug.
wx introduced destructor-only history saving in `214079af5`; `f92abc863` made
Save's destructor swallow filesystem errors and provided explicit Close, but the
history caller did not migrate. Gac port `331e28637` copied the same save path.
Encoding and temporary writing could succeed while final replacement failed;
the caller's error handler never ran, and the temporary file remained. This is
not a time arithmetic or Exact bug.

An independent exp session committed `b28161d7e` first, imported into Gac as
`569a7d2eb`. `WriteShiftHistory` validates/encodes before opening output, explicitly
closes to expose flush/close/rename errors, and cancels temporary output before
rethrowing. The existing I/O primitive, destructor contract and ten bounded
replacement attempts are unchanged. Both UI hosts consume this narrow helper.
The header now supplies I/O/writer declarations, so the Gac consumer removes its
duplicate direct includes of the unguarded vendor headers.

- exp acceptance: the existing private-desktop wx scene reproduces the bug before
  implementation and passes afterward, with all earlier cases retained. Its 56
  checks include actual TaskDialog error text, exact full ASS processing without
  rollback, unchanged old history, empty temporary-output set and normal exit.
  Accepted artifacts are `build-dir/artifacts/shift-history-save-error-accepted`;
  primary integration review inspected its result, locked-file observations and
  original error PNG. Aegisub/gtest-run built in RelWithDebInfo; all 2,767 C++ cases
  passed with two conditional skips and no failures.
- Gac acceptance: `build-gacui/shift-history-warning-fixed-ctest.log` records a
  fresh passing `gacui_shift_times_windows_http_automation`. The actual SDK-hosted
  message service exposes native windows and observed OK controls, not automatic
  decisions. Two load warnings verify exact text, processor ownership and modal
  disablement; malformed second entries publish no partial list, processing
  preserves the unreadable file and successful Clear restores recording. A real
  readable file lock then rejects final history replacement: the save-error
  window appears after exact subtitle commit, old history remains unchanged,
  temporary output is cleaned and OK restores normal owner/Undo behavior.
  All prior timing, frame, legacy-text and terminal-value assertions remain.
- Failure evidence remains in the original run artifacts. The first added Clear
  check observed an already-empty list before its queued action completed; it now
  waits within the same finite deadline for both empty list and removed file.
  No expected behavior or failing scenario was removed. The subsequent pre-fix
  lock scenario reached correct subtitle timing but no save message and left a
  temporary file; it remains failed, not relabeled as acceptance.
- Primary visual review inspected all three current SDK message BMPs: complete
  load warning text, save error text, icons and OK controls are visible. The
  expanded scene also ends with normal native shutdown and pristine subtitle
  history after Undo. The host's full C++ run has 2,811 passes, 23 conditional
  skips and no failures in `build-dir/shift-history-warning-cpp-results.xml`,
  under a 180-second limit. No new unit tests or file hash manifests were added.
- Static analysis scope: full-rule fixture clang-tidy succeeded before importing
  the shared save helper. Fresh full-rule analysis then ran out of system commit
  memory. Separate serial runs succeeded for the consumer with only path-sensitive
  analyzer checks excluded, and for the fixture with analyzer/readability checks
  excluded; configured modernize/performance checks found no new diagnostics.
  Full-rule fresh Gac analysis is not claimed. The helper itself received exp's
  full-rule changed-line analysis. A link attempt also failed with code 1102;
  the bounded developer-environment retry succeeded without changing configuration.
  Automation trials were restored OFF and production AegisubGac rebuilt.

Dynamic I/O failure injection covers final replacement denied by a read-sharing
lock, not independent physical flush/close faults. SDK notification-window/native
IO coverage is not a claim that every production Windows dialog/DPI combination
was tested. E2 calculation remains audit/preparation only in this batch.


### E2 preparation audit

Before extracting calculation, keep selection/style filtering and publication
with each host. wx selection iteration is pointer-set order; Gac reproduces this
using pointer comparison before its Start sort. Do not replace equal-Start
ordering with a new row-index tie-breaker. A pure helper should consume the
already ordered snapshots, not live dialogue pointers, styles or controllers.

The reviewed calculations agree on lead -> adjacency -> keyframes. Lead uses
the existing centisecond `agi::Time` integer conversion, int64 arithmetic and
collision limits before the final range check. Moving the range check before
collision limiting would reject currently rescued candidates. Adjacency uses
raw millisecond distances and the existing signed expression
`int(distance * bias + 0.5)`, including its asymmetric negative-distance behavior;
do not silently replace it with a different rounding function. Keyframe ties
prefer the previous frame, END uses closest-minus-one, and the appended final
video frame is part of the reference input.

wx negative-duration reporting and unconditional post-processing Commit differ
from Gac exceptions and no-op suppression. Gac revision/media availability and
history/preview publication are also host responsibilities. These differences
must not be flattened into an algorithm refactor. A subsequent exp-first change
requires arithmetic and ordering acceptance, not merely matching formulas in
source. This audit preceded the implementation accepted below.

### E2 implementation and acceptance

The exp-first `PrepareTimingProcessor` extraction consumes host-ordered timing
snapshots and explicit parameters, and returns detached start/end values. Both
hosts now avoid full-dialogue clones for this calculation. See
`docs/timing-processor-plan.md` for ownership and preserved arithmetic.

The wx input-transfer bug is an independent commit: `df9f46b49` introduced a
transfer call whose failure was ignored. The corrected apply entry keeps the
original dialog open, reports invalid input, and performs no preference save or
subtitle processing. It is separate from the calculation extraction; valid
input retains its original save-before-process ordering.

- exp full C++ acceptance: 2,774 passed, two conditional skips, zero failures,
  with a 180-second process limit. Seven necessary test-first calculation cases
  cover raw/centisecond boundaries, signed bias, supplied equal-start order,
  CFR/VFR keyframes, late overflow atomicity and invalid enabled groups.
- Fresh native wx acceptance in
  `build-dir/artifacts/timing-calculation-e2-final2` checks a ten-dialogue,
  three-style unsorted fixture plus a comment, complete literal ASS output,
  Cancel, invalid input, unchanged preferences and normal exit. Primary review
  inspected the actual error, retained invalid text and valid apply screenshots.
- Gac `gacui_timing_processor_http_smoke` passed in RelWithDebInfo. A second
  fresh run with `-CaptureDialogs` also passed, retaining literal combined
  lead/adjacency/keyframe and keyframe-only oracles, raw signed boundaries,
  collision-rescued lead overflow followed by atomic failure and correction,
  edit staging, Cancel/no-op, undo/redo, stale guards and preference checks.
  Both normal process exits are required. Primary review inspected both actual
  SDK-rendered timing-dialog images; all groups, labels and action buttons are
  visible. No form layout changes are included in E2.
- Full-rule clang-tidy succeeded for the exp calculation, wx adapter, calculation
  tests and Gac adapter through separate compilation databases. New
  modernize/performance findings were resolved; existing unrelated diagnostics
  remain outside the extraction.
- Gac full C++ acceptance: 2,818 passed, 23 conditional skips, zero failures in
  `build-dir/timing-calculation-e2-accepted-cpp-results.xml`, within the
  180-second process limit. The accepted run uses the configured
  `build-dir/tests-runtime` directory after the CTest fixture setup. An earlier
  incorrectly launched repository-root run failed on missing option fixtures
  and aborted; its log is retained, not counted as acceptance. exp was also
  rerun with its configured runtime directory and retained the same full-suite
  pass count. Automation trials were restored OFF and production AegisubGac
  rebuilt in RelWithDebInfo.

No Exact projection, shared rounding repair, reference-data normalization or
equal-start tie-breaker was introduced. Filtering, error presentation, media
snapshots, Gac no-op suppression and wx unconditional successful Commit remain
with their respective hosts. E3 has its separate exp-side boundary review below.

### E3 prerequisite and preparation review

`docs/shift-times-preparation.md` records the reviewed arithmetic, selection,
zero-time/frame, untouched-field and publication contracts. The approved
prerequisite is an exp-first overflow/atomic-failure repair: reject an
unrepresentable result, retain the original dialog/input, and change neither
subtitles nor shift history. Existing valid-input rounding remains unchanged.

Gac's outer int64 checks are not sufficient proof of safe frame conversion:
the legacy Framerate API can overflow or narrow before returning int. Explicit
checked mapping must preserve stored v1 phase and intermediate neighbors while
checking the final result. Legacy consumers and withdrawn Exact/grid projection
changes remain outside this opt-in scope. The calculation extraction followed
prerequisite acceptance and is recorded below.

The prerequisites landed in exp as `92c733622` and `20e409969`, then were
cherry-picked without unrelated exp changes. Gac opts its two frame conversions
into the checked API. The ten-million-frame E2E failed against the legacy adapter
with affected timings incorrectly clamped to zero, then passed with checked
conversion and independent representable timing literals. The accepted expanded
Shift HTTP scene also preserves all existing tests and adds nonuniform VFR,
late-row All-mode atomic failure, retained-dialog correction and Undo/Redo.

The Gac RelWithDebInfo full C++ run has 2,822 passes, 23 conditional skips and
zero failures in `build-dir/shift-checked-frame-cpp-results.xml`, within a
180-second limit after configured runtime fixture setup. The actual HTTP target
`gacui_shift_times_windows_http_automation` passed in 25.56 seconds with normal
exit. Primary review inspected its fresh standard/terminal dialog images and
SDK-hosted fixture error image; this is not a production application error-UI
claim. The changed Gac adapter and fixture passed separate full-rule clang-tidy,
with no new modernize/performance diagnostics. Automation trials were restored
OFF and production AegisubGac rebuilt. Detailed limitations and baseline failure
records remain in `docs/shift-times-preparation.md`.

### E3 shared preparation acceptance

`PrepareShiftTimes` in `src/shift_times_plan.h` now consumes complete ordered
start/end snapshots and selection flags with directed numeric settings. It
returns row edits and original one-based inclusive blocks. The helper landed
in exp as `d49927ec4` with wx as its first consumer, then was imported into Gac.
Parsing, direction/history amount, preferences, error presentation, identities
and document publication remain adapters. No empty-edit no-op policy was added.
`docs/shift-times-plan.md` defines the API; `docs/shift-times-preparation.md`
records preserved arithmetic, host distinctions and acceptance limits.

Six test-first calculation cases cover raw partial endpoints, clipping, scopes
and disjoint blocks, zero-time/frame distinction, VFR/large CFR results, late
failure and invalid inputs. Fresh exp full C++ has 2,784 passes/two conditional
skips; fresh Gac full C++ has 2,828 passes/23 conditional skips, both with zero
failures and 180-second process limits using configured runtime fixtures.

The existing native wx scene passed against the new adapter with complete
ASS/history and normal exit. Gac's entire expanded Shift HTTP scene passed in
27.48 seconds with normal exit. Primary review inspected this batch's current
wx and Gac images. An initial Gac scene failure exposed an uninitialized
selection-clear fixture query from `331e28637c`; that independent fixture bug
was corrected without changing shared search code or weakening assertions.
Failed evidence remains retained. Changed units passed full-rule static analysis
without new modernize/performance diagnostics. Automation trials were restored
OFF and production AegisubGac rebuilt. E4 is the next independently reviewed item.

### E4 foundation and boundary acceptance

The independent wx/Gac audit found a common coordinate contract, not a common
preview transaction. Raw and normalized plain positions are UTF-8 bytes;
only cross-row projection uses existing ICU character-boundary counts. Gac UTF-16 adaptation,
wx text-control adaptation, active exact raw positions and operation-specific
caret publication remain distinct. `docs/override-selection-reuse.md` records
the units, reset/write-state invariants and phased scope.

Gac already contained the per-line relocation from `03183e2db`, while exp still
had a duplicate local editor. Exp now relocates those primitives in `6926cbcfc`,
preserving the font-name policy from `ee1353a22`. Gac reconciles only that
primitive portion; it does not import unrelated exp join/font changes or make
an empty duplicate cherry-pick. No generic batch callback was added.

Fresh exp full C++ has 2,784 passes/two conditional skips and zero failures.
The native font-name scene passed under both localized-name preferences with
complete multi-row ASS/style/metadata, preview/Cancel and normal exit. Primary
review inspected current size-only, preview and localized-family dialogs.
This is font-path coverage, not a new native wx toggle/color scenario.

The audit also found a Gac-only legacy font endpoint bug from `72515628c2`:
UTF-16 selection end was mixed with a UTF-8 insertion delta. `05f524d06`
captures both endpoints as bytes. Its test-first multi-row Unicode/emoji
app-process scene checks text, identities, metadata, source preservation and
one-step Undo/Redo ranges. The corrected baseline failed on the bookmark;
the fix passed. An initial test copy allocated fresh Ids and was corrected to
snapshot AssDialogueBase without removing identity assertions. All failed
artifacts remain. The production chooser uses ApplyFontSelection, so this
legacy API case is not native chooser-range coverage. See
`docs/gacui-font-override-selection.md`.

After reconciliation, Gac full C++ has 2,828 passes/23 conditional skips and
zero failures in `build-dir/override-foundation-e4-cpp-results.xml`, with
configured runtime fixtures and a 180-second process limit. The entire
`gacui_editor_smoke` passed in 22.36 seconds and completed normally; current
evidence is in
`build-gacui/artifacts/gacui-editor-a3945f31bb374236bbe002c31b375856`.
Primary review inspected its actual SDK color dialog image. Changed units
received separate full-rule clang-tidy with no new modernize/performance
diagnostics. Production AegisubGac rebuilt; automation trials remain OFF.

Data-only position capture/remapping is accepted. Immediate toggle and color have
operation-specific range/caret results. Font insertion-point reads,
pristine-versus-rendered sets, identity guards and preview restore/publication
remain separate host policies.

Position capture for immediate toggle/color was prepared separately.
Verification exposed a legacy tag-interior prefix-counting defect and
a separate wx native selection-cache defect during color previews. The approved
sequence is independent exp bug commits, applicable Gac ports, then capture
integration and fresh acceptance. Existing prefix counting is not always a
visible-text ordinal; the corrected units and detailed repair/verification gates
are in `docs/override-selection-reuse.md`. Font policies remain host-owned, but
font multi-row preview/Cancel/Undo is affected by the shared counting repair and
must be verified before that repair is declared accepted.

### E4 data-only capture acceptance

Exp `4a0c352ee` supplies `OverridePosition` with an original raw/plain byte pair
and one existing ICU projection count. Active lookup returns the frozen pair;
other-row lookup delegates to the existing remapper. wx and Gac capture before
their immediate toggle/color loops, without merging native conversion, write
policy, color alpha/reset/caret handling, history or font preview ownership.
No additional parser, callback framework or revision state was introduced.

The necessary three capture tests were written before implementation and retain
independent literals. Their tag-interior counts use the separately accepted
repair. Exp full C++ passed 2,789 tests/two conditional skips, and both complete
native override scenes passed. Gac full C++ passed 2,833 tests/23 conditional
skips, with no failures and finite 180-second isolated-desktop runs after
fixture setup. Actual configurations were RelWithDebInfo using existing caches.

The entire enhanced Gac editor smoke passed in 4.20 seconds, checking Unicode
multirow toggle/color through actual controls, raw events/Ids/metadata, source
preservation and one-step Undo/Redo. Its fixed ranges are 9..14 -> 14..19 and
color caret 21; these app-process events are not all independent OS input.
The production tag-interior font HTTP/owned-input scenario also passed without
extracting font's preview lifecycle. Production AegisubGac built; automation
trials remain OFF. `docs/override-position-capture.md` separates wx and Gac
evidence, current artifacts and the remaining policy boundary.

The separate screenshot-infrastructure repair preserved actual pre-Present
copying and added finite nonblocking GPU readiness handling. The original broad
font HTTP scenario and representative font/style/color/editor scenes now pass
without CDB; diagnostics and visual coverage are recorded in
`docs/gacui-capture-readback.md`. No subtitle or timing algorithm belongs to that
test-infrastructure repair.

### G5 About and Text Import event ownership

AboutDialog and TextImportOptionsDialog use the existing Gac-local
EventConnections instead of duplicate vectors and attachment templates. About
retains close-before-detach; Text Import retains deactivate, clear completion,
close, restore focus, then detach. Each constructor installs the owning window
before its first subscription, and the connection member is destroyed before
that window. Explicit DisconnectAll remains at the original teardown point.
No XML, callbacks, keyboard policy, option persistence or shared helper changed.

Both affected native targets and AegisubGac build in RelWithDebInfo. Full-rule
clang-tidy introduced no owned modernize/performance warnings. Fresh standalone
About and TXT native scenes passed with normal exit after GPU availability
returned. Original About credits/footer and TXT draft/options captures were
reviewed. About covers repeated modal close/reopen and owner teardown; TXT covers
actual chooser, canceled import, changed reader settings, Unicode content,
Undo/Redo and persistence. Their artifacts are respectively under
`build-gacui/artifacts/gacui-about-http-61f28cfef27f408dab66ca1fcd6da824`
and `build-gacui/artifacts/gac-restored-validation/gacui-automation-txt-http-c8099f4b89414ea39be412c9ad26797a`.

The fresh actual Workspace About route also passes:
`build-gacui/artifacts/gacui-about-workspace-http-dc5d05154cd1455a85bd66d01a74388e/result.json`.
The fixture supplies the real file service required by Automation integration.
Its startup waits for the owner rather than an unopened menu's cached disabled
item; actual Help opening still must refresh and expose an enabled About item
before the real native click. CDB and observations confirmed a live UI message
loop, not a GPU deadlock. All menu, modal, 48-line content and active-owner teardown
assertions remain unchanged. Original About image and intact footer were reviewed.
The consumers remain separate atomic reuse commits, not a shared-layer change.
### G5 Preferences event ownership

PreferencesDialog now uses the existing Gac-local EventConnections collection.
The generated PreferencesWindow enters member ownership before the first event
subscription; constructor unwinding can therefore detach against live sources.
The connection member follows the owning window and font picker, so reverse
member destruction detaches before source disposal. The normal destructor keeps
its original deactivate, font-picker reset, close, then disconnect order. All
callback bodies, registration order, saving/default-restoration rules and XML
layout remain unchanged; the shared helper itself is unchanged.

Fresh RelWithDebInfo native evidence under
`build-gacui/artifacts/g5-preferences-manager`:

- `gacui-preferences-http-d7ab9002d0fa4a289f3c454a4e8d0907`: complete Preferences,
  invalid input, Apply/Cancel/OK/reopen, Restore No/Yes, readonly pages and complete
  persisted-tree/document/draft/selection preservation; normal exit.
- `gacui-preferences-http-81eb67d90d6240f7b770c00ac44b2c5b`: actual ASS/Exact/Frame
  and Jump time consumers, raw metadata and UTF-16 selection; normal exit.
- `gacui-preferences-http-8b2266b7c0764d48b1a9bc7b4a056ba7`: native linked-media
  labels, checkboxes, save/cancel/reopen and default restoration; normal exit.
- `gacui-preferences-http-0d31d1134f924a72ad9676618acd9567`: actual child font
  picker Accept/Cancel and return to grid preferences, realized fonts, viewport
  anchoring and complete owner invariants; normal exit.

Primary original-image review covered General, scrolled Interface, the child
font chooser and returned grid-font form. Controls and footer remain contained;
this is a connection-ownership change, not new font catalog capability. The
captured Preferences chooser had retained its initial cold catalog model;
its ordinary constructor already calls `BuildGacFontFamilySelectionModel()`.
Accepting raw face/size in this run did not prove adoption after publication.

Production and affected native targets build. Full-rule clang-tidy on the changed
Preferences CPP exits zero with 28 owned warnings and no owned modernize/performance
findings. The full fresh isolated-desktop C++ run passes 2866 cases with 23
conditional skips and no failures, recorded in
`build-dir/g5-preferences-manager-full-desktop.json` and its result XML. Tests were
not changed or relaxed, and no new unit tests were added for this reuse.
### G5 Style Manager event ownership

StyleManagerDialog now uses the same existing Gac-local EventConnections. All 19
GUI registration sites retain their event source, callback body, captures and
order; loop-based registration still creates the same handlers. The connection
member occupies the old vector slot, after both windows, child dialogs and import
worker, and before the activation scopes. Both generated source windows were
already in member ownership before their first subscription.

The destructor retains activation deactivation, owner restoration, import
cancellation, child reset, worker join, completion clearing, editor reset and
synchronous prompt/manager WM_CLOSE before explicit DisconnectAll. Document signal
connections remain owned by activation, not the GUI event collection. The existing
external-owner lifetime requirement is unchanged. Independent source review found
no difference after reversing the mechanical connection replacements.

Fresh normal-exit native/runtime evidence under
`build-gacui/artifacts/g5-preferences-manager`:

- `gacui-style-manager-42bbad09095b4325b86488793a2b5795`: all five representative
  catalog, transfer, duplicate/history, storage/current edit/reorder/clean,
  import/clipboard, nested prompt and close/retirement scenarios pass.
- `gacui-automation-manager-http-15f09ef76488474da8b8acbba19ee2c7`:
  actual SDK collision No/Yes, one transaction with Undo/Redo, modeless update,
  nested Edit Cancel, production singleton/close/reopen and dirty owner Exit.
- `gacui-automation-txt-http-dc28a17d338d4a68822356b0201af843`:
  actual file chooser and reader cancellation, accepted TXT settings/import and
  complete document/history preservation across the child-dialog path.
- `gacui-workspace-dfb9b68270f64552b89c6dda0368daf3`: all 28 Workspace cases pass,
  including `WorkspaceNativeStyleManagerRoutesPreserveDraftAndModelessOwnership`
  and actual modal child return/deferred exact-instance retirement.

Primary visual review covered initial/minimum manager, new-catalog prompt and
readable Clean preview with its existing scrollbars. Lists, actions and footers
remain contained; no XML layout or preview content was changed. The affected
native targets and AegisubGac build in RelWithDebInfo. Full-rule clang-tidy reports
152 owned Style Manager warnings and no owned modernize/performance findings.
The same fresh full C++ run records 2866 cases, 23 conditional skips and zero
failures. No assertions or deadlines were relaxed and no new unit tests were added.

### Ordinary font chooser: adopt asynchronous catalog readiness

The custom chooser introduced in `9cd99e3939fa1ac225595583a55a7f7375de3ae2`
retained the constructor's selection model for its entire lifetime. A cold
localized-name lookup starts the asynchronous platform catalog and supplies GDI
fallback choices; subsequent publication did not update the open chooser.
The shared cache already publishes autonomously. Its generation is an
invalidation epoch, not a readiness counter, so no shared-cache change is needed.

Only the ordinary face/size constructor now owns a scoped UI readiness timer.
It checks the nonblocking snapshot while open and stops after adoption or close.
An open family dropdown defers replacement. Adoption rebuilds family choices
and catalog-derived information, retains the original vertical mode/capability,
and preserves GDI choices for an empty ready snapshot. It does not rewrite raw
face/size text, caret, checks or invoke preview/commit hooks. Explicitly supplied
models remain frozen because Editor hooks retain their own model and family IDs.
That wider live-preview boundary needs coordinated host/model work before it
can adopt a new snapshot.

The native `-FontCatalog` Preferences scenario gates only the timing of a real
`CreatePlatformFontFamilyCatalogSource()` build. The old production implementation
fails after ready publication with the same window still reporting unavailable.
The final run under `build-gacui/artifacts/gac-font-catalog-final`,
`gacui-preferences-http-7777164cb70e405f8bcff2c67b307d50`, passes:

- `ColdFontCatalogPublishesWithoutWaitingLookup`: unchanged invalidation epoch,
  autonomous real publication, same native window, exact Courier New information
  and an adopted ordered list equal to a separately constructed warm chooser.
- `FontCatalogPopupDefersListReplacement`: every label/order and information/status
  remain unchanged across a bounded 250 ms interval while the popup is open.
- `FontCatalogReadyPreservesInvalidDraftAndCaret`: literal `1.234` size stays
  invalid, step/accept stay disabled, and face selection plus styles survive.
- `FontCatalogClosedWindowIgnoresLatePublication`: Cancel precedes the second
  publication; no reopened window, option write, parent draft or document change.
- `FontCatalogReopenUsesReadySnapshot`: ready reopen without a third build, with
  parent Cancel discarding accepted font drafts and preserving stored options.

The run exits normally and records twelve state/image boundaries, complete
option bytes, source/final ASS events, history, owner draft/caret and native IDs.
Primary review of fresh cold, ready-invalid and warm original images confirms
contained controls/footers and readable catalog/validation information.

Existing RelWithDebInfo regressions also pass with normal exits:

- Preferences full: `gacui-preferences-http-6bd737a73f2240638f433ee9d5c7fe92`.
- Grid font: `gacui-preferences-http-ad3059d832c5421b8229d50ca622d8e0`.
- Real Windows font HTTP: `gacui-automation-font-http-f1a7b6f6c56b44a9a72553c67f3d8451`.
- Supplied-model native picker: `gacui_font_picker_smoke`, recorded in
  `build-gacui/gac-font-catalog-explicit-model-ctest.log`.

Full C++ verification records 2866 cases (2843 passed, 23 conditional skips,
zero failures) in `build-dir/gac-font-catalog-full-desktop.json` and its XML.
Full-rule clang-tidy exits zero for both changed CPP files; 85/121 owned warnings
remain, with no owned modernize/performance findings. Testing uses isolated
inactive desktops and finite deadlines. No SDK/shared production files or new
unit tests are included in this increment.

### Editor font chooser: one model for selection, preview and commit

Editor now opts into ready-catalog adoption through `FontCatalogMode::FollowReady`.
The explicit constructor still defaults to `Fixed`, including injected-model
fixtures. The Gac-local `FontPickerHooks` receives the current model alongside
the selection; the shared wx callback DTO and document APIs remain unchanged.
Editor no longer captures independent model copies in its preview/commit hooks.

The chooser owns an immutable model snapshot. Each external preview retains
that snapshot for its call; Accept retains one snapshot for selection calculation,
preview and commit, even if a callback closes the picker. This avoids repeated
copies of the family list and dangling model references. Adoption defers during
Accept and clears the earlier cold family-change flag without changing current
weight/italic or explicit provenance. Publication alone neither rewrites the
draft nor re-runs a preview; the next deliberate family choice may use ready
variant policy. Informational style-name interpretation on deliberate Accept
continues to use the existing shared rules.

Native testing also found an independent keyboard defect introduced by
`9cd99e3939fa1ac225595583a55a7f7375de3ae2`: the window handler recognized only the
family popup, so variant-popup Enter accepted the whole dialog before applying
the pending variant choice. `995404fc0` fixes this independently: variant Enter
commits the selected list item and closes only its popup; Escape closes that popup.

Fresh evidence under `build-gacui/artifacts/gac-editor-font-ready`:

- `gacui-automation-font-http-a23cf09c5a77496aa8c645def15d0722`
  passes the eight `-FontCatalog` groups with normal exit:
  `EditorColdCatalogPublicationIsInformational`,
  `EditorOpenPopupDefersReadyCatalog`,
  `EditorReadyPreservesInvalidRawCaretAndChecks`,
  `EditorReadyRealFamilyVariantPreviewCancelRollback`,
  `EditorAdoptedListMatchesSameSnapshotWarmPicker`,
  `EditorClosedPickerIgnoresLatePublication`,
  `EditorWarmReopenMatchesAdoptedFamilies`, and
  `EditorReadyCommitUsesOneUndoRedoTransaction`.
- The real Windows source is gated only in timing. Already-previewed
  `\fnCourier New` events, raw invalid `1.234`, style checks, UTF-16 carets,
  selected rows, revision and history survive publication. Complete ordered
  popup labels remain frozen across 250 ms, then the same native window adopts
  ready information. An independent warm reopen before invalidation matches
  the adopted list and the same generation/build1/completed1 snapshot.
- Actual ready family/variant navigation previews
  `\fnCourier New\fs31\b1\i1` without history, and Cancel restores source
  events/bookmarks. Later native acceptance commits
  `\fnCourier New\fs36\b1\i1\u1` as one Undo/Redo transaction. A second cold
  build publishes only after cancellation; no third build occurs on reopen.
- Warm font HTTP: `gacui-automation-font-http-5a00a6b044e04be5b2f3a22ba2f164bd`.
- Tag-interior HTTP: `gacui-automation-font-tag-interior-http-12f5215bc70f4d7c940b1b560a1ea3d2`.
- Preferences cold-catalog regression:
  `gacui-preferences-http-fd3a7160aaf247fc897bf3f1348d525d`.
- `gacui_font_picker_smoke` passes; injected Fixed callbacks compare catalog
  identity and complete ordered choices with independent fixture expectations,
  then consume the supplied model. Existing reentrant close coverage remains.

The explicit Courier New variant scene proves native interaction and document
transactions, but does not by itself distinguish a stale callback model: explicit
B/I writes do not require catalog resolution. Callback snapshot pairing is
additionally established by independent source/lifetime review and the Fixed
delivery checks; do not describe those explicit ASS tags as standalone proof.

Primary review of fresh ready-invalid, ready Bold Italic and commit-preview
original images confirms readable information, retained error text and contained
controls/footers. Full fresh isolated C++ verification records 2866 cases,
2843 passed, 23 conditional skips and zero failures in
`build-dir/gac-editor-font-full-desktop.json`. Full-rule clang-tidy completes for
both production CPPs and both changed fixtures. No new modernize/performance
findings occur; Editor's existing unrelated value-parameter finding remains.
Automation Trial is restored OFF and production AegisubGac builds. No new unit
tests, shared production changes or SDK modifications are included.

### G5 Search Results event ownership

SearchResultsDialog now uses the existing Gac-local EventConnections collection
for its five UI registrations. Registration order and callback bodies stay the
same. Document CommitDetails remains a separate signal connection; keyboard
routing and virtual-row Rendering handlers retain their existing owners.
Normal teardown still disconnects document commits, releases keyboard routing,
disconnects UI handlers, closes the live window and destroys its control tree.

The window owns the generated layout before any UI registration. This matters
because EventConnections also disconnects during constructor unwinding: event
sources must outlive that member cleanup. The change adds no window framework,
new layout, shared-code extraction or document publication policy.

Fresh RelWithDebInfo native full-search evidence:
`build-gacui/artifacts/g5-search-log/gacui-search-replace-full-http-68aae37d409b412683571acb404df9ee`.
All fourteen assertion groups pass with normal exit, including report close and
reopen, real Copy/double-click navigation, targeted rematching, orphan/stale
reconciliation, stable IDs, virtual scrolling, resize, replacement columns and
Undo/Redo. This is the full scenario; the separate continuation-only suite was
not run for this connection migration.

Primary reviewed fresh Search Results and Replace Results original captures
3/4. Match/replacement highlights, scrollable columns, report status and footer
controls remain readable and contained at the captured sizes. Existing column
elision and horizontal scrolling remain part of the resizable report behavior.
Full-rule clang-tidy on search_results_dialog.cpp exits zero with no owned
modernize/performance findings. The complete fresh C++ run records 2866 cases,
2843 passed, 23 conditional skips and zero failures in
`build-dir/g5-search-log-full-desktop.json`. Affected targets and production
AegisubGac build; Automation Trial is restored OFF. No tests or assertions changed.

### G5 Log Viewer event ownership

LogViewerDialog now uses the existing EventConnections collection for seven
window/control registrations. The log emitter subscription, activation lifetime,
delayed MainAsyncIfAlive delivery and virtual-row Rendering handlers retain
their existing ownership. Normal teardown still detaches the emitter, sends
synchronous WM_CLOSE for a live window, then disconnects UI handlers.

The generated window owns the controls before registrations begin, so member
connection cleanup during constructor unwinding runs while its event sources
are alive. Registration order, filtering/find behavior, persistent log history
and XML layout are unchanged.

Fresh RelWithDebInfo native evidence:
`build-gacui/artifacts/g5-search-log/gacui-log-viewer-http-956da957f33344b0800ab44ad3096b03`.
All three representative groups pass with normal exit: no-subtitle app/log and
one-window reuse; four actual producer threads, 360 deterministic batch entries,
ring rollover, active detach/reopen history and 400 physical-line matches;
severity thresholds, case-insensitive filtering/find, multiline continuations
and virtual scrolling; valid persisted history with malformed-field handling.

Primary reviewed all three fresh original captures: Find highlighting and
navigation, filtered virtual-list scrolling and recovered history rows. Toolbar,
status, scrollbars and footer remain contained; long log lines retain horizontal
scrolling. Full-rule clang-tidy on log_viewer_dialog.cpp exits zero with no owned
modernize/performance findings. The same fresh full C++ run records 2866 cases,
2843 passed, 23 conditional skips and zero failures. Affected targets and
production AegisubGac build; Automation Trial is restored OFF. Tests and finite
native process deadlines remain unchanged. No shared production or SDK changes
are included in either G5 increment.

### G5 Color Picker event ownership

ColorPickerDialog::Impl now uses the existing EventConnections collection for
its control, pointer and drawing registrations instead of a private detach
vector and Listen wrapper. Callback bodies and event order are preserved.
Sampling cancellation, native-window listener removal, activation lifetime,
preview rollback, deferred completion and focus restoration keep their own
responsibilities. Explicit disconnection remains at the end of that teardown.

The window is declared before the connection collection. Six constructor-only
drawing elements are installed in their window compositions before Rendering
registration, so recorded event sources remain owned during constructor
unwinding. These long-lived drawing elements differ from virtual-row renderers;
no general rendering-handler ownership policy is introduced.

Fresh RelWithDebInfo evidence:

- `gacui_color_picker_smoke` passes all five existing groups in
  `build-gacui/artifacts/gacui-color-picker-3e7280f402134c0480fbf0161b3148d3`:
  ancestor allocation, channels/hex/alpha/preview/commit, spectrum/recent/cancel,
  owned sampling failure/lifetime, and inline Unicode/history/save.
- Native color HTTP passes all three groups and exits normally in
  `build-gacui/artifacts/g5-color-progress/gacui-automation-http-3a8763f36d1d4c3a88a386336eeb2523`.
  RGB input leaves alpha independent, Cancel does not commit, and ASS BGR plus
  alpha acceptance completes once.
- Primary reviewed fresh no-alpha form and edited-alpha HTTP original images.
  ASS RGB and alpha remain separate; channel controls, spectrum and footer are
  contained. Color math, serialization and XML layout are unchanged.

Changed-line formatting and full-rule clang-tidy completed without owned
modernize/performance findings. Full fresh C++ results are 2866 cases,
2843 passed, 23 conditional skips and zero failures in
`build-dir/g5-color-progress-full-desktop.json`. Affected targets and production
AegisubGac build; Automation Trial is restored OFF. Existing tests and deadlines
remain unchanged; no shared production or SDK code is modified.

### G5 Progress Dialog event ownership

ProgressDialog::Impl now uses EventConnections for its three dialog handlers.
The collection is declared after the owned window/control fields, so constructor
unwinding disconnects before destroying event sources. Normal destruction still
stops the timer before explicitly disconnecting dialog handlers.

The owner WindowClosing blocker uses a separate Run-local collection. Its
lifetime remains one task invocation, with the existing finish order: stop timer,
detach owner blocker, clear running, and repost quit when required. Cancellation,
worker joining, accepted callback draining, modal cleanup, error precedence and
owner availability remain the existing progress responsibilities.

Fresh RelWithDebInfo evidence:

- `gacui_progress_smoke` passes all nine existing groups in
  `build-gacui/artifacts/gacui-progress-e42dd54debab4de08d24c25e25a39772`:
  tooltip/control lifetime, worker/native-state presentation, retained logs and
  reuse, cancel/native close waiting for worker exit, error-versus-cancel
  precedence, worker caller marshalling/unavailable owner rejection, reentrancy
  and lifetime callback draining, real read-only font consumer, and
  `ProgressShutdownDrainsAcceptedCallbacksAndRepostsQuit`.
- The real Lua macro HTTP suite passes twenty-one checks with normal exit in
  `build-gacui/artifacts/g5-color-progress/gacui-automation-http-c656fd1e4f0a402ca6bde35784727279`.
  `RealPositiveProgressCancelNoStagedPublication` exercises the actual running
  progress Cancel button and verifies complete subtitle events, revision and
  history remain unchanged after cancellation.
- Primary reviewed the fresh running Native progress original image
  `automation-3.bmp`: title/message, progress bar, scrollable log area and Cancel
  remain readable and contained. This is visual acceptance of that captured
  running state; the other lifecycle states are covered by native assertions.

Changed-line formatting and full-rule clang-tidy completed without owned
modernize/performance findings. Both native suites pass in
`build-gacui/g5-color-progress-native-ctest.log`. The same fresh complete C++ run
records 2866 cases, 2843 passed, 23 conditional skips and zero failures.
Production AegisubGac builds with Automation Trial restored OFF. No existing
assertions/deadlines, task policies, layout, shared production or SDK files are
changed in this increment.

## Backup reuse boundary

Automatic Backup reuses the existing Preferences pending-form/Apply/defaults
flow and native `FileDialogService::RequestSelectDirectory`. Its controls and
checkbox-dependent availability remain in XML/`ez:Layout`. The accepted-load
consumer is a small Gac hook before document adoption, copying the original
source rather than serializing editor state. Candidate-relative path resolution
uses a local `agi::Path` copy; it introduces no global token mutation or shared
backup controller. See `gacui-preferences-port.md` for semantics and validation.

Periodic/change-triggered autosave remains a separate increment. Before reuse,
identify permanent commits independently of reversible font previews and retain
an immutable save snapshot. Presentation revisions and ordinary Save are not
suitable substitutes for that boundary.

## Committed content and detached save snapshots

`SubtitleDocument::CommittedRevision()` advances for committed subtitle edits,
Undo/Redo, loading and document replacement, including edits coalesced into one
history entry. Temporary font preview, preview cancellation and no-op acceptance
leave this clock unchanged while the existing presentation revision continues to
refresh the display. The receiving document retains its own clock during Adopt.

`CreateSaveSnapshot()` makes one owned AssFile copy on demand on the document-owner thread. It preserves current
Info, styles, dialogue metadata, attachments, extradata and project properties.
When a font preview is active, a temporary source-pointer index replaces only the
still-matching preview text in the copy with its pristine committed text. It does
not retire the live preview or change history, selection, caret, dirty state or
source path. Later edits cannot alter the detached saved content. Background writers receive this owned copy rather than borrowed live document rows.

The content clock describes subtitle commits. Project/view properties modified
without a content commit remain included in the next snapshot; they do not turn
frequent video-position changes into new subtitle edits. The shared AssFile copy
and core ASS writer remain the existing serialization path. This increment adds
one document clock and an on-demand temporary index, with no persistent full-file
cache or GUI-specific save controller.

Periodic recovery-file saving now consumes this boundary through the existing
timer and background-write facilities, as described below. Save-on-every-change
remains a following step:
wx writes the original file and marks the written revision saved there, so it
must keep its distinct publication and history semantics.

### Save snapshot acceptance

The extended native font-picker scene passes all eight named groups with normal
exit in 4.85 seconds:
`build-gacui/artifacts/gacui-font-picker-badf8a4dca6a4e2fa790ae25a9886b96`.
Its three new groups are
`CustomFontSaveSnapshotExcludesNativePreviewWithoutRetiringIt`,
`CustomFontSaveSnapshotsPreserveDirtyPermanentStateAndDetachFromLaterEdits`, and
`CustomFontSaveSnapshotDocumentReplacementAndEmptyBoundary`.

The dirty preview artifact contains temporary `\fs45` tags in both selected live
rows; `font-dirty-preview-snapshot.ass` retains their permanent Unicode edits
without those tags. Independent fixture literals and actual shared-writer output
check all events, styles, Info, attachments, extradata and project properties.
Nonserialized automation settings and extradata allocation state have separate
nonempty literal and source-preservation assertions. Captures also preserve live
row identities/addresses, dirty/history, caret/selection, revisions and source
bytes. Held copies remain unchanged after further native preview and acceptance.
The scene verifies coalesced edits, no-op, Cancel, Undo/Redo, Save, New/Load/Adopt
and empty-document rejection without changing existing deadlines.

Existing editor and style-editor native regressions pass. The latter exposed an
older fixture readiness omission: independent commit `73c1bc2` adds one call to
the existing bounded owned-window task barrier, retaining all original checks.
Its final successful scene is
`build-gacui/artifacts/gacui-style-editor-3cc688555af54d06ae93e8710d2f5cc9`.
The complete C++ suite reports 2866 cases, 2843 passes, 23 conditional skips and
zero failures/errors in `build-dir/gac-save-snapshot-full-desktop.json`.

Primary reviewed the fresh original native preview capture and the concrete live
and detached ASS artifacts. RelWithDebInfo AegisubGac builds with Automation Trial
OFF; changed-line formatting and clang-tidy complete with no new owned modernize
or performance findings. The shared history, writer and SDK remain unchanged.

## Periodic snapshot consumer

PeriodicAutosave remains a Gac host adapter without widget types. Workspace
owns it alongside the document and supplies the existing timer and short status
callback. It keeps only an in-flight flag and the last successfully written
committed revision; these represent independent transitions. The timer captures
one save snapshot and absolute destination on the UI thread. The worker receives
owned values and posts completion through a weak lifetime state.

Reference relocation reuses the exp-first shared project_save_references helper
on that same snapshot. No second AssFile clone, GUI save controller, persistent
full-file cache or Gac-specific duplicate reference algorithm is introduced.
The live document, global path tokens, ordinary save semantics and source file
remain outside recovery-file publication. Failed publication does not advance
the successful revision and can retry at the next real timer tick.

The Preferences folder picker now shares one host method between original-source
Backup and periodic AutoSave. Its native chooser still modifies only pending
text and checks dialog lifetime and show generation before publication. XML
retains enabled-state and layout ownership; the interval reuses NumericSpinner.

### Periodic consumer evidence

The final twelve-group native scene, exact recovery/reference oracles, original
visual review, fresh persistence processes and complete C++ gate are recorded in
`gacui-preferences-port.md`. Independent lifecycle and assertion reviews
found no remaining critical gap after the ASS Format oracle was strengthened.
Changed handwritten C++ files complete clang-tidy; final periodic, workspace and
HTTP fixture passes have no owned modernize/performance findings. The inherited
exception-pointer copy warning in the editor lies outside this increment.

EasyLayout fills its direct payload composition. Keep column constraints
compatible across rows in one grid, and use an ordinary Bounds payload when a
nested control needs a compact fixed width inside a growing column. This keeps
layout ownership in XML without duplicating numeric behavior or adding widget
logic to the periodic adapter.

## Remaining dialog event ownership

Attachment Manager, Timing Processor, Font Collector and Single Choice now use
the existing Gac-local `EventConnections` collection. Their callbacks and
registration order remain unchanged. Each destructor explicitly disconnects at
its former detach-loop position, after its own close/focus handling. The
Attachment Manager's document signal remains a separate scoped connection.

Font Collector owns its window before registering the first event. This keeps
the event source alive until collection cleanup even when construction throws;
the other three dialogs already had this ownership order. No activation scope,
modal-window framework or shared signal abstraction was changed.

The 2026-10-15 validation used MSVC RelWithDebInfo with both hosts and the Gac
automation trial enabled. `gacui_workspace_smoke`, `gacui_style_manager_smoke`,
`gacui_attachment_manager_http_smoke`, `gacui_timing_processor_http_smoke` and
`gacui_font_collector_http` passed. The existing scenarios exercise track/FPS
choices, cancellation and focus restoration, attachment edits, timing edits and
font collection through their real owners. Fresh original captures were
inspected; no layout change is intended or claimed. The four changed C++ files
completed clang-tidy with no new modernize/performance diagnostic on changed
lines. Runtime logs, captures and supervision results are retained under the
validation build's `artifacts/component-reuse` and normal smoke artifact roots.

## Staged save writer reuse

`StagedSubtitleWrite` is a Gac-local owner of an unpublished temporary file. It
shares format dispatch, ASS write options and ASS UTF-8/NUL validation between
`SubtitleDocument::SaveAs` and `SaveEveryChange`. Construction precedes writing
so write/validation exceptions still clean up the temporary file. The helper
does not own publication or a generic save transaction.

The callers retain their temporary-file naming, encoding and UI-state inputs,
snapshot/reference preparation, fingerprint checks, generation/stop checks,
locks and final rename. Saved revisions, filename changes and notifications
remain after successful publication at their original sites. Periodic recovery
files are not redirected through this original-file workflow. No cross-host
shared implementation was changed.

The 2026-10-15 RelWithDebInfo validation passed `gacui_editor_smoke`, including
`ModelSavePreservesMetadataExtradataAndUnrelatedRows`,
`ModelFailedSaveRetainsPathDirtyHistoryAndSourceBytes` and
`ModelSaveRejectsExternalChangesWithoutLosingEdits`. The native Preferences
`-AutosaveEveryChange` scenario passed all 18 recorded assertions. The controlled
final `-ExternalChanges` and real-entry `-GeneralSaveUi` runs passed 43 and six
assertions respectively, including normal process exit. Their initial failures
were retained: a picker-loading timeout before saving, and a startup observer
gap between two script-loading windows. Neither timing issue is claimed fixed
by this extraction.

The complete `test-aegisub` target exited successfully: 2728 reported cases,
2695 passed, 33 skipped by existing optional-backend/runtime conditions, and no
failures. All three changed writer C++ files completed clang-tidy without a new
modernize/performance diagnostic on changed lines.

The initial native-input `-Srt` scenario failed after 12 assertions on both the
exact tracked baseline `71d14bc902fe` and the extraction candidate. Both wrote
identical SRT bytes containing an unfinished override prefix during character-
by-character input; the completed override was then classified unsavable.
The subsequent correction in `docs/gacui-srt-workflow.md` identifies the test's
input-boundary error: multiple live commits were treated as one atomic edit.
It preserves the production policy and original source-byte assertion, uses a
single native paste for that atomic case, and separately verifies the eligible
prefix and ineligible closing-brace commits. The restored final scenario now
passes all 31 cases; the original failures remain retained evidence.

The validation build retains initial results, paired baseline/candidate results,
the exact restored patch comparison, build logs and GTest XML under
`artifacts/component-reuse`. `validate.ps1 -Phase core` and
`compare-save.ps1 -Phase candidate` there reproduce the bounded runs from the
repository root with freshly built binaries.

## Preferences HTTP support ownership

`gacui_preferences_http_support.ps1` now owns `Preferences-Evidence` and
`Preferences-ConfigDiff`. The runner explicitly loads this support file before
the scenario scripts. The two function bodies are unchanged from their former
CommandsBar-prefixed definitions; eleven scenario files now call the neutral
names. CommandsBar-specific configuration stripping, capture orchestration and
workflow behavior remain with that scenario.

The config comparison still distinguishes missing fields, nulls, value types,
case-sensitive strings and array positions. Evidence JSON encoding, assertion
IDs, native capture checks and process/request deadlines are unchanged. A
controlled 46-check artifact comparison verified function-body equivalence,
exact caller-only migrations, literal config-diff edge cases and identical
Unicode evidence bytes; it is supporting evidence, not a replacement for E2E.

On 2026-10-15 the RelWithDebInfo native HTTP runner passed all eleven affected
scenarios with normal fixture exits: `-CommandsBar`, `-MarginSpin`,
`-TranslationPreferences`, `-FastJump`, `-AudioPlayback`, `-AudioDisplay`,
`-AudioParameters`, `-AudioColors`, `-AdvancedMedia`, `-AdvancedProvider` and
`-Discord`. Existing assertions were not loosened and no new unit-test suite was
added. The validation build retains per-scenario results and request/capture
artifacts under `artifacts/component-reuse`; its `validate.ps1 -Phase preferences`
replays this bounded serial batch from the repository root.

## Script Resolution integration

The component reuse work is integrated with the Script Resolution changes from
`d7775465`. The new scenario calls `Preferences-Evidence` and
`Preferences-ConfigDiff`; its dedicated 32-case contract and independent
missing-LayoutRes fixtures remain unchanged.

The ordinary Preferences and workspace fixtures now state their authored
LayoutRes. The workspace fixture also states its YUV4MPEG provider's TV.601
matrix and selects Never for unrelated mismatch interactions. This preserves
its existing unmodified-document and command-routing assertions instead of
letting the newly active metadata workflow change their preconditions.

The two advanced-media open helpers wait for the automatic SceneChange prompt
or completion before continuing. Video loaded/drawn alone is no longer a
sufficient readiness condition after video properties were queued ahead of
SceneChange. A failed SceneChange operation remains a failure, cancellation
must finish, and the later manual generation and real-cache checks are intact.
No process/request deadline or existing assertion was relaxed.

The integrated RelWithDebInfo build passed the Script Resolution runner's 32
unique cases, the generic Preferences scenario's 13 assertions, all eleven
shared-helper consumer scenarios, and the 18-assertion save-on-every-change
scenario. AdvancedMedia and AdvancedProvider completed 35 and 49 assertions,
including normal exit. The workspace smoke passed all 28 reported cases;
editor smoke and the six-assertion manual Resample scenario also passed. The
full C++ suite reported 2728 cases: 2695 passed, 33 skipped and zero failures.
The seven refactored implementation files and the changed workspace smoke
completed clang-tidy with no modernize/performance warning on changed lines;
other diagnostics remain recorded rather than suppressed.

Initial failures, final results, request traces, captures, GTest XML and
changed-line diagnostics are retained under the validation build's
`artifacts/component-reuse-integration`. The short `artifacts/reuse-advanced`
root retains the final advanced-media runs. The initial integration left the
SRT input-boundary failure unresolved; its subsequent test-only correction is
documented in `docs/gacui-srt-workflow.md`.

### Real-entry startup readiness

The entry scenarios now call the existing bounded native startup observer
immediately after process creation, before HTTP discovery or native diagnostic
inventory. A visible main window alone is insufficient: two successive script
loading modals can still block both the old-shortcut rejection check and the
new-shortcut command. The observer retains its five-second limit and the
worker's remaining total budget, and writes per-launch native evidence before
propagating an error.

The integrated real-entry persistence scenario passed all 29 assertions and
both launches exited normally. Its first and second native observations saw
two owned modals close and a unique enabled main window after 713 and 699 ms.
The General MRU, Undo and Save UI consumers passed eight, seven and six
assertions respectively with normal exits.

The initial General runs used an excessively deep validation artifact root.
Two valid BMPs failed path-based decoding at 264-character paths while stream
decoding succeeded; periodic autosave wrote the correct 122-event snapshots
but could not rename them to 263-character final paths. Each scenario was run
once more with the shorter build-relative `artifacts/reuse-entry` root, without
changing source, assertions or timeouts. Those runs passed. Both the original
failures and the bounded short-path comparisons remain available. This does
not claim that general Windows long-path support has been fixed.
