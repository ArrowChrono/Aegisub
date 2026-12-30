# ASS historical evidence

These records describe the cited builds, including failed checks, superseded designs and local artifacts. Use the [verification index](ass-language-acceptance.md) for scope and the [language contract](ass-language.md) for current behavior.

## Second ASS review, 21 December 2026

Windows x64 RelWithDebInfo, baseline `78c3ec8bd8`. Two pairs of processes ran in opposite order on the same host. Each time is the median of seven synchronous calls in milliseconds. Bytes count cumulative calling-thread C++ allocations per call, excluding allocations made outside the instrumented allocator. They do not measure peak memory or visible UI latency.

| Workload | Baseline ms | Revised ms | Baseline bytes | Revised bytes |
| --- | ---: | ---: | ---: | ---: |
| Plan 500 border edits with 100 extra styles | 43.98 / 45.40 | 11.79 / 8.34 | 83,166,408 | 20,887,715 |
| Update 10,000 unchanged rows | 2.64 / 1.71 | 0.63 / 0.56 | 990,403 | 350,403 |
| Preview one shared font over 10,000 plain events | 8.30 / 6.91 | 3.94 / 4.09 | 13,116,555 | 11,116,555 |
| Evaluate 10,000 events for static issues on two targets | 81.96 / 82.35 | 78.11 / 85.92 | 311,502,132 | 108,162,132 |
| Full evaluation of 500 identical font overrides | 0.70 / 0.74 | 0.82 / 0.54 | 3,996,728 | 3,972,776 |

