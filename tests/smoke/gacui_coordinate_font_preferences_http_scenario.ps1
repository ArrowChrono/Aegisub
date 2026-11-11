if ($CoordinateFont) {
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Tool')) {$config.Tool=@{}}
    if(!$config.Tool.ContainsKey('Visual')) {$config.Tool.Visual=@{}}
    $config.Tool.Visual['Coordinate Font Size']=12
    if(!$config.ContainsKey('Subtitle')) {$config.Subtitle=@{}}
    if(!$config.Subtitle.ContainsKey('Grid')) {$config.Subtitle.Grid=@{}}
    if(!$config.Subtitle.Grid.ContainsKey('Skia')) {$config.Subtitle.Grid.Skia=@{}}
    $config.Subtitle.Grid.Skia.Enabled=$true
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}

function CoordinateFont-Case([string] $Id,$State) {
    if($Id -cnotmatch '^CoordinateFont[A-Za-z0-9]+$' -or $Id -cin $script:coordinateFontCases) {throw 'Coordinate font case IDs must be unique and report safe.'}
    $script:coordinateFontCases += $Id
    Preferences-Evidence $Id $State
}

function CoordinateFont-Page {
    $null=Open-Preferences
    Click 'page:visualTools'
    return Ensure-Target 'previewValue065'
}

function CoordinateFont-Owner($State) {
    return [ordered]@{snapshot=(Backup-Snapshot $State);committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times} | ConvertTo-Json -Depth 35 -Compress
}

function CoordinateFont-Unchanged($State) {
    if((CoordinateFont-Owner $State) -cne $script:coordinateFontOwner) {throw 'Coordinate font operation changed complete document, selection, history or pending editor draft.'}
}

function CoordinateFont-Options($State,[int] $Expected) {
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if($null -eq $State.options.visual_coordinate_font_size -or $State.options.visual_coordinate_font_size -ne $Expected -or $config.Tool.Visual['Coordinate Font Size'] -isnot [long] -or $config.Tool.Visual['Coordinate Font Size'] -ne $Expected) {throw 'Live or persisted coordinate font differs from independent integer literal.'}
    if($config.Subtitle.Grid.Skia.Enabled -isnot [bool] -or !$config.Subtitle.Grid.Skia.Enabled) {throw 'Unrelated unavailable grid renderer preference changed.'}
}

function CoordinateFont-ExactChanges([string] $Before,[string] $After,[int] $Expected) {
    $changes=Preferences-ConfigDiff $Before $After
    if($changes.Count -ne 1 -or $changes[0].path -cne '/Tool/Visual/Coordinate Font Size' -or !$changes[0].before_present -or !$changes[0].after_present -or $changes[0].after_value -ne $Expected) {throw 'Coordinate font Apply must change only its existing integer option.'}
    return $changes
}

