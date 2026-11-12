# GacUI validation artifact reference index

Checked 2026-10-28 in the current workspace. These references are historical evidence or output locations, not files required to build the application. This inventory covers explicit backtick-delimited paths under `build-gacui-preferences-validation/artifacts/` in `docs`; it does not cover relative paths, constructed paths, other directories, or all files within a referenced directory. Paths containing placeholders are excluded.

A present directory does not establish that every originally referenced file inside it survives. Archive status is based on ZIP central-directory names only; it does not establish integrity or complete restoration. No historical result is reclassified by this inventory.

During an interrupted cleanup, some artifact directories were removed before the inventory was made; the complete deleted list is unknown. A subsequent cleanup removed 30 patches that could not be reverse-applied and 167 successful run directories with no references found within the checked scope. For example, `font-audit-safety/targeted-red.patch` and `four-lines-20261024/a-source.patch` and `a-source-02.patch` are no longer present at their documented artifact locations. Historical claims that these patches remain available must be read with this limitation.

The current-source commits for TOOL-02, TOOL-09, Font Audit and the final integration are in the current branch. This does not prove that every historical source snapshot is identical to current source or that every historical run can be reconstructed. Retain the remaining snapshots and failure records.

Four ordinary karaoke component smoke-run directories were subsequently removed after retaining their test counts, configuration and recorded results in `gacui-karaoke-splitting.md`. Their CTest output files were also removed; historical raw receipts are no longer available from this build tree.

Four ordinary successful search runs were subsequently removed; the corresponding scenario results and summary logs remain in `gacui-search-replace-port.md`. The grouped preflight evidence and recorded failed runs remain.

## Paths currently present

