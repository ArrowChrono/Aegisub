# GacUI cross-batch workflow acceptance

## Classification and scope

This inventory follows the editor-height, ASS style-projection, dictionary,
video-provider and first visual-tools integrations. It describes observable
workflow boundaries, not an option-completion percentage or a new migration plan.
Independent module tests do not establish that their operations compose in one
workspace.

| Boundary | Classification | Evidence or remaining work |
| --- | --- | --- |
| Height, dictionary-path and renderer drafts across Apply, Cancel, reopen and fixture-process restart | Existing acceptance | `run-gacui-preferences-http-smoke.ps1 -VideoRenderer` includes the `VideoRendererCrossPage*` cases. Runtime renderer selection remains construction-time; Apply does not replace an existing surface. |
| Applied Preferences followed by native visual drag, one Undo/Redo, detached Preferences, detached close/reopen and actual video-source reopen | Existing acceptance | The four `WorkspaceAppliedPreferences*` lifecycle cases in `gacui_workspace_smoke` run in the same workspace after `WorkspaceCombinedPreferencesApplyPreservesDraftAndPersistsEditableKeys`. |
| Persist that visual result, traverse its saved checkpoint, reopen the ASS, continue Unicode editing and save | Existing acceptance from `2ebfc39b8` | The three persistence cases below extend that same workspace, rather than substituting a separate ordinary-save scene. |
| Consume real dictionaries across the combined workspace Apply/visual/save/reopen/continued-edit chain | Acceptance gap closed by this batch | The three dictionary cases below use the real toolbar command, unchanged repository Hunspell dictionaries and independent UTF-16 word positions in the same workspace/profile. They do not substitute configuration writes or separate fixture passes for consumption. |
| Preserve metadata drafts when Preferences changes the enabled state of an owner with a live spell checker | Product defect found and fixed by the combined scene | The owner enabled-state callback introduced by `1f481f5e44` reloaded pending metadata from the document. It now refreshes readiness without replacing control values. This is a GacUI integration defect, not a shared Hunspell reload-policy defect. |
| Automatic ASS syntax highlighting in ordinary editing | Missing product capability, not just missing acceptance | `ApplyAssSyntaxStyle` is an explicit-palette adapter. EditorWindow has no ordinary-edit caller; palette/theme policy, option binding and publication triggers remain consumer work. See [ASS style projection](gacui-ass-style-projection.md). |
| Full first-batch visual workflow through the real application entry and process restart | Remaining acceptance boundary | The workspace fixture covers native controls and real media/rendering, not entry argument/profile startup. [Real-entry persistence](gacui-entry-persistence.md) has a separate scope and is not proof of this whole visual chain. |
| Physical multi-monitor DPI, other GPU/driver combinations, other platforms and build capabilities | Unverified configurations | Simulated fractional-DPI tests and one Windows renderer configuration do not establish those environments. |
| Rotation, scaling, vector clip, measurement, motion tracking and text-label drawing | Outside first-batch scope | See [Visual Tools scope](gacui-visual-tools.md). The separate Skia visual-tools implementation remains outside current maintenance; this does not exclude the supported GacUI Drag/rectangular-Clip tools. |

Automatic highlighting still needs a separately scoped product consumer design
and implementation, not an enabled Preferences field or a test palette presented
as a finished feature. Real-entry/process-restart composition remains distinct
from the same-process workspace acceptance below.

## Real dictionary consumers and modal drafts

The workspace opens `combined-input.ass`, retaining the representative visual
line and adding an ASS line break, smaller text, an emoji, accented text and
`wrng typo wrng`. The unchanged old/new repository dictionaries use `en_US` and
disagree only about `wrng`. Uppercase visual fixture words are skipped explicitly.
The same profile contains both directories; Preferences applies the literal
`?user/combined visual dictionaries/字典` path, without normalizing it.

- `WorkspaceCombinedPreferencesPreservesLiveDictionaryEngine`: the real
  spell-check toolbar command opens the old engine before creating the protected
  timing/Actor/invalid-Layer draft. Opening modal Preferences, editing its pages,
  Apply, a subsequent unapplied path/height draft and Cancel must preserve the
  spell-checker window, pending Unicode replacement, current word, language,
  native selection and document history. Native Ignore then reaches `typo` and
  the second `wrng` in that same session: this proves actual old-engine traversal,
  not just an unchanged stale display. The independent UTF-16 selections are
  `[43,47)`, `[48,52)` and `[53,57)`. Closing the session preserves its last
  selection before visual/history/persistence operations continue.
- `WorkspaceAppliedPreferencesSavedVisualReopenUsesNewDictionary`: after the
  native visual gesture, saved-checkpoint Undo/Redo and actual ASS reopen, a new
  spell-check session skips `wrng` and selects `typo` using the applied directory.
  Its expected bookmark accounts independently for the serialized ASCII visual
  prefix, ASS tags and non-BMP text. Cancel preserves that word selection; native
  Ctrl+Home then restores the reopened editing position. Full events, metadata,
  saved bytes, clean history, owner/source identity, configuration and actual
  subtitle pixels are unchanged.
- `WorkspaceAppliedPreferencesContinuedEditUsesNewDictionary`: after Unicode
  body typing, Undo/Redo and normal Save, another new session again consumes the
  applied directory. Its traversal and Cancel preserve the saved transaction and
  disk data; native Ctrl+End restores the exact UTF-16 end bookmark. Continued
  glyphs remain the actually drawn image, not a retained pre-edit frame.

