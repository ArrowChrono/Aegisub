#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Executable,[Parameter(Mandatory)][string]$ArtifactsRoot,[ValidateRange(1024,65535)][int]$Port=8932,[switch]$Worker,[string]$RunDirectory,[switch]$GeneralMru,[switch]$GeneralUndo,[switch]$GeneralSaveUi,[switch]$LiveDebug,[switch]$VisualWorkflow,[switch]$SubtitleProviderWorkflow,[switch]$GridWorkflow,[switch]$GridCost,[switch]$G2Workflow,[switch]$ObservationWorkflow,[switch]$FoldingWorkflow,[switch]$StructuralWorkflow,[switch]$RecombineTimingWorkflow,[switch]$SelectionNavigationWorkflow,[switch]$TagDisplayWorkflow,[switch]$SubtitleRecentWorkflow,[switch]$TtxtWorkflow,[switch]$TxtWorkflow,[switch]$MicrodvdWorkflow,[switch]$MatroskaWorkflow,[switch]$CharsetWorkflow,[switch]$TextCharsetWorkflow,[switch]$File03CompositionWorkflow,[switch]$AutosaveRecoveryWorkflow,[switch]$FileDropWorkflow,[switch]$ProjectInputWorkflow,[switch]$DetachedSecondaryWorkflow,[switch]$SingleDocumentWorkflow,[switch]$SoleMediaWorkflow,[switch]$MatroskaMediaWorkflow,[switch]$StartupWorkflow,[switch]$SortingWorkflow,[switch]$CursorSplitWorkflow,[switch]$FrameSplitWorkflow,[switch]$VideoInsertWorkflow,[switch]$KaraokeSplitWorkflow,[switch]$Edit08FamilyWorkflow,[switch]$ToolsWorkflow,[switch]$FontInventoryWorkflow,[switch]$MainMaximizedWorkflow,[switch]$DailyWorkflow,[switch]$MergedDailyCloseExitWorkflow,[switch]$LanguageSelectionWorkflow,[switch]$IntegratedCommands,[switch]$CalltipWorkflow,[switch]$CalltipIntegration,[switch]$InlineSpellingWorkflow,[switch]$InlineSpellingIntegration,[switch]$InlineThesaurusWorkflow,[switch]$InlineThesaurusIntegration,[switch]$BlockMoveWorkflow,[switch]$BlockMoveIntegration,[switch]$NumericStepWorkflow,[switch]$NumericStepIntegration,[ValidateSet('','settings','underline','composition','recovery','recovery-composition')][string]$EndpointBatch='',[switch]$VideoLeftoversWorkflow,[switch]$Video02Workflow,[switch]$PickerReadinessDiagnostic,[string]$FailureDebugger='',[long]$SupervisorDeadlineTick=0)
$ErrorActionPreference='Stop'
if($EndpointBatch) {
    if($NumericStepWorkflow -or $NumericStepIntegration) {throw 'EndpointBatch owns its numeric helper selection; do not combine workflow selectors.'}
    $NumericStepWorkflow=$true
}
if($GridCost -and !$GridWorkflow){throw 'GridCost requires the grid workflow harness.'}
if($IntegratedCommands -and !$MergedDailyCloseExitWorkflow){throw 'IntegratedCommands requires the merged daily Close/Exit workflow.'}
if($CalltipIntegration -and !$CalltipWorkflow){throw 'CalltipIntegration requires the focused calltip workflow.'}
if($InlineSpellingIntegration -and !$InlineSpellingWorkflow){throw 'InlineSpellingIntegration requires the focused inline spelling workflow.'}
if($InlineThesaurusIntegration -and !$InlineThesaurusWorkflow){throw 'InlineThesaurusIntegration requires the focused inline thesaurus workflow.'}
if($BlockMoveIntegration -and !$BlockMoveWorkflow){throw 'BlockMoveIntegration requires the focused block move workflow.'}
if($NumericStepIntegration -and !$NumericStepWorkflow){throw 'NumericStepIntegration requires the focused numeric-step workflow.'}
if(($CalltipWorkflow -or $InlineSpellingWorkflow -or $InlineThesaurusWorkflow -or $BlockMoveWorkflow -or $NumericStepWorkflow) -and ($FailureDebugger -or $env:AEGISUB_GRID_FAILURE_CDB)){throw 'Inline assistance workflows have no native debugger authorization.'}
if($PickerReadinessDiagnostic -and !$Video02Workflow){throw 'Picker readiness diagnostic requires VIDEO-02 setup.'}
if($Video02Workflow -and $env:AEGISUB_GRID_FAILURE_CDB){throw 'VIDEO-02 requires the explicit failure debugger; its legacy collector is not permitted.'}
$repo=(Get-Location).Path
if(!(Test-Path -LiteralPath 'CMakeLists.txt')) {throw 'Run from the repository root.'}
$executablePath=(Resolve-Path -LiteralPath $Executable).Path
if($FailureDebugger) {$FailureDebugger=(Resolve-Path -LiteralPath $FailureDebugger).Path}
if($FailureDebugger -and $LiveDebug) {throw 'Failure dumps are not supported for the credential-bearing Live Debug scenario.'}
$artifactsPath=[IO.Path]::GetFullPath($ArtifactsRoot,$repo)
$workerTimeout=$(if($StructuralWorkflow -or $RecombineTimingWorkflow -or $SelectionNavigationWorkflow -or $TagDisplayWorkflow -or $SubtitleRecentWorkflow -or $TtxtWorkflow -or $TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow -or $CharsetWorkflow -or $TextCharsetWorkflow -or $File03CompositionWorkflow -or $ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow -or $FileDropWorkflow -or $AutosaveRecoveryWorkflow -or $StartupWorkflow -or $SortingWorkflow -or $CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow -or $ToolsWorkflow -or $FontInventoryWorkflow){600}elseif($GeneralSaveUi -or $LiveDebug){190}elseif($GeneralMru -or $GeneralUndo){110}else{300});$supervisorTimeout=$workerTimeout+10; if($EndpointBatch){$supervisorTimeout=325}
if([int]$Video02Workflow.IsPresent+[int]$VideoLeftoversWorkflow.IsPresent+[int]$GeneralMru.IsPresent+[int]$GeneralUndo.IsPresent+[int]$GeneralSaveUi.IsPresent+[int]$LiveDebug.IsPresent+[int]$VisualWorkflow.IsPresent+[int]$SubtitleProviderWorkflow.IsPresent+[int]$GridWorkflow.IsPresent+[int]$G2Workflow.IsPresent+[int]$ObservationWorkflow.IsPresent+[int]$FoldingWorkflow.IsPresent+[int]$StructuralWorkflow.IsPresent+[int]$RecombineTimingWorkflow.IsPresent+[int]$SelectionNavigationWorkflow.IsPresent+[int]$TagDisplayWorkflow.IsPresent+[int]$SubtitleRecentWorkflow.IsPresent+[int]$TtxtWorkflow.IsPresent+[int]$TxtWorkflow.IsPresent+[int]$MicrodvdWorkflow.IsPresent+[int]$MatroskaWorkflow.IsPresent+[int]$CharsetWorkflow.IsPresent+[int]$TextCharsetWorkflow.IsPresent+[int]$File03CompositionWorkflow.IsPresent+[int]$ProjectInputWorkflow.IsPresent+[int]$DetachedSecondaryWorkflow.IsPresent+[int]$SingleDocumentWorkflow.IsPresent+[int]$SoleMediaWorkflow.IsPresent+[int]$MatroskaMediaWorkflow.IsPresent+[int]$FileDropWorkflow.IsPresent+[int]$AutosaveRecoveryWorkflow.IsPresent+[int]$StartupWorkflow.IsPresent+[int]$SortingWorkflow.IsPresent+[int]$CursorSplitWorkflow.IsPresent+[int]$FrameSplitWorkflow.IsPresent+[int]$VideoInsertWorkflow.IsPresent+[int]$KaraokeSplitWorkflow.IsPresent+[int]$Edit08FamilyWorkflow.IsPresent+[int]$ToolsWorkflow.IsPresent+[int]$FontInventoryWorkflow.IsPresent+[int]$MainMaximizedWorkflow.IsPresent+[int]$DailyWorkflow.IsPresent+[int]$MergedDailyCloseExitWorkflow.IsPresent+[int]$LanguageSelectionWorkflow.IsPresent+[int]$CalltipWorkflow.IsPresent+[int]$InlineSpellingWorkflow.IsPresent+[int]$InlineThesaurusWorkflow.IsPresent+[int]$BlockMoveWorkflow.IsPresent+[int]$NumericStepWorkflow.IsPresent -gt 1) {throw 'Select one bounded entry scenario.'}
if($VideoLeftoversWorkflow) {$workerTimeout=600;$supervisorTimeout=665}
if($Video02Workflow) {$workerTimeout=180;$supervisorTimeout=200}
if($SingleDocumentWorkflow) {$workerTimeout=360;$supervisorTimeout=380}
$textCharsetWorkflowCases=@(
    'EntryTextCharsetFilenameAndDirtyCancelPrecedeAnyCharsetOrTextOptions',
    'EntryTextCharsetTxtCharsetCancelRetainsCompleteDirtyOwnerAndConfiguration',
    'EntryTextCharsetTxtOptionsCancelRetainsOwnerWithoutStartingWorker',
    'EntryTextCharsetCp1252TxtAdoptsFullIndependentLiteralContent',
    'EntryTextCharsetTxtAssSaveCancelAndUtf8SavePreserveOriginalBytes',
    'EntryTextCharsetMicrodvdCharsetAndFpsCancelRetainOwnerAndSnapshots',
    'EntryTextCharsetCp1252MicrodvdAndEmbeddedFpsUseExactIndependentRawTimes',
    'EntryTextCharsetOrdinaryRecentAndStartupDoNotReuseExplicitEncodingAndDefaultsPersist'
)
function Assert-TextCharsetReport($Report,[string]$Directory) {
    foreach($field in 'normal_exit','encoding_configuration_unchanged','text_settings_persisted') {
        if($Report.$field -isnot [bool] -or !$Report.$field){throw ('Text charset report requires typed true '+$field)}
    }
    $routes=@('subtitle/open','grid/selection/anchor','subtitle/open/charset','subtitle/save/as','recent/subtitle/1')
    if($Report.scenario -cne 'real-entry-text-charset' -or $Report.assertions -isnot [array] -or ($Report.assertions -join "`n") -cne ($textCharsetWorkflowCases -join "`n") -or
        $Report.commands -isnot [array] -or ($Report.commands -join ',') -cne ($routes -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count){throw 'Text charset exact case/route/failure inventory differs.'}
    if($Report.launches -isnot [array] -or $Report.launches.Count -ne 2 -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2){throw 'Text charset requires two distinct complete process lifetimes.'}
    for($i=0;$i -lt 2;$i++) {
        $launch=$Report.launches[$i]
        if($launch.phase -cne @('text-charset-first','text-charset-restart')[$i] -or $launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'Text charset launch phase, PID or typed zero exit differs.'}
    }
    $uia=$Report.uia_client
    foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'Text charset UIA completion must be explicitly typed.'}}
    if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
        $uia.requests -isnot [long] -or $uia.requests -ne 4 -or $uia.process_id -isnot [long] -or $uia.process_id -le 0){throw 'Text charset requires one bounded four-request normal UIA client.'}
    if($Report.charset_pickers -isnot [array] -or $Report.charset_pickers.Count -ne 9){throw 'Text charset requires exactly nine explicit filename choices.'}
    for($i=0;$i -lt 9;$i++) {
        $picker=$Report.charset_pickers[$i];$source=if($i -lt 5){'legacy-windows1252.txt'}elseif($i -eq 8){'legacy-windows1252-embedded.sub'}else{'legacy-windows1252-no-header.sub'}
        if($picker.id -cne ('charset-picker-'+($i+1)) -or $picker.process_id -isnot [long] -or $picker.process_id -ne $Report.launches[0].process_id -or
            $picker.title -cne 'Open ASS / SSA / SRT / TXT / MicroDVD subtitles with charset' -or $picker.source -cne $source -or
            $picker.menu -isnot [bool] -or $picker.menu -ne ($i -lt 2) -or $picker.cancel -isnot [bool] -or $picker.cancel -ne ($i -eq 0)){throw 'Text charset picker route, PID, source or typed action differs.'}
    }
    $choiceIds=@('text-charset-cancel','text-options-charset','text-accept-charset','sub-charset-cancel','sub-fps-charset','sub-accept-charset','sub-embedded-charset')
    if($Report.charset_choices -isnot [array] -or ($Report.charset_choices.id -join ',') -cne ($choiceIds -join ',')){throw 'Text charset exact scoped choice inventory differs.'}
    for($i=0;$i -lt 7;$i++) {
        $choice=$Report.charset_choices[$i];$cancelled=$i -in @(0,3);$phase=if($i -lt 3){'TextFrontend'}else{'Worker'}
        if($choice.process_id -isnot [long] -or $choice.process_id -ne $Report.launches[0].process_id -or $choice.window_id -isnot [string] -or !$choice.window_id -or
            $choice.cancel -isnot [bool] -or $choice.cancel -ne $cancelled -or $choice.realized_target_verified -isnot [bool] -or !$choice.realized_target_verified -or
            $choice.pending_phase -cne $phase -or $choice.pending_loading -isnot [bool] -or $choice.pending_loading -ne ($i -ge 3) -or
            ($null -eq $choice.PSObject.Properties['label']) -or ($cancelled -and $null -ne $choice.label) -or (!$cancelled -and $choice.label -cne 'Western (Windows-1252)')){throw 'Text charset choice has wrong owner/loading phase, identity, cancellation or exact realized selection.'}
    }
    $optionsIds=@('text-options-cancel','text-options-accept','text-startup-options')
    if($Report.text_options -isnot [array] -or ($Report.text_options.id -join ',') -cne ($optionsIds -join ',')){throw 'Text charset requires cancelled/accepted/frontend startup TXT options.'}
    for($i=0;$i -lt 3;$i++) {
        $options=$Report.text_options[$i];$processIndex=if($i -eq 2){1}else{0}
        if($options.loading -isnot [bool] -or $options.loading -or $options.process_id -isnot [long] -or $options.process_id -ne $Report.launches[$processIndex].process_id -or
            $options.window_id -isnot [string] -or !$options.window_id){throw 'TXT options must precede the worker on the exact owned process.'}
    }
    $fpsIds=@('sub-fps-cancel','sub-fps-accept','sub-ordinary-fps','sub-recent-fps')
    if($Report.fps_choices -isnot [array] -or ($Report.fps_choices.id -join ',') -cne ($fpsIds -join ',')){throw 'Text charset exact FPS cancellation/accept/Open/Recent inventory differs.'}
    for($i=0;$i -lt 4;$i++) {
        $fps=$Report.fps_choices[$i];$processIndex=if($i -lt 2){0}else{1}
        if($fps.process_id -isnot [long] -or $fps.process_id -ne $Report.launches[$processIndex].process_id -or $fps.window_id -isnot [string] -or !$fps.window_id -or
            $fps.cancel -isnot [bool] -or $fps.cancel -ne ($i -eq 0) -or $null -eq $fps.PSObject.Properties['index'] -or ($i -eq 0 -and $null -ne $fps.index) -or
            ($i -gt 0 -and ($fps.index -isnot [long] -or $fps.index -ne 3))){throw 'Text charset FPS phase, typed action or independent selected rate differs.'}
    }
    if($Report.backup_evidence -isnot [array] -or $Report.backup_evidence.Count -ne 1){throw 'Text charset requires the exact saved-ASS recovery backup receipt.'}
    $backup=$Report.backup_evidence[0]
    if($backup.id -cne 'text-ass-recovery' -or $backup.source -cne 'Text charset saved.ass' -or $backup.backup -cne 'Text charset saved.ORIGINAL.ass' -or
        $backup.bytes_match -isnot [bool] -or !$backup.bytes_match){throw 'Text charset saved-ASS recovery backup bytes/identity differ.'}
    if($Report.startup_inputs -isnot [array] -or $Report.startup_inputs.Count -ne 1){throw 'Text charset requires one ordinary TXT positional restart.'}
    $inputRecord=$Report.startup_inputs[0]
    $spawn=Get-Content (Join-Path $Directory 'spawn-text-charset-restart.json') -Raw|ConvertFrom-Json
    $native=Get-Content (Join-Path $Directory 'startup-text-charset-restart-native.json') -Raw|ConvertFrom-Json
    if($inputRecord.phase -cne 'text-charset-restart' -or $inputRecord.expected_modals -isnot [long] -or $inputRecord.expected_modals -ne 2 -or
        $inputRecord.arguments -isnot [array] -or $inputRecord.arguments.Count -ne 5 -or $inputRecord.arguments[0] -cne '--profile-dir' -or
        $inputRecord.arguments[2] -cne '--automation-port' -or $inputRecord.arguments[3] -cne [string]$Port -or $inputRecord.operand -isnot [string] -or [IO.Path]::GetFileName($inputRecord.operand) -cne 'utf8-bom.txt' -or
        $spawn.process_id -ne $Report.launches[1].process_id -or ($spawn.arguments -join "`n") -cne ($inputRecord.arguments -join "`n") -or $spawn.arguments[-1] -cne $inputRecord.operand -or
        $native.process_id -isnot [long] -or $native.process_id -ne $Report.launches[1].process_id -or $null -eq $native.PSObject.Properties['error'] -or $null -ne $native.error -or
        $native.readiness_timeout_seconds -isnot [long] -or $native.readiness_timeout_seconds -ne 5 -or $native.readiness_elapsed_ms -isnot [long] -or $native.readiness_elapsed_ms -lt 0 -or $native.readiness_elapsed_ms -ge 5000){throw 'Text charset ordinary TXT startup argv, owned process or original deadline differs.'}
    foreach($field in 'expected_load_error','expected_fps_choice','expected_matroska_track'){if($native.$field -isnot [bool] -or $native.$field){throw 'Text charset ordinary TXT startup requested an unrelated pending boundary.'}}
    if($native.expected_text_import -isnot [bool] -or !$native.expected_text_import -or $native.modals -isnot [array] -or $native.modals.Count -ne 2 -or
        @($native.modals.hwnd|Sort-Object -Unique).Count -ne 2 -or $native.owner.Enabled -isnot [bool] -or $native.owner.Enabled -or
        $native.owner.ProcessId -isnot [long] -or $native.owner.ProcessId -ne $Report.launches[1].process_id -or $native.owner.Handle -isnot [long] -or $native.owner.Handle -le 0 -or
        $native.owner.Visible -isnot [bool] -or !$native.owner.Visible -or $native.owner.Class -cne 'VczhWindow' -or $native.owner.Text -cne 'AegisubGac | No document' -or $native.text_import.Text -cne 'Text import options' -or $native.text_import.Class -cne 'VczhWindow' -or
        $native.text_import.ProcessId -isnot [long] -or $native.text_import.ProcessId -ne $Report.launches[1].process_id -or
        $native.text_import.Enabled -isnot [bool] -or !$native.text_import.Enabled -or $native.text_import.Visible -isnot [bool] -or !$native.text_import.Visible -or $native.text_import.Owner -ne $native.owner.Handle){throw 'Text charset startup must stop at owned frontend TXT options over disabled empty owner.'}
    foreach($modal in $native.modals) {
        if($modal.process_id -ne $Report.launches[1].process_id -or $modal.owner -ne $native.owner.Handle -or $modal.seen_closed -isnot [bool] -or !$modal.seen_closed -or
            $modal.hwnd -isnot [long] -or $modal.hwnd -le 0 -or $modal.seen_ms -isnot [long] -or $modal.seen_ms -lt 0 -or $modal.closed_ms -isnot [long] -or $modal.closed_ms -lt $modal.seen_ms){throw 'Text charset startup initialization modal identities/retirement differ.'}
    }
}
$edit08FamilyWorkflowCases=@(
    'EntryEdit08FamilyInitialCompleteAssAllRoutesAndVideoGuards',
    'EntryEdit08FamilyPreserveStartsPersistentUnicodeFragmentChain',
    'EntryEdit08FamilyEstimateRetainsPriorFragmentsAndIndependentByteTiming',
    'EntryEdit08FamilyCursorVideoUsesActualCfrDrawWithoutReplacingEarlierSplits',
    'EntryEdit08FamilyBeforeFrameUsesFreshVfrBoundaryAndPreservesCursorResults',
    'EntryEdit08FamilyAfterFrameContinuesJustCreatedCopyWithDistinctHistory',
    'EntryEdit08FamilyVideoInsertBeforeUsesDrawnStartAndFreshDefaults',
    'EntryEdit08FamilyVideoInsertAfterContinuesFreshLineAndRetainsWholeChain',
    'EntryEdit08FamilyKaraokeCompletesEightRouteSessionWithFreshCommentMetadata',
    'EntryEdit08FamilyNormalSaveAndHistoryRetainAllEightResultsAndFolds',
    'EntryEdit08FamilyChineseRestartReopensEntireCompositionWithCleanHistory',
    'EntryEdit08FamilyChineseKaraokeContinuesSavedCompositionAndHistory',
    'EntryEdit08FamilyChineseVideoInsertUsesNewDrawnSourceAndInheritedStyle',
    'EntryEdit08FamilyFinalNormalSavePreservesContinuationAndBothNormalExits'
)
$karaokeSplitWorkflowCases=@(
    'EntryKaraokeSplitInitialCompleteMultilingualFoldedAssAndCommand',
    'EntryKaraokeSplitPendingMetadataDisablesRouteWithoutImplicitCommit',
    'EntryKaraokeSplitValidAndInvalidTimingDraftsDisableRoute',
    'EntryKaraokeSplitNoTagsSinglePlainMultiwordAndZeroEmptyCreateNoHistory',
    'EntryKaraokeSplitKUpperKKfKoNormalizeTailAndPreserveForeignMetadata',
    'EntryKaraokeSplitExplicitKtPreservesGapBackwardOverlapAndNormalizedLastEnd',
    'EntryKaraokeSplitCommentCropRetainsZeroDurationTextAndEmptyFinalSyllable',
    'EntryKaraokeSplitHiddenFullFoldMixedSelectionStripsBoundariesAndSkipsNoops',
    'EntryKaraokeSplitPartialExpandedFoldBoundaryReplacementRepairsRemainingMarker',
    'EntryKaraokeSplitMixedNoncontiguousSelectionPreservesExpandedInteriorAndSelectsOnlyGenerated',
    'EntryKaraokeSplitNonkaraokeOverridesCommentsDrawingsAndUtf8OffsetsSurvive',
    'EntryKaraokeSplitExplicitTimingAndReplacementHaveSeparateUndoRedo',
    'EntryKaraokeSplitSameSessionSecondReplacementRetainsPriorGeneratedIdentities',
    'EntryKaraokeSplitNormalSaveAndHistoryPreserveCombinedCompleteAssCheckpoint',
    'EntryKaraokeSplitChineseRestartReopensCompleteSourceWithCleanHistory',
    'EntryKaraokeSplitChineseMenuContinuesCommentCropAndUndoRedo',
    'EntryKaraokeSplitAlreadyGeneratedFragmentsCreateNoAdditionalHistory',
    'EntryKaraokeSplitCombinedContinuationNormalSaveAndBothNormalExits'
)
$videoInsertWorkflowCases=@(
    'EntryVideoInsertInitialCompleteAssAndNoVideoGuards',
    'EntryVideoInsertPendingNativeMetadataDisablesBothRoutesWithoutMutation',
    'EntryVideoInsertValidAndInvalidTimingDraftsDisableBothRoutes',
    'EntryVideoInsertCfrFirstFrameBeforeClampsStartButRetainsLegacyDurationEndpoint',
    'EntryVideoInsertCfrInteriorAfterUsesStartBoundaryAndFreshDefaults',
    'EntryVideoInsertCfrLastFrameBeforeCommentCopiesOnlyStyle',
    'EntryVideoInsertHiddenSelectedRangeInsertsOnlyAtActiveSourceAndSelectsFreshRow',
    'EntryVideoInsertVfrBeforeUsesDrawnStartBoundaryAndSeparateTimingHistory',
    'EntryVideoInsertVfrAfterContinuesSameDocumentWithBothFreshIdentities',
    'EntryVideoInsertSameSessionCursorSplitRetainsBothInsertedRowsAndCompleteSource',
    'EntryVideoInsertNormalSaveAndUndoRedoRetainCombinedCompleteAssCheckpoint',
    'EntryVideoInsertChineseRestartReopensCompleteSourceAndCleanHistory',
    'EntryVideoInsertChineseBeforeMenuContinuesSavedSourceAndUndoRedo',
    'EntryVideoInsertChineseAfterMenuRetainsBothContinuedFreshRows',
    'EntryVideoInsertCombinedContinuationNormalSaveAndBothNormalExits'
)
$frameSplitWorkflowCases=@(
    'EntryFrameSplitInitialCompleteAssAndVideoGuards',
    'EntryFrameSplitPendingNativeMetadataDisablesBothRoutes',
    'EntryFrameSplitValidAndInvalidTimingDraftsDisableBothRoutes',
    'EntryFrameSplitBeforeOutsideEarlierPreservesOriginalAndSelectsFrameCopy',
    'EntryFrameSplitAfterLastVideoFramePreservesOriginalAndSelectsFrameCopy',
    'EntryFrameSplitBeforeStartBoundaryPreservesLegacyExtent',
    'EntryFrameSplitAfterStartBoundaryUsesAdjacentBoundary',
    'EntryFrameSplitBeforeInteriorUsesPreviousEndBoundary',
    'EntryFrameSplitAfterInteriorUsesNextStartBoundary',
    'EntryFrameSplitBeforeEndBoundaryUsesAdjacentBoundary',
    'EntryFrameSplitAfterEndBoundaryUsesAdjacentBoundary',
    'EntryFrameSplitBeforeFrameZeroPreservesLegacyClamping',
    'EntryFrameSplitAfterSingleFramePreservesLegacyTiming',
    'EntryFrameSplitHiddenSelectedFoldCopiesMetadataIdsAndCollapse',
    'EntryFrameSplitNoncontiguousRunsSelectOnlyFreshCopiesAndResetBookmark',
    'EntryFrameSplitVfrBeforeUsesLoadedTimecodesAndDrawnFrame',
    'EntryFrameSplitVfrAfterUsesLoadedTimecodesAndDrawnFrame',
    'EntryFrameSplitExplicitTimingAndFrameSplitHaveSeparateUndoRedo',
    'EntryFrameSplitSameSessionCursorSplitPreservesFrameCopyIdentity',
    'EntryFrameSplitSameSessionSortMovesCursorFragmentsByIdentity',
    'EntryFrameSplitSameSessionRecombineRetainsFrameCursorFragmentsAndFolds',
    'EntryFrameSplitSameSessionDirectTimingRetainsCombinedSource',
    'EntryFrameSplitNormalSaveAndUndoRedoRetainCompleteAssCheckpoint',
    'EntryFrameSplitChineseRestartReopensCompleteSourceAndCleanHistory',
    'EntryFrameSplitChineseMenusContinueFrameSplitAndUndoRedo',
    'EntryFrameSplitCombinedContinuationNormalSaveAndBothNormalExits'
)
$cursorSplitWorkflowCases=@(
    'EntryCursorSplitInitialCompleteAssAndVideoPrerequisiteGuards',
    'EntryCursorSplitPreserveSelectionStartUnicodeHiddenRowsIdsAndUndoRedo',
    'EntryCursorSplitPreserveStartBoundaryCreatesEmptyFragmentAndHistory',
    'EntryCursorSplitPreserveEndBoundaryCreatesEmptyFragmentAndHistory',
    'EntryCursorSplitEstimateUsesTrimmedUtf8BytesAndPreservesOriginalSelectionIds',
    'EntryCursorSplitEstimateWhitespaceOnlyRetainsBothOriginalTimes',
    'EntryCursorSplitVideoBeforeStartUsesDrawnIdentityAndEndMidpoint',
    'EntryCursorSplitVideoStartFrameUsesDrawnIdentityAndEndMidpoint',
    'EntryCursorSplitVideoInteriorFrameUsesDrawnIdentityAndEndMidpoint',
    'EntryCursorSplitVideoEndFrameUsesDrawnIdentityAndEndMidpoint',
    'EntryCursorSplitVideoAfterEndUsesDrawnIdentityAndEndMidpoint',
    'EntryCursorSplitPendingNativeMetadataDisablesAllThreeRoutesWithoutDataLoss',
    'EntryCursorSplitValidAndInvalidTimingDraftsDisableAllThreeRoutes',
    'EntryCursorSplitExplicitTimingAndSplitHaveSeparateUndoRedoBoundaries',
    'EntryCursorSplitSameSessionSortMovesFragmentsByIdentityAndHistory',
    'EntryCursorSplitSameSessionRecombinePreservesSplitFragmentsFoldsAndSurvivorId',
    'EntryCursorSplitSameSessionDirectTimingRetainsCombinedSourceAndHistory',
    'EntryCursorSplitNormalSaveAndHistoryRetainCompleteAssCheckpoint',
    'EntryCursorSplitChineseSameProfileRestartReopensCompleteSourceCleanHistory',
    'EntryCursorSplitChineseDefaultMenuContinuesPreserveAndUndoRedo',
    'EntryCursorSplitCombinedContinuationNormalSaveAndBothNormalExits'
)
$sortingWorkflowCases=@(
    'EntrySortingInitialMultilingualFoldedCompleteAss',
    'EntrySortingValidAndInvalidDraftsDisableAllEightRoutesWithoutMutation',
    'EntrySortingTextAllLinesStableIdentitySelectionHistoryAndNoop',
    'EntrySortingStrippedTextAllLinesStableIdentitySelectionHistoryAndNoop',
    'EntrySortingRawLengthAllLinesStableIdentitySelectionHistoryAndNoop',
    'EntrySortingRenderedLengthAllLinesStableIdentitySelectionHistoryAndNoop',
    'EntrySortingTextSelectedBlocksStableIdentitySelectionHistoryAndNoop',
    'EntrySortingStrippedTextSelectedBlocksStableIdentitySelectionHistoryAndNoop',
    'EntrySortingRawLengthSelectedBlocksStableIdentitySelectionHistoryAndNoop',
    'EntrySortingRenderedLengthSelectedBlocksStableIdentitySelectionHistoryAndNoop',
    'EntrySortingExplicitTimingCommitAndSortHaveSeparateUndoBoundaries',
    'EntrySortingNormalSaveAndUndoRedoRespectCompleteAssCheckpoint',
    'EntrySortingChineseSameProfileRestartReopensCompleteSourceWithCleanHistory',
    'EntrySortingChineseDefaultXmlMenuContinuesSelectedBlockSort',
    'EntrySortingAfterRestartContinuesRecombineWithSurvivorIdentityAndHistory',
    'EntrySortingAfterRecombineContinuesNativeDirectTimingAndHistory',
    'EntrySortingCombinedContinuationNormalSaveAndBothNormalExits'
)
$fontInventoryCases=@(
    'EntryFontInventoryChineseEntrypointAndDocumentOwnership',
    'EntryFontInventoryInstalledArialAndAbsentPrivateFontOracle',
    'EntryFontInventoryNativeAddPublishesResolvedGlyphOracle',
    'EntryFontInventoryNativeRemoveRetiresResolvedCatalogSnapshot',
    'EntryFontInventoryClosedAddReopenRefreshesCatalog',
    'EntryFontInventoryClosedRemoveReopenRefreshesCatalog',
    'EntryFontInventoryBusyCatalogMutationRejectsOldJob',
    'EntryFontInventoryChineseCountsReasonsStatusAndTooltip',
    'EntryFontInventoryChineseClipboardAndSelectableSummary',
    'EntryFontInventoryNormalExitChecksPrivateRemovalAndSources'
)
$toolsWorkflowCases=@(
    'EntryToolsInitialCompleteSourceAndRealModelessEntrypoints',
    'EntryToolsDiskInventoryExactOracleAndIndependentOwner',
    'EntryToolsReplaceAllAggregatesEveryOccurrencePerSubtitleRow',
    'EntryToolsUnsavedReplacementPreservesDiskInventoryAndSources',
    'EntryToolsNormalSavePublishesFreshWatcherInventory',
    'EntryToolsReportNavigationAndOwnedClipboardFormats',
    'EntryToolsUndoRestoresOriginalNavigationAndRedoMarksReportStale',
    'EntryToolsDocumentRebindPreservesIndependentInventorySources',
    'EntryToolsUnavailableSourceDisablesOldCopyAndWatcherRecovers',
    'EntryToolsNormalToolCloseReopenAndFirstNormalExit',
    'EntryToolsSameProfileRestartSavedContentCleanHistory',
    'EntryToolsRestartRealFindAllUndoSaveAndBothNormalExits'
)
$startupWorkflowCases=@(
    'EntryStartupCliSyntaxRejectsBeforeProfileOrWindow',
    'EntryStartupRelativeUnicodeAssBeforeOptionsAdoptsCompleteSource',
    'EntryStartupEditTagsTimingSaveRetainsCompleteFoldedAss',
    'EntryStartupTerminatorDashUtf16TtxtAdoptsWithoutPicker',
    'EntryStartupSameProfileRecentReopensSavedAss',
    'EntryStartupMissingFilePrunesOnlyAttemptedMruAndRecoversSrt',
    'EntryStartupMalformedFileRetainsEmptyOwnerAndRecoversAss',
    'EntryStartupRecoveryDirtyCancelAndSaveComposeAcrossFourProcesses'
)
$charsetWorkflowCases=@(
    'EntryCharsetFilePickerCancelRetainsDirtyOwnerAndDoesNotPrompt',
    'EntryCharsetDirtyDecisionCancelPreventsCharsetPrompt',
    'EntryCharsetChoiceCancelRetainsFullDirtyOwnerMruConfiguration',
    'EntryCharsetLegacyAssScrolledChoiceAdoptsFullLiteralContent',
    'EntryCharsetLegacyAssSaveAsCancelAndUtf8SavePreserveSourceBackup',
    'EntryCharsetBomlessUtf16SrtChoiceUsesExactIndependentContent',
    'EntryCharsetSrtSaveAsCancelAndAssSavePreserveSourceBackup',
    'EntryCharsetOrdinaryAutoDetectAndRecentDoNotInheritOverride',
    'EntryCharsetRestartSavedAssEditSaveAndTwoNormalProcessesCompose'
)
$matroskaWorkflowCases=@(
    'EntryMatroskaTrackCancelRetainsFullDirtyOwnerMruAndConfiguration',
    'EntryMatroskaAssTrackAdoptsCompletePrivateMetadataAndExactEvents',
    'EntryMatroskaCancellableAssConversionPreservesSourceAndFullDisk',
    'EntryMatroskaActualRecentRepromptsAndCancelRetainsCompleteOwner',
    'EntryMatroskaRecentUtf8TrackUsesIndependentDefaultsAndExactTimes',
    'EntryMatroskaCompletedImportsRetireProgressAndRestoreNativeOwner',
    'EntryMatroskaStartupTrackCancelRetainsEmptyOwnerAndRecoversAss',
    'EntryMatroskaStartupAcceptedTrackAdoptsCompleteExactSource',
    'EntryMatroskaStartupEditAssSaveAndThreeNormalProcessesCompose'
)
$microdvdWorkflowCases=@(
    'EntryMicrodvdFpsCancelRetainsFullDirtyOwnerMruAndConfiguration',
    'EntryMicrodvdAcceptedPalFullEventsAndEveryRawFrameBoundary',
    'EntryMicrodvdCancellableAssConversionPreservesSourcesAndFullDisk',
    'EntryMicrodvdActualRecentRepromptsAndCancelRetainsCompleteOwner',
    'EntryMicrodvdRecentAlternateFpsChangesEveryIndependentTimestamp',
    'EntryMicrodvdEmbeddedNumericFpsBypassesChoiceAndAdoptsFullSource',
    'EntryMicrodvdStartupFpsCancelRetainsEmptyOwnerMruAndRecoversAss',
    'EntryMicrodvdStartupAcceptedFpsAdoptsEveryExactTimestamp',
    'EntryMicrodvdStartupEditAssSaveAndThreeNormalProcessesCompose'
)
$txtWorkflowCases=@(
    'EntryTxtOptionsCancelRetainsFullDirtyOwnerAndUnacceptedConfiguration',
    'EntryTxtAcceptedActorCarryCommentsBlankUnicodeAndExactOracle',
    'EntryTxtSaveRequiresCancellableAssConversionAndFullDiskOracle',
    'EntryTxtActualRecentRepromptsAndCancelPreservesOwnerAndSettings',
    'EntryTxtRecentAcceptedSettingsChangeIndependentParseAndPersist',
    'EntryTxtRestartStartupCancelRetainsEmptyOwnerMruAndRecoversAss',
    'EntryTxtRestartStartupAcceptUsesPersistedSettingsAndCompleteOracle',
    'EntryTxtStartupEditConversionSaveAndThreeNormalProcessesCompose'
)
$ttxtWorkflowCases=@(
    'EntryTtxtDirtyPickerCancelRetainsCompleteFoldedOwner',
    'EntryTtxtMalformedXmlAndUnknownVersionRetainOwnerAndMru',
    'EntryTtxtLegacy10QuotedLinesAndEmptySamplesAdoptCompleteSource',
    'EntryTtxtModern11Utf16EntitiesAndNewlinesAdoptCompleteSource',
    'EntryTtxtSaveRequiresCancellableAssConversionAndKeepsXmlSources',
    'EntryTtxtRecentDistinguishesOriginalVersionsFromConvertedAss',
    'EntryTtxtSameProfileRestartRecentTagsTimingAndFullAssSaveCompose'
)
$subtitleRecentWorkflowCases=@(
    'EntrySubtitleRecentEmptyWithoutDocumentHasDisabledNativeLeaf',
    'EntrySubtitleRecentOrdinaryOpenPopulatesCompletePersistentNumberedMenu',
    'EntrySubtitleRecentDuplicateBasenamesResolveFullPathsAndPromoteWithoutDuplicates',
    'EntrySubtitleRecentDirtyCancelAndInvalidIndexedKeysRetainCompleteOwnerState',
    'EntrySubtitleRecentSaveAsReordersMruButKeepsCapturedReplacementTarget',
    'EntrySubtitleRecentMissingCandidatePrunesOnlyAttemptedPathAndRetainsDraft',
    'EntrySubtitleRecentParseFailureKeepsCandidateAndCompletePreviousOwner',
    'EntrySubtitleRecentSameProfileRestartIndexedHotkeyTagsAndSaveCompose'
)
$tagDisplayWorkflowCases=@(
    'EntryTagDirectModesWithoutDocumentHaveExclusiveNativeRadioState',
    'EntryTagCompleteMultilingualFoldedSourceUsesLiteralSimplification',
    'EntryTagDirectRepeatCycleAndBodyHotkeyPreserveSelectionCaretAndHistory',
    'EntryTagTimingDraftRemainsOwnedAcrossAllDirectModesAndCycle',
    'EntryTagDisplayPreservesRedoAndComposesWithExplicitTimingUndoRedoSave',
    'EntryTagSameProfileRestartRetainsModeAndReplacementAndContinuesComposition'
)
$selectionNavigationWorkflowCases=@(
    'EntrySelectionInitialCompleteMultilingualAssAndIndependentEmptyState',
    'EntrySelectionRangeBackForwardBranchAndOneShotAnchorDoNotEditContent',
    'EntrySelectionExactNextPreviousAreNoncreatingVisibleNavigation',
    'EntrySelectionPinnedIdentityTracksSortAndContentUndoRedo',
    'EntrySelectionDeletedPinUnavailableRevivesOnUndoAndMissingClearNeverRetargets',
    'EntrySelectionHiddenPinnedTargetRevealsThroughItsActualSelectionOwner',
    'EntrySelectionTimingDraftBlocksNavigationButPinClearPreserveDraftUntilExplicitCommit',
    'EntrySelectionSaveRetainsSessionHistoryAndPinWithoutSerializingNavigation',
    'EntrySelectionSameProfileRestartClearsHistoryAndPinAndContinuesSavedComposition'
)
$recombineTimingWorkflowCases=@(
    'EntryRecombineTimingInitialMultilingualFoldedCompleteSource',
    'EntryRecombineTimingSelectionArityAndInvalidDraftGuards',
    'EntryRecombineTimingNativeUnicodeTextBookmarkUndoRedo',
    'EntryRecombineTimingHiddenSourceRecombinePreservesIdsMetadataFolds',
    'EntryRecombineTimingContinuousStartIncludesHiddenRowsAndHistory',
    'EntryRecombineTimingLeadBothNoncontiguousClampAndHistory',
    'EntryRecombineTimingContinuousEndIncludesHiddenRowsAndHistory',
    'EntryRecombineTimingExplicitDraftCommitHasSeparateCommandUndoBoundary',
    'EntryRecombineTimingPendingDraftCommandCommitsInTwoUndoBoundaries',
    'EntryRecombineTimingSurvivingChangedBodyResetsBookmarkAndUndoRestoresIt',
    'EntryRecombineTimingNoopCreatesNoContentHistory',
    'EntryRecombineTimingNormalSavePreservesCompleteAssCheckpoint',
    'EntryRecombineTimingChineseFreshProcessReopensSavedSourceCleanHistory',
    'EntryRecombineTimingChineseMenusContinueRecombineAndTiming',
    'EntryRecombineTimingReopenedUnicodeUndoRedoSaveAndBothNormalExits'
)
$structuralWorkflowCases=@(
    'EntryStructuralInitialMultilingualFoldedSourceAndCompleteAss',
    'EntryStructuralDefaultSelectAllIncludesHiddenAndOffscreenRowsButPreservesTextInput',
    'EntryStructuralSwapAndJoinArityGuardsUseRealSelection',
    'EntryStructuralNoncontiguousSwapPreservesIdsMetadataFoldingAndUndoRedo',
    'EntryStructuralJoinConcatenatePreservesFirstMetadataAndHistory',
    'EntryStructuralJoinAssLineBreaksPreservesFirstMetadataAndHistory',
    'EntryStructuralJoinKeepFirstPreservesFirstMetadataAndHistory',
    'EntryStructuralJoinKaraokePreservesFirstMetadataAndHistory',
    'EntryStructuralHiddenSourceRangeJoinRepairsFoldBoundariesAndUndoRestoresThem',
    'EntryStructuralUnicodeWhitespaceSplitPreservesTimingMetadataIdsAndFoldProjection',
    'EntryStructuralWhitespaceOnlyAndSingletonSplitCreateNoHistory',
    'EntryStructuralPendingTimingCommitAndJoinHaveDistinctUndoRedoBoundaries',
    'EntryStructuralCombinedNormalSaveRetainsCompleteAssAndSavedCheckpoint',
    'EntryStructuralFreshProcessReopensSavedFoldsMetadataAndCleanHistory',
    'EntryStructuralReopenedUnicodeEditUndoRedoNormalSaveAndBothNormalExits'
)
$foldingWorkflowCases=@(
    'EntryFoldingPersistedSourceDisplayIdentityAndCompleteAss',
    'EntryFoldingNativeNavigationAndHiddenSourceRangeSelection',
    'EntryFoldingCreateToggleExpandCollapseAndHistory',
    'EntryFoldingAllCommandsPreserveCompleteSourceContent',
    'EntryFoldingNativeGutterClickAndUndoRedo',
    'EntryFoldingWholeGroupDuplicatePreservesIndependentMetadata',
    'EntryFoldingWholeGroupMoveAndBoundaryDeleteUndoRedo',
    $(if($env:AEGISUB_GRID_BASELINE -ne '1') {'EntryFoldingHiddenLinePreservesGutterAndManualWidth'}),
    'EntryFoldingHeaderVisibilityPreservesDraftSelectionAndHistory',
    'EntryFoldingNormalSavePreservesCompleteAssAndCheckpoint',
    'EntryFoldingSameProcessReplacementAndReturnRebindCleanly',
    'EntryFoldingFirstProcessNormalExitPersistsVisibility',
    $(if($env:AEGISUB_GRID_BASELINE -ne '1') {'EntryFoldingColumnVisibilityPersistsAcrossRestart'}),
    'EntryFoldingFreshProcessLoadsHiddenGutterAndPersistedGroups',
    'EntryFoldingZeroGroupsRetainColumnsAndNativeInput',
    'EntryFoldingRestartUnicodeUndoRedoSaveAndBothNormalExits'
) | Where-Object { $_ }
$visualWorkflowCases=@(
    'EntryVisualInitialRealSourceAndOldDictionary',
    'EntryVisualPreferencesDraftApplyCancelPreserveOwnerAndSession',
    'EntryVisualOldSessionStillRejectsSecondWordAfterApply',
    'EntryVisualNativeDragCommitsOneUndoRedoWithDrawnPixels',
    'EntryVisualSaveAsEditedCandidateCancelPreservesUnsavedState',
    'EntryVisualCancelledSaveAsContinuedUnicodeUndoRedo',
    'EntryVisualSaveAsWriteFailurePreservesUnsavedStateAndDestination',
    'EntryVisualFailedSaveAsContinuedUnicodeUndoRedo',
    'EntryVisualSaveAsPreservesCompleteAssAndSavedCheckpoint',
    'EntryVisualExternalReloadDeclinedPreservesBothVersions',
    'EntryVisualExternalSaveDeclinedPreservesBothVersions',
    'EntryVisualCloseSaveRechecksExternalFileAndRetainsOwner',
    'EntryVisualConflictCloseCancelContinuedUnicodeUndoRedo',
    'EntryVisualConflictSaveAsRecoversCompleteHistoryAndExternalBytes',
    'EntryVisualPendingTimingDraftDoesNotCommitBeforeClose',
    'EntryVisualCloseSaveWriteFailureRetainsAppliedTimingAndOwner',
    'EntryVisualFailedTimingSaveContinuedUnicodeUndoRedo',
    'EntryVisualTimingSaveRetryPreservesCompleteHistory',
    'EntryVisualFirstProcessExitsWithPersistedProfileAndDocument',
    'EntryVisualFreshProcessConsumesNewRendererAndSavedSource',
    'EntryVisualFreshDictionaryUsesPersistedDirectoryAndUtf16Bookmark',
    'EntryVisualReopenRetainsMediaAndStartsCleanHistory',
    'EntryVisualContinuedUnicodeEditUndoRedoAndSave',
    'EntryVisualBothProcessesExitWithFinalDiskAndProfileIntact'
)
$subtitleProviderWorkflowCases=@(
    'EntryProviderInitialLibassRealSourceAndCleanHistory',
    'EntryProviderPreSwitchNativeDragUnicodeHistoryAndTimingDraft',
    'EntryProviderPendingSelectionPreservesLiveState',
    'EntryProviderCancelPreservesCompleteDocumentConfigAndPixels',
    'EntryProviderApplyCsriDrawsCurrentFrameWithoutReplacingSession',
    'EntryProviderPreSwitchHistorySurvivesRendererReplacement',
    'EntryProviderPostSwitchDragUnicodeUndoRedo',
    'EntryProviderSaveAsPreservesCompleteAssAndSavedCheckpoint',
    'EntryProviderFirstProcessExitsWithProviderAndDocumentIntact',
    'EntryProviderFreshProcessLoadsActualCsriAndCleanHistory',
    'EntryProviderRestartContinuedUnicodeUndoRedoAndSave',
    'EntryProviderBothProcessesExitWithFinalDiskAndProfileIntact'
)
function Clear-LiveDebugProfileToken([string]$Directory) {
    # Also called by the supervisor after a hard timeout, before retaining logs.
    $user=Join-Path $Directory 'profile/user'
    if(!(Test-Path -LiteralPath $user -PathType Container)) {return}
    # agi::io::Save uses config_tmp_<8 lowercase hex digits>.json beside the
    # final file (io.cpp TemporaryPath / fs.cpp UniquePath), with no backup.
    # An interrupted temporary file can be incomplete JSON or incomplete UTF-8.
    # Latin1 round-trips every byte, so redact only the ASCII Token value while
    # preserving unrelated bytes and retaining the temporary-file evidence.
    $token=[regex]::new('(?<prefix>"Token"\s*:\s*)"(?<value>(?:\\[\s\S]|[^"\\])*)(?:"|\\?\z)')
    $unknown=@()
    foreach($file in Get-ChildItem -LiteralPath $user -File | Where-Object {$_.Name -ceq 'config.json' -or $_.Name -cmatch '^config_tmp_[0-9a-f]{8}\.json$'}) {
        if($file.Length -gt 4194304) {$unknown+=$file.Name;continue}
        $raw=[Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($file.FullName))
        $safe=$token.Replace($raw,[Text.RegularExpressions.MatchEvaluator]{param($m) $m.Groups['prefix'].Value+'""'})
        if($safe -cne $raw) {[IO.File]::WriteAllBytes($file.FullName,[Text.Encoding]::Latin1.GetBytes($safe))}
        # A key cut immediately after its colon has no credential bytes yet.
        # Any other non-string Token representation or unknown file structure
        # is a safety failure, not an inferred successful credential cleanup.
        $keys=[regex]::Matches($safe,'"Token"\s*:').Count
        $emptyKeys=[regex]::Matches($safe,'"Token"\s*:\s*""').Count
        $pendingKey=[int]([regex]::IsMatch($safe,'"Token"\s*:\s*\z'))
        if($keys -ne $emptyKeys+$pendingKey -or ($safe.Length -and !$safe.TrimStart().StartsWith('{'))) {$unknown+=$file.Name;continue}
        if($file.Name -ceq 'config.json') {
            try {$null=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($file.FullName)) | ConvertFrom-Json -Depth 100}
            catch {$unknown+=$file.Name}
        }
    }
    if($unknown.Count) {throw ('Live Debug credential cleanup could not verify '+$unknown.Count+' isolated config file(s).')}
}
if(!$Worker) {
    $RunDirectory=Join-Path $artifactsPath ('gacui-entry-persistence-'+[Guid]::NewGuid().ToString('N')+'-profile Ω space')
    foreach($part in @('','profile/user','profile/local','profile/artifacts','os-profile','os-profile/Documents','os-profile/Desktop','os-profile/AppData/Roaming','os-profile/AppData/Local','temp')) {$null=New-Item -ItemType Directory -Path (Join-Path $RunDirectory $part) -Force}
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=Join-Path $PSHOME 'pwsh.exe';$start.WorkingDirectory=$repo
    $start.UseShellExecute=$false;$start.CreateNoWindow=$true;$start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    foreach($arg in @('-NoLogo','-NoProfile','-NonInteractive','-File',$PSCommandPath,'-Executable',$executablePath,'-ArtifactsRoot',$artifactsPath,'-Port',[string]$Port,'-RunDirectory',$RunDirectory,'-Worker')) {$start.ArgumentList.Add($arg)}
    if($FailureDebugger) {$start.ArgumentList.Add('-FailureDebugger');$start.ArgumentList.Add($FailureDebugger)}
    if($VideoLeftoversWorkflow) {$start.ArgumentList.Add('-VideoLeftoversWorkflow')}
    if($Video02Workflow) {$start.ArgumentList.Add('-Video02Workflow')}
    if($PickerReadinessDiagnostic) {$start.ArgumentList.Add('-PickerReadinessDiagnostic')}
    if($GeneralMru) {$start.ArgumentList.Add('-GeneralMru')}
    if($GeneralUndo) {$start.ArgumentList.Add('-GeneralUndo')}
    if($GeneralSaveUi) {$start.ArgumentList.Add('-GeneralSaveUi')}
    if($LiveDebug) {$start.ArgumentList.Add('-LiveDebug')}
    if($VisualWorkflow) {$start.ArgumentList.Add('-VisualWorkflow')}
    if($SubtitleProviderWorkflow) {$start.ArgumentList.Add('-SubtitleProviderWorkflow')}
    if($GridWorkflow) {$start.ArgumentList.Add('-GridWorkflow')}
    if($GridCost) {$start.ArgumentList.Add('-GridCost')}
    if($G2Workflow) {$start.ArgumentList.Add('-G2Workflow')}
    if($ObservationWorkflow) {$start.ArgumentList.Add('-ObservationWorkflow')}
    if($FoldingWorkflow) {$start.ArgumentList.Add('-FoldingWorkflow')}
    if($StructuralWorkflow) {$start.ArgumentList.Add('-StructuralWorkflow')}
    if($RecombineTimingWorkflow) {$start.ArgumentList.Add('-RecombineTimingWorkflow')}
    if($SelectionNavigationWorkflow) {$start.ArgumentList.Add('-SelectionNavigationWorkflow')}
    if($TagDisplayWorkflow) {$start.ArgumentList.Add('-TagDisplayWorkflow')}
    if($SubtitleRecentWorkflow) {$start.ArgumentList.Add('-SubtitleRecentWorkflow')}
    if($TtxtWorkflow) {$start.ArgumentList.Add('-TtxtWorkflow')}
    if($TxtWorkflow) {$start.ArgumentList.Add('-TxtWorkflow')}
    if($MicrodvdWorkflow) {$start.ArgumentList.Add('-MicrodvdWorkflow')}
    if($MatroskaWorkflow) {$start.ArgumentList.Add('-MatroskaWorkflow')}
    if($CharsetWorkflow) {$start.ArgumentList.Add('-CharsetWorkflow')}
    if($TextCharsetWorkflow) {$start.ArgumentList.Add('-TextCharsetWorkflow')}
    if($ProjectInputWorkflow) {$start.ArgumentList.Add('-ProjectInputWorkflow')}
    if($DetachedSecondaryWorkflow) {$start.ArgumentList.Add('-DetachedSecondaryWorkflow')}
    if($SingleDocumentWorkflow) {$start.ArgumentList.Add('-SingleDocumentWorkflow')}
    if($SoleMediaWorkflow) {$start.ArgumentList.Add('-SoleMediaWorkflow')}
    if($MatroskaMediaWorkflow) {$start.ArgumentList.Add('-MatroskaMediaWorkflow')}
    if($FileDropWorkflow) {$start.ArgumentList.Add('-FileDropWorkflow')}

    if($AutosaveRecoveryWorkflow) {$start.ArgumentList.Add('-AutosaveRecoveryWorkflow')}
    if($File03CompositionWorkflow) {$start.ArgumentList.Add('-File03CompositionWorkflow')}
    if($StartupWorkflow) {$start.ArgumentList.Add('-StartupWorkflow')}
    if($SortingWorkflow) {$start.ArgumentList.Add('-SortingWorkflow')}
    if($CursorSplitWorkflow) {$start.ArgumentList.Add('-CursorSplitWorkflow')}
    if($FrameSplitWorkflow) {$start.ArgumentList.Add('-FrameSplitWorkflow')}
    if($VideoInsertWorkflow) {$start.ArgumentList.Add('-VideoInsertWorkflow')}
    if($KaraokeSplitWorkflow) {$start.ArgumentList.Add('-KaraokeSplitWorkflow')}
    if($Edit08FamilyWorkflow) {$start.ArgumentList.Add('-Edit08FamilyWorkflow')}
    if($ToolsWorkflow) {$start.ArgumentList.Add('-ToolsWorkflow')}
    if($FontInventoryWorkflow) {$start.ArgumentList.Add('-FontInventoryWorkflow')}
    if($MainMaximizedWorkflow) {$start.ArgumentList.Add('-MainMaximizedWorkflow')}
    if($DailyWorkflow) {$start.ArgumentList.Add('-DailyWorkflow')}
    if($MergedDailyCloseExitWorkflow) {$start.ArgumentList.Add('-MergedDailyCloseExitWorkflow')}
    if($IntegratedCommands) {$start.ArgumentList.Add('-IntegratedCommands')}
    if($LanguageSelectionWorkflow) {$start.ArgumentList.Add('-LanguageSelectionWorkflow')}
    if($CalltipWorkflow) {$start.ArgumentList.Add('-CalltipWorkflow')}
    if($CalltipIntegration) {$start.ArgumentList.Add('-CalltipIntegration')}
    if($InlineSpellingWorkflow) {$start.ArgumentList.Add('-InlineSpellingWorkflow')}
    if($InlineSpellingIntegration) {$start.ArgumentList.Add('-InlineSpellingIntegration')}
    if($InlineThesaurusWorkflow) {$start.ArgumentList.Add('-InlineThesaurusWorkflow')}
    if($InlineThesaurusIntegration) {$start.ArgumentList.Add('-InlineThesaurusIntegration')}
    if($BlockMoveWorkflow) {$start.ArgumentList.Add('-BlockMoveWorkflow')}
    if($BlockMoveIntegration) {$start.ArgumentList.Add('-BlockMoveIntegration')}
    if($EndpointBatch) {$start.ArgumentList.Add('-EndpointBatch');$start.ArgumentList.Add($EndpointBatch)}
    elseif($NumericStepWorkflow) {$start.ArgumentList.Add('-NumericStepWorkflow')}
    if($NumericStepIntegration) {$start.ArgumentList.Add('-NumericStepIntegration')}
    foreach($name in @('TEMP','TMP')) {$start.Environment[$name]=Join-Path $RunDirectory 'temp'}
    $start.Environment['USERPROFILE']=Join-Path $RunDirectory 'os-profile'
    $start.Environment['APPDATA']=Join-Path $RunDirectory 'os-profile/AppData/Roaming'
    $start.Environment['LOCALAPPDATA']=Join-Path $RunDirectory 'os-profile/AppData/Local'
    $process=[Diagnostics.Process]::new();$process.StartInfo=$start
    $watch=[Diagnostics.Stopwatch]::StartNew();$exit=-1;$timedOut=$false;$started=$false
    try {
        $start.ArgumentList.Add('-SupervisorDeadlineTick');$start.ArgumentList.Add([string]([Environment]::TickCount64+$supervisorTimeout*1000))
        if(!$process.Start()) {throw 'Entry persistence worker did not start.'};$started=$true
        $stdout=$process.StandardOutput.ReadToEndAsync();$stderr=$process.StandardError.ReadToEndAsync()
        if(!$process.WaitForExit($supervisorTimeout*1000)) {$timedOut=$true;$process.Kill($true);if(!$process.WaitForExit(3000)) {throw 'Worker tree exceeded termination deadline.'}}
        $exit=$process.ExitCode
        if(!$stdout.Wait(1000) -or !$stderr.Wait(1000)) {throw 'Worker log collection exceeded deadline.'}
        if($LiveDebug) {Clear-LiveDebugProfileToken $RunDirectory}
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'),$stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'),$stderr.Result)
    } finally {
        if($started -and !$process.HasExited) {$process.Kill($true);$null=$process.WaitForExit(3000)}
        $process.Dispose()
        if($LiveDebug) {Clear-LiveDebugProfileToken $RunDirectory}
        [ordered]@{status=$(if(!$timedOut -and $exit -eq 0){'passed'}else{'failed'});worker_exit_code=$exit;timed_out=$timedOut;timeout_seconds=$supervisorTimeout;request_timeout_seconds=3;elapsed_ms=$watch.ElapsedMilliseconds;isolated_inactive_desktop=$true;global_input=$false;real_clipboard=$false} | ConvertTo-Json | Set-Content (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
    }
    Write-Output ('Entry persistence artifacts: '+[IO.Path]::GetRelativePath($repo,$RunDirectory))
    if($timedOut -or $exit -ne 0) {throw 'Real entry persistence E2E failed; inspect retained result.json and logs.'}
    $report=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
    if($SingleDocumentWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_single_document_combined_http_scenario.ps1')
        Assert-SingleDocumentReport $report $RunDirectory
        return
    }
    if($Video02Workflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_video02_http_scenario.ps1')
        if($PickerReadinessDiagnostic){Assert-PickerReadinessDiagnosticReport $report $RunDirectory;return}
        Assert-Video02Report $report $RunDirectory
    }
    if($VideoLeftoversWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_video_leftovers_http_scenario.ps1')
        Assert-VideoLeftoversReport $report $RunDirectory
    }
    if($report.status -cne 'passed' -or !$report.normal_exit -or $report.launches.Count -ne $(if($LanguageSelectionWorkflow -or $InlineSpellingWorkflow -or $InlineThesaurusWorkflow){3}elseif($MainMaximizedWorkflow){5}elseif($Video02Workflow -or $DetachedSecondaryWorkflow){1}elseif($ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow){3}elseif($CharsetWorkflow -or $TextCharsetWorkflow){2}elseif($File03CompositionWorkflow){3}elseif($StartupWorkflow){4}elseif($TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow){3}elseif($GridWorkflow -or $ObservationWorkflow -or $FontInventoryWorkflow){1}else{2}) -or @($report.launches | Where-Object {$_.exit_code -ne 0}).Count) {throw 'The report lacks the expected completed real entry launches.'}
    if($InlineSpellingWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_inline_spelling_http_scenario.ps1')
        Assert-InlineSpellingReport $report $RunDirectory $InlineSpellingIntegration.IsPresent
    }
    if($InlineThesaurusWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_inline_thesaurus_http_scenario.ps1')
        Assert-InlineThesaurusReport $report $RunDirectory $InlineThesaurusIntegration.IsPresent
    }
    if($BlockMoveWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_block_move_http_scenario.ps1')
        Assert-BlockMoveReport $report $RunDirectory $BlockMoveIntegration.IsPresent
    }
    if($EndpointBatch) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_endpoint_batch_http_scenario.ps1')
        if($EndpointBatch -cin @('recovery','recovery-composition')) {
            . (Join-Path $repo 'tests/smoke/gacui_entry_ass_settings_recovery_http_scenario.ps1')
            Assert-AssSettingsRecoveryReport $report $RunDirectory $EndpointBatch
        } else {Assert-EndpointBatchReport $report $RunDirectory $EndpointBatch}
    } elseif($NumericStepWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_numeric_step_http_scenario.ps1')
        Assert-NumericStepReport $report $RunDirectory $NumericStepIntegration.IsPresent
    }
    if($CalltipWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_calltip_http_scenario.ps1')
        Assert-CalltipReport $report $RunDirectory $CalltipIntegration.IsPresent
    }
    if($LanguageSelectionWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_language_selection_http_scenario.ps1')
        Assert-LanguageReport $report $RunDirectory
    }
    if($DailyWorkflow -or $MergedDailyCloseExitWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_daily_workflow_http_scenario.ps1')
        if($MergedDailyCloseExitWorkflow) {
            . (Join-Path $repo 'tests/smoke/gacui_entry_merged_daily_close_exit_http_scenario.ps1')
            if($IntegratedCommands) {
                . (Join-Path $repo 'tests/smoke/gacui_entry_final_integration_http_scenario.ps1')
                Assert-IntegratedReport $report $RunDirectory
            } else {Assert-MergedDailyReport $report $RunDirectory}
        } else {Assert-DailyReport $report $RunDirectory}
    }
    if($MainMaximizedWorkflow) {
        $expected=@('EntryMainNormalStartupUsesFixedCenteredGeometry','EntryMainNativeCloseRestoresMaximizedOnSameProfileRestart','EntryMainCancelledCloseDoesNotCommitStateEvenOnPreferencesFlush','EntryMainRestoredCloseClearsMaximizedWithoutPersistingGeometry','EntryMainMinimizedCloseRetainsLastMaximizedState','EntryMainMinimizedCloseRetainsLastRestoredState','EntryMainFiveNativeLifetimesPreserveSourceAndExitNormally')
        $phases=@('main-normal','main-maximized','main-restored','main-minimized-maximized','main-minimized-restored')
        if($report.scenario -cne 'real-entry-main-maximized' -or $report.assertions -isnot [array] -or ($report.assertions -join ',') -cne ($expected -join ',') -or
           $report.failures -isnot [array] -or $report.failures.Count -or $report.launches -isnot [array] -or ($report.launches.phase -join ',') -cne ($phases -join ',') -or
           @($report.launches.process_id|Sort-Object -Unique).Count -ne 5){throw 'Main maximized workflow lacks exact cases and distinct native process lifetimes.'}
        foreach($launch in $report.launches){if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'Main maximized workflow exit receipt has invalid typed ownership or result.'}}
    }
    if($G2Workflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_g2_workflow_http_scenario.ps1')
        Assert-G2Report $report $RunDirectory
    }
    if($ObservationWorkflow) {
        $expected=@(
            'EntryObservationFirstPreferencesReadyAcceptsImmediateOk',
            'EntryObservationReopenedPreferencesOkPreservesDirtyDraftHistory',
            'EntryObservationRetainedDeleteRequestPreservesDirtyDraftAndFreshControls',
            'EntryObservationCancelledCloseKeepsHttpAndCompleteEditorState',
            'EntryObservationDirtyDocumentAndOldSnapshot',
            'EntryObservationFontApplyCancelUsesFreshHandoff',
            'EntryObservationRetiredSnapshotAndFreshMailboxStayDistinct',
            'EntryObservationCancelOnlyPreservesDraftAndProfile',
            'EntryObservationContinuedEditUndoRedoSave',
            'EntryObservationNormalExitAndSourcePreservation'
        )
        if($report.scenario -cne 'real-entry-observation-workflow' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($expected -join "`n") -or $report.failures -isnot [array] -or $report.failures.Count -ne 0) {throw 'Observation workflow lacks its exact ordered cases and explicit empty failure inventory.'}
    }
    if($GridCost) {
        if($report.scenario -cne 'real-entry-grid-cost' -or ($report.assertions -join ',') -cne 'EntryGridCost8Rows,EntryGridCost320Rows' -or
            $report.failures.Count -ne 0 -or ($report.grid_cost.rows -join ',') -cne '8,320' -or
            @($report.grid_cost | Where-Object { $_.dpi -le 0 -or !$_.renderer }).Count) {
            throw 'Grid cost comparison requires both documents, native DPI and effective renderer receipts.'
        }
    } elseif($GridWorkflow) {
        $expected=@(
            'EntryGridLongDocumentAndOffscreenMetadata',
            $(if($env:AEGISUB_GRID_BASELINE -ne '1') {'EntryGridContextSelectionDuplicateUndoRedoAndCancel'}),
            'EntryGridLongestDeletionRestoresSelectionAndColumns',
            'EntryGridNavigationAndTextAvoidSizingWork',
            'EntryGridMultirowMetadataCommitsAndUndoRedo',
            'EntryGridNativeManualSplittersPreserveOwnership',
            'EntryGridBoundedResizeRoundTripsPreserveDocument',
            'EntryGridPreferencesFontAndTimeModePreserveManualWidths',
            'EntryGridSaveAsPreservesCompleteAssAndHistory',
            'EntryGridReplacementAndReturnRecomputeAutomaticColumns',
            'EntryGridReopenedUnicodeUndoRedoSaveAndNormalExit'
        ) | Where-Object { $_ }
        if($report.scenario -cne 'real-entry-grid-workflow' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($expected -join "`n") -or $report.failures -isnot [array] -or $report.failures.Count -ne 0) {throw 'Grid workflow lacks its exact ordered cases and explicit empty failure inventory.'}
    }
    if($FontInventoryWorkflow) {
        if($report.scenario -cne 'real-entry-font-inventory' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($fontInventoryCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 1 -or
            $report.launches[0].phase -cne 'font-inventory' -or $report.launches[0].exit_code -isnot [long] -or $report.launches[0].exit_code -ne 0 -or
            $report.launches[0].process_id -isnot [long] -or $report.launches[0].process_id -le 0) {throw 'Font inventory workflow lacks its exact cases, empty failures or owned normal exit.'}
    }
    if($ToolsWorkflow) {
        if($report.scenario -cne 'real-entry-tools-workflow' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($toolsWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id | Sort-Object -Unique).Count -ne 2) {throw 'Tools workflow lacks its exact ordered cases, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('tools-first','tools-second')[$i]) {throw 'Tools workflow exits lack typed process identities, exact phases or integer zero exit codes.'}
        }
    }
    if($Edit08FamilyWorkflow) {
        $expectedCommands=@('edit/line/split/preserve','edit/line/split/estimate','edit/line/split/video','edit/line/split/before','edit/line/split/after','subtitle/insert/before/videotime','subtitle/insert/after/videotime','edit/line/split/by_karaoke')
        if($report.scenario -cne 'real-entry-edit08-family' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($edit08FamilyWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.normal_exit -isnot [bool] -or $report.normal_exit -ne $true -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'EDIT-08 family lacks exact ordered cases, eight composed routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt $edit08FamilyWorkflowCases.Count;$i++) {
            if($report.assertions[$i] -isnot [string] -or $report.assertions[$i] -cne $edit08FamilyWorkflowCases[$i]) {throw 'EDIT-08 family case IDs must be exact ordered report-safe strings.'}
        }
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -isnot [string] -or $launch.phase -cne @('edit08-family-first','edit08-family-second')[$i]) {throw 'EDIT-08 family exits lack exact phases, typed positive process identities or integer zero exit codes.'}
        }
    }
    if($KaraokeSplitWorkflow) {
        if($report.scenario -cne 'real-entry-karaoke-split' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($karaokeSplitWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne 'edit/line/split/by_karaoke' -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Karaoke splitting lacks exact cases, route, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('karaoke-split-first','karaoke-split-second')[$i]) {throw 'Karaoke exits lack exact phases, typed process identities or integer zero exit codes.'}
        }
    }
    if($VideoInsertWorkflow) {
        $expectedCommands=@('subtitle/insert/before/videotime','subtitle/insert/after/videotime','edit/line/split/preserve')
        if($report.scenario -cne 'real-entry-video-insert' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($videoInsertWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Video insertion lacks exact cases, composed routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('video-insert-first','video-insert-second')[$i]) {throw 'Video insertion exits lack exact phases, typed process identities or integer zero exit codes.'}
        }
    }
    if($FrameSplitWorkflow) {
        $expectedCommands=@('edit/line/split/before','edit/line/split/after','edit/line/split/preserve','grid/sort/text_length/selected','edit/line/recombine','time/continuous/start')
        if($report.scenario -cne 'real-entry-frame-split' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($frameSplitWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Frame split workflow lacks exact ordered cases, feature/composition routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('frame-split-first','frame-split-second')[$i]) {throw 'Frame split exits lack exact phases, typed owned process identities or integer zero exit codes.'}
        }
    }
    if($CursorSplitWorkflow) {
        $expectedCommands=@('edit/line/split/preserve','edit/line/split/estimate','edit/line/split/video','grid/sort/text_length/selected','edit/line/recombine','time/continuous/start')
        if($report.scenario -cne 'real-entry-cursor-split' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($cursorSplitWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Cursor split workflow lacks exact ordered cases, all three feature routes and composition routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('cursor-split-first','cursor-split-second')[$i]) {throw 'Cursor split exits lack exact phases, typed owned process identities or integer zero exit codes.'}
        }
    }
    if($SortingWorkflow) {
        $expectedCommands=@('grid/sort/text','grid/sort/text_stripped','grid/sort/text_length','grid/sort/text_stripped_length','grid/sort/text/selected','grid/sort/text_stripped/selected','grid/sort/text_length/selected','grid/sort/text_stripped_length/selected','edit/line/recombine','time/continuous/start')
        if($report.scenario -cne 'real-entry-sorting' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($sortingWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Sorting workflow lacks exact ordered cases, all eight feature routes, continuation routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('sorting-first','sorting-second')[$i]) {throw 'Sorting workflow exits lack exact phases, typed owned identities or integer zero exit codes.'}
        }
    }
    if($StartupWorkflow) {
        $expectedCommands=@('grid/tags/simplify','subtitle/save','recent/subtitle/1','subtitle/open','grid/selection/anchor')
        $phases=@('startup-first','startup-second','startup-missing','startup-malformed')
        if($report.scenario -cne 'real-entry-startup' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($startupWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 4 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 4 -or
            $report.startup_inputs -isnot [array] -or $report.startup_inputs.Count -ne 4) {throw 'Startup workflow lacks exact ordered cases, input routes, empty failures or four owned normal exits.'}
        for($i=0;$i -lt 4;$i++) {
            $launch=$report.launches[$i];$startupInput=$report.startup_inputs[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne $phases[$i] -or $startupInput.phase -cne $phases[$i]) {throw 'Startup exits lack exact phases, typed owned identities or integer zero exit codes.'}
            $spawn=Get-Content (Join-Path $RunDirectory ('spawn-'+$phases[$i]+'.json')) -Raw|ConvertFrom-Json
            $native=Get-Content (Join-Path $RunDirectory ('startup-'+$phases[$i]+'-native.json')) -Raw|ConvertFrom-Json
            $expectedCount=if($i -lt 2){3}else{2}
            if($spawn.process_id -ne $launch.process_id -or ($spawn.arguments -join "`n") -cne ($startupInput.arguments -join "`n") -or
                $native.process_id -ne $launch.process_id -or $native.modals.Count -ne $expectedCount -or
                @($native.modals|Where-Object {!$_.seen_closed}).Count -or $native.error -or
                $native.expected_load_error -isnot [bool] -or $native.expected_load_error -ne ($i -ge 2) -or
                $native.expected_automation_modals -ne $expectedCount -or $native.readiness_timeout_seconds -ne 5) {throw 'Startup input/spawn/readiness identities or exact modal boundaries disagree.'}
        }
        $rejectIds=@('unknown-long','unknown-short','missing-profile','empty-profile','duplicate-profile','missing-port','empty-port','duplicate-port','port-zero','port-overflow','port-partial','later-empty-file','empty-file','dash-file','terminator-later-empty-file')
        if($report.cli_rejections -isnot [array] -or ($report.cli_rejections.id -join ',') -cne ($rejectIds -join ',')){throw 'Startup CLI rejection inventory differs from the exact matrix.'}
        foreach($probe in $report.cli_rejections) {
            foreach($field in 'timed_out','output_drained','profile_created'){if($probe.$field -isnot [bool]){throw 'CLI probe lifecycle lacks typed booleans.'}}
            if($probe.process_id -isnot [long] -or $probe.process_id -le 0 -or $probe.wrapper_process_id -isnot [long] -or $probe.wrapper_process_id -le 0 -or
                $probe.process_id -eq $probe.wrapper_process_id -or $probe.exit_code -isnot [long] -or $probe.exit_code -ne 2 -or
                $probe.wrapper_exit_code -ne 2 -or $probe.timed_out -or !$probe.output_drained -or $probe.profile_created -or
                $probe.window_handles.Count -or $probe.visible_windows -ne 0 -or !$probe.stderr.Contains($probe.expected_message)){throw 'Startup CLI probe failed its owned process, exit, output or pre-profile/UI contract.'}
        }
        $uia=$report.uia_client
        foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'Startup prompt-client lifecycle lacks typed completion fields.'}}
        if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
            $uia.requests -isnot [long] -or $uia.requests -ne 3 -or $uia.process_id -isnot [long] -or $uia.process_id -le 0){throw 'Startup requires one three-request prompt client with a normal bounded zero exit.'}
    }
    if($TextCharsetWorkflow) {Assert-TextCharsetReport $report $RunDirectory}
    if($DetachedSecondaryWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_detached_secondary_http_scenario.ps1')
        Assert-DetachedSecondaryReport $report $RunDirectory
    }
    if($MatroskaMediaWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_folding_workflow_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_entry_sole_media_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_entry_matroska_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_entry_matroska_media_http_scenario.ps1')
        Assert-MatroskaMediaReport $report $RunDirectory
    }
    if($SoleMediaWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_sole_media_http_scenario.ps1')
        Assert-SoleMediaReport $report $RunDirectory
    }
    if($ProjectInputWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_project_input_http_scenario.ps1')
        Assert-ProjectInputReport $report $RunDirectory
    }
    if($FileDropWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_file_drop_http_scenario.ps1')
        Assert-FileDropReport $report $RunDirectory
    }
    if($AutosaveRecoveryWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_autosave_recovery_http_scenario.ps1')
        Assert-RecoveryReport $report $RunDirectory
    }
    if($File03CompositionWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_file03_composition_http_scenario.ps1')
        Assert-File03CompositionReport $report $RunDirectory $Port
    }
    if($CharsetWorkflow) {
        $expectedCommands=@('subtitle/open','grid/selection/anchor','subtitle/open/charset','subtitle/save/as','recent/subtitle/1','subtitle/save')
        $phases=@('charset-first','charset-restart')
        if($report.scenario -cne 'real-entry-charset' -or $report.normal_exit -isnot [bool] -or !$report.normal_exit -or
            $report.assertions -isnot [array] -or ($report.assertions -join "`n") -cne ($charsetWorkflowCases -join "`n") -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.failures -isnot [array] -or $report.failures.Count -or $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2 -or $report.encoding_configuration_unchanged -isnot [bool] -or !$report.encoding_configuration_unchanged){throw 'Charset requires exact cases/routes, typed unchanged encoding configuration and two distinct complete normal launches.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.phase -cne $phases[$i] -or $launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'Charset launch phase, owned PID or typed zero exit differs.'}
        }
        if($report.startup_inputs -isnot [array] -or $report.startup_inputs.Count -ne 1){throw 'Charset restart requires one ordinary saved-ASS positional input, not a startup charset override.'}
        $startupInput=$report.startup_inputs[0];$restartPid=$report.launches[1].process_id
        $spawn=Get-Content (Join-Path $RunDirectory 'spawn-charset-restart.json') -Raw|ConvertFrom-Json
        $native=Get-Content (Join-Path $RunDirectory 'startup-charset-restart-native.json') -Raw|ConvertFrom-Json
        if($startupInput.phase -cne 'charset-restart' -or $startupInput.expected_modals -isnot [long] -or $startupInput.expected_modals -ne 3 -or
            $startupInput.operand -isnot [string] -or [IO.Path]::GetFileName($startupInput.operand) -cne 'Charset legacy saved.ass' -or
            $startupInput.arguments -isnot [array] -or $startupInput.arguments.Count -ne 5 -or $startupInput.arguments[0] -cne '--profile-dir' -or !$startupInput.arguments[1] -or
            $startupInput.arguments[2] -cne '--automation-port' -or $startupInput.arguments[3] -cne '9034' -or $startupInput.arguments[4] -cne $startupInput.operand -or
            $spawn.process_id -isnot [long] -or $spawn.process_id -ne $restartPid -or $spawn.arguments -isnot [array] -or ($spawn.arguments -join "`n") -cne ($startupInput.arguments -join "`n") -or
            $native.process_id -isnot [long] -or $native.process_id -ne $restartPid -or $null -eq $native.PSObject.Properties['error'] -or $null -ne $native.error -or
            $native.readiness_timeout_seconds -isnot [long] -or $native.readiness_timeout_seconds -ne 5 -or $native.readiness_elapsed_ms -isnot [long] -or $native.readiness_elapsed_ms -lt 0 -or $native.readiness_elapsed_ms -ge 5000 -or
            $native.modals -isnot [array] -or $native.modals.Count -ne 3 -or @($native.modals.hwnd|Sort-Object -Unique).Count -ne 3){throw 'Charset ordinary saved-ASS restart arguments or original bounded native readiness differ.'}
        foreach($field in 'expected_load_error','expected_text_import','expected_fps_choice','expected_matroska_track') {
            if($native.$field -isnot [bool] -or $native.$field){throw 'Charset restart must not request a pending load-error or import-options boundary.'}
        }
        $owner=$native.owner
        if($owner.Handle -isnot [long] -or $owner.Handle -le 0 -or $owner.ProcessId -isnot [long] -or $owner.ProcessId -ne $restartPid -or
            $owner.Enabled -isnot [bool] -or !$owner.Enabled -or $owner.Visible -isnot [bool] -or !$owner.Visible -or $owner.Class -cne 'VczhWindow' -or $owner.Text -cne 'AegisubGac | Charset legacy saved.ass'){throw 'Charset restart did not restore its exact enabled ordinary saved-ASS native owner.'}
        foreach($modal in $native.modals) {
            if($modal.hwnd -isnot [long] -or $modal.hwnd -le 0 -or $modal.hwnd -eq $owner.Handle -or $modal.owner -isnot [long] -or $modal.owner -ne $owner.Handle -or
                $modal.process_id -isnot [long] -or $modal.process_id -ne $restartPid -or $modal.seen_closed -isnot [bool] -or !$modal.seen_closed -or
                $modal.seen_ms -isnot [long] -or $modal.seen_ms -lt 0 -or $modal.closed_ms -isnot [long] -or $modal.closed_ms -lt $modal.seen_ms){throw 'Charset ordinary restart init-modal identity or retirement differs.'}
        }
        $uia=$report.uia_client
        foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'Charset dirty-prompt client completion fields must be explicitly typed.'}}
        if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
            $uia.requests -isnot [long] -or $uia.requests -ne 3 -or $uia.process_id -isnot [long] -or $uia.process_id -le 0){throw 'Charset requires one bounded normal three-request dirty-prompt client.'}
        if($report.charset_pickers -isnot [array] -or $report.charset_pickers.Count -ne 5){throw 'Charset requires exactly five explicit filename chooser requests.'}
        for($i=0;$i -lt 5;$i++) {
            $picker=$report.charset_pickers[$i];$source=if($i -eq 4){'forced 日本語 Ω.srt'}else{'legacy café €.ass'}
            if($picker.id -cne ('charset-picker-'+($i+1)) -or $picker.process_id -isnot [long] -or $picker.process_id -ne $report.launches[0].process_id -or
                $picker.title -cne 'Open ASS / SSA / SRT / TXT / MicroDVD subtitles with charset' -or $picker.source -cne $source -or
                $picker.menu -isnot [bool] -or $picker.menu -ne ($i -lt 2) -or $picker.cancel -isnot [bool] -or $picker.cancel -ne ($i -eq 0)){throw 'Charset filename picker route, exact restricted title, source or typed cancellation differs.'}
        }
        if($report.charset_choices -isnot [array] -or ($report.charset_choices.id -join ',') -cne 'charset-cancel,charset-ass,charset-srt'){throw 'Charset requires exact cancelled/ASS/SRT option requests.'}
        for($i=0;$i -lt 3;$i++) {
            $choice=$report.charset_choices[$i];$label=@($null,'Western (Windows-1252)','Unicode (UTF-16LE)')[$i]
            if($choice.process_id -isnot [long] -or $choice.process_id -ne $report.launches[0].process_id -or $choice.window_id -isnot [string] -or !$choice.window_id -or
                $choice.cancel -isnot [bool] -or $choice.cancel -ne ($i -eq 0) -or $null -eq $choice.PSObject.Properties['label'] -or $choice.label -cne $label -or
                $choice.realized_target_verified -isnot [bool] -or !$choice.realized_target_verified){throw 'Charset scoped choice must retain exact typed cancellation, actual modal identity, realized target proof and selected label.'}
        }
        $sources=@('legacy café €.ass','forced 日本語 Ω.srt','automatic café 😀.srt','Charset legacy saved.ass')
        if($report.backup_evidence -isnot [array] -or ($report.backup_evidence.id -join ',') -cne 'legacy-ass,forced-srt,ordinary-bom,restart-saved-ass'){throw 'Charset requires all default-enabled exact-byte source backup boundaries.'}
        for($i=0;$i -lt 4;$i++) {
            $evidence=$report.backup_evidence[$i];$expected=[IO.Path]::GetFileNameWithoutExtension($sources[$i])+'.ORIGINAL'+[IO.Path]::GetExtension($sources[$i])
            if($evidence.source -cne $sources[$i] -or $evidence.backup -cne $expected -or $evidence.bytes_match -isnot [bool] -or !$evidence.bytes_match){throw 'Charset original source backup inventory or exact-byte preservation proof differs.'}
        }
    }
    if($MatroskaWorkflow) {
        $expectedCommands=@('subtitle/open','grid/selection/anchor','subtitle/save','recent/subtitle/1')
        $phases=@('matroska-first','matroska-startup-cancel','matroska-startup-accept')
        if($report.normal_exit -isnot [bool] -or !$report.normal_exit -or $report.scenario -cne 'real-entry-matroska' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($matroskaWorkflowCases -join "`n") -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 3 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or
            $report.startup_inputs -isnot [array] -or $report.startup_inputs.Count -ne 2){throw 'Matroska requires exact ordered cases, routes, empty failures and three distinct owned normal exits.'}
        for($i=0;$i -lt 3;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or $launch.phase -cne $phases[$i]){throw 'Matroska launch phase, typed process identity or normal exit differs.'}
            if($i -eq 0){continue}
            $startupInput=$report.startup_inputs[$i-1]
            $spawn=Get-Content (Join-Path $RunDirectory ('spawn-'+$phases[$i]+'.json')) -Raw|ConvertFrom-Json
            $native=Get-Content (Join-Path $RunDirectory ('startup-'+$phases[$i]+'-native.json')) -Raw|ConvertFrom-Json
            if($startupInput.phase -cne $phases[$i] -or $startupInput.expected_modals -isnot [long] -or $startupInput.expected_modals -ne 2 -or
                $startupInput.operand -isnot [string] -or [IO.Path]::GetFileName($startupInput.operand) -cne 'container 日本語 Ω.mkv' -or
                $startupInput.arguments -isnot [array] -or $startupInput.arguments.Count -ne 5 -or
                $startupInput.arguments[0] -cne '--profile-dir' -or !$startupInput.arguments[1] -or
                $startupInput.arguments[2] -cne '--automation-port' -or $startupInput.arguments[3] -cne '9033' -or
                $spawn.arguments -isnot [array] -or $spawn.process_id -isnot [long] -or $spawn.process_id -ne $launch.process_id -or
                ($spawn.arguments -join "`n") -cne ($startupInput.arguments -join "`n") -or $spawn.arguments[-1] -cne $startupInput.operand -or
                $native.process_id -isnot [long] -or $native.process_id -ne $launch.process_id -or
                $null -eq $native.PSObject.Properties['error'] -or $null -ne $native.error -or
                $native.readiness_timeout_seconds -isnot [long] -or $native.readiness_timeout_seconds -ne 5 -or
                $native.readiness_elapsed_ms -isnot [long] -or $native.readiness_elapsed_ms -lt 0 -or $native.readiness_elapsed_ms -ge 5000 -or
                $native.expected_matroska_track -isnot [bool] -or !$native.expected_matroska_track -or $native.expected_fps_choice -isnot [bool] -or $native.expected_fps_choice -or
                $native.expected_load_error -isnot [bool] -or $native.expected_load_error -or $native.expected_text_import -isnot [bool] -or $native.expected_text_import -or
                $native.modals -isnot [array] -or $native.modals.Count -ne 2 -or @($native.modals.hwnd|Sort-Object -Unique).Count -ne 2 -or
                $native.owner.Enabled -isnot [bool] -or $native.owner.Enabled -or $native.owner.Visible -isnot [bool] -or !$native.owner.Visible -or
                $native.owner.ProcessId -isnot [long] -or $native.owner.ProcessId -ne $launch.process_id -or $native.owner.Handle -isnot [long] -or $native.owner.Handle -le 0 -or $native.owner.Class -cne 'VczhWindow' -or
                $native.owner.Text -cne 'AegisubGac | No document' -or $native.matroska_track.Text -cne 'Multiple subtitle tracks found' -or $native.matroska_track.Class -cne 'VczhWindow' -or
                $native.matroska_track.Enabled -isnot [bool] -or !$native.matroska_track.Enabled -or $native.matroska_track.Visible -isnot [bool] -or !$native.matroska_track.Visible -or
                $native.matroska_track.ProcessId -isnot [long] -or $native.matroska_track.ProcessId -ne $launch.process_id -or $native.matroska_track.Handle -isnot [long] -or $native.matroska_track.Handle -le 0 -or
                $native.matroska_track.Handle -eq $native.owner.Handle -or $native.matroska_track.Owner -isnot [long] -or $native.matroska_track.Owner -ne $native.owner.Handle){throw 'Matroska positional startup did not stop at exactly two retired init modals and owned enabled options over disabled No document.'}
            foreach($modal in $native.modals) {
                if($modal.hwnd -isnot [long] -or $modal.hwnd -le 0 -or $modal.hwnd -eq $native.owner.Handle -or $modal.hwnd -eq $native.matroska_track.Handle -or
                    $modal.process_id -isnot [long] -or $modal.process_id -ne $launch.process_id -or $modal.owner -isnot [long] -or $modal.owner -ne $native.owner.Handle -or $modal.seen_closed -isnot [bool] -or !$modal.seen_closed -or $modal.seen_ms -isnot [long] -or $modal.seen_ms -lt 0 -or $modal.closed_ms -isnot [long] -or $modal.closed_ms -lt $modal.seen_ms){throw 'Matroska startup init-modal retirement or identity differs.'}
            }
        }
        $uia=$report.uia_client
        foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'Matroska prompt-client completion must be typed.'}}
        if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
            $uia.requests -isnot [long] -or $uia.requests -ne 2 -or $uia.process_id -isnot [long] -or $uia.process_id -le 0){throw 'Matroska requires one bounded two-request native dirty-prompt client with normal zero exit.'}
        $jobIds=@('matroska-ass-open','matroska-utf8-recent','matroska-utf8-startup')
        if($report.progress_jobs -isnot [array] -or ($report.progress_jobs.id -join ',') -cne ($jobIds -join ',')){throw 'Matroska requires exact ordered accepted-import progress boundaries.'}
        for($i=0;$i -lt $jobIds.Count;$i++) {
            $job=$report.progress_jobs[$i];$expectedPid=$report.launches[$(if($i -eq 2){2}else{0})].process_id
            foreach($field in 'observed_progress_controls','normal_adoption','no_pending_progress'){if($job.$field -isnot [bool]){throw 'Matroska import boundary booleans must be explicitly typed.'}}
            if($job.process_id -isnot [long] -or $job.process_id -ne $expectedPid -or !$job.normal_adoption -or !$job.no_pending_progress -or
                $job.source -cne 'container 日本語 Ω.mkv' -or $job.progress_windows -isnot [array] -or $job.observed_progress_controls -ne ($job.progress_windows.Count -gt 0)){throw 'Matroska completed-import identity or honest optional progress observation differs.'}
            foreach($window in $job.progress_windows) {
                if($window.window_id -isnot [string] -or !$window.window_id -or $window.process_id -isnot [long] -or $window.process_id -ne $expectedPid -or
                    $window.controls_sequence -isnot [long] -or $window.controls_sequence -le 0){throw 'Observed Matroska progress Controls lack their actual process/sequence/window identity.'}
                foreach($edge in 'x1','y1','x2','y2'){if($window.bounds.$edge -isnot [long]){throw 'Observed Matroska progress bounds must be explicitly typed.'}}
                if($window.bounds.x2 -le $window.bounds.x1 -or $window.bounds.y2 -le $window.bounds.y1){throw 'Observed Matroska progress Controls must have a positive actual allocation.'}
            }
        }
    }
    if($MicrodvdWorkflow) {
        $expectedCommands=@('subtitle/open','grid/selection/anchor','subtitle/save','recent/subtitle/1')
        $phases=@('microdvd-first','microdvd-startup-cancel','microdvd-startup-accept')
        if($report.normal_exit -isnot [bool] -or !$report.normal_exit -or $report.scenario -cne 'real-entry-microdvd' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($microdvdWorkflowCases -join "`n") -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 3 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or
            $report.startup_inputs -isnot [array] -or $report.startup_inputs.Count -ne 2){throw 'MicroDVD requires exact ordered cases, routes, empty failures and three distinct owned normal exits.'}
        for($i=0;$i -lt 3;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or $launch.phase -cne $phases[$i]){throw 'MicroDVD launch phase, typed process identity or normal exit differs.'}
            if($i -eq 0){continue}
            $startupInput=$report.startup_inputs[$i-1]
            $spawn=Get-Content (Join-Path $RunDirectory ('spawn-'+$phases[$i]+'.json')) -Raw|ConvertFrom-Json
            $native=Get-Content (Join-Path $RunDirectory ('startup-'+$phases[$i]+'-native.json')) -Raw|ConvertFrom-Json
            if($startupInput.phase -cne $phases[$i] -or $startupInput.expected_modals -ne 2 -or $spawn.process_id -ne $launch.process_id -or
                ($spawn.arguments -join "`n") -cne ($startupInput.arguments -join "`n") -or $spawn.arguments[-1] -cne $startupInput.operand -or
                $native.process_id -isnot [long] -or $native.process_id -ne $launch.process_id -or $native.error -or
                $native.readiness_timeout_seconds -isnot [long] -or $native.readiness_timeout_seconds -ne 5 -or
                $native.readiness_elapsed_ms -isnot [long] -or $native.readiness_elapsed_ms -lt 0 -or $native.readiness_elapsed_ms -ge 5000 -or
                $native.expected_fps_choice -isnot [bool] -or !$native.expected_fps_choice -or
                $native.expected_load_error -isnot [bool] -or $native.expected_load_error -or $native.expected_text_import -isnot [bool] -or $native.expected_text_import -or
                $native.modals -isnot [array] -or $native.modals.Count -ne 2 -or @($native.modals.hwnd|Sort-Object -Unique).Count -ne 2 -or
                $native.owner.Enabled -isnot [bool] -or $native.owner.Enabled -or $native.owner.Visible -isnot [bool] -or !$native.owner.Visible -or
                $native.owner.ProcessId -ne $launch.process_id -or $native.owner.Handle -isnot [long] -or $native.owner.Handle -le 0 -or $native.owner.Class -cne 'VczhWindow' -or
                $native.owner.Text -cne 'AegisubGac | No document' -or $native.fps_choice.Text -cne 'FPS' -or $native.fps_choice.Class -cne 'VczhWindow' -or
                $native.fps_choice.Enabled -isnot [bool] -or !$native.fps_choice.Enabled -or $native.fps_choice.Visible -isnot [bool] -or !$native.fps_choice.Visible -or
                $native.fps_choice.ProcessId -ne $launch.process_id -or $native.fps_choice.Handle -isnot [long] -or $native.fps_choice.Handle -le 0 -or
                $native.fps_choice.Handle -eq $native.owner.Handle -or $native.fps_choice.Owner -ne $native.owner.Handle){throw 'MicroDVD positional startup did not stop at exactly two retired init modals and owned enabled options over disabled No document.'}
            foreach($modal in $native.modals) {
                if($modal.process_id -ne $launch.process_id -or $modal.owner -ne $native.owner.Handle -or $modal.seen_closed -isnot [bool] -or !$modal.seen_closed -or $modal.closed_ms -lt $modal.seen_ms){throw 'MicroDVD startup init-modal retirement or identity differs.'}
            }
        }
        $uia=$report.uia_client
        foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'MicroDVD prompt-client completion must be typed.'}}
        if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
            $uia.requests -isnot [long] -or $uia.requests -ne 2 -or $uia.process_id -isnot [long] -or $uia.process_id -le 0){throw 'MicroDVD requires one bounded two-request native dirty-prompt client with normal zero exit.'}
    }
    if($TxtWorkflow) {
        $expectedCommands=@('subtitle/open','grid/selection/anchor','subtitle/save','recent/subtitle/1')
        $phases=@('txt-first','txt-startup-cancel','txt-startup-accept')
        if($report.scenario -cne 'real-entry-txt' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($txtWorkflowCases -join "`n") -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 3 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or
            $report.startup_inputs -isnot [array] -or $report.startup_inputs.Count -ne 2){throw 'TXT requires exact ordered cases, routes, empty failures and three distinct owned normal exits.'}
        for($i=0;$i -lt 3;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or $launch.phase -cne $phases[$i]){throw 'TXT launch phase, typed process identity or normal exit differs.'}
            if($i -eq 0){continue}
            $startupInput=$report.startup_inputs[$i-1]
            $spawn=Get-Content (Join-Path $RunDirectory ('spawn-'+$phases[$i]+'.json')) -Raw|ConvertFrom-Json
            $native=Get-Content (Join-Path $RunDirectory ('startup-'+$phases[$i]+'-native.json')) -Raw|ConvertFrom-Json
            if($startupInput.phase -cne $phases[$i] -or $startupInput.expected_modals -ne 2 -or $spawn.process_id -ne $launch.process_id -or
                ($spawn.arguments -join "`n") -cne ($startupInput.arguments -join "`n") -or $spawn.arguments[-1] -cne $startupInput.operand -or
                $native.process_id -ne $launch.process_id -or $native.error -or $native.readiness_timeout_seconds -ne 5 -or $native.readiness_elapsed_ms -ge 5000 -or
                $native.expected_text_import -isnot [bool] -or !$native.expected_text_import -or $native.expected_load_error -or
                $native.modals.Count -ne 2 -or @($native.modals.hwnd|Sort-Object -Unique).Count -ne 2 -or $native.owner.Enabled -or
                $native.owner.Text -cne 'AegisubGac | No document' -or $native.text_import.Text -cne 'Text import options' -or
                $native.text_import.Class -cne 'VczhWindow' -or !$native.text_import.Enabled -or $native.text_import.Owner -ne $native.owner.Handle){throw 'TXT positional startup did not stop at exactly two retired init modals and owned enabled options over disabled No document.'}
            foreach($modal in $native.modals) {
                if($modal.process_id -ne $launch.process_id -or $modal.owner -ne $native.owner.Handle -or $modal.seen_closed -isnot [bool] -or !$modal.seen_closed -or $modal.closed_ms -lt $modal.seen_ms){throw 'TXT startup init-modal retirement or identity differs.'}
            }
        }
        $uia=$report.uia_client
        foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'TXT prompt-client completion must be typed.'}}
        if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
            $uia.requests -isnot [long] -or $uia.requests -ne 2 -or $uia.process_id -isnot [long] -or $uia.process_id -le 0){throw 'TXT requires one bounded two-request native dirty-prompt client with normal zero exit.'}
    }
    if($TtxtWorkflow) {
        $expectedCommands=@('subtitle/open','grid/selection/anchor','subtitle/save','recent/subtitle/1','recent/subtitle/2','grid/tags/simplify')
        if($report.scenario -cne 'real-entry-ttxt' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($ttxtWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'TTXT workflow lacks exact ordered cases, input routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('ttxt-first','ttxt-second')[$i]) {throw 'TTXT workflow exits lack exact phases, owned identities or integer zero exit codes.'}
        }
        $uia=$report.uia_client
        foreach($field in 'normal_exit','aborted','timed_out','output_drained') {
            if($uia.$field -isnot [bool]) {throw 'TTXT prompt-client lifecycle lacks typed completion fields.'}
        }
        if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or
            $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or $uia.requests -isnot [long] -or $uia.requests -ne 6 -or
            $uia.process_id -isnot [long] -or $uia.process_id -le 0) {throw 'TTXT requires one six-request prompt client with a normal bounded zero exit.'}
    }
    if($SubtitleRecentWorkflow) {
        $expectedCommands=@('subtitle/open','recent/subtitle/3','recent/subtitle/0','grid/selection/anchor','recent/subtitle/1','subtitle/new','grid/tags/simplify','subtitle/save')
        if($report.scenario -cne 'real-entry-subtitle-recent' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($subtitleRecentWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Subtitle Recent workflow lacks exact ordered cases, command routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('recent-first','recent-second')[$i]) {throw 'Subtitle Recent workflow exits lack exact phases, owned identities or integer zero exit codes.'}
        }
        $uia=$report.uia_client
        foreach($field in 'normal_exit','aborted','timed_out','output_drained') {
            if($uia.$field -isnot [bool]) {throw 'Subtitle Recent prompt-client lifecycle lacks typed completion fields.'}
        }
        if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or
            $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or $uia.requests -isnot [long] -or $uia.requests -ne 9 -or
            $uia.process_id -isnot [long] -or $uia.process_id -le 0) {throw 'Subtitle Recent requires one nine-request prompt client with a normal bounded zero exit.'}
    }
    if($TagDisplayWorkflow) {
        $expectedCommands=@('grid/tags/hide','grid/tags/show','grid/tags/simplify','grid/tag/cycle_hiding')
        if($report.scenario -cne 'real-entry-tag-display' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($tagDisplayWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Tag workflow lacks exact ordered cases, direct and cycle input routes, empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('tag-first','tag-second')[$i]) {throw 'Tag workflow exits lack exact phases, owned identities or integer zero exit codes.'}
        }
    }
    if($SelectionNavigationWorkflow) {
        $expectedCommands=@('grid/selection/anchor','grid/selection/back','grid/selection/forward','grid/line/prev','grid/line/next','grid/sort/start')
        if($report.scenario -cne 'real-entry-selection-navigation' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($selectionNavigationWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Selection navigation workflow lacks exact ordered cases, five real menu routes, explicit empty failures or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('selection-first','selection-second')[$i]) {throw 'Selection navigation exits lack exact phases, owned process identities or integer zero exit codes.'}
        }
    }
    if($RecombineTimingWorkflow) {
        $expectedCommands=@('audio/open/blank','edit/line/recombine','time/continuous/start','time/lead/both','time/continuous/end')
        if($report.scenario -cne 'real-entry-recombine-timing' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($recombineTimingWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Recombine/timing workflow lacks exact ordered cases, four feature menu routes and the audio prerequisite, empty failures or two normal owned exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('recombine-timing-first','recombine-timing-second')[$i]) {throw 'Recombine/timing exits lack exact phases and typed owned process identities or zero exit codes.'}
        }
    }
    if($StructuralWorkflow) {
        $expectedCommands=@('subtitle/select/all','grid/swap','edit/line/join/concatenate','edit/line/join/with_line_breaks','edit/line/join/keep_first','edit/line/join/as_karaoke','edit/line/split/by_whitespace')
        if($report.scenario -cne 'real-entry-structural-editing' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($structuralWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            $report.commands -isnot [array] -or ($report.commands -join ',') -cne ($expectedCommands -join ',') -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            @($report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Structural workflow lacks its exact cases, seven default menu routes, explicit empty failure inventory or two owned normal exits.'}
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i]
            if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -cne @('structural-first','structural-second')[$i]) {throw 'Structural workflow normal exits lack exact phases and explicit typed process and exit identities.'}
        }
    }
    if($FoldingWorkflow) {
        if($report.scenario -cne 'real-entry-folding-workflow' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($foldingWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            @($report.launches.process_id | Sort-Object -Unique).Count -ne 2 -or
            $report.normal_exit -isnot [bool] -or $report.normal_exit -ne $true -or
            $report.launches -isnot [array] -or $report.launches.Count -ne 2 -or
            $report.fold_commands -isnot [array] -or ($report.fold_commands -join ',') -cne 'create,toggle,expand,collapse,clear,expand/all,collapse/all,clear/all') {throw 'Folding workflow lacks its exact cases, eight routed commands, explicit failure inventory or two normal process exits.'}
        for($i=0;$i -lt $foldingWorkflowCases.Count;$i++) {
            if($report.assertions[$i] -isnot [string] -or $report.assertions[$i] -cne $foldingWorkflowCases[$i]) {throw 'Folding case IDs must be exact, ordered report-safe strings.'}
        }
        for($i=0;$i -lt 2;$i++) {
            $launch=$report.launches[$i];$expectedPhase=@('folding-first','folding-second')[$i]
            if($null -eq $launch.PSObject.Properties['process_id'] -or $launch.process_id -isnot [long] -or $launch.process_id -le 0 -or
                $null -eq $launch.PSObject.Properties['exit_code'] -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
                $launch.phase -isnot [string] -or $launch.phase -cne $expectedPhase) {throw 'Folding launch report requires typed owned process IDs, exact phases and explicit integer zero exit codes.'}
        }
    }
    if($VisualWorkflow) {
        if($report.scenario -cne 'real-entry-visual-workflow' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($visualWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            @($report.launches.process_id | Sort-Object -Unique).Count -ne 2) {throw 'Combined entry report lacks its exact ordered cases and two distinct successful processes.'}
    }
    if($SubtitleProviderWorkflow) {
        if($report.scenario -cne 'real-entry-subtitle-provider-workflow' -or $report.assertions -isnot [array] -or
            ($report.assertions -join "`n") -cne ($subtitleProviderWorkflowCases -join "`n") -or
            $report.failures -isnot [array] -or $report.failures.Count -ne 0 -or
            @($report.launches.process_id | Sort-Object -Unique).Count -ne 2 -or
            $report.csri_provider -cnotmatch '^CSRI/.+') {throw 'Provider workflow lacks its exact ordered cases, actual CSRI identity or two distinct successful processes.'}
    }
    if($LiveDebug) {
        $expected=@(
            'EntryLiveDebugPortBoundariesAndInvalidPartitionsPreserveForeignOptions',
            'EntryLiveDebugAutoPortAcceptsCorrectTokenAndRejectsWrongToken',
            'EntryLiveDebugApplyDoesNotRestartOrRetokenActiveListener',
            'EntryLiveDebugDisableReenableAdoptsNewPortAndToken',
            'EntryLiveDebugCancelDiscardsPendingPortTokenAndDisabledAuthentication',
            'EntryLiveDebugAuthenticatedLuaStopsResumesAndPublishesRealEdit',
            'EntryLiveDebugBusyPortReportsOwnedBoundedFailureWithoutEnabling',
            'EntryLiveDebugOkPersistsAuthenticatedConfiguration',
            'EntryLiveDebugFreshProcessReadsOkPortTokenAndRetainsAuthentication',
            'EntryLiveDebugRestoreNoPreservesAndYesPersistsSecureDefaultsWithoutRestart'
        )
        if($null -eq $report.PSObject.Properties['assertions'] -or $report.assertions -isnot [array] -or $report.assertions.Count -ne $expected.Count) {throw 'Live Debug report lacks its exact complete assertion inventory.'}
        for($i=0;$i -lt $expected.Count;$i++) {if($report.assertions[$i] -isnot [string] -or $report.assertions[$i] -cne $expected[$i]) {throw 'Live Debug assertion inventory differs from the exact ordered case IDs.'}}
        if($null -eq $report.PSObject.Properties['failures'] -or $report.failures -isnot [array] -or $report.failures.Count -ne 0) {throw 'Live Debug report lacks an explicitly empty failures array.'}
        if($null -eq $report.PSObject.Properties['credential_safety'] -or $report.credential_safety -isnot [pscustomobject]) {throw 'Live Debug report lacks its typed credential-safety record.'}
        $safety=$report.credential_safety
        foreach($field in @('profile_token_scrubbed_after_process_disposal','io_payloads_retained','dap_payloads_retained')) {
            if($null -eq $safety.PSObject.Properties[$field] -or $safety.$field -isnot [bool] -or $safety.$field -cne ($field -ceq 'profile_token_scrubbed_after_process_disposal')) {throw ('Live Debug credential-safety boolean missing or incorrect: '+$field)}
        }
        if($null -eq $safety.PSObject.Properties['retained_raw_secret_file_count'] -or $safety.retained_raw_secret_file_count -isnot [long] -or $safety.retained_raw_secret_file_count -ne 0) {throw 'Live Debug report lacks an integer zero raw-secret file count.'}
    }
    return
}
$outputPath=[IO.Path]::GetFullPath($RunDirectory,$repo)
if($EndpointBatch){$endpointRunWatch=[Diagnostics.Stopwatch]::StartNew()}
if($VideoLeftoversWorkflow){$videoRunWatch=[Diagnostics.Stopwatch]::StartNew()}
if($Video02Workflow){$video02RunWatch=[Diagnostics.Stopwatch]::StartNew()}
if($SupervisorDeadlineTick -le 0) {$SupervisorDeadlineTick=[Environment]::TickCount64+$supervisorTimeout*1000}
if(!$outputPath.StartsWith($artifactsPath.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) {throw 'Worker artifacts escaped their requested root.'}
$definitions=[regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'tools/gui-resize-probe.ps1')),"(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if($definitions.Count -ne 1) {throw 'Private desktop helper definition is ambiguous.'}
$code=$definitions[0].Groups['code'].Value
$guard=@'
    public long ValidateOwnedWindow(long handleValue) {
        IntPtr handle=new IntPtr(handleValue);
        uint processId;
        uint threadId=GetWindowThreadProcessId(handle,out processId);
        if(threadId==0 || processId!=Process.Id) throw new InvalidOperationException("Window is not owned by the entry process");
        bool found=false;
        EnumWindowProc callback=(window,arg)=>{if(window==handle) found=true; return 1;};
        if(EnumDesktopWindows(desktop,callback,IntPtr.Zero)==0) throw new Win32Exception(Marshal.GetLastWin32Error());
        GC.KeepAlive(callback);
        uint finalPid;
        if(!found || IsWindowVisible(handle)==0 || GetWindowThreadProcessId(handle,out finalPid)!=threadId || finalPid!=processId) throw new InvalidOperationException("Owned window visibility, desktop or identity changed");
        return handleValue;
    }
    public long ValidateEntryWindow(string opaqueWindowId) {
        if(!ulong.TryParse(opaqueWindowId,out var opaqueId) || opaqueId==0) throw new InvalidOperationException("Invalid opaque native control-tree ID");
        if(MainWindow==IntPtr.Zero && !FindMainWindow()) throw new InvalidOperationException("Owned entry window was not found");
        return ValidateOwnedWindow(MainWindow.ToInt64());
    }
    public double PingOwnedWindow(long handleValue) {
        var window=new IntPtr(ValidateOwnedWindow(handleValue));
        var elapsed=Stopwatch.StartNew();
        UIntPtr result;
        if(SendMessageTimeoutW(window,0,UIntPtr.Zero,IntPtr.Zero,0x22,2000,out result)==IntPtr.Zero)
            throw new TimeoutException("Owned entry window did not respond within two seconds");
        return elapsed.Elapsed.TotalMilliseconds;
    }
    public void CloseOwnedWindow(long handleValue) {
        long handle=ValidateOwnedWindow(handleValue);
        if(PostMessageW(new IntPtr(handle),0x10,UIntPtr.Zero,IntPtr.Zero)==0) throw new Win32Exception(Marshal.GetLastWin32Error());
    }
    [DllImport("user32.dll", ExactSpelling=true)]
    static extern int IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll", ExactSpelling=true)]
    static extern IntPtr GetThreadDpiAwarenessContext();
    [DllImport("user32.dll", ExactSpelling=true)]
    static extern IntPtr GetWindowDpiAwarenessContext(IntPtr window);
    [DllImport("user32.dll", ExactSpelling=true)]
    static extern int GetAwarenessFromDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll", ExactSpelling=true)]
    [return:MarshalAs(UnmanagedType.Bool)]
    static extern bool AreDpiAwarenessContextsEqual(IntPtr first,IntPtr second);
    public sealed class EntryMiddleReceipt {
        public long Handle, DeadlineTick, StartedTick, FinishedTick, LParam;
        public int ProcessId, LogicalX, LogicalY, DeviceX, DeviceY, DeliveredX, DeliveredY;
        public uint Dpi, ThreadId, DownMessage=0x207, UpMessage=0x208, DownFlags=0x10, UpFlags=0;
        public bool? DownPosted, UpPosted;
        public int? DownError, UpError;
        public string Phase="created", PrimaryError, RestoreError;
        public long? DpiContextBefore, DpiContextTarget, DpiContextEffective, DpiContextRestoreToken, DpiContextRestored;
        public int? DpiAwarenessBefore, DpiAwarenessEffective, DpiAwarenessRestored;
        public bool? DpiContextMatchesTarget, DpiContextRestoredMatchesBefore;
    }
    public void PostEntryMiddlePair(long handleValue, int x, int y, uint expectedDpi, long deadlineTick, EntryMiddleReceipt receipt) {
        receipt.Handle=handleValue;receipt.ProcessId=Process.Id;receipt.DeadlineTick=deadlineTick;
        receipt.StartedTick=Environment.TickCount64;receipt.LogicalX=x;receipt.LogicalY=y;
        IntPtr previousContext=IntPtr.Zero;
        Exception primaryFailure=null;
        try {
            var handle=new IntPtr(ValidateOwnedWindow(handleValue));
            var before=GetThreadDpiAwarenessContext();
            receipt.DpiContextBefore=before.ToInt64();receipt.DpiAwarenessBefore=GetAwarenessFromDpiAwarenessContext(before);
            var targetContext=GetWindowDpiAwarenessContext(handle);receipt.DpiContextTarget=targetContext.ToInt64();
            if(!AreDpiAwarenessContextsEqual(targetContext,new IntPtr(-4)))
                throw new InvalidOperationException("Middle pair requires its owned target to be per-monitor-v2 aware");
            previousContext=SetThreadDpiAwarenessContext(targetContext);
            if(previousContext==IntPtr.Zero) throw new InvalidOperationException("Could not enter the owned target DPI context");
            receipt.DpiContextRestoreToken=previousContext.ToInt64();
            var effective=GetThreadDpiAwarenessContext();
            receipt.DpiContextEffective=effective.ToInt64();receipt.DpiAwarenessEffective=GetAwarenessFromDpiAwarenessContext(effective);
            receipt.DpiContextMatchesTarget=AreDpiAwarenessContextsEqual(effective,targetContext);
            if(receipt.DpiContextMatchesTarget!=true) throw new InvalidOperationException("Middle pair caller DPI context does not match its owned target");
            uint pid;receipt.ThreadId=GetWindowThreadProcessId(handle,out pid);
            receipt.Dpi=OwnedWindowDpi(handleValue);
            var client=OwnedClientBounds(handleValue);
            if(handle!=MainWindow || pid!=Process.Id || receipt.ThreadId==0 || IsWindowEnabled(handle)==0 || receipt.Dpi!=expectedDpi || x<0 || y<0)
                throw new InvalidOperationException("Middle pair lacks its original enabled main HWND, PID or DPI");
            receipt.DeviceX=checked((int)((long)x*receipt.Dpi/96));receipt.DeviceY=checked((int)((long)y*receipt.Dpi/96));
            receipt.DeliveredX=checked((int)((long)receipt.DeviceX*96/receipt.Dpi));receipt.DeliveredY=checked((int)((long)receipt.DeviceY*96/receipt.Dpi));
            if(receipt.DeviceX>=client.Right || receipt.DeviceY>=client.Bottom || receipt.DeviceX>32767 || receipt.DeviceY>32767)
                throw new InvalidOperationException("Middle pair escapes the current native client or signed coordinate encoding");
            receipt.LParam=(receipt.DeviceY<<16)|receipt.DeviceX;
            for(int i=0;i<2;i++) {
                if(Environment.TickCount64>=deadlineTick) throw new TimeoutException("Middle pair exceeded the original scenario deadline");
                ValidateOwnedWindow(handleValue);uint currentPid;
                var current=OwnedClientBounds(handleValue);
                if(GetWindowThreadProcessId(handle,out currentPid)!=receipt.ThreadId || currentPid!=pid || IsWindowEnabled(handle)==0 || OwnedWindowDpi(handleValue)!=receipt.Dpi || current.Right!=client.Right || current.Bottom!=client.Bottom)
                    throw new InvalidOperationException("Middle pair owner or native allocation changed between messages");
                if(!AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(handle),targetContext) || !AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(),targetContext))
                    throw new InvalidOperationException("Middle pair target or caller DPI context changed between messages");
                receipt.Phase=i==0?"posting-down":"posting-up";
                int posted=PostMessageW(handle,i==0?receipt.DownMessage:receipt.UpMessage,new UIntPtr(i==0?receipt.DownFlags:receipt.UpFlags),new IntPtr(receipt.LParam));
                int error=posted==0?Marshal.GetLastWin32Error():0;
                if(i==0){receipt.DownPosted=posted!=0;receipt.DownError=error;}else{receipt.UpPosted=posted!=0;receipt.UpError=error;}
                if(posted==0) throw new Win32Exception(error);
            }
            receipt.Phase="pair-posted";
        } catch(Exception error) {primaryFailure=error;receipt.PrimaryError=error.ToString();throw;}
        finally {
            try {
                if(previousContext!=IntPtr.Zero) {
                    if(SetThreadDpiAwarenessContext(previousContext)==IntPtr.Zero) throw new InvalidOperationException("Could not restore the middle pair caller DPI context");
                    var restored=GetThreadDpiAwarenessContext();
                    receipt.DpiContextRestored=restored.ToInt64();receipt.DpiAwarenessRestored=GetAwarenessFromDpiAwarenessContext(restored);
                    receipt.DpiContextRestoredMatchesBefore=AreDpiAwarenessContextsEqual(restored,new IntPtr(receipt.DpiContextBefore.Value));
                    if(receipt.DpiContextRestoredMatchesBefore!=true) throw new InvalidOperationException("Restored middle pair DPI context differs from its original caller context");
                }
            } catch(Exception error) {
                receipt.RestoreError=error.ToString();
                if(primaryFailure!=null) throw new AggregateException("Middle pair and caller DPI context restoration both failed",primaryFailure,error);
                throw;
            } finally {receipt.FinishedTick=Environment.TickCount64;}
        }
    }
    [DllImport("user32.dll", EntryPoint="GetUserObjectInformationW", SetLastError=true)]
    static extern bool QueryEntryDesktopInput(IntPtr desktop,int index,out int receives,uint length,out uint needed);
    public sealed class EntryBodyMouseReceipt {
        public long Handle, DeadlineTick, StartedTick, FinishedTick, LParam;
        public int ProcessId, DeviceX, DeviceY;
        public uint ThreadId, Message, Flags, Dpi;
        public bool? NonInputDesktop, Delivered, DpiRestored;
        public string PrimaryError, RestoreError;
    }
    public void SendEntryBodyMouse(long handleValue,uint expectedThread,uint expectedDpi,int x,int y,uint message,uint flags,long deadlineTick,EntryBodyMouseReceipt receipt) {
        receipt.Handle=handleValue;receipt.ProcessId=Process.Id;receipt.ThreadId=expectedThread;
        receipt.Message=message;receipt.Flags=flags;receipt.DeviceX=x;receipt.DeviceY=y;
        receipt.DeadlineTick=deadlineTick;receipt.StartedTick=Environment.TickCount64;
        IntPtr previous=IntPtr.Zero;
        Exception primary=null;
        try {
            if(message!=0x200 && message!=0x201 && message!=0x202 && message!=0x1F)
                throw new InvalidOperationException("Unsupported composed body pointer message");
            if((flags&~9U)!=0 || (message==0x1F && flags!=0)) throw new InvalidOperationException("Unsupported composed pointer flags");
            uint needed;int receives;
            if(!QueryEntryDesktopInput(OwnedDesktopHandle,6,out receives,4,out needed)) throw new Win32Exception(Marshal.GetLastWin32Error());
            receipt.NonInputDesktop=receives==0;
            if(receives!=0) throw new InvalidOperationException("Body input desktop receives physical input");
            var handle=new IntPtr(ValidateOwnedWindow(handleValue));
            var context=GetWindowDpiAwarenessContext(handle);
            if(!AreDpiAwarenessContextsEqual(context,new IntPtr(-4))) throw new InvalidOperationException("Body input requires the owned per-monitor-v2 target");
            previous=SetThreadDpiAwarenessContext(context);
            if(previous==IntPtr.Zero) throw new InvalidOperationException("Could not enter the body target DPI context");
            uint pid;var client=OwnedClientBounds(handleValue);receipt.Dpi=OwnedWindowDpi(handleValue);
            if(Process.HasExited || handle!=MainWindow || GetWindowThreadProcessId(handle,out pid)!=expectedThread || pid!=Process.Id || expectedThread==0 ||
                IsWindowEnabled(handle)==0 || receipt.Dpi!=expectedDpi || x<0 || y<0 || x>=client.Right || y>=client.Bottom || x>32767 || y>32767 ||
                !AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(),context)) throw new InvalidOperationException("Body input lost its enabled main owner, allocation, thread or DPI");
            long remaining=deadlineTick-Environment.TickCount64;
            if(remaining<=0) throw new TimeoutException("Body input exceeded the original business deadline");
            receipt.LParam=message==0x1F?0:(y<<16)|x;
            UIntPtr result;
            var delivered=SendMessageTimeoutW(handle,message,new UIntPtr(flags),new IntPtr(receipt.LParam),0x22,(uint)Math.Min(remaining,2000),out result);
            receipt.Delivered=delivered!=IntPtr.Zero;
            if(delivered==IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(),"Owned body message completion is unknown");
            ValidateOwnedWindow(handleValue);
            if(GetWindowThreadProcessId(handle,out pid)!=expectedThread || pid!=Process.Id || OwnedWindowDpi(handleValue)!=expectedDpi)
                throw new InvalidOperationException("Body input owner changed during dispatch");
        } catch(Exception error) {primary=error;receipt.PrimaryError=error.ToString();throw;}
        finally {
            try {
                if(previous!=IntPtr.Zero) {
                    if(SetThreadDpiAwarenessContext(previous)==IntPtr.Zero) throw new InvalidOperationException("Could not restore the body input caller DPI context");
                    receipt.DpiRestored=AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(),previous);
                    if(receipt.DpiRestored!=true) throw new InvalidOperationException("Body input caller DPI restoration differs");
                }
            } catch(Exception error) {
                receipt.RestoreError=error.ToString();
                if(primary!=null) throw new AggregateException("Body dispatch and DPI restoration both failed",primary,error);
                throw;
            } finally {receipt.FinishedTick=Environment.TickCount64;}
        }
    }
    public sealed class EntryAppsReceipt {
        public long Handle, DeadlineTick, StartedTick, FinishedTick;
        public int ProcessId;
        public uint? ThreadId;
        public uint DownMessage=0x100, UpMessage=0x101, VirtualKey=0x5D;
        public long DownLParam=1, UpLParam=-1073741823;
        public bool? DownPosted, UpPosted;
        public int? DownError, UpError;
        public string Phase="created";
    }
    public void PostEntryApps(long handleValue, long deadlineTick, EntryAppsReceipt receipt) {
        receipt.Handle=handleValue;
        receipt.ProcessId=Process.Id;
        receipt.DeadlineTick=deadlineTick;
        receipt.StartedTick=Environment.TickCount64;
        var handle=new IntPtr(handleValue);
        uint initialPid;
        uint thread=GetWindowThreadProcessId(handle,out initialPid);
        receipt.ThreadId=thread;
        void ValidateTarget() {
            if(Environment.TickCount64>=deadlineTick) throw new TimeoutException("Apps input exceeded the original scenario deadline");
            ValidateOwnedWindow(handleValue);
            uint pid;
            if(Process.HasExited || handle!=MainWindow || thread==0 || initialPid!=Process.Id ||
               GetWindowThreadProcessId(handle,out pid)!=thread || pid!=initialPid || IsWindowEnabled(handle)==0)
                throw new InvalidOperationException("Apps input target is not the live enabled entry main window");
        }
        try {
            receipt.Phase="validate-before-down";
            ValidateTarget();
            receipt.Phase="down";
            int posted=PostMessageW(handle,0x100,new UIntPtr(0x5D),new IntPtr(1));
            int error=posted==0?Marshal.GetLastWin32Error():0;
            receipt.DownPosted=posted!=0;
            receipt.DownError=error;
            if(posted==0) throw new Win32Exception(error,"Could not post Apps key down");
            receipt.Phase="validate-before-up";
            ValidateTarget();
            receipt.Phase="up";
            posted=PostMessageW(handle,0x101,new UIntPtr(0x5D),new IntPtr(unchecked((int)0xC0000001)));
            error=posted==0?Marshal.GetLastWin32Error():0;
            receipt.UpPosted=posted!=0;
            receipt.UpError=error;
            if(posted==0) throw new Win32Exception(error,"Could not post Apps key up");
            receipt.Phase="validate-after";
            ValidateTarget();
            receipt.Phase="completed";
        } finally {
            receipt.FinishedTick=Environment.TickCount64;
        }
    }
    public void NotifyFontChangeOwnedWindow(long handleValue) {
        var handle=new IntPtr(ValidateOwnedWindow(handleValue));
        UIntPtr result;
        if(SendMessageTimeoutW(handle,0x1D,UIntPtr.Zero,IntPtr.Zero,0x22,2000,out result)==IntPtr.Zero)
            throw new TimeoutException("Owned font-change notification exceeded two seconds or failed");
        ValidateOwnedWindow(handleValue);
    }
    public void CloseEntryWindow(string opaqueWindowId) { CloseOwnedWindow(ValidateEntryWindow(opaqueWindowId)); }
    [DllImport("user32.dll", ExactSpelling=true, SetLastError=true)]
    static extern uint GetDpiForWindow(IntPtr window);
    public uint OwnedWindowDpi(long handleValue) {
        uint dpi=GetDpiForWindow(new IntPtr(ValidateOwnedWindow(handleValue)));
        if(dpi==0) throw new InvalidOperationException("Owned window DPI is unavailable");
        return dpi;
    }
    public Rect OwnedClientBounds(long handleValue) {
        var window=new IntPtr(ValidateOwnedWindow(handleValue));
        var previous=SetThreadDpiAwarenessContext(new IntPtr(-4));
        if(previous==IntPtr.Zero) throw new InvalidOperationException("Could not observe physical client bounds in a per-monitor DPI context");
        try {
            Rect bounds;
            if(GetClientRect(window,out bounds)==0) throw new InvalidOperationException("Owned window client bounds are unavailable");
            ValidateOwnedWindow(handleValue);
            return bounds;
        } finally {
            if(SetThreadDpiAwarenessContext(previous)==IntPtr.Zero) throw new InvalidOperationException("Could not restore the observer DPI context");
        }
    }
    public static int CaptureColorLowerBound(string path) {
        var data=File.ReadAllBytes(path);
        if(data.Length<54 || data[0]!=66 || data[1]!=77 || BitConverter.ToInt16(data,28)!=32 || BitConverter.ToInt32(data,30)!=0) throw new InvalidOperationException("Capture is not an uncompressed 32-bit native BMP");
        int offset=BitConverter.ToInt32(data,10),width=BitConverter.ToInt32(data,18),height=BitConverter.ToInt32(data,22);
        long bytes=(long)width*Math.Abs((long)height)*4;
        if(width<=0 || height==0 || offset<54 || bytes>128*1024*1024 || offset+bytes!=data.Length) throw new InvalidOperationException("Capture byte extent is invalid");
        var colors=new HashSet<int>();
        for(long i=offset;i<offset+bytes;i+=4) { colors.Add(data[(int)i]|data[(int)i+1]<<8|data[(int)i+2]<<16);if(colors.Count>=8) return colors.Count; }
        return colors.Count;
    }
