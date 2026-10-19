# GacUI Style Editor

The dialog's controls and nesting are defined by `src/ui/gacui/resources/style_editor.xml`.
`StyleEditorDialog` owns an editable `AssStyle` copy, the transient preview ASS file,
and the configured subtitle renderer (libass or a discovered CSRI provider).
Applying `Subtitle/Provider` recreates an open preview's renderer without mutating
the document. No native font dialog is used for preview.

## Control parity

The editable fields mirror the wx Style Editor: name; inline font family and variant;
font size; bold, italic, underline and strikeout; optional compact-mode Vertical;
primary, secondary, outline and shadow colours including ASS alpha; left, right and
vertical margins; numpad alignment; outline width, shadow distance and opaque box;
X/Y scale, rotation, spacing and encoding. The preview has editable sample text and
background colour. OK, Cancel, Apply and Help remain separate actions.

Numeric fields reuse the shared XML NumericSpinner, with ten independently configured
ranges, steps, defaults and empty-input defaults. Font size permits one decimal place
and steps by 1; outline, shadow, scales, angle and spacing permit one decimal place
and step by 0.1. Margins remain whole pixels with a step of 1. Mouse arrows and
unmodified Up/Down share the component's stepping, without clamping or double
stepping on key release. Enter or focus loss materializes an exactly empty field's
configured default; invalid nonempty text is not repaired.

The user-selected policy is strict one-decimal precision for floating fields.
Loading higher-precision or exponent-form values preserves their displayed text,
but disables Apply/OK until the user supplies legal input. It does not round existing
styles merely by opening the dialog. Invalid numeric drafts do not update the work
copy or preview; a legacy-invalid initial form can therefore have no preview until
corrected. NumericSpinner Valid/ParsedValue are the sole numeric publication authority.
Section rows derive their minimum size from their children; numeric editors and
alignment do not stretch vertically into spare space.

The font-family model is supplied by the caller. The dialog preserves catalog family
IDs for list selections, accepts manually typed names, retains the complete family
list and highlights prefix/contains matches according to the two font preferences.
Auto-expand does not replace the typed query: Escape dismisses only the open family
popup, while Enter commits its highlighted choice without accepting the whole dialog.
It uses the shared variant-choice
and automatic-pinning policies, and probes the selected family again when applying a
family change. Explicit B/I or variant choices suppress implicit pinning. Names longer
than GDI's face limit receive a warning rather than silent truncation. The vertical
checkbox is shown only in compact mode and enabled only for a family with recorded
vertical capability. System-list mode keeps `@` faces in the caller's family list.

## Preview and publication

The renderer sees a private ASS file whose sample style is named Default, centred,
and has zero margins, matching wx preview behaviour. PlayRes and LayoutRes follow
only the preview viewport; the document's resolutions, timings, dialogue margins
and override positions are not resampled. Fonts attached to the document are passed
through the immutable transient-font set. The rendered BGRA frame is displayed as a
GacUI image, not as a themed label imitating the font. Provider creation failure uses
the exact wx No subtitles provider notification through the existing sink. Load/draw
failures remain silent as in wx, and do not introduce a new status control.

Colour-picker live changes affect only the style draft and rendered sample. Picker
Cancel/native close restores the colour it was opened with. Sample-background
changes use the style-editor preference, as in wx, rather than a document field.

Apply validates and publishes through the caller's callback but leaves the dialog
open. OK uses that same callback and closes only when accepted. Cancel, Escape and
native close discard changes made since the most recent successful Apply; they do
not undo an earlier Apply. A callback returning false or throwing keeps the dialog
open. Apply errors use the existing NotificationSink, with the exact Style name
conflict title/message for the defined duplicate-name error. Numeric invalid drafts
show the first invalid field and its localized range/precision reason in the dialog,
without notifying through a modal sink on each keystroke. The callback can
therefore serve current-script, new/copied or stored styles
without the dialog assuming ownership of a storage entry.

### Numeric validation presentation (P6)

`ReadControls` builds a candidate `AssStyle` from the current work copy and collects
the first invalid NumericSpinner as a field identifier plus a localized reason
message. It publishes these through the generated `InvalidField` and `ValidationText`
properties. XML binds the validation label's visibility and both OK/Apply enabled
states to `InvalidField`; there is no independent acceptance-validity flag to drift
from the displayed error. Correcting the final invalid field clears the message.

The hint uses the shared `wrapping_label.xml` resource's
`WrappingLabelTemplate`: it wraps using the label's current font and theme text
colour, and its measured height participates in layout. Preferences consumes the
same resource rather than maintaining another wrapping template.

An invalid expected draft leaves all typed text and the previous work copy intact;
neither a partial style nor a partial preview is published. A missing spinner or
invalid spinner configuration is an internal invariant failure and still throws,
not a user validation message or a silently repaired value. Numeric precision,
empty-input defaults, ranges, colour drafts, publication callbacks and owned-dialog
lifetime remain unchanged by this presentation refactor.

`EditorWindow::OpenStyleEditor` captures document revision and the original style
name. A changed document invalidates publication. Names normalize commas to
semicolons. Conflicts are checked before the wx-compatible Yes/No/Cancel prompt to
rename references. Yes updates all dialogue Style fields and exact `\r` references;
No leaves references unchanged; Cancel does not publish.

