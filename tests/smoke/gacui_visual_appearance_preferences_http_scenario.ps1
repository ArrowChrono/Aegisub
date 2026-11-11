if ($VisualAppearance) {
    Set-Content (Join-Path $outputPath 'visual-appearance-mode.txt') 'visual appearance picker configuration fence' -Encoding utf8NoBOM
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Tool')) {$config.Tool=@{}}
    if(!$config.Tool.ContainsKey('Visual')) {$config.Tool.Visual=@{}}
    if(!$config.ContainsKey('Colour')) {$config.Colour=@{}}
    $config.Tool.Visual.Autohide=$false
    $config.Colour['Visual Tools']=@{'Lines Primary'='rgb(187, 0, 0)';'Lines Secondary'='rgb(106, 32, 19)';'Highlight Primary'='rgb(255, 169, 40)';'Highlight Secondary'='rgb(255, 253, 185)';'Perspective Invalid Line'='rgb(210, 55, 65)';'Perspective Invalid Handle'='rgb(235, 80, 85)';'Shaded Area Alpha'=0.5}
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}

function VisualAppearance-Case([string]$Id,$State) {
    if($Id -cnotmatch '^VisualAppearance[A-Za-z0-9]+$' -or $Id -cin $script:visualAppearanceCases) {throw 'Visual appearance case IDs must be unique and report safe.'}
    if((VisualNudge-Owner $State) -cne $script:visualAppearanceOwner) {throw 'Visual appearance preferences altered document/history/selection or pending editor state.'}
    $script:visualAppearanceCases += $Id
    Preferences-Evidence $Id $State
}

function VisualAppearance-Options($State,[bool]$Autohide,[double]$Alpha,[int[][]]$Palette) {
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    $actual=$State.options.visual_appearance
    if($actual.autohide -isnot [bool] -or $actual.autohide -ne $Autohide -or $actual.shaded_alpha -ne $Alpha -or $actual.colors.Count -ne 6 -or $config.Tool.Visual.Autohide -ne $Autohide -or $config.Colour['Visual Tools']['Shaded Area Alpha'] -ne $Alpha) {throw 'Visual appearance live/persisted flag or alpha differs from independent literal.'}
    for($i=0;$i -lt 6;$i++) {
        if(($actual.colors[$i] -join ',') -cne ($Palette[$i] -join ',') -or $config.Colour['Visual Tools'][$script:visualAppearanceKeys[$i]] -cne ('rgb('+($Palette[$i] -join ', ')+')')) {throw 'Visual appearance live/persisted RGB differs from independent literal.'}
    }
    if($State.unported.double -ne 0.375 -or $config.Tool['Timing Post Processor']['Adjacent Bias'] -ne 0.375) {throw 'Visual appearance changed unrelated timing preference sentinel.'}
}

function VisualAppearance-Pending($State,[bool]$Autohide,[double]$Alpha,[int[][]]$Palette) {
    $actual=$State.fields.visual_appearance
    if($actual.autohide.selected -ne $Autohide -or !$actual.autohide.enabled -or !$actual.alpha.valid -or [double]$actual.alpha.text -ne $Alpha -or $actual.colors.Count -ne 6) {throw 'Visual appearance pending controls differ from independent literals.'}
    for($i=0;$i -lt 6;$i++) {
        if($actual.colors[$i].name -cne ('previewValue'+(157+$i)) -or !$actual.colors[$i].enabled -or ($actual.colors[$i].rgb -join ',') -cne ($Palette[$i] -join ',')) {throw 'Actual pending RGB swatch differs from independently selected color.'}
    }
}

function VisualAppearance-PickPalette([int[][]]$Palette) {
    $null=Select-Preview 'colors' 7 'Colors'
    for($i=0;$i -lt 6;$i++) {$null=AudioColors-Picker ('previewValue'+(157+$i)) $Palette[$i]}
}

