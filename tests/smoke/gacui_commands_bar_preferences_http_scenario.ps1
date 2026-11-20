if ($CommandsBar) {
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    if (!$config.ContainsKey('App')) { $config.App=@{} }
    if (!$config.App.ContainsKey('Auto')) { $config.App.Auto=@{} }
    $config.App['Hotkey Migrations']=@('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','duplicate -> split') | ForEach-Object { @{string=$_} }
    if (!$config.ContainsKey('Subtitle')) { $config.Subtitle=@{} }
    if (!$config.Subtitle.ContainsKey('Edit Box')) { $config.Subtitle['Edit Box']=@{} }
    $config.App.Auto.Save=$false
    $config.App.Auto['Save on Every Change']=$false
    $config.Subtitle['Edit Box']['Command Buttons']=@{Enabled=$true;Commands=@(
        @{string='gacui/edit/discard|Discard staged timing once'}, @{string=''},
        @{string='edit/line/duplicate|Duplicate selected event once'}, @{string='gacui/audio/zoom-in|Zoom audio viewport once'},
        @{string='video/frame/next|Advance video exactly one frame'}, @{string='am/manager|Open Automation manager once'},
        @{string='legacy/unknown|Unavailable preserved command'}, @{string='edit/line/duplicate|Repeated command remains distinct'})}
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    if ($CommandsBarLegacy) {
        $config.Subtitle['Edit Box']['Command Buttons'].Commands=' edit/undo ; - ; legacy/unknown , edit/undo '
        $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    }
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'), '{"Default":{"app/options":["Alt-O"],"legacy/unknown":["Ctrl-F11"]},"Subtitle Grid":{"edit/line/duplicate":["Ctrl-F8"]},"Audio":{"gacui/audio/zoom-in":["Ctrl-F9"]}}')
    $script:commandBarSeed=@('gacui/edit/discard|Discard staged timing once','','edit/line/duplicate|Duplicate selected event once','gacui/audio/zoom-in|Zoom audio viewport once','video/frame/next|Advance video exactly one frame','am/manager|Open Automation manager once','legacy/unknown|Unavailable preserved command','edit/line/duplicate|Repeated command remains distinct')
}
function CommandsBar-Capture([string] $Id,[string] $Target) {
    $s=Wait-State {param($s) $s.geometry_ready -and $(if($s.open) {$s.capture_native.preferences_attached} else {$s.capture_native.owner_attached})}
    $snapshot=Srt-Snapshot $s
    $title=[string]$s.targets.$Target.window_title
    $before=$s.captureDone; $nativeBefore=$s.capture_native.triggers; $keyUpsBefore=$s.capture_native.key_ups
    Key $Target 'F10'
    $s=Wait-State {param($s) $s.captureDone -eq ($before+1) -and $s.capture_native.triggers -eq ($nativeBefore+1) -and $s.capture_native.key_ups -gt $keyUpsBefore -and $s.capture_native.title -ceq $title -and $s.capture_native.source -ceq 'direct2d-final-composition'}
    $image="preferences-$($s.captureDone).bmp"
    $pixels=[IO.File]::ReadAllBytes((Join-Path $outputPath $image))
    if($pixels.Length -lt 54 -or $pixels[0] -ne 66 -or $pixels[1] -ne 77) {throw 'Renderer capture did not create a BMP artifact.'}
    $width=[BitConverter]::ToInt32($pixels,18); $height=[Math]::Abs([BitConverter]::ToInt32($pixels,22))
    if($width -ne $s.capture_native.width -or $height -ne $s.capture_native.height -or $width -le 0 -or $height -le 0 -or [BitConverter]::ToUInt16($pixels,28) -ne 32 -or $pixels.Length -ne (54+[int64]$width*$height*4)) {throw 'Renderer capture dimensions, format or pixel bytes differ from its observed texture.'}
    $colors=[Collections.Generic.HashSet[uint32]]::new()
    for($i=54;$i -lt $pixels.Length -and $colors.Count -lt 2;$i+=4) {$null=$colors.Add([BitConverter]::ToUInt32($pixels,$i))}
    if($colors.Count -lt 2) {throw 'Renderer capture has no usable surface content.'}
    Srt-Unchanged $s $snapshot
    $stateFile=Preferences-EvidenceFile ($Id+'Capture')
    $statePath=Join-Path $outputPath $stateFile
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($statePath))
    $s | ConvertTo-Json -Depth 40 | Set-Content $statePath -Encoding utf8NoBOM
    $result.screenshots += [ordered]@{case=$Id;image=$image;state=$stateFile;width=$width;height=$height;source=$s.capture_native.source;window_title=$title}
    return $s
}
function CommandsBar-Geometry($s) {
    if($s.command_bar.buttons.Count -ne 6) {throw 'Configured runtime button count differs during resize.'}
    foreach($button in $s.command_bar.buttons) {if(!(Contains-Bounds $s.command_bar.row.bounds $button.geometry.bounds)) {throw 'Wrapped button escaped the real flow row bounds.'}}
    for($i=0;$i -lt $s.command_bar.buttons.Count;$i++) {
        $a=$s.command_bar.buttons[$i].geometry.bounds
        for($j=$i+1;$j -lt $s.command_bar.buttons.Count;$j++) {
            $b=$s.command_bar.buttons[$j].geometry.bounds
            if($a.x1 -lt $b.x2 -and $b.x1 -lt $a.x2 -and $a.y1 -lt $b.y2 -and $b.y1 -lt $a.y2) {throw 'Wrapped command buttons overlap.'}
        }
    }
    $row=$s.command_bar.row.bounds
    foreach($target in @('body','grid')) {
        $b=$s.targets.$target.bounds
        if($row.x1 -lt $b.x2 -and $b.x1 -lt $row.x2 -and $row.y1 -lt $b.y2 -and $b.y1 -lt $row.y2) {throw 'Wrapped row overlaps the body or subtitle grid.'}
    }
}
function CommandsBar-ExerciseResizedOwner($State) {
    CommandsBar-Geometry $State
    $resolved=Resolve-Target 'commandBar3'
    $s=$resolved.state
    CommandsBar-Geometry $s
    $native=$session.CommandsBarOwnerClient([string]$resolved.target.window_title)
    if(($s.native_client_size -join ',') -cne "$($native[2]),$($native[3])" -or
        ($s.logical_client_size -join ',') -cne ($State.logical_client_size -join ',')) {throw 'Resized Controls and owned native client have different allocations.'}
    $logicalClient=@{x1=0;y1=0;x2=$s.logical_client_size[0];y2=$s.logical_client_size[1]}
    foreach($button in $s.command_bar.buttons) {
        if(!$button.geometry.visible -or !(Contains-Bounds $logicalClient $button.geometry.bounds)) {throw 'A visible Commands Bar item escaped its client after resize.'}
    }
    $snapshot=Hotkeys-DocumentSnapshot $s
    $next=$s.video.frame+1
    $center=$resolved.target.center
    $null=Request 'IO' $resolved.id "!LeftClick:$($center[0]),$($center[1])"
    $after=Wait-State {param($s) $s.video.frame -eq $next -and $s.video.requested -eq $next -and $s.video.drawn -and !$s.video.pending}
    if((Hotkeys-DocumentSnapshot $after) -cne $snapshot) {throw 'Resized Commands Bar button changed the document.'}
    return [ordered]@{window_id=$resolved.id; hwnd=$native[0]; actual_os_dpi=$native[1]; logical=@($s.logical_client_size); native_client=@($native[2],$native[3]); row=$s.command_bar.row.bounds; video_frame=$after.video.frame}
}
function CommandsBar-WithoutConfig([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    $null=$config.Subtitle.'Edit Box'.Remove('Command Buttons')
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function CommandsBar-Entries($State,[string[]] $Expected,[bool] $Enabled,[switch] $Disk) {
    if((ConvertTo-Json -InputObject @($State.command_bar.entries) -Compress) -cne (ConvertTo-Json -InputObject @($Expected) -Compress) -or $State.command_bar.enabled -ne $Enabled) {throw ('Complete ordered Commands Bar entries/enabled differ: expected='+(ConvertTo-Json -InputObject @($Expected) -Compress)+' actual='+(ConvertTo-Json -InputObject @($State.command_bar.entries) -Compress)+' enabled='+$State.command_bar.enabled)}
    if($Disk) {
        $stored=([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json).Subtitle.'Edit Box'.'Command Buttons'
        if($stored.Enabled -ne $Enabled -or (ConvertTo-Json -InputObject @($stored.Commands | ForEach-Object {$_.string}) -Compress) -cne (ConvertTo-Json -InputObject @($Expected) -Compress)) {throw 'Saved Commands Bar ordered list or enabled differs from literal oracle.'}
    }
}
function CommandsBar-Page {
    $null=Open-Preferences
    Click 'page:commandsBar'
    return Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq 8 -and $s.targets.commandButtonList}
}
function CommandsBar-Select([int] $Index) {
    Click 'commandButtonList'; Key 'commandButtonList' 'Home'
    $null=Wait-State {param($s) $s.command_bar_ui.selected -eq 0}
    for($i=0;$i -lt $Index;$i++) {
        Key 'commandButtonList' 'Down'
        $expectedSelection=$i+1
        $null=Wait-State {param($s) $s.command_bar_ui.selected -eq $expectedSelection}
    }
    return Wait-State {param($s) $s.command_bar_ui.selected -eq $Index}
}
function CommandsBar-Edit([int] $Index,[string] $Display,[string] $Command) {
    $null=CommandsBar-Select $Index; Click 'commandButtonEdit'
    $null=Wait-State {param($s) $s.command_bar_ui.commandButtonDisplayName.enabled -and $s.command_bar_ui.commandButtonCommand.enabled}
    Text 'commandButtonDisplayName' $Display; Text 'commandButtonCommand' $Command
    return Wait-State {param($s) $s.command_bar_ui.commandButtonDisplayName.value -ceq $Display -and $s.command_bar_ui.commandButtonCommand.value -ceq $Command}
}
function CommandsBar-Finish {
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Commands Bar fixture did not complete normal exit.'}
}
function CommandsBar-Restart([string] $Phase) {
    $currentImages=@($result.screenshots | Where-Object { [IO.Path]::GetFileName([string]$_.image) -ceq [string]$_.image -and (Test-Path -LiteralPath (Join-Path $outputPath $_.image)) })
    CommandsBar-Finish
    Hotkeys-ArchiveProcess ('commands-bar-'+$Phase)
    foreach($image in $currentImages) { $image.image='hotkeys-process-commands-bar-'+$Phase+'/'+$image.image }
    $session.Dispose()
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    return Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
}
function CommandsBar-Barrier {
    $s=Wait-State {param($s) $true}; $sequence=$s.owner_key_sequence
    Key 'body' 'SHIFT'
    return Wait-State {param($s) $s.owner_key_sequence -gt $sequence -and $s.owner_last_chord -ceq ''}
}
function Run-CommandsBar {
    $result.screenshots=@()
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    if ($CommandsBarLegacy) {
        Preferences-Evidence 'CommandsBarLegacyStringRealStartupObserved' $s
        CommandsBar-Entries $s @('edit/undo','','legacy/unknown','edit/undo') $true
        $s=CommandsBar-Page
        if($s.command_bar_ui.rows.Count -ne 4 -or $s.command_bar_ui.rows[1][2] -cne 'Separator') { throw 'Legacy startup rows differ from literal four-row oracle.' }
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}
        CommandsBar-Finish; $result.status='passed'; $result.normal_exit=$true; return
    }
    CommandsBar-Entries $s $script:commandBarSeed $true -Disk
    if($s.command_bar.buttons.Count -ne 6 -or $s.command_bar.buttons[5].command -cne 'edit/line/duplicate' -or $s.command_bar.buttons[5].caption -cne 'Repeated command remains distinct' -or @($s.command_bar.buttons | Where-Object command -ceq 'legacy/unknown').Count -ne 0) {throw 'Runtime must skip unavailable commands and preserve distinct duplicate buttons.'}
    Preferences-Evidence 'CommandsBarTypedListPreservesSeparatorUnknownDuplicateAndCustomLabels' $s
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-config-before-apply.json'),$store)
    $s=CommandsBar-Page
    $s=CommandsBar-Capture 'CommandsBarNativeDetailsThreeColumns' 'commandButtonList'
    Preferences-Evidence 'CommandsBarNativeDetailsThreeColumns' $s
    $insets=$s.command_bar_ui.payload_insets
    if(@($insets.PSObject.Properties).Count -ne 8 -or ($insets.commandButtonList -join ',') -cne '0,4,0,4' -or ($insets.commandButtonCommandChoice -join ',') -cne '110,0,0,0') {throw 'Commands Bar list or command choice lost its independently positioned payload inset.'}
    foreach($name in @('commandButtonNew','commandButtonSeparator','commandButtonEdit','commandButtonDelete','commandButtonUp','commandButtonDown')) {
        if(($insets.$name -join ',') -cne '2,0,2,0') {throw "Commands Bar payload inset differs for $name."}
    }
    Preferences-Evidence 'CommandsBarAllEightPayloadInsetsSurviveEazyLayout' $s
    if($s.command_bar_ui.rows.Count -ne 8 -or $s.command_bar_ui.rows[1][1] -cne '-' -or $s.command_bar_ui.rows[1][2] -cne 'Separator' -or $s.command_bar_ui.rows[6][2] -cne 'Unknown command' -or $s.command_bar_ui.rows[2][2] -cne 'Duplicate the selected lines' -or $s.command_bar_ui.rows[7][2] -cne 'Duplicate the selected lines' -or $s.command_bar_ui.rows[3][2] -cne 'Zoom in on the audio display') {throw 'Native details list must expose independent display/command/description values.'}
    $null=CommandsBar-Select 0
    $s=Wait-State {param($s) !$s.command_bar_ui.commandButtonUp.enabled -and $s.command_bar_ui.commandButtonDown.enabled}
    Click 'commandButtonUp'; $s=CommandsBar-Select 7
    if(!$s.command_bar_ui.commandButtonUp.enabled -or $s.command_bar_ui.commandButtonDown.enabled) {throw 'Move boundary enablement is incorrect.'}
    Click 'commandButtonDown'
    $s=CommandsBar-Edit 6 'Changed unavailable label Ω' 'legacy/new-unknown'
    if($s.command_bar_ui.rows[6][0] -cne 'Changed unavailable label Ω' -or $s.command_bar_ui.rows[6][1] -cne 'legacy/new-unknown' -or $s.command_bar_ui.rows[6][2] -cne 'Unknown command') {throw 'Edit did not update all three details columns.'}
    $commandHelp=@{'edit/line/duplicate'=$s.command_bar_ui.rows[2][2];'gacui/audio/zoom-in'=$s.command_bar_ui.rows[3][2]}
    $hotkeyBytes=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))
    Click 'page:hotkeys'; $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq 9 -and $s.targets.hotkeySearch}
    foreach($command in @('edit/line/duplicate','gacui/audio/zoom-in')) {
        $rows=@($s.hotkey_ui.rows | Where-Object { $_.Count -ge 3 -and $_[1] -ceq $command })
        if($rows.Count -ne 1 -or $rows[0][2] -cne $commandHelp[$command]) {throw ('Hotkeys and Commands Bar help differ for '+$command)}
    }
    $optionsRows=@($s.hotkey_ui.rows | Where-Object { $_.Count -ge 3 -and $_[1] -ceq 'app/options' })
    $unknownRows=@($s.hotkey_ui.rows | Where-Object { $_.Count -ge 3 -and $_[1] -ceq 'legacy/unknown' })
    if($optionsRows.Count -ne 1 -or $optionsRows[0][2] -cne 'Configure Aegisub' -or $unknownRows.Count -ne 1 -or $unknownRows[0][2] -cne 'No host label available') {throw 'Hotkeys static command help or unavailable-command fallback differs.'}
    Preferences-Evidence 'CommandsBarAndHotkeysShareExactHelpWithPendingCommandEdit' $s
    Click 'page:commandsBar'; $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq 8 -and $s.targets.commandButtonList}
    if($s.command_bar_ui.rows[6][0] -cne 'Changed unavailable label Ω' -or $s.command_bar_ui.rows[6][1] -cne 'legacy/new-unknown' -or $s.command_bar_ui.rows[6][2] -cne 'Unknown command' -or !$s.fields.apply_enabled -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) -cne $hotkeyBytes) {throw 'Cross-page help inspection changed or committed the pending form or saved configuration.'}
    Preferences-Evidence 'CommandsBarPendingEditSurvivesHotkeysHelpInspectionWithoutWrites' $s
    Click 'commandButtonNew'; $s=Wait-State {param($s) $s.command_bar_ui.rows.Count -eq 9 -and $s.command_bar_ui.commandButtonDisplayName.enabled}
    Text 'commandButtonDisplayName' 'New redo'; Text 'commandButtonCommand' 'edit/redo'
    Click 'commandButtonUp'; $s=Wait-State {param($s) $s.command_bar_ui.selected -eq 7 -and $s.command_bar_ui.rows[7][1] -ceq 'edit/redo'}
    Click 'commandButtonDown'; $s=Wait-State {param($s) $s.command_bar_ui.selected -eq 8 -and $s.command_bar_ui.rows[8][1] -ceq 'edit/redo'}
    Click 'commandButtonSeparator'; $s=Wait-State {param($s) $s.command_bar_ui.rows.Count -eq 10 -and $s.command_bar_ui.rows[9][2] -ceq 'Separator' -and !$s.command_bar_ui.commandButtonDisplayName.enabled}
    Click 'commandButtonDelete'; $s=Wait-State {param($s) $s.command_bar_ui.rows.Count -eq 9}
    Click 'commandButtonsEnabled'
    CommandsBar-Entries $s $script:commandBarSeed $true
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed config bytes.'}
    CommandsBar-Entries $s $script:commandBarSeed $true -Disk
    Preferences-Evidence 'CommandsBarNativeNewSeparatorEditDeleteMoveBoundariesCancelPreservesBytes' $s
    $s=CommandsBar-Page; $s=CommandsBar-Edit 6 'Edited unavailable Ω' 'legacy/edited'
    Click 'apply'; $expected=@($script:commandBarSeed); $expected[6]='legacy/edited|Edited unavailable Ω'
    $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.command_bar.entries[6] -ceq $expected[6]}
    CommandsBar-Entries $s $expected $true -Disk
    $afterApply=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-config-after-apply.json'),$afterApply)
    $applyDiff=Preferences-ConfigDiff $store $afterApply
    $unrelatedDiff=Preferences-ConfigDiff (CommandsBar-WithoutConfig $store) (CommandsBar-WithoutConfig $afterApply)
    [ordered]@{all_change_count=$applyDiff.Count;all_changes=$applyDiff;unrelated_change_count=$unrelatedDiff.Count;unrelated_changes=$unrelatedDiff} | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'commands-bar-config-apply-diff.json') -Encoding utf8NoBOM
    if((CommandsBar-WithoutConfig $afterApply) -cne (CommandsBar-WithoutConfig $store)) {throw 'Commands Bar Apply changed unrelated config tree.'}
    $null=CommandsBar-Edit 6 'OK unavailable Ω' 'legacy/ok-saved'
    $expected[6]='legacy/ok-saved|OK unavailable Ω'
    Click 'commandButtonsEnabled'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and !$s.command_bar.enabled -and !$s.command_bar.row.visible}
    CommandsBar-Entries $s $expected $false -Disk
    $s=CommandsBar-Page
    if($s.command_bar_ui.commandButtonsEnabled.value -cne 'false' -or $s.command_bar_ui.rows[6][0] -cne 'OK unavailable Ω' -or $s.fields.apply_enabled) {throw 'Reopened form did not load applied list/disabled state.'}
    Click 'commandButtonsEnabled'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.command_bar.enabled -and $s.command_bar.row.visible}
    $s=CommandsBar-Restart 'edited'
    CommandsBar-Entries $s $expected $true -Disk
    Preferences-Evidence 'CommandsBarApplyOkToggleReopenFreshRestartPersistExactList' $s
    Click 'commandBar0'; $s=CommandsBar-Barrier
    if($s.loaded -or $s.modified -or $s.draft -or $s.command_bar.buttons[0].enabled) {throw 'Disabled discard button executed against empty document.'}
    Preferences-Evidence 'CommandsBarDisabledButtonNativeClickHasNoDocumentEffect' $s
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass'); Click 'fileAccept'; $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    Text 'body' 'Commands Bar body Ω😀'
    Text 'actor' 'Commands Bar actor Ω'; Key 'actor' 'Enter'
    $null=Wait-State {param($s) !$s.draft -and $s.events[0].Contains(',Commands Bar actor Ω,') -and $s.events[0].EndsWith(',Commands Bar body Ω😀')}
    Text 'start' '0:00:00.85'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:00.85'}; $snapshot=Srt-Snapshot $s
    $null=CommandsBar-Page; Click 'commandBar0'; $s=CommandsBar-Barrier
    Srt-Unchanged $s $snapshot
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Srt-Unchanged $s $snapshot
    Preferences-Evidence 'CommandsBarModalPreferencesBlocksNativeOwnerClickPreservesComplexDraft' $s
    $events=@($s.events); $revision=$s.revision
    Click 'commandBar0'; $s=Wait-State {param($s) !$s.draft -and $s.owner_fields.start -ceq '0:00:01.00'}
    if($s.revision -ne $revision -or ($s.events -join "`n") -cne ($events -join "`n") -or
        $s.owner_fields.actor -cne 'Commands Bar actor Ω' -or $s.owner_fields.body -cne 'Commands Bar body Ω😀' -or $s.command_bar.buttons[0].enabled) {
        throw 'Discard staged timing changed committed content, history or command eligibility.'
    }
    Preferences-Evidence 'CommandsBarDiscardRestoresTimingAndPreservesLiveEdits' $s
    Click 'gridRow0'; $s=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0'}
    $before=@($s.events); $rev=$s.revision
    Click 'commandBar1'; $s=Wait-State {param($s) $s.events.Count -eq ($before.Count+1) -and $s.revision -gt $rev}
    $duplicated=@($before[0],$before[0])+@($before | Select-Object -Skip 1)
    if(($s.events -join "`n") -cne ($duplicated -join "`n") -or $s.active -ne 1 -or ($s.grid.selected -join ',') -cne '1') {throw 'Grid command button did not duplicate exactly selected event once.'}
    Preferences-Evidence 'CommandsBarGridDuplicateClickCreatesExactlyOneSelectedCopy' $s
    Click 'hotkeyAudioBlank'; $s=Wait-State {param($s) $s.hotkey_audio.loaded -and !$s.hotkey_audio.opening}
    $audioSnapshot=Srt-Snapshot $s; $span=[int64][Math]::Floor(($s.hotkey_audio.end-$s.hotkey_audio.start)*0.5)
    $first=[int64][Math]::Max(0,[Math]::Floor(($s.hotkey_audio.start+$s.hotkey_audio.end-$span)/2))
    Click 'commandBar2'; $s=Wait-State {param($s) $s.hotkey_audio.start -eq $first -and $s.hotkey_audio.end -eq ($first+$span)}
    Srt-Unchanged $s $audioSnapshot
    Preferences-Evidence 'CommandsBarAudioZoomClickChangesExactViewportOnceOnly' $s
    Click 'discardDraft'; $null=Wait-State {param($s) !$s.draft}
    $s=Wait-State {param($s) !$s.draft -and !$s.open -and $s.geometry_ready}
    $menuBaseline=Srt-Snapshot $s
    $menuTarget=Resolve-Target 'videoMenu'
    $null=Request 'IO' $menuTarget.id "!MouseMove:$($menuTarget.target.center[0]),$($menuTarget.target.center[1])"
    $s=Wait-State {
        param($s)
        $tree=(Request 'Controls') | ConvertFrom-Json
        return @($tree.Popups).Count -eq 0
    }
    Srt-Unchanged $s $menuBaseline
    Preferences-Evidence 'CommandsBarVideoMenuStartsWithoutTooltipAndPreservesCompleteDocument' $s
    Click 'videoMenu'; $null=Wait-State {param($s) $s.targets.dummyOpen}; Click 'dummyOpen'; $null=Wait-State {param($s) $s.video.dummy_open}
    foreach($entry in @(@('dummyWidth','317'),@('dummyHeight','239'),@('dummyFps','29.97'),@('dummyFrames','73'))) {Text $entry[0] $entry[1]}
    Click 'dummyaccept'; $s=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.frames -eq 73 -and $s.video.drawn -and !$s.video.pending}
    $videoSnapshot=Hotkeys-DocumentSnapshot $s; $next=$s.video.frame+1
    Click 'commandBar3'; $s=Wait-State {param($s) $s.video.frame -eq $next -and $s.video.requested -eq $next -and $s.video.drawn -and !$s.video.pending}
    if((Hotkeys-DocumentSnapshot $s) -cne $videoSnapshot) {throw 'Video button changed document instead of only exactly next media frame.'}
    Preferences-Evidence 'CommandsBarVideoNextClickRequestsAndDrawsExactlyOneFrame' $s
    Click 'commandBar4'; $s=Wait-State {param($s) $s.command_bar_automation.open -and !$s.owner_enabled -and $s.targets.commandBarAutomationClose}
    if((Hotkeys-DocumentSnapshot $s) -cne $videoSnapshot) {throw 'Automation manager opening changed the document.'}
    Click 'commandBarAutomationClose'; $s=Wait-State {param($s) !$s.command_bar_automation.open -and $s.owner_enabled}
    Preferences-Evidence 'CommandsBarAutomationManagerClickOpensRealModalAndClosesNormally' $s
    $result.resize_checks=@()
    foreach($cycle in 1..2) {
        $wideLogicalWidth=$s.logical_client_size[0]; $wideNativeWidth=$s.native_client_size[0]
        $wideRowWidth=$s.command_bar.row.bounds.x2-$s.command_bar.row.bounds.x1
        $wideGridPublication=$s.grid.column_layout_publications
        $session.ResizeCommandsBarOwner(1100,960,[string]$s.targets.body.window_title)
        $s=Wait-State {param($s) $s.grid.column_layout_publications -gt $wideGridPublication -and $s.logical_client_size[0] -eq 1100 -and $s.logical_client_size[0] -lt $wideLogicalWidth -and $s.native_client_size[0] -lt $wideNativeWidth -and ($s.command_bar.row.bounds.x2-$s.command_bar.row.bounds.x1) -lt $wideRowWidth -and $s.command_bar.buttons.Count -eq 6 -and @($s.command_bar.buttons | ForEach-Object {$_.geometry.bounds.y1} | Select-Object -Unique).Count -ge 3}
        $narrow=CommandsBar-ExerciseResizedOwner $s
        if($cycle -eq 1) {
            $s=CommandsBar-Capture 'CommandsBarNarrowOwnerWrapsAllButtonsWithinExpandedFlowRow' 'body'
            Preferences-Evidence 'CommandsBarNarrowOwnerWrapsAllButtonsWithinExpandedFlowRow' $s
        }
        $narrowLogicalWidth=$s.logical_client_size[0]
        $narrowRowHeight=$s.command_bar.row.bounds.y2-$s.command_bar.row.bounds.y1
        $narrowGridPublication=$s.grid.column_layout_publications
        $session.ResizeCommandsBarOwner(1280,960,[string]$s.targets.body.window_title)
        $s=Wait-State {param($s) $s.grid.column_layout_publications -gt $narrowGridPublication -and $s.logical_client_size[0] -eq 1280 -and $s.logical_client_size[0] -gt $narrowLogicalWidth -and ($s.command_bar.row.bounds.y2-$s.command_bar.row.bounds.y1) -lt $narrowRowHeight}
        $wide=CommandsBar-ExerciseResizedOwner $s
        if($wide.window_id -cne $narrow.window_id -or $wide.hwnd -ne $narrow.hwnd -or $wide.actual_os_dpi -ne $narrow.actual_os_dpi) {throw 'Commands Bar resize changed the observed owner window or DPI.'}
        if($cycle -eq 1) { Preferences-Evidence 'CommandsBarWideRestoreReturnsRowHeightAndKeepsEditorGridSeparated' $s }
        else {
            foreach($field in @('logical','native_client','row')) {
                if(($result.resize_checks[0].narrow[$field] | ConvertTo-Json -Compress) -cne ($narrow[$field] | ConvertTo-Json -Compress) -or
                    ($result.resize_checks[0].wide[$field] | ConvertTo-Json -Compress) -cne ($wide[$field] | ConvertTo-Json -Compress)) {throw "Repeated Commands Bar resize changed $field."}
            }
        }
        $result.resize_checks+=@{cycle=$cycle;narrow=$narrow;wide=$wide}
    }
    $null=CommandsBar-Page; $null=CommandsBar-Edit 6 'Pending restore' 'legacy/pending'
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.command_bar_ui.rows[6][1] -ceq 'legacy/pending'}; CommandsBar-Entries $s $expected $true -Disk
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and !$s.fields.apply_enabled -and !$s.command_bar.enabled}
    CommandsBar-Entries $s @('') $false -Disk
    Click 'cancel'; $s=CommandsBar-Restart 'restored'; CommandsBar-Entries $s @('') $false -Disk
    Preferences-Evidence 'CommandsBarRestoreNoPreservesPendingYesImmediateDefaultsSurviveCancelRestart' $s
    foreach($partition in @(@('EmptyList',@(),@()),@('LegacyString',' edit/undo ; - ; legacy/unknown , edit/undo ',@('edit/undo','','legacy/unknown','edit/undo')))) {
        CommandsBar-Finish; Hotkeys-ArchiveProcess ('commands-bar-'+$partition[0]); $session.Dispose()
        $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
        $config.Subtitle['Edit Box']['Command Buttons']=@{Enabled=$true;Commands=$partition[1]}
        $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
        $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
        $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
        CommandsBar-Entries $s $partition[2] $true
        if($partition[0] -ceq 'EmptyList' -and $s.command_bar.buttons.Count -ne 0) {throw 'Valid empty list created a runtime command button.'}
        if($partition[0] -ceq 'LegacyString' -and ($s.command_bar.buttons.Count -ne 2 -or $s.command_bar.buttons[0].command -cne 'edit/undo' -or $s.command_bar.buttons[1].command -cne 'edit/undo')) {throw 'Legacy string did not preserve duplicate buttons while skipping the unknown command.'}
        $s=CommandsBar-Page
        if($s.command_bar_ui.rows.Count -ne $partition[2].Count) {throw 'Real loader legacy/empty profile did not appear exactly in editable details list.'}
        Click 'cancel'; $s=Wait-State {param($s) !$s.open}
        Preferences-Evidence ('CommandsBar'+$partition[0]+'UsesRealStartupLoaderWithoutDefaultFallback') $s
    }
    CommandsBar-Finish
    $result.status='passed'; $result.normal_exit=$true
}
