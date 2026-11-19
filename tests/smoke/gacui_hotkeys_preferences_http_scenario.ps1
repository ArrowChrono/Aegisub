if ($Hotkeys) {
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('App')) {$config.App=@{}}
    if(!$config.App.ContainsKey('Auto')) {$config.App.Auto=@{}}
    $config.App['Hotkey Migrations']=@('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','visual_tool_shear','duplicate -> split') | ForEach-Object { @{string=$_} }
    $config.App.Auto.Save=$false
    $config.App.Auto['Save on Every Change']=$false
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $script:hotkeyInitialJson='{"Default":{"app/options":["Ctrl-Shift-P"],"gacui/edit/discard":["Ctrl-Shift-D"],"legacy/unknown":[{"modifiers":["Ctrl","Shift"],"key":"F12"}]},"Subtitle Edit Box":{"gacui/edit/discard":["Ctrl-Shift-D"]},"Subtitle Grid":{"edit/line/duplicate":["Ctrl-F8"]},"Audio":{"gacui/audio/zoom-in":["Ctrl-F9"]},"Video":{"video/frame/next":["Ctrl-F10"]},"Unknown Context":{"unknown/unavailable":["Ctrl-F11","Ctrl-F11"]}}'
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'), $script:hotkeyInitialJson)
    Copy-Item (Join-Path $outputPath 'profile/user/config.json') (Join-Path $outputPath 'hotkeys-seed-config.json')
    Copy-Item (Join-Path $outputPath 'profile/user/hotkey.json') (Join-Path $outputPath 'hotkeys-seed-map.json')
}
function Hotkeys-Normalized($Rows) {
    return (@($Rows | ForEach-Object { ConvertTo-Json -InputObject $_ -Compress }) | Sort-Object) -join "`n"
}
function Hotkeys-JsonRows([string] $Json) {
    $map=$Json | ConvertFrom-Json -AsHashtable
    $rows=[Collections.Generic.List[object]]::new()
    foreach($context in $map.Keys) { foreach($command in $map[$context].Keys) { foreach($key in $map[$context][$command]) {
        if($key -is [Collections.IDictionary]) { $key=(@($key.modifiers)+@($key.key)) -join '-' }
        $rows.Add(@($context,$command,[string]$key))
    } } }
    return ,$rows.ToArray()
}
function Hotkeys-Map($State, $Expected, [switch] $Disk) {
    if ((Hotkeys-Normalized $State.hotkey_map) -cne (Hotkeys-Normalized $Expected)) { throw 'Complete active hotkey map differs from independent expected rows, including duplicate and unavailable bindings.' }
    if($Disk) {
        $rows=Hotkeys-JsonRows ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')))
        $stored=@($Expected | Where-Object { $_[2].Length -gt 0 })
        if ((Hotkeys-Normalized $rows) -cne (Hotkeys-Normalized $stored)) { throw 'Complete saved hotkey map differs from independent expected rows.' }
    }
}
function Hotkeys-DocumentSnapshot($State) {
    return [ordered]@{owner=(Autosave-Snapshot $State);styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times;time_mode=$State.time_mode} | ConvertTo-Json -Depth 35 -Compress
}
function Hotkeys-DefaultOracle($State) {
    $rows=Hotkeys-JsonRows ([IO.File]::ReadAllText((Join-Path $repo 'src/libresrc/default_hotkey.json')))
    $rows += ,@('GacUI','gacui/edit/apply','Ctrl-Enter')
    $rows += ,@('GacUI','edit/redo','Ctrl-Shift-Z')
    Hotkeys-Map $State $rows -Disk
}
function Hotkeys-Evidence([string] $Id, $State) {
    $State | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    $result.assertions += $Id
}
function Hotkeys-Page([switch] $Empty) {
    Click 'preferencesToolbar'
    $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    Click 'page:hotkeys'
    return Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq 9 -and $s.targets.hotkeySearch}
}
function Hotkeys-Search([string] $Value) {
    Text 'hotkeySearch' $Value
    $null=Wait-State {param($s) $s.hotkey_ui.search -ceq $Value}
}
function Hotkeys-RowIndex($State, [string] $Value, [string] $Command) {
    for($i=0;$i -lt $State.hotkey_ui.rows.Count;$i++) {
        $row=$State.hotkey_ui.rows[$i]
        if($row[0] -ceq $Value -and (($Command -ceq '' -and $row.Count -eq 1) -or ($row.Count -ge 2 -and $row[1] -ceq $Command))) { return $i }
    }
    return -1
}
function Hotkeys-Row([string] $Value, [string] $Command='') {
    $s=Wait-State {param($s) (Hotkeys-RowIndex $s $Value $Command) -ge 0}
    $index=Hotkeys-RowIndex $s $Value $Command
    $list=Resolve-Target 'hotkeyList'
    $null=Request 'IO' $list.id "!LeftClick:$($list.target.center[0]),$($list.target.center[1])"
    $null=Request 'IO' $list.id '!KeyPress:Home'
    for($step=0;$step -lt $index;$step++) {$null=Request 'IO' $list.id '!KeyPress:Down'}
    return Wait-State {param($s) $s.hotkey_ui.new_enabled -and $s.hotkey_ui.selected_index -eq $index -and ((Hotkeys-RowIndex $s $Value $Command) -eq $index)}
}
function Hotkeys-Capture([string] $ChordInput, [string] $Expected) {
    Click 'hotkeyCapture'
    Key 'hotkeyCapture' $ChordInput
    $s=Wait-State {param($s) $s.open -and $s.hotkey_ui.capture_enabled -and $s.hotkey_ui.capture -ceq $Expected}
    Text 'hotkeyCommand' 'unknown/new-binding'
    return Wait-State {param($s) $s.hotkey_ui.command -ceq 'unknown/new-binding' -and $s.hotkey_ui.capture -ceq $Expected}
}
function Hotkeys-Finish {
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Hotkey fixture did not complete normal exit.'}
}
function Hotkeys-ArchiveProcess([string] $Phase) {
    if(!$session.Process.HasExited) { throw 'Archive requires a completed fixture process.' }
    $directory=[IO.Path]::GetFullPath((Join-Path $outputPath ('hotkeys-process-'+$Phase)))
    $root=[IO.Path]::GetFullPath($outputPath).TrimEnd([IO.Path]::DirectorySeparatorChar)+[IO.Path]::DirectorySeparatorChar
    if(!$directory.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)) {throw 'Process archive must stay inside this run artifact root.'}
    $null=New-Item -ItemType Directory -Path $directory
    $files=@(Get-ChildItem -LiteralPath $outputPath -File | Where-Object { $_.Name -match '^(state(?:-\d+)?\.json|fixture-result\.txt|final\.ass|preferences-\d+\.bmp)$' })
    foreach($file in $files) {
        $source=[IO.Path]::GetFullPath($file.FullName)
        $destination=[IO.Path]::GetFullPath((Join-Path $directory $file.Name))
        if(!$source.StartsWith($root,[StringComparison]::OrdinalIgnoreCase) -or !$destination.StartsWith($root,[StringComparison]::OrdinalIgnoreCase)) {throw 'Process observation move escaped the run artifact root.'}
        Move-Item -LiteralPath $source -Destination $destination
    }
    [ordered]@{phase=$Phase;process_id=$session.Process.Id;exit_code=$session.WaitForExit(5000);preserved_files=@($files.Name)} | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $directory 'process.json') -Encoding utf8NoBOM
}
function Run-Hotkeys {
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    $expected=Hotkeys-JsonRows $script:hotkeyInitialJson
    Hotkeys-Map $initial $expected
    $initialBytes=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))
    $s=Hotkeys-Page
    $insets=$s.hotkey_ui.payload_insets
    $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'hotkeys-payload-insets.json') -Encoding utf8NoBOM
    if(@($insets.PSObject.Properties).Count -ne 4 -or ($insets.hotkeyList -join ',') -cne '0,4,0,4') {throw 'Hotkeys list lost its independently positioned payload inset.'}
    foreach($name in @('hotkeyNew','hotkeyEdit','hotkeyDelete')) {
        if(($insets.$name -join ',') -cne '4,0,0,0') {throw "Hotkeys payload inset differs for $name."}
    }
    Hotkeys-Evidence 'HotkeysAllFourPayloadInsetsSurviveEazyLayout' $s
    if($s.hotkey_ui.rows[0][0] -cne 'Default' -or $s.hotkey_ui.new_enabled -or $s.hotkey_ui.edit_enabled -or $s.hotkey_ui.delete_enabled) {throw 'Context ordering or initial selection button states differ.'}
    $audioLabels=@($s.hotkey_ui.rows | Where-Object { $_.Count -ge 3 -and $_[1] -ceq 'gacui/audio/zoom-in' })
    if($audioLabels.Count -ne 1 -or $audioLabels[0][2] -cne 'Zoom in on the audio display') {throw 'A supported workspace audio command is missing its exact behavior help.'}
    $optionsHelp=@($s.hotkey_ui.rows | Where-Object { $_.Count -ge 3 -and $_[1] -ceq 'app/options' })
    if($optionsHelp.Count -ne 1 -or $optionsHelp[0][2] -cne 'Configure Aegisub') {throw 'The static app/options binding is missing shared command help.'}
    $unknownLabels=@($s.hotkey_ui.rows | Where-Object { $_.Count -ge 3 -and $_[1] -ceq 'legacy/unknown' })
    if($unknownLabels.Count -ne 1 -or $unknownLabels[0][2] -cne 'No host label available') {throw 'An unknown binding was dropped or mislabelled.'}
    Hotkeys-Evidence 'HotkeysSharedCommandHelpAndUnknownFallbackRetainAllBindings' $s
    Hotkeys-Evidence 'HotkeysOriginalToolbarEntryConstructsEditablePage' $s
    if($CaptureDialogs) { $s=Capture-Layout $s }
    Hotkeys-Search 'CTRL-SHIFT-P'
    $s=Wait-State {param($s) @($s.hotkey_ui.rows | Where-Object Count -gt 1).Count -eq 1 -and $s.hotkey_ui.rows[1][1] -ceq 'app/options'}
    Hotkeys-Search 'LEGACY/UNKNOWN'
    $s=Wait-State {param($s) @($s.hotkey_ui.rows | Where-Object Count -gt 1).Count -eq 1 -and $s.hotkey_ui.rows[1][0] -ceq 'Ctrl-Shift-F12'}
    $null=Hotkeys-Row 'Default'; Click 'hotkeyDelete'
    Hotkeys-Map (Wait-State {param($s) $true}) $expected
    Click 'hotkeyNew'
    $s=Wait-State {param($s) $s.hotkey_ui.capture_enabled -and $s.hotkey_ui.capture -ceq ''}
    if(@($s.hotkey_ui.rows | Where-Object { $_.Count -gt 1 -and $_[0] -ceq '' -and $_[1] -ceq '' }).Count -ne 1) {throw 'New under active filter did not expose a blank editable row.'}
    Hotkeys-Evidence 'HotkeysSearchUsesCommandAndChordAndFilteredNewRemainsVisible' $s
    foreach($sample in @(@('A','A','HotkeysCaptureBareLetter'),@('Shift+A','Shift-A','HotkeysCaptureShiftLetter'),@('Tab','Tab','HotkeysCaptureTab'),@('Shift+Tab','Shift-Tab','HotkeysCaptureShiftTab'),@('Ctrl','Ctrl-Control','HotkeysCaptureControl'),@('Shift','Shift-Shift','HotkeysCaptureShift'),@('Alt','Alt-Alt','HotkeysCaptureAlt'),@('Alt+A','Alt-A','HotkeysCaptureAltLetter'),@('Esc','Escape','HotkeysCaptureEscape'),@('Ctrl+Alt+Shift+F8','Ctrl-Alt-Shift-F8','HotkeysCaptureCombinedModifiersFunction'),@('Ctrl+Home','Ctrl-Home','HotkeysCaptureNamedNavigation'),@('Ctrl+Num 2','Ctrl-KP_2','HotkeysCaptureNumericKeypad'))) {
        $s=Hotkeys-Capture $sample[0] $sample[1]
        Hotkeys-Evidence $sample[2] $s
    }
    foreach($button in @(@('Mouse4','MouseBack','HotkeysCaptureBackMouse'),@('Mouse5','MouseForward','HotkeysCaptureForwardMouse'))) {
        Click 'hotkeyCapture'; $resolved=Resolve-Target 'hotkeyCapture'
        $null=Request 'IO' $resolved.id ("!"+$button[0]+"Click:"+$resolved.target.center[0]+','+$resolved.target.center[1])
        $s=Wait-State {param($s) $s.hotkey_ui.capture -ceq $button[1] -and $s.open}
        Text 'hotkeyCommand' 'unknown/new-binding'; $s=Wait-State {param($s) $s.hotkey_ui.capture -ceq $button[1]}
        Hotkeys-Evidence $button[2] $s
    }
    $s=Hotkeys-Capture 'Ctrl+Shift+F7' 'Ctrl-Shift-F7'
    Text 'hotkeyCommand' 'app/options'
    Hotkeys-Search ''
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    Hotkeys-Map $s $expected
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) -cne $initialBytes) {throw 'Cancel modified saved hotkey bytes.'}
    Hotkeys-Evidence 'HotkeysCancelDiscardsAllCapturedPendingChangesAndPreservesLegacyBytes' $s
    Click 'load'; $s=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass'); Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    Text 'body' 'Staged hotkey body Ω😀'; Text 'start' '0:00:00.85'; Text 'actor' 'Staged hotkey actor Ω'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.actor -ceq 'Staged hotkey actor Ω'}
    $snapshot=Srt-Snapshot $s
    $s=Hotkeys-Page; Hotkeys-Search 'app/options'
    $null=Hotkeys-Row 'Ctrl-Shift-P' 'app/options'; Click 'hotkeyEdit'
    Click 'hotkeyCapture'; Key 'hotkeyCapture' 'Ctrl+Shift+F7'
    $s=Wait-State {param($s) $s.hotkey_ui.capture -ceq 'Ctrl-Shift-F7'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'hotkey-foreign-context.txt'),'explicit post-snapshot external context')
    $s=Wait-State {param($s) @($s.hotkey_map | Where-Object {$_[0] -ceq 'Later foreign context'}).Count -eq 1}
    $expected=@($expected | ForEach-Object { if($_[0] -ceq 'Default' -and $_[1] -ceq 'app/options') {,@('Default','app/options','Ctrl-Shift-F7')} else {,$_} })
    $expected += ,@('Later foreign context','foreign/preserved','Ctrl-F24')
    Click 'apply'; $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.hotkey -ceq 'Ctrl-Shift-F7'}
    Hotkeys-Map $s $expected -Disk; Srt-Unchanged $s $snapshot
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json.3_1')) -cne $initialBytes) {throw 'The shared writer did not preserve the original legacy object config backup.'}

    Hotkeys-Evidence 'HotkeysApplyMergesOwnedContextsPreservesForeignUnknownDuplicatesAndComplexDraft' $s
    Click 'hotkeyCapture'; Key 'hotkeyCapture' 'Ctrl+Shift+F6'
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    Hotkeys-Map $s $expected -Disk; Srt-Unchanged $s $snapshot
    Click 'body'; Key 'body' 'Ctrl+Shift+F7'
    $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    Hotkeys-Map $s $expected -Disk; Srt-Unchanged $s $snapshot
    Hotkeys-Evidence 'HotkeysApplyThenFurtherEditCancelReopenAndActualBodyShortcutRetainAppliedMap' $s
    Click 'page:hotkeys'; $s=Wait-State {param($s) $s.layout.selected_page -eq 9}
    Hotkeys-Search 'unknown/unavailable'
    $null=Hotkeys-Row 'Ctrl-F11' 'unknown/unavailable'; Click 'hotkeyDelete'
    $s=Wait-State {param($s) @($s.hotkey_ui.rows | Where-Object { $_.Count -gt 1 -and $_[1] -ceq 'unknown/unavailable' }).Count -eq 1}
    $duplicateRemoved=$false; $afterDelete=@(foreach($row in $expected) {if(!$duplicateRemoved -and $row[0] -ceq 'Unknown Context' -and $row[1] -ceq 'unknown/unavailable') {$duplicateRemoved=$true} else {,$row}})
    Click 'accept'; $s=Wait-State {param($s) !$s.open}
    $expected=$afterDelete
    Hotkeys-Map $s $expected -Disk; Srt-Unchanged $s $snapshot
    Hotkeys-Evidence 'HotkeysDeleteOneDuplicateAndOkCommitPreserveAllOtherRowsAndDraft' $s
    Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}
    Text 'start' '0:00:00.65'; Text 'actor' 'Modal protected draft Ω'; $s=Wait-State {param($s) $s.draft -and $s.owner_fields.actor -ceq 'Modal protected draft Ω'}
    $hostBaseline=Srt-Snapshot $s
    $s=Hotkeys-Page
    foreach($binding in @(@('Ctrl-F8','edit/line/duplicate','Alt+F8','Alt-F8'),@('Ctrl-F9','gacui/audio/zoom-in','Alt+F9','Alt-F9'),@('Ctrl-F10','video/frame/next','Alt+Right','Alt-Right'),@('Ctrl-Shift-D','gacui/edit/discard','Alt+F6','Alt-F6'))) {
        Hotkeys-Search $binding[1]; $null=Hotkeys-Row $binding[0] $binding[1]; Click 'hotkeyEdit'; Click 'hotkeyCapture'; Key 'hotkeyCapture' $binding[2]
        $null=Wait-State {param($s) $s.hotkey_ui.capture -ceq $binding[3] -and $s.hotkey_ui.command -ceq $binding[1]}
    }
    $expected=@($expected | ForEach-Object { if($_[0] -ceq 'Subtitle Grid' -and $_[1] -ceq 'edit/line/duplicate') {,@('Subtitle Grid','edit/line/duplicate','Alt-F8')} elseif($_[0] -ceq 'Audio' -and $_[1] -ceq 'gacui/audio/zoom-in') {,@('Audio','gacui/audio/zoom-in','Alt-F9')} elseif($_[0] -ceq 'Video' -and $_[1] -ceq 'video/frame/next') {,@('Video','video/frame/next','Alt-Right')} elseif($_[0] -ceq 'Default' -and $_[1] -ceq 'gacui/edit/discard') {,@('Default','gacui/edit/discard','Alt-F6')} else {,$_} })
    Click 'apply'; $s=Wait-State {param($s) !$s.fields.apply_enabled}; Hotkeys-Map $s $expected -Disk; Srt-Unchanged $s $hostBaseline
    if($s.owner_enabled) {throw 'Preferences must disable the owner while modal.'}
    $beforeKey=$s.owner_key_sequence; Key 'body' 'Alt+F6'
    $s=Wait-State {param($s) $s.owner_key_sequence -gt $beforeKey -and $s.owner_last_chord -ceq 'Alt-F6' -and $s.open -and !$s.owner_enabled}; Srt-Unchanged $s $hostBaseline
    Hotkeys-Evidence 'HotkeysEditedOwnerBindingIsBlockedBehindModalPreferences' $s
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Hotkeys-Map $s $expected -Disk; Srt-Unchanged $s $hostBaseline
    Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}
    Click 'body'; $s=Wait-State {param($s) $s.focus.body -and $s.focus.host_body}; $hostBaseline=Srt-Snapshot $s
    Key 'body' 'Alt+H'; $s=Wait-State {param($s) $s.help_menu_open}; Srt-Unchanged $s $hostBaseline
    $beforeKey=$s.owner_key_sequence; Key 'body' 'Alt+F12'
    $s=Wait-State {param($s) $s.owner_key_sequence -gt $beforeKey -and $s.owner_last_chord -ceq 'Alt-F12' -and $s.help_menu_open}; Srt-Unchanged $s $hostBaseline
    Key 'body' 'Esc'; $s=Wait-State {param($s) !$s.help_menu_open}; Key 'body' 'Esc'
    Hotkeys-Evidence 'HotkeysUnboundAltMenuAndPopupNavigationRemainNative' $s
    Click 'gridRow0'; $s=Wait-State {param($s) $s.focus.grid -and $s.focus.host_grid -and $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0'}
    $gridEvents=@($s.events); $gridRevision=$s.revision
    Key 'gridRow0' 'Alt+F8'; $s=Wait-State {param($s) $s.events.Count -eq ($gridEvents.Count+1) -and $s.revision -gt $gridRevision}
    $duplicated=@($gridEvents[0],$gridEvents[0])+@($gridEvents | Select-Object -Skip 1)
    if(($s.events -join "`n") -cne ($duplicated -join "`n") -or $s.active -ne 1 -or ($s.grid.selected -join ',') -cne '1') {throw 'Edited grid Alt-function binding did not duplicate exactly the selected event once.'}
    Hotkeys-Map $s $expected -Disk; Hotkeys-Evidence 'HotkeysEditedGridAltFunctionBindingDuplicatesExactSelectedEvent' $s
    Click 'hotkeyAudioBlank'; $s=Wait-State {param($s) $s.hotkey_audio.loaded -and !$s.hotkey_audio.opening}
    Click 'audioDisplay'; $s=Wait-State {param($s) $s.focus.audio}; $audioBaseline=Srt-Snapshot $s
    $span=[int64][Math]::Floor(($s.hotkey_audio.end-$s.hotkey_audio.start)*0.5)
    $first=[int64][Math]::Max(0,[Math]::Floor(($s.hotkey_audio.start+$s.hotkey_audio.end-$span)/2))
    Key 'audioDisplay' 'Alt+F9'; $s=Wait-State {param($s) $s.hotkey_audio.start -eq $first -and $s.hotkey_audio.end -eq ($first+$span)}
    Srt-Unchanged $s $audioBaseline; Hotkeys-Map $s $expected -Disk
    Hotkeys-Evidence 'HotkeysEditedAudioAltFunctionBindingChangesExactViewportOnly' $s
    Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}
    Click 'videoMenu'; $null=Wait-State {param($s) $s.targets.dummyOpen}; Click 'dummyOpen'; $s=Wait-State {param($s) $s.video.dummy_open -and !$s.owner_enabled}
    foreach($entry in @(@('dummyWidth','317'),@('dummyHeight','239'),@('dummyFps','29.97'),@('dummyFrames','73'))) {Text $entry[0] $entry[1]}
    Click 'dummyaccept'; $s=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and !$s.video.dummy_open -and $s.video.frames -eq 73 -and $s.video.drawn -and !$s.video.pending}
    Click 'videoDisplay'; $s=Wait-State {param($s) $s.focus.video}; $videoBaseline=Hotkeys-DocumentSnapshot $s; $nextFrame=$s.video.frame+1
    Key 'videoDisplay' 'Alt+Right'; $s=Wait-State {param($s) $s.video.requested -eq $nextFrame -and $s.video.frame -eq $nextFrame -and $s.video.drawn -and !$s.video.pending}
    if((Hotkeys-DocumentSnapshot $s) -cne $videoBaseline) {throw 'Video hotkey changed document/history/selection/drafts instead of only media state.'}; Hotkeys-Map $s $expected -Disk
    Hotkeys-Evidence 'HotkeysEditedVideoAltNavigationBindingRequestsAndDrawsExactlyNextFrame' $s
    $firstPid=$s.fixture_pid
    Hotkeys-Finish
    Hotkeys-ArchiveProcess 'edited'
    $session.Dispose(); $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready -and $s.fixture_pid -ne $firstPid}
    Hotkeys-Map $s $expected -Disk
    Key 'preferencesToolbar' 'Ctrl+Shift+F7'; $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    Hotkeys-Evidence 'HotkeysFreshProcessRestartUsesSharedLoaderAndPersistedCompleteMap' $s
    $generation=$s.generation; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.open}
    Hotkeys-Map $s $expected -Disk
    if($s.generation -ne $generation) {throw 'Restore No reopened the editor.'}
    Hotkeys-Evidence 'HotkeysRestoreNoPreservesCompleteMap' $s
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and $s.hotkey -ceq 'Alt-O'}
    Hotkeys-DefaultOracle $s
    Hotkeys-Evidence 'HotkeysRestoreYesImmediatelyPersistsCompiledAndHostDefaultsAndReopens' $s
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    Hotkeys-DefaultOracle $s
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass'); Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    Click 'body'; $null=Wait-State {param($s) $s.loaded -and $s.focus.body -and $s.focus.host_body}
    Key 'body' 'Alt+O'; $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    Hotkeys-DefaultOracle $s
    Hotkeys-Evidence 'HotkeysCancelAfterRestoreKeepsDefaultsAndActualDefaultShortcutOpensPreferences' $s
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}; Hotkeys-Finish
    Hotkeys-ArchiveProcess 'restored'
    $session.Dispose()
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{}')
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    Hotkeys-Map $s @() -Disk
    $s=Hotkeys-Page -Empty; Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    Hotkeys-Map $s @() -Disk
    Hotkeys-Evidence 'HotkeysValidEmptyCompletedMigrationProfileRemainsEmptyAcrossOpenCancel' $s
    Hotkeys-Finish; Hotkeys-ArchiveProcess 'empty-first'; $session.Dispose()
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}; Hotkeys-Map $s @() -Disk
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) -cne '{}') {throw 'Completed migrations revived an empty file on restart.'}
    Hotkeys-Evidence 'HotkeysValidEmptyCompletedMigrationProfileSurvivesFreshRestart' $s
    Hotkeys-Finish; Hotkeys-ArchiveProcess 'empty-second'; $session.Dispose()
    $backup=Join-Path $outputPath 'profile/user/hotkey.json.3_1'
    if(Test-Path -LiteralPath $backup) { Move-Item -LiteralPath $backup -Destination (Join-Path $outputPath 'legacy-hotkey-backup.json') }
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $config.App['Hotkey Migrations']=@(@{string='placeholder since empty arrays aren''t supported'})
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{}')
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    $migrated=@(@('Video','time/align','KP_TAB'),@('Audio','audio/play/line','R'),@('Subtitle Edit Box','edit/color/primary','Alt-1'),@('Subtitle Edit Box','edit/color/secondary','Alt-2'),@('Subtitle Edit Box','edit/color/outline','Alt-3'),@('Subtitle Edit Box','edit/color/shadow','Alt-4'),@('Default','edit/line/split/after','Ctrl-Shift-D'),@('Default','grid/selection/back','MouseBack'),@('Default','grid/selection/forward','MouseForward'),@('Lua Code Edit Box','automation/lua/open-current-line','Shift-Enter'))
    foreach($context in @('Visual Rotate Z','Visual Rotate XY','Visual Scale','Visual Shear')) { foreach($direction in @(@('left','Left'),@('right','Right'),@('up','Up'),@('down','Down'))) {
        $migrated += ,@($context,('video/tool/nudge/'+$direction[0]),$direction[1])
        $migrated += ,@($context,('video/tool/nudge/'+$direction[0]+'/large'),('Alt-'+$direction[1]))
    } }
    $migrated += ,@('Visual Shear','video/tool/shear/reset/x','Ctrl-Home')
    $migrated += ,@('Visual Shear','video/tool/shear/reset/y','Ctrl-End')
    Hotkeys-Map $s $migrated -Disk
    if(Test-Path -LiteralPath $backup) {throw 'Migration incorrectly classified a valid empty file as legacy object format.'}
    Hotkeys-Evidence 'HotkeysPendingMigrationsUseSharedLoaderWithoutOverlayingDefaults' $s
    Hotkeys-Finish; Hotkeys-ArchiveProcess 'migrated-first'; $session.Dispose()
    $migrationBytes=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $markers=@($config.App['Hotkey Migrations'] | ForEach-Object { $_.string })
    $expectedMarkers=@('placeholder since empty arrays aren''t supported','cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','visual_tool_shear','duplicate -> split')
    if(($markers -join "`n") -cne ($expectedMarkers -join "`n")) {throw 'Migration markers did not persist exactly once in their expected order.'}
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}; Hotkeys-Map $s $migrated -Disk
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) -cne $migrationBytes -or (Test-Path -LiteralPath $backup)) {throw 'Completed migration restart rewrote the map or created a legacy backup.'}
    Hotkeys-Evidence 'HotkeysMigratedEmptyProfileIsStableAcrossFreshRestart' $s
    Hotkeys-Finish
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $markers=@($config.App['Hotkey Migrations'] | ForEach-Object { $_.string })
    if(($markers -join "`n") -cne ($expectedMarkers -join "`n")) {throw 'Completed migration restart changed or duplicated typed migration markers.'}
    $result.status='passed'; $result.normal_exit=$true
}
