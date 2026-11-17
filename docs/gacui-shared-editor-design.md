# GacUI shared native editor design

## Decision and scope

The selected direction, dated 2026-10-20, is an application-owned **GacUI
native shared editor** for ASS dialogue text and Lua source. Do not embed
Scintilla, bring back wx controls, or build two independent editing engines.
Use the existing wx editors as behavior references and optional measured
baselines, not as dependencies of the new control.

This is a design and acceptance plan, not an implementation receipt. It covers
EDIT-12/13/14, LUA-03 and their relevant PREF-04/05 consumers in the
[migration ledger](gacui-migration-ledger.md). Existing missing/deferred
consumers remain missing/deferred until an implementation batch explicitly
delivers and verifies them. No product code, dependency, build configuration
or test result is changed by this decision.

**No new GacUI source modifications are part of the selected route.** This
includes edits to `vendor/gacui`, forks, copied-and-modified framework
implementations, and build-time rewriting of generated dependency sources.
Existing unrelated dependency adaptations are not removed or extended here.
Use public extension points and application-owned components. If a required
contract cannot be met, stop that dependent phase and record the evidence;
an upstream change or a scope reduction needs a separate decision.

This constraint does not mean that an unmodified `GuiMultilineTextBox` already
provides a code editor. The application must own editing transactions and
language-specific policies. Public paragraph layout can supply shaping,
wrapping and caret primitives, but complete range geometry, IME lifecycle and
accessibility are **feasibility gates**, not established capabilities.

The first supported implementation target is the existing Windows Direct2D
Gac host. Keep shared editing and language logic platform-neutral. A Windows
adapter does not establish Linux/macOS, GDI, hosted, remote or TUI support.
Scintilla is not an automatic fallback if a native gate fails.

## Current evidence and implications

| Evidence in the current source | Design implication |
| --- | --- |
| `GuiMultilineTextBox` derives from `GuiDocumentViewer`; `GuiDocumentConfig` separates `paragraphMode` from `wrapLine`. See [GacUI declarations](../vendor/gacui/Import/GacUI.h), `GuiDocumentConfig` and `GuiMultilineTextBox`. | A single logical line with multiple visual lines is possible. The historical colorized-text/colorizer/autocomplete API is not the API in this vendored version. |
| `GuiDocumentCommonInterface::EditTextInternal` emits `TextChanged` before recording its Undo step; public edit methods are non-virtual and the notification has no edit delta. See [GacUI implementation](../vendor/gacui/Import/GacUI.cpp). | Do not build the new editing contract by changing text again inside `TextChanged`, or assume a subclass can intercept every default mutation. |
| The document renderer has lazy paragraph layout, clipping and recycling, but `SetSelection` scans paragraph metadata; `DocumentModel::EditRunNoCopy` modifies the paragraph list even for a same-paragraph edit. | Visible-only painting does not prove that caret movement or editing is independent of total line count. These are static cost observations, not measured regressions. |
| Windows paragraph layout uses DirectWrite cluster/line metrics and hit-testing. `SetColor` also invalidates formatting auxiliary data. See [Windows implementation](../vendor/gacui/Import/GacUI.Windows.cpp), `WindowsDirect2DParagraph`. | Reuse shaping rather than measuring glyphs manually. Do not assume a style-only change is automatically paint-only or all Unicode interaction is already correct. |
| [ASS style projection](gacui-ass-style-projection.md) rebuilds foreground runs synchronously and deliberately preserves text/history. | It proves a useful integration boundary, not automatic highlighting, independent decorations or a scalable Lua highlighting implementation. |
| [Current body integration](../src/ui/gacui/editor_window.cpp), `UpdateBody`, preserves physical paragraphs during native edits, while the document normalizes newlines to `\N`. | The new ASS editor must establish one-logical-line input semantics at the editing boundary, not retain this temporary dual representation as its final contract. |
| [Lua service boundaries](gacui-service-preferences.md) distinguish external DAP from a Workspace. [Lua document implementation](../src/automation/lua_workspace_document.cpp) still uses the old context and subtitle controllers. | Reuse neutral backends, but do not treat the existing Lua document/runner frontend as a ready Gac owner. |

