if ($PerspectivePreferences) {
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Tool')) {$config.Tool=@{}}
    if(!$config.Tool.ContainsKey('Visual')) {$config.Tool.Visual=@{}}
    if(!$config.Tool.Visual.ContainsKey('Nudge')) {$config.Tool.Visual.Nudge=@{}}
    $config.Tool.Visual.Perspective=@{'Fit Text'=$true;'Best Fit'=$false;'Fax Frz Only'=$false;'Decimal Places'=4;'Shape Tolerance'=0.1}
    $config.Tool.Visual.Nudge['Perspective Step']=1.0
    $config.Tool.Visual.Nudge['Perspective Step Large']=10.0
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}

function PerspectivePreferences-Case([string] $Id,$State) {
    if($Id -cnotmatch '^Perspective[A-Za-z0-9]+$' -or $Id -cin $script:perspectivePreferencesCases) {throw 'Perspective case IDs must be unique and report safe.'}
    $script:perspectivePreferencesCases += $Id
    if((VisualNudge-Owner $State) -cne $script:perspectivePreferencesOwner) {throw 'Perspective preferences changed the complete document, history, selection or pending editor draft.'}
    Preferences-Evidence $Id $State
}

function PerspectivePreferences-Page {
    $null=Open-Preferences
    Click 'page:visualTools'
    return Ensure-Target 'previewValue066'
}

function PerspectivePreferences-Options($State,[bool] $Custom,[bool] $BestFit=$Custom) {
    $expected=if($Custom) {@($false,$BestFit,$true,6,0.375,2.25,37.5)} else {@($true,$false,$false,4,0.1,1.0,10.0)}
    $live=$State.options.visual_perspective
    $values=@($live.fit_text,$live.best_fit,$live.fax_frz_only,$live.decimal_places,$live.shape_tolerance)+@($live.nudge_steps)
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    $disk=@($config.Tool.Visual.Perspective['Fit Text'],$config.Tool.Visual.Perspective['Best Fit'],$config.Tool.Visual.Perspective['Fax Frz Only'],$config.Tool.Visual.Perspective['Decimal Places'],$config.Tool.Visual.Perspective['Shape Tolerance'],$config.Tool.Visual.Nudge['Perspective Step'],$config.Tool.Visual.Nudge['Perspective Step Large'])
    if($values.Count -ne 7 -or $disk.Count -ne 7) {throw 'Perspective evidence must include all seven actual options.'}
    for($i=0;$i -lt 7;$i++) {
        if($values[$i] -ne $expected[$i] -or $disk[$i] -ne $expected[$i]) {throw 'Live or persisted Perspective option differs from its independent literal.'}
    }
}