The static probe parsed the first overlapping [fixture](ass-video-actions-verification.md#reproduce-the-desktop-checks) event once per row and counted 40,000 issues across libass and VSFilter. It excluded desktop formatting and list updates. The other three document operations used `abc`, changing the middle byte's border to 4 in the planning probe without publishing. The font probe repeated `{\fnArial}A` and retained history. Static diagnostics and repeated font overrides saved allocations without a consistent timing improvement.

In an offline Windows Sandbox, the quick-fix comparison at 500 ms reported 2,369 changed pixels for each image and identical BGR output. Maximizing the main window timed out waiting for invalidation. The video canvas still measured 512 × 288, so this did not establish a viewport change. Zooming to 200% resized the canvas to 1024 × 576, invalidated the source results, cleared the list and disabled navigation. In a separate 10,000-row run the initial frame was unavailable. After a new presentation, closing during scanning and reopening produced 20,000 candidates. Both source checks exited cleanly. These checks did not cover multiple DPI settings, exact jump selection or the full keyboard workflow.

## ASS review measurements, 21 December 2026

Local Windows x64 RelWithDebInfo probes compared the core at `0f60b88a45` with the review changes. The baseline library came from `8787f89e5`, which differs only in documentation. Each cell lists two process medians in milliseconds, with the execution order reversed in the second round. Static analysis overlapped some runs. Treat timings as indicative, especially for Lua. Scans measure synchronous work, excluding window updates.

| Workload | Baseline | Review |
| --- | ---: | ---: |
| 10,000 events, 640 × 360 libass original and candidate, 9 samples per process | 101.84 / 67.74 | 14.59 / 8.25 |
| 10,000 events, two targets, picture ranking with full history, 7 samples | 408.09 / 336.23 | 114.67 / 109.50 |
| Same events and targets, static issue collection, 7 samples | 282.25 / 291.73 | 80.57 / 84.29 |
| 10,000 Lua queries including source inputs, 9 samples | 114.79 / 111.58 | 106.93 / 78.75 |
| Shared font preview for 10,000 rows, 7 samples | 52.79 / 60.07 | 4.90 / 7.29 |
| Publish 500 prepared border edits, verify and restore text, 7 samples | 6.60 / 5.02 | 0.34 / 0.66 |
| Long font name, 512 / 1,024 / 2,048 runs, 7 samples per size in the second probe series | 1.41 / 1.42, 2.21 / 2.52, 5.18 / 5.08 | 0.69 / 0.48, 0.72 / 0.85, 1.88 / 1.77 |

The render timer excluded the document copy. Moving the single active glyph from x = 240 to x = 400 at 500 ms produced 770 changed pixels per image and left edges 223 and 383 in all 36 samples. The two-target scan used the first overlapping position event in the [desktop fixture](ass-video-actions-verification.md#reproduce-the-desktop-checks) repeated 10,000 times. Unchanged workspace updates allocated 14,934,350 then 990,403 cumulative bytes per update. Property and Run sizes changed from 80 and 2,696 bytes to 48 and 1,688. At 2,048 runs cumulative allocation fell from 19,421,380 to 12,163,661 bytes. These counters do not measure peak memory.

In an offline Windows Sandbox, closing Problems left Find subtitle sources usable. The fixture returned six candidates at (80, 80). On the repeated event, cancelling a partially populated scan, reopening and scanning again yielded 20,000 candidates. Both runs exited cleanly. Before the review fix, WM_CLOSE returned focus to the main frame. After the fix, WM_CLOSE, Alt+F4 and Cancel each returned focus to the original Problems button. A search issued before a verified frame was available reported that condition. Once ready, the same window returned 20,000 candidates, allowed cancellation during a new scan and returned 20,000 again after reopening. Go to source closed the window and moved focus to a main-window control, but the external probe could not verify the exact selection in wxSTC. This check did not exercise keyboard-only confirmation or multiple display scales.

## Consumer migration baseline

The table groups production entry points by observable behavior at `f56fa7944`. Paths start in `src/` unless qualified. R reads ASS, W emits ASS and RW does both. Core paths are independent of wx. Desktop adapters require the application, STC requires WITH_WXSTC, and CSRI comparisons require WITH_CSRI. Each row stays open until the named observation survives migration and no consumer in that group retains an independent rule. A compatibility adapter may project the result into its old data shape.

| Entry points | Input and current behavior | Owner after migration and differential check |
| --- | --- | --- |
| RW ass_parser, ass_file, ass_style, ass_dialogue, ass_override | File sections, style names, block indices and event times | Retain file I/O. Share syntax_tree spans and the writer's serialized style and time view. Compare duplicate styles, raw blanks, escaped braces and short intervals after reload. |
| R libaegisub/common/parser and character_count | TokenizeDialogueBody drives counting and drawing exclusion | Project shared lexical spans without a reverse dependency on the application. Check Unicode, drawing switches and unfinished overrides. |
| RW subtitle_edit_ops, subs_edit_ctrl_stc, command/edit, dialog_translation | Template mode, caret, token selection and block replacements | Workspace overlays and structured edits. Compare template delimiters, escaped braces, selection restoration and undo with and without STC. |
| R ass_file sorting, subtitle_matcher and subtitle_format stripping | Visible text and tags excluded from text operations | Shared visible-text mapping. Check sort order, searches across blocks and hard spaces. |
| RW ass_karaoke, audio_karaoke, dialog_kara_timing_copy | Syllable boundaries and timing writes | Shared time model. Compare empty syllables, absolute starts and untouched neighboring text. |
| RW ass_style_resolution, ass_fixstyle_core, ass_font_state, font_face_selection, font_file_lister, font_variant_audit and font_name_normalization | Named resets, font usage, block-index repairs and missing styles | Shared style binding and edit grants. Compare trailing spaces, numeric aliases, reset references and unselected rows. |
| RW resolution_resampler, export_framerate_file, align_video_fade | Scale coordinates and retime tag arguments | Read typed parameters and validate patches in core. Preserve resampling policy. Compare nested clips and timed moves on VFR. |
| RW subtitle_format_srt, subtitle_format_ebu3264, subtitle_format_transtation | Convert emphasis, line breaks and visible text | Keep target writers. Check reset, italics and drawing removal against projected runs. |
| RW visual_ass_edit, visual_tool and drag, clip, vector clip, scale, rotate, shear and measure tools | Handled coordinates, override insertion and drag commits | Use geometry queries and edit plans. Check duplicate placement, origin and inverse clips after undo. |
| RW visual_geometry_link, perspective_ass_state, perspective_ass_bounds, motion_track/{geometry_tags,geometry_apply,apply_plan} | Shared scanner plus legacy blocks, projected corners and generated trajectories | Keep solvers. Compare Exact and Compact from the same original through save, reload and actual frames. |
| RW auto4_lua_assfile, automation/lua_ass, automation/autoload, automation/builtin and automation/include in the repository | Staged rows, karaoke templates, strip-tags, edge blur, lead-in and cleantags manipulate text | Project the shared snapshot into the existing Lua API. Replay ass-cycles.lua, template escapes and cancellation. Preserve third-party script contracts. |
| R core_c_api, core_api_facade and fontcollector_subcommand | C and CLI adapters enter core services | Keep ABI and output schemas. Compare reported font usage with the desktop on identical inputs. |
| RW ass/{binder,semantics,structured_edit,document_edit,output_optimization,output_export} | Shared scanner, model queries, edits and copy publication | Keep a single rule for each form. Cross-check candidate bytes, style identity and rejected stale edits. Actual playback providers retain their own interpretation. |

The [restore fixture](../tests/fixtures/ass-language/restore.ass) separates three one-second windows. R02 restores outline 5 on libass and 2 on pinterf. Only B in the second event may change. The third event probes an unallocated Alt2 alias after two identical Alt definitions. Check the saved file as well as the in-memory input. The negative controls must change visible pixels.

On Windows x64 RelWithDebInfo, median times over five trials for 10,000 alternating plain and named-reset events were 21.45 ms cold, 12.17 ms warm and 11.33 ms with one changed row. Warm and changed trials averaged three updates each. With a pre-parsed font name of four bytes per run followed by repeated `A{}`, libass model evaluation took 1.49, 2.29 and 5.10 ms for 512, 1024 and 2048 runs respectively (ten evaluations per trial). The calling thread requested 5.71, 8.56 and 19.25 MB per evaluation through scalar operator new. These are cumulative allocations, not peak memory. Compare on the same machine and configuration.

## ASS language core ownership audit

Clean baseline `d8e7ff317` on `alta/lush-stork-53sw` on Windows x64 RelWithDebInfo. The [6A inventory](#consumer-migration-baseline) describes the starting point at `f56fa7944`. The numbers below follow its original row order. A migrated row means that the shared rule has an owner and the remaining local work has a distinct contract. It does not certify every platform or every input.

**At the audit baseline, 6E remained open.** Eight groups have no identified independent rule, two consume the outstanding standard traversal, and three retain duplicated decisions. The safety fixes passed before this audit. No new contract failure was reproduced during the ownership pass.

The [exit record](#exit-record) accounts for the five groups affected by A1–A3 and distinguishes document, macro and file evidence.

### Compile dependencies

Arrows point to dependencies. Most boxes inside Core are source boundaries within the same target. CMakeLists.txt lists perspective, motion and language sources together around lines 809–843. The scene smoke target also compiles the scanner separately (CMakeLists.smoke.txt). The header closure checks in `tests/tests/host_boundary_policy.cpp` cover reader-to-edit edges and old scanner calls. They cannot detect two independent implementations of a rule.

```mermaid
flowchart TD
  Desktop[GUI and STC] --> Tools
  Desktop --> Document
  Desktop --> Workspace
  Lua[Auto4 staging] --> Workspace
  CLI[CLI and SDK] --> Facade[C ABI and service adapters]
  Facade --> Document
  subgraph Core[aegisub_core]
    Tools[Visual, perspective and motion] --> Source[GeometrySource and placement]
    Tools --> Mutable[Mutable overrides and font state]
    Tools --> Workspace
    Document[Document edits and file services] --> Structured[Structured edits]
    Document --> Workspace
    Structured --> Policy[Rewrite policy]
    Copy[Output export and optimization] --> Policy
    Copy --> Workspace
    Policy --> Semantics
    Workspace --> Semantics[Target evaluation and provenance]
    Semantics --> Binder[Binder and target view]
    Binder --> FontRules[Font scalar rules]
    Semantics --> FontRules
    FontCaret[Font geometry at caret] --> Binder
    Mutable --> FontRules
    Source --> Semantics
    Mutable --> Scanner[Source blocks, command scan and definitions]
    Binder --> Scanner
  end
  Scanner --> Foundation[libaegisub lexical primitives]
  Desktop --> Foundation
```

`Workspace` also reads the document, style resolution graph and host-supplied frame views. `ObserveFrame` records an observation for a particular frame. Querying a line does not select a playback provider, open resources or execute script code. `LanguageTargets` is independent of installed DLLs. The default pair is libass and VSFilter. Mod requires explicit selection.

### Runtime flow

```mermaid
flowchart LR
  File[ASS I/O] --> Active[AssFile and history]
  Active --> Snapshot[Workspace or staged snapshot]
  Snapshot --> Tree[Lossless source tree]
  Tree --> View[Target view and Bind]
  View --> Eval[EvaluateRuns, sample and explain]
  Eval --> Query[STC and Lua queries]
  Eval --> Candidate[Authorized edit candidate]
  Candidate --> Check[Recheck identity, targets, selection and context]
  Check --> Active
  Tree --> Output[RewriteCopy and verify per target]
  Output --> Disk[Temporary file, reload, verify and publish copy]
  Active --> Blocks[Source and mutable blocks]
  Blocks --> Preview[Tool capture and layout estimates]
  Preview --> Solver[Solver, staging and readback]
  Solver --> Active
  Lua[Lua pending rows] --> Snapshot
  Lua --> Commit[ProcessingComplete] --> Active
```

`EditBatch::Publish` and `FontEdit::Publish` own versioned publication for their operations. They do not intercept all GUI edits. Translation, mutable parameter rewrites, geometry tools and Lua keep their existing commit owners. Publication notifications drive subsequent refreshes. A successful read, a recovered preview and an authorized write have different contracts. For [target-checked rewrites](ass-language.md#edit-permissions-and-evidence), compare each selected model with its own original. Source edits return text without publication rights. Exact retains its 0.05 px limit. Compact must meet its requested budget and retain Exact or the original on failure. A disk error must propagate.

### Consumer ledger

The Open labels below refer to the audit baseline. See the [exit record](#exit-record) for the disposition of A1–A3 and the [remaining consumers](#remaining-consumers) for their current responsibilities. Paths are under `src` unless otherwise specified. Each row gives the production call path, remaining local authority and the observable check. Evidence is scoped to the named artifacts or tests.

| 6A | Status and path | Retained boundary and check |
| --- | --- | --- |
| 1. File and mutable objects | Migrated for dialogue interpretation. `ass_io_core` → `AssParser` → `AssDialogue::ParseTags` → `TakeSourceBlock` → `AssDialogueBlockOverride::ParseTags` → `TakeSourceTag` and `EditorArguments`. Output uses `SerializeAssDialogueForOutput`. | Sections, commas, style serialization, raw suffixes and block indices belong to I/O and editing. A mutable object cannot replace a target view. Check the 32,768 block pairs, duplicate style identities and time projection after reload. |
| 2. Tokenization and counts | Migrated. `character_count` uses `ProjectDialogue(Display)` → `MarkDrawings`. `TokenizeDialogueBody` wraps Raw for compatibility. No production call in `src`. | Display decorates tokens including vector clips. Source keeps block boundaries. Both use `DrawingLevel`. Raw character counting has no rendering context. Check 131,072 Raw and 136,192 Display projections, UTF-8 and unfinished input. |
| 3. Editing and translation | Migrated by operation. `subtitle_edit_ops` uses Display, Raw, `ParsedLine::find_tag_with_reset` and `ReadEmphasisSwitch`. STC queries `Evaluate` and publishes supported edits through `EditBatch`. Translation replaces mutable blocks. | Caret restoration, template delimiters, last writable parameter and undo remain editor responsibilities. Check `subtitle_edit_ops`, STC smoke and unchanged neighboring bytes. No general conversion of existing gestures to new transactions. |
| 4. Search, sort and stripping | Migrated. `ass_file` calls stripped text or rendered counts. `subtitle_matcher` → `tagless_find_helper` uses `NextBraceBlock(Raw)`. `GetStrippedText` uses source blocks. | Search retains drawing bytes and maps normalized matches to input offsets. Display counting excludes drawings. A single stripped string would change search semantics. Check cross-block matches, hard spaces and sort keys. |
| 5. Karaoke | Migrated. `AssKaraoke` → mutable tags → `AdvanceKaraoke` and `IsKaraokeSweep`. Audio editing, timing copy and Lua consume syllables. | Editing preserves empty syllables and raw spelling. Target fractional conversion precedes the common clock. Check absolute starts, adjacent untouched text and Lua index zero. |
| 6. Styles and fonts | Open A2. `ass_style_resolution` owns lookups. `font_face_selection` uses `FontGeometryOverrides`. `font_file_lister` uses `TextControls` and `AssFontStateEvaluator`. Normalization and variant audit use `VisitOverrideLeaves`. | Matching, physical fonts, report ordinals and insertion locations remain local. Recheck affected baselines and rows before publishing. `font8escRed` exposed a skipped guard for escaped blocks. Require an unchanged document after rejection as well as a negative recommendation. |
| 7. Scaling, retiming and fades | Migrated. Resampler and frame-rate export → `RewriteOverrideParameters` over mutable tags. `HasLayoutResSensitiveTags` checks raw brace blocks for sensitive command prefixes before showing the resampling warning. It includes escaped or unfinished blocks conservatively and excludes ordinary text. `align_video_fade` uses source tree spans and claim checks. | Conversion ratio, VFR mapping, implicit zero, rounding to 1 ms and overflow rollback belong to the operation. Check `retime-vfr1`, nested clips, move and transform time slots. |
| 8. Format writers | Migrated with A1 shared dependency. SRT and TranStation use `VisitStyledText`. EBU uses `TextEmphasis`, `LinePlacement` and top-level `TextControls`. | Empty emphasis switches use the event baseline. STL deliberately excludes nested changes. Encoders own line merging, overlap and output syntax. Check `cues3`, styled runs, resets and format round trips. |
| 9. Visual gestures | Migrated with A1 shared dependency. `visual_ass_edit::ReadLine` → `LinePlacement` and optional `ReadGeometryBlock`. Shear reads `ShearSource`. | `GeometrySource` records repeated, malformed and animated source facts even when a renderer ignores them. Link policy owns translation exceptions, error order and selection. Check `reviewplace8a` link differential and the two-provider gesture matrix. |
| 10. Linked geometry, perspective and motion | Open A3. `ResolveSimilarityBase` checks both target evaluations per run. `EvaluateEffectiveAssState` still advances a compatibility state for perspective capture, staged readback, motion source, written frames and Compact candidates. `ScanAttachments` supplies clip and origin facts. | `ReadLanguageTransform` requires an exact, single-run, diagnostic-free view. It cannot replace fallback capture or authorize a write. Preserve named-reset protection, recovered layout flags, ignored authored moves and solver tolerances. Check pose and write differentials plus Analyze, Apply, save, reopen and undo. |
| 11. Auto4 and shipped scripts | Migrated for existing operations. `LuaAssFile` exposes staged query and batch reads. `LuaParseKaraokeData` and `ass.parse` feed `karaskel-auto4.lua`. `ProcessingComplete` owns commit. | Keep `margin_b`, `relative_to`, empty syllables, style fallback, template DSL, furigana and macro-specific insertions. Check `ass-cycles.lua` including shared and separate transforms, cancellation and returned value lifetime. New API coverage belongs to 6F. |
| 12. CLI and C | Migrated. `core_c_api` delegates to core services. `fontcollector_subcommand` uses session and normalization APIs. | ABI handles, error translation and output schemas remain adapters. Check CLI, static and shared fontcollector smoke tests. The adapters do not implement another override parser. |
| 13. Language and writes | Open A1/A2. `EventSnapshot::At` → target view → `Bind` → `EvaluateRuns`. `structured_edit` validates candidates. `document_edit` checks live context. `output_optimization` and `output_export` verify copies. | Keep independent publication and copy lifetimes. `ass_tag_scanner` was removed. `HasVerticalText` shares run traversal. Check stale edits, protected rows, five presets, file readback and the include closure. |

### Decisions and exit tests

| Class | Decision at the audit baseline | Evidence needed for exit |
| --- | --- | --- |
| Architecture A1 | The standard lightweight readers in `binder.cpp` independently recurse into transforms. Both must track the same body, boundary and depth, while only placement records rejected moves. `CursorTag` also repeats the wrap range used by `ResolveWrapMode`. | Share the effective standard traversal and wrap validity. Keep static balanced export separate, preserve missing context, and keep raw geometry protection over ignored commands. Compare rejected lists, nested clips, placement and visibility. |
| Architecture A2 | `Evaluator` and `AssFontStateEvaluator` each classify binary switches and numeric weights. The 100 threshold and valid 0/1 forms have two owners. | Share classification. Keep the query's unsupported weight ceiling, negative charset uncertainty and provenance, the collector's physical weight mapping and event fallback, and the static writer's nonzero contract. Compare font request and semantic matrices. |
| Architecture A3 | `ResetToStyle` reads a style snapshot then independently maps style fields into the pose. `ApplyGeometryChannels` has a second axis list. Drawing mode is stored alongside drawing scale in the same working state. These rules feed both capture and verification. | Use the same channel mapping for initialization, reset and application. Derive drawing mode. Keep line-wide slots across resets, preserve the preview's signed axis and clamped combined shadows, zero-power behavior, blockers and error order. Compare pose, write, link and motion outputs. |
| Safety | Escaped font blocks could bypass publication checks. The red case changed the style. The four placement findings affected collection, nested ownership, origin access and timing. | Require atomic rejection, safe controls and readback on the actual fix. Preserve refusal on uncertain writes. No new permission follows from a recovered preview. |
| Established functionality | No additional missing 6E operation was demonstrated by the inventory. At this baseline, 6F requests and the final 6G workflow were still open. See the subsequent [candidate acceptance](#ass-language-core-6g-candidate-acceptance). | Recheck the named-reset B-only edit, unchanged C and unselected rows, one undo and reload in the existing host paths. Route API gaps to 6F. |
| Compatibility tail | Mod XYZ and external script-header dispatch remain unknown. | Keep explicit unknowns, source spelling and write protection. Do not infer stable behavior from one frame. |
| Performance | Rebinding, event scans, duplicate attachment inspection, long path allocations and live commits remain measurable costs. | Revisit after functional acceptance. Reject new unconditional full evaluations per gesture or per ordinary run. |
| Future renderer | Exact fallback, shaping, automatic wrapping, collision and raster prediction are outside these tools. | Preserve the distinction between measured extents, estimates and observed frames. No new layout engine is required. |

#### Evidence at the baseline

* A1 spans [text controls and placement](../src/ass/binder.cpp#L130), [cursor writes](../src/ass/semantics.cpp#L625) and [preview wrap defaults](../src/perspective_ass_state.cpp#L1071). The rejected-list regression in `\p0` showed that these traversals can drift.
* A2 spans [request normalization](../src/ass_font_state.cpp#L71) and [target fallback](../src/ass/semantics.cpp#L958). Both consume integers. Only the target view rejects weights above 900 as unsupported.
* A3 spans [style reset](../src/perspective_ass_state.cpp#L170) and [sampling](../src/perspective_ass_state.cpp#L534). [Perspective capture](../src/perspective_apply_plan.cpp#L408) and [motion verification](../src/motion_track/geometry_apply.cpp#L263) both rely on this projection. Initial style scales retain their signed values. Explicit scale writes use the sampled channel clamp.
* Safety fixes `40ed516bb` and `d8e7ff317` passed the Windows `reviewplace8a` and `font8escA` runs. Each ran 3,812 tests with 17 skips in optional backend, platform and media cases. The collector, scene, Auto4, STC and CLI/static/shared font checks passed. The escaped block regression uses a synthetic font catalog. These tests do not establish a renderer-wide equivalence claim.

#### Implementation after the audit

* A1 now has one standard traversal in `ScanStandardTags`. The caller can observe rejected bodies without evaluating their children. `LinePlacement` uses this to protect authored moves. `TextControls` ignores rejected bodies, with a separate balanced scan for static export. The target evaluator consumes bound operations and retains diagnostic sources. The handle reader skips coordinate decoding for occupied slots while still recording authored moves. The evaluator must still diagnose later invalid arguments and defer unresolved origins until line finalization. `IsWrapMode` owns the valid range. Direct evaluation can report `missing_wrap` when `Context::wrap` is unset. For a file without a `WrapStyle` header, `AssFile::GetScriptInfoAsInt` converts the empty string to zero before Workspace or the perspective preview reads it. Those paths cannot distinguish the absent header from an explicit zero.
* A2 uses `IsSwitchValue` for parsed switches and numeric weights. The font geometry header exposes the scalar rules without depending on the binder. The caret projection implementation calls the binder to resolve reset names. The collector still maps 0 and 1 to physical weights. Negative encoding behavior and the semantic upper limit remain target-specific.
* A3 uses `VisitGeometryChannels` for pose initialization, style reset and sampled overrides. `StyleValues::Number` supplies the same default channels as the target evaluator. The working state only stores drawing scale. The public result still includes drawing mode. `EvaluateAssBaseBounds` compares source blocks, run count and scale with this result before measuring. This check catches disagreement between recoverable input and writable geometry.
* The local include closure of evaluation, binding, command scanning, source geometry, font geometry and workspace excludes rewrite and publication headers. Copy export reaches workspace and rewrite policy without reaching document edits. The document path reaches both workspace and structured edits. These are source dependencies, not a claim about all optional builds.

The Windows `ownership9a` run compared 288 link decisions, 13,608 target evaluations, 1,024 font cases, 16,848 pose reads, 16,848 rewrites and 800 motion plans against frozen outputs. All matched. The 10 ROI cases passed. Analyze and Apply, save, undo, redo, duplicate and reopen were exercised. On the reopened file, libass, pinterf and Mod matched the 24-frame translation and the 990 ms tail. Each distinguished all 25 wrong-position controls. This covers the recorded trajectory only.

#### Remaining consumers

The exit decision covers the named rules. A consumer may still maintain working state. Check whether two paths independently decide the same fact for the same input, target and operation before merging them.

| Decision | Shared rule | Retained responsibility and limit |
| --- | --- | --- |
| Event scrolling | `BindEffect` interprets the field against the current text and input path. | Hover and impact use the effective result. Geometry linking protects recognized spellings even if suppressed or malformed. `CheckTargets` protects any nonempty Effect, including metadata, for the operations it covers. Shared font changes use `InspectStyleReferences` and publication checks independently. |
| Perspective and motion | `ReadResetName`, `CombinedScaleReset`, `ReadStyleValues` and `SampleNumericChannel` supply standard names, scale resets, defaults and numeric sampling. The first two currently agree across the standard pair. | `EvaluateEffectiveAssState` still advances compatibility state for capture, staged readback, written frames and Compact verification. It keeps line slots, clamps combined shadows, and blocks named resets for Apply. Its mutable style lookup cannot prove target alias resolution. Use `ReadLanguageTransform` for exact single-run target reads. Keep recovery and solver tolerances local. |
| Font requests | `AssFontStateEvaluator` consumes shared font arguments and classifications. `FontGeometryOverrides` uses the standard reset and immediate-scale rules for caret geometry. | `FontSpanScanner` needs mutable block ordinals and physical font requests. It rejects incomplete comparisons and guards VSFilter markup when text or baselines change. This check is scoped to its catalog and staged edits. It cannot authorize general target rewrites or substitute for per-target style lookup. |
| Geometry dependencies | `VisitGeometryResets` visits bound names on both targets before checking additional source spellings. | Motion capture also records names exposed by mutable recovery so those changes invalidate a plan. This superset must never feed definition navigation or grant editing rights. |

If a standard rule diverges, update the binding or evaluation owner and test both consumers with a distinguishing input. Keep the compatibility read and its refusal cases until a replacement passes the pose, font, link and motion comparisons.

#### Change impact and invalidation

* A new spelling or channel belongs to `tag_definition`. Source splitting and argument boundaries belong to `command_scan`. Target binding owns effective operations and reset references. A strict writer can still inspect ignored bytes. `ScanGeometry` deliberately descends into authored lists that effective readers reject. Removing that distinction would weaken refusal checks.
* `semantics.cpp` concentrates value calculation, inline markup, provenance and time coverage. `EvaluateRuns` is the shared traversal for retained runs and vertical text. One evaluation mutates operation state. Never share those operations across samples. Keep UI policy, authorization and resources out of this module. The binder already includes lightweight projections. Adding solver or document state would couple otherwise independent consumers.
* `Workspace::Update` reuses a tree by document, row identity and equal bytes. It still visits events and rebuilds reverse references. Style definitions, referenced resets, script headers and target affect event equality. Cancellation precedes snapshot replacement. Time, event bounds and target affect samples. Font environment, canvas and media affect measurement, layout and frames respectively. Candidates depend on version, selection, intent and protected scope.
* `NeedsGeometryApply` and `BuildGeometryApplyPlan` can both call `InspectGeometryTags` on one source. Both reach `ScanAttachments`. This duplicates work only. `CollectSourceTimeTags` uses `ResolveFade` and `TransformArguments`. Its color-only whitelist, karaoke rejection and retiming are operation limits. `ReplaceTagsDropping` uses `ResetArgument` for replay.
* Historical Windows measurements from the migration plan include a 10.38 ms median for a warm 10,000-row update (process peak 78,909,440 B), 47.68 ms for a 4,113-byte hint input and about 15 ms for 10,000 grouped Lua queries (6,439,267 cumulative allocation bytes). These are different workloads. In a 128-move desktop trace there were 128 commits and one undo. Render throttling did not remove commits. Keep this behavior during rule migration.

Close 6E only when A1–A3 have no remaining duplicate decisions, the safety controls pass, the affected differentials have an explanation for every change, and the existing host checks cover STC, macros, fonts, formats and the motion workflow.

#### Exit record

The 13 groups above describe the audit baseline. After A1–A3, groups 8 and 9 share the standard traversal, group 6 shares switch classification, group 10 shares the pose mapping, and group 13 uses both the traversal and scalar rules. The other eight retain the boundaries listed above. No independent implementation of these decisions remains in the reviewed paths.

The three B-only checks use event border 2 and reset style border 5. The [document test](../tests/tests/ass_file_app.cpp#L353) changes B to 8, checks both axes, leaves the unselected event unchanged and undoes once. The [Auto4 macro](../tests/gui-automation/automation-neutral-runtime/fixtures/ass-cycles.lua) checks the staged restoration of C to 5 on libass and 2 on VSFilter, then restores its staged line. The separate [file check](../tests/smoke/core_smoke.cpp#L1581) writes and reloads the alias fixture and compares rendered frames against hand-authored controls. These checks do not establish that the macro saved the B edit.

The [Mod script check](../tests/tests/ass_tag_definition.cpp#L331) covers explicit calls and header interception with and without a timestamp. All 64 affected fields preserve the unsupported reason and unresolved coverage. The dependency also survives a missing image context and an overflowing syllable followed by a relative step. A confirmed texture load restores static image coverage. Relative karaoke inherits the unknown clock. A subsequent absolute start can restore the clock when the renderer has no script header. The Windows `opaqueReview1` comparison against the pre-fix forms changed only the Mod script ranges. Frame reports matched on all three tested builds. The external script behavior and XYZ projection remain unknown.

The evidence covers Windows x64 with STC enabled. The other platforms and the build without STC remain untested here. The historical ROI timeout remains unexplained. Performance work, exact rendering and the remaining API checks have separate scopes. Starting 7A requires an explicit user request. The 6G candidate counts, workflow evidence, unresolved compatibility tail and verdict are recorded in [the 6G candidate record](#ass-language-core-6g-candidate-acceptance).

## ASS language core 6G candidate acceptance

This is the tracked acceptance record for phase 6G. Logs, generated ASS files, frame tables and temporary frame binaries stay in the ignored `build-dir` directory; this file records the candidate, counts, failed runs and scope limits.

### Verdict

**Pass for the 6G backend acceptance scope on Windows x64 RelWithDebInfo with STC enabled.** All mandatory checks in the five tables have fresh passing evidence on one candidate. The candidate may be used as the backend basis for 7A after the user explicitly requests 7A; this acceptance does not merge, push or start frontend work.

The verdict has three explicit limits:

* **Compatibility tail is not passed.** Two of 110 VSFilterMod controls remain unknown: arbitrary `lua/*` script results and the `pos/3` projection (`mod_position_projection`). The 2026-12-18 master-table scope excludes the compatibility tail, performance and complete layout prediction from this phase's gate. The 6C.4 investigation closed on 29 December 2026 with both forms still read-only. The [VSFilterMod manual](ass-format/04-mod.md) records the clock and position controls for future investigation.
* **Platform coverage is Windows x64 only.** Linux, macOS and the build without STC were not run. Core rules and provider-independent checks have Windows evidence only; non-Windows adapters and the no-STC host remain unverified.
* **Unrun checks are not counted as passes.** `lua-workspace-language-e2e.exe` (external LuaLS workspace E2E) and GUI UIA scenarios outside the Motion Apply suite were not run, and no table relies on them. The eight-case Motion Apply GUI suite ran and passed in the native, STC-disabled editor path.

### Candidate and environment

* Worktree: `F:/GitHub/Aegisub_wangqr/.alta/worktrees/lush-stork-53sw`, branch `alta/lush-stork-53sw`.
* Production candidate: `2460f2e437a8dbde39cb74b451bd900bd8b386fb` (`ass: Classify positioning from consumed VSFilter modifiers`). It includes the seven post-6F commits through Effect binding, scalar grants, unresolved resets and VSFilter positioning classification.
* Test-only fix: `b1648a16e` preloads an `aegisub.ass` stub in the Lua source classifier harness. Production code is unchanged.
* Build: Windows 11 Pro 10.0.26300 x64, Visual Studio 18 2026 generator, MSVC 14.52 toolset (`cl` 19.52.37032), CMake 4.3.1-msvc1, `x64-windows-release`, `RelWithDebInfo`, `WITH_WXSTC=ON`, wxWidgets 3.3.1, GTest 1.17.0.
* Renderers: libass 0.17.5 (generated header and runtime contract), pinterf 3.2.0.810 (`build-dir/RelWithDebInfo/csri/VSFilter.dll`, file version 3.2.0.810) and VSFilterMod 2.5.2.7 (`build-dir/6b-mod/csri/VSFilterMod.dll`, file version 2.5.2.7, with `build-dir/6b-mod/runtimes/ass.dll`). pinterf is the current VSFilter target; the Cyberbeing build is not part of this candidate.
* Fonts: fixtures request Arial and Times New Roman (Windows `arial.ttf` and `times.ttf`). Actual selected faces and fallback were not traced; the frames below compare only the requested fixture output.

### Fresh verification ledger

| Check | Result | Evidence |
| --- | --- | --- |
| Full C++ build and tests | `test-aegisub` built; `gtest-run` executed 3842 tests in 318 suites: 3825 passed, 17 skipped, 0 failed (52.03 s). All 17 skips match `6e-exit1-full.log` (12 compressed-audio Lsmas environment cases, Skia backend unavailable, FFmpeg audio-alone, native library Unix names, placebo runtime, Lsmas shifted timeline); no language-related skip. | `build-dir/6g-build.log` |
| CTest smoke/ABI/CLI/E2E set | 13/13 CTest entries passed: `subs_edit_stc_smoke`, `automation_neutral_runtime`, `font_collector_state`, `lua_workspace_source_roundtrip`, `lua_workspace_virtual_sources`, `aegisub_core_smoke`, `core_api_facade_smoke`, `core_c_api_smoke`, `core_c_api_shared_smoke`, `fontcollector_api_smoke`, `fontcollector_api_shared_smoke`, `fontcollector_cli_smoke`, `aegisub_cli_help_smoke`. | `build-dir/6g-smoke-ctest2.log` |
| Scalar link audit | `aegisub_core_link_audit` exited 0. | `build-dir/6g-link-audit.log` |
| Core smoke, normal path | Passed on the pinterf build and on the Mod build. | `build-dir/6g-core-pf.log`, `build-dir/6g-core-mod.log` |
| Scene cache smoke | 6/6 checks passed. | run in this acceptance; `scene-cache-subtitle-commit-smoke.exe` |
| Real macro E2E | 35 cases, 245 checks passed; `language_reset_edit` reports `reset_macro_completed`, `reset_saved_and_reopened` and `reset_one_undo` all true. | `build-dir/artifacts/6g-macro1/result.json`, `build-dir/6g-macro1.log` |
| Documented restore/frame runs | 8 `--check-restore` processes (4 rounds on each of two builds); every process produced libass and CSRI roots. | `build-dir/6g-restore-RelWithDebInfo-{1..4}`, `build-dir/6g-restore-6b-mod-{1..4}` |
| Independent evidence verifier | Rechecked 16 roots, each with 110 forms, 314 frame rows and 48 saved documents. Seven artifact mutations, a wrong macro path and a changed macro dialogue failed their respective checks. | [Tracked verifier](../tests/smoke/verify_ass_evidence.py) and [replay notes](#evidence-replay) |
| Public matrix check | 44 rows, 86 unique names, 51 parenthesized forms, 27 function names, 59 scalar names; both difference sets empty. | `build-dir/6g-matrix-check.log` |
| Motion Apply GUI automation | 8/8 cases passed, exit 0 | `motion-apply-early`, `motion-apply-selection`, their `-karaoke` and `-grid` variants, `motion-apply-file-rebind` and `motion-apply-style-rebind` all report `passed`, `unchanged`, `textDelivered`, `rebound`, `committed`, `clean` and process exit 0. The suite runs the STC-enabled binary with the native text editor (STC disabled), applies a real Exact/Compact plan, checks publication and a second-file load, sends native edit input and undoes back to the clean fixture. Evidence: `build-dir/artifacts/6g-motion-gui/results.json`, `build-dir/6g-motion-gui.log`. |
| Same-machine performance | Completed on this candidate; see “Performance observation” below. | `build-dir/6e-gacceptbench.log`, `build-dir/6f-gacceptlua-*.log` |

The fresh run kept three historical failures: two CTest entries were Not Run before their targets were built (`6g-smoke-ctest.log`), `lua_workspace_source_roundtrip` failed before the stub fix with `module 'aegisub.ass' not found` (`6g-lua-ctest.log`), and the first extra build used wrong target names (`6g-extra-build.log`). The first two were resolved and the 13-entry set was rerun to 13/13; the wrong-name build produced no binary and is retained as history.

### Evidence replay

The [7C Windows verification](#independent-replay) records a later replay with a rebuilt smoke executable and distinguishes it from live document sampling.

Run `python tests/smoke/verify_ass_evidence.py` from the repository root with Python 3.10+ and assertions enabled. This checks existing artifacts. It does not launch the renderers. Keep the two sets of four restore directories, the macro result and saved file listed above, and `build-dir/6g-frames.cpp` together. To reconstruct the frame harness, copy [core_smoke.cpp](../tests/smoke/core_smoke.cpp#L1608) there, adjust the relative support include and change only the reset reload input to `build-dir/artifacts/6g-macro1/reset.ass`. Build that variant with the core smoke settings and run [the restore check](../tests/README.md#perspective-renderers) four times for each provider configuration. The source path check verifies the harness configuration. Runtime evidence comes from the recorded processes and frame comparisons.

The original `6g_verify.log` overstates the macro self-test. The original verifier rejected both a pristine copy and a modified copy at its harness path assertion. The corrected replay accepts the pristine copy, rejects the copy path as a renderer input, then changes only B from `\bord8` to `\bord9` in the copy and requires the dialogue assertion to fail. It also checks the specific failures for S03 placement, form binding, a frame window, a saved reset row and three preset values. The preset controls extend `1` to `10`, `8` to `80` and `3` to `30` to catch prefix matches. The subsequent closeout checks also replace `2c` with `2c/fake` and move both backgrounds from 999 to 998 ms. These preserve the counts while violating the expected form set or sample grid. An unrelated assertion fails the self-test.

### Table 1 — Consumers

| Item | Count | Evidence and result |
| --- | --- | --- |
| Consumer groups from the 6E ledger | 13/13 | Groups 8/9 share the standard traversal, group 6 shares switch classification, group 10 shares pose mapping, and group 13 uses both shared paths; the other eight keep only their documented local responsibilities. No reviewed path contains a second independent rule for the same input and target. This candidate changes only the owners named in [the ownership audit](#ass-language-core-ownership-audit): `ass/binder`, `semantics`, `workspace`, `tag_definition`, `structured_edit`, `output_export`, `command_scan`, `ass_compat`, `ass_dialogue`, `lua_ass`, `subs_edit_box`, `subs_edit_ctrl_stc` and `visual_geometry_link`. |
| Remaining shared rules | 4/4 | Event scrolling, perspective/motion, font requests and geometry dependencies have one named shared rule and retained local responsibility in [the ownership record](#remaining-consumers). Hover/impact, geometry protection, compatibility capture, solver tolerances and font catalog boundaries remain where that record places them. |
| Fresh regression support | 3,825 passed, 17 skipped out of 3,842 | The full `test-aegisub` run and the 13-entry smoke set above pass. Failed or unexecuted evidence is listed in the ledger and the platform limit; no consumer count is taken from a model-only result. |

### Table 2 — Formal semantics

| Item | Count | Evidence and result |
| --- | --- | --- |
| Public names | 86/86 | 54 baseline names plus 32 extensions: `moves3`/`moves4`/`mover`/`movevc` (4), `fshp`/`fsvp`/`frs`/`z`/`ortho` (5), `xblur`/`yblur` (2), `rnd*` (5), `lua`/`distort`/`jitter`/`blend` (4), `1img`–`4img` (4), `1vc`–`4vc` (4), `1va`–`4va` (4). No extension is missing from the denominator (`6g-matrix-check.log`). |
| Parenthesized forms | 51/51 | 51 forms across 27 function names match the definition table and independent list in both directions. |
| Target controls | 110/110 per target | Each of the three targets records 110 deduplicated source forms in `forms.tsv`; every form had a rendered positive/negative control check for that target. Bindings match the published matrix: libass 0.17.5 and pinterf 3.2.0.810 each have 63 exact, 13 compatible, 25 ignored, 9 invalid and 0 unsupported; VSFilterMod 2.5.2.7 has 103 exact, 6 compatible, 0 ignored, 0 invalid and 1 unsupported. |
| Known impact | 101/110 per standard target, Mod 108/110 | libass and pinterf classify 101 forms with known impact and 9 as invalid. Mod classifies 108 controls with known impact. |
| Unknown impact (not passed) | Mod 2/110 | `lua/*` (`unsupported_renderer_script`; explicit calls and intercepted headers keep unresolved coverage and the all-fields mask) and `pos/3` (exact binding, `mod_position_projection`). Both remain read-only and are the compatibility tail excluded by the 2026-12-18 scope; they are not counted as passed. |

Not covered: exhaustive font/parameter sweeps, unknown renderer builds, non-Windows builds and continuous-time behavior between samples. The table verifies the listed forms and controls on the three stated versions, not a renderer-wide equivalence claim.

### Table 3 — Version real frames

| Item | Count | Evidence and result |
| --- | --- | --- |
| Builds and versions | 3/3 | libass 0.17.5, pinterf 3.2.0.810 and VSFilterMod 2.5.2.7 produced fresh controls and restore frames. Versions are recorded above from the runtime header and DLL file versions. |
| Restore runs | 16/16 roots | Four rounds × two builds × two provider directories (`libass`, `csri`). Same build/provider rounds are byte-identical in `forms.tsv` and `frames.csv` (byte comparison in the tracked verifier). |
| Frame rows | 314/314 per root | 157 timestamps × two backgrounds; 5,024 rows across 16 roots (1,256 per build/provider pair, 2,512 per build). All rows satisfy the independent rule: `negative_bytes != 0` exactly before 3000 ms and `changed_bytes != 0` exactly in the 1000–1999 ms interval. |
| Saved documents | 48/48 per root, 768 total | 22 property candidates, 9 scalar-source edits, 3 border intents, 2 S03 placements, local blur, blur window, shared font, 5 output presets, Exact and Compact motion copies, `candidate.ass` and `reset.ass`. Replay checks expected dialogue text for properties, scalars, borders, placements, both blur cases, shared font, all five [export presets](../tests/smoke/core_smoke.cpp#L789), candidate and reset. It checks motion timing, coordinates and drawing suffixes. The 16 reset files match the macro on resolution, scaled borders, styles and dialogues. Frame runs reload the macro copy. |
| Real macro reload frames | 16/16 roots | Each of the 8 `6g-frames` processes reads `build-dir/artifacts/6g-macro1/reset.ass` in both provider directories. First second matches libass `5/8/5` and pinterf/Mod `2/8/2`, differs from the wrong-reset negative and from the unchanged source; the second and third events match the expected source and frames. |
| Blur curve | all sampled times below 2000 ms × 2 backgrounds | `blur-window.ass` matches an independently formatted quadratic blur at the sample grid plus 99/100/101/199/200/201/600/899/900/901 ms; at 600 ms it differs from the linear `\blur4` negative. |
| Motion copies | Exact/Compact × 8 frames × 2 backgrounds | Both saved copies reload identically and match independently authored positions at 0–700 ms. The 121.875 vs 122 CSRI grid control is distinguishable at 300 ms; the shifted `x+1` negative is visible; the tight budget leaves only Exact and leaves the source unchanged. |

Not covered: full font environment and fallback sweeps, arbitrary renderer script output, non-Windows provider builds, continuous frames between samples, and any claim about automatic layout or raster prediction. Mod remains a read/analysis and real-frame reference, not a write target.

### Table 4 — Automatic operations

| Operation | Count on this candidate | Evidence and boundary |
| --- | --- | --- |
| Scalar source edit | 9/9 per root | `blur`, `bord` and `alpha` each with prepend, replace and remove; each has an independent reference and negative. Default protection stays the libass/VSFilter intersection; `ass_check` reports `model` evidence only and does not transfer permission. |
| Final static property | 22/22 per root | All 22 property cases write a whole document, reload, and compare rendered frames against independent reference and a differing negative. |
| Static border intent | 3/3 per root | Source, both-axis and horizontal/X intents; all three saved and rendered. Host `BorderActions` verifies the 8 target masks, exposing the five static previews only when the authorized libass/VSFilter subset is selected; Mod never selects or authorizes a write. |
| Duplicate placement (S03) | 2/2 per root | Keep first `\pos(80,80)` and adopt later `\pos(500,300)` round-trip and match their own rendered frames; the opposite choice is the distinguishable negative. Host menus, preview and result checked. |
| Shared style font | 1/1 per root | The [three-event font edit](../tests/smoke/core_smoke.cpp#L1531) changes `Default` to Arial for the direct and reset references. The unselected `Alt` event retains Times New Roman. The two definitions have distinct names. Host rejects stale style/reference tables, alias redirection and history failure without partial writes. |
| Blur transform | 1/1 per root | The validated form `\blur0\t(200,1000,2,\blur8)` survives save/reload and the independent quadratic frame curve; the host “Edit blur transform” command commits the same candidate and the model rejects invalid/unsafe grants. |
| Optimized output copy | 5/5 presets per root | Editability, bytes-first, preserve-sources, rounded-blur and consolidate presets write, reload and render. Stale export rejects with `stale_source` and writes no file; cancel leaves the document, selection and history unchanged. Only the rounded preset differs from the original, exactly on times below 2000 ms, and it matches the independent rounded reference. |
| Motion copies | 2/2 modes per root | Exact and Compact copies; over-budget preview retains only Exact; save/reload and geometry match; no source mutation. Host apply-plan tests cover publication state and insertion; the 8-case Motion Apply GUI suite applies both modes, verifies publication recovery, native input after retirement, second-file load and clean undo. |

Authorization negatives confirmed across the fresh set: empty or Mod-containing targets do not authorize static writes or export; stale document, revision, selection, style table, layout resolution or border scale cancels confirmation; failed history allocation leaves bytes and style entries unchanged; read-only controls lose edit actions; an empty candidate records no history entry. Not granted: automatic edits to VSFilterMod, arbitrary script output, general function rewriting, or automatic layout/raster edits.

### Table 5 — API consistency

| Surface | Result | Evidence |
| --- | --- | --- |
| C++ core | 3,825 passed, 17 skipped out of 3,842, plus core smoke | `Workspace`, `EditBatch`, `structured_edit`, `output_export`, `PreviewBlurTransform`, motion apply planning/source and link audit pass. Fresh `core_smoke` passes on pinterf and Mod; `aegisub_core_link_audit` exits 0. |
| Lua | 2/2 workspace E2E entries; real macro 245/245 checks | `lua_workspace_source_roundtrip` and `lua_workspace_virtual_sources` pass after the `aegisub.ass` stub fix; `ass-cycles.lua` runs in the real Auto4 runtime. [Cycles/Semantic](../tests/gui-automation/automation-neutral-runtime/fixtures/ass-cycles.lua#L59) samples fade on the [first input row](../tests/gui-automation/automation-neutral-runtime-e2e.cpp#L769) `{\fad(1000,0)}A`. It stages the earlier S03 position and the `Emphasis` reset for border and impact checks on the second row. It also checks transform `\move`/`\org` timing, Mod `\mover` radial coordinates at 1280×360 versus default 120, `pos/3` unknown reason, karaoke and namespace lifetimes. `Cycles/Restore` commits the candidate. The host test saves, reopens and undoes once. |
| Host STC and history | `subs_edit_stc_smoke` passed; scene smoke 6/6; Motion Apply GUI 8/8 | `LanguageHints`, `LanguageWrites`, `LanguageComparison`, `LanguageResetAlias`, `LanguageActions` and `BorderActions` pass: opt-in hints, target filtering, completion invalidation, target-specific R02/source display, Foo/Foo2 alias navigation, read-only and stale selection guards, S03 keep/adopt previews, local property restore, blur transform dialog, shared-font conflict rejection, one-entry undo/redo and export without document history changes. The GUI suite additionally passes the native, STC-disabled Motion Apply publication, native-input rebind, file-load metadata and clean undo cases (exit 0). |
| C ABI and CLI adapters | 5/5 ABI, 2/2 CLI | `core_api_facade_smoke`, static and shared `core_c_api` smoke, static and shared `fontcollector_api` smoke, `fontcollector_cli_smoke` and `aegisub_cli_help_smoke` pass. |
| Agreement points | 5/5 6F scopes | Versions/coordinates, staged reads, UI-less language requests, R02 and evidence/permission scopes agree with the five 6F cross-interface rows: Workspace and Lua agree on R02 at byte 12. STC checks source attribution and the macro checks restoration on the edited row. Saved frames match 5/8/5 and 2/8/2. S03 keeps the first anchor in all paths; `Foo2` resolves only on VSFilter; `pos/3` returns `mod_position_projection`. |

### Whole-document workflow

| Operation | Core, Lua and host comparison | Save, reopen, render and undo | Independent negative that must overturn a wrong conclusion |
| --- | --- | --- | --- |
| S03 | Core saves keep/adopt copies; Lua queries first position (`100`) after a padded spelling; STC `BorderActions` shows both anchors and applies either choice. | Both documents reload and match their own frames; host previews never change the document before confirmation. | The opposite placement renders differently on every build; the verifier rejects a mutated S03 row. |
| R02 | At 500 ms [Workspace and Lua single/batch](../tests/tests/lua_assfile.cpp#L103) sample X border at UTF-8 byte 12 of R02 (`A`), yielding libass 5 and VSFilter 2. [STC](../tests/smoke/subs_edit_stc_smoke.cpp#L436) checks `rAlt` as a border source only on libass and compares values on the separate `ResetBorder` fixture. [Cycles/Semantic](../tests/gui-automation/automation-neutral-runtime/fixtures/ass-cycles.lua#L174) stages `Emphasis`. [Cycles/Restore](../tests/gui-automation/automation-neutral-runtime/fixtures/ass-cycles.lua#L222) samples C at `#row.text - 1` after editing B. | Fresh macro `reset.ass` is read into the restore fixture; save, reopen and one `SubtitleHistory` undo are true (`reset_saved_and_reopened`, `reset_one_undo`); frames match 5/8/5 or 2/8/2. | Wrong-reset `reset_negative` and the unchanged source differ in the first second; tampering with a macro dialogue is rejected by the verifier. |
| Local restore | `local-blur.ass` keeps `A{\blur3}B{\blur0}C`; STC edits one caret position, undoes and redoes; Lua previews and queries the restored value while leaving unselected rows untouched. | Property document is saved, reopened and rendered; host undo/redo restores bytes and single selection. | The shorter `A{\blur3}BC` negative lacks the restored write; host checks cover stale selection and the verifier checks saved text. |
| Style alias | With distinct duplicate `Foo` definitions, [STC](../tests/smoke/subs_edit_stc_smoke.cpp#L502) resolves `Foo2` only after enabling VSFilter and opens the displaced definition. The shared-font action rejects alias redirection. | The separate [restore fixture](../tests/fixtures/ass-language/restore.ass#L10) has two identical `Alt` definitions. Neither creates `Alt2`. The final `{\rAlt2}XYZ` falls back to the event border 2 on all tested providers. | [Border 5](../tests/smoke/core_smoke.cpp#L1617) must differ. The positive `Foo2` navigation and the identical-duplicate fallback exercise different inputs. |
| Animation | Core saves the validated transform; STC “Edit blur transform” previews and commits it; Lua has read-only time queries and no blur-transform write grant; host and model refuse invalid or fractional windows. | Saved document reopens; all sampled times below 2000 ms match the quadratic reference; host commits through the same history owner as the verified property edit. | Linear `\blur4` at 600 ms is distinguishable from the curve; malformed grants and unsafe spans are rejected; the verifier checks the complete saved transform text. |
| Motion | Core evaluates and writes Exact/Compact copies; Lua checks nested `\move`/`\org` timing and Mod `\mover` coordinates; host apply-plan tests and the 8-case GUI suite exercise real installation, publication and undo. | Both copies reload and render 8 frames against authored positions; source remains unchanged; the GUI suite commits both modes, checks a second loaded file, sends native edit input and undoes to the clean fixture with exit 0. | The tight budget refuses Compact, the `x+1` negative is visible, the 121.875 grid control is distinguishable, and a post-edit reapply mutation is refused. |

### Unexecuted checks and impact

* **Non-Windows and no-STC builds:** not run. Rules shared by the core are platform-neutral in source, but Linux/macOS adapters, renderer packaging and the no-STC host are not verified; treat cross-platform release as requiring those builds and core smoke runs first.
* **LuaLS workspace E2E (`lua-workspace-language-e2e.exe`):** not registered in CTest and not run; it requires an external LuaLS release and fresh artifact directory. The Lua module and real macro paths above passed; editor-side LuaLS integration remains a development tool check, not a shipped host dependency.
* **GUI UIA cases outside the Motion Apply suite:** not run for this record; pointer, physical-keyboard and other shell integration remain 7D/desktop acceptance work. STC smoke exercises the real wx control, dialogs, indicators and history in-process, and the Motion Apply suite covers the native editor path for that workflow.
* **Compatibility tail and performance:** Mod script execution and `pos/3` projection stay unknown; performance is observed below without a gate, and complete ASS layout/raster prediction is outside this phase.

### Performance observation

A same-machine comparison ran on this candidate without exclusive-machine isolation. The 6E/6F baseline (`6e-exit1bench.log`, `6f-exit1lua-*.log`) and this candidate's medians are:

| Workload | Candidate p50 | Baseline p50 | Candidate peak working set |
| --- | ---: | ---: | ---: |
| 10k-row warm update | 12.393 ms, 100,074 allocs / 17,974,400 B | 11.769 ms, 100,074 / 17,974,400 | 77,750,272 B (process peak) |
| 10k-row invalidation | 11.676 ms, 100,079 / 17,975,500 | 11.132 ms, 100,079 / 17,975,500 | included above |
| Font2048 | 4.683 ms, 28 / 19,421,300 | 4.646 ms, 28 / 19,421,300 | included above |
| Dual-target planning | 0.0271 ms, 108 / 29,719 | 0.0261 ms, 108 / 29,687 | included above |
| 4113-byte hover | 48.942 ms, 21 / 3,232 | 47.652 ms, 21 / 3,232 | included above |
| Lua single row | 1354.19 ms, 769,997 / 120,439,640 | 1077.59 ms, 769,997 / 120,439,640 | 21,254,144 B |
| Lua batch | 110.47 ms, 580,079 / 112,134,925 | 102.96 ms, 580,079 / 112,054,925 | 54,919,168 B |
| Lua chunks (256) | 107.46 ms, 582,543 / 112,271,601 | 93.93 ms, 582,543 / 112,191,601 | 22,142,976 B |
| Lua single-row series | 1329.36 ms, 769,997 / 120,439,640 | 1055.23 ms, 769,997 / 120,439,640 | 21,602,304 B |
| Lua batch series | 54.96 ms, 180,073 / 46,409,555 | 48.47 ms, 180,073 / 46,409,547 | 21,037,056 B |

Counts of allocations are unchanged; the Lua batch/chunks paths add 80,000 cumulative bytes per call, and Lua single-row p50 is about 26% slower than the 6F baseline on a non-exclusive machine. This is a visible performance debt for later evaluation, not a pass threshold and not a blocker under the 2026-12-18 scope.

## ASS Problems verification on Windows

The base was `f625f624c`. The build used MSVC x64, RelWithDebInfo and the existing release dependencies. The C++ test executable ran 3,844 tests from 318 suites, with 3,827 passing and 17 skipped. The STC smoke executable passed all 22 cases. A separate build with `WITH_WXSTC=OFF` launched without any of the three problem commands in the menu.

### Test-value evidence

| Contract | Check | Result |
|---|---|---|
| Ignored alignment is marked | `LanguageHints` on `A{\an7\pos(80,80)}B{\an3\pos(500,300)}C` | Executed and detected. The original control failed with `missing ignored alignment` (CTest exit 8). The updated control passed and the first alignment stayed unmarked. |
| Source and target identity | `DiagnosticSources`, `LanguageComparison` and `MissingDelimiterHints` | The eight target combinations, differing consumption and related spans, escaped braces, comment modes, script header, motion conflict and whole clip are checked directly. |
| Read-only navigation | `ProblemNavigation` | The test drives the real wx list, filters and STC. It supplies a selection listener in place of the full edit box. It checks UTF-8 selection, duplicate rows, active overrides, cancellation and held callbacks delivered after replacement. |

Two additional tests failed on the review candidate before their respective fixes (CTest exit 8). In `ProblemNavigation` an isolated continuation byte triggered a stale-source refresh. The test now selects the exact malformed bytes in both the isolated and adjacent cases. In `StaticMotionDiagnostics` a valid `\move` was flagged when the static scan omitted the playback time. It now has no diagnostic, while a subsequent conflicting `\pos` still has one. The match count passed to `%ld` now uses `long`. The Windows run does not exercise an LP64 build.

Reproduce from the repository root using the existing build and configuration.

```powershell
cmake --build build-dir --config RelWithDebInfo --target Aegisub subs-edit-stc-smoke --parallel
ctest --test-dir build-dir -C RelWithDebInfo -R '^subs_edit_stc_smoke$' -V
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

### Desktop procedure

Use the normal Windows host with an isolated portable profile. Enable the styled edit box and language hints. Leave libass and VSFilter selected. Put these events in a default ASS document, in order.

```ass
Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,甲😀{\pos(1,2)\pos(3,4)}ABC
Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,甲😀{\bord2
Dialogue: 0,0:00:05.00,0:00:06.00,Default,,0,0,0,,甲😀{\pos(1,2)\pos(3,4)}ABC
```

1. Open **Subtitle → ASS Problems** twice. One window lists four results. The middle event has a damaged span and an insertion point. The zh_CN catalog was checked at 125% scaling. The details show the full explanation when the column truncates it.
2. Advance through the second position [17, 26), damaged text [7, 14) and insertion point [14, 14). Activate the related opening brace [7, 8). Editor focus returns after each activation. With the three events initially folded, the normal grid path revealed the hidden second row without modifying the file.
3. Press F4 to reach the last event. Return to the missing brace, insert `}`, undo once and redo once. The list counts were 2, 4 and 2. The modified indicator cleared on undo. Save and reopen in a new process. Two warnings remain. When automating this sequence, open the Edit and File menus before activating dynamic commands. Posting commands to disabled items caused timeouts in earlier runs.
4. Close and reopen the problem window three times, then close the main window with the list open. Navigation alone left the title unmodified and the file bytes unchanged. With a linked 24 fps dummy video, check play, stop, next frame and drag to 15 seconds with hints off and with the list open. Both reached 15 seconds. The test profile exposed the playback commands in a temporary menu. It did not sample rendered pixels.

#### High contrast and Chinese input

An offline Windows Sandbox ran the rebuilt x64 host with the VC++ runtime DLLs beside the executable. Windows reported high contrast enabled. The list used the system selection colors, showed severity labels and displayed the full truncated explanation in the details pane.

1. Use F4 to select the first conflict. Press End and type `nihao` with Microsoft Pinyin. With the candidate window visible, press F4. The first row remained selected, navigation buttons were disabled and the candidates stayed open.
2. Escape restored the buttons with no modified indicator. Press Home and confirm the first candidate 你好 at the start of the event. The primary range moved from [17, 26) to [23, 32), and the related range moved from [8, 17) to [14, 23). One undo restored the original ranges and clean title.
3. Select and copy the full event text, then paste at the end. The list grew from four to six issues. One undo restored four issues and the clean title. Closing the main window also closed the list. The sandbox application error log was empty for this run.

### Local timings

Times are milliseconds, reported as median / nearest-rank P95. The same smoke fixture set a changing suffix on the first event and dispatched dwell start over a marked byte 21 times per mode. The 100 and 10,000 event inputs repeated the position example. Long used the incomplete second event followed by 8,192 ASCII bytes. List mode includes delivery of the buffer refresh. These are synchronous control measurements, excluding device input and paint. There was no list at the base revision.

| Events | Mode | Edit before | Edit after | Hover before | Hover after |
|---|---|---|---|---|---|
| 100 | off | 0.0148 / 0.1574 | 0.0098 / 0.0287 | 0.0002 / 0.0025 | 0.0001 / 0.0008 |
| 100 | inline | 0.5712 / 1.5251 | 0.4262 / 0.7454 | 45.3227 / 58.56 | 44.5152 / 47.7475 |
| 100 | list | N/A | 1.597 / 2.5002 | N/A | 44.5797 / 58.334 |
| 10000 | off | 0.0137 / 0.4327 | 0.0144 / 0.0272 | 0.0001 / 0.002 | 0.0001 / 0.0003 |
| 10000 | inline | 0.5885 / 1.1972 | 0.4284 / 0.7646 | 45.3582 / 50.6235 | 45.5771 / 49.1479 |
| 10000 | list | N/A | 1.4713 / 2.0097 | N/A | 45.0467 / 54.9627 |
| Long | off | 0.1557 / 0.2108 | 0.2129 / 0.3202 | 0.0001 / 0.0011 | 0.0004 / 0.002 |
| Long | inline | 0.4711 / 0.9377 | 0.4522 / 0.696 | 45.0883 / 47.4688 | 44.4191 / 47.2902 |
| Long | list | N/A | 1.3287 / 2.938 | N/A | 45.034 / 56.8747 |

A separate five-run probe timed one cold libass workspace capture and all static queries on that capture. This justified using a revision-scoped style index and short batches of `InspectEvent` for the two-target list. Dialog construction includes publication of the active buffer. First batch includes style capture and initial document results. Scan time excludes dialog construction and event-loop waits. The fixture delivered idle events directly. The maximum batch column reports the distribution of the five per-scan maxima.

| Events | Base capture | Base queries | Window and active row | First batch | Maximum batch | Scan |
|---|---|---|---|---|---|---|
| 100 | 0.2571 / 0.4535 | 0.4838 / 0.6591 | 340.865 / 525.404 | 8.5125 / 33.0199 | 8.5125 / 33.0199 | 8.5147 / 33.0523 |
| 10000 | 30.7546 / 35.9444 | 50.3154 / 59.4305 | 110.402 / 186.859 | 8.1177 / 8.4608 | 8.1177 / 8.4608 | 240.226 / 247.613 |
| Long | 0.0319 / 0.0829 | 0.0124 / 0.0363 | 130.707 / 192.578 | 1.3678 / 3.2624 | 1.3678 / 3.2624 | 1.3714 / 3.2648 |

The small-document window samples overlapped local build activity. Native window creation varies substantially. These control timings exclude the first paint.

A separate full-host probe measured from posting the menu command to observing rendered text in both the time and explanation columns of the first native list row. It sampled the list client area with BitBlt at 5 ms requested intervals, then checked for scan completion. Each input used a fresh application process, one initial open and four reopens. P95 is the slowest of five opens and was the initial open in each series. The samples include window creation, message dispatch and probe overhead. Completion observed after the first row is an upper bound when a short scan finishes before painting.

| Events | First visible row | Completion observed |
|---|---|---|
| 100 | 248.76 / 736.70 | 248.80 / 736.76 |
| 10000 | 228.93 / 888.62 | 544.89 / 1511.10 |
| Long | 234.70 / 784.20 | 234.73 / 784.24 |

In each cancellation probe one already queued start event drained without scheduling another batch. A first implementation chained wx callbacks and delayed a simulated button click by 422 ms. The idle version also measured 453 ms with that button simulation. Direct cancel commands in the full host took 31–47 ms to observe across six warm attempts, sampled at roughly 40 ms intervals. The initial direct cancellation took 31 ms. The two input methods have different overhead. No precise click latency improvement is claimed.

The existing popup cost tracked by `hsrk` remains visible in both hover series. The native candidate-window check supplemented synthetic composition start and end messages in the host. macOS and Linux remain unverified. Allocation totals and peak memory were not measured.

## ASS completion and navigation verification

Windows x64, 2026-12-20. The base was `31139dd26`. The candidate used the same Visual Studio 18 2026 build directory, RelWithDebInfo and `x64-windows-release` dependencies. The executable reports the base revision because the test builds preceded the commit. The last sandbox host was `10737-alta/lush-stork-53sw-31139dd26-20261220T113238+0800`. The initial keyboard recording predates the final context-menu fix.

### Reproduction and regression checks

The existing build had `WITH_WXSTC`, `WITH_SMOKE` and `WITH_TEST` enabled. Run from the repository root.

```powershell
cmake --build build-dir --config RelWithDebInfo --target Aegisub subs-edit-stc-smoke --parallel
ctest --test-dir build-dir -C RelWithDebInfo -R '^subs_edit_stc_smoke$' -V
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
```

The first navigation test link failed with MSVC LNK1235 on the core COFF symbol table. Subsequent local builds used `_CL_=/Z7 /Y-` and a local `ForceImportBeforeCppTargets` file setting `MultiProcessorCompilation=false` for `aegisub_core`. No project options were changed. The underlying linker failure was not diagnosed.

The original filter `lagi_calltip.*:ass_workspace.*:lua_assfile.language_impact*` passed 44 tests and the original STC smoke run passed `SignatureHints`. The expanded filter including `ass_tag_definition.*` passed 100 tests before review and 101 after the binding regression was added. The following failures were observed before the corresponding implementation. Two subsequent smoke runs caught loss of selection direction and failure to reopen a list after rapid rebinding. Restoring the anchor and caret separately and refreshing the returning buffer fixed those cases.

| Check | Before | Candidate |
|---|---|---|
| Equal writes with different sources | The hover comparison grouped `\bord02` with `\bord+2` | Distinguishes source bytes even when both values are 2 |
| Karaoke start | No matching tip for `{\kt20}A` at byte 4 | Highlights the absolute start in centiseconds |
| Tag completion | No candidates in `甲😀{\bo\an7}乙` at byte 11 | Esc leaves the text intact. Enter extends only the prefix and generates one STC text modification |
| Style navigation | Missing **Next style reference** | Selects two reset names in order, then collapses the selection for a Style column reference. Return restores both grid rows and the reverse selection |

All 26 real-control smoke cases passed after review. The fixture binds the editor to a selection controller with a test listener for row changes. It reaches a hidden Style-only row inside a collapsed group, rejects a deleted origin despite an identical surviving row and replays menu events after control destruction. The fixture checks row identity and text selection. It does not render the grid. It retains and replays a native user-list notification against a newer list. Target changes, document replacement, commits, grid selection, rapid rebinding, style, Effect and script changes exercise invalidation across the tests. The eight target combinations are enumerated for empty alignment. The signature and impact tests distinguish a caret at byte 11 before the nested clip from a source query on that backslash.

The final `gtest-run` executed 3,856 tests from 318 suites. There were 3,839 passes, no failures and the same 17 skips as before review, covering Skia, FFMS, Unix library names, libplacebo and L-SMASH audio including 12 compressed-audio cases. A separate `WITH_WXSTC=OFF` build launched and exposed none of the three ASS Problems menu commands. The separate build and menu check were repeated after the review fixes. Both gettext catalogs passed format checks. LLVM 22.1.3 clang-tidy ran on all nine changed implementation and test translation units using `build-tidy` with the smoke target's STC macro. Changed lines retained readability warnings including function complexity. No modernize or performance warning was found on changed lines.

### Review regressions

The first review run reproduced rejected suggestions for `\fad`, `\fade` and karaoke commands inside a transform and `\1img` with empty parentheses. It also lost all five `\rnd` suggestions after a Mod Lua header. The final query checks tag and snippet bindings before display and checks the selected edit again on acceptance. The test keeps the supported shear commands, the nonempty image command and all five Mod prefixes. Style names remain unavailable under script dispatch.

With traditional call tips alone, switching to a template with identical text left the tip visible. After fixing that, the next run stopped on a missing navigation command at a template reference. The final fixture visits and leaves a template, a Lua lexer row and a code row excluded by the analyzer alone. Each can advance to the next match or return to the original reverse selection. These review regressions were verified in the control fixture after the sandbox session ended.

### Desktop observations

The local desktop runs at 120 DPI. Its foreground check stopped the full keyboard probe before sending keys. The STC smoke runs used that desktop. Keyboard and pointer checks used an offline Windows Sandbox with high contrast at 96 DPI, libass and VSFilter analysis, language hints enabled, caret tips disabled and save on every change enabled. The checks use language models and a dummy video. They establish no new rendering or structured write permissions.

1. In a saved ASS file start with `{}甲😀{\rAlt\bord2}乙{\rAlt}丙{\pos(1,2)\pos(3,4)}`. Type `\bo` in the empty block, request with Ctrl+Space, cancel and request again. Enter keeps the active row. The on-disk prefixes at the three checkpoints were `{\bo}`, `{\bord}` and `{\bord2}`. Editor captures `undo1.png` through `redo2.png` show two undos restoring `\bord` and `\bo`, then two redos restoring `\bord` and `\bord2`. A separate disk-only probe still read `\bord2` after each history command. History restoration publishes an empty commit message and does not queue a save for each step. Saving and reopening retained the completed text. The control counts one insertion. The host reads the complete buffer in `OnChangeStc` and resets the commit ID on both sides of that edit. Disk samples check published content. They do not count every internal save-queue snapshot.
2. With Microsoft Pinyin composing, use an arrow key and Esc, then compose again and confirm with Space. Esc cancelled, Space committed 你好 and Enter during composition kept the same row. Ctrl+Space can toggle the IME. The context menu also exposes completion. Double-clicking a 108-character style with internal spaces after `\rL` inserted the full name without its display label.
3. Open the Alt definition and cancel. Select its references, visit both resets on the first row and the Style-only second row, then return. After another lookup, editing and undoing left the old return action disabled with a source-change explanation. With ASS Problems open, double-clicking the third row's conflict and pressing Shift+F4 moved both list and editor back to the first row. A hover could obscure a modal dialog during the initial pass. The revised host suppressed the hover while the context menu and style dialog were open.
4. With a 24 fps dummy video, the first and second events start at 1 and 3 seconds. Same-row jumps preserved frame 0. With subtitle sync enabled, jumping during playback from frame 19 stopped at frame 72 and returning selected frame 24. With sync disabled, paused jumps and return kept frame 0. Playback continued across the row change and return, with samples at frames 26, 186 and 206. Each run retained its sync setting.

### Local timings

The same machine ran a temporary copy of the smoke fixture before and after the feature changes. The table predates the final menu and review adjustments. Times are milliseconds, median/P95 by nearest rank. Each row includes 21 buffer replacements and simulated dwell events, seven Ctrl+Space requests on empty `\an`, seven accepted first choices when enabled, one first **Select all lines referencing** and six repeats. With seven or six values the P95 is the maximum. Request measures synchronous dispatch through the active native list, excluding compositor presentation. Accept ends when the control returns. The fixture excludes host save I/O. First lookup in list mode follows inline mode on the same control and can reuse its workspace.

Off disables language hints. Inline enables them. List also opens ASS Problems and drains its pending work on each edit. The ordinary inputs contain conflicting positions. The long input has an unclosed block with 8,192 trailing bytes. Styles uses 101 rows with 1,000 extra styles. This run measures ordinary parameter completion in that document. The separate post-review run below measures enumerating 1,000 matching reset names.

| Input | Mode | Edit | Hover | Request | Accept | First references | Repeat references |
|---|---|---|---|---|---|---|---|
| 100 baseline | off | 0.025/0.237 | 0.000/0.002 | 0.001/0.011 | — | — | — |
| 100 baseline | inline | 0.738/3.992 | 48.491/64.947 | 17.407/33.773 | 1.903/4.420 | 0.620 | 0.160/0.267 |
| 100 baseline | list | 1.382/2.704 | 43.666/50.675 | 18.483/36.789 | 1.696/3.064 | 0.199 | 0.152/0.169 |
| 10k baseline | off | 0.015/0.016 | 0.000/0.000 | 0.000/0.003 | — | — | — |
| 10k baseline | inline | 0.820/1.922 | 46.351/59.602 | 14.391/16.610 | 1.620/1.701 | 37.459 | 12.234/15.450 |
| 10k baseline | list | 1.890/2.771 | 45.688/62.869 | 22.349/39.411 | 2.021/4.588 | 17.801 | 17.934/19.220 |
| 8 KiB baseline | off | 0.218/0.547 | 0.001/0.002 | 0.002/0.004 | — | — | — |
| 8 KiB baseline | inline | 0.489/0.919 | 44.388/47.880 | 25.920/36.815 | 2.771/3.435 | 0.022 | 0.021/0.037 |
| 8 KiB baseline | list | 1.343/10.220 | 45.114/56.924 | 14.900/23.525 | 1.858/2.499 | 0.013 | 0.014/0.023 |
| Styles baseline | off | 0.022/0.052 | 0.000/0.002 | 0.002/0.003 | — | — | — |
| Styles baseline | inline | 1.411/2.218 | 44.547/55.547 | 18.304/20.802 | 1.615/2.279 | 5.807 | 6.883/7.626 |
| Styles baseline | list | 2.129/3.433 | 43.769/52.301 | 15.842/20.005 | 1.491/1.997 | 4.317 | 5.020/5.393 |
| 100 after | off | 0.017/0.121 | 0.000/0.003 | 0.001/0.024 | — | — | — |
| 100 after | inline | 0.982/1.784 | 45.694/56.374 | 13.905/14.221 | 1.570/1.873 | 0.324 | 0.128/0.134 |
| 100 after | list | 1.562/2.522 | 45.479/57.755 | 16.759/24.901 | 1.377/2.440 | 0.121 | 0.145/0.166 |
| 10k after | off | 0.014/0.016 | 0.000/0.000 | 0.002/0.006 | — | — | — |
| 10k after | inline | 0.549/1.017 | 44.480/52.324 | 16.153/19.828 | 1.667/1.887 | 28.136 | 12.703/13.947 |
| 10k after | list | 2.782/3.353 | 46.464/88.269 | 19.238/32.420 | 2.212/2.771 | 16.566 | 12.786/15.425 |
| 8 KiB after | off | 0.285/0.642 | 0.002/0.002 | 0.005/0.009 | — | — | — |
| 8 KiB after | inline | 0.707/1.123 | 45.790/57.372 | 27.541/35.747 | 5.667/10.800 | 0.064 | 0.021/0.043 |
| 8 KiB after | list | 2.088/3.585 | 44.765/57.966 | 15.469/21.977 | 2.491/2.728 | 0.019 | 0.013/0.024 |
| Styles after | off | 0.053/0.137 | 0.001/0.002 | 0.002/0.004 | — | — | — |
| Styles after | inline | 1.681/3.094 | 44.774/51.729 | 21.230/29.933 | 3.340/9.468 | 7.422 | 6.397/6.566 |
| Styles after | list | 2.741/6.520 | 53.061/59.426 | 24.108/36.721 | 2.692/5.464 | 6.937 | 6.244/6.873 |

The longest synchronous edit, hover, request, acceptance and reference query were respectively 12.29, 72.52, 39.41, 4.59 and 37.46 ms before, and 9.86, 91.11, 36.72, 10.80 and 28.14 ms after. The existing popup cost tracked by `hsrk` appears in both hover series. The 10k list hover P95 rose from 62.87 to 88.27 ms. The 8 KiB inline acceptance P95 rose from 3.44 to 10.80 ms. Acceptance rechecks the edited line and target bindings. These small samples do not isolate the cause of the tails.

A single 10k list opening took 259.15 ms before and 155.70 ms after. The longest scan batch took 15.38 and 13.99 ms respectively. In all four inputs, cancelling a fresh scan left one queued callback and none after draining. The paired runs did not collect memory data. There are no allocation counts, cold process startup measurements, macOS or Linux results. Full-host high-DPI keyboard input, explicit folded-row navigation and deletion of the origin during a live desktop session were not separately verified.

#### Post-review completion checks

The final STC fixture measured 21 explicit requests and acceptances per input with hints enabled and ASS Problems closed. Each sample asserted the active list and exact resulting text. Each cell is first / median / P95 / maximum in milliseconds. These are separate examples from the empty-alignment comparison above, without a paired baseline. Background validation was running on the same machine.

| Input | Request | Accept |
|---|---|---|
| 100 rows, `\bo` to `\bord` | 10.82 / 10.86 / 13.04 / 14.12 | 1.18 / 1.39 / 1.79 / 1.85 |
| Same prefix before an 8 KiB unclosed block | 9.05 / 11.08 / 14.26 / 15.71 | 2.13 / 2.22 / 2.91 / 4.46 |
| 101 rows, `\rN` matching 1,000 names | 52.81 / 47.55 / 57.52 / 58.04 | 4.91 / 4.58 / 6.62 / 7.19 |

The peak process working set reported by Windows through the last sample was 32.21 MiB. This includes the test harness, file data and native controls. See `review-bench.inc` and `review-timings.log`.

Local evidence under `build-dir/7b/` includes `base-*.log`, `red-*.log`, `nav-red-z7-smoke.log`, `combined-gtest.log`, `menu-smoke.log`, `extra-smoke.log`, `final-full.log`, `review-red-*.log`, `review-nav-red-smoke.log`, `review-green-*.log`, `review-final-smoke.log`, `review-full.log`, `review-desktop-off.log`, `changed-diagnostics.log`, `keyboard.mp4`, `save-samples.json`, the screen captures and `bench.inc`. Run `python build-dir/7b/summary.py baseline after` to regenerate the timing table. The three local checkpoint patches reconstruct query, editor and navigation changes in order. Forward and reverse application were checked on copies of the source. Intermediate patch states were not separately rebuilt.

## ASS quick fixes and video sources on Windows

The [workflow](ass-language.md#quick-fix-and-video-sources) was tested on 2026-12-20 from 7B revision `3c6394a41`. The worktree started at the plan baseline. This record covers an x64 RelWithDebInfo build with Visual Studio 18, wxSTC and the default libass and VSFilter analysis models. Language hints remain off by default. The second build disables wxSTC. Generated evidence lives under the ignored `build-dir/7c/` directory.

### What the three checks establish

| Path | Current original | Current candidate | Independent saved-file replay |
| --- | --- | --- | --- |
| libass 0.17.5, isolated overlay on verified BGRA | Observed | Both S03 choices observed | Passed with both CSRI configurations |
| pinterf 3.2.0.810 | Model only | Model only | Passed with `pf-xy-vsfilter_textsub` |
| VSFilterMod 2.5.2.7 | Read-only model where known | No repair | Passed with `vsfiltermod_textsub` |
| Baked compatibility output, raw/native storage without a verified background, crop, display flip or rotation | No paired sample | No paired sample | Outside the saved-file check |

A host sample independently composites the serialized document with the active fonts on a copy of a single untouched background. It requires a successful presentation and a matching document generation, revision, input, provider, delivery, exact frame time, geometry and color. It measures BGR changes over the whole frame before UI drawing. Only a direct comparison of both composites supports a pixel equality claim. Neither a model nor a sample can grant a write. The [provider tests](../tests/tests/async_video_provider.cpp) use fake renderers to check stale versions, replaced input, wrong time and target, rejected candidates, cancellation, font changes, unsupported paths and equal bounds with different pixels. A rejected candidate may leave a verified original alone.

### Reproduce the desktop checks

Use a disposable copy of [S03](../tests/support/ass_language_cases.h) with PlayRes 640 by 360, Arial 20, alignment 2, outline and shadow 2, margins 10, empty Effect and an event from 0 to 2,000 ms. Set the Alt outline to 5. Open a 100-frame dummy video at 25 fps with RGB (40, 50, 60). Attach v2 timecodes beginning with 0, 47, 83, 130, 167, 213, 250 and 297 ms. Use the generator below to write the full timecode file. Select frame 12, turn on ASS language hints, keep both standard targets enabled and disable subtitle sync. The desktop run used English labels, a docked video and save on every change. The three overlapping events and one later event were as follows.

```text
Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,A{\an7\pos(80,80)}B{\an3\pos(500,300)}C
Dialogue: 1,0:00:00.00,0:00:02.00,Alt,,0,0,0,,{\move(80,80,400,80,0,1000)\clip(80,50,510,320)}Moving
Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\pos(80,80)\alpha&HFF&}Hidden
Dialogue: 0,0:00:02.00,0:00:03.00,Default,,0,0,0,,{\movevc(80,80,400,80)\pos(320,100)}ABC
```

```python
print("# timecode format v2")
for frame in range(100):
    print(round(frame * 1000 / 24) + 5 * (frame % 2))
```

1. Invoke **Next ASS Problem** twice, then **Quick fix**. The selected command spans bytes [24, 37), with [6, 17) as its earlier source. Both models report alignment 7 and affected text ABC. The remaining warning is `occupied_alignment`. Prefixing the text with 甲😀 moves both spans by seven bytes in the control and core fixtures.
2. Click **Sample paused frame**. The verified frame is 12 at 500 ms. Keeping the first anchor gives `A{\an7\pos(80,80)}B{\an3}C`. Both libass composites changed 2,369 pixels against the background in [77, 275) by [58, 101). Their BGR pixels matched. Switching the choice with the Down key cleared the sample. After resampling, adopting (500, 300) also changed 2,369 pixels, now in [207, 541) by [58, 321). The moving event contributes to both rectangles. The cross and circle in the video were absent from the two sampled images.
3. Before confirmation the disk copy still contained both commands. Confirming saved `A{\an7\pos(500,300)}B{\an3}C` and left the other three event texts unchanged. One Ctrl+Z restored both commands and selected the second. Ctrl+Y, save, close and reopen retained the adopted text, ABC at lower right and three remaining problems instead of four. See `font-keep.log`, `font-adopt.log`, `font-confirm.log` and `font-redo.log`. The paired screenshots are `complete-023-adopted.png` and `026-reopened-font.png`.
4. At frame 12 use **Find subtitle sources**. The numeric controls rejected (640, 80). At (240, 80) they returned six rows, with navigation disabled until selection. On the original file the second event ranked first at distance zero for each model. Its movement spans the first second. Choosing the row navigated to the command. The transparent event remained a time-only candidate. The control fixture checks both orders of style and video browsing, a target change, the first multi-row selection and its reversed text range.
5. Inspect the last event at 500 ms. The earlier desktop run kept the displayed frame until **Jump to event start** reached frame 48 at 2,000 ms. The motion extension plus a position produced a refusal. The preceding frame starts at 1,963 ms. A separate instrumented swap failure invalidated the old results, rejected a second pick and allowed a fresh pick after successful presentation resumed. See `swap-observation.log`. That injection used a separate executable and the non-DXGI swap path.

The desktop builds used for those checks had version suffixes `20261220T140428+0800` and `20261220T140518+0800`. The original jump, refusal, failed swap and benchmark observations predate the last pixel comparison and font wait changes. Repeated VFR opens, sampling, disk checks, undo, redo, reopening and numeric queries used the rebuilt STC host.

### Builds, failures and recovery

Run these from the repository root with the existing test-enabled configurations. Direct invocations of the Google Test executable require `build-dir/tests-runtime` as the working directory.

```powershell
cmake --build build-dir --config RelWithDebInfo --target Aegisub subs-edit-stc-smoke aegisub_core_smoke --parallel
ctest --test-dir build-dir -C RelWithDebInfo -R '^subs_edit_stc_smoke$' -V
cmake --build build-dir --config RelWithDebInfo --target test-aegisub --parallel
cmake --build build-dir/7a-off --config RelWithDebInfo --target Aegisub --parallel
python tests/smoke/verify_ass_evidence.py
```

- The baseline passed 187 focused tests and 26 STC cases. Launching from the wrong directory first failed the catalog retry case. The recorded failures in `red-*`, `picture-red-*`, `intent-red-*` and `pixel-red-*` cover refusal details, selection, projected motion, viewport edges, an unreviewed native choice and missing pixel comparison. In the latter case the missing result was observable even though counts and bounds matched.
- After the review fix, `gtest-run` ran 3,866 tests from 318 suites, with 3,849 passes, zero failures and 17 skips. The skipped tests in `full-reused-build.log` matched the pre-review list in `full-font-build.log` exactly. The skips cover Skia, FFMS, Unix naming, libplacebo and L-SMASH audio including twelve compressed cases.
- All 235 tests in the five focused suites and all 27 real STC cases passed (`reused-suite.log` and `reused-host-stc.log`). The smoke hook intercepts the modal result. It checks the eight target sets, writable selection, menu and problem actions, stale intent and history. The desktop separately exercises native controls.
- The two Chinese catalogs passed format checks, and 92 extracted action strings were present in the template and both catalogs.
- LLVM 22.1.3 checked all 23 changed C++ translation units with the STC definition supplied for the inspector and smoke command. No new `modernize-` or `performance-` diagnostic was found on changed lines. Clang reported a possible leak at the [shared UI dispatch](../src/ui_dispatch.h#L140) where ownership passes to the queue. The deactivated-scope test passed, but it checks callback suppression only. A leak remains unconfirmed.
- Concurrent MSVC builds exhausted compiler memory (C3859 and C1076). An incremental no-STC executable failed with 0xc0000409 while loading video. Its project object used the old callback layout. Retaining the dump and suspect objects, rebuilding the affected units in both configurations and serializing builds removed the mismatch. The no-STC staging script also initially expected two DLLs the target does not produce. Both no-STC launches after the font fix lacked the new menu commands, edited and saved through the ordinary control and exited successfully.
- A subsequent VFR startup hang had a separate cause. In `paused-all.txt` the UI waited in `SetSubtitlesTimecodes` while the video worker synchronously invoked the UI from `LibassSubtitlesProvider::WaitUntilReady`. The worker now waits directly on the font queue's ready signal. The UI still handles progress when it is itself the caller. In an instrumented copy, the font queue waited for the worker to enter the wait before initializing. Two such launches and two ordinary launches each returned six candidates at frame 12, cancelled and exited successfully. The gate recorded both worker arrivals. See `font-probes.log`. This verifies the observed cycle and does not cover every shutdown or driver schedule.

### Reused frame after an invisible edit

The review regression first failed in `reused-red-gtest.log` and passed after the fix in `reused-shared-gtest.log`. A seek had loaded the complete track. Editing a later event reused the displayed overlay, but the old full-track bytes still contained that event's previous text. Comparing them with the new full document rejected the sample. For that reuse case the worker now projects the loaded header and the last rendered events through the normal event serializer, then checks the isolated frame export byte for byte. Further invisible edits can reuse this projection. The playback renderer stays untouched.

The first rebuild hit LNK2005 because the test executable replaced both the factory and the subtitle loader. The [shared serializer](../src/subtitles_provider_input.cpp) now compiles separately. The test still records loads and uses a fake overlay, with the same ASS bytes as production. The [regression](../tests/tests/async_video_provider.cpp#L1154) checks two later edits after seeking from frame 0 to 12, unchanged live render count and track, both observations at the latest revision, rejection of the previous packet and rejection of unsubmitted script headers and visible text.

In a second offline sandbox, build `20261220T143443+0800` opened S03 with only one additional event, `{\pos(1,2)\pos(3,4)}Later` from 2,000 to 3,000 ms. With subtitle sync off, jump from frame 12 to the start of the first event, navigate to the later problem, append X, then return to the S03 preview. The first probe failed to import its PowerShell helper. After attaching to the same window, the save check timed out while X was still in the IME composition window. Quick fix and Go to problem were disabled. Enter committed LaterX. In `reuse-trace.ndjson` the successful presentation at frame 0, content 3, request 5 was followed by an update and `worker_reuse_deliver` at content 4, request 5, then a successful presentation at that same version.

At 0 ms the original and keep samples matched pixel for pixel, with 740 changed pixels in [77, 121) by [81, 101). The second choice cleared the previous image. Its new 740 changed pixels occupied [497, 541) by [301, 321). Cancelling and closing preserved both original S03 commands and LaterX. See `reused-ime.log`, `reused-adopt.log`, `reused-cancel.log` and `reused-comparison.png`. The post-review no-STC build `20261220T143618+0800` also passed the menu absence, normal edit, save and exit check.

### Independent replay

Follow the [restore procedure](../tests/README.md#perspective-renderers) with the rebuilt core smoke executable, the same libass runtime and one CSRI DLL per directory. Run `aegisub_core_smoke.exe <root> <provider> --check-restore` four times per configuration with distinct output roots. For each of the 16 libass or CSRI roots, call `check_forms`, `check_frames` and `check_saved` in the [tracked verifier](../tests/smoke/verify_ass_evidence.py), using the corresponding provider kind. Each root had 110 forms, 314 frame rows and 48 saved documents. The form and frame tables matched byte for byte across repetitions within each configuration. The checks include the independent anchor controls, local border and blur restoration, and protection of unselected rows and aliases. The post-review logs are in `replay-review/` and `recheck-review.log`. All 32 form and frame tables also matched the earlier `replay-font/` run byte for byte. The separate archived [6G check](ass-language-acceptance.md#evidence-replay) validated its macro input, 35 cases, 245 checks and negative controls. This run did not regenerate the 6G macro itself.

### Local timings

Each cell with four numbers reports first observation / warm median / warm P95 / maximum including the first, in milliseconds. Each enabled series has one first and 20 warm observations. P95 uses nearest rank. Off disables hints. Inline enables them. List also opens ASS Problems. Styles uses 101 rows and 1,000 extra styles. Long uses one unclosed block with 8,192 trailing bytes. Other groups repeat S03. These local measurements describe the pre-final build and have no pass threshold.

A temporary copy of the STC fixture timed buffer replacement, a simulated dwell event, menu construction and opening the whole-line preview through cancellation. List mode drained queued problem work. The four scan cancellations left zero pending fixture callbacks. The existing diagnostic popup cost tracked by `hsrk` is measured separately in the dwell column. The long line has no valid position preview.

| Input / mode | Edit | Dwell | Menu | Preview and cancel |
| --- | --- | --- | --- | --- |
| 100 / off | 0.03 / 0.03 / 0.21 / 1.89 | 0.02 / 0.00 / 0.00 / 0.02 | 0.01 / 0.00 / 0.00 / 0.01 | — |
| 100 / inline | 0.07 / 0.27 / 0.60 / 0.98 | 44.72 / 43.46 / 55.12 / 57.20 | 0.53 / 0.34 / 1.12 / 1.78 | 95.82 / 62.11 / 79.38 / 98.30 |
| 100 / list | 1.20 / 1.43 / 8.72 / 15.88 | 49.48 / 49.43 / 57.81 / 59.42 | 0.31 / 0.49 / 1.78 / 2.46 | 57.28 / 69.82 / 88.99 / 98.88 |
| styles / off | 0.08 / 0.07 / 0.28 / 0.81 | 0.00 / 0.00 / 0.00 / 0.00 | 0.00 / 0.00 / 0.00 / 0.00 | — |
| styles / inline | 1.29 / 1.56 / 2.22 / 3.19 | 54.06 / 49.40 / 58.36 / 66.31 | 3.24 / 3.32 / 4.42 / 4.67 | 66.96 / 76.29 / 93.09 / 113.30 |
| styles / list | 2.55 / 2.73 / 4.00 / 4.17 | 55.70 / 45.75 / 54.91 / 55.70 | 2.66 / 3.37 / 4.60 / 7.66 | 87.98 / 85.72 / 101.27 / 108.84 |
| long / off | 0.23 / 0.26 / 0.52 / 0.68 | 0.00 / 0.00 / 0.00 / 0.00 | 0.00 / 0.00 / 0.00 / 0.00 | — |
| long / inline | 0.31 / 0.47 / 0.63 / 3.79 | 53.82 / 44.67 / 58.76 / 60.24 | 0.32 / 0.52 / 2.59 / 3.08 | — |
| long / list | 2.08 / 2.02 / 2.87 / 3.32 | 44.18 / 44.41 / 54.65 / 58.51 | 1.22 / 1.08 / 2.13 / 5.82 | — |
| 10000 / off | 0.02 / 0.07 / 0.20 / 0.74 | 0.00 / 0.00 / 0.00 / 0.00 | 0.00 / 0.00 / 0.00 / 0.00 | — |
| 10000 / inline | 0.06 / 0.29 / 0.56 / 0.59 | 38.00 / 44.89 / 53.28 / 54.81 | 0.84 / 0.34 / 1.08 / 1.46 | 64.97 / 55.96 / 66.95 / 70.84 |
| 10000 / list | 1.20 / 1.41 / 4.35 / 5.68 | 42.68 / 46.77 / 57.89 / 58.89 | 0.45 / 0.31 / 1.55 / 1.72 | 58.30 / 63.44 / 79.00 / 81.21 |

The desktop probe opened one process per group. Open measures process start to a visible named window. For the two enabled 10,000-row groups, first presentation readiness was separately observed at 1,630.6 and 1,574.6 ms. Each query used a canvas mouse message at frame 12. Some scaled windows mapped the integer point to (241, 81) instead of (240, 80). First batch and completion use the host's monotonic trace from query start. Longest UI work is the maximum timed start or batch in each query. This includes sorting and list updates. The five-millisecond yield check cannot bound a single event or native refresh. Memory is final / peak process working set in MiB. Off rows close without querying. Every enabled group cancelled an armed pick and exited. The two large groups each produced 20,000 candidates per query.

| Input / mode | Open | First batch | Complete | Longest UI work | MiB |
| --- | --- | --- | --- | --- | --- |
| 100 / off | 291.6 | — | — | — | 56.8 / 56.8 |
| 100 / inline | 282.5 | 55.02 / 42.31 / 53.53 / 74.51 | 55.02 / 42.31 / 53.53 / 74.51 | 13.21 / 19.15 / 21.77 / 24.75 | 127.4 / 127.4 |
| 100 / list | 254.7 | 50.86 / 39.85 / 43.65 / 50.86 | 50.86 / 39.85 / 43.65 / 50.86 | 11.95 / 18.84 / 20.61 / 24.59 | 127.6 / 127.6 |
| styles / off | 300.5 | — | — | — | 58.5 / 58.5 |
| styles / inline | 294.7 | 41.03 / 39.84 / 52.60 / 54.07 | 41.03 / 39.84 / 52.60 / 54.07 | 12.67 / 17.11 / 20.90 / 22.57 | 129.9 / 129.9 |
| styles / list | 407.5 | 44.28 / 43.25 / 52.53 / 65.27 | 44.28 / 43.25 / 52.53 / 65.27 | 10.69 / 18.51 / 23.58 / 23.93 | 130.4 / 130.4 |
| long / off | 279.8 | — | — | — | 66.1 / 66.1 |
| long / inline | 273.6 | 38.15 / 34.67 / 45.51 / 49.68 | 38.15 / 34.67 / 45.51 / 49.68 | 9.04 / 17.08 / 19.77 / 22.76 | 134.0 / 134.1 |
| long / list | 284.0 | 41.18 / 37.67 / 45.89 / 47.14 | 41.18 / 37.67 / 45.89 / 47.14 | 12.92 / 19.11 / 21.00 / 24.95 | 134.6 / 134.6 |
| 10000 / off | 463.4 | — | — | — | 68.9 / 68.9 |
| 10000 / inline | 473.0 | 48.07 / 42.83 / 49.55 / 50.49 | 623.36 / 595.93 / 630.98 / 707.61 | 13.53 / 19.16 / 21.76 / 21.95 | 144.0 / 162.3 |
| 10000 / list | 485.6 | 40.07 / 46.36 / 51.07 / 59.47 | 950.09 / 618.88 / 693.88 / 950.09 | 11.08 / 18.87 / 21.66 / 22.19 | 153.9 / 169.9 |

Raw samples are in `bench1.log` and `measure*/`. The first styles generator indexed a scalar string as a character. The first two large runs requested a pick before presentation and either timed out or logged pre-swap refusals. Those logs remain separate. The corrected fixture used a row array and waited for presentation readiness before timing a query.

### Remaining desktop coverage

Windows Sandbox covered a docked display and the dummy video. The viewport, color-pick, timing, transaction and composition suites cover smaller contracts independently. This run did not exercise another OS, physical high-DPI monitor changes, a detached window, every sync and IME combination, a physical decoder with rotated or cropped output, all visual-tool capture conflicts, double-click races or teardown at every modal and callback boundary. The no-STC checks cover startup, menus, editing, saving and exit. No live CSRI candidate or script execution was attempted. These limits carry into the separate 7D desktop decision.

## ASS desktop acceptance, 20 December 2026

**Blocked.** The Windows run demonstrates an undoable edit and a separate frame comparison. It does not establish an uninterrupted keyboard-only session or complete compatibility coverage. No performance experiment ships in the editor.

### Candidate and evidence

Paths below are relative to the local, untracked `build-dir/7d/r1/` archive. Windows x64 RelWithDebInfo, Ryzen 7 9700X, 16 logical processors. `version.txt`, `commands.txt`, `hosts.txt`, `focus.patch` and `final.patch` distinguish the builds. The base is `8787f89e5`. The STC and non-STC executables have build stamps `153536` and `153124`. `154638` contains the initial-focus fix. `155118` spells out the inferred pointer in that fix. The backend was unchanged. The first font collector link failed with LNK1235 in `build146.log`. Rebuilding libaegisub and linking without incremental state succeeded. `tidy2.log` records the editor check.

The foreground review checks used `161235` (`review.patch`). After adding braces and an explicit flag comparison for clang-tidy, the first relink failed with LNK1104 while the executable was in use (`checked-build.log`). Serial relinking produced `161635` (`checked.patch`, `checked-relink.log`). `checked-tidy.log` has no diagnostics on the changed lines in either source. The final private desktop run is `suite6`. Foreground checks, Motion Apply, replay and benchmarks retain their individual build stamps.

The host and offline Windows Sandbox both reported 120 DPI with DPI awareness enabled. The original window also reported 120 DPI. The guest desktop was 3054 × 1678. The guest clipboard bridge was stopped before keyboard testing. No host input, scaling or theme was changed. The English UI used dummy 640 × 360 video, 25 fps, 100 frames and `on/vfr.txt`. Frame 12 was 500 ms. `desktop1/log/` identifies D3D11/DXGI flip presentation, libass 0.17.5 and ArialMT. Some Chinese glyphs appeared as boxes in the guest editor. The saved UTF-8 text was intact. Other DPI settings, physical input and other platforms are outside these measurements.

The private desktop ran the build-tree tests and wx control benchmarks. `isolate.cs` uses the repository's `PrivateDesktop` driver. The first launcher rejected a WindowsApps alias that resolved to a different image. The system PowerShell executable passed the identity check. `suite2` stopped on native stderr during the link audit after CTest passed. `regress.ps1` records each native exit code, including the two separate smoke programs. See the launcher and driver identities in each suite directory. Controls and direct window messages do not establish on-screen latency.

### Five acceptance tables

#### Consumer entry points

| Entry | Expected | Observed and evidence |
|---|---|---|
| Empty portable configuration | Styled editor and subtitle sync on, hints, call tips and save-on-change off | All five matched in `desktop1/defaults.json`. The main run enabled hints and disabled sync in `desktop1/effective.json`. |
| Styled edit box | Complete once on row 5, undo to the prefix, redo, append 2 | Guest SendKeys with the English layout showed the candidate, Esc and a second request, Enter and one undo. `complete2.png`, `prefix-undo.png` and `desktop1/before.ass` show the prefix and saved result. The earlier Chinese input attempt was undone. |
| F4 migration | Fill only available shortcuts, preserve existing assignments on restart | 6/6 launches in `hotkeys2/checks.txt`. Default received F4 when free, Video kept its assigned F4, and the custom Ctrl-F9 survived. Shift-F4 and the migration marker persisted. The first probe wrote a UTF-8 BOM and logged JSON parse errors in `hotkeys/bin/log/`. It loaded defaults and was rejected as evidence. |
| Style and problems | Alt definition, four issues and the second position at bytes [24,37) related to [6,17) | Shift+F10 and keyboard navigation opened Alt. F4 selected the alignment then the position. See `alt.png`, `problems.png`, `position.png`. The full reference cycle and both return orders remain open. |
| Native edit box | Remove language entry points in the build without STC and keep ordinary editing | Two menu lookups were absent. Native messages appended X and saved, exit 0 in `desktop1/off.log` and `desktop1/off-0.ass`. Shortcut registration, playback, paste and the full restart matrix remain open. |

#### Target and parameter forms

| Input | Expected | Result |
|---|---|---|
| Default target selection | libass and VSFilter enabled, Mod disabled | All three settings matched. The eight desktop combinations were not exercised. |
| S03 | Keep or adopt only with strict two-position authorization | Dual-target preview showed both choices and alignment 7. `preview.png`, `new-adopt2.png`. No new authorization for Mod `lua/*` or `pos/3`. |
| Reverse lookup | Reject (640,80), rank six hits at (240,80) | On `155118`, direct coordinate messages produced the expected refusal, then both targets listed row 2 at 0.00 px, row 1 by time with source [6,17), and transparent row 3. Go to source was disabled before selection. See `video.log` and `sources.png`. |
| Independent corpus | 59 scalar names and 51 function forms per result root | 110/110 in each of 16 roots, including the negative controls in `verify.log`. See the [6G mapping](ass-language-acceptance.md) for the original form definitions. |

#### Binaries and samples

| Path | Expected | Result |
|---|---|---|
| Paused-frame sample from the edited file | Identical BGR for keep, clear on intent change, move ABC for adopt | `keep.png`, `intent.png`, `adopt.png` show all three states. Both samples changed 2,369 pixels against the background. Bounds changed from [77,275) × [58,101) to [207,541) × [58,321). Moving stayed in both images. Esc left the file byte-identical to the read-only copy. |
| Invisible edit on frame 0 | Reuse the presented frame after editing the later event, sample twice and cancel | The first attempt timed out before saving X in `reuse-output.log`. The second waited for Go to problem to disable, sent Enter, verified re-enablement and saved LaterX. In `reuse2/perf-sessions/*/trace.ndjson` request 5 presented content 3, then delivered `worker_reuse_deliver` and presented content 4 on frame 0. The two `ass_sources.preview` scopes took 1.05 and 1.86 ms. Keep was BGR-identical. Adopt moved the 740 changed pixels from [77,121) × [81,101) to [497,541) × [301,321). Cancellation kept both original positions and LaterX. See `reuse2-output.log`, `reuse2/adopt.log` and `reuse2/reuse.ass`. Exit 0. |
| Fresh macro replay | Same forms and frame bytes across four processes per backend | `replay.ps1`, `frames.patch`, `modules.txt`, `restore-*.log`, `exits.txt`. Each stage loaded its own libass 0.17.5 with pinterf 3.2.0.810 or VSFilterMod 2.5.2.7. Both normal runs and all eight restore runs succeeded. Each of 16 roots had 314 frame records and 48 saved documents. The verifier rejected changed paths, text, position, grid and other mutations. |

#### Operations and authorization

| Operation | Expected | Result |
|---|---|---|
| Enter immediately after opening Quick fix | Cancel without publishing | **Failed on the base.** The default button was Cancel but OK owned focus. `focus2.png` and `direct-enter.png` show an unintended edit. Undo restored clean state. The dialog now focuses Cancel during initialization. On `154638`, `new-focus.png` and `new-enter.png` show cancellation, four issues, a clean title and unchanged disk bytes. |
| Explicit adoption | Tab to OK, confirm once, undo once, redo and save | The guest driver used a button message for preview entry and keyboard input for the choice and confirmation. Issue counts went 4 → 3 → 4 → 3. Only row 1 changed to `A{\an7\pos(500,300)}B{\an3}C`. `desktop1/state.log`, `desktop1/before.ass`, `desktop1/after.ass` and `new-undo.png`. A new process showed ABC at lower right and three issues including `occupied_alignment` on row 1. |
| Input and invalidation | No stale navigation or writes | `prefix.png` shows a Pinyin candidate. After Ctrl+Space and the F4, Right, Esc sequence, Problems opened and row 1 became active (`ime4.png`). Composition state at F4 was not independently observed in that sequence. The separate test below covers F4 with Problems already open. The isolated STC checks cover controlled callbacks. Physical IME, assistive reading, high contrast, translated layouts, detached video, competing tools, real media and shutdown during sampling remain unverified. |

#### API and workflow

| Gate | Expected | Observed |
|---|---|---|
| Macro | 35 cases and 245 checks | All passed in `artifacts/6g-macro1/result.json`. `language_reset_edit` completed, saved and reopened and undid once. The replay used that reset file for B-only restoration. |
| Build-tree CTest | The [13 named tests](ass-language-acceptance.md#fresh-verification-ledger) and 27 STC cases | `suite2`, `suite3` and `suite4` each ran 13/13, none missing or Not Run. All 27 internal cases passed, including ProblemNavigation, LanguageCompletion, ReferenceNavigation, PositionActions and BorderActions. Link audit and scene cache smoke exited 0 in `suite3` and `suite4`. |
| Native Motion Apply | Eight isolated publication and recovery cases | 8/8 on `154638` in the guest with STC disabled at runtime. `desktop1/motion/results.json` confirms unchanged state, native input, rebind, commit, clean undo and exit 0, including second-file and style recovery. The compiled .NET 10 driver and runtime were staged in the guest. |
| Full gtest | Same 17 skips by name as the 7C run | `suite2` and `suite3` each ran 3,866 with 3,849 passing and 17 skipped. `suite4` ran 3,866 with 3,848 passing, the same skips and one failure. `directory_watch_native.inventory_and_subtitle_share_a_tree_then_shutdown` observed two callbacks where one was expected at `tests/tests/directory_watch.cpp:182`. Three isolated checks and one full run without concurrent builds passed in `watch/` (3,849 passed, same 17 skipped). The duplicate notification remains unexplained. |

On `161635`, `suite6/status.txt` records success for all five commands. `gtest.log` shows 3,866 tests, 3,849 passing and the same 17 skips by name as `suite3`. `ctest.log` shows 13/13 and 27 internal STC passes. This run does not resolve the earlier directory watch failure.

### Pinyin and accessibility checks

On `161235`, `ime.ps1` opened Problems by command and selected the second position on row 1. Injected `nihao` at the start of the line disabled Go to problem and Quick fix. The space injection timed out waiting for navigation to resume. The candidate window was still visible (`ime-inspect.png`). Selecting candidate 1 (你好) restored navigation and moved the UTF-8 ranges from [24, 37) and [6, 17) to [30, 43) and [12, 23) (`ime-number.png`). One undo restored both ranges and the clean title.

With a fresh candidate visible, F4 left the candidate, selected issue and editor focus unchanged (`ime-pref4.png`, `ime-f4only.png`). Right then Esc restored navigation without dirtying the document. In another composition Enter shifted both ranges by five bytes on the same row (`ime-enteronly.png`). Undo restored both. See `ime-end/state.log` for key and focus order. The process exited on close, but `ime-end/exit.txt` lacks a numeric exit code. The earlier Ctrl+Space sequence with Problems closed remains unresolved.

The UI Automation query by window title failed. Querying the process returned named buttons with Invoke support for Previous, Next, Go to problem, Related source and Quick fix (`problems-uia.txt`). This does not establish screen reader output or focus order.

### Reproduce the keyboard safety check

1. In an isolated interactive session, use the [four-row desktop fixture and v2 timecodes](ass-video-actions-verification.md#reproduce-the-desktop-checks). Append `Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,{}甲😀{\rAlt}乙{\rAlt}丙`. Enable hints, turn off subtitle sync and keep save-on-change off.
2. With the English input layout, type `\bo` inside the empty block. Request completion with Ctrl+Space, cancel with Esc, request again and accept `bord`. Undo once, redo, type `2` and save. Keep a read-only copy. Expect `{\bord2}甲😀{\rAlt}乙{\rAlt}丙` on row 5.
3. Open ASS Problems, wait for four matches and activate the duplicate position on row 1. Open Quick fix. Before touching another control, verify keyboard focus on Cancel and press Enter. Check the clean title, four matches and unchanged file. Checking only the default button styling misses the original failure.
4. Activate the duplicate again. Choose the second position, inspect the proposed text and Tab to OK. Press Enter and wait for three matches. Undo once, check four matches and the clean title, then redo, save and reopen. Compare all five Dialogue records and both styles against the copy. Only the first Text field may differ.

Also check the two keyboard paths found during review. In the same preview, Tab to **Sample paused frame**, press Enter and wait for both images. Check focus again and press Enter. The document should stay clean. In the editor context menu choose **Export optimized ASS copy → Editability first**. Immediate Enter should close the preview without opening a file chooser.

Both checks failed on the initial fix build `155118`. The wxWidgets standard dialog button factory focuses OK. Changing only the default left OK focused in the export preview. Enter opened the file chooser (`export-focus.png` and `file-dialog.png`). Disabling a focused sample button also moved focus to OK and the next Enter edited the line. The shared initial-focus setup now covers the five cancellable `ShowPreview` callers and the separate position dialog. Only a focused sample button transfers focus to Cancel when disabled. The read-only viewer has no Cancel button.

On `161235`, Enter after sampling cancelled with a clean title (`review-checks/after.log`). Export opened on Cancel and Enter dismissed it without a chooser (`review-checks/export.log`). Export was the only one of the five shared callers exercised in the foreground. Explicit adoption, undo, redo, save and close passed (`review-checks/adopt.log`, `review-checks/adopted.ass`).

The modal hook in `PositionActions` cannot establish native initial focus. Keep this check on a real foreground window. The original guest run also retained failed setup attempts, including a focus guard that stopped input and a button message that only activated the modeless window. Neither counts as a successful preview.

### Performance observations

`summary.py` writes `stats.csv`. Each reported group includes a separate first observation and 20 warm successes. P95 is warm rank 19. Times below are milliseconds per operation. The CPU counter measures the process and often rounds short intervals to zero. Allocation counts cover the calling thread's replacement C++ `operator new`. They exclude other allocators. Lua heap readings are separate. Peak working set is a process high-water mark. No leak conclusion follows from these values.

#### Front end

`7d-ui.cpp` ran on the private desktop before the focus change. It sends control events, drains the controlled queue and intercepts modal previews. It groups modes in a fixed order. It does not time physical keys or paint. The 100 and 10,000 row hover inputs have the same text. The long input has an unfinished block and 8,192 trailing characters.

| Operation | First | Warm median | P95 | Warm max |
|---|---:|---:|---:|---:|
| 10k edit, hints off | 0.020 | 0.017 | 0.045 | 0.061 |
| 10k edit, inline and list | 0.485 | 1.409 | 3.952 | 9.853 |
| 100 hover, inline and list | 35.07 | 45.23 | 47.98 | 51.03 |
| 10k hover, inline | 49.03 | 45.66 | 48.33 | 52.00 |
| 10k hover, inline and list | 37.43 | 46.15 | 53.82 | 67.19 |
| Long empty argument request, list | 14.76 | 11.79 | 24.43 | 25.39 |
| Long empty argument acceptance, list | 2.34 | 1.78 | 2.77 | 2.98 |
| 10k S03 preview cancellation, list | 27.64 | 28.54 | 38.38 | 39.07 |

The four controlled cancellations left zero queued callbacks in each fixture family. Historical timings used other runs and drivers. No version speedup is inferred. `hsrk`, full allocation attribution, visible feedback sampling, post-close residuals and callback ownership remain open.

#### Host reverse lookup

`host/perf.ps1` and `run-perf.ps1` drove build `155118` in a separate offline guest. The first grouped attempt exceeded the MCP command deadline and produced no retrievable samples. The recorded run split the cases into separate commands. It sent menu, button and canvas messages. `perf/10000-*.log` confirms frame 12 at 500 ms, (240,80) and 20,000 candidates for 21/21 attempts in each enabled mode. The disabled case had no lookup. `host_stats.py` measures elapsed time from the beginning of `ass_sources.start` to the end of the first and last `ass_sources.batch` in `perf/*.ndjson`. The longest scope includes setup. The last batch includes sorting and requesting refresh. These times overlap and exclude waiting for pixels to appear.

| 10k S03 rows | First | Warm median | P95 | Warm max |
|---|---:|---:|---:|---:|
| Inline, first batch | 82.71 | 41.28 | 51.66 | 54.36 |
| Inline, complete | 643.62 | 532.44 | 626.71 | 762.78 |
| Inline, longest UI scope | 15.57 | 17.66 | 27.71 | 31.32 |
| Inline, final batch | 3.54 | 5.38 | 7.58 | 7.60 |
| List open, first batch | 44.21 | 42.54 | 48.33 | 56.38 |
| List open, complete | 850.10 | 530.33 | 596.81 | 622.36 |
| List open, longest UI scope | 11.55 | 18.02 | 19.47 | 19.83 |
| List open, final batch | 3.01 | 5.46 | 6.95 | 7.77 |

The other six enabled groups also returned 21/21 expected counts at frame 12. For 100 rows, 101 rows with 1,000 extra styles and one long row, warm completion medians were 38.89, 42.65 and 38.67 ms inline and 36.85, 38.79 and 42.02 ms with the list. All eight enabled traces recorded `display_present` for frame 12 before the first lookup. All 168 enabled queries completed. The four disabled runs closed normally. See `perf/stats.csv`. The measurements were serial, with fixed mode order. They do not control for warm-up across modes.

The window discovery times with hints off, inline and list open were 426, 560 and 417 ms. The working sets at discovery, peak and before exit were 67.8/137.3/137.3, 76.6/212.8/186.1 and 69.3/175.0/154.7 MB. A renderer log message does not prove first presentation time. The roughly 530 ms to completion warrants a closer look at repeated per-target work and scheduling between batches. The last batch alone accounts for about 1% of that interval. The index prototype below does not change this scan.

#### Backend

`7d-back.cpp` and `7d-lua.cpp` use the runtime E2E link settings without a window. The first backend probe incorrectly required a hover result in an unfinished literal tail. It terminated at `hover8206` in `timing1/7d-back.log`. The corrected check follows [E13](ass-language.md) and requires no hover there. `back2.log` includes all inputs. Each Lua sample holds all 10,000 results until value, range and order checks finish, with full GC before measurement. Request setup and verification are outside the timed interval.

| Operation | Median | P95 | C++ bytes |
|---|---:|---:|---:|
| Build 10k rows | 21.18 | 23.63 | 41,974,350 |
| Unchanged | 13.21 | 14.62 | 17,974,350 |
| Change one row | 11.92 | 13.57 | 17,975,998 |
| Change shared style | 16.54 | 19.42 | 32,454,350 |
| Reorder | 12.59 | 14.38 | 17,974,350 |
| 2,048 font runs | 4.07 | 5.57 | 19,421,324 |
| 1,000 styles, dual target completion / recheck | 0.79 / 1.87 | 1.09 / 2.23 | 888,107 / 2,138,089 |
| Lua single / batch / chunks of 256 | 1,335.78 / 123.10 / 109.94 | 1,493.24 / 136.52 / 138.26 | 120,439,640 / 112,134,925 / 112,271,601 |
| One row at 10k times, single / batch | 1,338.57 / 52.01 | 1,452.47 / 55.43 | 120,439,640 / 46,409,555 |

The unchanged, one-row, shared-style and reorder passes reused 10,000, 9,999, zero and 10,000 snapshots respectively in all 21 iterations. `Workspace::Update` still visits every event and rebuilds references. Batch queries save time but the whole batch peaked at 52.2 MB versus 19.5 MB in chunks. Use chunks only if separate captures are acceptable. The probes do not split Lua result construction, style capture, serialization, rendering or composition. Synthetic BGR tests cannot establish actual renderer latency.

#### Isolated comparisons

The separate paired run used the same machine and build settings. See `variants.ps1`, `7d-*-pair.log` and `pairs.csv`. The baseline preceded the index variant. Compare within that run only. No combination was justified.

| Candidate | Baseline and variant | Decision |
|---|---|---|
| Avoid the per-event dependency set | The prototype appends each event ID at most once per style by checking the last ID. Unchanged 10k median 14.69 → 13.14 ms (10.6% lower), P95 17.33 → 14.97 ms. One changed row 14.62 → 13.17 ms. Both saved 20,000 allocations and 640,000 bytes per update. Peak at the warm group was 54.46 → 54.32 MB. | First candidate for further testing. The alternating reset fixture checked reference order on every update. The full alias, cancellation, undo and target matrix and the effect on an actual editor command are missing. Keep the existing set until those checks pass. |
| Highway BGR reduction | SSE2, four 32-bit lanes. For 1080p unchanged, sparse and dense frames the scalar medians were 1.16, 1.00 and 1.94 ms. The prototype took 0.36, 0.41 and 1.48 ms. Neither loop allocated. All nine input groups matched on count and bounds, including 641-pixel rows, reversed storage, padding and fourth-byte differences. | A local saving of 0.46–0.80 ms needs a full sample comparison. No conclusion on dynamic dispatch, other targets or direct image equality. Keep the scalar path. |
| StringZilla delimiter scan | The library compiled with `AEGISUB_USE_STRINGZILLA=1`. The second probe compiled the same wrapper source without the macro. For 8,192 bytes without a match, direct string view, enabled wrapper and disabled wrapper medians were 75, 433 and 81 ns. Dense 1,024 delimiters took 3.76, 4.21 and 3.63 µs. Aggregate offsets matched on five fixtures including malformed UTF-8. | Reject this substitution. No long-input gain. The experiment did not trace the internal CPU implementation or rebuild the full parser with the option off. |

These variants live only in the evidence directory. No parser, index, SIMD or dependency change is required to revert them.

## ASS performance experiments, 20 December 2026

Desktop acceptance (7D) remains blocked. All experiments run outside the shipping editor. Local raw logs and drivers are under `build-dir/perf/r1/`. The 7D archive is unchanged.

### Baseline and method

The detached `build-dir/p0` checkout uses `8787f89e5` with the two source changes in `7d/r1/checked.patch`. Windows x64 RelWithDebInfo uses MSVC 19.52, the shared SDK headers and the existing x64-windows-release packages. The host permits 14 of 16 logical processors. Desktop runs use an offline Windows Sandbox, 120 DPI, a synthetic 640×360 video and window messages. Host and guest timings are separate.

`base-shared/verified.txt` matches 3,849 passing tests and all 17 named skips from suite6, 13 CTests and 27 STC cases. An earlier build omitted xy-VSFilter and skipped 22 more tests. Staging the same DLL as the archived pinterf build restored that coverage. Logs retain the initial missing include paths, a transient missing libplacebo header during the SDK update, and the interrupted private-header build.

Each comparison uses two A/A rounds followed by two A/B rounds, four serial processes per round in ABBA order. Each process records the first operation separately and 20 warm observations. P95 is the nineteenth sorted warm value. Tables show the median of the four process medians for each version in A/B. The decision uses adjacent B minus A pairs and their mean in each round. Both round means must clear the largest absolute A/A pair difference and the measurement error in the same direction, without an opposing pair beyond that limit. These are engineering thresholds. The local `protocol.md`, `pairs.py` and per-case JSON retain the units, pairs and thresholds. Process peak includes startup. Thread-local scalar `operator new` counts omit foreign allocators. The observed process CPU step was 15.625 ms. Workspace CPU loops include fixture preparation and restoration.

### Source lookup

`aa-noise.json` covers eight baseline cases. The first attempt to run all eight 10,000-line processes through one sandbox call timed out. Each subsequent call ran one process and archived it immediately. `ui1r` was excluded before measurement because MSBuild reused the inspector object. The logs confirm recompilation for `ui1a` and `ui1r2`.

The only experimental difference suppressed intermediate publications after the first nonempty list. Both versions retained the 5 ms scan budget and final sort. The 128 processes in `traceaa-*` and `traceab-*` produced 2,688 queries with the expected candidate and publication counts. `attribution-*.json` contains the comparisons.

| 10,000 lines, two targets | Original (ms) | Reduced refresh (ms) | Round differences (ms) | Limit (ms) |
| --- | ---: | ---: | ---: | ---: |
| Inline median | 572.41 | 334.29 | −242.96, −232.38 | 18.26 |
| Inline P95 | 602.12 | 348.77 | −259.35, −228.73 | 22.95 |
| Problems open median | 614.49 | 344.89 | −273.41, −261.90 | 94.17 |
| Problems open P95 | 696.61 | 382.51 | −375.63, −314.10 | 243.96 |

Inline, cumulative list paint fell from 184.55 to 8.18 ms, publication from 57.46 to 3.81 ms and the longer alternating gap from 6.81 to 0.16 ms. Paint can overlap other spans. Window activation and focus used about 15 ms and initial scheduling another 17 ms. Capture and evaluation still took about 99 and 119 ms. Warm candidate growth was zero. Short cases showed no reproducible change. Internal completion cannot establish when a result became visible.

#### Synchronous scan screening

The local scan probe uses the archived VFR timecodes, 500 ms and unit scale. It excludes the UI and idle scheduling. All four variants matched the ordered candidates, geometry, reasons, source ranges and text across eight target masks on five inputs including comment, time boundary and unknown style controls. The empty mask checks an empty kernel result only. Each comparison in `scan1/ab` has its own A/A calibration.

Lazy style resolution on top of per-target script preparation reduced the 10,000-line median from 238.02 to 164.43 ms. The two round differences were −85.51 and −74.62 ms against 44.59 ms of variation. The 100-line and thousand-style inputs improved too. Projection, script preparation alone and vector reservation had no reproducible timing result. The single long line incurred 4,272 more allocated bytes with prepared script values and a further 1,024 with the style cache. Do not reserve for the entire document. The editor experiment retains 5 ms batches and tests a single projection and scan-local style values with original, 30 ms and 60 ms publication intervals.

#### Visible results and cancellation

The screen driver uses a separate capture thread in the offline desktop. It records QPC timestamps for each capture and saves adjacent images. In the pilot, frame 14 showed the completion label with unsorted, alternating targets. Frame 15 showed the expected sorted rows. Completion requires both the final rows and label. The first full canvas series is invalid for timing comparisons. Five of 40 processes mapped the click to (241,81) instead of (240,80), affecting 105 of 840 requests. Keep all five groups in the archive. The replacement driver sets the script coordinates directly and checks rejection at (640,80).

The 60 ms build stores the last publication time inside the current scan. Cancel destroys that state. Subsequent idle batches check the interval synchronously, with no separate timer or queued publication. In three runs each, the single visible line completed in one batch with two hits, and the empty fixture completed after two or three zero-hit batches. With 120,000 off-time rows ahead of the matches, the first nonempty batch was number 3, 2 or 3. The first screenshot showed row 120001. Three scans were cancelled with 5,192, 6,090 and 6,504 accumulated candidates. Navigation was disabled and the list was cleared before all three re-queries completed with 20,000 candidates. These branch checks used canvas clicks, including (241,81) on the single-line case, and are excluded from latency comparisons. Local evidence is in `edge1-*`.

The fixed-coordinate baseline and synchronous comparison (`xaa` and `xab`) supplied 336 valid queries. Visible completion fell from 551.77 to 351.59 ms, with round differences of −170.97 and −203.86 ms against a 79.65 ms limit. P95 fell from 583.63 to 411.09 ms. First-row medians of 37.48 and 37.46 ms were unresolved at the available resolution. Median capture cost was 19.11 and 18.54 ms. The median longest batch was 7.89 and 7.90 ms. All 40 fixed-coordinate processes rejected the boundary point. Five queries in the separate refresh experiment ended capture before the final sorted list appeared. Discard the timing decision for the entire refresh comparison, retaining `xca`, `x30` and `x60`. The revised sampler stops after observing the final pixels and an adjacent frame or reaching a two-second deadline after label completion.

All 504 queries in the replacement refresh series passed the pixel checks. Against the synchronous build at its original refresh frequency, 30 ms reduced visible P95 from 352.78 to 272.80 ms, while the median remained unresolved. At 60 ms the median fell from 348.82 to 225.97 ms and P95 from 353.30 to 229.10 ms. Both median round differences (−118.86 and −122.87 ms) exceeded 77.44 ms. First-row timing (37.13 and 37.98 ms), longest batch and peak working set remained unresolved. Each interval has its own paired control. Keep 60 ms as the experimental candidate. The measurements do not identify residual input blocking dominated by movable computation, so no background worker was introduced.

#### Invalidation checks

The first test build used narrow literals unsupported by the wx configuration. The corrected test build uses wxS. In the offline sandbox the probe triggers an action after the first nonempty partial publication. A frame step, seek and target change cleared 576, 542 and 360 accumulated candidates respectively. The queued check required a newer generation, no scan or frame, an empty backing vector and virtual list, disabled navigation and an unchanged active line. All three exited successfully. An edit passed at 574 hits, but the driver read the saved test file during a sharing violation. A separate check confirmed the saved content and process termination. The replacement driver retries only Windows sharing violations within the original deadline. The edit passed at 580 hits, saved the change and exited with code zero.

The initial close check failed at 568 hits because it required the window to be gone or IsBeingDeleted() to be true at the first queued callback. In all three control runs (376, 322, 278 hits) and all three candidate runs (578, 542, 382 hits), the window was still alive and IsBeingDeleted() was false at that point. Both versions had already revoked the generation, cleared the scan, frame and results, disabled navigation and preserved the active line. A separate destructor marker confirmed closed state with no scan or frame. All six processes exited with code zero. The first assertion measured a lifecycle transition too early. See `uicheck2-*.log`, `closeorig-*.log` and `closefast-*.log`. These checks cover the synchronous owner-thread path. They do not establish a bound on shutdown latency.

### Document construction

**Reject the per-row set replacement.** Across five 10,000-line update modes the tail check saved 20,000 allocations and 640,000 cumulative bytes. No median or P95 time gain cleared both rounds in `ws1/ab`. In `cmd1/ab`, export planning increased process peak by 216 and 266 KiB against a 44 KiB limit. Single-line font, export and Lua batch cases and the 100-line Lua batch also regressed in peak. Some differences were present at startup. The measurements do not establish a leak.

| Baseline operation on 10,000 lines | Median (ms) | Update (ms) | Reused rows |
| --- | ---: | ---: | ---: |
| Font change plan | 39.91 | 16.29 | 0 |
| Export plan for one selected row | 25.77 | 16.41 | 0 |
| Lua batch | 95.98 | 30.52 | 0 |
| Lua references | 28.60 | 16.95 | 0 |
| Newly bound reference lookup | 19.24 | 17.08 | 0 |
| Repeated reference lookup | 12.74 | 10.01 | 10,000 |
| Lookup after text commit | 20.90 | 17.24 | 0 |

Plan construction excludes confirmation and disk I/O. Each operation called Update once. `nav2` invokes the STC menu action. Capture took 3.54 ms during repeated lookup even when every immutable row survived. A text commit discarded the navigation state.

### Paired sampling

`pair1` failed because a normal AssFile copy assigns new event IDs. `pair2` restores the submitted identities as PrepareSubtitleSample does. The probe measures the SampleSubtitles body with real isolated libass renderers on a synthetic background, one visible line out of 10,000, and equal or moved text. It excludes decoding and owner-thread preparation. All 672 samples checked both source snapshots, nonempty visible changes and expected pixel equality.

| Size and candidate | Median (ms) | Two cold updates | Two ObserveFrame calls | Pixel equality |
| --- | ---: | ---: | ---: | ---: |
| 360p equal | 49.77 | 74.86% | 0.40% | 0.15% |
| 360p moved | 46.66 | 74.96% | 0.41% | 0.02% |
| 1080p equal | 64.73 | 66.13% | 3.33% | 1.16% |
| 1080p moved | 55.11 | 66.17% | 3.10% | 0.13% |

The separate `reuse1` comparison tested a workspace local to one pair. Each operation observed the original before updating the candidate. Both snapshots remained readable. Pre-cancellation and a candidate with unchanged serialization were checked separately. Original and candidate frame buffers matched across implementations. The baseline creates independent workspaces. No workspace survives the request.

| 10,000 rows | Independent (ms) | Local reuse (ms) | Peak reduction across rounds (MB) |
| --- | ---: | ---: | ---: |
| 360p equal | 44.28 | 38.43 | 23.64–24.06 |
| 360p moved | 44.34 | 38.72 | 23.96–24.18 |
| 1080p equal | 51.30 | 44.76 | 23.82–24.09 |
| 1080p moved | 50.55 | 44.09 | 23.86–24.28 |

All four median and peak improvements cleared the threshold. Only 1080p moved cleared it for P95. The 1- and 100-row cases showed no reproducible latency or peak regression. The single-row 360p moved case started 42 and 78 KiB higher before the operation. Keep local reuse as a candidate pending desktop acceptance. Defer Highway because reduction contributes little to complete sampling. Keep scalar comparison and the existing SDK dependencies. Retain `string_view::find` for ASS scanning as decided in the plan.

### Conservative invalidation

Reject the isolated `inc1` prototype. Across 18 cases (288 measurement processes), the 10,000-row unchanged median fell from 10.68 to 5.27 ms and reordering from 10.10 to 4.95 ms. The single edit was unresolved. The unchanged comparison of script, style and lookup state took 0.002575 ms, with median process peaks of 35.23 and 35.28 MB. Changing Alt (10 of 10,000 rows) or an unused style still requires full capture. On one row the Alt case increased by 0.625 µs in each round against a 0.4 µs limit, with eight extra allocations and 1,864 extra bytes. This trips the short-input rule. Stop before finer dependency tracking and retain full capture.

`matrix.inc` checked 33 revisions for each starting target against fresh snapshots, including empty input, raw names, duplicate aliases and margins, newly resolved resets, input flags, effects, timing, script values, restoration, reordering, identities, references, explicit cancellation and stale snapshots. A pre-requested stop, duplicate ID and injected style exception preserved the previous snapshot and comparison state. The injection checks rollback only.

### Editing and hover

`ed1` contains 80 host STC processes with 21 operations each. With 10,000 lines, hover without video time took 45.69 ms including 45.64 ms in CallTipShow. At 500 ms the corresponding figures were 45.90 and 45.81 ms. InspectTargets and evaluation took 0.011 and 0.013 ms. Even with 1,000 extra styles they took 0.600 and 0.020 ms. Formatting took at most 0.044 ms across case medians and indicators at most 0.002 ms. Keep popup behavior pending the separate desktop investigation.

The list pilot sometimes recorded no paint after yielding. The final driver flushes pending child paints synchronously and checks WM_PAINT. On 10,000 rows the edit took 0.16 ms, draining took 1.82 ms including RefreshList at 1.82 ms and Populate at 0.58 ms. The separate forced flush and yield took 7.53 ms including 7.19 ms in paint. This does not measure normal queue latency. On the 8 KiB completion case generation took 0.004 ms and binding including display 10.59 ms. Acceptance took 1.88 ms including 0.025 ms for revalidation. Preserve revalidation and existing throttling.

In `font1`, sizeof(Run) was 2,696 bytes. For 512, 1,024 and 2,048 runs, 17, 18 and 20 capacity increases account for 5,761,352, 8,635,288 and 19,411,200 bytes under MSVC vector growth. The largest evaluation allocated 19,412,805 bytes in total. No writes vector growth occurred. Defer capacity changes until this synthetic cost is demonstrated in an interactive command.

### Staged Lua queries

The initial combined probe included the Lua utility header twice and failed to compile. The corrected probe includes it once. In `lua1`, 32 independent processes validated the 10,000 answers per command for order, linear blur and byte range. Times are medians in milliseconds. Capture includes staged definitions and request copying. Event preparation includes parsing and building the workspace for batches. Stages exclude some argument checks, cleanup and driver work.

| Request pattern | Total | Capture | Event preparation | Evaluation | Lua tables | Peak MB | Lua KiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Separate calls | 989.89 | 853.95 | 73.99 | 36.66 | 14.49 | 18.20 | 6,827 |
| One batch | 98.10 | 2.71 | 31.45 | 40.14 | 10.13 | 51.27 | 6,491 |
| Groups of 256 | 86.79 | 5.98 | 27.06 | 35.73 | 11.15 | 19.24 | 6,666 |
| One row, many times | 47.87 | 1.44 | 0.05 | 34.26 | 9.60 | 18.10 | 6,491 |

The batch peak justifies a single-capture experiment. Grouping by 256 is a diagnostic reference only. It captures the document repeatedly and cannot replace the public batch operation.

In `light1`, the prototype keeps the validated requests, one copy per referenced ID and one style graph. It creates an event on demand and reuses adjacent samples at equal times. Returning to a nonadjacent row can require parsing it again. Across six cases and 96 processes there was no reproducible regression. The 10,000-row median fell from 96.09 to 73.74 ms and P95 from 102.45 to 78.14 ms. The median round differences were −22.73 and −21.97 ms against 2.26 ms. Peak fell from 50.98 to 19.79 MB, with both rounds saving over 31 MB against 126,976 bytes of noise. Median Lua heap was 6,487 KiB on both sides. For 100 rows the median fell from 0.885 to 0.740 ms. Single-row timing and 10,000 times on one row remained unresolved.

Both versions passed ordered errors for invalid rows and source positions, independent returned tables, edits between calls and cancellation. In `once.inc` a test hook changes the last staged dialogue after the first event is prepared. Both later requests still see the previous staged value of 3. A new call sees 9. Cancellation leaves the underlying value at 2. The hook is absent from the timed versions.

### External confirmation

After fixing the Python module search path before any samples were collected, `outer1` recorded 160 fresh processes, 3,360 operations. The host timed a pipe command through the validated result marker without stage timing or allocation overrides. Sampling includes copying the file and restoring IDs. Lua includes garbage collection and validation. These command intervals exclude process startup, actual video decoding and desktop rendering. Compare each row only with its paired control.

| 10,000 rows | Control median (ms) | Candidate median (ms) | P95 decision |
| --- | ---: | ---: | --- |
| 360p equal | 45.88 | 38.43 | Unresolved |
| 360p moved | 46.33 | 38.59 | Lower |
| 1080p equal | 51.92 | 45.31 | Lower |
| 1080p moved | 50.44 | 43.63 | Lower |
| Lua batch | 96.32 | 73.68 | Lower |

All five medians cleared their thresholds. The 100-row Lua median also decreased from 0.950 to 0.861 ms. On one row with 10,000 times the Lua median was unresolved (48.00 and 47.57 ms). Single-request Lua, single-row 360p moved and 100-row 1080p moved showed no reproducible difference. No external first, median, P95 or maximum regressed.

### Isolated regression checks

The combined synchronous lookup, 60 ms publication and request-local sampling build (`gate1`) ran gtest-run with 3,849 passes and the same 17 named skips as suite6. All 13 registered CTests and 27 STC cases passed, including problem and reference navigation, completion, position and border actions. The first clang-tidy invocation failed because the separate Ninja database referenced a missing precompiled header. A second independent Ninja configuration disabled precompiled headers. The inspector, sampling and Lua translation units then completed clang-tidy with no modernize or performance warnings on the changed lines. Other warnings remain in existing code. After restoring the inspector and sampling sources, the Lua-only build (`lua1gate`) passed the same named checks and counts. Reversing its patch restored the four checked source files to the review baseline, ignoring line endings. Rebuild before using the isolated output again. Its last compiled binaries contain the Lua experiment.

### Local evidence and rollback

The local archive is outside version control. The following paths are relative to `build-dir/perf/r1/`. A/A and A/B comparison JSON includes the individual pairs, differences, round means, limits and verdicts. Diagnostic runs retain the first operation, 20 warm values and process summaries. For screen traces use the saved adjacent frames and capture intervals.

| Experiment | Evidence | Decision and rollback |
| --- | --- | --- |
| Refresh attribution | `traceaa-*`, `traceab-*`, `ui1a.patch`, `ui1r2.patch` | Remove diagnostic timing and retain the first nonempty publication. |
| Scan and refresh | `scan1`, `xaa-*`, `xab-*`, `yca-*`, `y30-*`, `y60-*`, `edge1-*` | Keep scan-local values and 60 ms as candidates. Remove `1c.patch` before `1b.patch` or restore `inspector.baseline`. The probe uses `scan.inc` and must share the canonical capture logic before integration. |
| Dependencies and invalidation | `ws1`, `cmd1`, `nav2`, `inc1`, `matrix.log` | Reject both. The alternative dependency loop and private comparison state exist only in the standalone probes. |
| Sampling | `pair2`, `reuse1`, `outer1` | Keep reuse within one request as a candidate. Reverse `gate1.patch` to restore independent workspaces. |
| Editing | `ed1`, `font1` | Attribution only. The normal editor has no added paint flush. |
| Lua | `lua1`, `light1`, `once.log`, `outer1` | Keep single capture as a candidate. Reverse `lua1gate.patch` to restore the full workspace. A production change would need a shared internal capture API in place of the probe copy. |

## Earlier local measurements

- In a Windows RelWithDebInfo test with 10,000 rows and one blur sample per row, median time over five warm runs was 1,053 ms for separate calls, 97 ms for one batch and 95 ms for batches of 256. Process peak working sets were 18.7, 51.3 and 19.4 MB respectively, including the document and results. Each call captures a fresh view. Avoid staging changes between chunks when you need consistent results.

### Input and rendering measurements

The 3.5C Windows x64 RelWithDebInfo comparison used the same STC fixture and machine before and after the change. Each of five trials replaced byte 6 forty times, alternating 7 and 8, then dispatched one idle event at byte 7 and drained pending paints. The inputs were `{\bord8px}A`, 64 copies of `{\bord2\fs32\alpha&H40&}A`, and the short line followed by `{\pos(` and 4,096 digits. Times below are medians with min–max in parentheses. The local probe counted calls and requested bytes through the executable's ordinary C++ operator new. This excludes separate DLL heaps, aligned allocations and native window resources. Paint includes test snapshot capture.

| Input with hints on | Edit before, µs | Edit after, µs | Calls per edit before / after | Bytes before / after | Idle after, ms | Paint after, ms |
|---|---|---|---|---|---|---|
| Short | 19.5 (18.8–55.3) | 22.5 (18.8–32.7) | 30 / 30 | 6,627 / 6,699 | 44.1 (37.7–49.8) | 0.64 (0.60–0.88) |
| Dense | 238.2 (218.9–306.5) | 199.8 (185.1–245.3) | 132 / 132 | 1,575,710 / 1,609,940 | 0.0028 (0.0024–0.0042) | 3.07 (2.84–4.34) |
| Unfinished | 141.0 (121.4–191.6) | 132.3 (126.8–176.3) | 39 / 39 | 24,077 / 24,149 | 48.5 (36.7–53.8) | 1.08 (1.00–1.21) |

With hints off, median edit times were 15.6, 98.3 and 148.1 µs before and 14.4, 74.7 and 117.3 µs after. The two diagnostic popups already cost 44.3 and 48.7 ms on idle before the change. The dense case had no popup. The distributions overlap. No speedup is assumed.

A separate 5,000-row document alternated plain text with `{\rDefault\bord2}abc`. All rows referenced Default. Each trial measured one cold build, three unchanged updates and twenty conversions of indexed IDs to a selection. Median times before and after were 7.74 and 7.77 ms (cold), 3.48 and 3.21 ms (unchanged), 0.69 and 0.67 ms (selection). The respective after ranges were 7.40–8.21, 2.98–4.62 and 0.66–0.75 ms. Allocation counts remained 95,062, 40,062 and 10,002. The editor never performs these document-wide operations on each keystroke.

Three optimized MSVC x64 runs replaced one S03 syntax snapshot among 1,000 in 1.68–2.04 µs per update (24 allocations). Rebuilding all 1,000 took 1.76–1.94 ms (24,000 allocations). These measurements exclude the workspace index. Parsing and evaluating one S03 took 3.95–4.56 µs (39 allocations), up from 2.40–2.85 µs (30 allocations) in the initial subset. These are local measurements of the core, excluding paint and input delivery. The `subs-edit-stc-smoke` target times 200 single-byte replacements in the second position. The initial three runs measured 17–30 µs per replacement with hints off and 34–48 µs with hints on. The control updates indicators synchronously and opens the explanation on idle. These timings exclude idle popup creation and have no universal pass threshold.

For a slow-motion baseline, use the [renderer fixture](ass-renderer-experiments.md#renderer-observations), alignment 7, white `ABC` without outline or shadow and `\move(80,80,84,80,0,1600)`. Sample from 0 through 1600 ms every 40 ms. At each sample compare the coverage mask to an independently specified `\pos` advancing by 0.1 script pixel per step. Compare horizontal coverage centroids relative to the first frame. On libass 0.17.5 all 41 masks matched. Eight of 40 steps had unchanged centroids and the maximum displacement error was 0.10 pixel. A static (80,80) control had zero drift. For five batches of 20 passes through all samples, median warm render-call time including Python FFI was 2.31 µs per moving frame and 2.96 µs per static frame. This excludes compositing and display.

#### STC call tips in the main window

A Windows x64 RelWithDebInfo probe ran the three inputs above in the visible, focused subtitle editor under `--gui-test host`. Each wxWidgets 3.3.1 variant used three fresh processes per input. Each process ran six bursts of 40 replacements, with the caret at byte 7. The first burst measures the first diagnostic in that process. The next five each dismiss the previous tip and create another. No tip was active at the end of a burst before idle. The dense line produced no tip.

The probe posted `WM_CHAR` (`z`) to the editor immediately before calling `UpdateCallTip` from the real idle handler. Queue time ends at entry to `wxEVT_CHAR`. It overlaps idle time and includes dispatch overhead. The character appeared at byte 7 in every trial. This measures a message arriving at the start of the stall, excluding hardware, IME and subsequent paint latency. Times are independent medians in milliseconds before / after the [Windows overlay change](../cmake/vcpkg-ports/wxwidgets/msw-stc-skip-calltip-animation.patch), with 3 first and 15 repeat observations per row type.

| Input | Idle | Input queue | Create window | Position | Show |
|---|---:|---:|---:|---:|---:|
| Short, first | 38.04 / 8.32 | 38.28 / 8.53 | 1.42 / 1.46 | 0.74 / 0.74 | 35.85 / 5.73 |
| Short, repeat | 44.48 / 6.96 | 44.58 / 7.13 | 1.38 / 1.37 | 0.76 / 0.71 | 42.31 / 4.53 |
| Unfinished, first | 49.02 / 8.93 | 49.39 / 9.16 | 1.56 / 1.31 | 1.01 / 0.73 | 45.40 / 6.52 |
| Unfinished, repeat | 45.08 / 6.70 | 45.28 / 6.87 | 1.55 / 1.27 | 0.97 / 0.63 | 41.49 / 4.43 |
| Dense, first | 0.015 / 0.016 | 1.14 / 0.47 | — | — | — |
| Dense, repeat | 0.008 / 0.008 | 0.18 / 0.32 | — | — | — |

Local steady-clock probes bracketed `CreateCallTipWindow`, `SetPositionRelative` and `wCallTip.Show` in `ScintillaBase::CallTipShow`. Across the diagnostic rows and both builds, median time from idle entry through `FormatHints` was 20–55 µs. Inside `CallTipStart`, `font.Create` took 16–72 µs and text layout through the line and height calculations took 65–87 µs. The MSW show path called `AnimateWindow` synchronously with a requested 25 ms blend on every call tip. Using `ShowWindow(SW_SHOWNA)` like other STC popups reduced the observed diagnostic queue range from 33.11–56.80 ms to 5.79–9.77 ms. These are local observations. The [LanguageHints smoke](../tests/smoke/subs_edit_stc_smoke.cpp) checks cancellation and re-entry independently of timing.

### Provider measurements

Three Windows x64 RelWithDebInfo processes used libass 0.17.5 and pinterf 3.2.0.810 in that order. Each provider had already rendered the boundary controls. PlayRes, LayoutRes and frame size were 640 × 360, with WrapStyle 0, scaled borders, matrix None, Arial 32 requested, white fill and black background. Actual face selection and fallback were not traced. Each two-second event was loaded once. Four passes sampled 0 through 1600 ms every 40 ms. The table gives the range of per-process median and nearest-rank p95 times in microseconds over the final 123 draws. Draw time includes provider composition and excludes frame clearing, measurements, CSV writes and display.

| Sample | libass median | libass p95 | CSRI median | CSRI p95 |
|---|---:|---:|---:|---:|
| Moving rectangle | 3.2 | 3.6–7.0 | 3.8–4.4 | 5.7–12.1 |
| Moving ABC | 4.6–5.0 | 5.1–6.5 | 4.2–4.4 | 4.8–11.1 |
| Static ABC | 4.6–4.9 | 6.3–6.9 | 4.0–4.4 | 4.2–14.2 |
| Perspective sign | 16.9–19.0 | 20.7–26.0 | 11.9–13.3 | 13.0–25.8 |
| Mixed directions, combining marks and styles | 40.7–45.5 | 47.1–74.7 | 17.7–18.2 | 18.5–26.1 |
| Ordinary dialogue | 30.7–34.3 | 32.5–53.2 | 10.5–10.8 | 11.4–12.6 |

For the mixed layout, load took 29.8–30.3 µs and the first draw 1.13–1.95 ms on libass. CSRI took 1.11–1.28 ms and 7.85–16.70 ms respectively. Internal shaping, layout and rasterization times were not isolated. The differences between first and repeated calls limit extrapolation to playback.

The horizontal centroid weights each column by the sum of its BGR bytes. For the rectangle and moving ABC, the expected displacement is 0.1 px per step. Both backends ended 4 px from the start with eight unchanged steps out of 40. Maximum absolute displacement errors were 0.0510 and 0.1000 px for libass, 0.1000 and 0.1016 px for CSRI, respectively. The perspective sign had zero unchanged steps on libass and eight on CSRI. Its projected centroid does not follow a linear anchor, so no linear error is reported. The static controls had zero drift. Each provider repeated its mass and centroid measurements across runs. These statistics cannot establish pixel equivalence or legibility. See the [reproduction commands](../tests/README.md#perspective-renderers).