## Architecture without dependency edits

```text
Existing subtitle document / Lua source document owner
                 |
      accepted edit batches and versioned snapshots
                 |
Application-owned shared editor control
  editing commands, selection, viewport, decorations, popup coordination
                 |
Public GacUI control / composition / element / paragraph interfaces
                 |
Existing Gac renderer, with bounded application platform adapters if needed

ASS policy and local language assistance ----> shared editor
Lua policy and LuaLS adapter ----------------> shared editor
Lua Workspace/debug session ----------------> source and gutter projections
```

These are responsibility boundaries, not a requirement to create a class,
interface or service for every box. Start with one native implementation and
two concrete consumers; do not introduce a plugin registry or multi-backend
framework for hypothetical editors.

### Control and rendering

Use an application-owned `GuiControl` and rendering element. It must not install
the stock `GuiDocumentCommonInterface` editing handlers and then compete with
them. GacUI owns native dispatch, composition, clipping, focus infrastructure,
render targets and paragraph shaping. The application owns text editing policy,
transactions, viewport scheduling and editor-specific rendering.

Public extension points include:

- composition `GetRenderTarget()`;
- resource manager `GetLayoutProvider()` and `RegisterRendererFactory()`;
- `IGuiGraphicsLayoutProvider::CreateParagraph()`;
- `IGuiGraphicsRenderer` render-target, render and finalization lifecycle;
- paragraph wrapping, maximum width, styles, caret navigation and hit-testing.

See [graphics interfaces](../vendor/gacui/Import/GacUI.h). Register a distinct
application element; do not replace a stock renderer registration or access
its protected cache.

The element owns its layout/cache objects and borrows the current render
target. Retire target-bound resources on the renderer's target-change/finalize
boundary before using a replacement target. Stop publication and detach input
subscriptions/message handlers before destroying their controls or native
owner. Shared ownership of a paragraph is not permission to outlive its device
resources. Keep document mutation and popup creation outside rendering callbacks.

Phase 0 chooses the smallest viable presentation implementation:

1. An application-controlled `GuiDocumentElement` projection may be sufficient
   if geometry and measured costs meet the contract. It must not own a second
   editable model or history.
2. Otherwise, keep a viewport-bounded cache of public `IGuiGraphicsParagraph`
   instances in the application element. This avoids making the stock document
   renderer responsible for editor-wide selection and list mutation, while
   retaining GacUI shaping. Changed paragraph text requires a new paragraph;
   no public in-place text mutation API has been established.

This is a bounded choice within the native route, not two production backends
to maintain indefinitely. Do not copy GacUI's editor implementation into the
application. Do not start with a new rope, piece table or parser generator:
justify storage/index changes from the agreed workloads and measured costs.

The shell, layout, gutter placement, completion list and debugger panes should
use the existing compiled XML/MVVM path and EazyLayout where suitable. Editing
and high-frequency rendering belong in C++. Use spans and batched drawing,
not a separate control/composition per character, token or diagnostic.

### Authoritative state and transactions

The existing subtitle document remains authoritative for committed ASS text,
selected-row application, history and save checkpoints. A Lua source document
owns its editable source, revision, history and save/conflict state. The editor
holds a versioned presentation snapshot and transient interaction state, not
another independently writable domain document.

An IME preedit is explicitly temporary and is not committed source. Source,
clean checkpoint, persisted-target baseline and executed-source snapshot have
different meanings; none should be silently overwritten to synchronize views.

All mutations follow one application-owned command path:

1. Capture owner identity, expected revision and selection.
2. Translate the input through the ASS or Lua policy into a range-edit batch.
3. Validate range boundaries and the batch against that revision.
4. Have the owning document accept the batch as one transaction.
5. Publish the accepted text, selection and invalidated ranges to the view and
   language services.

Keyboard input, IME commit, paste, cut, drop, drag, completion, formatting,
context menus, programmatic commands and Undo/Redo must use this contract.
No independent mutation through a hidden stock textbox is permitted.

The minimum edit information is a source identity, before/after revision,
half-open replaced ranges, inserted/deleted text, before/after selection,
origin and user-action boundary. Multiple edits must be checked together for
range overlap and validity before publication. One completion with additional
edits, one pair insertion or one formatting action is one Undo operation.
Typing coalescence is separate from an atomic action and must end at the
appropriate navigation, source-rebind or other domain boundary.

ASS delegates to existing document history, including multi-row semantics;
it must not add a competing local Undo stack. Lua needs one history per source
document, retained across view switches. Style/diagnostic changes never create
text edits, dirty state, revisions or Undo steps.

## Capabilities to add in the application

“Missing GacUI capability” below means missing from the ready-made editor
surface, not authorization to modify the framework.

| Capability | Application-side owner and approach | Required proof |
| --- | --- | --- |
| Edit deltas, batching and history routing | Shared editing commands and document adapters, without stock default editing handlers | Every mutation route has the same atomicity and history semantics |
| Input and semantic selection | Shared input controller plus ASS/Lua policy | Mouse ordering, selection direction, capture loss, drag, shortcuts and IME commit/cancel |
| Visible paragraphs, wrap, scrolling and gutter | Shared viewport and chosen public paragraph presentation | Logical/visual line mapping, exact caret visibility, bounded work and stable fractional-DPI resize |
| Syntax and diagnostic projection | Versioned spans, with text/metrics/paint invalidation distinguished where public APIs allow | No text/history changes; changed-only publication; no unsupported paint-only performance claim |
| Range geometry and decoration | Shared geometry contract; public paragraph API first | Wrapped, bidi and cluster ranges produce correct visual fragments, not a rectangle guessed from endpoints |
| Completion, signature help and hover | Gac popup/list controls, one explicit interaction owner | Caret/source/revision checks, current geometry, focus, dismissal and bounded asynchronous lifetime |
| Character representation and color swatches | Source-preserving display mapping and hit-testing | Clipboard/Undo/source offsets unchanged; selection and wrapping remain correct |
| IME lifecycle | Shared editing state plus a bounded Windows adapter if necessary | Native preedit, commit, cancel, reconversion where supported, focus/rebind and candidate placement |
| Automation and accessibility | Application observation/input integration and accessible text provider where required | AutomationService and screen-reader/UIA behavior are verified separately |

### Feasibility gates

**Geometry.** The public paragraph interface exposes caret bounds and point
hit-testing, not a ready-made range-to-visual-fragments or visual-line-metrics
API. Prove a public-API approach on wrap, mixed bidi, combining characters and
non-BMP text before using it for diagnostics, selection overlays or swatches.
Joining the first and last caret rectangle is not an acceptable approximation.

Do not downcast to the internal Windows paragraph implementation or read its
`IDWriteTextLayout`. If public APIs are insufficient, an application-owned
Windows DirectWrite layout adapter is a candidate only when the **same layout**
owns text drawing, caret/hit-testing and decorations. A second “equivalent”
layout used only to guess decoration positions is not acceptable. Such an
adapter adds implementation and platform cost and needs an explicit Phase 0
review; it is not a pre-approved rewrite of the rendering system.

**IME.** Public `GuiGraphicsHost::SetCaretPoint` supplies native caret placement,
not a demonstrated composition transaction API. Windows exposes
`IWindowsForm::InstallMessageHandler`/`UninstallMessageHandler`; these are
possible application bridge points, not evidence that the full interaction is
solved. Preserve handler ownership, focus and destruction ordering. Do not
infer preedit boundaries from a stream of committed `charInput` events.

