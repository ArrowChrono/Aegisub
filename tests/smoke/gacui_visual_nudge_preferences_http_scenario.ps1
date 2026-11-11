if ($VisualNudge) {
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Tool')) {$config.Tool=@{}}
    if(!$config.Tool.ContainsKey('Visual')) {$config.Tool.Visual=@{}}
    if(!$config.ContainsKey('Subtitle')) {$config.Subtitle=@{}}
    if(!$config.Subtitle.ContainsKey('Grid')) {$config.Subtitle.Grid=@{}}
    if(!$config.Subtitle.Grid.ContainsKey('Skia')) {$config.Subtitle.Grid.Skia=@{}}
    $config.Subtitle.Grid.Skia.Enabled=$true
    $config.Tool.Visual.Nudge=@{'Rotate Step'=1.0;'Rotate Step Large'=15.0;'Scale Step'=1.0;'Scale Step Large'=10.0;'Origin Step'=1.0;'Origin Step Large'=10.0;'Perspective Step'=1.0;'Shear Step'=0.01;'Shear Step Large'=0.1}
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}

function VisualNudge-Case([string] $Id,$State) {
    if($Id -cnotmatch '^VisualNudge[A-Za-z0-9]+$' -or $Id -cin $script:visualNudgeCases) {throw 'Visual Nudge case IDs must be unique and report safe.'}
    $script:visualNudgeCases += $Id
    Preferences-Evidence $Id $State
}

function VisualNudge-Page {
    $null=Open-Preferences
    Click 'page:visualTools'
    return Ensure-Target 'previewValue070'
}

function VisualNudge-Owner($State) {
    return [ordered]@{snapshot=(Backup-Snapshot $State);committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times} | ConvertTo-Json -Depth 35 -Compress
}

function VisualNudge-Unchanged($State) {
    if((VisualNudge-Owner $State) -cne $script:visualNudgeOwner) {throw 'Visual Nudge preference operation changed the complete document, selection, history or pending editor draft.'}
}

function VisualNudge-Options($State,[double[]] $Expected) {
    if($State.options.visual_nudge_steps.Count -ne 8) {throw 'Live Visual Nudge options must expose all eight values.'}
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    for($i=0;$i -lt 8;$i++) {
        if($State.options.visual_nudge_steps[$i] -ne $Expected[$i] -or $config.Tool.Visual.Nudge[$script:visualNudgeKeys[$i]] -ne $Expected[$i]) {throw 'Live or persisted Visual Nudge step differs from its independent literal.'}
    }
    if($config.Tool.Visual.Nudge['Perspective Step'] -ne 1.0) {throw 'Unrelated Perspective Nudge value changed.'}
    if(!$config.Subtitle.Grid.Skia.Enabled) {throw 'Unrelated unavailable grid renderer preference changed.'}
}

function VisualNudge-Edit([string[]] $Values) {
    for($i=0;$i -lt 8;$i++) {Text ($script:visualNudgeControls[$i]) $Values[$i]}
    return Wait-State {param($s) $s.fields.valid -and $s.fields.apply_enabled -and $s.fields.accept_enabled}
}

function VisualNudge-ExactChanges([string] $Before,[string] $After,[double[]] $Expected) {
    $changes=Preferences-ConfigDiff $Before $After
    if($changes.Count -ne 8) {throw 'Visual Nudge Apply must change exactly eight existing option values.'}
    for($i=0;$i -lt 8;$i++) {
        $change=@($changes | Where-Object path -CEQ ('/Tool/Visual/Nudge/'+$script:visualNudgeKeys[$i]))
        if($change.Count -ne 1 -or !$change[0].before_present -or !$change[0].after_present -or $change[0].after_value -ne $Expected[$i]) {throw 'Visual Nudge Apply altered an unexpected option or value.'}
    }
    return $changes
}

