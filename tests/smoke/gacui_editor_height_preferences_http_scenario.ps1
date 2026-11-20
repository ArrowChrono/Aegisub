function EditorHeight-Case([string] $Id, $State) {
    if ($Id -cnotmatch '^EditorHeight[A-Za-z0-9]+$' -or $Id -cin $script:editorHeightCases) { throw 'Editor-height case IDs must be unique and report safe.' }
    $script:editorHeightCases += $Id
    Preferences-Evidence $Id $State
}
function EditorHeight-Page {
    $null = Open-Preferences
    Click 'page:interface'
    return Ensure-Target 'editorPreferredHeight'
}
function EditorHeight-Options($State, [int] $Expected) {
    $tree = Read-SharedText (Join-Path $outputPath 'profile/user/config.json') | ConvertFrom-Json
    if ($State.options.editor_preferred_height -ne $Expected -or $tree.Subtitle.'Edit Box'.'Display Height' -ne $Expected) { throw 'Editor height runtime projection or immediate disk option differs from literal.' }
}
function EditorHeight-Unchanged($State, [string] $Snapshot) {
    $expected = $Snapshot | ConvertFrom-Json
    Backup-Unchanged $State $expected.document
    $actual = [ordered]@{committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times} | ConvertTo-Json -Depth 35 -Compress
    if ($actual -cne $expected.additional) { throw 'Editor-height Preferences changed committed revision, styles, attachments or event timing.' }
    if ($State.open -eq $State.owner_enabled) { throw 'Editor-height Preferences violated modal owner enabled state.' }
}
function Run-EditorHeight {
    $script:editorHeightCases = @()
    $null = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    Click 'load'
    $null = Wait-State { param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName }
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass', $outputPath)); Click 'fileAccept'
    $null = Wait-State { param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3 }
    $baseline = Backup-DirtyDraft
    $snapshot = [ordered]@{
        document=(Backup-Snapshot $baseline)
        additional=([ordered]@{committed_revision=$baseline.committed_revision;styles=$baseline.styles;attachments=$baseline.attachments;event_times=$baseline.event_times} | ConvertTo-Json -Depth 35 -Compress)
    } | ConvertTo-Json -Depth 40 -Compress
    $store = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $s = EditorHeight-Page
    if ($s.fields.editor_height.text -cne '-1' -or !$s.fields.editor_height.valid -or $s.fields.editor_height.minimum -ne -1 -or $s.fields.editor_height.maximum -ne 2000 -or $s.fields.editor_height.step -ne 1 -or $s.fields.editor_height.default -ne -1 -or $s.fields.editor_height.down -or !$s.fields.editor_height.up -or $s.fields.apply_enabled) { throw 'Native editor-height spinner automatic default, inclusive bounds or unchanged baseline differs.' }
    EditorHeight-Options $s -1; EditorHeight-Unchanged $s $snapshot
    $s = Capture-Layout $s
    EditorHeight-Case 'EditorHeightNativeAutomaticAndComplexOwnerBaseline' $s
    foreach ($case in @(@('BelowMinimum','-2'), @('AboveMaximum','2001'), @('Incomplete','-'), @('Fraction','1.5'), @('Overflow','9223372036854775808'))) {
        Text 'editorPreferredHeight' $case[1]
        $s = Wait-State { param($s) $s.fields.editor_height.text -ceq $case[1] -and !$s.fields.editor_height.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled }
        if (!$s.fields.validation_visible -or $s.fields.validation -notmatch 'Interface: Edit box height' -or $s.fields.validation -notmatch 'Enter valid integers for toolbar icon size, font size, history,' -or $s.fields.editor_height.up -or $s.fields.editor_height.down) { throw 'Invalid raw editor-height draft lacks field/range reason or leaves arrows enabled.' }
        Click 'apply'; Key 'editorPreferredHeight' 'Enter'
        $s = Wait-State { param($s) $s.open -and $s.fields.editor_height.text -ceq $case[1] }
        EditorHeight-Options $s -1; EditorHeight-Unchanged $s $snapshot
        if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Invalid height changed complete persisted configuration.' }
        EditorHeight-Case ('EditorHeightReject' + $case[0]) $s
    }
    Text 'editorPreferredHeight' '777'
    $s = Wait-State { param($s) $s.fields.editor_height.text -ceq '777' -and $s.fields.apply_enabled }
    EditorHeight-Options $s -1
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Valid pending height persisted before Apply.' }
    Click 'cancel'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    EditorHeight-Unchanged $s $snapshot; EditorHeight-Options $s -1
    $s = EditorHeight-Page
    if ($s.fields.editor_height.text -cne '-1' -or $s.fields.apply_enabled) { throw 'Cancel retained a valid unapplied height on reopen.' }
    EditorHeight-Case 'EditorHeightCancelDiscardsDraftWithoutPersisting' $s
    foreach ($case in @(@(0,'Zero'), @(2000,'Maximum'), @(-1,'Automatic'), @(371,'Interior'))) {
        $before = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        Text 'editorPreferredHeight' ([string]$case[0])
        $s = Wait-State { param($s) $s.fields.editor_height.text -ceq [string]$case[0] -and $s.fields.editor_height.valid -and $s.fields.apply_enabled -and $s.fields.accept_enabled }
        if ($s.fields.validation_visible -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $before) { throw 'Valid pending height retained validation or changed the configuration.' }
        if (($case[0] -eq -1 -and $s.fields.editor_height.down) -or ($case[0] -eq 2000 -and $s.fields.editor_height.up)) { throw 'Inclusive height boundary leaves outward arrow enabled.' }
        Click 'apply'; $s = Wait-State { param($s) !$s.fields.apply_enabled -and $s.options.editor_preferred_height -eq $case[0] }
        EditorHeight-Options $s $case[0]; EditorHeight-Unchanged $s $snapshot
        $changes = Preferences-ConfigDiff $before (Read-SharedText (Join-Path $outputPath 'profile/user/config.json'))
        if ($changes.Count -ne 1 -or $changes[0].path -cne '/Subtitle/Edit Box/Display Height' -or $changes[0].after_value -ne $case[0]) { throw 'Height Apply must change exactly the existing height option.' }
        EditorHeight-Case ('EditorHeightApply' + $case[1] + 'ExactOneKey') $s
    }
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $s = EditorHeight-Page
    if ($s.fields.editor_height.text -cne '371' -or $s.fields.apply_enabled) { throw 'Reopen did not project applied height as clean baseline.' }
    EditorHeight-Unchanged $s $snapshot; EditorHeight-Case 'EditorHeightReopenLoadsAppliedBaseline' $s
    Text 'editorPreferredHeight' '777'
    $null = Wait-State { param($s) $s.fields.editor_height.text -ceq '777' -and $s.fields.apply_enabled }
    $generation = $s.generation
    $beforeRestore = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Click 'restore'; $null = Wait-State { param($s) $s.confirm }; Click 'confirmNo'
    $s = Wait-State { param($s) !$s.confirm }
    if ($s.generation -ne $generation -or $s.fields.editor_height.text -cne '777' -or !$s.fields.apply_enabled -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $beforeRestore) { throw 'Restore No changed pending height, generation or configuration.' }
    EditorHeight-Unchanged $s $snapshot; EditorHeight-Options $s 371
    EditorHeight-Case 'EditorHeightRestoreNoPreservesPendingAndAppliedState' $s
    $scope = Without-LiveOptions $beforeRestore -EditorPalette
    Click 'restore'; $null = Wait-State { param($s) $s.confirm }; Click 'confirmYes'
    $s = Wait-State { param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation + 1) -and !$s.fields.apply_enabled -and $s.fields.editor_height.text -ceq '-1' }
    EditorHeight-Options $s -1; EditorHeight-Unchanged $s $snapshot
    $restored = Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -EditorPalette
    $changes = Preferences-ConfigDiff $scope $restored
    if ($changes.Count) { throw ('Restore changed configuration outside supported editable options: ' + ($changes.path -join ', ')) }
    $s = Ensure-Target 'editorPreferredHeight'; $s = Capture-Layout $s
    EditorHeight-Case 'EditorHeightRestoreYesImmediatelyPersistsAndReopensClean' $s
    Click 'cancel'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    EditorHeight-Options $s -1; EditorHeight-Unchanged $s $snapshot
    $s = EditorHeight-Page
    if ($s.fields.editor_height.text -cne '-1' -or $s.fields.apply_enabled) { throw 'Cancel rolled back already-confirmed Restore.' }
    EditorHeight-Case 'EditorHeightCancelAfterRestoreAndReopenKeepDefault' $s
    Click 'cancel'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    EditorHeight-Unchanged $s $snapshot
    $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'editor-height-final-owner.json') -Encoding utf8NoBOM
    Click 'discardDraft'; $null = Wait-State { param($s) !$s.draft }
    Click 'finish'
    if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'Editor-height fixture did not exit normally.' }
    if ($script:editorHeightCases.Count -ne 15 -or $result.assertions.Count -ne 15) { throw 'Editor-height report omitted planned cases.' }
    $result.case_ids = $script:editorHeightCases; $result.case_count = 15; $result.expected_case_count = 15
    $result.status = 'passed'; $result.normal_exit = $true
}