function Run-CoordinateFont {
    $script:coordinateFontCases=@()
    $result.screenshots=@()
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    Text 'body' 'Coordinate font settings Ω😀 café العربية'
    $null=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Coordinate font settings Ω😀 café العربية'}
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending actor Ω';Text 'effect' 'Pending effect é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,3'}
    $script:coordinateFontOwner=CoordinateFont-Owner $s
    $expectedEvents=@($s.events)
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'coordinate-font-before-config.json'),$store)
    $s=CoordinateFont-Page
    CoordinateFont-Options $s 12;CoordinateFont-Unchanged $s;Check-Readonly $s
    $f=$s.fields.visual_coordinate_font_size
    if(!$f.enabled -or !$f.valid -or $f.minimum -ne 6 -or $f.maximum -ne 72 -or $f.step -ne 1 -or $f.places -ne 0 -or $f.default -ne 12 -or $f.text -cne '12' -or $s.fields.apply_enabled) {throw 'Actual coordinate font NumericSpinner differs from wx integer limits/default.'}
    $s=Capture-Layout $s
    $image='preferences-'+$s.captureDone+'.bmp'
    if(!(Test-Path -LiteralPath (Join-Path $outputPath $image))) {throw 'Coordinate font screenshot artifact is missing.'}
    $result.screenshots += [ordered]@{case='CoordinateFontNativeControlAndComplexOwner';image=$image;state=(Preferences-EvidenceFile 'CoordinateFontNativeControlAndComplexOwner')}
    CoordinateFont-Case 'CoordinateFontNativeControlAndComplexOwner' $s
    foreach($partition in @(@('BelowMinimum','5'),@('AboveMaximum','73'),@('Fractional','12.5'),@('NonNumeric','oopsΩ'))) {
        $invalid=$partition[1]
        Text 'previewValue065' $invalid
        $s=Wait-State {param($s) $s.fields.visual_coordinate_font_size.text -ceq $invalid -and !$s.fields.visual_coordinate_font_size.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        if($s.fields.visual_coordinate_font_size.up -or $s.fields.visual_coordinate_font_size.down) {throw 'Invalid coordinate font left spinner arrows enabled.'}
        Click 'apply';Key 'previewValue065' 'Enter'
        $s=Wait-State {param($s) $s.open -and $s.fields.visual_coordinate_font_size.text -ceq $invalid}
        CoordinateFont-Options $s 12;CoordinateFont-Unchanged $s
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Rejected coordinate font input changed configuration bytes.'}
        $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('coordinate-font-'+$partition[0]+'.json')) -Encoding utf8NoBOM
    }
    CoordinateFont-Case 'CoordinateFontRejectInvalidPartitions' $s
    Text 'previewValue065' '6';Key 'previewValue065' 'Down'
    $s=Wait-State {param($s) $s.fields.visual_coordinate_font_size.valid -and $s.fields.visual_coordinate_font_size.text -ceq '6'}
    if($s.fields.visual_coordinate_font_size.down -or !$s.fields.visual_coordinate_font_size.up) {throw 'Coordinate font minimum arrow contract differs.'}
    Key 'previewValue065' 'Up';$null=Wait-State {param($s) $s.fields.visual_coordinate_font_size.text -ceq '7'}
    Text 'previewValue065' '72';Key 'previewValue065' 'Up'
    $s=Wait-State {param($s) $s.fields.visual_coordinate_font_size.valid -and $s.fields.visual_coordinate_font_size.text -ceq '72'}
    if($s.fields.visual_coordinate_font_size.up -or !$s.fields.visual_coordinate_font_size.down) {throw 'Coordinate font maximum arrow contract differs.'}
    Key 'previewValue065' 'Down';$s=Wait-State {param($s) $s.fields.visual_coordinate_font_size.text -ceq '71'}
    CoordinateFont-Case 'CoordinateFontInclusiveBoundsAndStepClamp' $s
    Text 'previewValue065' '26';$null=Wait-State {param($s) $s.fields.valid -and $s.fields.apply_enabled -and $s.fields.accept_enabled}
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    CoordinateFont-Options $s 12;CoordinateFont-Unchanged $s
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed complete coordinate font configuration bytes.'}
    CoordinateFont-Case 'CoordinateFontCancelPreservesBytesAndOwner' $s
    $s=CoordinateFont-Page
    if($s.fields.visual_coordinate_font_size.text -cne '12') {throw 'Reopen retained a cancelled coordinate font draft.'}
    Text 'previewValue065' '26';$null=Wait-State {param($s) $s.fields.valid -and $s.fields.apply_enabled}
    Click 'apply';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    CoordinateFont-Options $s 26;CoordinateFont-Unchanged $s
    $applied=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $changes=CoordinateFont-ExactChanges $store $applied 26
    $changes | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'coordinate-font-apply-diff.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'coordinate-font-applied-config.json'),$applied)
    CoordinateFont-Case 'CoordinateFontApplyExactlyOneKey' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$s=CoordinateFont-Page
    if($s.fields.visual_coordinate_font_size.text -cne '26') {throw 'Reopen lost applied coordinate font value.'}
    CoordinateFont-Unchanged $s;CoordinateFont-Case 'CoordinateFontReopenLoadsAppliedInteger' $s
    Text 'previewValue065' '32';$null=Wait-State {param($s) $s.fields.valid -and $s.fields.accept_enabled}
    Click 'accept';$s=Wait-State {param($s) !$s.open}
    CoordinateFont-Options $s 32;CoordinateFont-Unchanged $s
    $acceptedStore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $null=CoordinateFont-ExactChanges $applied $acceptedStore 32
    CoordinateFont-Case 'CoordinateFontOKPersistsAndCloses' $s
    $s=CoordinateFont-Page;$generation=$s.generation
    Text 'previewValue065' '47';$null=Wait-State {param($s) $s.fields.visual_coordinate_font_size.text -ceq '47' -and $s.fields.apply_enabled}
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}
    if($s.fields.visual_coordinate_font_size.text -cne '47' -or $s.generation -ne $generation -or !$s.fields.apply_enabled) {throw 'Restore No lost pending coordinate font draft.'}
    CoordinateFont-Options $s 32;CoordinateFont-Unchanged $s
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $acceptedStore) {throw 'Restore No changed configuration bytes.'}
    CoordinateFont-Case 'CoordinateFontRestoreNoPreservesDraftAndBytes' $s
    $scope=Without-LiveOptions $acceptedStore -EditorPalette
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    CoordinateFont-Options $s 12;CoordinateFont-Unchanged $s
    $restored=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    if((Without-LiveOptions $restored -EditorPalette) -cne $scope) {throw 'Restore changed configuration beyond actual editable Preferences scope.'}
    Assert-EditorPaletteDefaults -State $s -Config ($restored | ConvertFrom-Json)
    $script:restoredEditorPalette=$true
    if($s.fields.visual_coordinate_font_size.text -cne '12') {throw 'Restore UI did not reload literal coordinate font default.'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'coordinate-font-restored-config.json'),$restored)
    CoordinateFont-Case 'CoordinateFontRestoreYesPersistsDefault' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$s=CoordinateFont-Page
    CoordinateFont-Options $s 12;CoordinateFont-Unchanged $s
    if($s.fields.visual_coordinate_font_size.text -cne '12') {throw 'Final reopening lost restored coordinate font default.'}
    CoordinateFont-Case 'CoordinateFontReopenRestoredDefaultAndOwner' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    if(($s.events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Preference workflow or explicit draft discard changed committed events.'}
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Coordinate font fixture did not exit normally.'}
    $events=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Final saved ASS differs from complete committed events.'}
    if($script:coordinateFontCases.Count -ne 10 -or @($script:coordinateFontCases | Sort-Object -Unique).Count -ne 10 -or $result.assertions.Count -ne 10) {throw 'Coordinate font report omitted or duplicated a planned case.'}
    $result.case_ids=$script:coordinateFontCases;$result.case_count=10;$result.expected_case_count=10
    $result.status='passed';$result.normal_exit=$true
}
