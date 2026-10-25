if ($MarginSpin) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'margin-spin-mode.txt'), 'real margin spin preferences workflow')
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    $config.Subtitle.'Edit Box'['Margin Spin Step']=3
    if(!$config.ContainsKey('App')) {$config.App=@{}}
    $config.App.Auto=@{Save=$false;'Save on Every Change'=$false}
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
function MarginSpin-Case([string] $Id,$State) {
    if($Id -cnotmatch '^MarginSpin[A-Za-z0-9]+$' -or $Id -cin $script:marginSpinCases) {throw 'Margin case IDs must be unique and report safe.'}
    $script:marginSpinCases += $Id
    Preferences-Evidence $Id $State
}
function MarginSpin-Page {
    $null=Open-Preferences
    Click 'page:interface'
    return Ensure-Target 'marginSpinStep'
}
function MarginSpin-Options($State,[int] $Step,[switch] $Disk) {
    if($State.options.margin_spin_step -ne $Step) {throw 'Live margin step differs from independent literal.'}
    if($Disk) {
        $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
        if($config.Subtitle.'Edit Box'.'Margin Spin Step' -ne $Step) {throw 'Immediately persisted margin step differs from independent literal.'}
    }
}
function MarginSpin-Owner($State) {
    return [ordered]@{snapshot=(Backup-Snapshot $State);committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times} | ConvertTo-Json -Depth 35 -Compress
}
function MarginSpin-Unchanged($State,[string] $Baseline) {
    if((MarginSpin-Owner $State) -cne $Baseline) {
        [ordered]@{expected=($Baseline | ConvertFrom-Json);actual=((MarginSpin-Owner $State) | ConvertFrom-Json)} | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'margin-spin-owner-failure.json') -Encoding utf8NoBOM
        throw 'Margin preference operation changed source/events/styles/attachments/history/revisions/selection/IDs/drafts/caret.'
    }
}
function MarginSpin-Expected([int] $Value) {
    foreach($row in @(0,1)) {
        $fields=$script:marginSpinEvents[$row] -split ',',10
        $fields[5]=[string]$Value
        $script:marginSpinEvents[$row]=$fields -join ','
    }
}
function MarginSpin-Events($State) {
    if(($State.events -join "`n") -cne ($script:marginSpinEvents -join "`n") -or ($State.grid.document_ids -join ',') -cne $script:marginSpinIds -or ($State.grid.selected -join ',') -cne '0,1' -or $State.source -cne 'input.ass') {throw 'Complete selected dialogue/comment margin update, untouched event fields, source, IDs or selection differs.'}
}
function MarginSpin-Key([string] $Direction,[int] $Expected,[string] $Id) {
    Click 'margin'
    $before=Wait-State {param($s) !$s.open}
    $target=Resolve-Target 'margin'
    $null=Request 'IO' $target.id ('!KeyDown:'+$Direction)
    $null=Wait-State {param($s) $s.owner_fields.margin -ceq [string]$Expected}
    $null=Request 'IO' $target.id ('!KeyUp:'+$Direction)
    $s=CommandsBar-Barrier
    if($s.owner_fields.margin -cne [string]$Expected) {throw 'Native margin key-up repeated a step.'}
    MarginSpin-Expected $Expected
    MarginSpin-Events $s
    if($s.revision -lt $before.revision -or !$s.modified -or !$s.can_undo) {throw 'Actual margin edit lost committed history.'}
    MarginSpin-Case $Id $s
    return $s
}
function Run-MarginSpin {
    $script:marginSpinCases=@()
    $result.screenshots=@()
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    MarginSpin-Options $s 3 -Disk
    Click 'load'
    $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    Text 'body' 'Margin committed history Ω😀 café العربية'
    $s=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Margin committed history Ω😀 café العربية'}
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending actor Ω';Text 'effect' 'Pending effect é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,3'}
    $baseline=MarginSpin-Owner $s
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $s=MarginSpin-Page
    if($s.fields.margin_spin.text -cne '3' -or $s.fields.margin_spin.minimum -ne 1 -or $s.fields.margin_spin.maximum -ne 10000 -or $s.fields.margin_spin.step -ne 1 -or !$s.fields.margin_spin.valid -or !$s.fields.margin_spin.up -or !$s.fields.margin_spin.down) {throw 'Actual native margin spinner must use inclusive 1..10000 and unit preference steps.'}
    MarginSpin-Unchanged $s $baseline
    $script:marginSpinOptionPath='/'+((@($s.previews | Where-Object name -ceq 'marginSpinStep')[0].key -split '/' | ForEach-Object {$_.Replace('~','~0')}) -join '/')
    $s=Capture-Layout $s
    $baselineImage='preferences-'+$s.captureDone+'.bmp'
    if(!(Test-Path -LiteralPath (Join-Path $outputPath $baselineImage))) {throw 'Margin baseline capture did not create its BMP artifact.'}
    $result.screenshots += [ordered]@{case='MarginSpinNativeSpinnerAndComplexOwnerBaseline';image=$baselineImage;state=(Preferences-EvidenceFile 'MarginSpinNativeSpinnerAndComplexOwnerBaseline')}
    MarginSpin-Case 'MarginSpinNativeSpinnerAndComplexOwnerBaseline' $s
    foreach($case in @(@('Negative','-1'),@('Zero','0'),@('AboveMaximum','10001'),@('NonNumeric','oopsΩ'),@('Fraction','1.5'),@('Overflow','9223372036854775808'))) {
        Text 'marginSpinStep' $case[1]
        $s=Wait-State {param($s) $s.fields.margin_spin.text -ceq $case[1] -and !$s.fields.margin_spin.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        if($s.fields.margin_spin.up -or $s.fields.margin_spin.down) {throw 'Invalid margin preference retained enabled arrows.'}
        Click 'apply';Key 'marginSpinStep' 'Enter'
        $s=Wait-State {param($s) $s.open -and $s.fields.margin_spin.text -ceq $case[1]}
        MarginSpin-Options $s 3 -Disk;MarginSpin-Unchanged $s $baseline
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Invalid margin preference changed complete persisted config.'}
        MarginSpin-Case ('MarginSpinReject'+$case[0]) $s
    }
    Text 'marginSpinStep' '1';Key 'marginSpinStep' 'Down'
    $s=Wait-State {param($s) $s.fields.margin_spin.valid -and $s.fields.margin_spin.text -ceq '1'}
    if($s.fields.margin_spin.down -or !$s.fields.margin_spin.up) {throw 'Inclusive minimum arrow enabling differs.'}
    Click 'marginSpinStepUp';$s=Wait-State {param($s) $s.fields.margin_spin.text -ceq '2'}
    Click 'marginSpinStep';Key 'marginSpinStep' 'Down';$s=Wait-State {param($s) $s.fields.margin_spin.text -ceq '1'}
    MarginSpin-Case 'MarginSpinMinimumAndNativePreferenceButtonKeyboard' $s
    Text 'marginSpinStep' '10000';Key 'marginSpinStep' 'Up'
    $s=Wait-State {param($s) $s.fields.margin_spin.valid -and $s.fields.margin_spin.text -ceq '10000'}
    if($s.fields.margin_spin.up -or !$s.fields.margin_spin.down) {throw 'Inclusive maximum arrow enabling differs.'}
    Click 'marginSpinStepDown';$s=Wait-State {param($s) $s.fields.margin_spin.text -ceq '9999'}
    MarginSpin-Case 'MarginSpinMaximumAndNativePreferenceButton' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open};MarginSpin-Unchanged $s $baseline;MarginSpin-Options $s 3 -Disk
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed complete persisted margin config.'}
    MarginSpin-Case 'MarginSpinCancelPreservesCompleteConfigAndDraft' $s
    $s=MarginSpin-Page
    if($s.fields.margin_spin.text -cne '3') {throw 'Reopen kept cancelled margin draft.'}
    Text 'marginSpinStep' '7';Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.margin_spin_step -eq 7}
    MarginSpin-Options $s 7 -Disk;MarginSpin-Unchanged $s $baseline
    $changes=Preferences-ConfigDiff $store ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    if($changes.Count -ne 1 -or $changes[0].path -cne $script:marginSpinOptionPath -or $changes[0].before_value -ne 3 -or $changes[0].after_value -ne 7) {throw 'Apply must persist exactly one margin step option.'}
    MarginSpin-Case 'MarginSpinApplyExactOneKeyPreservesComplexOwner' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    Click 'grid';Key 'grid' 'Home';Key 'grid' 'Shift+Down'
    $s=Wait-State {param($s) ($s.grid.selected -join ',') -ceq '0,1'}
    $script:marginSpinEvents=@($s.events);$script:marginSpinIds=$s.grid.document_ids -join ','
    $s=MarginSpin-Key 'Up' 7 'MarginSpinApplyImmediatelyStepsExistingEditorAndSelectedComment'
    $s=MarginSpin-Key 'Down' 0 'MarginSpinNativeDownUsesAppliedStepOnce'
    if($s.owner_fields.actor -cne 'Note') {throw 'Manual metadata Enter must start from the independently expected visible selected Comment actor.'}
    foreach($row in @(0,1)) {
        $fields=$script:marginSpinEvents[$row] -split ',',10
        $fields[4]='Note'
        $script:marginSpinEvents[$row]=$fields -join ','
    }
    MarginSpin-Expected 5
    Text 'margin' '5';Key 'margin' 'Enter'
    $s=Wait-State {param($s) $s.owner_fields.margin -ceq '5' -and !$s.draft -and ($s.events -join "`n") -ceq ($script:marginSpinEvents -join "`n")}
    MarginSpin-Events $s;MarginSpin-Case 'MarginSpinManualNonAlignedValueIsNotQuantized' $s
    Text 'margin' '9998';$null=Wait-State {param($s) $s.owner_fields.margin -ceq '9998'}
    $s=MarginSpin-Key 'Up' 10000 'MarginSpinRuntimePositiveBoundaryClamp'
    Text 'margin' '-9998';$null=Wait-State {param($s) $s.owner_fields.margin -ceq '-9998'}
    $s=MarginSpin-Key 'Down' -10000 'MarginSpinRuntimeNegativeBoundaryClamp'
    Text 'margin' 'oops';$null=Wait-State {param($s) $s.owner_fields.margin -ceq 'oops'}
    $s=MarginSpin-Key 'Up' -9993 'MarginSpinInvalidRuntimeDraftFallsBackToCommittedMargin'
    $before=MarginSpin-Owner $s;$s=MarginSpin-Page
    Text 'marginSpinStep' '11';Click 'accept';$s=Wait-State {param($s) !$s.open -and $s.options.margin_spin_step -eq 11}
    MarginSpin-Options $s 11 -Disk;MarginSpin-Unchanged $s $before
    $s=MarginSpin-Key 'Up' -9982 'MarginSpinOKImmediatelyUpdatesExistingEditor'
    $before=MarginSpin-Owner $s;$s=MarginSpin-Page;$generation=$s.generation
    Text 'marginSpinStep' '19';Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}
    if($s.fields.margin_spin.text -cne '19' -or $s.generation -ne $generation) {throw 'Restore No discarded pending step or reopened Preferences.'}
    MarginSpin-Options $s 11 -Disk;MarginSpin-Unchanged $s $before;MarginSpin-Case 'MarginSpinRestoreNoPreservesDraftAndOwner' $s
    $scope=Without-LiveOptions ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -EditorPalette
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and $s.fields.margin_spin.text -ceq '1'}
    MarginSpin-Options $s 1 -Disk;MarginSpin-Unchanged $s $before
    $restoredConfig=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    Assert-EditorPaletteDefaults -State $s -Config ($restoredConfig|ConvertFrom-Json)
    if((Without-LiveOptions $restoredConfig -EditorPalette) -cne $scope) {throw 'Restore changed unrelated persisted configuration.'}
    MarginSpin-Case 'MarginSpinRestoreYesImmediatelyPersistsDefaultWithExactScope' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open};MarginSpin-Options $s 1 -Disk
    $s=MarginSpin-Key 'Down' -9983 'MarginSpinRestoreThenCancelKeepsDefaultInExistingEditor'
    $s=MarginSpin-Page
    if($s.fields.margin_spin.text -cne '1') {throw 'Reopen did not reload immediate restored default.'}
    Click 'cancel';$s=Wait-State {param($s) !$s.open};MarginSpin-Events $s
    MarginSpin-Case 'MarginSpinReopenAndCompleteFinalEvents' $s
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Margin fixture did not complete normal exit.'}
    $events=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($events -join "`n") -cne ($script:marginSpinEvents -join "`n")) {throw 'Saved final ASS differs from complete literal margin edit oracle.'}
    if($script:marginSpinCases.Count -ne 22 -or @($script:marginSpinCases | Sort-Object -Unique).Count -ne 22 -or $result.assertions.Count -ne 22) {throw 'Margin report omitted or duplicated a planned case.'}
    $result.case_ids=$script:marginSpinCases;$result.case_count=$script:marginSpinCases.Count;$result.expected_case_count=22
    $result.status='passed';$result.normal_exit=$true
}