'@
$code=$code.Replace('    public void SelectDetachedVideo() {',$guard+"`n    public void SelectDetachedVideo() {")
Add-Type -TypeDefinition $code
$shellDefinitions=[regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/run-gacui-attachment-manager-shell-smoke.ps1')),"(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
$shellCode=@($shellDefinitions | Where-Object {$_.Groups['code'].Value.Contains('public static class AttachmentShellInput')})
if($shellCode.Count -ne 1) {throw 'Owned shell helper definition is ambiguous.'}
$shellSource=$shellCode[0].Groups['code'].Value
$enumeration='        if (!EnumDesktopWindows(desktop,f,IntPtr.Zero)) throw new InvalidOperationException("Owned desktop enumeration failed");'
if(!$shellSource.Contains($enumeration)) {throw 'Owned desktop enumeration helper contract changed.'}
$shellSource=$shellSource.Replace('    public static Window[] TopWindows(IntPtr desktop) {','    [DllImport("kernel32.dll", EntryPoint="SetLastError", ExactSpelling=true)] static extern void ClearNativeError(uint code);'+[Environment]::NewLine+'    public static Window[] TopWindows(IntPtr desktop) {')
$checkedEnumeration=@"
        ClearNativeError(0);
        bool enumerated=EnumDesktopWindows(desktop,f,IntPtr.Zero);
        int error=Marshal.GetLastWin32Error();
        if (!enumerated && (error!=0 || list.Count!=0))
            throw new InvalidOperationException("Owned desktop enumeration failed: "+error);
"@
$shellSource=$shellSource.Replace($enumeration,$checkedEnumeration.TrimEnd())
$startupObserver=@'
    [DllImport("user32.dll", SetLastError=true)] static extern bool PostMessageW(IntPtr window,uint message,UIntPtr w,IntPtr l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)] static extern bool GetUserObjectInformationW(IntPtr handle,int index,[Out] char[] value,uint length,out uint needed);
    public static string DesktopName(IntPtr desktop) {
        uint needed;
        bool queried=GetUserObjectInformationW(desktop,2,null,0,out needed);
        int error=Marshal.GetLastWin32Error();
        if((!queried && error!=122) || needed==0 || needed%2!=0 || needed>65536)
            throw new InvalidOperationException("Could not size the owned desktop name: "+error);
        var value=new char[checked((int)(needed/2))];
        if(!GetUserObjectInformationW(desktop,2,value,needed,out needed))
            throw new InvalidOperationException("Could not read the owned desktop name: "+Marshal.GetLastWin32Error());
        int end=Array.IndexOf(value,'\0');
        if(end<=0) throw new InvalidOperationException("Owned desktop name is empty or unterminated");
        return new string(value,0,end);
    }
    public static void PostClick(IntPtr desktop,uint pid,long dialog,long owner,long button,int id) {
        Validate(desktop,pid,dialog,owner,button,"Button",id);
        if(!PostMessageW(new IntPtr(button),0xF5,UIntPtr.Zero,IntPtr.Zero))
            throw new InvalidOperationException("Could not queue the owned native button click: "+Marshal.GetLastWin32Error());
    }
    public static string ReadPath(IntPtr desktop,uint pid,long dialog,long owner,long edit) {
        Validate(desktop,pid,dialog,owner,edit,"Edit",-1);
        const int capacity=32768;
        IntPtr buffer=Marshal.AllocHGlobal(capacity*2);
        try {
            UIntPtr copied;
            if(SendMessageTimeoutW(new IntPtr(edit),0xD,new UIntPtr(capacity),buffer,2,1000,out copied)==IntPtr.Zero)
                throw new TimeoutException("Native filename read exceeded one second or failed");
            if(copied.ToUInt64()>=capacity-1) throw new InvalidOperationException("Native filename filled the bounded readback buffer");
            string value=Marshal.PtrToStringUni(buffer);
            if(value==null || (ulong)value.Length!=copied.ToUInt64())
                throw new InvalidOperationException("Native filename readback was incomplete");
            Validate(desktop,pid,dialog,owner,edit,"Edit",-1);
            return value;
        } finally {Marshal.FreeHGlobal(buffer);}
    }
    public sealed class StartupModal {
        public long hwnd, owner, seen_ms, closed_ms;
        public uint process_id;
        public bool seen_closed;
        public long? closing_owner_reset_ms, closing_owner_reset_to;
    }
    public sealed class StartupState {
        public long elapsed_ms;
        public Window[] windows;
    }
    public sealed class StartupReadiness {
        public uint process_id;
        public int readiness_timeout_seconds=5;
        public long readiness_elapsed_ms;
        public Window owner;
        public Window load_error;
        public Window intake;
        public string expected_intake_title;
        public Window text_import;
        public bool expected_text_import;
        public Window fps_choice;
        public bool expected_fps_choice;
        public Window matroska_track;
        public bool expected_matroska_track;
        public bool expected_load_error;
        public int expected_automation_modals;
        public List<StartupModal> modals=new List<StartupModal>();
        public List<StartupState> native_states=new List<StartupState>();
        public string error;
    }
    public static StartupReadiness WaitForStartup(IntPtr desktop, System.Diagnostics.Process process, long totalRemainingMs, string modalTitle="Automation", string readyTitle="AegisubGac | No document", bool expectLoadError=false, int expectedAutomationModals=2, bool expectTextImport=false, bool expectFpsChoice=false, bool expectMatroskaTrack=false) {
        return WaitForStartup(desktop,process,totalRemainingMs,modalTitle,readyTitle,expectLoadError,expectedAutomationModals,expectTextImport,expectFpsChoice,expectMatroskaTrack,"");
    }
    public static StartupReadiness WaitForStartup(IntPtr desktop, System.Diagnostics.Process process, long totalRemainingMs, string modalTitle, string readyTitle, bool expectLoadError, int expectedAutomationModals, bool expectTextImport, bool expectFpsChoice, bool expectMatroskaTrack, string intakeTitle) {
        var result=new StartupReadiness {process_id=(uint)process.Id,expected_load_error=expectLoadError,expected_automation_modals=expectedAutomationModals};
        var watch=System.Diagnostics.Stopwatch.StartNew();
        result.expected_intake_title=intakeTitle;
        result.expected_text_import=expectTextImport;
        result.expected_fps_choice=expectFpsChoice;
        result.expected_matroska_track=expectMatroskaTrack;
        string previous="";
        try {
            while(watch.ElapsedMilliseconds<5000 && watch.ElapsedMilliseconds<totalRemainingMs) {
                if(process.HasExited) throw new InvalidOperationException("Portable entry exited during startup");
                var tops=new List<Window>();
                EnumProc callback=(h,p)=>{
                    uint pid; GetWindowThreadProcessId(h,out pid);
                    if(pid!=result.process_id || !IsWindowVisible(h)) return true;
                    var cls=new StringBuilder(256); GetClassNameW(h,cls,cls.Capacity);
                    if(cls.ToString()=="VczhWindow" || cls.ToString()=="#32770") {
                        var window=Read(h);
                        if(window.ProcessId!=result.process_id) throw new InvalidOperationException("Startup window process identity changed during observation");
                        if(window.Visible) tops.Add(window);
                    }
                    return true;
                };
                ClearNativeError(0);
                bool enumerated=EnumDesktopWindows(desktop,callback,IntPtr.Zero);
                int nativeError=Marshal.GetLastWin32Error();
                GC.KeepAlive(callback);
                if(!enumerated && (nativeError!=0 || tops.Count!=0)) throw new InvalidOperationException("Owned startup enumeration failed: "+nativeError);
                var mains=tops.FindAll(w=>w.Class=="VczhWindow" && w.Visible && w.Text.StartsWith("AegisubGac",StringComparison.Ordinal));
                if(mains.Count>1) throw new InvalidOperationException("Owned main window is not unique");
                string current=String.Join(";",tops.ConvertAll(w=>w.Handle+":"+w.Owner+":"+w.Text+":"+w.Enabled));
                if(current!=previous) {result.native_states.Add(new StartupState {elapsed_ms=watch.ElapsedMilliseconds,windows=tops.ToArray()});previous=current;}
                if(mains.Count==1) {
                    var main=mains[0];
                    foreach(var modal in tops.FindAll(w=>w.Class=="VczhWindow" && w.Visible && w.Text==modalTitle)) {
                        var seen=result.modals.Find(m=>m.hwnd==modal.Handle);
                        if(modal.Owner!=main.Handle) {
                            if(seen==null) throw new InvalidOperationException("Unverified Automation modal owner is not the actual owned main window");
                            if(modal.Owner!=0) {
                                var resetOwner=Read(new IntPtr(modal.Owner));
                                if(resetOwner.ProcessId!=result.process_id || resetOwner.Class!="GodWindow") throw new InvalidOperationException("Verified startup modal owner reset is neither null nor the owned native GodWindow");
                            }
                            if(!seen.closing_owner_reset_ms.HasValue) {seen.closing_owner_reset_ms=watch.ElapsedMilliseconds;seen.closing_owner_reset_to=modal.Owner;}
                        } else if(seen==null) result.modals.Add(new StartupModal {hwnd=modal.Handle,owner=modal.Owner,process_id=modal.ProcessId,seen_ms=watch.ElapsedMilliseconds});
                    }
                    foreach(var seen in result.modals) {
                        if(!seen.seen_closed && !tops.Exists(w=>w.Handle==seen.hwnd && w.Visible)) {seen.seen_closed=true;seen.closed_ms=watch.ElapsedMilliseconds;}
                    }
                    if(result.modals.Count>expectedAutomationModals) throw new InvalidOperationException("More than the expected distinct Automation startup modal windows observed");
                    if(result.modals.Count==expectedAutomationModals && result.modals.TrueForAll(m=>m.seen_closed)) {
                        if(String.IsNullOrEmpty(intakeTitle) && !expectLoadError && !expectTextImport && !expectFpsChoice && !expectMatroskaTrack && main.Enabled && main.Text==readyTitle && tops.Count==1) {result.owner=main;break;}
                        if(!String.IsNullOrEmpty(intakeTitle) && !expectLoadError && !expectTextImport && !expectFpsChoice && !expectMatroskaTrack && expectedAutomationModals==2 && !main.Enabled && main.Text==readyTitle && tops.Count==2) {
                            var choices=tops.FindAll(w=>w.Class=="VczhWindow" && w.Enabled && w.Visible && w.Text==intakeTitle && w.Owner==main.Handle);
                            if(choices.Count==1) {result.owner=main;result.intake=choices[0];break;}
                        }
                        if(expectMatroskaTrack && !expectLoadError && !expectTextImport && !expectFpsChoice && expectedAutomationModals==2 && !main.Enabled && main.Text==readyTitle && tops.Count==2) {
                            var options=tops.FindAll(w=>w.Class=="VczhWindow" && w.Enabled && w.Visible && w.Text=="Multiple subtitle tracks found" && w.Owner==main.Handle);
                            if(options.Count==1) {result.owner=main;result.matroska_track=options[0];break;}
                        }
                        if(expectFpsChoice && !expectLoadError && !expectTextImport && expectedAutomationModals==2 && !main.Enabled && main.Text==readyTitle && tops.Count==2) {
                            var options=tops.FindAll(w=>w.Class=="VczhWindow" && w.Enabled && w.Visible && w.Text=="FPS" && w.Owner==main.Handle);
                            if(options.Count==1) {result.owner=main;result.fps_choice=options[0];break;}
                        }
                        if(expectTextImport && !expectLoadError && expectedAutomationModals==2 && !main.Enabled && main.Text==readyTitle && tops.Count==2) {
                            var options=tops.FindAll(w=>w.Class=="VczhWindow" && w.Enabled && w.Visible && w.Text=="Text import options" && w.Owner==main.Handle);
                            if(options.Count==1) {result.owner=main;result.text_import=options[0];break;}
                        }
                        if(expectLoadError && !main.Enabled && main.Text==readyTitle && tops.Count==2) {
                            var errors=tops.FindAll(w=>w.Class=="#32770" && w.Enabled && w.Visible && w.Text=="AegisubGac" && w.Owner==main.Handle);
                            if(errors.Count==1) {result.owner=main;result.load_error=errors[0];break;}
                        }
                    }
                }
                System.Threading.Thread.Sleep(1);
            }
            if(result.owner==null) throw new InvalidOperationException("Expected owned Automation startup modals and exact final boundary did not finish within original five-second readiness");
        } catch(Exception error) {result.error=error.Message;}
        result.readiness_elapsed_ms=watch.ElapsedMilliseconds;
        return result;
    }
