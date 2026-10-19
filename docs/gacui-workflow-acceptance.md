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
| Persist that visual result, traverse its saved checkpoint, reopen the ASS, continue Unicode editing and save | Acceptance gap closed by this batch | The three persistence cases below extend that same workspace, rather than substituting a separate ordinary-save scene. |
| Consume real dictionaries after the combined workspace Apply/visual/save chain | Remaining acceptance gap | When dictionary editing is available, the combined scene persists a Unicode/token path; otherwise it preserves the baseline. It does not load dictionaries. `gacui_dictionary_preferences_http_smoke` independently covers real old/new spell-check sessions and fixture restart. Join those consumers to a representative workspace chain before claiming combined acceptance. |
| Automatic ASS syntax highlighting in ordinary editing | Missing product capability, not just missing acceptance | `ApplyAssSyntaxStyle` is an explicit-palette adapter. EditorWindow has no ordinary-edit caller; palette/theme policy, option binding and publication triggers remain consumer work. See [ASS style projection](gacui-ass-style-projection.md). |
| Full first-batch visual workflow through the real application entry and process restart | Remaining acceptance boundary | The workspace fixture covers native controls and real media/rendering, not entry argument/profile startup. [Real-entry persistence](gacui-entry-persistence.md) has a separate scope and is not proof of this whole visual chain. |
| Physical multi-monitor DPI, other GPU/driver combinations, other platforms and build capabilities | Unverified configurations | Simulated fractional-DPI tests and one Windows renderer configuration do not establish those environments. |
| Rotation, scaling, vector clip, measurement, motion tracking and text-label drawing | Outside first-batch scope | See [Visual Tools scope](gacui-visual-tools.md). The separate Skia visual-tools implementation remains outside current maintenance; this does not exclude the supported GacUI Drag/rectangular-Clip tools. |

A next acceptance batch can join the existing real dictionary consumer to the
workspace workflow. Automatic highlighting needs a separately scoped product
consumer design and implementation, not an enabled Preferences field or a test
palette presented as a finished feature.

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
runtime runner requires all 49 unique PASS markers in order, including the three
above, followed by `STATUS passed` and a clean process exit.

The generated `artifacts/gacui-workspace-*` directory contains
`workspace-result.txt`, `combined-preferences-visual.tsv`, `combined-visual.ass`
and native `combined-*.bmp` captures, including `visual-saved`,
`saved-checkpoint-undo`, `saved-checkpoint-redo`, `saved-document-reopened`,
`reopened-live-edit`, `reopened-live-undo`, `reopened-live-redo` and
`continued-edit-saved`. Paths and process details in these generated artifacts
are local evidence, not versioned configuration.

This batch validates the successful ASS persistence path. It does not add
combined Save As cancellation, write-failure, external-conflict or
cross-process visual recovery acceptance. Separate editor failure tests remain
relevant but are not promoted to passes for those combinations.
