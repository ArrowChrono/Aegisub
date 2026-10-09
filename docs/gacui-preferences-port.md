# GacUI Preferences — editable scope and readonly migration preview

## Current UI and scope

The production `app/options` command and View → Options entry open Preferences
without requiring a subtitle document. The ordinary dialog now presents the
complete wx category tree, with fifteen pages and 216 additional readonly fields.
Only the nine options listed below are editable and effective through this form.
The additional pages are an inspection surface, not an expansion of the Apply or
Restore Defaults contract.

XML owns navigation, scrolling, grouped forms, and control enablement. Generated
observable properties carry the displayed state; C++ loads the existing Options
store and implements the nine-option actions. The implementation does not build
controls imperatively, invoke reflection at runtime, or add a generic widget
framework.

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

## Exact editable option scope and activation

No option key or configuration default is added or changed. Existing values,
including invalid legacy seeds, are displayed without silently clamping them.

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
does not add updater, toolbar, autoload, Undo-limit, or other backend consumption
chains.

## Readonly inventory and source conditions

`src/ui/gacui/preferences_placeholders.cpp` is the authoritative inventory:
fifteen page descriptors and 216 field descriptors, with original source labels,
option keys, kinds, and wx source guards. Generated extraction files in a build
directory are handoff evidence, not runtime configuration.

The inventory is a **source-guard superset**, not a capability report for the
current build. Conditional fields remain inspectable and their label tooltips
state the source condition. A stored option value does not prove that the
corresponding optional wx feature or backend was compiled in. No frontend feature
option, fabricated capability mask, or backend/device enumeration is introduced.

One observable `PreviewValues` array carries the stable field-index mapping.
At Show, `ReadPreferencesPlaceholderSnapshot()` reads existing values and C++
loads that array. Each preview value control is disabled; its independent label
remains active and has the tooltip "Editing UI not ported; cannot change here".
Conditional labels add their original source condition.

Readonly scalar fields show their exact snapshot strings. Booleans can display
`true`, `false`, or an explicit unavailable value; a missing Boolean is not
presented as a valid unchecked setting. Empty stored strings remain empty.
Choice fields show stored values rather than fabricating enumerated display
choices. Colors retain raw ASS alpha semantics. Missing options are explicitly
Unavailable; other read/type errors propagate rather than being silently hidden.

Hotkeys, Commands Bar, Discord status, and other non-option models show only the
source-derived structural description and an explicit model-unavailable state.
They do not invent shortcut bindings, command rows, online state, or extra
backend implementations. The Advanced notice is source warning text, not a
fabricated model value.

These 216 fields never enter ReadForm, Apply, OK, or Restore Defaults. Their
presence does not imply that the underlying options lack existing consumers; it
means only that their editing UI is not ported here.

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
## Apply, Cancel, and Restore boundaries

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

## Validation status and required artifacts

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
SceneChange backend/Skia-only preview fields. The remaining 202 preview fields
stay readonly and outside saving/default reset. Editable/default scope is exactly
23 options including the preceding nine.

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
