# GacUI Preferences — editable scope and readonly migration preview

## Current UI and scope

The native `app/options` command and View → Options entry open Preferences
without requiring a subtitle document. All fifteen source pages are present,
with 213 stable preview descriptors plus dedicated font, history, command-list
and hotkey editors. Editable coverage is an explicit subset, not the entire
source inventory: current option read/write/reset gates are authoritative.

The [current roadmap reconciliation](gacui-probe-progress.md#current-roadmap-reconciliation)
is the cross-feature source-audit entry point. Historical readonly counts and
feature acceptance results below remain tied to their increments; they are not a
current all-fields-disabled inventory or new verification of the companion exp
merge. This audit does not establish full parity or close Save As or
file-replacement failures.

Consumer-backed editable areas include Default styles, Discord, Commands Bar,
Hotkeys, Backup, Automation general settings, external Live Debug configuration,
and the supported media/Grid/provider controls.
Audio timing and waveform/spectrum parameters extend that subset below. The current
Grid palette continuation implements all 13 color controls and a real CPS column;
all seven final-version E2E groups, standalone native Grid and full C++ reruns
passed as recorded in the focused topic. Remaining
General, Video, Interface, Colors, Lua Workspace/LuaLS, Plugin Bridge and Visual Tools
fields remain inspection-only unless a later section identifies their consumer.
Enabled-field counts depend on build capability and pending checkbox/choice
state; disabled autosave or dependent spectrum fields are not unimplemented.
Live Debug is not part of the remaining workspace preview: the port, token and
authentication controls feed the existing external DAP service on its next
listener start. Apply does not restart an active listener. See
[service Preferences](gacui-service-preferences.md) for that boundary and the
separate missing Lua Workspace/LuaLS and startup-updater consumers.

XML owns navigation, scrolling, grouped forms, and control enablement. Generated
observable properties carry the displayed state; C++ loads the existing Options
store and implements the scoped option actions. The implementation does not build
controls imperatively, invoke reflection at runtime, or add a generic widget
framework.

## Current draft and persistence boundaries (P5/P6)

The P5 refactor separates view adaptation from the pending settings snapshot;
it does not expand the editable option inventory or change option defaults.
`preferences.xml` keeps scalar raw text, selections and flags in generated
observable properties. Its guarded change handlers raise `DraftChanged`, and the
view adapter requests a refresh without maintaining a parallel C++ event mapping
for every scalar field. Incomplete or invalid numeric text remains visible.

`PreferencesDialog::CaptureDraft` starts from the loaded `baseline` and delegates
to twelve page-specific capture functions. The resulting `PreferencesDraft`
contains typed `PreferencesOptions`, field/page/reason issues and the font-field
validity needed by picker enablement. Capability-gated values preserve their
baseline when the relevant backend is unavailable. Colours, provider catalogs,
command rows, hotkeys and native pickers retain their explicit adapters; they are
not forced into a generic form generator.

`Refresh` derives validity, dirty state and dependent availability from this one
captured draft. The first issue supplies the localized page, field caption and
reason shown by XML. Preferences uses the shared `wrapping_label.xml` template so
the hint's measured wrapped height participates in the footer layout; it does not
use a second validity calculation solely for the acceptance buttons. Invalid
drafts cannot publish partially parsed settings.

Apply/OK consume the valid captured options through the existing hotkey and
`WritePreferencesOptions` adapters. After a successful write the snapshot becomes
the new baseline; the existing changed notification and optional close follow.
The write adapter remains responsible for changed-key publication and config
Flush. This preserves the existing application order and error boundary, not a
new all-or-nothing transaction spanning hotkeys and every config write.

Cancel/Escape/native close do not write the pending scalar settings; the next
Show reloads stored options. They do not undo an earlier successful Apply.
Confirmed Restore Defaults remains an immediate scoped reset and Flush followed
by close/reopen with the selected page retained, rather than an editable draft
which Cancel could roll back. The read/write/reset functions in
`preferences_options.cpp` are the authoritative supported configuration boundary.

P5/P6 closeout is limited to the actual Windows configurations and scenarios
recorded for those phases. An earlier independent external-file-replacement IO
failure remains recorded with unknown root cause; later passing runs do not erase
it. Other platforms, languages, themes, DPI configurations and whole-application
accessibility are not implied by these results. P7's final combined regression
must be recorded against its final resources, not inferred from the historical
feature acceptance sections below.

## Navigation and layout

The tree has the following source-derived hierarchy and order:

- General
  - Default styles
  - Discord
- Audio
- Video
- Visual Tools
- Interface
  - Colors
  - Commands Bar
  - Hotkeys
- Backup
- Automation
- Advanced
  - Audio
  - Video

Each node carries its stable metadata tag. Selection uses that tag, not its
visible row index: collapsing a branch must not redirect another page. General
is tag 0 and Interface is tag 6. Selection belongs to this dialog instance and is
retained across its Restore close/reopen; it does not reuse the wx
`Tool/Preferences/Page` index space.

Every page has its own scroll container. Navigation, scrolling, and readonly
label tooltips remain active; entire groups or pages are not disabled merely
because their editors are unported. Long forms must remain inspectable without
forcing a giant initial window.

General preserves its General, Recently Used Lists, and ASS Font Names groups.
The live Find/Replace integer field is right-aligned within its group. The four
live font-selector checkboxes remain two rows by two columns: localized/contains,
then auto-expand/compact.

Interface deliberately uses the user-approved traditional grouped form rather
than imitating wxPropertyGrid: Edit Box has Font Face, text input, and Choose...
on one row, with Font Size on the next row. Character Counter has its two live
caption checkboxes on one row. Other readonly source categories retain their
source order and names.

The left tree and right page tracks are isolated from the footer in nested XML
layouts. Restore Defaults is on the left; OK, Cancel, Apply, and Help are on the
right. The dialog is resizable. Help retains the wx Options-page mapping.

The real-entry opener must not treat native visibility or a positive window
extent as completed layout. Its shared readiness boundary requires unique
OK/Cancel/Apply labels and their actual Button compositions to have positive
allocations, fully inside their respective ancestors, the Controls window and
the independently observed native client. The native window must retain the
same identity and its modal relationship with the original main window.
`GetClientRect` is read in a temporary per-monitor DPI context and converted
using the framework's native-size conversion; the observer restores its thread
context and never forces layout. The existing five-second observation and
whole-scene deadlines remain unchanged. See the real-entry persistence
document's Preferences readiness section for the historical failure,
introducing commits, bounded diagnostics and acceptance limits.

## Foundational editable option scope and activation (historical)

No option key or configuration default is added or changed. Existing values,
including invalid legacy seeds, are displayed without silently clamping them.

The table records the original General/Interface two-page, nine-key editable
increment, not today's full supported scope. The initial readonly counts and
Apply/Restore counts in the following foundational sections also belong to that
increment; later feature sections describe the additional supported scopes.

| Page | Existing key | Consumer and activation |
| --- | --- | --- |
| General | `Subtitle/Font/Prefer Localized Family Names` | Existing custom font model construction after Apply |
| General | `Subtitle/Font/Use Contains Matching` | Custom font picker and Style Editor matching after Apply |
| General | `Subtitle/Font/Auto Expand List On Input` | Custom font picker and Style Editor matching after Apply |
| General | `Subtitle/Font/Compact Vertical Font List` | Existing custom font model construction after Apply |
| General | `Limits/Find Replace` | Existing MRU pruning on a subsequent Add/Load; Apply itself does not prune existing lists |
| Interface | `Subtitle/Edit Box/Font Face` | Existing EditorWindow subscriber applies the editor font immediately on Apply |
| Interface | `Subtitle/Edit Box/Font Size` | Same subscriber, converting points to rounded 96-DPI pixels |
| Interface | `Subtitle/Character Counter/Ignore Whitespace` | Narrow character-count subscriber refreshes the existing label on Apply |
| Interface | `Subtitle/Character Counter/Ignore Punctuation` | Same immediate character-count refresh |

Character-count refresh is separate from metadata refresh, so changing these
preferences must not reload actor, effect, layer, or margin drafts. This scope
does not add updater, toolbar, Undo-limit, or other unrelated backend consumption
chains.

## Readonly inventory and source conditions (foundational history)

`src/ui/gacui/preferences_placeholders.cpp` is the authoritative inventory:
fifteen page descriptors and 213 field descriptors, with original source labels,
option keys, kinds, and wx source guards. Generated extraction files in a build
directory are handoff evidence, not runtime configuration.

The inventory is a **source-guard superset**, not a capability report for the
current build. Conditional fields remain inspectable and their label tooltips
state the source condition. A stored option value does not prove that the
corresponding optional wx feature or backend was compiled in. No frontend feature
option, fabricated capability mask, or backend/device enumeration is introduced.

One observable `PreviewValues` array carries the stable field-index mapping.
At Show, `ReadPreferencesPlaceholderSnapshot()` reads existing values and C++
loads that array for unported fields. Only remaining inspection controls use
that readonly binding and migration tooltip. Migrated controls instead bind to
observable form properties, real capability gates and pending-input dependencies.
Conditional labels preserve their original source conditions where applicable.

Readonly scalar fields show their exact snapshot strings. Booleans can display
`true`, `false`, or an explicit unavailable value; a missing Boolean is not
presented as a valid unchecked setting. Empty stored strings remain empty.
Choice fields show stored values rather than fabricating enumerated display
choices. Colors retain raw ASS alpha semantics. Missing options are explicitly
Unavailable; other read/type errors propagate rather than being silently hidden.

Structural descriptors are not scalar option capabilities. Hotkeys and Commands
Bar use their dedicated editors; Discord status observes its live client. An old
structural snapshot must not be interpreted as evidence that these models are
unconnected.
They do not invent shortcut bindings, command rows, online state, or extra
backend implementations. The Advanced notice is source warning text, not a
fabricated model value.

In the foundational increment, fields outside its nine-key editable scope did
not enter ReadForm, Apply, OK or Restore Defaults. Today that exclusion applies
only to the remaining inspection controls, not every original descriptor slot:
migrated fields use the current capture and option read/write/reset adapters.
A remaining preview does not by itself prove that the shared option lacks a
consumer, nor does a shared wx consumer prove that its Gac editing UI is ported.

## Shared numeric-control contract

MRU and font size use the shared XML-defined `NumericSpinner` rather than two
copies of parsing, stepping, key handlers, and arrow layout. The component now
supports decimal values as well as integers. A small native
`ConfigureNumericSpinner` adapter supplies strict parsing and formatting;
control construction, events, bindings, parameter validation, and stepping remain
in XML/MVVM. This boundary does not introduce runtime reflection or a widget
framework. The Preferences adapter exposes the component's actual text editor
and arrow buttons to native fixtures, not fake replacement controls.

| Consumer | Minimum | Maximum | DefaultValue | EmptyDefaultValue | StepValue | DecimalPlaces |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| Find/Replace history | 0 | 2147483647 | 16 | null / not configured | 1 | 0 |
| Edit-box font size, points | 1 | 10000 | 10 | null / not configured | 1 | 0 |

`Minimum`, `Maximum`, `DefaultValue`, nullable `EmptyDefaultValue`, `StepValue`,
and `DecimalPlaces` are component parameters, not new Options keys. The two
Preferences consumers intentionally remain integer editors with DecimalPlaces 0
and their existing ranges; decimal support does not expand the nine-option
contract. DefaultValue supplies generic component initialization/reset metadata;
it is not authoritative for the dialog's persistent Restore action.

The generic numeric component uses finite binary64 values. Public precision is
0..1074 decimal places, sufficient for complete finite binary64 fixed-decimal
expansion. Precision outside that interval is invalid. The user's precision
policy is strict: typed text with more fractional digits than configured remains
invalid and is preserved verbatim, rather than rounded, truncated, or silently
rewritten into a valid value. Parsing and formatting must retain that boundary
and reject invalid/non-finite numeric input. Integer-mode consumers must not
accidentally accept decimal text by rounding it into an integer.

An empty input remains invalid for both Preferences consumers because no empty
default is configured. The generic component can commit a configured empty
default on focus loss or Enter, not during typing; these consumers intentionally
do not opt into that behavior. The public component reset operation likewise
does not replace `OptionValue::Reset()`.

Arrow clicks and unmodified Up/Down keydown stage the text only. Keyup must not
step again. Minimum/maximum boundaries disable the corresponding arrows, and
invalid or out-of-range text is not repaired by a step. No automatic mouse-wheel
stepping or repeat engine is added. Suffixes, overflow, empty text, negative MRU,
and out-of-range font sizes fail validation. Existing invalid seeds remain
visible until explicitly corrected.

Choose uses font-size validity independently of MRU validity. Font selection
continues to use the existing custom FontPickerDialog, not a system chooser;
its result stages the form without persisting it. Empty font face preserves the
existing default-font behavior. An invalid picker result is displayed as invalid,
not clamped or written.
## Apply, Cancel, and Restore boundaries (foundational history)

Edits are pending until Apply or OK. Apply writes and Flushes exactly the nine
live options; OK applies then closes. Cancel or Escape discards only uncommitted
edits. It does not undo an earlier successful Apply.

Restore confirmation explains that only the settings editable on the two live
pages will be restored and that other settings and keyboard shortcuts remain
unchanged. No preserves both persisted and pending values. Yes immediately
resets exactly the nine live OptionValues and Flushes, then closes/reopens to
reload defaults while retaining the selected page. A subsequent Cancel does not
undo the restored defaults. The defaults come from the existing OptionValues,
not from duplicated widget defaults or readonly preview values. No Hotkeys map
or persisted Hotkeys file is reset.

Flush errors are reported and keep the dialog open. As with wx, in-memory writes
or reset may already have happened before disk Flush fails; no fictional rollback
or transaction is claimed. Deferred reopen is weak-lifetime guarded.

## Validation status and required artifacts (foundational history)

The current RelWithDebInfo build passed twelve bounded native HTTP groups in
62.575 seconds, including configurable integer/decimal controls, fifteen-page
navigation, all 216 disabled previews, exact nine-key Apply/Restore isolation,
and preservation of complex document drafts, caret, history and persisted data.
The reproducible result is
`build-gacui/artifacts/gacui-preferences-http-710b18be8e984a83941cf39b7abcd815`.
Current screenshots include the real numeric samples and General, Interface,
Audio, Colors and Advanced Audio forms. Visual review checked attached arrows,
readable wrapped labels, same-row checkbox pairs and compact RGB/ASS-alpha text.

The migrated Resample consumer passed its native HTTP scenario. Related editor,
hotkey, workspace and media-menu gates passed. The full C++ gate ran 2825 cases:
2789 passed and 36 existing skips. Modified C++ was analyzed with the separate
compile database; no new owned modernize/performance findings remain. The
production `AegisubGac` target also built with automation trial disabled.

These results do not cover every theme/DPI combination, Help, font-picker
acceptance through this dialog, or option-store I/O failures. Earlier artifacts
are not substituted for the current implementation's behavior or visual review.

The bounded native fixture uses the actual WorkspaceWindow, production command
and menu, real native HTTP input, an owned inactive desktop, and an isolated
clipboard identity. The hosted Restore confirmation must be answered through
its realized native control tree, not a fabricated response callback. Resources
are repository-relative and output belongs in the explicit build/artifact
location.

Final validation must cover:

- Actual View-menu and configured-hotkey opening, including without a document.
- The complete tree, stable tags after branch collapse, selectable readonly pages,
  and bounded scrolling of representative long forms.
- All readonly controls remaining disabled, accurate available/unavailable values,
  active label tooltips, and no preview-key writes through Apply or Restore.
- Representative complex ASS content and preservation of events, history, drafts,
  unrelated option sentinels, and byte-exact persisted Hotkeys.
- Native textbox edits, actual arrow clicks, keydown/keyup single stepping,
  integer-consumer boundaries, generic decimal stepping, precision limits,
  preserved invalid excess-precision text, empty-default commit boundaries,
  invalid seeds, and pending-versus-persisted state.
- Live font/counter effects on Apply, Cancel/Escape, valid OK, Restore No/Yes,
  close/reopen generation, selected-page retention, and persistent defaults.
- Actual General/Interface geometry, readable grey preview forms, containment,
  resizing, and screenshots from the current executable.

Use the runner's current finite scenario and supervisor deadlines; this document
does not freeze obsolete timeout values. Failed scenarios or geometry assertions
must not be deleted, weakened, or hidden by unbounded retries. Publish actual
requests/control trees, state snapshots, isolated config and Hotkeys, final ASS,
results, and screenshots as reproducible artifacts. The final report must name
the target/configuration and artifacts actually run, and distinguish uncovered
behaviors from successful checks.

## Effective media options acceptance

Fourteen consumer-backed Audio/Video options are now editable in the existing
XML/ez forms: wheel zoom, snap, hover focus, drag timing, video-position drawing,
subtitle sync; drag sensitivity1..15, dead zone0..50, snap distance0..25; three
seven-choice wheel actions, 24-choice default zoom, and genuine screenshot path.
The three numeric fields reuse NumericSpinner. Default zoom is explicitly scoped
to new windows; this increment does not add a live zoom subscription or enable
SceneChange backend/Skia-only preview fields. The remaining 200 preview fields
stay readonly and outside saving/default reset. Editable/default scope is exactly
25 options including the preceding nine and the Grid font pair.

Native acceptance uses the existing `gacui-preferences-http-smoke` target and
HTTP producer. Current artifact:
`build-gacui/artifacts/gacui-preferences-http-5d1dc25453794d8fbd01f8b3e0c8e46c`.
It passes with normal exit in109.5seconds under the unchanged120-second supervisor,
with native cross-page edits, invalid range rejection, Cancel, Apply/reopen,
all four dropdowns, custom paths, exact persisted23-option defaults and complete
owner/history/selection/pending-invalid-metadata/UTF16-caret preservation.
All13 original captures received primary review, including the new numeric Audio
rows and selected150percent Video zoom; fixed footer, scroll edges, paired arrows,
readable labels and dropdown containment were checked. Closed long choices use
normal ellipsis; this is not an all-DPI/monitor or full wx pixel-identity claim.

Failed runs remain failures: retained Video page was checked as General; a generic
selectable-button cast hid ComboBox indexes; PowerShell's case-insensitive loop
variable replaced the requested choice index; old Apply counters ignored the two
new media actions. Their final oracles remain exact and phase-relative. A genuine
close-recovery regression was also caught: full editor refresh replaced pending
metadata on Cancel. Final toolbar recovery notifies command state only, without
rewriting inputs. Existing metadata preservation assertions were not relaxed.

Current build/native/full-C++/static-analysis evidence is shared with
`docs/gacui-associated-media.md`; production automation is restored OFF.

## Effective Grid font options

Interface → Grid now exposes the existing `Subtitle/Grid/Font Face` and
`Subtitle/Grid/Font Size` options. The XML/ez form reuses NumericSpinner and the
custom FontPickerDialog instead of adding another spinner or font chooser.
Point size is integer-only, from 1 through 10000 with step 1 and default 8.
Invalid, empty and excess-precision input remains visible and blocks Apply/OK;
invalid size also blocks the chooser. This is the Gac Preferences control range,
not a claim that wx declares the same explicit upper bound.

The picker edits the Preferences draft only. Cancel does not change its parent
fields or options. An empty face remains empty on Cancel; only the local chooser
seed and runtime fallback use Tahoma. Apply changes only differing option values,
and Restore Defaults covers exactly 25 effective keys, excluding the 200 readonly
previews. Existing preview control names stay stable when metadata entries move.

The grid reads these options at startup and subscribes to changes. Positive
integer points convert once to nearest 96-DPI logical pixels using `(4*p+1)/3`;
20 points means 27 logical pixels and 8 points means 11. Invalid persisted sizes
use the runtime 8-point fallback without rewriting the stored raw value.

Font refresh recreates native realized row wrappers and clears the fixed-height
layout cache, not the subtitle provider or document. The viewport is first moved
to zero within the same UI operation: native reset emits its scroll event before
invalidating row height, so an immediate deep-scroll callback would otherwise
recreate rows with stale expected bounds. Keeping those wrappers can also impose
the old height as a minimum even after the text font shrinks. It restores the body first-row
anchor and proportional within-row offset under the new row height, keeping the
horizontal position and dragged column widths. Near the end of the document,
normal scrollbar clamping may prevent the former row from remaining first.
Active-row bold and selected styles are reapplied; native cell padding/image
minimums can limit further row shrink at very small sizes. No editor-font change,
draft reload, selection notification or history transaction is intended.

The independent `-GridFont` mode of the existing Preferences HTTP runner covers
160 rows, a non-first active row and multiselection, native column resizing,
middle-document scroll, picker Accept/Cancel, invalid/boundary spinner input,
large-to-small font/layout changes, Apply/Cancel/reopen and Restore No/Yes.
It checks actual realized row fonts and heights plus document IDs, source,
revision, history, timing/metadata drafts and UTF-16 body selection.

### Grid font acceptance

The current RelWithDebInfo targets `gacui-preferences-http-smoke`,
`gacui-workspace-smoke` and production `AegisubGac` built successfully with
production automation trial OFF. The bounded Grid font HTTP scenario passed in
23.617 seconds in
`build-gacui/artifacts/gacui-preferences-http-9af7ff3dd0134f738ef0342ffb0876d6`.
Actual font size changed 27 → 11 logical pixels, realized row height 36 → 24,
scroll total 5805 → 3867, and position 1296 → 864 while first visible row remained
36. Native splitter dragging changed the first column from 65 to 99; subsequent
font operations retained that width and complete owner/document state.

All five current original frames received primary review: large-font workspace,
expanded custom chooser, Grid form before Apply, restored Grid form, and
small-font workspace. The face/Choose row and attached spinner arrows remain
contained above the fixed footer; the small grid retains the four selected rows
and bold non-first active row. Large fonts legitimately ellipsize narrow columns
rather than silently replacing the user's widths. This fixture exercises chooser
text input/Accept/Cancel without an available font catalog; it does not validate
catalog enumeration or every DPI/theme combination.

The original complete Preferences scenario also passed (94.997 seconds,
13 assertion groups) in
`build-gacui/artifacts/gacui-preferences-http-f74d2b0f1c4c43499726d39943d202a0`.
The native Workspace gate passed 25 scenario groups (10.473 seconds) in
`build-gacui/artifacts/gacui-workspace-0f11454633384d4690023209433190fc`.
All runs retained the 120-second supervisor and existing five-second state
waits on inactive isolated desktops, without global input or the real clipboard.

The full C++ gate ran 2856 cases: 2833 passed, 23 conditional skips, zero failures;
results are `build-dir/tests-runtime/grid-font-gac-full-results.xml` and
`build-dir/grid-font-gac-full-desktop.json`. Full-rule clang-tidy analyzed the six
modified C++ translation units using the separate compile database and this
build's generated Preferences header; no new owned modernize/performance finding
remains. Existing shared/vendor/analyzer warnings were retained, not hidden.

Failed runs exposed native splitter targeting, stale row-wrapper minimums and
reset-event reentrancy. They remain failed artifacts. Scrollbar totals are
published through native delayed CalculateView, so Apply completion waits for
actual font, height and extent together within the original five-second bound;
it does not loosen the independent preservation or shrink assertions.
## Grid override replacement

The existing Interface → Grid "Hide overrides symbol" field is now editable.
Its descriptor and automation name `previewValue114` stay in place; metadata
indices do not move. The XML form owns its text binding and editable tooltip.
Preferences reads and writes the complete `Subtitle/Grid/Hide Overrides Char`
string without trimming, restricting it to one character, or substituting a
fallback for an empty value. Apply writes only a changed value; Cancel discards
pending edits. The exact effective Apply/Restore scope is now 26 option keys,
with 199 readonly fields and 15 editable descriptor-backed fields.

wx `GridColumnText` and Gac both pass this full string to the existing
`FormatSubtitleGridText` replacement mode. Each override block uses the complete
replacement; an empty replacement hides it. Show and Hide modes remain unchanged.
The config default is U+2600 (☀). This increment does not change the shared parser,
subtitle text, grid mode option, time conversion, or override-selection math.
Gac already subscribes to the replacement option and updates realized grid cells
without a document refresh, selection notification or draft reload.

The bounded independent `-GridDisplay` HTTP scenario passed in 18.063 seconds:
`build-gacui/artifacts/gacui-preferences-http-0fc152660410485caacb76bef68a74d6`.
It loads 160 literal source rows with multiple/adjacent blocks, no blocks,
Unicode/non-BMP text and an unterminated tail. Independent literal expectations
are compared against actual realized `GuiSolidLabelElement` text, not against
another formatter invocation or only the provider. It covers full `Ω😀字`, empty
replacement, immediate persistence, Cancel/reopen, Restore No/Yes, new realized
rows and native toolbar Hide/Show/Replace cycles. Source, IDs, revision, history,
selection events, timing/invalid metadata drafts, UTF-16 caret, scroll metrics
and dragged column widths remain unchanged.

Eight new real frames are retained. Primary review includes the editable field,
restored default and actual workspace rendering of `Ω😀字`, Hide, Show and Replace.
The form stays contained with its fixed footer; Unicode replacement renders in
every tagged row without replacing subtitle body text. Rows partially clipped at
the scroll/header boundary are normal viewport clipping, not overlapping cells.
No claim is made for every DPI/theme or arbitrary custom font fallback.

The same RelWithDebInfo build also passed GridFont (23.076 seconds) in
`build-gacui/artifacts/gacui-preferences-http-c5ee4001b9dc432da44b96745a293d72`,
original Preferences (86.345 seconds) in
`build-gacui/artifacts/gacui-preferences-http-18f02bd11d85452b865c6745f0043e70`,
and Workspace (25 scenario groups, 9.464 seconds) in
`build-gacui/artifacts/gacui-workspace-a4529d1306404e578d404f27e85ff085`.
The 120-second supervisors and five-second state bounds remain unchanged; all
GUI runs use isolated inactive desktops without global input or real clipboard.
Production `AegisubGac` also built with automation trial OFF.

The full C++ gate ran 2856 cases: 2833 passed, 23 conditional skips and zero
failures; fresh results are `build-dir/tests-runtime/grid-display-gac-full-results.xml`
and `build-dir/grid-display-gac-full-desktop.json`. Full-rule clang-tidy used the
separate compile database and this build's generated Preferences interface for
the three modified translation units; no new owned modernize/performance warning
was introduced. Existing shared/header/analyzer warnings were not hidden.

### Following Grid behavior boundaries

The wx focus option applies to any mouse-button down, not just left selection
clicks (`BaseGrid::OnMouseEvent`). Gac currently focuses valid left/right row
clicks unconditionally; an implementation must also inspect native auto-focus,
empty grid/header clicks and focus retention before enabling that preference.

wx visible-subtitle highlighting uses the displayed frame and existing timecode
conversion: `FrameAtTime(Start, START) <= frame` and
`FrameAtTime(End, END) >= frame`, not an invented millisecond interval. Selected
comment, selected and comment backgrounds take precedence over frame highlight.
Gac has the required displayed-frame query and state-refresh hook through
`VideoSession`, `WorkspaceWindow` and `EditorWindow`; merely enabling its readonly
checkbox would not implement these row-state/color semantics. Shared timing
algorithms must remain unchanged when this Gac-local consumer is ported.
## Grid mouse-focus policy

Interface → Grid "Focus grid on click" is a real XML CheckBox bound to the
existing `Subtitle/Grid/Focus Allow` boolean. Its descriptor and automation name
`previewValue112` stay stable; no metadata indexes move. Apply/OK write only a
changed value, Cancel discards pending changes, and Restore Defaults includes
this true-default key. Current effective scope is 27 option keys, with 198
readonly and 16 editable descriptor-backed fields.

The policy is consumed on each mouse-button down, so no duplicate option cache,
Editor subscription or refresh is required. It controls mouse focus only, not
whether grid rows can be selected, whether columns resize/scroll, or whether Tab
can explicitly focus the grid. With no config model, standalone probes retain the
previous enabled default. Keyboard navigation and the document selection model
are otherwise unchanged; existing row selection may reload the editor, so this
increment does not claim to preserve pending drafts across row changes.

Native GuiListControl installs an unconditional bounds mouse-down focus handler,
and the Gac selection handler also formerly focused every handled row click.
The grid replaces only that early SDK bounds handler, preserving its composition,
and routes handled row clicks through the same option-aware focus function.
Native header and scrollbar buttons disable their own AutoFocus. Column resize
splitters consume left-button routing before it reaches the grid bounds, so their
own mouse-down events also receive the focus policy without replacing resize
handlers or clearing handled. This covers left/right/middle input rather than
merely adding a condition to the row-selection path.

Splitter registrations rely on the current fixed Detail arranger and seven
columns. Column-width changes, document/style refreshes and template updates keep
the same header compositions. Future dynamic column counts or view/arranger
replacement must recheck these registrations; no speculative observer/rebinding
framework is added for unsupported changes.

The bounded independent `-GridFocus` HTTP scenario is prepared for unloaded
empty/header clicks, live Apply/Cancel/OK/Restore, loaded row selection and actual
keyboard delivery, explicit Tab, native scrollbar and splitter operations, plus
complex draft preservation for clicks that do not change selection.

### Mouse-focus acceptance

Current RelWithDebInfo production and Preferences/Workspace/Grid smoke targets
built successfully with production automation trial OFF. The GridFocus HTTP
scenario passed in 33.187 seconds:
`build-gacui/artifacts/gacui-preferences-http-a09418831b95481a88091af3a3d5ed56`.
It checks actual control and owner-host focused composition plus native keyboard
delivery, rather than treating the option value or a colored screenshot as proof
of focus. With false, rows still select (including Ctrl/Shift/Ctrl+Shift) while
the body receives Up/Down; explicit Tab can still focus the grid and Down navigates.
With true, clicks focus the grid. Empty/header left/right/middle input, live
Apply/Cancel/OK/reopen, Restore No/Yes and exact 27-key persistence all pass.

Native scrollbar track clicks moved the actual position to 427 under both
policies: false retained body focus and true focused the grid. Header splitter
drags retained all document/draft state and changed only the requested column
width (65 → 134 across the two drags). Complex timing/invalid metadata/Unicode
and UTF-16 selection are checked only in nonselecting header/splitter/preference
phases, not across the existing row-selection editor-reload boundary.
All six fresh original frames received primary review: the enabled checkbox,
false body focus with multirow selection, restored true policy and grid focus,
readable resized columns and intact pending actor/effect/layer/margin/timing.
This is not an all-DPI/theme or future dynamic-column/view claim.

The same build also passed GridDisplay (17.846 seconds) in
`build-gacui/artifacts/gacui-preferences-http-40c3901252024d9289bf5f91c79c24dc`,
GridFont (24.575 seconds) in
`build-gacui/artifacts/gacui-preferences-http-1e697fc81a634b6cb8220c876cfe57c4`,
and original Preferences (97.710 seconds) in
`build-gacui/artifacts/gacui-preferences-http-c1e73877183c4335830254414fa55cc4`.
Workspace passed 25 native groups in 9.789 seconds:
`build-gacui/artifacts/gacui-workspace-1fca7de300a34837acf9dcf21a11f017`.
Existing Grid passed 20 native groups in 3.119 seconds:
`build-gacui/artifacts/gacui-grid-fcea33b7217b4ac29e66ca971c57c9c3`.
The Grid runner kept its existing 60-second deadline (registered CTest outer
limit is 75 seconds); it was run directly, not reported as a CTest invocation.
Other supervisors retain 120 seconds and HTTP/state waits retain five seconds.
GUI runs use inactive isolated desktops without global input or real clipboard.

The full C++ gate passed 2833 cases with 23 conditional skips and zero failures:
`build-dir/tests-runtime/grid-focus-gac-full-results.xml` and
`build-dir/grid-focus-gac-full-desktop.json`. Full-rule clang-tidy analyzed all
four modified translation units using the separate compile database and the
current generated Preferences header. No new owned modernize/performance warning
was introduced; existing shared/header/analyzer warnings were not hidden.

The first failed runner counted a preceding body click as a scrollbar event by
accepting an already-true focus flag before queued input completed. The corrected
preparation waits for real body key delivery and selection-event progress, within
the same bounds; preservation assertions remain strict. The failure remains a
failed artifact, not a production fix or an accepted run.

### Visible-frame background (historical dark-theme stage)

The behavior and acceptance numbers in this subsection describe the original
Inframe-only stage. The [current Grid palette continuation](gacui-grid-color-preferences.md)
replaces the implicit dark fill with explicit shared palette colors; its own
verification status must be read separately.

The current-frame checkbox is now connected to the existing
`Subtitle/Grid/Highlight Subtitles in Frame` option. Its default is true; Apply
updates the displayed grid immediately, Cancel discards only pending changes,
and Restore Defaults includes it in the exact 28-key effective scope. Metadata
remains 214 fields: 197 readonly and 17 editable descriptor-backed fields. The
existing independent font, override-replacement and mouse-focus settings retain
their contracts.

Per user decision, the grid retains the Gac dark native theme rather than
consuming wx's full grid palette. Existing `Colour/Subtitle Grid/Background/Inframe`
RGB supplies a tint whose fixed alpha 64 is owned by the XML row background.
`subtitle_grid_row.xml` decorates the existing selectable-row theme, forwards
Selected/State/Focused/VisuallyEnabled/Font/Text/Context, and retains its content
container and focusable composition. XML suppresses the overlay for selected or
comment rows. Ordinary labels, header/splitter/scroll controls and the virtual
Detail arranger remain native. This preserves their theme behavior, although a
hovered highlighted row naturally has a blended rather than pixel-identical base.

Editor queries the actually displayed video frame, not merely a requested seek,
and uses existing checked START/END frame projection with an inclusive last END
frame. No video, opening sources and unloaded timelines suppress highlighting.
Realized styles alone update for displayed-frame changes; there is no document
refresh, selection callback or full-table per-frame scan. New realized styles
receive the same state. Row projection caching remains bounded, but style
iteration around cache-window edges can cause multiple cache queries.

No shared time math, rounding or timecode-state format changes are included.
The interval proof applies to the actual monotonic CFR/VFR sources used by Gac;
arbitrary malformed serialized `Framerate::FromState` inputs are not claimed.
Independent E2E literals cover an actual 25fps/80-frame Dummy source and an
irregular VFR v2 file, including START/last-END/after, comments, selection and
zero-duration rows, not every extreme overflow state.

The two prerequisite Gac timing-source corrections are in `017454002` (preserve
pending metadata) and `ac06ee6e1` (re-read actual realized native Frame labels on
same-address timeline replacement). Their native acceptance is documented in
`gacui-associated-media.md`; this feature does not reinterpret pending exact
millisecond ranges during a display-only switch.
### Historical visible-frame acceptance

The fresh independent `-GridFrame` HTTP scenario passes in 40.016 seconds:
`build-gacui/artifacts/gacui-preferences-http-2ba88849075548339870d2d142a6df40`.
Actual stock Dummy, Jump, playback/Stop, irregular VFR file opening, native Video
Right/Left stepping and Video Close exercise the displayed-frame path. Its
isolated profile adds only the two source-default Video key bindings, retaining
the existing Default/Subtitle Edit Box fixture bindings; it does not directly
call Seek as a substitute for input.

The scenario verifies actual XML overlay visibility and background RGBA,
Selected/State/Focused forwarding to the original native theme and unchanged
label foreground. Final-composition pixels for the same actual unselected row
at frame 10 change from `37,37,38` (disabled) to `92,91,87` (enabled), with tint
`255,253,234,64`. Primary review of the original fresh enable/disable, checkbox,
playback, VFR, new-realized-row and Video Close BMPs confirms dark readable cells,
blue selected rows without tint, no tint for comments, and clearing after close.
Test-only probe controls at the bottom of the fixture are not production UI.

Apply/Cancel/OK/reopen and Restore No/Yes retain exact 28-key persistence.
Independent source bytes/entries/IDs/history/revision, selection/events, raw
Unicode actor/effect and invalid layer/margin, pending start/end text, UTF-16 body
selection, native columns and viewport are checked across nonselecting actions.
Video Close explicitly permits the existing media-layout change, not arbitrary
scroll resets. Duration remains the existing separately staged field and timing
source re-projection behavior; this feature does not change timing editing.

Failed captures and preparation remain failed evidence. The F10 fixture formerly
published its capture counter before reentrant render/capture completed; it now
publishes only after the BMP write returns. Initial step targets referred to
hidden legacy XML buttons, and the isolated fixture lacked Video bindings. The
accepted run uses the actual video display and formal source-default commands.
No assertions, independent intervals, deadlines or failed scenes were removed;
no read-image retry was added.

A broader native workspace gate exposed a real frame-consumer lifecycle error:
structural Undo restores fewer document rows and synchronously updates video
before the native arranger removes old styles. CDB with matching PDBs caught four
`std::vector<SubtitleGridRow>::at` exceptions through Provider::Row, ApplyRowStyle
and the frame refresh entered by RestoreHistory/SetSubtitles/seek notifications.
Reproduction log:
`build-gacui/artifacts/gacui-grid-frame-debug-2fd69fae724e4eea801293f333414274/cdb.log`.
The new frame-only consumer now skips pending-removal styles outside the current
document row domain. Provider errors, ordinary selection refresh and document
observer ordering remain unchanged; no fake empty rows, exception swallowing or
forced document refresh is used.

Final integrated RelWithDebInfo acceptance:

| Scenario | Fresh artifact under `build-gacui/artifacts` | Result |
| --- | --- | --- |
| GridFrame | `gacui-preferences-http-2ba88849075548339870d2d142a6df40` | 40.016s, normal exit |
| GridFont | `gacui-preferences-http-23f859e50dbf4ce49bacde09353463b3` | 27.895s, normal exit |
| GridDisplay | `gacui-preferences-http-379b988572e244629653ed116bedca77` | 18.666s, normal exit |
| GridFocus | `gacui-preferences-http-ee6df024dcc4424688b607c9da98f6c6` | 35.533s, normal exit |
| Workspace | `gacui-workspace-f4dc0bdcff974847888ff464f2ebf32f` | 26 PASS, 10.155s |
| Existing Grid | `gacui-grid-d833298d89554102a0310917100b5853` | 20 PASS, 3.007s |

The workspace audio-cancel TSV now records zero accumulated errors, alongside
unchanged revision/active text/accepted frames and exactly one chooser request.
Its actual Start/End-label timecode scene still reads CFR `25/69`, VFR `24/68`
and restored CFR `25/69`, with pending exact range `1370..2430` ms throughout.
Primary review includes the final fresh row tint, unchanged selected blue,
checkbox, new realized rows, playback and cleared Video Close frames.

HTTP supervisors remain 120s, workers 110s and individual waits 5s. Existing Grid
retains its 60s runner limit. All GUI runs use inactive owned desktops and fake
clipboard, never global input. The original full Preferences scenario's earlier
deadline failures are not erased or covered by these independent modes; its
redundant window-tree overhead at that checkpoint is addressed by the bounded
automation follow-up below.

Fresh full C++ acceptance uses the existing wx/C++ cache and `gtest-run` target:
`build-dir/tests-runtime/grid-frame-integrated-full-results.xml` and
`build-dir/grid-frame-integrated-full-desktop.json`. It reports 2856 cases,
2833 passes, 23 conditional skips and zero failures/errors in 38.806 seconds on
an isolated desktop under a finite 180-second limit. All six modified CPPs have
full-rule clang-tidy evidence in the separate `build-tidy` cache; no new owned
modernize/performance warnings were introduced. Production automation trial is
restored to OFF before the final `AegisubGac` RelWithDebInfo build.

### Bounded full Preferences automation

The isolated text-input helper now resolves the real owner window once after
ensuring the target is visible, then queues the same Click/Ctrl+A/Type (or
Backspace) sequence against that owner. The previous helper resolved the same
window three times within one edit, each dumping the entire native control tree.
Only this single operation reuses its owner ID: rolling scroll geometry,
close/reopen and the next operation still resolve fresh state. No scenario,
assertion, explicit wait or deadline changes are included.

The complete original Preferences scenario with `-CaptureDialogs` now finishes
normally in 82.240 seconds under the unchanged 110s worker/120s supervisor:
`build-gacui/artifacts/gacui-preferences-http-b3d35533cf074097be47deca9c4fa54d`.
All 13 assertion groups execute, including shared integer/decimal spinner input,
14 editable media fields, 214 metadata projections, 28-key immediate disk reset,
rollback/reopen and raw owner/UTF-16 preservation. Thirteen fresh BMPs are
successfully decoded; primary review includes expanded General and compact
Interface/footer states.

It issues 1161 HTTP requests, including 466 Controls requests totaling 46.202s.
Earlier CaptureDialogs timed out after 581 Controls requests totaling 70.512s;
that failed run was incomplete, so this is not an equal-length benchmark or a
claim about universal timing. Historical failures remain recorded. The complete
scene is now accepted without increasing limits or dropping work.

The same final helper passes all four independent grid modes:

| Scenario | Artifact under `build-gacui/artifacts` | Time |
| --- | --- | --- |
| GridFrame | `gacui-preferences-http-54c93373320d418bb73eeedf59a4910b` | 32.430s |
| GridFont | `gacui-preferences-http-1cfa0c0d890d4949bc552b6a4dba5811` | 18.113s |
| GridDisplay | `gacui-preferences-http-35c7c42cad3847f69d4600d3da089118` | 15.416s |
| GridFocus | `gacui-preferences-http-980466d17f3541cfba2327ea2f8b7e75` | 35.065s |

All exit normally on inactive owned desktops, with fake clipboard and no global
input. Native Workspace/Grid and full C++ evidence above remain applicable:
this follow-up changes only PowerShell input orchestration and documentation,
not C++ or XML. Production automation trial stays OFF.

### Spectrum cache budget continuation

Advanced Audio now exposes the existing `Audio/Renderer/Spectrum/Memory Max`
option through NumericSpinner: integer 2..1024 MB, step 1, default 128. Capability
is gated by `AEGISUB_WITH_GACUI_SKIA_AUDIO`, not the separate wx Skia switch.
Without that capability the field remains gray, and save/default reset do not
include its key. No extra cache implementation or renderer framework was added:
AudioSkiaView already subscribes to this option and recalculates its budget.

Supported builds now have 18 editable fields in the 214-field preview inventory
and 29 keys in the exact Restore Defaults scope; unsupported builds retain the
previous 17 fields/28 keys. Other previews, unknown/unavailable models and Hotkeys
remain excluded. The same ordinary modal form and ez layout are retained.

The independent `-SpectrumCache` mode of the existing Preferences HTTP runner
verifies native invalid Unicode/fraction/out-of-range input, retained raw text,
disabled Apply/OK/arrows, inclusive endpoints, up/down steps, Cancel/reopen,
one-key 257 MB Apply, immediate default restoration to 128 and later Cancel.
The input ASS, Unicode selection, owner drafts, invalid layer/margin text, row
identities, events and history must remain unchanged. It writes applied/restored
configuration, final ASS and original images with finite 110s worker/120s
supervisor bounds on an inactive desktop. It neither uses the user clipboard nor
claims an audio allocation/renderer-memory measurement.

Accepted independent run:
`build-gacui/artifacts/gacui-preferences-http-130aa055c1eb4c44a464701db40b9ff6`.
It passes with normal exit in 11.64s. Primary review of both original Advanced
Audio images confirms the field's compact attached arrows, readable label/value,
unchanged gray placeholders and unclipped footer. The existing complete
Preferences scene is also rerun rather than replaced by this focused mode.

Changed production/fixture CPPs use full-rule clang-tidy with the existing
separate compile database and fresh generated includes. Final three-TU reports
are in `build-gacui/artifacts/preferences-budget-static`, with zero clang errors
and no new owned modernize/performance finding. Feature-off behavior is gated
and source-reviewed; this checkpoint does not claim a second feature-off build.

The complete existing Preferences regression also passes:
`build-gacui/artifacts/gacui-preferences-http-fcb0eec6cbe44f4998d73d362cfe946e`,
all 13 assertion groups, normal exit in 85.26s within the original limits. Primary
review of current General, Interface, Audio and Colors originals confirms no
footer loss or overlap; viewport-edge clipping in scrolled pages is ordinary
scroll clipping, not acceptance of missing content. The focused Advanced Audio
originals above supply the actual new-control visual evidence.

Workspace regression:
`build-gacui/artifacts/preferences-budget-regression/gacui-workspace-d00bf1dc72094b02a6b3baae67c5453e`,
28 native PASS entries including the current key-point alignment scenes. Normal
production automation-OFF configuration/build logs use
`build-gacui/preferences-budget-production-configure.log` and
`build-gacui/preferences-budget-production-build.log`.

The full C++ run before this settings commit uses
`build-dir/tests-runtime/preferences-budget-full-results.xml` and
`build-dir/preferences-budget-full-desktop.json`: 2861 cases, zero failures/errors,
23 conditional skips, normal exit within the 180s inactive-desktop bound.


### Time-input overwrite preparation

Interface field 080, **Overwrite in time boxes**, now stages the existing
`Subtitle/Time Edit/Insert Mode` Boolean (default true). The historical key name
is retained: true means overwrite, false means ordinary insertion. The stable
`previewValue080` name and label index do not move. No option/default, capability
provider, subscription, editor reload or shared timing algorithm is added. The
existing Gac Start/End/Duration and Video Jump consumers read this option for
each character/Delete event; Frame input keeps its existing ordinary behavior.
Other unsupported fields stay gray. Apply/OK writes only changed values, Cancel
discards pending state, and confirmed Restore includes this one existing key.

At the time-input checkpoint the effective scope was **30 keys with Gac Skia audio**, **29 without**: exactly
one more than the preceding 29/28-key scope. The 214-field descriptor inventory
now has 19/18 enabled fields and 195/196 readonly fields respectively. Historical
acceptance sections above describe their historical scope, not this increment.

The independent `-TimeInput` mode of the existing native Preferences HTTP runner
now passes its fresh native run. It delivers real keyboard input to ASS/Exact
Start, End and Duration and actual Jump time controls under both policies; checks
Frame input independently; exercises pending/Cancel/Apply/OK/reopen/Restore No
and Yes, single-key disk persistence, exact Restore scope and unchanged Unicode
metadata, invalid layer/margin, UTF-16 selection, ASS/history/revision. It saves
paired native states, original F10 BMPs, applied/restored configurations and final
ASS under the requested artifacts directory. Existing scenarios and their
assertions remain, with inventory/default scope expanded by this one key.

The generated Preferences resource, native fixture and AegisubGac build in the
existing RelWithDebInfo configuration. Changed units received full-rule
clang-tidy with no new owned modernize/performance warning. Native keyboard,
modal acceptance now passes after GPU availability returned;
supervisor/worker/request limits remain 120s/110s/5s, without global input or
real clipboard access.

A separate console `gacui-preferences-options-e2e` runs actual Headless
AppRuntime and Read/Write/ResetPreferencesOptions in three fresh processes.
`gacui_preferences_options_process_e2e` passed after the final source rebuild:
apply keeps pending values out of the store and persists only the existing bool
as false; reset reloads false from disk, restores true and preserves independent
137/239 audio-lead sentinels; verify reloads the complete restored tree in a
third process. Full configuration comparisons preserve unrelated options.

Each child has a 30-second bound and the CTest has a 105-second bound. Every run
creates a new artifact child under `build-gacui/artifacts/gacui-preferences-options`;
`latest-run.json` points to its configurations and phase/exit/result JSON. Old
runs are not overwritten. The result explicitly does not claim GUI consumer
acceptance. This validates actual option persistence, not checkbox bindings or
native timing behavior; `-TimeInput` is still required for those boundaries.


### Linked-media policy preparation

General field 004 now stages `App/Auto/Load Linked Files`: **Never=0**,
**Always=1**, **Ask=2** (existing default). Video field 052 stages
`Video/Open Audio`, default true. Stable labels and `previewValue004`/
`previewValue052` indexes remain unchanged. Only these two existing keys join
Read/Write/Reset; no defaults, capability claims, consumer algorithms or
subscription/reopen mechanism are added. Other unsupported fields stay gray.
The exact effective scope is now **32 keys with Gac Skia audio / 31 without**,
with 21/20 enabled descriptor fields and 193/194 readonly fields out of 214.

Read preserves an invalid legacy integer such as 9. The native enum follows the
existing selected-index contract: no supported choice means invalid Apply/OK,
not an automatic Ask fallback. No raw-value replacement text or generic enum
framework is introduced. Explicitly selecting a valid choice can correct it.

Setting persistence itself does not reload currently open media. The existing
linked-file decision reads the policy when the queued `LoadAssociatedTimelineFiles`
work executes (`workspace_window.cpp:908`): 0 consumes that decision without
loading, 2 asks, and 1 continues automatically. Applying a value before queued
execution can affect it, but applying after an associated-files operation was
accepted does not cancel it. No/Never already consumed for a document is not
requeued merely by changing the option. In accepted processing, empty references
can close corresponding media/timecode/keyframe state, not merely skip opens.

The existing video-open callback (`250`), queued post-open decision (`890`) and
associated settle (`1008`) read `Video/Open Audio`, so an in-flight completion
can consume a newly applied value at those boundaries. A false callback that
queued no work is not requeued by a later true setting; an audio open already
started is not canceled by applying false. Manual audio-from-video remains
independent of this automatic policy. Automatic audio opening requires actual
video audio and an audio path different from the video path. It can replace
another open audio source; a same path avoids reopening. Different explicit ASS
audio references affect associated-file selection, but this preparation does
not claim every explicit reference unconditionally wins, or that all existing
audio/playback/waveform state is preserved by subsequent post-open decisions.

The existing console process E2E has a separate `--linked-media` scenario, with
three fresh bounded children (`linked-apply`, `linked-reset`, `linked-verify`).
It uses actual Headless AppRuntime and PreferencesOptions functions, confirms
raw 9 survives reading and another-key write, checks literal Never/Always/Ask
and audio true/false roundtrips against complete persisted-tree oracles, reloads
Never/false in a new process and restores/reloads Ask/true. IN=137/OUT=239 and
other options remain unchanged. Original TimeInput phases remain independent.
Each child retains 30s and the coordinating outer limit remains 105s; complete
config/result/exit artifacts are written in a new timestamp/PID directory.

The native `-LinkedMedia` scenario now passes real form
pending/Cancel/Apply/OK/reopen/Restore No/Yes, two-key persistence and exact
Restore scope while preserving complex document drafts and currently open Dummy
video state. Dummy is only a preservation fixture, **not evidence of linked-file
or embedded-audio consumption**. The separate real associated-media/provider
acceptance below now covers those consumers.

Build and full-rule static analysis pass. Both independent process scenarios and
the native TimeInput and LinkedMedia scenes passed in RelWithDebInfo. Video-page
original captures were reviewed for checkbox placement, readable fields and intact
footer; the later real-media scene closes the associated-file and embedded-audio
consumer gap for the settled Apply/next-open flows.

### GPU-restored native evidence

The fresh TimeInput run is
`build-gacui/artifacts/gac-restored-validation/gacui-preferences-http-72a64e005dcc4d429e506fcb8fb7b87e/result.json`;
the LinkedMedia run is
`build-gacui/artifacts/gac-restored-validation/gacui-preferences-http-bfc8262b45f04a1e91d8b12b3cb1f60c/result.json`.
Both exited normally. The strict complete-config comparison remains intact: isolated
Dummy settings are seeded to the independently specified actual UI values before
startup, avoiding a stale disk baseline when later Preferences Flush writes prior
Dummy memory changes. TimeInput excludes only its one existing key.

The native scene exposed the separate Gac draft-refresh bug fixed in
`3717452e3`: character timing edits now retain pending metadata instead of reloading
document fields. No shared timing arithmetic or rounding changed.

### Real linked-media consumers

The extended `AssociatedMedia-Scenario` in the existing `test-gacui-export-http`
fixture now traverses actual View/Options and applies these two settings through
native controls before real provider operations. Never and Ask preserve the
original cancellation/restoration checks; Always skips the combined association
question and opens changed explicit audio ahead of embedded video audio. False
retains an accepted audio source during video open, while the manual from-video
command still works. Applying true alone leaves closed audio closed; subsequently
opening real replacement video loads its 96000 samples at 48000 Hz. Complete owner
entries, row IDs, history and selection remain invariant for these settings/media
operations. No additional setting or consumer implementation was introduced.

The fresh successful run is
`build-gacui/artifacts/gac-linked-media-consumers/gacui-automation-associated-media-http-2512abb134474eeaa426cb3f798223f6/result.json`.
Its `preferences-media-results.json` records five named cases and actual source
facts. General Never/Always and Video false/true controls and footers were checked
in fresh original images. See `gacui-associated-media.md` for precise case coverage,
active VFR/source FPS distinction and remaining in-flight/playback limits.

## Automatic Backup settings and accepted-open consumer

The Backup page now exposes the existing Automatic Backup Enable and Path
options. XML and `ez:Layout` describe the checkbox, path editor and adjacent
Browse button; the path row follows the pending checkbox state. Browse uses the
existing native directory service and edits only the pending form. Apply/OK,
Cancel/reopen and Restore Defaults include these two keys without enabling the
remaining Backup previews. Effective scope is 34 keys with Gac Skia audio and
33 without it, compared with the linked-media checkpoint's 32/31.

On successful uncancelled load, an eligible ASS/SSA source is copied byte for
byte to `<stem>.ORIGINAL<extension>`. Eligibility follows the existing writer's
`CanSave` result. Empty configured paths use the source directory; configured
macros are decoded once through a local path-service copy, whose `?script`
token refers to the candidate source directory. Global tokens remain unchanged.
Repeated opens replace the same original backup. Draft edits are not serialized
into this copy. Apply alone, New, Save, disabled backup, failed parse and cancelled
opens do not create this accepted-load copy.

The copy precedes document adoption. A copy failure follows the existing error
presentation and leaves the previous document, history and editor draft intact.
This preserves Gac's atomic failed-open contract; it does not change wx's loading
order or claim a shared-layer repair.

Periodic autosave, autosave after every change and external-change detection
remain readonly previews. Permanent document changes need a committed snapshot
or generation boundary before autosave can consume them: font previews alter
presentation revisions without creating a permanent history entry. Reusing that
revision or ordinary Save would conflate preview, persistence and backup.

The Backup native runner preserves Windows profile environment variables and
isolates application settings through explicit AppRuntime user/local overrides,
with isolated TEMP/TMP. The existing attachment Shell validation established
that replacing OS profile variables before first Shell initialization prevents
the classic folder dialog from creating in this environment. No production
picker, COM initialization or SDK change is required.

### Acceptance evidence

The complete Backup native HTTP scene passes all 14 named groups with a normal
exit in 32.036 seconds. Its supervisor reports exit code zero, no timeout,
an inactive owned desktop, no global input and no real clipboard access:
`build-gacui/artifacts/gac-backup/gacui-preferences-http-1c58698fe1134c73ae3eb02ad06e624d/result.json`.
The adjacent `backup-results.json` records seven exact original-source copies,
eight successful-open generation boundaries and real folder Cancel/OK captures.
Copies use independent bytes saved before file acceptance, including BOM,
comments, Unicode, ASS and SSA. Complete configuration, old document, history,
raw metadata/timing drafts, row IDs and UTF16 caret/selection remain checked.
The real blocked-directory failure identifies the backup destination together
with the original filesystem error, and correcting the directory permits retry.

The fresh-process `backup-apply`, `backup-reset` and `backup-verify` phases pass in
`build-gacui/artifacts/gac-backup-options/preferences-options-17917701782122970-40888`.
The existing full Preferences HTTP regression also passes, with normal exit:
`build-gacui/artifacts/gacui-preferences-http-4f0d64a8d2b34e7dbff21e549c45370d`.
Existing `gacui_grid_smoke`, `gacui_editor_smoke` and
`gacui_preferences_options_process_e2e` pass. The fresh complete C++ gate
records 2866 cases, 2843 passes, 23 conditional skips and zero failures/errors in
`build-dir/gac-backup-full-desktop.json` and its result XML.

Primary reviewed the fresh successful-run original images for disabled/enabled
Backup fields, the actual native directory chooser and retained invalid metadata
after copy failure. The field row and footer remain contained and readable;
long paths remain editable within the textbox. These are actual captures from
the passing run, not reused earlier images.

The increment exposed three independent Gac validation/host problems, committed
separately: `779fab602` installs the real timer host in the editor fixture;
`39bcaae77` bounds diagnostic grid mapping during a shrinking document's nested
UI pump; `904789ac4` separates metadata availability from value projection on
loading, cancellation and errors. CDB traces in
`build-gacui/backup-ssa-cdb` and `build-gacui/backup-metadata-cdb` establish the latter
two call chains. None requires a shared document or SDK change.

RelWithDebInfo production AegisubGac builds with Automation Trial restored OFF.
Changed-line formatting and final clang-tidy complete without new owned
modernize/performance findings; the existing unrelated exception-pointer copy
warning remains outside this increment.

## Periodic recovery-file autosave

The Backup page exposes the existing AutoSave Enable, interval and directory
settings. The interval uses the common integer NumericSpinner (1..2147483
seconds, step 1, default/empty default 60). Enable controls the interval,
directory and native Browse availability through XML. Editing and folder
selection remain pending until Apply; Restore includes these three keys.
Save-on-every-change and external-change detection remain readonly previews.
The effective editable/reset scope is 37 keys with Gac Skia audio, 36 without.

Workspace owns one periodic adapter using the existing UI timer. A tick captures
one detached snapshot only for a dirty committed revision not already saved.
One background worker writes UTF-8 ASS with project properties, UI state and
extradata. Successful completion records the captured revision; failed writes
remain eligible for the next tick. Clean documents and temporary font preview
alone do not create recovery files. Preview text is excluded from the snapshot,
while live preview, selection, drafts, history and dirty state remain unchanged.

Configured directory macros resolve against a local Path copy. An empty
directory uses the source subtitle directory; an untitled document uses the
current directory. The absolute destination is frozen before background work.
Names retain the source filename and extension, followed by a timestamp and
`.AUTOSAVE.ass`; untitled documents use `Untitled`. The exp-first shared
RelocateProjectReferences helper changes only snapshot properties so media,
timeline, secondary subtitles and local-script references retain their targets
when the recovery parent differs from the source parent. Dummy media and
non-subtitle script-reference semantics remain intact.

This path does not call ordinary Save, mark the document saved or flush pending
editor drafts. The adapter stops its timer, invalidates completion callbacks and
joins an accepted write before its workspace is destroyed. Slow storage can
therefore delay closing while an already accepted write completes.

### Periodic recovery acceptance

The final native HTTP scene passes all 12 named groups in 73.916 seconds:
`build-gacui/artifacts/gac-periodic-autosave/gacui-preferences-http-8e7b933600f54d2296055126326f3a0d/result.json`.
Its supervisor records exit zero, no timeout, an inactive owned desktop, no global
input and no real clipboard access. The adjacent autosave-results.json records
nine independently checked ASS copies, four accepted source opens, twelve visual
boundaries and two real directory-dialog Cancel/OK captures. The scene uses real
one-second UI timers; only the font-preview group uses five seconds to establish
an unambiguous preview before the first copy. Clean and unchanged revisions are
observed across multiple timer periods. Failed filesystem publication retries
the same committed revision after correcting the destination.

Native source loading may canonicalize script reference prefixes through the
existing shortest-reference serializer. The script scene first checks adopted
references against independent original file targets, then requires recovery to
preserve adopted nonlocal tokens exactly and to rebase local tokens without
changing those targets. A valid isolated global script base and an owned
cross-volume temporary Lua file avoid missing-script prompts. This scene checks
absolute targets; it does not claim native Load retains the original slash
marker. Its pseudo/global/absolute scene records native_reopen=false; the normal
relative scene actually reopens its recovery file with clean history and verifies
all media/timeline/secondary/local-script targets. Source bytes remain unchanged.

Primary review of the final original enabled/disabled Backup-page images confirms
readable labels, aligned interval/path inputs, adjacent small step buttons and a
compact interval control. Actual composition coordinates record interval editor
width 128, path editor width 243 and left-edge difference zero; the test compares
these live bounds rather than reading XML properties. Native folder images and
the live font chooser are normal rendered frames. Long native folder paths use
the standard horizontal-scrolling textbox; the full chosen path is also checked
through the pending field and persisted option. ez:Layout fills direct payloads,
so a standard Bounds wrapper retains the spinner's fixed preferred width. Rows
in one layout share compatible column options; no SDK change is required.

The full existing Preferences native regression passes 13 named assertion groups
in 83.784 seconds with normal exit:
`build-gacui/artifacts/gac-periodic-autosave-preferences-regression/gacui-preferences-http-25f78e07bb80426385a64d1b786644d1/result.json`.
The autosave-apply/reset/verify fresh-process persistence phases pass in
`build-gacui/artifacts/gac-periodic-autosave-options/preferences-options-17917889624208059-51700`.
Existing gacui_grid_smoke and gacui_editor_smoke passed in that earlier snapshot.
A third smoke target is not named in this historical record. A fresh complete C++
run records 2866 cases, 2843 passes, 23 conditional skips, zero failures/errors
and normal exit in 33.983 seconds:
`build-dir/gac-periodic-autosave-global-base-full-desktop.json` and its result XML.

The shared recovery-reference fix was completed exp-first in 6240f1c32 and
imported as 7eae696d1. A separately committed Gac-only initialization defect,
c75928651, now honors the existing Automation base-path option; integration
c08da79bb had hardcoded the default directory. At that stage the Automation Base editing UI
remained readonly; the General settings section below describes its subsequent
activation. The earlier invalid column layout threw during generated
window construction and its unwind encountered an event-detach heap failure;
CDB logs under the periodic-autosave-debug artifacts retain that chain. Correct
XML removes the trigger; generated code and the SDK were not patched.

RelWithDebInfo production AegisubGac builds with Automation Trial restored OFF
and Gac Skia audio kept ON. New handwritten files pass repository formatting;
changed C++ static analysis retains diagnostics without new owned
modernize/performance findings. No runtime hashing or whole-file integrity
inventory was introduced.

## Automation general settings

The five original General fields are editable through their existing descriptors
`previewValue175` through `previewValue179`. XML defines three stock single-line
text boxes and stock combo boxes with the six wx trace labels and four wx reload
labels. Pending changes are isolated until Apply or OK, Cancel reloads the stored
baseline on the next open, and confirmed Restore Defaults resets these five
existing keys together with the existing editable scope. This five-key increment
originally left Live Debug, Lua Workspace and Plugin Bridge read-only. The later
[service Preferences](gacui-service-preferences.md) adds the external Live Debug
consumer and its three editable configuration keys; Lua Workspace/LuaLS and
Plugin Bridge remain outside the supported Gac subset. No ASS parameter-settings
persistence is added by this increment.

| Existing key | Actual activation |
| --- | --- |
| `Path/Automation/Base` | Local script reference loading and serialization read the applied directory on their next operation; Apply itself does not reload scripts |
| `Path/Automation/Include` | A newly created or reloaded Lua script builds its include/module search path from the applied value; existing Lua states retain their previous search path |
| `Path/Automation/Autoload` | Workspace construction decodes and caches the configured roots; existing Rescan continues using those roots, matching the wx manager's construction-time cache; restart adopts the new roots |
| `Automation/Trace Level` | Gac's existing progress service reads the current diagnostic threshold during execution; wx snapshots it when constructing its progress service |
| `Automation/Autoreload Mode` | Newly implemented Gac consumer reloads the selected scope before opening Export, before filter pointers/configuration and the export lifetime lease are captured |

The four reload choices are No scripts (0), Subtitle-local scripts (1, the
unchanged configuration default), Global autoload scripts (2), and All scripts
(3). The wx UI stores this option, but the current wx Export entry has no runtime
consumer; the Gac consumer is an explicitly requested addition. The unselected
scope retains its existing Lua instances. A failed selected script remains a
visible failed Manager entry and emits its actual Lua diagnostic; Export does not
open and retired filters cannot run. Repairing the script and opening Export
again reloads and runs its new version. Cancellation, loading and existing modal
or invocation gates remain bounded. Valid pending editor input remains pending
when Export is cancelled, including the default local-reload mode; invalid input
prevents the reload before any script initialization side effect.

The native `preferences` suite in
`tests/smoke/run-gacui-automation-http-smoke.ps1` exercises the real Preferences
controls and actual Lua include, local-reference, trace and Export paths. It
compares complete configuration trees, complete source/exported ASS events,
selection, history, media and pending editor input. A second native process starts
from the actual accepted configuration and executes Lua from the new autoload
root. The headless `gacui-preferences-options-e2e --automation` scenario separately
checks exact five-key persistence and defaults across three fresh processes.

Current acceptance: the native Automation Preferences suite passes 25 named scenes
across two normally exiting processes; the generic Preferences regression passes
13 assertions, and the six existing Automation native suites pass 87 scenes.
With Backup, Autosave and spectrum cache enabled, the real 214-descriptor inventory
contains 33 editable and 181 readonly fields; exact gate-aware inventory assertions
cover the realized controls. Three fresh headless option processes verify the
complete accepted, reset and default configuration trees. The integrated Lua gate
passes 22 cases/167 checks, and the final shared C++ gate runs 2866 tests with
2843 passes and 23 conditional skips. Every process test keeps finite deadlines
and result/supervisor artifacts; no ASS disk persistence is added.

## Discord runtime integration

The Discord page now connects its four existing descriptor-backed fields to the
shared options: `Discord/Enabled`, `Discord/Application ID`,
`Discord/Application Name`, and `Discord/Large Image Key`. Capability is governed
by `WITH_DISCORD_PRESENCE`; unsupported builds do not write or reset these keys.
The fifth descriptor is a live status label and is not part of persistence or
Restore Defaults. Status refresh does not overwrite uncommitted form drafts.

The workspace adapter reuses the pure C++ Discord model/client and wires New,
Open, Save As, edits, Undo/Redo, external reload, activation and shutdown to the
real document lifecycle. New/Open replace the subtitle session; Save As and
external reload preserve its timestamp. No wx controller, SDK, login or network
service is added. See `discord-rich-presence.md` for field validation, privacy,
capability and lifecycle behavior.

The controlled Windows IPC E2E exercises the native Preferences and document
commands against a unique private named pipe. Its fixture endpoint is always
explicit, also for generic regression runs, so enabling a persisted setting
cannot discover or publish to a real Discord client. Protocol traces, actual
configuration snapshots and bounded supervisor results are retained under the
selected build/artifacts directory. Acceptance counts are reported from the
current run rather than inferred from compilation or historical artifacts.

The final controlled acceptance runs pass 21 configuration checks and 15 document
lifecycle checks. Six related E2E regressions pass 219 checks; the shared C++
gate runs 2866 tests with 2843 passes and 23 skips. The OFF configuration has
syntax coverage only, not a complete application build or UI acceptance. All
Discord checks use a controlled local peer; no real account or activity is used.

## Audio timing and analysis parameters

The Audio page edits ten additional existing keys without replacing their
runtime implementations. Default timing duration and lead-in/out use integer
spinners with the existing 0–36000 ms contract. Dialogue keyframes use the existing
checkbox policy. Waveform style and spectrum quality, input format, computation
mode, mono mix and frequency mapping use the existing integer choice meanings.

The quality menu follows the four wx choices (0–3); legacy stored values outside
the menu remain visible as raw integers and survive unrelated Apply. Other
unknown integer choices receive the same treatment. Selecting a supported choice
is explicit; opening the dialog does not clamp or normalize persisted data.
Mono mix editing requires the float input choice. Frequency mapping editing is
unavailable in legacy-linear mode. Disabling these controls preserves both stored
and pending choices rather than resetting them to an effective rendering default.

The six waveform/spectrum controls are capability-gated by
`AEGISUB_WITH_GACUI_SKIA_AUDIO`. Without that implementation, their keys are not
written or reset. The three timing values and dialogue-keyframe setting remain
available. The old Skia Audio switch, karaoke settings and seconds markers are
not added to this editable scope.

The existing C++ timing commands read the duration/lead values. Default duration
is exercised when timing navigation prepares a default interval and when Insert
After creates a line after the active row, subject to the existing next-row clamp.
Existing audio option subscriptions update analysis and rendering, preserving
the open source/player
rather than reopening media on Preferences Apply. No DSP or provider algorithm
is duplicated in the dialog or its E2E fixture.

For a dedicated Windows trial build with Gac Skia audio, run from the repository
root:

```powershell
cmake --build build-gacui-audio --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel
ctest --test-dir build-gacui-audio -C RelWithDebInfo -R '^gacui_audio_parameters_preferences_http_smoke$' --output-on-failure
```

Configure the dedicated directory with `WITH_SMOKE=ON`,
`AEGISUB_GACUI_AUTOMATION_TRIAL=ON` and `WITH_GACUI_SKIA_AUDIO=ON`; do not change an
existing user build's trial setting. The process workflow has finite worker,
supervisor and outer CTest limits, private profiles and an inactive owned desktop.
Discord endpoints remain private even when a saved profile enables that feature.

The native `-AudioParameters` workflow completed 66 uniquely named cases with
normal process exit in 122.9 seconds on the accelerated-FFT, Skia-audio build.
Its generated resources include sixty-second asymmetric stereo PCM, real video
and keyframes, several subtitle rows and multilingual metadata.
The report retains native upper/lower Audio-page captures, actual composed
waveform/spectrum images, current request/source/analysis generations, factory
creation counts, cropped RGBA measurements, configuration diffs and complete
applied/restored timing states. It does not substitute an option echo or fake
player for the existing provider, content worker, renderer or playback runtime.

Representative independently checked outcomes are:

- 21 timing-input partitions and all 18 supported enum choices; invalid input
  cannot Apply/OK or write configuration.
- Cancel preserves exact configuration bytes; Apply changes exactly ten keys;
  Apply/OK and confirmed Restore survive fresh processes. Restore No preserves
  the pending value, and Restore Yes respects the full supported editable scope.
- Waveform average shading changes 8,487 RGB pixels in the stable audio-content
  rectangle; disabling/enabling dialogue keyframes removes/restores the actual
  three markers at 1000, 3000 and 5000 ms.
- The four accelerated quality choices produce 512, 512, 1024 and 2048 bins,
  distinct actual payloads and advancing analysis generations. Int16/float and
  the three stereo mix policies also change real worker payloads. Linear and
  frequency-curve choices change the actual band mapping, with current-generation
  tiles and cache usage within the presenter's reported budget.
- Apply during real playback preserves the source generation and the one actual
  provider/player creation, keeps the playback ID and advances sample position,
  while retaining the complete invalid timing/metadata draft.
- Lead commands produce 789..55433 ms, reset-next timing produces
  55000..59123 ms, and native Insert After produces 57000..61123 ms. Each Undo
  restores every original event, with actual committed/restored states retained.
- Six unknown stored enum values remain raw `9`, displayed as `9` with native
  selection index `-1`. An unrelated duration Apply changes only
  `Timing/Default Duration` and preserves all six on disk.

All process/request deadlines remain finite and unchanged. Native input waits
for an actual startup Automation progress dialog to close before the single
Preferences toolbar click; it does not retry clicks or bypass modal input.
Earlier failed and diagnostic runs are retained and are not passing evidence.
The run demonstrates parameter wiring and real runtime effects, not a new
numerical DSP validation; existing C++ DSP/content tests cover the unchanged
algorithms. A buildable counterfactual was not executed for this round.

The process fixture follows the production host's shutdown ownership: the
WindowReadyToClose callback stops observations and removes native listeners, but
workspace destruction happens only after the native application loop returns,
activation is deactivated and media loading is cancelled and joined. Destroying
that workspace during the closing callback detached an earlier handler while
GacUI was still traversing the event list, invalidating its next-handler pointer.
That fixture operation originated in commit `293d3617e655059fd21c3b8983a25b05eb0d441e`.
The retained bounded exit diagnostic captured the resulting access violation in
GuiGraphicsEvent::ExecuteWithNewSender from GuiControlHost::AfterClosing; it is
not reported as a successful test or a GPU shutdown diagnosis.

The timing-navigation E2E enters the actual cascading Timing group with one
native mouse move at uniquely resolved caption bounds, then clicks its uniquely
resolved action leaf once. GacUI opens cascading groups on mouse-enter; clicking
an already-open group closes the menu instead. Main menus and action leaves
still use native clicks. This input correction does not extend a deadline,
retry an action, replace the existing timing command or relax its oracle.
Final related process regression results on the same lifecycle-corrected fixture
were: generic preferences 13 named assertions, AudioPlayback 50, AudioDisplay 46,
AdvancedProvider 49, Discord configuration 21 and Discord document lifecycle 15.
All six reported normal exit, worker exit zero and no supervisor timeout. Discord
used only the local controlled IPC peer; no real account or external activity was
used. The final result and supervisor records, screenshots and per-case states
remain under the explicit build artifacts directories. An independent root review
is bound to the final scenario, native fixture and executable SHA-256 hashes.

The existing RelWithDebInfo AegisubGac target built successfully without changing
its trial-off setting. The physical trial fixture was rebuilt against those same
libraries through its existing generated project with project-reference builds
disabled. Registration was checked separately in an isolated trial-on CMake
directory; this is not represented as a fresh ordinary CMake trial target build.
The final full test-aegisub gate ran 2866 tests in 287 suites: 2843 passed, 23 were
skipped and none failed. The changed preference and fixture C++ files passed
clang-tidy with no owned modernize/performance warnings and no compiler errors;
pre-existing included-header warnings remain. A Skia-audio-off syntax-only compile
of the two preference source files also passed. No full off-feature build, native
off-feature UI run or non-accelerated FFT run was performed.

## AegisubGac entry configuration

Ordinary AegisubGac launches now use the existing C++ platform path services;
they no longer force a temporary profile. Pass `--profile-dir <directory>` to
select a caller-owned isolated profile for real-main E2E runs. The opt-in
HTTP-port argument requires that profile and exposes a process-scoped route.
On Windows, the ordinary path may resolve to the staged portable data directory
when it contains `config.json`; portable behavior is covered using a copied
executable and staged files, while no E2E launch uses a real user's profile.
The root cause and repository-relative reproduction command are in
[`gacui-entry-persistence.md`](gacui-entry-persistence.md). This entry coverage
does not establish true Discord integration or Visual Tools support.
## Bounded generic Preferences E2E

The generic HTTP scene retains its original 110-second worker deadline,
120-second supervisor bound and five-second per-request/state bounds. It runs
all thirteen behavior groups, including pending timing/metadata and UTF-16
selection preservation, Restore No/Yes, immediate persistence, and final ASS
and hotkey checks. No scene or assertion is removed to fit the bound.

The timeout was cumulative harness work, not evidence of a hung timing editor.
The two failed runs stopped after ten groups at about 110.1 seconds. Their
347/365 Controls requests spent about 60.6 seconds dumping, transferring and
retaining complete native control trees; IO requests spent less than one second.
Unmeasured time includes state polling, parsing and target traversal; those
components were not independently profiled and are not assigned invented totals.

Commit `c1ae1faba1` introduced `Media-Choice` with a separate target resolution
for Home, every Down and Enter. Each resolution re-read the complete native tree
and scroll/state observation even though there was no intermediate assertion or
window transition in the combo selection sequence. The growing representative
scene paid that cost repeatedly. This identifies the introducing redundant-work
pattern, not a bisected first revision whose elapsed time exceeded 110 seconds.

The runner now resolves a target once for an uninterrupted sequence and still
submits every key as its own ordered native HTTP IO request. Only combo selection
uses a multi-key sequence; all existing single-key callers retain their behavior.
The existing native service validates the live window id for every IO request,
and the exact selected-index state assertion remains after Enter. There is no
cross-dialog window-id cache or change to the application or vendor service.

With this repair, the complete generic scene passed thirteen groups and exited
normally in 83.62 seconds; the final repeat also passed in 94.30 seconds, leaving the original deadline unchanged. Its eight
native captures, final ASS, immediate restored configuration, fixture result,
request trace and supervisor result remain reproducible artifacts. Of the old
run's 528 native inputs, 527 match the repaired run's prefix exactly; the sole
text difference is the expected isolated run-specific `input.ass` filename.
Every assertion assignment in the complete runner remains unchanged.

Reproduce from the repository root with a fixture built using the same feature
definitions, include paths and libraries as its host:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/preferences-timeout `
  -Port 8934
```

The scene keeps the private inactive desktop, isolated profile and private
Discord IPC endpoint. It neither connects a real Discord account nor changes
Visual Tools support.

## General file history capacity

The General Files control now edits the existing 0..16 MRU capacity. The shared
MRU service retains its insertion/load pruning and duplicate-rotation semantics;
Preferences does not eagerly trim history on Apply. The isolated real-entry
scene and reproduction command are documented in
[General preferences](gacui-general-preferences.md). Undo Levels now uses the same shared history service across all recording paths;
Normal-save UI state now controls the shared ASS writer for manual and every-change
writes, while recovery copies retain their explicit state-preservation policy.

## Audio Colors subset

Interface → Colors now edits the four existing audio marker colors and the
spectrum/waveform schemes, with the existing color picker and Skia consumers.
See [Audio Colors preferences](gacui-audio-colors-preferences.md) for the exact
six-option boundary, pending transaction, alpha behavior and capability guard.
The current Grid continuation also exposes all 13 Grid palette options and a
real CPS cell, with final integration status recorded in its topic. Other unlisted
Colors categories remain unported. Visual Tools remain outside this scope.

## Interface margin spin step

The native 1..10000 spinner now writes the shared margin step, and existing
editor Up/Down reads it at input time rather than retaining a startup value.
See [Margin spin step preferences](gacui-margin-spin-preferences.md) for the
exact Apply/Cancel/Restore, runtime, preservation and isolated E2E boundaries.
Visual Tools remain outside this scope.

## Grid palette and CPS column

The current implementation exposes all 13 `Colour/Subtitle Grid` options through
the existing RGB swatches and Preferences transaction, after adding their native
row/header drawing consumers. The column order is Line, Layer, Start, End, Style,
Actor, CPS, Text; CPS is 65 logical pixels wide and existing widths are retained.
CPS counting, formatting, shared warning/error thresholds, error-color gradient
and blackened text reuse the shared C++ Grid presentation chain. Ellipsized
header labels preserve configured widths at larger fonts. Standalone probes
without an Options model retain the original native theme.

Row backgrounds resolve selection/comment combinations; collision foreground
wins over selection and Standard. Header, left strip, active border and separator
colors have explicit consumers. Inframe retains alpha 64 and selected/comment
suppression, but now blends over the configurable ordinary background instead of
the earlier implicit dark fill. Apply refreshes native realized styles without
changing the current script, selected/active rows, history or uncommitted input.

See [Grid palette behavior and verification](gacui-grid-color-preferences.md) for
the complete key map, pending-edit and owner-preservation boundaries,
18-case specialty and final-composition oracles. The rebuilt final3
specialty passed 18/18 in 76.8649695 seconds; GridFont, GridFrame, GridDisplay and
GridFocus passed their complete scenes. All 13 generic Preferences groups passed
in 91.8636885 seconds, and the real main-entry suite passed 31 assertions in
56.375 seconds with two normal native exits; its 13 CLI-negative cases each
returned the expected exit 2. The 5000-character / 200-second long-row case
verifies CPS 25 before the 4096-byte display clip, alongside native
horizontal/vertical-line and CPS pixel checks. Nine changed C++ files completed
clang-tidy with exit zero and no new owned modernize/performance findings after
a complete changed-hunk audit and fixture-only designated-initializer correction. The final3 entry
rerun also retains the strict RGB assertion after fixing stale asynchronous
scroll coordinates within the original bound. Final standalone Grid passed all
20 native groups in
3.2753 seconds; the complete C++ rerun passed 2843 tests with 23 skips and zero
failures out of 2866 tests / 287 suites in 40.139 seconds. The original final3
captures were visually reviewed for the Standard-background swatch, fresh RGB
31/67/109, CPS 25, row boundaries and retained draft/selection; paired states
remain available. Visual Tools remain excluded.

### Historical Inframe-only acceptance

The earlier final Margin/Grid closure retained the original isolation and timeouts. Both
new specialties, complete existing GridFrame, all 13 generic Preferences groups
and all 27 real-entry assertions passed on the final version. Full C++ tests
passed 2843 cases with 23 explicitly skipped and no failures. The topic pages
record exact scope, failures, runtime oracles and reproducible commands; no
Visual Tools acceptance is implied.


## Translation Assistant whitespace navigation

Interface → Translation Assistant now exposes the native **Skip over whitespace**
checkbox. Apply, OK and confirmed Restore feed the existing shared option read by
`TranslationAssistantDialog::BadBlock`; no alternate navigation path is added.
The dedicated E2E uses the actual Subtitle menu and modal assistant, distinguishes
false/true Next and Previous behavior on mixed ASS blocks, preserves editor
drafts/history, and checks exact config scope plus final ASS events.

See [Translation Assistant preference closure](gacui-translation-preferences.md)
for reproduction, the 15 named cases and native renderer evidence. The
[runtime-first remaining inventory](gacui-preferences-remaining.md) records the
213-descriptor baseline and caveated literal-disabled counts. Resolution and
large-jump have their later closures; the Grid palette now has its own native
consumer implementation with its final E2E results recorded in the focused topic.
wx/STC-only settings still
cannot be enabled merely because a shared wx consumer exists. Visual Tools
remain out of scope.


Final-version acceptance passed the new 15-case Translation Preferences workflow,
all 13 generic Preferences groups, 27 real-entry assertions, and the existing
Translation Assistant document/loaded-media workflows (5/3 groups). Every run used
its original bounded supervisor and isolated profile with normal exit; the new
and generic Preferences workers retain the original 110-second limit. The
production target built with trial disabled. The topic document distinguishes
content invariants from exact selection revision/notification deltas and lists
the retained diagnostic attempts; no Visual Tools work is included.

The final complete C++ target also passed: 2866 tests from 287 suites,
2843 passed / 23 skipped / 0 failed. All three changed C++ sources completed
independent-database clang-tidy with no owned modernize/performance findings.


## Video fast-jump navigation

The native Video menu now exposes Fast jump backwards/forward, and the bundled
Subtitle Grid/Video Alt+Left / Alt+Right shortcuts reach those commands. Video →
Fast jump step in frames is a native 0..INT_MAX spinner (default 10), whose
Apply/OK/Restore values are consumed by the existing relative-frame and
Seek/playback chain on the already-loaded video. Zero/endpoint actions are no-ops;
large jumps do not trigger ordinary one-frame audio audition.

See [Fast jump navigation and Preferences](gacui-fast-jump-preferences.md) for the
exact config scope, draft/history preservation, overflow-safe endpoint behavior,
playing-navigation observations and reproduction. The
[remaining inventory](gacui-preferences-remaining.md) now marks this formerly
missing GacUI entry as closed; Visual Tools remain excluded.


Final Fast jump acceptance passed all 23 specialized cases, 13 generic Preferences
groups, 27 real-entry assertions and all 15 existing native media-command PASS
records. The complete C++ target ran 2866 tests from 287 suites: 2843 passed,
23 skipped and none failed. Production/trial targets built in their retained
RelWithDebInfo configurations; six changed C++ sources completed independent
clang-tidy without owned modernize/performance findings. Original deadlines,
complete config/document assertions and isolated-profile boundaries remain intact.


## Video Script Resolution

The real video-open completion path now consumes shared video-property policy,
resolution/LayoutRes choice requests and the existing resampler, publishing through
Gac's transactional document/history chain. Auto and default width/height affect
subsequent New documents; mismatch policy affects subsequent video opens. Applying
these options never rewrites the current script or reprocesses an existing video.

Native numeric controls retain 0..INT_MAX validation and remembered dimensions
while Auto disables editing. The displayed Always set/Always resample choices map
explicitly to shared stored values 3/2. Delayed opens cannot rewrite a document
which replaced/changed the initiating document. See [Script Resolution behavior,
reproduction and evidence](gacui-script-resolution-preferences.md) for detailed
policy semantics, complete-owner protection, real-video content oracles and final
bounded verification. No Visual Tools work is included.

Final Script Resolution acceptance passed 32 specialized cases, all 13 generic
Preferences groups and all 29 real-entry assertions. The reused manual Resample
workflow passed all six groups; the full C++ suite completed 2866 tests with
2843 passed, 23 skipped and no failures. All existing timeouts were retained,
with native captures, complete states and hashes in the focused closure manifest.

## Dictionary directory

Interface → Dictionaries path uses the current per-page draft, Apply/Cancel
baseline and existing `Path/Dictionary` persistence. It is editable with
Hunspell, and new spell-checking sessions use the applied directory without
rebuilding an already-open session. See the [dictionary directory contract and
process/native checks](gacui-dictionary-preferences.md).

## Editor area preferred height

Interface → Edit box height now edits the existing
`Subtitle/Edit Box/Display Height` option through the XML `NumericSpinner`.
The value describes the whole upper workspace area above the Subtitle Grid,
not the subtitle text body's height. `-1` selects automatic sizing; `0..2000`
requests a logical height subject to the existing editor, media and grid minima.
The control retains its original preview index so unrelated bindings are not
renumbered. It uses the current gettext caption, per-page raw/typed draft,
baseline and single validation result rather than restoring an older form reader.

Apply updates the live workspace and persists the option; Cancel discards only
the unapplied draft. Confirmed Restore immediately persists the automatic default
and establishes a clean baseline, so a later Cancel does not undo that reset.
Incomplete, fractional, overflow and out-of-range raw values remain visible and
disable acceptance. Applying an unrelated preference does not reissue the height
option or discard a session divider override.

The layout keeps requested and applied track sizes separate. A small window
temporarily clamps the requested height while reserving the grid; growing it
restores the request. Native main/audio/video splitters remain independent and
their session adjustments do not write the preference. Explicit height includes
the Original row and wrapped Commands Bar, increasing only when their actual
minimum requires it; automatic sizing adds and removes their extra height.
Video zoom may request a new automatic height, but must not replace an explicit
height. Resize and visibility changes do not rebuild the control tree.

The missing saved-height consumer follows the read-only preview introduced in
`293d3617e`. The request/applied separation also addresses the clamped-track
feedback introduced with resizable panes in `e15066a5f`; extra controls must not
restore the stale pre-change snapshot added in `212eaf0fc`. This is a Gac-only
integration, not a shared backend or vendor change.

Reproduce the behavior with `gacui_workspace_smoke`,
`gacui_editor_height_preferences_http_smoke` and
`gacui_preferences_editor_height_process_e2e`. The native test records
`editor-area-height.tsv` and actual workspace captures; the HTTP scenario records
15 named transaction cases, complete configuration diffs and complex-owner
invariants. The process test separately verifies persistence after restart; it
does not stand in for native layout behavior. Outputs stay under the selected
build directory's `artifacts` tree. Acceptance is scoped to the configurations
actually run, not all platforms, themes or DPI settings.

Final integration acceptance on Windows x64 / RelWithDebInfo passed 15 distinct
CTest entries with no failures or skips, including the 39-group native Workspace
suite, the 15-case height transaction, complete Preferences/UIA/layout workflows,
English/Chinese/fallback locales, both 1.5-scale font matrices, and the English
and Chinese real-menu UIA workflows in the trial-disabled shipping application.
The complete `test-aegisub` target ran 2876 tests: 2853 passed, 23 existing skips
and no failures. All seven changed C++ sources completed independent-database
clang-tidy without new changed-line modernize/performance findings.

The final native scene also retains three predefined complete lower/upper/auto
cycles. Each must recover the same full workspace and Commands Bar geometry,
without replacing the expected snapshot between cycles. The earlier allocation
change between a Commands row's minimum and allocated height is retained as an
observation, not relabeled as a repaired vendor defect. The task's JUnit,
supervisors, TSVs, screenshots and failure diagnostics are under
`build-dir/artifacts/editor-height-integration` and the selected fixture artifact
directories; this is not a rerun of every historical GUI suite.