**Accessibility.** The current Windows UIA provider recognizes text controls
through `GuiDocumentCommonInterface`. A custom control does not automatically
receive equivalent Text/ValuePattern support. An application provider must
coexist with the Gac window's provider tree; installing a message handler alone
does not prove this. Do not inherit a stock text interface merely to masquerade
as a textbox while keeping an unrelated source model.

See [Windows public interfaces](../vendor/gacui/Import/GacUI.Windows.h) and
[UIA implementation](../vendor/gacui/Import/GacUI.Windows.cpp). Record these
three outcomes individually. If a required gate fails, keep the current
product control and report the blocker; do not ship incomplete behavior,
silently change dependencies or switch to Scintilla.

## ASS responsibilities

The ASS policy edits raw dialogue source as **one logical line**, with soft
wrapping controlled by the viewport. `\N`, `\n` and `\h` remain source sequences;
visual wrapping never inserts source characters. Shift+Enter inserts `\N`.
Ordinary Enter retains the owning subtitle workflow's command semantics.
Paste/drop newline normalization must preserve the established ASS behavior,
not silently concatenate lines as the stock single-line policy does.

Reuse the existing implementations rather than translating wx event code:

- [ASS tokenizer and syntax types](../libaegisub/include/libaegisub/ass/dialogue_parser.h);
- [subtitle edit operations](../src/subtitle_edit_ops.h): block navigation and
  movement, pair edits, tag/escape selection, drag planning and color spans;
- [character markers](../src/subtitle_character_markers.h): classification and
  contextual assistance, without copying Scintilla-specific indicator workarounds;
- [calltip provider](../libaegisub/include/libaegisub/calltip_provider.h).

Preserve the actual selection behavior, including tag-name versus parameter
selection, the repeated-double-click behavior of `\pos`/`\move`, escape
selection and ordinary body words. Pair completion is context-sensitive,
not a blanket rule applied inside all text.

Preserve the current swatch scope and opt-in click-to-edit policy. Existing
wx swatches do not establish alpha or nested-transform color editing; these
need explicit writeback contracts before expansion. A release-triggered color
action must still refer to the same span/revision, with no intervening drag or
selection. Cancel must leave source/history unchanged.

Tag and body presentation should be separate span classifications over the
same source, not separate editable child controls. Spell checking, calltips,
character explanations and numeric diagnostics share presentation mechanisms,
but retain their different semantic owners and interaction priorities.

### Tag completion and validation

ASS assistance can be an in-process service. LSP-style completion, diagnostics,
signature help and edits do not require an ASS language-server process.

There is already duplicated tag knowledge in
[override prototypes](../src/ass_override.cpp),
[calltip signatures](../libaegisub/common/calltip_provider.cpp) and
[color tag names](../src/subtitle_edit_ops.h). Before adding completion metadata,
consolidate the applicable definitions into a shared read-only source at a
dependency-safe layer. Preserve parser matching order and compatibility;
do not create a fourth tag table or a custom code generator.

Validation must distinguish incomplete input, malformed syntax, compatibility
warnings and semantic constraints. Existing permissive numeric/color parsing
is not a strict validation oracle. Retain raw spans and text, allow intermediate
inputs such as an unfinished negative number, and never clamp or rewrite
user input merely to clear a diagnostic.

## Lua and Workspace responsibilities

The Lua policy owns real multiline text, indentation, Lua-aware pairs,
identifier selection and lexical state across long strings/comments. Wrapping
is configurable. Shared editor features include line numbers, breakpoints,
execution markers, diagnostics, completion and hover presentation; the editor
does not own a debugger or language-server process.

Reuse neutral backends such as
[LuaLanguageServer](../src/automation/lua_language_server.h),
[LuaLanguageEnvironment](../src/automation/lua_language_environment.h),
[source tools](../src/automation/lua_source_tools.h),
[run snapshots and source registry](../src/automation/lua_workspace_run.h) and
[DebugSession](../src/automation/automation_debug_session.h).