The pre-fix native run failed immediately on opening Preferences: Actor became
empty and invalid Layer `-` became `0`, while time drafts, complete events,
revision/history and the live spell-check session remained intact. The failure
chain was `ShowModal` -> owner `EnabledChanged` -> `RefreshState()` ->
`RefreshMetadata(true)`. The fix passes `false` at that enabled-state boundary;
spell-checker readiness and command/control enablement still refresh. No shared
backend, dictionary data, vendor code or engine-reload contract is changed.

## Persistence workflow

The native `gacui_workspace_smoke` scene first applies Preferences and completes
its existing visual/history/host/source operations, then requires:

- `WorkspaceAppliedPreferencesVisualSaveAsPreservesSourceAndCheckpoint`:
  File / Save As consumes exactly one explicit ASS destination with overwrite
  prompting enabled. An independent `SubtitleDocument` reload compares complete
  event entries, original Info/Styles, empty attachments and the associated video.
  Original input bytes remain unchanged. One native Undo crosses the saved
  checkpoint and becomes dirty; one Redo returns to the clean checkpoint. Neither
  changes disk bytes. Both retain native caret/selection, document bookmarks,
  configuration, owner/source identity and exact expected subtitle pixels.
- `WorkspaceAppliedPreferencesSavedVisualReopenRestoresContentAndPixels`:
  the native Open toolbar route publishes a newly loaded document, full saved
  content, clean history and zero caret/bookmark. The already-owned associated
  video is retained without a reload/discard prompt; its rendered subtitle image
  matches the saved visual result.
- `WorkspaceAppliedPreferencesReopenedVisualEditUndoRedoAndSave`:
  native body typing appends an explicit Greek/non-BMP suffix. One Undo restores
  the saved visual text and clean checkpoint; one Redo restores the complete
  edit. Native collapsed caret and document bookmarks use independent UTF-16
  end-position expectations. Ordinary Save writes to the existing destination
  without another file dialog. Independent reload checks full content and
  metadata; configuration, source identity and the current glyph image survive.

Cleanup explicitly returns to the untouched input and verifies its original
rendered pixels before subsequent independent scenes continue. No existing
scene, timeout, failure guard or expected result is removed.

File-dialog test inputs are resolved from relative fixture resources at runtime,
matching the native Windows selector's full-path result. A relative fake video
path is not interchangeable with the resolved associated-media path for the
workspace's path comparison; prompting in that artificial situation is not
proof of a product save/reopen defect.

## Reproduction and evidence

Build the affected `gacui-workspace-smoke` target in the existing GacUI build,
then run `ctest --test-dir <gacui-build> -C RelWithDebInfo -R
'^gacui_workspace_smoke$' --output-on-failure` from the repository root. The
Hunspell-enabled runtime runner requires all 52 unique PASS markers in order,
including the persistence and dictionary cases above, followed by
`STATUS passed` and a clean process exit. Without Hunspell, the same three
consumer markers must explicitly say `SKIP ... Hunspell unavailable`; the
remaining 49 still run. That reporting branch is not a claimed no-Hunspell
runtime validation.

The current Windows x64 `RelWithDebInfo` run, based on `2ebfc39b8`, completed
all 52 workspace cases with Hunspell enabled and the originally constructed
OpenGL renderer. Related current-source regressions also passed:
`gacui_spell_checker_http_smoke`,
`gacui_dictionary_preferences_http_smoke`,
`gacui_preferences_dictionary_process_e2e`, and all 16 cases from
`run-gacui-preferences-http-smoke.ps1 -VideoRenderer`. The full `test-aegisub`
gate reported 2,867 passed and 22 explicitly skipped of 2,889 discovered tests;
skips cover unavailable xy-VSFilter/AviSynth and platform/backend-specific cases.
These independent regressions supplement, rather than replace, the combined
workspace evidence.

The workspace build has `AEGISUB_GACUI_AUTOMATION_TRIAL=OFF`; HTTP regressions
were rebuilt and run in the existing validation build with that option ON.
An old HTTP project left in the OFF build is not a configured target: invoking
it produced a missing Discord link dependency, not a new source defect. The
validation build retains `AEGISUB_GACUI_LIBPLACEBO_SMOKE=OFF`, so the renderer
regression was invoked directly with the repository runner rather than claimed
as a registered CTest pass. Neither build's options were changed.

The generated `artifacts/gacui-workspace-*` directory contains
`workspace-result.txt`, `combined-preferences-visual.tsv`,
`combined-dictionary.tsv`, `combined-input.ass`, `combined-visual.ass` and native
`combined-*.bmp` captures. The dictionary trace records each word, UTF-16 range,
native window, document revisions, source generation, language and configured
path. Captures include old/new dictionary sessions as well as `visual-saved`,
`saved-checkpoint-undo`, `saved-checkpoint-redo`, `saved-document-reopened`,
`reopened-live-edit`, `reopened-live-undo`, `reopened-live-redo` and
`continued-edit-saved`. Paths and process details in these generated artifacts
are local evidence, not versioned configuration.

This batch validates the successful ASS persistence path. It does not add
combined Save As cancellation, write-failure, external-conflict or
cross-process visual recovery acceptance. Separate editor failure tests remain
relevant but are not promoted to passes for those combinations.
