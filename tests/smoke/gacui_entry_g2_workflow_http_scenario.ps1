# Combined command, grid, editor appearance and audio behavior in the real entry.
$script:g2Cases=@(
    'EntryG2AppliedCommandShortcutPaletteAndAudio',
    'EntryG2HiddenEffectPreservesSelectionAndHistory',
    'EntryG2MenuDuplicateExactSelectionUndoRedo',
    'EntryG2HotkeyDuplicateExactSelectionUndoRedo',
    'EntryG2BarDuplicateExactSelectionUndoRedo',
    'EntryG2CancelledPreferencesPreserveAppliedState',
    'EntryG2SameProfileRestartRestoresNativeState',
    'EntryG2ThemeRestoreOnlyStagesEditorRgb',
    'EntryG2GlobalRestoreKeepsActiveRendererAndGridVisibility'
)

$script:g2EditorRgb=@(39,63,88)
$script:g2EditorColor='rgb(39, 63, 88)'

function G2-OpenAudio([string]$Id,[string]$Renderer) {
    Entry-ClickTarget (Folding-MenuTarget 'Audio' ($Id+'-menu') -MenuBar)
    Entry-ClickTarget (Folding-MenuTarget 'Open 2h30 Blank Audio' ($Id+'-item'))
    return Grid-Wait ($Id+'-draw') {
        param($s)
        $s.audio.loaded -and !$s.audio.opening -and $s.audio.path -like 'dummy-audio:silence?*' -and
            $s.audio.renderer -ceq $Renderer -and $s.audio.waveform_drawn
    }
}
function G2-EditorDraw([string]$Id,$Sample,[int[]]$Rgb) {
    $binding=Grid-EditorBinding $Sample
    if(!$binding.ready) {throw 'Editor color capture requires the live native body for the active row.'}
    $body=$Sample.state.grid.fields.body.bounds
    if(!(Grid-InMainClient (Grid-MainClient $Sample) $body)) {throw 'The editor body escaped the observed native client.'}
    Entry-CaptureImage $Id $Sample.tree
    $capture=$result.captures[-1]
    if($capture.hwnd -ne $Sample.state.hwnd) {throw 'Editor pixel capture belongs to a different native window.'}
    $x=[int][Math]::Floor((($body.x1+$body.x2)/2)*$capture.dpi/96)
    $y=[int][Math]::Floor((($body.y1+$body.y2)/2)*$capture.dpi/96)
    $stream=[IO.File]::OpenRead((Join-Path $outputPath ($Id+'.bmp')))
    try {
        $bitmap=[Drawing.Bitmap]::new([IO.Stream]$stream)
        try {$pixel=$bitmap.GetPixel($x,$y)} finally {$bitmap.Dispose()}
    } finally {$stream.Dispose()}
    [ordered]@{x=$x;y=$y;rgb=@($pixel.R,$pixel.G,$pixel.B);hwnd=$capture.hwnd;dpi=$capture.dpi;sequence=$capture.sequence} |
        ConvertTo-Json | Set-Content (Join-Path $outputPath ($Id+'-pixel.json')) -Encoding utf8NoBOM
    if(($Rgb -join ',') -cne (@($pixel.R,$pixel.G,$pixel.B) -join ',')) {throw 'Drawn editor body does not match the expected background RGB.'}
}