The Workspace owner must provide:

- file and virtual/karaoke source identity, revision, dirty/clean checkpoint,
  external-change baseline, save/reload/conflict and guarded close;
- a Gac adapter for applying karaoke source through the current subtitle
  document, not the old `agi::Context` path;
- LuaLS start/connect/reconfigure/failure/close ownership and observable status;
- Run/Debug invocation ownership, cancellation, stop/detach, panes and shutdown;
- immutable executed-source snapshots and breakpoint/source mapping.

The existing [LuaWorkspaceDocument](../src/automation/lua_workspace_document.cpp)
and [wx runner](../src/lua_workspace_runner.h) contain frontend dependencies;
their semantics are references, not proof of a neutral implementation.

Karaoke source can be edited as multiline Lua and serialized back to an ASS
physical single line on Apply. This is a source-document projection, not the
same operation as editing raw ASS dialogue. Check document generation and
dialogue identity before applying, and preserve conflict detection.

Only show an execution marker in the editable buffer when its identity and
revision match the executed snapshot. Otherwise show the independently owned,
read-only executed source. A source tab switch must not move the debugger to a
different source merely because line numbers coincide.

## Coordinates, decorations and asynchronous publication

Use explicit coordinate contracts:

- shared source ranges and existing ASS/Lua helper edits: UTF-8 byte offsets;
- Gac paragraph positions: native string units, UTF-16 on the Windows target;
- LSP positions: line/character using the negotiated encoding; the current
  LuaLS client requests UTF-16;
- display positions: visual line/fragment, caret affinity and logical geometry;
- device coordinates: converted only at the platform/input boundary.

Conversions belong to the same source revision. Reuse existing conversion
rules, adding line indexes or per-line maps when needed rather than scanning
the entire source separately for every diagnostic. Unicode scalars, UTF-16
units and editable grapheme/cluster boundaries are not interchangeable.

Distinguish source-neutral overlays, representations of existing characters,
and inlays with visual advance. Initial parity needs overlays/representations;
general LSP inlays are not a prerequisite. `DocumentEmbeddedObjectRun` is not a
zero-source-length decoration: its representation participates in caret space.
Never insert marker labels or swatch placeholders into saved/copied source.

Render ordering must be explicit for current-line/search backgrounds,
selection, syntax foreground, diagnostics, pair markers and caret. Themes
must preserve selection/diagnostic visibility. Hover and completion anchors
come from the actual laid-out owner and viewport, not estimated character width.

Track a presentation generation separately from source revision. Caret,
selection, viewport, layout and decoration changes can require a new frame
without editing source. A paint observation identifies both the source
identity/revision and the presentation generation actually drawn, with the
selection/viewport/style state needed to check the originating operation.

Workers consume immutable snapshots, never controls or mutable paragraph
objects. Publication checks source/session identity, revision and relevant
configuration generation; completion additionally checks its request and
current interaction/selection. Debug events also check invocation identity.
Invalidate work on source rebinding, close and shutdown, and release UI
subscriptions before their borrowed owners disappear.

Typing, caret movement and local lexical feedback must not wait for LuaLS.
Coalesce background analysis within a bounded policy without coalescing away
user edits. The current [LuaLS sync](../src/automation/lua_language_server.cpp),
`SyncDocument`, sends whole text; incremental buffer editing, incremental
lexing and incremental LSP transport are three distinct capabilities.
Preserve correct full synchronization initially if it meets the workload;
introduce ranged synchronization only with a verified server contract and
ordered revisions. An unavailable server must be visible without disabling
ordinary local editing.

## Implementation phases

All phases below are future work. Phase labels are local to this design, not
continuations of historical migration batch numbers.