function Run-VisualAppearance {
    $script:visualAppearanceCases=@()
    $script:visualAppearanceKeys=@('Lines Primary','Lines Secondary','Highlight Primary','Highlight Secondary','Perspective Invalid Line','Perspective Invalid Handle')
    $defaults=@(@(187,0,0),@(106,32,19),@(255,169,40),@(255,253,185),@(210,55,65),@(235,80,85))
    $custom=@(@(11,43,79),@(97,13,157),@(37,181,61),@(211,67,139),@(23,149,197),@(173,227,41))
    $result.screenshots=@()
    $null=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    Text 'body' 'Visual appearance Ω😀 café العربية'
    $null=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Visual appearance Ω😀 café العربية'}
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending actor Ω';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,2'}
    $script:visualAppearanceOwner=VisualNudge-Owner $s
    $expectedEvents=@($s.events)
    $original=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $null=Open-Preferences;$s=Select-Preview 'colors' 7 'Colors'
    VisualAppearance-Options $s $false 0.5 $defaults
    VisualAppearance-Pending $s $false 0.5 $defaults
    $alpha=$s.fields.visual_appearance.alpha
    if(!$alpha.enabled -or $alpha.minimum -ne 0 -or $alpha.maximum -ne 1 -or $alpha.step -ne 0.1 -or $alpha.places -ne 2 -or $alpha.default -ne 0.5 -or $s.fields.apply_enabled) {throw 'Actual visual alpha spinner contract differs from wx.'}
    $s=Ensure-Target 'previewValue163';$s=Capture-Layout $s
    $image='preferences-'+$s.captureDone+'.bmp'
    if(!(Test-Path -LiteralPath (Join-Path $outputPath $image))) {throw 'Visual color native screenshot is missing.'}
    $result.screenshots += [ordered]@{case='VisualAppearanceNativeControlsAndComplexOwner';image=$image;state=(Preferences-EvidenceFile 'VisualAppearanceNativeControlsAndComplexOwner')}
    VisualAppearance-Case 'VisualAppearanceNativeControlsAndComplexOwner' $s
    $null=AudioColors-Picker 'previewValue157' @(2,4,8) -Cancel
    $s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    VisualAppearance-Pending $s $false 0.5 $defaults
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $original) {throw 'Picker Cancel changed persisted configuration.'}
    VisualAppearance-Case 'VisualAppearancePickerCancelPreservesPendingAndBytes' $s
    foreach($invalid in @('-0.01','1.01','0.001','oopsΩ')) {
        Text 'previewValue163' $invalid
        $s=Wait-State {param($s) $s.fields.visual_appearance.alpha.text -ceq $invalid -and !$s.fields.visual_appearance.alpha.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        if($s.fields.visual_appearance.alpha.up -or $s.fields.visual_appearance.alpha.down) {throw 'Invalid alpha left spinner arrows enabled.'}
        Click 'apply';Key 'previewValue163' 'Enter'
        $s=Wait-State {param($s) $s.open -and $s.fields.visual_appearance.alpha.text -ceq $invalid}
        VisualAppearance-Options $s $false 0.5 $defaults
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $original) {throw 'Rejected alpha changed persisted configuration.'}
        $id=@('-0.01','1.01','0.001','oopsΩ').IndexOf($invalid)
        $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('visual-appearance-invalid-'+$id+'.json')) -Encoding utf8NoBOM
    }
    VisualAppearance-Case 'VisualAppearanceRejectAlphaInvalidPartitions' $s
    Text 'previewValue163' '0';Key 'previewValue163' 'Down';$s=Wait-State {param($s) $s.fields.visual_appearance.alpha.valid -and [double]$s.fields.visual_appearance.alpha.text -eq 0}
    if($s.fields.visual_appearance.alpha.down -or !$s.fields.visual_appearance.alpha.up) {throw 'Alpha minimum arrow contract differs.'}
    Key 'previewValue163' 'Up';$null=Wait-State {param($s) [double]$s.fields.visual_appearance.alpha.text -eq 0.1}
    Text 'previewValue163' '1';Key 'previewValue163' 'Up';$s=Wait-State {param($s) $s.fields.visual_appearance.alpha.valid -and [double]$s.fields.visual_appearance.alpha.text -eq 1}
    if($s.fields.visual_appearance.alpha.up -or !$s.fields.visual_appearance.alpha.down) {throw 'Alpha maximum arrow contract differs.'}
    Key 'previewValue163' 'Down';$s=Wait-State {param($s) [double]$s.fields.visual_appearance.alpha.text -eq 0.9}
    VisualAppearance-Case 'VisualAppearanceAlphaInclusiveBoundsAndStep' $s
    VisualAppearance-PickPalette $custom
    $null=Select-Preview 'visualTools' 5 'Visual Tools';Click 'previewValue064'
    $s=Wait-State {param($s) $s.fields.visual_appearance.autohide.selected -and $s.fields.apply_enabled}
    VisualAppearance-Pending $s $true 0.9 $custom
    VisualAppearance-Options $s $false 0.5 $defaults
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $original) {throw 'Preferences Cancel changed complete configuration bytes.'}
    VisualAppearance-Options $s $false 0.5 $defaults
    VisualAppearance-Case 'VisualAppearancePreferencesCancelPreservesAllEightValues' $s
    $fences=$s.default_config_fences;Click 'defaultConfigFence';$s=Wait-State {param($s) $s.default_config_fences -eq ($fences+1)}
    $baseline=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'visual-appearance-before-apply.json'),$baseline)
    $s=Open-Preferences
    VisualAppearance-Pending $s $false 0.5 $defaults
    VisualAppearance-PickPalette $custom
    Text 'previewValue163' '0.73'
    $null=Select-Preview 'visualTools' 5 'Visual Tools';Click 'previewValue064'
    $s=Wait-State {param($s) $s.fields.apply_enabled -and $s.fields.visual_appearance.autohide.selected}
    VisualAppearance-Pending $s $true 0.73 $custom
    Click 'apply';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    VisualAppearance-Options $s $true 0.73 $custom
    $applied=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $changes=Preferences-ConfigDiff $baseline $applied
    $keys=@('/Tool/Visual/Autohide','/Colour/Visual Tools/Shaded Area Alpha')+@($script:visualAppearanceKeys | ForEach-Object {'/Colour/Visual Tools/'+$_})
    if($changes.Count -ne 8 -or @($changes | Where-Object {$_.path -cnotin $keys -or !$_.before_present -or !$_.after_present}).Count) {throw 'Visual appearance Apply changed configuration outside exactly eight existing keys.'}
    $changes | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'visual-appearance-apply-diff.json') -Encoding utf8NoBOM
    VisualAppearance-Case 'VisualAppearanceApplyExactlyEightKeys' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$s=Open-Preferences
    VisualAppearance-Pending $s $true 0.73 $custom
    VisualAppearance-Case 'VisualAppearanceReopenLoadsAppliedPalette' $s
    $null=Select-Preview 'colors' 7 'Colors';Text 'previewValue163' '0.25'
    Click 'accept';$s=Wait-State {param($s) !$s.open}
    VisualAppearance-Options $s $true 0.25 $custom
    $accepted=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $changes=Preferences-ConfigDiff $applied $accepted
    if($changes.Count -ne 1 -or $changes[0].path -cne '/Colour/Visual Tools/Shaded Area Alpha' -or $changes[0].after_value -ne 0.25) {throw 'Alpha-only OK changed unrelated settings.'}
    VisualAppearance-Case 'VisualAppearanceOkPersistsOnlyAlphaAndCloses' $s
    $s=Open-Preferences;$generation=$s.generation
    $null=Select-Preview 'colors' 7 'Colors';Text 'previewValue163' '0.62'
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm}
    VisualAppearance-Pending $s $true 0.62 $custom
    if(!$s.fields.apply_enabled -or $s.generation -ne $generation -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $accepted) {throw 'Restore No lost pending changes or wrote configuration.'}
    VisualAppearance-Case 'VisualAppearanceRestoreNoPreservesDraftAndBytes' $s
    $scope=Without-LiveOptions $accepted -EditorPalette
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    VisualAppearance-Pending $s $false 0.5 $defaults
    VisualAppearance-Options $s $false 0.5 $defaults
    if((Without-LiveOptions ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -EditorPalette) -cne $scope) {throw 'Restore changed configuration outside actual editable Preferences scope.'}
    Assert-EditorPaletteDefaults -State $s -Config (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json)
    $script:restoredEditorPalette=$true
    VisualAppearance-Case 'VisualAppearanceRestoreDefaultsAndOwner' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$s=Open-Preferences
    VisualAppearance-Pending $s $false 0.5 $defaults
    VisualAppearance-Case 'VisualAppearanceReopenRestoredPaletteAndOwner' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    if(($s.events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Visual appearance changed committed events.'}
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Visual appearance fixture did not exit normally.'}
    $events=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Final saved ASS differs from complete committed events.'}
    if($script:visualAppearanceCases.Count -ne 11 -or @($script:visualAppearanceCases | Sort-Object -Unique).Count -ne 11 -or $result.assertions.Count -ne 11) {throw 'Visual appearance report omitted or duplicated a planned case.'}
    $result.case_ids=$script:visualAppearanceCases;$result.case_count=11;$result.expected_case_count=11
    $result.status='passed';$result.normal_exit=$true
}