- `build-gacui-preferences-validation/artifacts/detached-lifecycle-component-1.xml` — [gacui-detached-secondary-lifecycle.md](gacui-detached-secondary-lifecycle.md)
- `build-gacui-preferences-validation/artifacts/entry-provider-related-regression.xml` — [gacui-advanced-media-preferences.md](gacui-advanced-media-preferences.md)
- `build-gacui-preferences-validation/artifacts/entry-structural-editing/gacui-entry-persistence-89520c30c9c7491a822fe13fc0d3d060-profile Ω space` — [gacui-structural-editing.md](gacui-structural-editing.md)
- `build-gacui-preferences-validation/artifacts/entry-subtitle-recent` — [gacui-subtitle-recent.md](gacui-subtitle-recent.md)
- `build-gacui-preferences-validation/artifacts/entry-tag-display` — [gacui-grid-tag-display.md](gacui-grid-tag-display.md)
- `build-gacui-preferences-validation/artifacts/entry-text-charset` — [gacui-current-video-intake.md](gacui-current-video-intake.md)
- `build-gacui-preferences-validation/artifacts/entry-timing-draft-integrated/gacui-entry-persistence-2f400c50db4344a083a9e798cb2a8aad-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-tools-workflow` — [gacui-tools-workflow.md](gacui-tools-workflow.md)
- `build-gacui-preferences-validation/artifacts/entry-tools-workflow/gacui-entry-persistence-6b9bde9976ee404b97fc68954e0e3260-profile Ω space` — [gacui-search-replace-port.md](gacui-search-replace-port.md), [gacui-tools-workflow.md](gacui-tools-workflow.md)
- `build-gacui-preferences-validation/artifacts/entry-tools-workflow/gacui-entry-persistence-885379f2ad044e85811517f48abcb792-profile Ω space` — [gacui-tools-workflow.md](gacui-tools-workflow.md)
- `build-gacui-preferences-validation/artifacts/entry-video-insert/gacui-entry-persistence-cbd5430d33c645018ce4583e8eed9e83-profile Ω space` — [gacui-video-time-insertion.md](gacui-video-time-insertion.md)
- `build-gacui-preferences-validation/artifacts/entry-visual-workflow` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-visual-workflow-final/gacui-entry-persistence-01569c0898064f4986f91943319ccb4b-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/file06-components-cycle-4.xml` — [gacui-project-input.md](gacui-project-input.md)
- `build-gacui-preferences-validation/artifacts/file06-postmerge-authorized-1.xml` — [gacui-project-input.md](gacui-project-input.md)
- `build-gacui-preferences-validation/artifacts/file06-postmerge-authorized-2.xml` — [gacui-project-input.md](gacui-project-input.md)
- `build-gacui-preferences-validation/artifacts/file06-project-authorized-2.xml` — [gacui-project-input.md](gacui-project-input.md)
- `build-gacui-preferences-validation/artifacts/file06-project-input/gacui-entry-persistence-11e6419e0763452cbbd1a5811f611aed-profile Ω space` — [gacui-project-input.md](gacui-project-input.md)
- `build-gacui-preferences-validation/artifacts/file06-project-input/gacui-entry-persistence-b69a3ddd90a54a11b76b2a121a43b019-profile Ω space` — [gacui-project-input.md](gacui-project-input.md)
- `build-gacui-preferences-validation/artifacts/font-audit-safety/accepted/gacui-font-audit-http-96131b83a5a04d9b8992f926579871d8` — [gacui-font-audit-native.md](gacui-font-audit-native.md)
- `build-gacui-preferences-validation/artifacts/font-audit-safety/build-cpp.log` — [audio-known-issues.md](audio-known-issues.md)
- `build-gacui-preferences-validation/artifacts/font-audit-safety/final-validation.json` — [gacui-font-audit-native.md](gacui-font-audit-native.md)
- `build-gacui-preferences-validation/artifacts/font-inventory-catalog/final-validation.json` — [gacui-font-usage-inventory.md](gacui-font-usage-inventory.md)
- `build-gacui-preferences-validation/artifacts/four-lines-20261024` — [gacui-merged-daily-close-exit.md](gacui-merged-daily-close-exit.md)
- `build-gacui-preferences-validation/artifacts/gacui-editor-4c5fa84ce64444a4b00816a7ecc66712` — [gacui-ass-input-acceptance.md](gacui-ass-input-acceptance.md)
- `build-gacui-preferences-validation/artifacts/gacui-font-audit-http-4a0630f6489b4265846f64b7663ba990` — [gacui-tools-workflow.md](gacui-tools-workflow.md)
- `build-gacui-preferences-validation/artifacts/gacui-media-commands-2c30d773f0d54358baf1bef44b2b2180` — [gacui-video-canvas-layout.md](gacui-video-canvas-layout.md)
- `build-gacui-preferences-validation/artifacts/gacui-search-replace-full-http-0d8123d09fad40e3b3eb735ba6f53f4f` — [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/gacui-search-replace-grouped-http-1c73ea85325249a985c319b5eef03766` — [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/gacui-search-replace-grouped-http-cef717bb46ff413690d518e587898b1f` — [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/gacui-search-replace-grouped-http-e7199bfff6144a8a8479a9a339a89dfe` — [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/merged-daily-offline-20261024` — [gacui-merged-daily-close-exit.md](gacui-merged-daily-close-exit.md)
- `build-gacui-preferences-validation/artifacts/sole-media-compatibility-1.xml` — [gacui-sole-media-cli.md](gacui-sole-media-cli.md)
- `build-gacui-preferences-validation/artifacts/tool02-tool09` — [gacui-tools-workflow.md](gacui-tools-workflow.md)
- `build-gacui-preferences-validation/artifacts/tool02-tool09-recheck/final-validation.json` — [gacui-tools-workflow.md](gacui-tools-workflow.md)
- `build-gacui-preferences-validation/artifacts/tool02-tool09/baseline-search.log` — [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/tool02-tool09/final-related-gui.xml` — [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/tool02-tool09/final-validation.json` — [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/tool02-tool09/search-corrected.log` — [gacui-search-replace-port.md](gacui-search-replace-port.md), [gacui-search-replace-port.md](gacui-search-replace-port.md)
- `build-gacui-preferences-validation/artifacts/tool02-tool09/search-regressions-first.log` — [gacui-search-replace-port.md](gacui-search-replace-port.md), [gacui-search-replace-port.md](gacui-search-replace-port.md)

## Original path absent; matching entries found in an archive

- `build-gacui-preferences-validation/artifacts/calltips-20261025` — [gacui-ass-calltips.md](gacui-ass-calltips.md), [gacui-ass-calltips.md](gacui-ass-calltips.md); archive: `artifacts/gac-calltips-20261025/evidence.zip` (83 matching entries)
- `build-gacui-preferences-validation/artifacts/entry-calltip-integration/gacui-entry-persistence-131d020b0d2642a6b29825574320cbcd-profile Ω space` — [gacui-ass-calltips.md](gacui-ass-calltips.md); archive: `artifacts/gac-calltips-20261025/evidence.zip` (397 matching entries)
- `build-gacui-preferences-validation/artifacts/entry-calltip-integration/gacui-entry-persistence-ba683a97f7434ece9ad1a7366edcb126-profile Ω space` — [gacui-ass-calltips.md](gacui-ass-calltips.md); archive: `artifacts/gac-calltips-20261025/evidence.zip` (805 matching entries)
- `build-gacui-preferences-validation/artifacts/entry-inline-spelling` — [gacui-inline-spelling.md](gacui-inline-spelling.md); archive: `artifacts/session-closeout-20261025/inline-spelling-evidence.zip` (4351 matching entries)
- `build-gacui-preferences-validation/artifacts/entry-inline-spelling-integration` — [gacui-inline-spelling.md](gacui-inline-spelling.md); archive: `artifacts/session-closeout-20261025/inline-spelling-evidence.zip` (2744 matching entries)
- `build-gacui-preferences-validation/artifacts/entry-inline-thesaurus-integration/gacui-entry-persistence-c2c0a490df014ce28da805f294ef2aae-profile Ω space` — [gacui-inline-thesaurus.md](gacui-inline-thesaurus.md); archive: `artifacts/session-closeout-20261025/inline-thesaurus-evidence.zip` (2518 matching entries)
- `build-gacui-preferences-validation/artifacts/entry-inline-thesaurus/gacui-entry-persistence-fab0444b63754af08f3c77290fc431cb-profile Ω space` — [gacui-inline-thesaurus.md](gacui-inline-thesaurus.md); archive: `artifacts/session-closeout-20261025/inline-thesaurus-evidence.zip` (2331 matching entries)

## Original path absent; no matching entry found in the checked archives

- `build-gacui-preferences-validation/artifacts/edit05` — [gacui-text-sorting.md](gacui-text-sorting.md)
- `build-gacui-preferences-validation/artifacts/editor-theme-restore` — [gacui-editor-theme-gui-acceptance.md](gacui-editor-theme-gui-acceptance.md)
- `build-gacui-preferences-validation/artifacts/entry-cancel-retry-final/gacui-entry-persistence-000a5c00e4864b6c88a95fa64af3b649-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-cancel-retry/gacui-entry-persistence-ee0d7c5c07744118ba38f6e2d37c58ea-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-charset` — [gacui-charset-intake.md](gacui-charset-intake.md)
- `build-gacui-preferences-validation/artifacts/entry-edit08-family/gacui-entry-persistence-3fa24396927b490ab38f44dd1a63eae9-profile Ω space` — [gacui-edit08-family.md](gacui-edit08-family.md)
- `build-gacui-preferences-validation/artifacts/entry-external-conflict-diagnostic/gacui-entry-persistence-30ce716341ae4cf2bf804664faddfa07-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-external-conflict-final/gacui-entry-persistence-132be249e3b841d7a5c150c4acf3d9cf-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-external-conflict-fixture` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-external-conflict-fixture/gacui-entry-persistence-dedae82db9294412a2c2d218f311f165-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-external-conflict-regression/gacui-preferences-http-3653037adcf9436c84e6977edadaf6bd` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-external-conflict/gacui-entry-persistence-cd6e5968f3f64815b92b2401de4772c2-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-final-integration` — [gacui-final-integration.md](gacui-final-integration.md), [gacui-final-integration.md](gacui-final-integration.md)
- `build-gacui-preferences-validation/artifacts/entry-frame-split/gacui-entry-persistence-3ff1b07cdb6042fc89755062294c8af1-profile Ω space` — [gacui-frame-splitting.md](gacui-frame-splitting.md)
- `build-gacui-preferences-validation/artifacts/entry-karaoke-split/gacui-entry-persistence-567dc2e438304838a7fbf232a12bedd0-profile Ω space` — [gacui-karaoke-splitting.md](gacui-karaoke-splitting.md)
- `build-gacui-preferences-validation/artifacts/entry-karaoke-split/gacui-entry-persistence-812e8c2cba1d4efda21a7c2ceb0ff536-profile Ω space` — [gacui-karaoke-splitting.md](gacui-karaoke-splitting.md)
- `build-gacui-preferences-validation/artifacts/entry-matroska` — [gacui-matroska-intake.md](gacui-matroska-intake.md)
- `build-gacui-preferences-validation/artifacts/entry-merged-daily-close-exit/gacui-entry-persistence-0bcfbd803d9145d2aa6ab248023025d2-profile Ω space` — [gacui-merged-daily-close-exit.md](gacui-merged-daily-close-exit.md)
- `build-gacui-preferences-validation/artifacts/entry-observation-workflow/gacui-entry-persistence-ea7b881ea53248a6a7da2e43a28a43fe-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-save-failure-final/gacui-entry-persistence-c75b33f3f7ef4b5ab4a6b1f4a3436b64-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-save-failure-native/gacui-entry-persistence-54c0d64b7302444c9f83f7049b72a01d-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-save-failure-owned/gacui-entry-persistence-63b99bb0bd874859a27d605f3f9841a9-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-save-failure-semantic/gacui-entry-persistence-547bdf44a7df4936a3bd083f98732ad2-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-save-failure/gacui-entry-persistence-a1924c7b6ae1430eab76c96214f128ed-profile Ω space` — [gacui-entry-persistence.md](gacui-entry-persistence.md)
- `build-gacui-preferences-validation/artifacts/entry-selection-navigation` — [gacui-selection-navigation.md](gacui-selection-navigation.md)
- `build-gacui-preferences-validation/artifacts/entry-startup` — [gacui-startup-intake.md](gacui-startup-intake.md)

## Scope of archive and reference checks

Archive matching inspected the central-directory names of `artifacts/gac-calltips-20261025/evidence.zip`, `artifacts/session-closeout-20261025/inline-spelling-evidence.zip`, and `artifacts/session-closeout-20261025/inline-thesaurus-evidence.zip` when present. No archive was extracted or revalidated. Other locations may contain copies; “no matching entry” is limited to these three archives.

The successful-run cleanup checked textual run-ID references in the current artifact tree, documentation and selected test/tool files, plus `build-dir/artifacts` and `artifacts`, excluding files over 20 MiB, unsupported extensions, and inaccessible permission-test directories. Absence of a match is not proof that no external reference exists.