| Phase | Deliverable | Exit boundary |
| --- | --- | --- |
| 0. Public API feasibility and baseline | One bounded native host experiment covering wrap/bidi range geometry, real IME and accessible text; compare document-element and public-paragraph presentation only as needed; freeze workloads and budgets | All required capability gates have native evidence; choose one presentation path and record any bounded Windows adapters. No dependency patch/private access. Failure blocks replacement, not just the final polish phase. |
| 1. Shared editing foundation | Application-owned edit batches, source/coordinate contracts, selection, clipboard, viewport, history adapters and decoration invalidation | Both ASS and Lua consumers exercise the same foundation; no competing text/history owner; representative Unicode, multi-edit Undo and lifecycle scenarios pass |
| 2. ASS parity | Single logical line, soft wrap, block/tag/body interactions, pairs, markers, calltips, swatches and supported inline assistance | Current wx behavior is compared explicitly; real subtitle selection/history/save workflows pass; only delivered preferences become enabled |
| 3. Lua source Workspace | File/virtual-source owners, local source editing/highlighting, per-document history, dirty/save/conflict/close and editor preferences | Multidocument and ASS-backed source workflows pass, including failed/cancelled save and owner replacement |
| 4. Language assistance | LuaLS lifecycle and versioned completion/diagnostics; separately scoped ASS tag-definition consolidation and completion/validation | Stale results cannot edit or decorate the wrong revision; multi-edit completion is atomic; real server integration is separate from controlled-peer coverage |
| 5. Debug and combined acceptance | Existing debug/run backend connected to Workspace panes and source projections; full same-session and restart workflows | Executed-source identity, stop/detach/close/shutdown, accessibility and performance envelopes pass on the integrated build |

Do not wait until Phase 5 to discover that geometry, IME or accessibility needs
private APIs. Performance is measured in Phase 0, rechecked after each affected
phase and accepted again on the final combined workflow.

Existing controls remain the product path until the corresponding replacement
is accepted. Temporary experiments must not become an indefinitely maintained
second production editor. A newly reproduced shared defect follows the
project's exp-first/root-cause rules; an application editor integration defect
is fixed in its actual owner.

## Performance plan

### Workloads and costs

Use deterministic repository-relative fixtures or bounded fixture construction
inside the scenario harness, not a new general-purpose generator. Record byte
count, logical lines, maximum line length and decoration density.

| Partition | Initial workload |
| --- | --- |
| Ordinary ASS | Multilingual dialogue up to 4 KiB, repeated tag/body transitions, escapes, whitespace markers and color spans |
| Dense ASS | 32 KiB single logical line with drawing data, nested tag syntax and many decorations; resize while editing and selecting |
| ASS stress | 256 KiB single logical line; bounded stress classification, not evidence about ordinary dialogue latency |
| Ordinary Lua | 10,000 logical lines, at most 512 KiB, multiline strings/comments, diagnostics and breakpoints |
| Large Lua | 100,000 logical lines, at most 4 MiB, edits near the beginning/middle/end, large selection, scroll and wrap toggle |
| Lua long-line stress | One 256 KiB logical line within an otherwise multiline source |

Keep large local-editor measurement distinct from LuaLS transport limits. Check
the encoded message size against the existing transport limit before a real
server test; reducing the service test scope must not remove the local-editor
stress case or be reported as complete large-file LuaLS coverage.

Measure input dispatch to accepted source, source to its actual rendered state,
and dispatch to that rendered state separately. For non-text actions, measure
dispatch to the corresponding painted presentation generation; an old frame
with the same source revision cannot satisfy the observation. Record p50/p95/p99/max,
UI-thread edit/layout/style durations, realized paragraph count, allocations,
retained caches and memory across a fixed lifecycle sequence. Rendering
instrumentation must identify the source and presentation state in the actual
paint, not merely a scheduled repaint or language-service response. This is not physical scan-out
latency unless separately measured.

Expected optimization boundaries:

- moving a caret should not reparse source or restyle all logical lines;
- editing one Lua line should not rebuild unrelated paragraph layouts;
- lexical invalidation can propagate until multiline state converges, including
  legitimate long propagation after a comment/string delimiter changes;
- width/font changes may require reflow, but not a new source revision or LSP
  text update;
- decorations update only affected spans/visible layouts; do not promise
  paint-only work where the public backend invalidates more;
- cache retention is bounded; evicted layout can be recreated from source;
- full immutable snapshots are produced/shared at explicit boundaries, not
  independently recopied by every consumer on every caret event.

Stock Gac cost observations guide measurement, not a mandate to patch vendor.
If the chosen public presentation path fails, first remove redundant
application work or select the already-scoped public-paragraph path. Do not
hide failures by disabling required highlighting/markers or dropping the
largest previously agreed workload.

### Budget and repetition

Proposed initial budgets on a recorded reference machine are:

| Partition | Dispatch to corresponding rendered state | Responsiveness requirement |
| --- | --- | --- |
| Ordinary ASS/Lua | p95 <= 33 ms, p99 <= 100 ms, max <= 250 ms | Navigation/editing does not wait for background analysis |
| Dense/large/stress | p95 <= 100 ms, p99 <= 250 ms, max <= 1,000 ms | No unbounded UI stall; background work remains cancellable |

These are proposed acceptance budgets, not measured results or promises for
every machine. Phase 0 must freeze the machine/configuration, operations and
final budgets before optimization and acceptance. Any later change is an
explicit contract change retaining the old failures, not a passing rerun.
Open/save/server completion have separate end-to-end deadlines recorded by
their scenarios; they are not measured as individual keystrokes.

Use three fresh processes per workload/configuration, each with a fixed
20-action warm-up reported separately and 200 measured actions. Keep all
samples and failures; do not reset counters after a slow or failed run.
Use a fixed 20-cycle source-switch/open/close sequence for cache/lifetime
observations, with a non-resettable 180-second workload deadline and a
200-second supervisor deadline. Record retained-object evidence where
available; working-set noise alone neither proves nor disproves a leak.

Measure the agreed Windows RelWithDebInfo build first. Preserve existing build
directory configuration and coordinate shared build/native-desktop resources.
Compare the existing Gac body and wx/STC only on equivalent supported
operations, with identical fixtures, fonts, DPI and options. Native composition
does not itself prove better performance, and a baseline lacking the new
feature is not an equivalent cost comparison.

## E2E acceptance plan

The following scenario families are planned, not existing test names or passes.
Prefer AutomationService and basic native-window handling. Inspect the actual
owner, bounds, clipping and native client containment before publishing input
targets. Native IME and accessibility require their real interfaces, not just
injected character events or HTTP state.