`SubtitleDocument::ApplyStyle` addresses the first style with an original name.
`ApplyManagedStyle` addresses an ordered definition by index, or uses -1 for New/Copy.
Both use one transaction implementation. An earlier non-winning duplicate definition is not allowed
to overwrite a last-compatible-winner name: it must be renamed uniquely, matching wx conflict
validation. Rename staging copies `AssDialogueBase` fields so IDs and intrusive-list
hooks survive; one history record covers styles and optionally dialogue references.
Selection, active-line and text-caret bookmarks are preserved through Undo/Redo.

## Verification

Build `AegisubGac` and `gacui-style-editor-smoke` in the configured build directory.
The dedicated test is `gacui_style_editor_smoke`, or run the repository supervisor
from the repository root with:

```powershell
./tests/smoke/run-gacui-runtime-smoke.ps1 `
  -Executable build-dir/RelWithDebInfo/gacui-style-editor-smoke.exe `
  -ArtifactsRoot build-dir/artifacts -Suite style-editor -TimeoutSeconds 90
```

The configured runtime dependencies must be available to the supervisor process.
The test installs `FakeClipboardService` before constructing any window and verifies
its identity. Native mouse/keyboard IO is restricted to the supervisor's private
non-input desktop and owned windows. Control client bounds and every ancestor clip
are checked before input; popup rows are realised before choosing by actual bounds.
The supervisor terminates the process tree on its finite timeout.

Artifacts include native initial/edited window BMPs, input/output ASS files, a separate
action trace, expected output metadata, a five-scenario result report and supervisor
status. Scenarios cover editable fields and real ASS sample rendering, native font /
variant / encoding choices, colour OK, all nine alignments, Apply followed by Cancel,
rename Yes/No/Cancel and conflicts, one-step style/reference Undo/Redo, source-revision
invalidation, New/Copy Apply/Cancel and exact earlier non-winning duplicate definition edits.

The Style Manager supplies storage and catalogue persistence callbacks. Those
manager operations are not implemented inside this dialog, and Help opens the style
manual rather than launching a documentation process during automated verification.




## Form hierarchy and visual verification

The wx constructor's eight group boundaries are retained as XML GroupBoxes:
Style Name, Font, Colors, Margins, Alignment, Outline, Miscellaneous and Preview
(the margin/alignment row contains two distinct groups). The left column keeps
name/font/colours/margins and alignment; the right column keeps outline/misc/preview.
Outline labels and their spin editors share one row; miscellaneous fields form two
label/editor pairs per row with a full-width Encoding row. Colour swatches and the
preview background button keep compact intrinsic widths instead of filling their
cells. Footer buttons retain intrinsic widths at the right, rather than splitting
the entire window into four equal buttons. Font checkboxes and colour swatches use
content-derived centred rows. XML declares 12-DIP control fonts and compact spin
arrows independently of the preview's ASS font.

The previous flat-label form and forced 860-by-680 minimum were not sufficient
visual parity despite passing behavior and containment checks. The corrected form
has a 700-by-420 logical minimum, with the actual fitted bounds still determined
by child controls. Native private-desktop captures at 120 DPI are checked for the
above hierarchy, paired field layout, swatch density, footer positions and resized
preview alongside the existing all-ancestor clipping checks. The five native
behavior scenarios still run unchanged; screenshots are evidence for the exact
source snapshot that generated them, not a substitute for later integrated gates.

## Primary entry and persisted placement

The primary workspace metadata row retains the wx Edit button beside its style
combo. Its enabled state follows the active dialogue's actually assigned style,
not the ActiveStyle snapshot API's fallback. External style publications refresh
only the style list, assigned selection and Edit state; actor/effect and other
metadata drafts are not reloaded. The dialog's deferred owner cleanup is tied to
the closing instance's identity and lifetime, so a replacement is not retired by
an older completion.

Tool/Style Editor persists physical X/Y/Width/Height and maximized state. Default
placement centres on the parent. Saved placement follows wx's monitor-selection
and inclusive work-area clamp, while preserving fitted minimum dimensions. The
view grows native dimensions with ceiling-safe conversion only when needed; a
valid saved physical size is not canonicalized through another logical roundtrip.

The native Style smoke additionally opens the compiled primary Edit entry,
checks exact physical saved/restored and offscreen-clamped rectangles, and stages
actor/effect drafts across external style addition, assigned-definition removal
by rename and Undo. It also publishes a managed style while a Font preview is
live, checking that temporary font tags do not enter committed style history.
The rapid-reopen cleanup boundary is protected by instance identity; the current
suite covers ordinary owned close/reopen, not a deterministically forced gap
between the two deferred completion jobs.

The earlier strict-precision numeric migration passed nine bounded native HTTP groups,
including legacy-invalid colour display, real arrow/key stepping, isolated empty-default
commits, legal Enter acceptance, and exact two-step style Undo/Redo. The current result is
`build-gacui/artifacts/gacui-automation-style-http-a1fd0129ce4d4b39b4e86054e84ab18c`.
Saved colour swatches refresh independently of numeric validity; invalid fields do not
hide existing colour information. The related Style Editor, Style Manager and media-menu
gates also passed. This is that migration's historical evidence, not evidence for
every subsequent layout or validation change. P6 adds the field/reason presentation
described above; P7's final combination gate must be recorded against its actual
final resources. No all-platform, all-language, all-theme or all-DPI parity is
claimed here.