function Run-VisualNudge {
    $script:visualNudgeCases=@()
    $script:visualNudgeKeys=@('Rotate Step','Rotate Step Large','Scale Step','Scale Step Large','Origin Step','Origin Step Large','Shear Step','Shear Step Large')
    $script:visualNudgeControls=@('previewValue070','previewValue071','previewValue072','previewValue073','previewValue074','previewValue075','visualShearStepSpinner','visualShearLargeStepSpinner')
    $names=@('Rotate','RotateLarge','Scale','ScaleLarge','Origin','OriginLarge','Shear','ShearLarge')
    $minimums=@(0.01,0.01,0.01,0.01,0.01,0.01,0.001,0.001)
    $steps=@(0.1,0.1,0.1,0.1,0.1,0.1,0.01,0.01)
    $places=@(2,2,2,2,2,2,3,3)
    $defaults=@(1.0,15.0,1.0,10.0,1.0,10.0,0.01,0.1)
    $limits=@(180,180,100,100,1000,1000,10,10)
    $custom=@(0.25,22.5,0.75,12.25,1.5,20.75,0.125,0.625)
    $accepted=@(0.5,30.25,0.25,15.75,2.5,25.25,0.375,0.875)
    $result.screenshots=@()
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    Text 'body' 'Visual Nudge settings Ω😀 café العربية'
    $null=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Visual Nudge settings Ω😀 café العربية'}
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending actor Ω';Text 'effect' 'Pending effect é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,3'}
    $script:visualNudgeOwner=VisualNudge-Owner $s
    $expectedEvents=@($s.events)
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'visual-nudge-before-config.json'),$store)
    $s=VisualNudge-Page
    VisualNudge-Options $s $defaults;VisualNudge-Unchanged $s
    if($s.fields.visual_nudge.Count -ne 8 -or $s.fields.apply_enabled) {throw 'Visual Nudge initial draft must expose eight unchanged controls.'}
    for($i=0;$i -lt 8;$i++) {
        $f=$s.fields.visual_nudge[$i]
        if($f.name -cne ($script:visualNudgeControls[$i]) -or !$f.enabled -or !$f.valid -or $f.minimum -ne $minimums[$i] -or $f.maximum -ne $limits[$i] -or $f.step -ne $steps[$i] -or $f.places -ne $places[$i] -or $f.default -ne $defaults[$i] -or [double]$f.text -ne $defaults[$i]) {throw 'Actual Visual Nudge NumericSpinner contract differs from wx limits/defaults.'}
    }
    $s=Ensure-Target 'visualShearLargeStepSpinner';$s=Capture-Layout $s
    $image='preferences-'+$s.captureDone+'.bmp'
    if(!(Test-Path -LiteralPath (Join-Path $outputPath $image))) {throw 'Visual Nudge screenshot artifact is missing.'}
    $result.screenshots += [ordered]@{case='VisualNudgeNativeControlsAndComplexOwner';image=$image;state=(Preferences-EvidenceFile 'VisualNudgeNativeControlsAndComplexOwner')}
    VisualNudge-Case 'VisualNudgeNativeControlsAndComplexOwner' $s
    for($i=0;$i -lt 8;$i++) {
        $control=$script:visualNudgeControls[$i]
        foreach($partition in @(@('Zero','0'),@('AboveMaximum',([string]($limits[$i]+1))),@('ExcessPrecision',$(if($i -ge 6){'0.0011'}else{'1.001'})),@('NonNumeric','oopsΩ'))) {
            $invalid=$partition[1]
            Text $control $invalid
            $s=Wait-State {param($s) $s.fields.visual_nudge[$i].text -ceq $invalid -and !$s.fields.visual_nudge[$i].valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
            if($s.fields.visual_nudge[$i].up -or $s.fields.visual_nudge[$i].down) {throw 'Invalid Visual Nudge value left spinner arrows enabled.'}
            Click 'apply';Key $control 'Enter'
            $s=Wait-State {param($s) $s.open -and $s.fields.visual_nudge[$i].text -ceq $invalid}
            VisualNudge-Options $s $defaults;VisualNudge-Unchanged $s
            if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Rejected Visual Nudge input changed configuration bytes.'}
            $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('visual-nudge-'+$names[$i]+'-'+$partition[0]+'.json')) -Encoding utf8NoBOM
        }
        VisualNudge-Case ('VisualNudgeReject'+$names[$i]+'InvalidPartitions') $s
        Text $control ([string]$minimums[$i]);Key $control 'Down'
        $s=Wait-State {param($s) $s.fields.visual_nudge[$i].valid -and [double]$s.fields.visual_nudge[$i].text -eq $minimums[$i]}
        if($s.fields.visual_nudge[$i].down -or !$s.fields.visual_nudge[$i].up) {throw 'Visual Nudge minimum arrow contract differs.'}
        Key $control 'Up';$null=Wait-State {param($s) [double]$s.fields.visual_nudge[$i].text -eq ($minimums[$i]+$steps[$i])}
        Text $control ([string]$limits[$i]);Key $control 'Up'
        $s=Wait-State {param($s) $s.fields.visual_nudge[$i].valid -and [double]$s.fields.visual_nudge[$i].text -eq $limits[$i]}
        if($s.fields.visual_nudge[$i].up -or !$s.fields.visual_nudge[$i].down) {throw 'Visual Nudge maximum arrow contract differs.'}
        Key $control 'Down';$s=Wait-State {param($s) [double]$s.fields.visual_nudge[$i].text -eq ($limits[$i]-$steps[$i])}
        VisualNudge-Case ('VisualNudge'+$names[$i]+'InclusiveBoundsAndStep') $s
        Text $control ([string]$defaults[$i])
    }
    $null=VisualNudge-Edit @('0.25','22.5','0.75','12.25','1.5','20.75','0.125','0.625')
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    VisualNudge-Options $s $defaults;VisualNudge-Unchanged $s
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed complete Visual Nudge configuration bytes.'}
    VisualNudge-Case 'VisualNudgeCancelPreservesBytesAndOwner' $s
    $s=VisualNudge-Page
    for($i=0;$i -lt 8;$i++) {if([double]$s.fields.visual_nudge[$i].text -ne $defaults[$i]) {throw 'Reopen retained a cancelled Visual Nudge draft.'}}
    Text 'visualShearStepSpinner' '0.375';Text 'visualShearLargeStepSpinner' '0.875'
    $null=Wait-State {param($s) $s.fields.valid -and $s.fields.apply_enabled}
    Click 'apply';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    VisualNudge-Options $s @(1.0,15.0,1.0,10.0,1.0,10.0,0.375,0.875);VisualNudge-Unchanged $s
    $shearApplied=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $shearChanges=Preferences-ConfigDiff $store $shearApplied
    if($shearChanges.Count -ne 2) {throw 'Shear-only Apply must change exactly two keys.'}
    foreach($entry in @(@('Shear Step',0.375),@('Shear Step Large',0.875))) {
        $change=@($shearChanges | Where-Object path -CEQ ('/Tool/Visual/Nudge/'+$entry[0]))
        if($change.Count -ne 1 -or !$change[0].before_present -or !$change[0].after_present -or $change[0].after_value -ne $entry[1]) {throw 'Shear-only Apply changed an unexpected key or value.'}
    }
    $shearChanges | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'shear-nudge-two-key-diff.json') -Encoding utf8NoBOM
    VisualNudge-Case 'VisualNudgeShearApplyExactlyTwoKeys' $s
    Text 'visualShearStepSpinner' '0.01';Text 'visualShearLargeStepSpinner' '0.1'
    $null=Wait-State {param($s) $s.fields.valid -and $s.fields.apply_enabled}
    Click 'apply';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    VisualNudge-Options $s $defaults;VisualNudge-Unchanged $s
    $resetStore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    if((Preferences-ConfigDiff $store $resetStore).Count -ne 0) {throw 'Restoring only the Shear pair did not restore the complete baseline.'}
    $store=$resetStore
    $null=VisualNudge-Edit @('0.25','22.5','0.75','12.25','1.5','20.75','0.125','0.625')
    Click 'apply';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    VisualNudge-Options $s $custom;VisualNudge-Unchanged $s
    $applied=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $changes=VisualNudge-ExactChanges $store $applied $custom
    $changes | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'visual-nudge-apply-diff.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'visual-nudge-applied-config.json'),$applied)
    VisualNudge-Case 'VisualNudgeApplyExactlyEightKeys' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$s=VisualNudge-Page
    for($i=0;$i -lt 8;$i++) {if([double]$s.fields.visual_nudge[$i].text -ne $custom[$i]) {throw 'Reopen lost applied Visual Nudge decimals.'}}
    VisualNudge-Unchanged $s;VisualNudge-Case 'VisualNudgeReopenLoadsAppliedDecimals' $s
    $null=VisualNudge-Edit @('0.5','30.25','0.25','15.75','2.5','25.25','0.375','0.875')
    Click 'accept';$s=Wait-State {param($s) !$s.open}
    VisualNudge-Options $s $accepted;VisualNudge-Unchanged $s
    $acceptedStore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $null=VisualNudge-ExactChanges $applied $acceptedStore $accepted
    VisualNudge-Case 'VisualNudgeOKPersistsAndCloses' $s
    $s=VisualNudge-Page;$generation=$s.generation
    Text 'previewValue070' '17.5'
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}
    if($s.fields.visual_nudge[0].text -cne '17.5' -or $s.generation -ne $generation -or !$s.fields.apply_enabled) {throw 'Restore No lost pending Visual Nudge draft.'}
    VisualNudge-Options $s $accepted;VisualNudge-Unchanged $s
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $acceptedStore) {throw 'Restore No changed configuration bytes.'}
    VisualNudge-Case 'VisualNudgeRestoreNoPreservesDraftAndBytes' $s
    $scope=Without-LiveOptions $acceptedStore -EditorPalette
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    VisualNudge-Options $s $defaults;VisualNudge-Unchanged $s
    $restored=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    if((Without-LiveOptions $restored -EditorPalette) -cne $scope) {throw 'Restore changed configuration beyond the actual editable Preferences scope.'}
    Assert-EditorPaletteDefaults -State $s -Config ($restored | ConvertFrom-Json)
    $script:restoredEditorPalette=$true
    for($i=0;$i -lt 8;$i++) {if([double]$s.fields.visual_nudge[$i].text -ne $defaults[$i]) {throw 'Restore UI did not reload literal Visual Nudge defaults.'}}
    [IO.File]::WriteAllText((Join-Path $outputPath 'visual-nudge-restored-config.json'),$restored)
    VisualNudge-Case 'VisualNudgeRestoreYesPersistsDefaults' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$s=VisualNudge-Page
    VisualNudge-Options $s $defaults;VisualNudge-Unchanged $s
    for($i=0;$i -lt 8;$i++) {if([double]$s.fields.visual_nudge[$i].text -ne $defaults[$i]) {throw 'Final reopening lost restored Visual Nudge defaults.'}}
    VisualNudge-Case 'VisualNudgeReopenRestoredDefaultsAndOwner' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    if(($s.events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Preference workflow or explicit draft discard changed committed events.'}
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Visual Nudge fixture did not exit normally.'}
    $events=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Final saved ASS differs from complete committed events.'}
    if($script:visualNudgeCases.Count -ne 25 -or @($script:visualNudgeCases | Sort-Object -Unique).Count -ne 25 -or $result.assertions.Count -ne 25) {throw 'Visual Nudge report omitted or duplicated a planned case.'}
    $result.case_ids=$script:visualNudgeCases;$result.case_count=25;$result.expected_case_count=25
    $result.status='passed';$result.normal_exit=$true
}