function G2-OpenPreferences {
    Entry-Key 'Ctrl+Shift+P'
    $null=Entry-WaitPreferences
}
function G2-PreferencesTargetReady($Target,$Geometry) {
    if(!$Geometry.ready -or $Target.window.windowId -cne $Geometry.window_id -or
       !(Entry-Visible $Target.node $Target.window) -or
       !(Entry-Visible $Target.node ([pscustomobject]@{bounds=$Geometry.native_client_logical}))) {return $false}
    foreach($ancestor in $Target.ancestors) {
        if(!(Entry-Visible $Target.node ([pscustomobject]@{bounds=$ancestor.bounds}))) {return $false}
    }
    return $true
}
function G2-CommandField([string]$Caption) {
    $resolved=@{}
    $null=Entry-Wait {
        param($tree)
        $geometry=Entry-ObservePreferences $tree
        if(!$geometry -or !$geometry.ready) {return $false}
        $window=Entry-Window $tree 'Preferences';$nodes=@(Entry-Nodes $window)
        $pairs=@(foreach($label in @($nodes|Where-Object {(Entry-NodeText $_.node) -ceq $Caption -and (G2-PreferencesTargetReady $_ $geometry)})) {
            $b=$label.node.bounds
            foreach($field in @($nodes|Where-Object {
                $_.node.control -match 'TextBox' -and (G2-PreferencesTargetReady $_ $geometry) -and
                $_.node.bounds.x1 -ge $b.x2 -and $_.node.bounds.y1 -le ($b.y1+$b.y2)/2 -and $_.node.bounds.y2 -ge ($b.y1+$b.y2)/2
            })) {$field}
        })
        if($pairs.Count -gt 1) {throw ('Commands Bar field is ambiguous: '+$Caption)}
        if(!$pairs.Count) {return $false}
        $resolved.field=$pairs[0];return $true
    }
    return $resolved.field
}
function G2-CommandFieldReadback([string]$Caption,[string]$Value) {
    $field=G2-CommandField $Caption;$b=$field.node.bounds
    $items=@(Entry-Nodes $field.window|Where-Object {
        ($_.node.elementDocument -or $null -ne $_.node.elementText) -and (Entry-NodeText $_.node) -ceq $Value -and
        $_.node.bounds.x1 -ge $b.x1 -and $_.node.bounds.x2 -le $b.x2 -and $_.node.bounds.y1 -ge $b.y1 -and $_.node.bounds.y2 -le $b.y2
    })
    if($items.Count -ne 1) {throw ('Commands Bar field did not show its exact pending value: '+$Caption)}
}
function G2-EditBar([string]$Current,[string]$Label,[string]$Command) {
    Entry-Page 'Commands Bar'
    $tree=Entry-Wait {
        param($t)
        $geometry=Entry-ObservePreferences $t
        if(!$geometry -or !$geometry.ready) {return $false}
        $w=Entry-Window $t 'Preferences'
        $rows=@(Entry-Nodes $w|Where-Object {(Entry-NodeText $_.node) -ceq $Current -and @($_.ancestors|Where-Object control -CEQ 'ListView').Count -and (G2-PreferencesTargetReady $_ $geometry)})
        if($rows.Count -gt 1) {throw 'Commands Bar entry is not unique in its native list.'}
        return $rows.Count -eq 1
    }
    $window=Entry-Window $tree 'Preferences';$geometry=Entry-ObservePreferences $tree
    $row=@(Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq $Current -and @($_.ancestors|Where-Object control -CEQ 'ListView').Count -and (G2-PreferencesTargetReady $_ $geometry)})[0]
    Entry-ClickTarget $row;Entry-Click 'Edit' 'Preferences'
    Entry-TypeTarget (G2-CommandField 'Display Name') $Label
    Entry-TypeTarget (G2-CommandField 'Command') $Command
    G2-CommandFieldReadback 'Display Name' $Label;G2-CommandFieldReadback 'Command' $Command
}
function G2-BarButton($Window) {
    $labels=@(Entry-Nodes $Window|Where-Object {
        $_.node.elementText -ceq 'G2 Duplicate' -and @($_.ancestors|Where-Object control -CEQ 'ToolstripButton').Count -eq 1
    })
    if($labels.Count -gt 1) {throw 'Applied Commands Bar caption is not unique.'}
    if(!$labels.Count) {return}
    $label=$labels[0];$button=@($label.ancestors|Where-Object control -CEQ 'ToolstripButton')[0]
    if(!(Entry-Visible $button $Window) -or !(Entry-Visible $label.node $button)) {return}
    foreach($ancestor in $label.ancestors) {
        if([object]::ReferenceEquals($ancestor,$button)) {break}
        if(!(Entry-Visible $button $ancestor)) {return}
    }
    return $button
}
function G2-BarTarget($Sample) {
    $button=G2-BarButton (Entry-Window $Sample.tree)
    if(!$button) {throw 'The applied command has no fully contained native Commands Bar button.'}
    return Grid-Target $Sample $button.bounds
}
function G2-WaitBar([string]$Id) {
    $null=Entry-Wait {param($tree) return $null -ne (G2-BarButton (Entry-Window $tree))}
    $sample=Grid-Observe $Id;$null=G2-BarTarget $sample
    return $sample
}
function G2-Configuration {
    $stored=Entry-Config
    $bar=$stored.Subtitle.'Edit Box'.'Command Buttons'
    if($bar.Enabled -isnot [bool] -or !$bar.Enabled -or (@($bar.Commands|ForEach-Object {$_.string}) -join ',') -cne 'edit/line/duplicate|G2 Duplicate') {throw 'Persisted Commands Bar differs from its independent one-command oracle.'}
    if($stored.Timing.'Default Duration' -ne 1230 -or $stored.Audio.Display.Skia.Enabled -ne $false) {throw 'Applied audio timing or next-start renderer option differs from its independent oracle.'}
    if($stored.Colour.Subtitle.Background -cne $script:g2EditorColor) {throw 'Editor background did not persist the exact RGB literal.'}
    Entry-GridBackgroundConfiguration $stored
    $keys=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))|ConvertFrom-Json
    if(($keys.'Subtitle Grid'.'edit/line/duplicate' -join ',') -cne 'Ctrl-F7' -or ($keys.Default.'app/options' -join ',') -cne 'Ctrl-Shift-P') {throw 'Persisted grid shortcut or Preferences shortcut differs from its exact expected binding.'}
}
function G2-Columns($Sample) {
    $expected=@($true,$true,$true,$true,$true,$true,$true,$false,$true,$true,$true,$true)
    if($Sample.state.grid.column_visibility.Count -ne 12 -or @($Sample.state.grid.column_visibility|Where-Object {$_ -isnot [bool]}).Count -or ($Sample.state.grid.column_visibility -join ',') -cne ($expected -join ',') -or
       ($Sample.state.grid.columns.logical_index -join ',') -cne '0,1,2,3,4,5,6,8,9,10,11' -or
       ($Sample.state.grid.columns.title -join ',') -cne 'Line,Layer,Start,End,CPS,Style,Actor,Left,Right,Vert,Text') {throw 'Native columns or the twelve logical visibility positions differ from the hidden Effect oracle.'}
}
function G2-Check($Sample,$Events,[int]$Active,[int[]]$Selected,[int]$Anchor,[bool]$Dirty,[bool]$Undo,[bool]$Redo) {
    Grid-Content $Sample $Events $Active $Selected
    foreach($field in 'modified','can_undo','can_redo','draft') {if($Sample.state.document.$field -isnot [bool]) {throw ('Untyped document history field: '+$field)}}
    if($Sample.state.grid.anchor_row -ne $Anchor -or $Sample.state.document.modified -ne $Dirty -or
       $Sample.state.document.can_undo -ne $Undo -or $Sample.state.document.can_redo -ne $Redo -or $Sample.state.document.draft) {
        throw 'Document selection anchor, draft or exact history boundary differs from the oracle.'
    }
    G2-Columns $Sample
}
function G2-Duplicate([string]$Route,$Before,$Original,$Expected,[bool]$BeforeRedo) {
    G2-Check $Before $Original 1 @(0,1) 0 $false $false $BeforeRedo
    $beforeIds=@($Before.state.ass.row_ids)
    if(@($beforeIds|Sort-Object -Unique).Count -ne $Original.Count) {throw 'The selected source document contains duplicate line identities.'}
    switch($Route) {
        'menu' {
            Entry-ClickTarget (Folding-MenuTarget 'Subtitle' 'g2-subtitle-menu' -MenuBar)
            Entry-ClickTarget (Folding-MenuTarget 'Duplicate Lines' 'g2-duplicate-menu')
        }
        'hotkey' {Entry-Key 'Ctrl+F7'}
        'bar' {Entry-ClickTarget (G2-BarTarget $Before)}
        default {throw 'Unknown G2 command surface.'}
    }
    $after=Grid-Wait ('g2-'+$Route+'-duplicate') {param($s) $s.grid.total_rows -eq $Expected.Count}
    G2-Check $after $Expected 2 @(2,3) 2 $true $true $false
    $ids=@($after.state.ass.row_ids)
    if($after.state.document.committed_revision -ne $Before.state.document.committed_revision+1 -or
       ($ids[0..1] -join ',') -cne ($beforeIds[0..1] -join ',') -or
       ($ids[4..($ids.Count-1)] -join ',') -cne ($beforeIds[2..($beforeIds.Count-1)] -join ',') -or
       $ids[2] -in $beforeIds -or $ids[3] -in $beforeIds -or $ids[2] -eq $ids[3]) {throw 'Duplicate did not create exactly one transaction and two new selected identities.'}
    Entry-Key 'Ctrl+Z';$undo=Grid-Wait ('g2-'+$Route+'-undo') {param($s) $s.document.revision -gt $after.state.document.revision}
    G2-Check $undo $Original 1 @(0,1) 1 $false $false $true
    if(($undo.state.ass.row_ids -join ',') -cne ($beforeIds -join ',')) {throw 'One Undo failed to restore all original source identities.'}
    Entry-Key 'Ctrl+Y';$redo=Grid-Wait ('g2-'+$Route+'-redo') {param($s) $s.document.revision -gt $undo.state.document.revision}
    G2-Check $redo $Expected 2 @(2,3) 2 $true $true $false
    if(($redo.state.ass.row_ids -join ',') -cne ($ids -join ',')) {throw 'One Redo failed to restore the same duplicated source identities.'}
    Entry-Key 'Ctrl+Z';$restored=Grid-Wait ('g2-'+$Route+'-restore') {param($s) $s.document.revision -gt $redo.state.document.revision}
    G2-Check $restored $Original 1 @(0,1) 1 $false $false $true
    if(($restored.state.ass.row_ids -join ',') -cne ($beforeIds -join ',')) {throw 'The clean checkpoint lost original source identities after Redo and Undo.'}
    return $restored
}
function G2-Stop {
    Check-Process;$sample=Grid-Observe 'g2-owned-close';$null=Grid-MainClient $sample
    $hwnd=$session.ValidateEntryWindow([string]$sample.state.window_id)
    if($hwnd -ne $sample.state.hwnd -or $hwnd -ne $script:gridIdentity.hwnd) {throw 'Normal close lost the current observed main window.'}
    $remaining=[Math]::Min(5000,$workerTimeout*1000-$watch.ElapsedMilliseconds)
    if($remaining -le 0) {throw 'Normal close exceeded the original scenario deadline.'}
    $session.CloseOwnedWindow([long]$hwnd);$exit=$session.WaitForExit([int]$remaining)
    $result.launches+=[ordered]@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0) {throw 'G2 real-entry process failed normal exit.'}
    $session.Dispose();$script:session=$null;$script:base=$null;Check-Process
}
function Assert-G2Report($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-g2-preferences' -or $Report.status -cne 'passed' -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
       $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($script:g2Cases -join ',') -or
       $Report.failures -isnot [array] -or $Report.failures.Count -ne 0 -or $Report.launches -isnot [array] -or $Report.launches.Count -ne 2 -or
       ($Report.launches.phase -join ',') -cne 'g2-first,g2-restart' -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'G2 report lacks the exact ordered cases and two distinct normal lifetimes.'}
    foreach($launch in $Report.launches) {
        if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0) {throw 'G2 exit receipt lacks a typed owned process and successful exit.'}
    }
    $contract=[IO.File]::ReadAllText((Join-Path $Directory 'g2-contract.json'))|ConvertFrom-Json
    if($contract.scope -cne 'Integrated B and D preferences' -or $contract.command -cne 'edit/line/duplicate' -or
       ($contract.routes -join ',') -cne 'menu,hotkey,bar' -or $contract.worker_seconds -ne 300 -or $contract.supervisor_seconds -ne 310 -or
       $contract.maximum_attempts -ne 3 -or $contract.reseed_after_restart -isnot [bool] -or $contract.reseed_after_restart) {throw 'G2 scope, route, restart or deadline receipt differs from the fixed contract.'}
}
function Entry-Scenario {
    $migrations=@('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','visual_tool_shear','duplicate -> split')|ForEach-Object {@{string=$_}}
    $config=@{App=@{Language='en_US';'First Start'=$false;'Hotkey Migrations'=$migrations;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=1}};Discord=@{Enabled=$false};Audio=@{Spectrum=$false};Path=@{Last=@{Subtitles=$outputPath}};Subtitle=@{Grid=@{'Font Face'='Tahoma';'Font Size'=11;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180;'Command Buttons'=@{Enabled=$true;Commands=@(@{string='edit/undo|G2 Original'})}}}}
    $config|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Ctrl-Shift-P"],"subtitle/open":["Ctrl-O"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]},"Subtitle Grid":{"edit/line/duplicate":["Ctrl-F8"]}}')
    [ordered]@{scope='Integrated B and D preferences';command='edit/line/duplicate';routes=@('menu','hotkey','bar');worker_seconds=$workerTimeout;supervisor_seconds=$supervisorTimeout;maximum_attempts=3;reseed_after_restart=$false}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'g2-contract.json') -Encoding utf8NoBOM
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -match '^Style:'})
    $events=@(for($i=0;$i -lt 40;$i++) {'Dialogue: 0,0:00:01.00,0:00:03.00,Default,Actor'+$i+',0,0,0,fx'+$i+',G2 row '+$i+' café Ω'})
    $expected=@($events[0],$events[1],$events[0],$events[1])+@($events[2..39])
    $path=Join-Path $outputPath 'g2-source.ass';[IO.File]::WriteAllText($path,$header+"`n"+($events -join "`n"))
    $originalBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path))
    $null=Entry-Start 'g2-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Grid-WaitDocumentBinding 'g2-initial' $path 40;$script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0)
    if($initial.state.document.modified -or $initial.state.document.can_undo -or $initial.state.document.can_redo -or $initial.state.grid.columns.Count -ne 12) {throw 'G2 fixture must begin with clean history and twelve native columns.'}
    $script:g2SkiaAvailable=$initial.state.audio.skia_available
    $renderer=if($script:g2SkiaAvailable){'Skia'}else{'Direct2D'}
    if($script:g2SkiaAvailable -isnot [bool] -or $initial.state.audio.requested_skia -ne $script:g2SkiaAvailable -or $initial.state.audio.renderer -cne $renderer) {throw 'G2 must start with the default renderer for the build.'}
    $audio=G2-OpenAudio 'g2-initial-audio' $renderer
    Grid-PreserveEditor $audio $initial
    G2-OpenPreferences
    G2-EditBar 'G2 Original' 'G2 Duplicate' 'edit/line/duplicate'
    Entry-SetHotkey 'edit/line/duplicate' 'Ctrl+F7';$null=Entry-FormReadback 'Hotkey' 'Ctrl-F7'
    Entry-Page 'Audio';Entry-Form 'Default timing length (ms)' '1230';$null=Entry-FormReadback 'Default timing length (ms)' '1230'
    if($script:g2SkiaAvailable) {Entry-ClickTarget (Entry-Field 'Use Skia Audio Display (restart required)' -Kind 'CheckBox')}
    $null=Entry-GridBackground @(31,67,109)
    $null=Entry-PickPreferenceColor 'Background' $g2EditorRgb
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($tree) (Entry-Config).Colour.Subtitle.Background -ceq $g2EditorColor}
    G2-Configuration;$null=Entry-ClosePreferences
    $applied=G2-WaitBar 'g2-applied';Grid-PreserveEditor $applied $initial
    if($applied.state.audio.renderer -cne $renderer -or !$applied.state.audio.waveform_drawn -or
        $applied.state.audio.source_generation -ne $audio.state.audio.source_generation -or
        $applied.state.audio.playback.id -ne $audio.state.audio.playback.id) {throw 'Apply did not retain the live audio renderer, source and player authority.'}
    G2-EditorDraw 'g2-applied-editor' $applied $g2EditorRgb
    Entry-Evidence $g2Cases[0] $applied.tree
    $hidden=Folding-Column $applied 'Effect' 7 $false;G2-Columns $hidden
    Folding-Select $hidden 0 1;$multi=Grid-Wait 'g2-multiselection' {param($s) $s.document.active_row -eq 1 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    G2-Check $multi $events 1 @(0,1) 0 $false $false $false;Entry-Evidence $g2Cases[1] $multi.tree
    $multi=G2-Duplicate 'menu' $multi $events $expected $false;Entry-Evidence $g2Cases[2] $multi.tree
    Folding-Select $multi 0 1;$multi=Grid-Wait 'g2-hotkey-selection' {param($s) $s.document.active_row -eq 1 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    $multi=G2-Duplicate 'hotkey' $multi $events $expected $true;Entry-Evidence $g2Cases[3] $multi.tree
    Folding-Select $multi 0 1;$multi=Grid-Wait 'g2-bar-selection' {param($s) $s.document.active_row -eq 1 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    $multi=G2-Duplicate 'bar' $multi $events $expected $true;Entry-Evidence $g2Cases[4] $multi.tree
    $bytes=@{};foreach($name in 'config.json','hotkey.json') {$bytes[$name]=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath ('profile/user/'+$name))))}
    G2-OpenPreferences;G2-EditBar 'G2 Duplicate' 'G2 Cancelled' 'edit/redo'
    Entry-SetHotkey 'edit/line/duplicate' 'Ctrl+F9';$null=Entry-FormReadback 'Hotkey' 'Ctrl-F9'
    Entry-Page 'Audio';Entry-Form 'Default timing length (ms)' '2220';$null=Entry-GridBackground @(211,73,19)
    $null=Entry-PickPreferenceColor 'Background' @(57,88,46)
    $null=Entry-ClosePreferences
    foreach($name in 'config.json','hotkey.json') {if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath ('profile/user/'+$name)))) -cne $bytes[$name]) {throw 'Cancel changed applied config or shortcut bytes.'}}
    G2-Configuration;$cancelled=Grid-Wait 'g2-cancelled';Grid-PreserveEditor $cancelled $multi;G2-Check $cancelled $events 1 @(0,1) 1 $false $false $true
    $null=G2-BarTarget $cancelled
    G2-EditorDraw 'g2-cancelled-editor' $cancelled $g2EditorRgb
    Folding-Select $cancelled 0 1;$cancelKeyReady=Grid-Wait 'g2-cancelled-key-selection' {param($s) $s.document.active_row -eq 1 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    G2-Check $cancelKeyReady $events 1 @(0,1) 0 $false $false $true
    Entry-Key 'Ctrl+F9';$afterCancelledKey=Grid-Observe 'g2-cancelled-hotkey';Grid-PreserveEditor $afterCancelledKey $cancelKeyReady
    $afterCancelledKey=G2-Duplicate 'hotkey' $afterCancelledKey $events $expected $true
    Entry-Evidence $g2Cases[5] $afterCancelledKey.tree
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -cne $originalBytes) {throw 'Unsaved route tests changed the original ASS file.'}
    G2-Stop
    $saved=Entry-Config;$columns=@($saved.Subtitle.Grid.Column)
    if($columns.Count -ne 12 -or ($columns.bool -join ',') -cne 'True,True,True,True,True,True,True,False,True,True,True,True') {throw 'Normal exit failed to persist the twelve logical column positions.'}
    G2-Configuration
    $script:gridIdentity=$null;$null=Entry-Start 'g2-restart';$session.Resize(1920,1000);Entry-Picker $path
    $restart=Grid-WaitDocumentBinding 'g2-restarted' $path 40;$script:gridIdentity=@{instance=$restart.state.grid.instance;hwnd=$restart.state.hwnd;window=$restart.state.window_id}
    G2-Check $restart $events 0 @(0) 0 $false $false $false;$restart=G2-WaitBar 'g2-restarted-bar';G2-Configuration
    $restart=G2-OpenAudio 'g2-restarted-audio' 'Direct2D'
    if($restart.state.audio.requested_skia -ne $false) {throw 'Fresh process did not read the explicitly disabled Skia preference.'}
    G2-EditorDraw 'g2-restarted-editor' $restart $g2EditorRgb
    G2-OpenPreferences;Entry-Page 'Audio';$null=Entry-FormReadback 'Default timing length (ms)' '1230';$null=Entry-GridBackground @(31,67,109) -Readback
    $null=Entry-PickPreferenceColor 'Background' $g2EditorRgb -Readback
    $null=Entry-ClosePreferences
    $restart=Grid-Wait 'g2-restart-preferences';G2-Check $restart $events 0 @(0) 0 $false $false $false
    Folding-Select $restart 0 1;$restart=Grid-Wait 'g2-restart-selection' {param($s) $s.document.active_row -eq 1 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    $restart=G2-Duplicate 'hotkey' $restart $events $expected $false
    Entry-Evidence $g2Cases[6] $restart.tree
    G2-Configuration

    $configPath=Join-Path $outputPath 'profile/user/config.json'
    $beforeRestore=[Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath))
    G2-OpenPreferences;Entry-Page 'Colors'
    Entry-Click 'Restore Editor Theme Colors' 'Preferences'
    $null=Entry-PickPreferenceColor 'Background' @(30,30,30) -Readback
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $beforeRestore) {throw 'Theme-only Restore wrote the pending palette.'}
    Entry-RestoreDefaults 'No'
    $null=Entry-PickPreferenceColor 'Background' @(30,30,30) -Readback
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $beforeRestore) {throw 'Declining global Restore changed the saved options.'}
    $null=Entry-ClosePreferences
    $beforeGlobal=Grid-Observe 'g2-theme-restore-cancelled'
    Grid-PreserveEditor $beforeGlobal $restart;G2-Configuration
    G2-EditorDraw 'g2-theme-restore-editor' $beforeGlobal $g2EditorRgb
    Entry-Evidence $g2Cases[7] $beforeGlobal.tree

    G2-OpenPreferences;Entry-RestoreDefaults 'Yes';$null=Entry-ClosePreferences
    $restored=Grid-Wait 'g2-global-restore' {param($s) $s.audio.waveform_drawn}
    Grid-PreserveEditor $restored $beforeGlobal;G2-Columns $restored
    $defaults=Entry-Config
    if($defaults.Colour.Subtitle.Background -cne 'rgb(30, 30, 30)' -or $defaults.Timing.'Default Duration' -ne 3000 -or
        $defaults.Audio.Display.Skia.Enabled -ne $script:g2SkiaAvailable -or $defaults.Subtitle.'Edit Box'.'Command Buttons'.Enabled -ne $false -or
        $restored.state.audio.requested_skia -ne $script:g2SkiaAvailable -or $restored.state.audio.renderer -cne 'Direct2D' -or
        $restored.state.audio.source_generation -ne $beforeGlobal.state.audio.source_generation -or
        $restored.state.audio.playback.id -ne $beforeGlobal.state.audio.playback.id -or (G2-BarButton (Entry-Window $restored.tree))) {throw 'Confirmed global Restore did not commit the supported scope and retain the live renderer and media.'}
    G2-EditorDraw 'g2-global-restore-editor' $restored @(30,30,30)
    Entry-Evidence $g2Cases[8] $restored.tree
    G2-Stop
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -cne $originalBytes) {throw 'Same-profile restart changed the original ASS file.'}
}