'@
$shellSource=$shellSource.Replace('    public static Window[] Children(long dialog) {',$startupObserver+"`n    public static Window[] Children(long dialog) {")
Add-Type -TypeDefinition $shellSource
$handler=[Net.Http.HttpClientHandler]::new();$handler.UseProxy=$false
$client=[Net.Http.HttpClient]::new($handler);$client.Timeout=[TimeSpan]::FromSeconds(3)
$base=$null
$watch=if($EndpointBatch){$endpointRunWatch}elseif($VideoLeftoversWorkflow){$videoRunWatch}elseif($Video02Workflow){$video02RunWatch}else{[Diagnostics.Stopwatch]::StartNew()};$session=$null;$sequence=0;$captureSequence=0;$phase='bootstrap'
$result=[ordered]@{status='failed';scenario='real-entry-persistence';assertions=@();launches=@();failures=@();normal_exit=$false;default_profile_runtime_tested=$false}
. (Join-Path $repo 'tests/smoke/gacui_entry_persistence_http_scenario.ps1')
if($GeneralMru) {
    . (Join-Path $repo 'tests/smoke/gacui_general_mru_http_scenario.ps1')
    $result.scenario='real-entry-general-mru'
}
if($GeneralUndo) {
    . (Join-Path $repo 'tests/smoke/gacui_general_undo_http_scenario.ps1')
    $result.scenario='real-entry-general-undo'
}
if($GeneralSaveUi) {
    . (Join-Path $repo 'tests/smoke/gacui_general_save_ui_http_scenario.ps1')
    $result.scenario='real-entry-general-save-ui'
}
if($LiveDebug) {
    . (Join-Path $repo 'tests/smoke/gacui_live_debug_preferences_http_scenario.ps1')
    $result.scenario='real-entry-live-debug-preferences'
}
if($VisualWorkflow -or $SubtitleProviderWorkflow -or $G2Workflow -or $GridWorkflow -or $ObservationWorkflow -or $FoldingWorkflow -or $StructuralWorkflow -or $RecombineTimingWorkflow -or $SelectionNavigationWorkflow -or $TagDisplayWorkflow -or $SubtitleRecentWorkflow -or $TtxtWorkflow -or $TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow -or $CharsetWorkflow -or $TextCharsetWorkflow -or $File03CompositionWorkflow -or $ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow -or $FileDropWorkflow -or $AutosaveRecoveryWorkflow -or $StartupWorkflow -or $SortingWorkflow -or $CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_preferences_uia_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    $result.scenario='real-entry-visual-workflow'
}
if($SubtitleProviderWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_provider_workflow_http_scenario.ps1')
    $result.scenario='real-entry-subtitle-provider-workflow'
}
if($G2Workflow -or $GridWorkflow -or $ObservationWorkflow -or $FoldingWorkflow -or $StructuralWorkflow -or $RecombineTimingWorkflow -or $SelectionNavigationWorkflow -or $TagDisplayWorkflow -or $SubtitleRecentWorkflow -or $TtxtWorkflow -or $TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow -or $CharsetWorkflow -or $TextCharsetWorkflow -or $File03CompositionWorkflow -or $ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow -or $FileDropWorkflow -or $AutosaveRecoveryWorkflow -or $StartupWorkflow -or $SortingWorkflow -or $CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    $result.scenario='real-entry-grid-workflow'
}
if($GridCost) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_cost_http_scenario.ps1')
    $result.scenario='real-entry-grid-cost'
}
if($ObservationWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_observation_workflow_http_scenario.ps1')
    $result.scenario='real-entry-observation-workflow'
}
if($G2Workflow -or $FoldingWorkflow -or $StructuralWorkflow -or $RecombineTimingWorkflow -or $SelectionNavigationWorkflow -or $TagDisplayWorkflow -or $SubtitleRecentWorkflow -or $TtxtWorkflow -or $TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow -or $CharsetWorkflow -or $TextCharsetWorkflow -or $File03CompositionWorkflow -or $ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow -or $FileDropWorkflow -or $AutosaveRecoveryWorkflow -or $StartupWorkflow -or $SortingWorkflow -or $CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_folding_workflow_http_scenario.ps1')
    $result.scenario='real-entry-folding-workflow'
}
if($G2Workflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_g2_workflow_http_scenario.ps1')
    $result.scenario='real-entry-g2-preferences'
}
if($StructuralWorkflow -or $RecombineTimingWorkflow -or $SelectionNavigationWorkflow -or $TagDisplayWorkflow -or $SubtitleRecentWorkflow -or $TtxtWorkflow -or $TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow -or $CharsetWorkflow -or $TextCharsetWorkflow -or $File03CompositionWorkflow -or $ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow -or $FileDropWorkflow -or $AutosaveRecoveryWorkflow -or $StartupWorkflow -or $SortingWorkflow -or $CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_structural_editing_http_scenario.ps1')
    $result.scenario='real-entry-structural-editing'
}
if($RecombineTimingWorkflow -or $SelectionNavigationWorkflow -or $TagDisplayWorkflow -or $SubtitleRecentWorkflow -or $TtxtWorkflow -or $TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow -or $CharsetWorkflow -or $TextCharsetWorkflow -or $File03CompositionWorkflow -or $ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow -or $FileDropWorkflow -or $AutosaveRecoveryWorkflow -or $StartupWorkflow -or $SortingWorkflow -or $CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_recombine_timing_http_scenario.ps1')
    $result.scenario='real-entry-recombine-timing'
}
if($SortingWorkflow -or $CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_sorting_http_scenario.ps1')
    $result.scenario='real-entry-sorting'
}
if($CursorSplitWorkflow -or $FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_cursor_split_http_scenario.ps1')
    $result.scenario='real-entry-cursor-split'
}
if($FrameSplitWorkflow -or $VideoInsertWorkflow -or $KaraokeSplitWorkflow -or $Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_frame_split_http_scenario.ps1')
    $result.scenario='real-entry-frame-split'
}
if($VideoInsertWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_video_insert_http_scenario.ps1')
    $result.scenario='real-entry-video-insert'
}
if($KaraokeSplitWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_karaoke_split_http_scenario.ps1')
    $result.scenario='real-entry-karaoke-split'
}
if($ToolsWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_tools_workflow_http_scenario.ps1')
    $result.scenario='real-entry-tools-workflow'
}
if($FontInventoryWorkflow) {
    $fontDirectory=Join-Path $outputPath 'profile/artifacts/font-catalog'
    $null=New-Item -ItemType Directory -Path $fontDirectory -Force
    Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/gdi-fonts/regular.ttf') -Destination (Join-Path $fontDirectory 'regular.ttf')
    [ordered]@{file='profile/artifacts/font-catalog/regular.ttf';sha256=(Get-FileHash -LiteralPath (Join-Path $fontDirectory 'regular.ttf') -Algorithm SHA256).Hash;registration='FR_PRIVATE';system_install=$false;family='Aegisub GDI Variant Fixture';cmap=@(32,65);known_missing_codepoints=@(66)}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'font-manifest.json') -Encoding utf8NoBOM
    . (Join-Path $repo 'tests/smoke/gacui_entry_font_inventory_http_scenario.ps1')
    $result.scenario='real-entry-font-inventory'
}
if($Edit08FamilyWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_edit08_family_http_scenario.ps1')
    $result.scenario='real-entry-edit08-family'
}
if($SelectionNavigationWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    $result.scenario='real-entry-selection-navigation'
}
if($TagDisplayWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_tag_display_http_scenario.ps1')
    $result.scenario='real-entry-tag-display'
}
if($SubtitleRecentWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    $result.scenario='real-entry-subtitle-recent'
}
if($TtxtWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    $result.scenario='real-entry-ttxt'
}
if($TxtWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_txt_http_scenario.ps1')
    $result.scenario='real-entry-txt'
}
if($MicrodvdWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_microdvd_http_scenario.ps1')
    $result.scenario='real-entry-microdvd'
}
if($CharsetWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_charset_http_scenario.ps1')
    $result.scenario='real-entry-charset'
}
if($TextCharsetWorkflow -or $File03CompositionWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_txt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_microdvd_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_charset_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_text_charset_http_scenario.ps1')
    $result.scenario='real-entry-text-charset'
}
if($File03CompositionWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_matroska_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_file03_composition_http_scenario.ps1')
    $result.scenario='real-entry-file03-composition'
}
if($MatroskaWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_matroska_http_scenario.ps1')
    $result.scenario='real-entry-matroska'
}
if($StartupWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_startup_http_scenario.ps1')
    $result.scenario='real-entry-startup'
}
if($AutosaveRecoveryWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_txt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_microdvd_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_charset_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_text_charset_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_autosave_recovery_http_scenario.ps1')
    $result.scenario='real-entry-autosave-recovery'
}
if($FileDropWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_txt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_microdvd_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_file_drop_http_scenario.ps1')
    $result.scenario='real-entry-file-drop'
}
if($ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_txt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_microdvd_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_file_drop_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_project_input_http_scenario.ps1')
    $result.scenario='real-entry-project-input'
}
if($DetachedSecondaryWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_detached_secondary_http_scenario.ps1')
    $result.scenario='real-entry-detached-secondary'
}
if($SoleMediaWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_sole_media_http_scenario.ps1')
    $result.scenario='real-entry-sole-media'
}
if($MatroskaMediaWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_startup_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_matroska_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_file03_composition_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_sole_media_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_matroska_media_http_scenario.ps1')
    $result.scenario='real-entry-matroska-media'
}
. (Join-Path $repo 'tests/smoke/gacui_entry_failure_diagnostics.ps1')
if($LanguageSelectionWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_language_selection_http_scenario.ps1')
    $result.scenario='real-entry-language-selection'
}
if($MainMaximizedWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_main_maximized_http_scenario.ps1')
    $result.scenario='real-entry-main-maximized'
}
if($DailyWorkflow -or $MergedDailyCloseExitWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_native_window.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_main_maximized_http_scenario.ps1')
    if($IntegratedCommands){. (Join-Path $repo 'tests/smoke/gacui_entry_language_selection_http_scenario.ps1')}
    . (Join-Path $repo 'tests/smoke/gacui_entry_daily_workflow_http_scenario.ps1')
    $result.scenario='real-entry-daily-workflow'
    if($MergedDailyCloseExitWorkflow) {
        . (Join-Path $repo 'tests/smoke/gacui_entry_merged_daily_close_exit_http_scenario.ps1')
        $result.scenario='real-entry-merged-daily-close-exit'
        if($IntegratedCommands) {
            . (Join-Path $repo 'tests/smoke/gacui_entry_final_integration_http_scenario.ps1')
            $result.scenario='real-entry-final-integration'
        }
    }
}
if($CalltipWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_calltip_http_scenario.ps1')
    $result.scenario=if($CalltipIntegration){'real-entry-calltip-integration'}else{'real-entry-calltip'}
}
if($InlineSpellingWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_calltip_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_inline_spelling_http_scenario.ps1')
    $result.scenario=if($InlineSpellingIntegration){'real-entry-inline-spelling-integration'}else{'real-entry-inline-spelling'}
}
if($InlineThesaurusWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_calltip_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_inline_spelling_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_inline_thesaurus_http_scenario.ps1')
    $result.scenario=if($InlineThesaurusIntegration){'real-entry-inline-thesaurus-integration'}else{'real-entry-inline-thesaurus'}
}
if($BlockMoveWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_calltip_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_inline_spelling_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_inline_thesaurus_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_block_move_http_scenario.ps1')
    $result.scenario=if($BlockMoveIntegration){'real-entry-block-move-integration'}else{'real-entry-block-move'}
}
if($NumericStepWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_calltip_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_inline_spelling_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_inline_thesaurus_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_block_move_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_numeric_step_http_scenario.ps1')
    $result.scenario=if($NumericStepIntegration){'real-entry-numeric-step-integration'}else{'real-entry-numeric-step'}
}
if($EndpointBatch) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_ass_settings_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_endpoint_underline_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_endpoint_batch_http_scenario.ps1')
    if($EndpointBatch -cin @('recovery','recovery-composition')) {
        . (Join-Path $repo 'tests/smoke/gacui_preferences_uia_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_entry_folding_workflow_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_autosave_recovery_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_general_save_ui_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_entry_calltip_http_scenario.ps1')
        . (Join-Path $repo 'tests/smoke/gacui_entry_ass_settings_recovery_http_scenario.ps1')
    }
    $result.scenario='real-entry-endpoint-'+$EndpointBatch
}
if($VideoLeftoversWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_video_leftovers_http_scenario.ps1')
    $result.scenario='real-entry-video-leftovers'
}
if($Video02Workflow) {
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_native_window.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_video02_http_scenario.ps1')
    $result.scenario='real-entry-video02'
}
if($SingleDocumentWorkflow) {
    . (Join-Path $repo 'tests/smoke/gacui_preferences_uia_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_visual_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_folding_workflow_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_structural_editing_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_selection_navigation_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_subtitle_recent_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_ttxt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_txt_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_microdvd_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_file_drop_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_project_input_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_entry_detached_secondary_http_scenario.ps1')
    . (Join-Path $repo 'tests/smoke/gacui_single_document_combined_http_scenario.ps1')
    $result.scenario='real-entry-single-document'
}
try {Entry-Scenario;$result.normal_exit=$true;$result.status='passed'}
catch {
    $failureException=$_.Exception
    if($Video02Workflow){$result.business_elapsed_ms=$watch.ElapsedMilliseconds;$video02CleanupWatch=[Diagnostics.Stopwatch]::StartNew()}
    if($VideoLeftoversWorkflow){$result.business_elapsed_ms=$watch.ElapsedMilliseconds;$videoCleanupWatch=[Diagnostics.Stopwatch]::StartNew()}
    $failureScriptStack=$_.ScriptStackTrace
    $result.error=$failureException.Message
    try {$result.failure_debugger=Entry-CaptureFailureDebugger} catch {$result.failure_debugger=[ordered]@{status='capture_failed';error=$_.Exception.Message}}
    try {[IO.File]::WriteAllText((Join-Path $outputPath 'failure-script-stack.txt'),$failureScriptStack)} catch {$result.failure_stack_artifact_error=$_.Exception.Message}
    try {Entry-FailureArtifacts $failureException} catch {$result.failure_artifact_error=$_.Exception.Message}
    throw
}
finally {
    if($Video02Workflow -and !$video02CleanupWatch){$result.business_elapsed_ms=$watch.ElapsedMilliseconds;$video02CleanupWatch=[Diagnostics.Stopwatch]::StartNew()}
    if($VideoLeftoversWorkflow -and !$videoCleanupWatch){$result.business_elapsed_ms=$watch.ElapsedMilliseconds;$videoCleanupWatch=[Diagnostics.Stopwatch]::StartNew()}
    if($EndpointBatch){$result.business_elapsed_ms=$watch.ElapsedMilliseconds;$endpointCleanupWatch=[Diagnostics.Stopwatch]::StartNew()}
    if((($EndpointBatch -cin @('recovery','recovery-composition')) -or $MergedDailyCloseExitWorkflow -or $VisualWorkflow -or $SubtitleProviderWorkflow -or $SubtitleRecentWorkflow -or $TtxtWorkflow -or $TxtWorkflow -or $MicrodvdWorkflow -or $MatroskaWorkflow -or $CharsetWorkflow -or $TextCharsetWorkflow -or $File03CompositionWorkflow -or $ProjectInputWorkflow -or $SoleMediaWorkflow -or $MatroskaMediaWorkflow -or $DetachedSecondaryWorkflow -or $FileDropWorkflow -or $AutosaveRecoveryWorkflow -or $StartupWorkflow) -and $script:isolatedUiaClient) {$null=Stop-IsolatedDesktopUia -Abort}
    if($session) {$session.Dispose()}
    $cleanupFailure=$null
    if($LiveDebug) {
        try {Debug-Cleanup} catch {$cleanupFailure=$_.Exception;$result.status='failed';$result.failures+='Credential cleanup verification failed.'}
    }
    $client.Dispose();$handler.Dispose()
    $result.elapsed_ms=$watch.ElapsedMilliseconds
    if($EndpointBatch) {
        $result.cleanup_elapsed_ms=$endpointCleanupWatch.ElapsedMilliseconds
        if($result.business_elapsed_ms -ge 300000 -or $result.cleanup_elapsed_ms -ge 20000) {$result.status='failed';$result.normal_exit=$false;$result.failures+='Endpoint batch exceeded its immutable business or separate cleanup deadline.'}
    }
    if($VideoLeftoversWorkflow) {
        $result.cleanup_elapsed_ms=$videoCleanupWatch.ElapsedMilliseconds
        if($result.business_elapsed_ms -ge 600000 -or $result.cleanup_elapsed_ms -ge 60000) {$result.status='failed';$result.normal_exit=$false;$result.failures+='Video leftovers exceeded its immutable business or cleanup deadline.'}
    }
    if($Video02Workflow) {
        $result.cleanup_elapsed_ms=$video02CleanupWatch.ElapsedMilliseconds
        if($result.business_elapsed_ms -ge 180000 -or $result.cleanup_elapsed_ms -ge 15000) {$result.status='failed';$result.normal_exit=$false;$result.failures+='VIDEO-02 exceeded its immutable business or separate cleanup deadline.'}
    }
    $result | ConvertTo-Json -Depth $(if($Video02Workflow){25}else{20}) | Set-Content (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    if($Video02Workflow -and $video02CleanupWatch.ElapsedMilliseconds -ge 15000) {
        $result.status='failed';$result.normal_exit=$false;$result.cleanup_elapsed_ms=$video02CleanupWatch.ElapsedMilliseconds;$result.failures+='VIDEO-02 final artifact staging exceeded its separate cleanup deadline.'
        $result | ConvertTo-Json -Depth 25 | Set-Content (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
        throw [TimeoutException]::new('VIDEO-02 cleanup and report staging exceeded fifteen seconds.')
    }
    if(!$EndpointBatch -and ($LanguageSelectionWorkflow -or $CalltipWorkflow -or $InlineSpellingWorkflow -or $InlineThesaurusWorkflow -or $BlockMoveWorkflow -or $NumericStepWorkflow) -and $watch.ElapsedMilliseconds -ge $workerTimeout*1000) {
        $result.status='failed';$result.normal_exit=$false;$result.failures+='Entry final artifact staging exceeded the original whole-run deadline.'
        $result | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
        throw [TimeoutException]::new('Entry final artifact staging exceeded the original whole-run deadline.')
    }
    if($IntegratedCommands -and $result.status -ceq 'passed' -and $watch.ElapsedMilliseconds -ge $workerTimeout*1000) {
        $result.status='failed';$result.failures+='Final integration exceeded its original deadline while writing the report.'
        $result.elapsed_ms=$watch.ElapsedMilliseconds
        $result|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
        throw [TimeoutException]::new('Final integration exceeded its original whole-run deadline.')
    }
    if($cleanupFailure) {throw $cleanupFailure}
}