| Scenario family | Representative workflow and required oracle |
| --- | --- |
| Input and geometry | CJK, non-BMP, combining/ZWJ and mixed RTL/LTR text; forward/reverse selection across soft wraps; native IME preedit/commit/cancel, focus changes and source rebind. Exact source, valid caret boundaries, candidate placement and visual fragments agree. |
| ASS semantic editing | Existing fold groups and hidden selected rows; smart Home/End, block movement, tag/parameter/repeated double-click, escape selection, pairs, paste/drop newlines, Shift+Enter, drag/capture loss. Assert complete source identities/text/metadata and exact history, not just the active displayed line. |
| ASS presentation and color | Dense tags/drawings, special spaces/control characters, calltip/hover arbitration, swatch opt-in edit/cancel, palette/font change and resize. Saved/copied source remains raw; style-only work does not alter dirty/revision/history; action targets remain tied to the original span. |
| Lua source lifecycle | Two files plus an ASS-backed karaoke source; edit/switch/Undo/Redo, savepoint traversal, reload, external conflict, failed save, cancel-close and apply-back after subtitle replacement. No stale target writes or lost drafts. |
| Language assistance | Delayed/out-of-order responses while typing, moving caret, switching source and closing; completion with multiple edits and one Undo; diagnostics after reconfiguration; server unavailable/exit. Controlled peer proves ordering; a real pinned LuaLS run proves actual integration. |
| Debug source identity | Run/pause/step, edit while paused, switch files, inspect variables and executed source, move breakpoints, stop/detach and close. Invocation/source/revision determine execution location; no arrow on unrelated editable text. |
| Combined same-session workflow | Edit ASS with pending metadata, open Lua Workspace, apply karaoke source, complete/debug, return to the original subtitle, change preferences, save and traverse the saved checkpoint with Undo/Redo. Keep the same profile/window/process; a subsequent explicit reopen advances document generation and starts a new history baseline, then accepts new edits. Old Undo history must not survive replacement accidentally. |
| Restart and shutdown | Process A persists source/profile; process B reopens and edits. Separate from same-session coverage. Close with pending requests/preedit/debug work; verify no late publication or live worker references to destroyed controls. |
| Accessibility and native integration | Read/edit/select through accessible text interfaces, verify focus and gutter/popup behavior, and exercise real clipboard roundtrip. AutomationService success is not screen-reader or cross-application clipboard acceptance. |

Cover 100%, 125%, 150% and 200% scaling for geometry, including repeated resize
and an available mixed-DPI transition. Include narrow/wide views, wrap on/off
for Lua, scrolling, popup clipping and the actual parent-composited video
layout. Initial performance budgets bind the reference configuration; other
configurations retain their measured results and any uncovered partitions.

Before each scenario is implemented, declare its unique steps, finite action
and job waits, process total deadline and supervisor deadline. Background job
waiting must share the scenario's non-resettable total budget, but not reuse a
short UI-response timeout as the job's performance contract. A timeout is a
failure; no automatic retry changes that result.

Store repeatable evidence under
`build-dir/artifacts/shared-editor/<scenario>/<run>/` or an equivalent explicit
build-artifact directory:

- result and supervisor records with complete scenario inventory, attempts,
  failures/skips and timing boundaries;
- source/binary/configuration identity, relevant dirty diff and tool versions;
  fingerprint only the few key binaries/results needed to prevent confusion;
- structured before/after source, selection, history, owner/revision and
  invocation observations, plus serialized files for independent comparison;
- native screenshots and geometry records tied to the actually painted source
  identity/revision and presentation generation;
- performance samples and cache/lifetime summaries, with raw evidence retained.

Fixtures and documentation contain no developer-local absolute paths or real
profiles. Generated manifests should use repository/artifact-relative paths
and logical identifiers. Keep failure artifacts and any evidence needed to
review acceptance; disposable successful artifacts may be removed if the
retained receipt and harness can reproduce them.

Add only necessary unit tests for range/encoding conversion, edit atomicity,
history, semantic helpers and invalidation rules, before the corresponding
implementation. Run directly related tests after C++ changes; shared
infrastructure/runtime-boundary changes also require the full C++ unit suite
under the repository rules. Compilation and old receipts do not substitute
for these native E2E workflows.

## Completion criteria and retained limits

The shared editor is complete only when both consumers use its real editing
and presentation paths, their separate document/history owners remain correct,
and the integrated native workflows meet the frozen performance and lifecycle
contracts without new GacUI source modifications.

Keep ordinary ASS autocomplete as a new capability, not established wx parity.
Do not enable all editor/Lua preferences merely because controls are present.
Do not conflate external DAP availability with a built-in Workspace, or
standalone component passes with combined workflow acceptance.

At every phase report separately: implemented and verified, implemented but
uncovered, not reproduced within the stated bounded run, root cause unknown,
and blocked by a public-API/platform boundary. Geometry, IME and accessible
text remain open until Phase 0 produces their evidence. No unconditional claim
that the full editor is possible through today's public APIs is made here.