function Run-PerspectivePreferences {
    $script:perspectivePreferencesCases=@()
    $names=@('Decimals','Tolerance','Step','LargeStep')
    $controls=@('previewValue068','previewValue069','previewValue076','previewValue077')
    $minimums=@(0,0.001,0.01,0.01)
    $maximums=@(6,100,1000,1000)
    $steps=@(1,0.1,0.1,0.1)
    $steppedMinimums=@(1,0.101,0.11,0.11)
    $steppedMaximums=@(5,99.9,999.9,999.9)
    $places=@(0,3,2,2)
    $defaults=@(4,0.1,1,10)
    $invalids=@(@('-1','7','1.5','oopsΩ'),@('0','100.001','0.0001','oopsΩ'),@('0','1000.01','0.001','oopsΩ'),@('0','1000.01','0.001','oopsΩ'))
    $result.screenshots=@()
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    Text 'body' 'Perspective settings Ω😀 café العربية'
    $null=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Perspective settings Ω😀 café العربية'}
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending actor Ω';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,2'}
    $script:perspectivePreferencesOwner=VisualNudge-Owner $s
    $expectedEvents=@($s.events)
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'perspective-before-config.json'),$store)
    $s=PerspectivePreferences-Page
    PerspectivePreferences-Options $s $false
    $fields=$s.fields.visual_perspective
    if(!$fields.fit_text.selected -or $fields.best_fit.selected -or $fields.fax_frz_only.selected -or !$fields.fit_text.enabled -or !$fields.best_fit.enabled -or !$fields.fax_frz_only.enabled -or $fields.numeric.Count -ne 4 -or $s.fields.apply_enabled) {throw 'Initial Perspective policy controls differ from their independent defaults.'}
    for($i=0;$i -lt 4;$i++) {
        $f=$fields.numeric[$i]
        if($f.name -cne $controls[$i] -or !$f.enabled -or !$f.valid -or $f.minimum -ne $minimums[$i] -or $f.maximum -ne $maximums[$i] -or $f.step -ne $steps[$i] -or $f.places -ne $places[$i] -or $f.default -ne $defaults[$i] -or [double]$f.text -ne $defaults[$i]) {throw 'Actual Perspective NumericSpinner contract differs from wx limits and defaults.'}
    }
    $s=Ensure-Target 'visualPerspectiveBestFit';$s=Capture-Layout $s
    $image='preferences-'+$s.captureDone+'.bmp'
    if(!(Test-Path -LiteralPath (Join-Path $outputPath $image))) {throw 'Perspective native screenshot is missing.'}
    $result.screenshots += [ordered]@{case='PerspectiveNativeControlsAndComplexOwner';image=$image;state=(Preferences-EvidenceFile 'PerspectiveNativeControlsAndComplexOwner')}
    PerspectivePreferences-Case 'PerspectiveNativeControlsAndComplexOwner' $s
    for($i=0;$i -lt 4;$i++) {
        for($partition=0;$partition -lt 4;$partition++) {
            $invalid=$invalids[$i][$partition]
            Text $controls[$i] $invalid
            $s=Wait-State {param($s) $s.fields.visual_perspective.numeric[$i].text -ceq $invalid -and !$s.fields.visual_perspective.numeric[$i].valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
            if($s.fields.visual_perspective.numeric[$i].up -or $s.fields.visual_perspective.numeric[$i].down) {throw 'Invalid Perspective field left spinner arrows enabled.'}
            Click 'apply';Key $controls[$i] 'Enter'
            $s=Wait-State {param($s) $s.open -and $s.fields.visual_perspective.numeric[$i].text -ceq $invalid}
            PerspectivePreferences-Options $s $false
            if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Rejected Perspective field changed configuration bytes.'}
            $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('perspective-'+$names[$i]+'-invalid-'+$partition+'.json')) -Encoding utf8NoBOM
        }
        PerspectivePreferences-Case ('PerspectiveReject'+$names[$i]+'InvalidPartitions') $s
        Text $controls[$i] ([string]$minimums[$i]);Key $controls[$i] 'Down'
        $s=Wait-State {param($s) $s.fields.visual_perspective.numeric[$i].valid -and [double]$s.fields.visual_perspective.numeric[$i].text -eq $minimums[$i]}
        if($s.fields.visual_perspective.numeric[$i].down -or !$s.fields.visual_perspective.numeric[$i].up) {throw 'Perspective minimum arrow contract differs.'}
        Key $controls[$i] 'Up';$null=Wait-State {param($s) [double]$s.fields.visual_perspective.numeric[$i].text -eq $steppedMinimums[$i]}
        Text $controls[$i] ([string]$maximums[$i]);Key $controls[$i] 'Up'
        $s=Wait-State {param($s) $s.fields.visual_perspective.numeric[$i].valid -and [double]$s.fields.visual_perspective.numeric[$i].text -eq $maximums[$i]}
        if($s.fields.visual_perspective.numeric[$i].up -or !$s.fields.visual_perspective.numeric[$i].down) {throw 'Perspective maximum arrow contract differs.'}
        Key $controls[$i] 'Down';$s=Wait-State {param($s) [double]$s.fields.visual_perspective.numeric[$i].text -eq $steppedMaximums[$i]}
        PerspectivePreferences-Case ('Perspective'+$names[$i]+'InclusiveBoundsAndStep') $s
        Text $controls[$i] ([string]$defaults[$i])
    }
    Click 'previewValue066';Click 'previewValue067';Text 'previewValue069' '0.375';Click 'visualPerspectiveBestFit'
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    PerspectivePreferences-Options $s $false
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed complete Perspective configuration bytes.'}
    PerspectivePreferences-Case 'PerspectiveCancelPreservesBytesAndOwner' $s
    $s=PerspectivePreferences-Page
    Click 'previewValue066';Click 'previewValue067'
    Text 'previewValue068' '6';Text 'previewValue069' '0.375';Text 'previewValue076' '2.25';Text 'previewValue077' '37.5'
    Click 'visualPerspectiveBestFit'
    $s=Wait-State {param($s) $s.fields.visual_perspective.best_fit.selected -and !$s.fields.visual_perspective.fax_frz_only.enabled -and !$s.fields.visual_perspective.numeric[1].enabled -and $s.fields.apply_enabled}
    if(!$s.fields.visual_perspective.fax_frz_only.selected -or $s.fields.visual_perspective.numeric[1].text -cne '0.375' -or !$s.fields.visual_perspective.fit_text.enabled -or !$s.fields.visual_perspective.numeric[0].enabled) {throw 'Best Fit changed ignored values or disabled relevant policy controls.'}
    PerspectivePreferences-Options $s $false
    PerspectivePreferences-Case 'PerspectiveBestFitPreservesIgnoredDraft' $s
    Click 'apply';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    PerspectivePreferences-Options $s $true
    $applied=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $changes=Preferences-ConfigDiff $store $applied
    $keys=@('/Tool/Visual/Perspective/Fit Text','/Tool/Visual/Perspective/Best Fit','/Tool/Visual/Perspective/Fax Frz Only','/Tool/Visual/Perspective/Decimal Places','/Tool/Visual/Perspective/Shape Tolerance','/Tool/Visual/Nudge/Perspective Step','/Tool/Visual/Nudge/Perspective Step Large')
    if($changes.Count -ne 7 -or @($changes | Where-Object {$_.path -cnotin $keys -or !$_.before_present -or !$_.after_present}).Count) {throw 'Perspective Apply changed a key outside its seven existing options.'}
    $changes | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'perspective-apply-diff.json') -Encoding utf8NoBOM
    PerspectivePreferences-Case 'PerspectiveApplyExactlySevenKeys' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$s=PerspectivePreferences-Page
    if(!$s.fields.visual_perspective.best_fit.selected -or !$s.fields.visual_perspective.fax_frz_only.selected -or $s.fields.visual_perspective.fax_frz_only.enabled -or $s.fields.visual_perspective.numeric[1].enabled -or [double]$s.fields.visual_perspective.numeric[1].text -ne 0.375) {throw 'Reopen lost the Best Fit policy or its ignored values.'}
    PerspectivePreferences-Case 'PerspectiveReopenLoadsIgnoredValues' $s
    Click 'visualPerspectiveBestFit';$s=Wait-State {param($s) !$s.fields.visual_perspective.best_fit.selected -and $s.fields.visual_perspective.fax_frz_only.enabled -and $s.fields.visual_perspective.numeric[1].enabled}
    if(!$s.fields.visual_perspective.fax_frz_only.selected -or [double]$s.fields.visual_perspective.numeric[1].text -ne 0.375) {throw 'Leaving Best Fit changed ignored draft values.'}
    Click 'apply';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    PerspectivePreferences-Options $s $true $false
    $accepted=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $changes=Preferences-ConfigDiff $applied $accepted
    if($changes.Count -ne 1 -or $changes[0].path -cne '/Tool/Visual/Perspective/Best Fit' -or $changes[0].after_value -ne $false) {throw 'Leaving Best Fit overwrote saved values beyond its own policy flag.'}
    PerspectivePreferences-Case 'PerspectiveDisableBestFitPreservesSavedValues' $s
    $generation=$s.generation
    Text 'previewValue069' '0.625';Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}
    if($s.fields.visual_perspective.numeric[1].text -cne '0.625' -or $s.generation -ne $generation -or !$s.fields.apply_enabled -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $accepted) {throw 'Restore No discarded the pending tolerance or changed persisted settings.'}
    PerspectivePreferences-Case 'PerspectiveRestoreNoPreservesDraftAndBytes' $s
    $scope=Without-LiveOptions $accepted -EditorPalette
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    PerspectivePreferences-Options $s $false
    $restored=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    if((Without-LiveOptions $restored -EditorPalette) -cne $scope -or !$s.fields.visual_perspective.fax_frz_only.enabled -or !$s.fields.visual_perspective.numeric[1].enabled) {throw 'Restore changed unrelated settings or retained Best Fit disabling.'}
    PerspectivePreferences-Case 'PerspectiveRestoreDefaultsAndOwner' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    if(($s.events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Perspective preferences changed committed events.'}
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Perspective fixture did not exit normally.'}
    $events=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($events -join "`n") -cne ($expectedEvents -join "`n")) {throw 'Final saved ASS differs from complete committed events.'}
    if($script:perspectivePreferencesCases.Count -ne 16 -or @($script:perspectivePreferencesCases | Sort-Object -Unique).Count -ne 16 -or $result.assertions.Count -ne 16) {throw 'Perspective report omitted or duplicated a planned case.'}
    $result.case_ids=$script:perspectivePreferencesCases;$result.case_count=16;$result.expected_case_count=16
    $result.status='passed';$result.normal_exit=$true
}
