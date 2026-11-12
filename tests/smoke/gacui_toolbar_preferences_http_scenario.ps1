if ($Toolbar) {
    foreach($mode in @('toolbar','commands-bar','audio-playback','audio-display')) {
        [IO.File]::WriteAllText((Join-Path $outputPath ($mode+'-mode.txt')),'native toolbar preferences workflow')
    }
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('App')) {$config.App=@{}}
    if(!$config.App.ContainsKey('Auto')) {$config.App.Auto=@{}}
    $config.App['Show Toolbar']=$true; $config.App['Toolbar Icon Size']=16
    $config.App.Auto.Save=$false; $config.App.Auto['Save on Every Change']=$false
    $config.App['Hotkey Migrations']=@('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','duplicate -> split') | ForEach-Object { @{string=$_} }
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Ctrl-Shift-P"]}}')
    $header=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'})
    $script:toolbarEvents=@(
        'Dialogue: 3,0:00:01.00,0:04:00.00,Default,Actor Ω,12,23,34,fx-é,{\i1}Toolbar Ω😀 é العربية{\i0}\Nsecond line',
        'Comment: 7,0:00:02.00,0:04:00.00,Default,Comment,1,2,3,kara,{\k22}Comment overlap',
        'Dialogue: 2,0:00:06.00,0:00:09.00,Default,Tail,4,5,6,fx,{\pos(100,200)}Tail 😀',
        'Dialogue: 1,0:00:08.00,0:00:12.50,Default,Last,7,8,9,,Last line')
    [IO.File]::WriteAllLines((Join-Path $outputPath 'input.ass'),@($header)+$script:toolbarEvents,[Text.UTF8Encoding]::new($false))
}
function Toolbar-Value($s,[string]$Name) {
    $fields=@($s.previews | Where-Object name -ceq $Name)
    if($fields.Count -ne 1 -or $null -eq $fields[0].value) {throw 'Toolbar form projection is missing, null or ambiguous.'}
    return $fields[0].value
}
function Toolbar-Case([string]$Id,$s) {
    if($Id -cnotmatch '^Toolbar[A-Za-z0-9]+$' -or $Id -cin $result.case_ids) {throw 'Toolbar case IDs must be unique and report safe.'}
    Preferences-Evidence $Id $s
    $result.case_ids += $Id; $result.case_count=$result.case_ids.Count
}
function Toolbar-WithoutConfig([string]$Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    $null=$config.App.Remove('Show Toolbar'); $null=$config.App.Remove('Toolbar Icon Size')
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function Toolbar-AssTime([long]$Milliseconds) {
    $centiseconds=[long][Math]::Floor(($Milliseconds+5)/10.0)
    return '{0}:{1:D2}:{2:D2}.{3:D2}' -f [long][Math]::Floor($centiseconds/360000.0),([long][Math]::Floor($centiseconds/6000.0)%60),([long][Math]::Floor($centiseconds/100.0)%60),($centiseconds%100)
}
function Toolbar-Options($s,[bool]$Show,[long]$Size,[switch]$Disk) {
    if($s.toolbar.show -ne $Show -or $s.toolbar.size -ne $Size) {throw 'Live toolbar options differ from independent literals.'}
    if($Disk) {
        $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
        if($config.App.'Show Toolbar' -ne $Show -or $config.App.'Toolbar Icon Size' -ne $Size) {throw 'Persisted toolbar options differ from independent literals.'}
    }
}
function Toolbar-Owner($s) {
    return [ordered]@{owner=(Backup-Snapshot $s);styles=$s.styles;attachments=$s.attachments;event_times=$s.event_times;video=$s.video;time_mode=$s.time_mode} | ConvertTo-Json -Depth 35 -Compress
}
function Toolbar-Unchanged($s,[string]$Owner,$Playing=$null) {
    if((Toolbar-Owner $s) -cne $Owner) {throw 'Toolbar operation changed committed ASS/styles/attachments/history/revision/timing/draft/caret/grid selection/media.'}
    if($null -ne $Playing -and (!$s.audio_playback.playing -or $s.audio_playback.id -ne $Playing.id -or $s.audio_playback.first -ne $Playing.first -or $s.audio_playback.end -ne $Playing.end -or $s.audio_playback.current -lt $Playing.current)) {throw 'Toolbar preference stopped/restarted/retimed active audio playback.'}
}
function Toolbar-ResizeUnchanged($s,[string]$Owner,$Baseline,$Playing) {
    if($s.grid.columns.Count -ne 8 -or $Baseline.grid.columns.Count -ne 8 -or ($s.grid.columns[0..6] -join ',') -cne ($Baseline.grid.columns[0..6] -join ',')) {throw 'Resizing changed a non-text grid column instead of preserving the seven content-sized columns.'}
    $viewportWidth=$s.grid.viewport_bounds[2]-$s.grid.viewport_bounds[0]
    $baselineWidth=$Baseline.grid.viewport_bounds[2]-$Baseline.grid.viewport_bounds[0]
    $expectedTextWidth=$Baseline.grid.columns[7]+$viewportWidth-$baselineWidth
    if($viewportWidth -le 0 -or $baselineWidth -le 0 -or $expectedTextWidth -le 0 -or $s.grid.columns[7] -ne $expectedTextWidth) {throw 'The text column did not absorb the exact observed grid viewport width change.'}
    $expected=$Owner | ConvertFrom-Json
    $expectedOwner=$expected.owner | ConvertFrom-Json
    $expectedOwner.columns[7]=$expectedTextWidth
    $expected.owner=$expectedOwner | ConvertTo-Json -Depth 30 -Compress
    Toolbar-Unchanged $s ($expected | ConvertTo-Json -Depth 35 -Compress) $Playing
}
function Toolbar-Geometry($s,[int]$Size,[bool]$Show=$true) {
    $t=$s.toolbar
    $commands=@('subtitle/new','subtitle/open','subtitle/save','video/jump','video/zoom/in','video/zoom/out','video/jump/start','video/jump/end','time/snap/start_video','time/snap/end_video','subtitle/select/visible','time/snap/scene','time/frame/current','time/align','tool/style/manager','subtitle/properties','subtitle/attachment','tool/font_collector','am/meta','tool/assdraw','time/shift','tool/style/assistant','tool/translation_assistant','tool/resampleres','tool/time/postprocess','tool/time/kanji','subtitle/spellcheck','app/options','grid/tag/cycle_hiding')
    if($t.buttons.Count -ne 29 -or ($t.buttons.command -join ',') -cne ($commands -join ',') -or $t.items.Count -ne 36 -or @($t.items | Where-Object {!$_.button}).Count -ne 7 -or $t.system_dpi -le 0) {throw 'Actual toolbar must retain all 29 ordered commands and seven separators with known system DPI.'}
    $device=[Math]::Max(1,[int][Math]::Truncate($Size*$t.system_dpi/96.0))
    $resource=64
    foreach($candidate in @(16,24,32,48,64)) {if($candidate -ge $device) {$resource=$candidate;break}}
    foreach($button in $t.buttons) {
        if($button.frame -ne 0 -or ($button.pixels -join ',') -cne "$resource,$resource" -or !$button.native_digest -or $button.native_digest -cne $button.expected_resource_digest) {throw 'Actual decoded selected native bitmap pixels/frame do not match the independent per-command DPI-aware resource oracle for every button.'}
        if($button.geometry.visible -ne $Show -or $button.image.visible -ne ($Show -and $Size -gt 0) -or $button.hit -ne $Show) {throw 'Actual toolbar button/image visibility or framework mouse hit-test membership differs, including the zero-image boundary.'}
        if($Show) {
            $b=$button.geometry.bounds; $image=$button.image.bounds
            if(($b.x2-$b.x1) -ne ($Size+8) -or ($b.y2-$b.y1) -ne ($Size+8) -or ($image.x2-$image.x1) -ne $Size -or ($image.y2-$image.y1) -ne $Size -or $image.x1-$b.x1 -ne 4 -or $image.y1-$b.y1 -ne 4 -or !(Contains-Bounds $t.flow.bounds $b)) {throw 'Actual button/image bounds do not preserve exact icon size and four-pixel insets inside the real Flow.'}
        }
    }
    if(!$Show) {
        if($t.flow.visible -or $t.row_type -ne 0 -or $t.row_absolute -ne 0 -or $t.cell.bounds.y2 -ne $t.cell.bounds.y1 -or $t.work_cell.bounds.y1 -ne $t.cell.bounds.y1) {throw 'Hidden toolbar must collapse its table row to zero, leave no blank row, and remove native hit targets.'}
        return
    }
    if(!$t.flow.visible -or $t.row_type -ne 2 -or !(Contains-Bounds $t.cell.bounds $t.flow.bounds) -or $t.cell.bounds.y2 -ne $t.work_cell.bounds.y1) {throw 'Shown toolbar must use a measured MinSize row directly above the workspace without overlap or blank gaps.'}
    $rows=@($t.items | Group-Object {$_.geometry.bounds.y1})
    foreach($row in $rows) {
        $items=@($row.Group | Sort-Object {$_.geometry.bounds.x1})
        for($i=0;$i -lt $items.Count;$i++) {
            $b=$items[$i].geometry.bounds
            if(($b.y2-$b.y1) -ne ($Size+8) -or ($b.x2-$b.x1) -ne $(if($items[$i].button) {$Size+8} else {6}) -or !(Contains-Bounds $t.flow.bounds $b)) {throw 'Button/separator Flow items have an incorrect measured size or escaped the row.'}
            if($i -gt 0 -and $b.x1-$items[$i-1].geometry.bounds.x2 -ne 2) {throw 'Adjacent actual Flow items must retain exactly two logical pixels of column spacing.'}
        }
    }
    $ys=@($rows | ForEach-Object {[int]$_.Name} | Sort-Object)
    for($i=1;$i -lt $ys.Count;$i++) {if($ys[$i]-$ys[$i-1] -ne ($Size+10)) {throw 'Wrapped actual Flow rows must retain button height plus two logical pixels of row spacing.'}}
    $first=($t.items.geometry.bounds.y1 | Measure-Object -Minimum).Minimum
    $last=($t.items.geometry.bounds.y2 | Measure-Object -Maximum).Maximum
    if($first-$t.cell.bounds.y1 -ne 4 -or $t.cell.bounds.y2-$last -ne 4) {throw 'Measured toolbar row height must tightly surround every wrapped item with four-pixel top/bottom margins.'}
}
function Toolbar-Page([switch]$Shortcut) {
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    if($Shortcut -or !$s.toolbar.show) {Key 'body' $(if($s.hotkey -ceq 'Ctrl-Shift-P') {'Ctrl+Shift+P'} else {'Alt+O'})}
    else {Click 'toolbar27'}
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and !$s.owner_enabled}
    $script:discordAvailable=[bool]$s.discord_available
    Click 'general'
    return Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq 0 -and $s.targets.toolbarIconSize}
}
function Toolbar-Edit([bool]$Show,[string]$Size) {
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq 0}
    if(((Toolbar-Value $s 'showToolbar') -ceq 'true') -ne $Show) {Click 'showToolbar'}
    Text 'toolbarIconSize' $Size
    return Wait-State {param($s) (Toolbar-Value $s 'toolbarIconSize') -ceq $Size -and ((Toolbar-Value $s 'showToolbar') -ceq 'true') -eq $Show}
}
function Toolbar-Apply([bool]$Show,[int]$Size) {
    $null=Toolbar-Edit $Show ([string]$Size); Click 'apply'
    return Wait-State {
        param($s)
        if($s.fields.apply_enabled -or $s.toolbar.show -ne $Show -or $s.toolbar.size -ne $Size -or $s.toolbar.buttons.Count -ne 29) {return $false}
        foreach($button in $s.toolbar.buttons) {
            $bounds=$button.geometry.bounds; $image=$button.image.bounds
            if($button.geometry.visible -ne $Show -or $button.image.visible -ne ($Show -and $Size -gt 0) -or $button.hit -ne $Show -or ($bounds.x2-$bounds.x1) -ne ($Size+8) -or ($bounds.y2-$bounds.y1) -ne ($Size+8) -or ($image.x2-$image.x1) -ne $Size -or ($image.y2-$image.y1) -ne $Size) {return $false}
        }
        if(!$Show) {return $s.toolbar.flow.visible -eq $false -and $s.toolbar.row_type -eq 0 -and $s.toolbar.row_absolute -eq 0 -and $s.toolbar.cell.bounds.y2 -eq $s.toolbar.cell.bounds.y1 -and $s.toolbar.work_cell.bounds.y1 -eq $s.toolbar.cell.bounds.y1}
        return $s.toolbar.flow.visible -eq $true -and $s.toolbar.row_type -eq 2
    }
}
function Toolbar-OpenBlankAudio {
    # Readiness, the one native POST and the original loaded oracle consume one
    # five-second budget. In particular, adopted ASS data is not a modal barrier.
    $blankDeadline=[Threading.CancellationTokenSource]::new(5000)
    $attempt=@{posted=$false;before=$null;window=$null;target=$null;after=$null;error=$null}
    $clock=[Diagnostics.Stopwatch]::StartNew()
    try {
        $s=Wait-State {
            param($s)
            $blankDeadline.Token.ThrowIfCancellationRequested()
            if($s.fixture_pid -ne $session.Process.Id) {return $false}
            if(!$s.PSObject.Properties['toolbar_blank']) {throw 'Toolbar Blank native observation is missing.'}
            $blank=$s.toolbar_blank
            $attempt.after=$blank
            if($attempt.posted) {
                foreach($name in @('down_count','up_count','before_clicked','clicked')) {
                    if($blank.$name -gt ($attempt.before.$name+1)) {throw "Toolbar Blank dispatched more than once: $name"}
                }
                if(!$s.audio_playback.loaded -or $s.audio_playback.opening) {return $false}
                foreach($name in @('down_count','up_count','before_clicked','clicked')) {
                    if($blank.$name -ne ($attempt.before.$name+1)) {return $false}
                }
                if($blank.source_generation -le $attempt.before.source_generation) {return $false}
                $events=@($blank.events | Where-Object {$_.sequence -gt $attempt.before.sequence})
                if($blank.events_dropped -ne $attempt.before.events_dropped -or $events.Count -ne 4 -or
                    (@($events.phase | Sort-Object) -join ',') -cne 'before_clicked,clicked,down,up') {throw 'Toolbar Blank must retain exactly four actual input callbacks.'}
                $down=@($events | Where-Object phase -ceq 'down')[0]
                if(!$down.owner_enabled -or !$down.visually_enabled -or !$down.commands_ready -or !$down.media_enabled) {throw 'Toolbar Blank was not ready at its actual native Down callback.'}
                return $true
            }
            if(!$s.command_bar_automation.initialized -or !$s.loaded -or $s.loading -or $s.file_open -or $s.open -or
                !$s.owner_enabled -or !$s.commands_ready -or !$s.geometry_ready -or !$blank.owner_enabled -or
                !$blank.commands_ready -or !$blank.enabled -or !$blank.visually_enabled -or !$blank.media_exists -or !$blank.media_enabled) {return $false}
            $target=$s.targets.hotkeyAudioBlank
            if(!$target -or $s.logical_client_size.Count -ne 2) {return $false}
            $tree=(Request 'Controls' '' '' $blankDeadline.Token) | ConvertFrom-Json
            if($tree.WindowManagement -cne 'MultiWindow') {throw 'Toolbar Blank requires the native multi-window tree.'}
            $windows=@(@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups) | Where-Object {$_.title -ceq $target.window_title})
            if(!$windows.Count) {return $false}
            if($windows.Count -ne 1 -or !$windows[0].windowId -or !$windows[0].composition) {throw 'Toolbar Blank window identity is ambiguous or missing.'}
            $window=$windows[0]
            if(($window.bounds.x2-$window.bounds.x1) -ne $s.logical_client_size[0] -or
                ($window.bounds.y2-$window.bounds.y1) -ne $s.logical_client_size[1]) {return $false}
            $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($window.composition)
            $found=$false
            while($pending.Count) {
                $node=$pending.Pop();$b=$node.bounds
                if($node.control -ceq 'Button' -and $b.x1 -eq $target.bounds.x1 -and $b.y1 -eq $target.bounds.y1 -and
                    $b.x2 -eq $target.bounds.x2 -and $b.y2 -eq $target.bounds.y2) {$found=$true;break}
                foreach($child in $node.children) {$pending.Push($child)}
            }
            if(!$found) {return $false}
            if($target.bounds.x2 -le $target.bounds.x1 -or $target.bounds.y2 -le $target.bounds.y1 -or
                $target.center[0] -lt $target.bounds.x1 -or $target.center[0] -ge $target.bounds.x2 -or
                $target.center[1] -lt $target.bounds.y1 -or $target.center[1] -ge $target.bounds.y2 -or
                $target.center[0] -lt 0 -or $target.center[0] -ge $s.logical_client_size[0] -or
                $target.center[1] -lt 0 -or $target.center[1] -ge $s.logical_client_size[1]) {throw 'Toolbar Blank target has invalid current client geometry.'}
            $attempt.before=$blank;$attempt.window=$window | Select-Object windowId,title,bounds;$attempt.target=$target
            $blankDeadline.Token.ThrowIfCancellationRequested()
            $attempt.posted=$true
            $null=Request 'IO' ([string]$window.windowId) "!LeftClick:$($target.center[0]),$($target.center[1])" $blankDeadline.Token
            return $false
        }
        return $s
    } catch {
        $attempt.error=$_.Exception.ToString()
        throw
    } finally {
        [ordered]@{fixture_pid=$session.Process.Id;budget_ms=5000;elapsed_ms=$clock.Elapsed.TotalMilliseconds;attempt=$attempt} |
            ConvertTo-Json -Depth 12 | Set-Content (Join-Path $outputPath ('ToolbarBlankInput'+$session.Process.Id+'.json')) -Encoding utf8NoBOM
        $blankDeadline.Dispose()
    }
}
function Toolbar-PrepareDraft {
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass'); Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    if(($s.events -join "`n") -cne ($script:toolbarEvents -join "`n")) {throw 'Independent complex ASS source did not load exactly.'}
    $null=Toolbar-OpenBlankAudio
    Click 'grid'; Key 'grid' 'Home'; Key 'grid' 'Shift+Down'
    Click 'audioPlay'; $s=Wait-State {param($s) $s.audio_playback.playing -and $s.audio_playback.current -gt $s.audio_playback.first}
    $beforeDraftPlayback=$s.audio_playback
    $sampleRate=[long]$beforeDraftPlayback.rate
    if($sampleRate -le 0) {throw 'Draft playback boundary requires an actual positive source sample rate.'}
    $expectedEndSample=[long][Math]::Ceiling(241290.0*$sampleRate/1000.0)
    $beforeDraft=[ordered]@{playback=$beforeDraftPlayback;owner_fields=$s.owner_fields;body_caret=$s.body_caret;selected=$s.grid.selected}
    Text 'start' '0:00:01.37'; Text 'end' '0:04:01.29'; Text 'actor' 'Pending toolbar Actor Ω'; Text 'effect' 'Pending café effect'; Text 'layer' '-'; Text 'margin' 'oops'
    Click 'body'; Key 'body' 'Ctrl+Home'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,3' -and ($s.grid.selected -join ',') -ceq '0,1' -and !$s.open -and $s.owner_fields.end -ceq '0:04:01.29' -and $s.audio_playback.playing -and $s.audio_playback.rate -eq $sampleRate -and $s.audio_playback.id -eq $beforeDraftPlayback.id -and $s.audio_playback.first -eq $beforeDraftPlayback.first -and $s.audio_playback.end -eq $expectedEndSample -and $s.audio_playback.current -ge $beforeDraftPlayback.current}
    $playing=$s.audio_playback
    $owner=Toolbar-Owner $s
    [ordered]@{fixture_pid=$s.fixture_pid;expected_end_ms=241290;sample_rate=$sampleRate;expected_end_sample=$expectedEndSample;before_draft=$beforeDraft;settled=[ordered]@{playback=$playing;owner_fields=$s.owner_fields;body_caret=$s.body_caret;selected=$s.grid.selected}} | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('ToolbarDraftPlaybackBoundary'+$s.fixture_pid+'.json')) -Encoding utf8NoBOM
    return @{state=$s;owner=$owner;playing=$playing}
}
function Toolbar-ConsumerContext($s) {
    $metadata=[ordered]@{}; foreach($name in @('start','end','actor','effect','layer','margin')) {$metadata[$name]=$s.owner_fields.$name}
    return [ordered]@{source=$s.source;metadata=$metadata;time_fields=$s.time_fields;draft=$s.draft;active=$s.active;anchor=$s.anchor;
        ids=$s.grid.document_ids;selected=$s.grid.selected;columns=$s.grid.columns;styles=$s.styles;attachments=$s.attachments;
        event_times=$s.event_times;video=$s.video;time_mode=$s.time_mode;active_events=$s.source_events[1];selected_events=$s.source_events[2]} | ConvertTo-Json -Depth 35 -Compress
}
function Toolbar-ConsumerStage($s,$Baseline,$Previous,[string]$Text,[int[]]$Caret,[int]$Offset,[string]$Counters,$Playing) {
    $normalized=$Text.Replace("`r`n",'\N')
    $events=@(
        ('Dialogue: 3,0:00:01.00,0:04:00.00,Default,Actor Ω,12,23,34,fx-é,'+$normalized),
        ('Comment: 7,0:00:02.00,0:04:00.00,Default,Comment,1,2,3,kara,'+$normalized),
        $script:toolbarEvents[2],$script:toolbarEvents[3])
    if($s.owner_fields.body -cne $Text -or ($s.body_caret -join ',') -cne ($Caret -join ',') -or ($s.selection -join ',') -cne "$Offset,$Offset,$Offset" -or ($s.events -join "`n") -cne ($events -join "`n")) {throw 'Consumer focus native text/Space differed from the independent UTF16 and complete selected-row ASS oracle.'}
    $expectedContext=Toolbar-ConsumerContext $Baseline | ConvertFrom-Json
    $expectedContext.metadata.actor='Comment'; $expectedContext.metadata.effect='kara'; $expectedContext.metadata.layer='7'; $expectedContext.metadata.margin='1'
    if((Toolbar-ConsumerContext $s) -cne ($expectedContext | ConvertTo-Json -Depth 35 -Compress) -or !$s.modified -or !$s.can_undo -or $s.can_redo -or $s.revision -le $Previous.revision -or $s.committed_revision -le $Previous.committed_revision -or $s.source_events[0] -le $Previous.source_events[0]) {throw 'Consumer focus typing must change only selected-row text/history/caret and reload the active committed metadata editors, preserving ASS metadata/timing, IDs, row selection, styles, attachments and video.'}
    if($s.open -or $s.toolbar.show -or $s.toolbar.focus.role -cne 'body' -or !$s.toolbar.focus.visible -or !$s.focus.host_body -or (@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress) -cne $Counters) {throw 'Native keys after consumer hide must stay in the visible body without any hidden toolbar dispatch.'}
    $audio=$s.audio_playback
    if(!$audio.loaded -or $audio.opening -or $audio.starting -or $audio.playing -or $audio.stopping -or $audio.completed -or $audio.id -ne 0 -or $audio.first -ne $Playing.first -or $audio.end -ne $Playing.end -or $audio.rate -ne $Playing.rate -or $audio.samples -ne $Playing.samples -or $audio.provider -cne $Playing.provider -or $audio.error -cne '' -or $audio.current -lt $Previous.audio_playback.current -or $audio.current -gt $Playing.end) {throw 'Body text commits must settle the existing subtitle-content playback stop: id0, stopped flags, retained source/range, no error and bounded final clock.'}
    Toolbar-Geometry $s 16 $false
}
function Toolbar-ConsumerEvidence($s) {
    return [ordered]@{focus=$s.focus;toolbar_focus=$s.toolbar.focus;show=$s.toolbar.show;size=$s.toolbar.size;row_height=($s.toolbar.cell.bounds.y2-$s.toolbar.cell.bounds.y1);
        counters=@($s.toolbar.buttons | Select-Object before,clicked);owner_fields=$s.owner_fields;events=$s.events;body_caret=$s.body_caret;selection=$s.selection;
        active=$s.active;anchor=$s.anchor;grid_selected=$s.grid.selected;event_times=$s.event_times;revision=$s.revision;committed_revision=$s.committed_revision;source_events=$s.source_events;modified=$s.modified;can_undo=$s.can_undo;can_redo=$s.can_redo;playback=$s.audio_playback}
}
function Toolbar-ConsumerFocusSupplement {
    $draft=Toolbar-PrepareDraft; $s=$draft.state; $baseline=$s; $owner=$draft.owner; $playing=$draft.playing
    Toolbar-Options $s $true 16 -Disk; Toolbar-Geometry $s 16
    $enterBindings=@(foreach($binding in $s.hotkey_map) {if($binding.Count -eq 3 -and $binding[0] -ceq 'Subtitle Edit Box' -and $binding[1] -ceq 'grid/line/next/create' -and $binding[2] -ceq 'Enter') {,$binding}})
    if($enterBindings.Count -ne 1) {throw 'Terminal consumer scene requires the actual restored Subtitle Edit Box Enter binding to grid/line/next/create.'}
    $before=@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress
    $evidence=[ordered]@{schema='toolbar-consumer-focus-supplement-v1';scope='Fixture-only native Ctrl+Shift+F12 option toggle exercises the production live consumer without a Preferences modal; not Preferences transaction coverage.';status='pending';enter_binding=$enterBindings[0];context=(Toolbar-ConsumerContext $s | ConvertFrom-Json);before_focus=(Toolbar-ConsumerEvidence $s);stages=@()}
    $path=Join-Path $outputPath 'ToolbarConsumerFocusSupplement.json'
    $evidence | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
    $target=Resolve-Target 'toolbar27'; $outside=$s.targets.body.center
    $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
    $null=Request 'IO' $target.id "!LeftDown:$($target.target.center[0]),$($target.target.center[1])"
    $s=Wait-State {param($s) !$s.open -and $s.owner_enabled -and $s.focus.host_id -ne 0 -and $s.toolbar.focus.role -ceq 'toolbar27' -and $s.toolbar.focus.visible}
    $focused=$s.focus.host_id; Toolbar-Unchanged $s $owner $playing
    $null=Request 'IO' $target.id "!MouseMove:$($outside[0]),$($outside[1])"; $null=Request 'IO' $target.id "!LeftUp:$($outside[0]),$($outside[1])"
    $s=CommandsBar-Barrier
    if($s.focus.host_id -ne $focused -or $s.toolbar.focus.role -cne 'toolbar27' -or !$s.toolbar.focus.visible -or (@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress) -cne $before) {throw 'Native toolbar press/drag-off/release must establish actual visible toolbar focus without dispatch or owner edits.'}
    Toolbar-Unchanged $s $owner $playing; $evidence.toolbar_focused=Toolbar-ConsumerEvidence $s
    $null=Request 'IO' $target.id '!KeyPress:Ctrl+Shift+F12'
    $s=Wait-State {param($s) !$s.open -and !$s.toolbar.show -and $s.toolbar.focus.role -ceq 'body' -and $s.toolbar.focus.visible -and $s.focus.host_body -and $s.toolbar.row_type -eq 0 -and $s.toolbar.row_absolute -eq 0 -and $s.toolbar.cell.bounds.y1 -eq $s.toolbar.cell.bounds.y2}
    Toolbar-Geometry $s 16 $false; Toolbar-Unchanged $s $owner $playing
    if((@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress) -cne $before) {throw 'Consumer hide dispatched a toolbar command instead of rerouting focus.'}
    $evidence.after_hide=Toolbar-ConsumerEvidence $s; $evidence | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
    $previous=$s
    $null=Request 'IO' $target.id '!KeyPress:Ctrl+A'; $null=Request 'IO' $target.id '!Type:Toolbar focus probe Ω'
    foreach($stage in @(@('Type','Toolbar focus probe Ω',@(0,21,0,21),21),@('Space','Toolbar focus probe Ω ',@(0,22,0,22),22))) {
        $spaceInput=@{char_sent=$false;char_attempts=0;key_sequence_before=$previous.owner_key_sequence}
        if($stage[0] -cne 'Type') {$null=Request 'IO' $target.id ('!KeyPress:'+$stage[0])}
        $text=[string]$stage[1]; $caret=[int[]]$stage[2]
        $s=Wait-State {
            param($s)
            if($stage[0] -ceq 'Space' -and !$spaceInput.char_sent) {
                if($s.owner_key_sequence -le $spaceInput.key_sequence_before -or $s.owner_last_chord -cne 'Space') {return $false}
                Toolbar-Unchanged $s (Toolbar-Owner $previous)
                if($s.open -or $s.toolbar.focus.role -cne 'body' -or !$s.toolbar.focus.visible -or !$s.focus.host_body -or (@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress) -cne $before) {throw 'Native Space key-only phase must preserve the validated21-unit body/history/caret and body focus without hidden toolbar dispatch.'}
                $spaceInput.key_sequence_after=$s.owner_key_sequence; $spaceInput.key_only_actual=Toolbar-ConsumerEvidence $s
                $spaceInput.char_sent=$true; $spaceInput.char_attempts++
                $evidence.space_input=$spaceInput; $evidence | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
                $null=Request 'IO' $target.id '!Type: '
                return $false
            }
            return $s.owner_fields.body -ceq $text -and ($s.body_caret -join ',') -ceq ($caret -join ',') -and $s.audio_playback.id -eq 0 -and !$s.audio_playback.starting -and !$s.audio_playback.playing -and !$s.audio_playback.stopping
        }
        $evidence.stages += [ordered]@{native_input=$stage[0];expected_body=$text;expected_caret=$caret;expected_selection=@($stage[3],$stage[3],$stage[3]);actual=(Toolbar-ConsumerEvidence $s)}
        $evidence | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
        Toolbar-ConsumerStage $s $baseline $previous $text $caret $stage[3] $before $playing
        $previous=$s
    }
    $null=Request 'IO' $target.id '!KeyPress:Enter'
    $s=Wait-State {param($s) $s.active -eq 2 -and ($s.grid.selected -join ',') -ceq '2' -and $s.owner_fields.body -ceq '{\pos(100,200)}Tail 😀' -and ($s.body_caret -join ',') -ceq '0,0,0,0' -and !$s.draft}
    $expectedEvents=@(
        'Dialogue: 3,0:00:01.37,0:04:01.29,Default,Actor Ω,12,23,34,fx-é,Toolbar focus probe Ω ',
        'Comment: 7,0:00:01.37,0:04:01.29,Default,Comment,1,2,3,kara,Toolbar focus probe Ω ',
        $script:toolbarEvents[2],$script:toolbarEvents[3])
    $expectedFields=[ordered]@{start='0:00:06.00';end='0:00:09.00';actor='Tail';effect='fx';layer='2';margin='4';body='{\pos(100,200)}Tail 😀'}
    $evidence.stages += [ordered]@{native_input='Enter';expected_command='grid/line/next/create';expected_events=$expectedEvents;expected_owner_fields=$expectedFields;expected_caret=@(0,0,0,0);expected_selection=@(0,0,0);actual=(Toolbar-ConsumerEvidence $s);post_enter_media_scope='Observed only: default Enter intentionally changes active row and media timing context; no playback preservation claim.'}
    $evidence | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
    if(($s.events -join "`n") -cne ($expectedEvents -join "`n") -or (ConvertTo-Json -InputObject $s.event_times -Depth 4 -Compress) -cne '[[1370,241290],[1370,241290],[6000,9000],[8000,12500]]' -or ($s.owner_fields | ConvertTo-Json -Compress) -cne ($expectedFields | ConvertTo-Json -Compress) -or $s.anchor -ne 2 -or ($s.selection -join ',') -cne '0,0,0' -or !$s.modified -or !$s.can_undo -or $s.can_redo -or $s.revision -le $previous.revision -or $s.committed_revision -le $previous.committed_revision) {throw 'Restored native Enter must commit only the literal valid timing range to the two selected events and navigate to unchanged row2 with reset caret and real undo history.'}
    foreach($name in @('source','styles','attachments','video','time_mode')) {if((ConvertTo-Json -InputObject $s.$name -Depth 35 -Compress) -cne (ConvertTo-Json -InputObject $baseline.$name -Depth 35 -Compress)) {throw "Restored native Enter changed excluded consumer state: $name"}}
    if(($s.grid.document_ids -join ',') -cne ($baseline.grid.document_ids -join ',') -or ($s.grid.columns -join ',') -cne ($baseline.grid.columns -join ',') -or $s.open -or $s.toolbar.show -or $s.toolbar.focus.role -cne 'body' -or !$s.toolbar.focus.visible -or !$s.focus.host_body -or (@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress) -cne $before) {throw 'Restored native Enter changed IDs/columns or dispatched an invisible toolbar instead of retaining visible body focus.'}
    Toolbar-Geometry $s 16 $false
    $evidence.status='passed'; $evidence | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath $path -Encoding utf8NoBOM
    $result.consumer_focus_supplement_passed=$true
}
function Run-Toolbar {
    $result.screenshots=@(); $result.case_ids=@(); $result.case_count=0; $result.expected_case_count=26; $result.consumer_focus_supplement_passed=$false
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    Toolbar-Options $s $true 16 -Disk; Toolbar-Geometry $s 16
    $s=CommandsBar-Capture 'ToolbarStartup16All29NativeFrames' 'body'; Toolbar-Case 'ToolbarStartup16All29NativeFrames' $s
    $before=$s.toolbar.buttons[27]
    $s=Toolbar-Page
    if($s.toolbar.buttons[27].before -ne ($before.before+1) -or $s.toolbar.buttons[27].clicked -ne ($before.clicked+1) -or $s.toolbar.ui.minimum -ne 0 -or $s.toolbar.ui.maximum -ne 2147483647) {throw 'Actual Options button must dispatch exactly once and spinner must preserve wx default integer range.'}
    Toolbar-Case 'ToolbarNativeOptionsButtonDispatchesOnce' $s
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    $draft=Toolbar-PrepareDraft; $s=$draft.state; $owner=$draft.owner; $playing=$draft.playing
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $unrelated=Toolbar-WithoutConfig $store
    $null=Toolbar-Page; $s=Toolbar-Edit $false '32'
    Toolbar-Options $s $true 16 -Disk; Toolbar-Unchanged $s $owner $playing
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed complete persisted config bytes.'}
    Toolbar-Unchanged $s $owner $playing; Toolbar-Case 'ToolbarStagedSizeAndVisibilityCancelPreservesBytes' $s
    $null=Toolbar-Page
    foreach($case in @(@('-1','ToolbarNegativeSizeRejected'),@('20x','ToolbarInvalidSuffixRejected'),@('2147483648','ToolbarOverflowSizeRejected'))) {
        $null=Toolbar-Edit $true $case[0]
        $s=Wait-State {param($s) $s.toolbar.ui.valid -is [bool] -and $s.toolbar.ui.up -is [bool] -and $s.toolbar.ui.down -is [bool] -and !$s.toolbar.ui.valid -and !$s.toolbar.ui.up -and !$s.toolbar.ui.down -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        Toolbar-Options $s $true 16 -Disk; Toolbar-Unchanged $s $owner $playing
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Invalid size wrote persisted options.'}
        Toolbar-Case $case[1] $s
    }
    $null=Toolbar-Edit $true '2147483647'; $s=Wait-State {param($s) $s.toolbar.ui.valid -and !$s.toolbar.ui.up -and $s.toolbar.ui.down -and $s.fields.accept_enabled}
    Toolbar-Options $s $true 16 -Disk; Toolbar-Unchanged $s $owner $playing
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancelled INT_MAX draft changed persisted toolbar configuration.'}
    Toolbar-Options $s $true 16 -Disk; Toolbar-Geometry $s 16; Toolbar-Unchanged $s $owner $playing
    Toolbar-Case 'ToolbarWxIntMaxDraftValidCancelPreservesOwner' $s
    $null=Toolbar-Page; $s=Toolbar-Apply $true 20
    Toolbar-Options $s $true 20 -Disk; Toolbar-Geometry $s 20; Toolbar-Unchanged $s $owner $playing
    if($s.audio_playback.current -le $playing.current) {throw 'Actual playback clock did not advance across toolbar Apply.'}
    $form=CommandsBar-Capture 'ToolbarApplied20NativePreferencesForm' 'toolbarIconSize'
    $form | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'ToolbarApplied20NativePreferencesForm.json') -Encoding utf8NoBOM
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Toolbar-Unchanged $s $owner $playing
    $s=CommandsBar-Capture 'ToolbarApply20WhilePlayingPreservesComplexDraft' 'body'; Toolbar-Case 'ToolbarApply20WhilePlayingPreservesComplexDraft' $s
    $null=Toolbar-Page
    foreach($size in @(0,16,24,32,48,64)) {
        $s=Toolbar-Apply $true $size; Toolbar-Options $s $true $size -Disk; Toolbar-Geometry $s $size; Toolbar-Unchanged $s $owner $playing
        if($size -eq 0 -and ($s.toolbar.ui.down -or !$s.toolbar.ui.up -or !$s.toolbar.ui.valid)) {throw 'Zero must be a valid wx lower boundary with only decrement disabled.'}
        if((Toolbar-WithoutConfig ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))) -cne $unrelated) {throw 'Toolbar size Apply changed unrelated persisted configuration.'}
        Click 'cancel'; $s=Wait-State {param($s) !$s.open}
        $id='ToolbarSize'+$size+'All29NativeFramesAndFlow'
        $s=CommandsBar-Capture $id 'body'; Toolbar-Unchanged $s $owner $playing; Toolbar-Case $id $s
        $null=Toolbar-Page
    }
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    $resizeBaseline=$s
    $wideRows=@($s.toolbar.items.geometry.bounds.y1 | Select-Object -Unique).Count
    $session.ResizeCommandsBarOwner(1100,960,[string]$s.targets.body.window_title)
    $s=Wait-State {
        param($s)
        $height=$s.grid.viewport_bounds[3]-$s.grid.viewport_bounds[1]
        return $s.logical_client_size[0] -eq 1100 -and @($s.toolbar.items.geometry.bounds.y1 | Select-Object -Unique).Count -gt $wideRows -and $height -gt 0 -and ($height -ge $s.grid.total -or $s.grid.page -eq $height)
    }
    Toolbar-Geometry $s 64; Toolbar-ResizeUnchanged $s $owner $resizeBaseline $playing
    $s=CommandsBar-Capture 'ToolbarNarrowResizeWrapsButtonsAndSeparators' 'body'; Toolbar-ResizeUnchanged $s $owner $resizeBaseline $playing; Toolbar-Case 'ToolbarNarrowResizeWrapsButtonsAndSeparators' $s
    $narrowHeight=$s.toolbar.cell.bounds.y2-$s.toolbar.cell.bounds.y1
    $narrowColumnPublication=$s.grid.column_layout_publications
    $session.ResizeCommandsBarOwner(1360,960,[string]$s.targets.body.window_title)
    $s=Wait-State {
        param($s)
        $height=$s.grid.viewport_bounds[3]-$s.grid.viewport_bounds[1]
        $viewportReady=$s.grid.page -eq $height
        if($height -ge $s.grid.total) {
            $count=@($s.grid.document_ids).Count
            $viewportReady=$count -gt 0 -and ($s.grid.ids -join ',') -ceq ($s.grid.document_ids -join ',') -and
                @($s.grid.rows).Count -eq $count -and ($s.grid.rows.row -join ',') -ceq ((0..($count-1)) -join ',')
        }
        $columnsReady=$s.grid.column_layout_publications -gt $narrowColumnPublication -and
            ($s.grid.columns -join ',') -ceq ($resizeBaseline.grid.columns -join ',') -and
            ($s.grid.viewport_bounds[2]-$s.grid.viewport_bounds[0]) -eq ($resizeBaseline.grid.viewport_bounds[2]-$resizeBaseline.grid.viewport_bounds[0])
        return $s.logical_client_size[0] -eq 1360 -and $s.logical_client_size[1] -eq 960 -and ($s.toolbar.cell.bounds.y2-$s.toolbar.cell.bounds.y1) -lt $narrowHeight -and $height -gt 0 -and $viewportReady -and $columnsReady
    }
    if(($s.grid.viewport_bounds[2]-$s.grid.viewport_bounds[0]) -ne ($resizeBaseline.grid.viewport_bounds[2]-$resizeBaseline.grid.viewport_bounds[0])) {throw 'Restoring the owner width did not restore the original grid viewport width.'}
    Toolbar-Geometry $s 64; Toolbar-ResizeUnchanged $s $owner $resizeBaseline $playing; Toolbar-Unchanged $s $owner $playing
    $s=CommandsBar-Capture 'ToolbarWideResizeRestoresMeasuredRowHeight' 'body'; Toolbar-ResizeUnchanged $s $owner $resizeBaseline $playing; Toolbar-Unchanged $s $owner $playing; Toolbar-Case 'ToolbarWideResizeRestoresMeasuredRowHeight' $s
    if($s.focus.host_id -ne 0 -or $s.toolbar.focus.role -cne 'none' -or $s.toolbar.focus.visible) {throw 'Preferences hide focus path must start with independently observed cleared owner focus.'}
    $old=$s.targets.toolbar27
    $null=Toolbar-Page; $s=Toolbar-Apply $false 64
    Toolbar-Options $s $false 64 -Disk; Toolbar-Geometry $s 64 $false; Toolbar-Unchanged $s $owner $playing
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    if(!$s.owner_enabled -or $s.focus.host_id -ne 0 -or $s.toolbar.focus.role -cne 'none' -or $s.toolbar.focus.visible) {throw 'Closing Preferences after hiding must preserve cleared owner focus without stealing focus for the body or invisible toolbar.'}
    $before=@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress
    $target=Resolve-Target 'body'; $null=Request 'IO' $target.id '!KeyPress:Enter'; $null=Request 'IO' $target.id '!KeyPress:Space'
    $s=CommandsBar-Barrier
    if($s.open -or $s.focus.host_id -ne 0 -or $s.toolbar.focus.role -cne 'none' -or $s.toolbar.focus.visible -or (@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress) -cne $before) {throw 'Native Enter and Space with cleared owner focus must neither dispatch a hidden toolbar command nor steal focus.'}
    Toolbar-Unchanged $s $owner $playing; Toolbar-Case 'ToolbarHiddenCancelPreservesClearedOwnerFocus' $s
    $s=CommandsBar-Capture 'ToolbarHideApplyCollapsesRowWithoutBlankSpace' 'body'; Toolbar-Case 'ToolbarHideApplyCollapsesRowWithoutBlankSpace' $s
    $before=@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress
    # The old Options point now exposes the live waveform, so its native click
    # intentionally stages the audio start. Derive that effect before input;
    # retain the entire prior owner oracle except these three known fields.
    $audioBounds=$s.targets.audioDisplay.bounds
    $scaleX=[double]$s.native_client_size[0]/$s.logical_client_size[0]; $scaleY=[double]$s.native_client_size[1]/$s.logical_client_size[1]
    $routedX=[Math]::Floor([Math]::Floor($old.center[0]*$scaleX)/$scaleX); $routedY=[Math]::Floor([Math]::Floor($old.center[1]*$scaleY)/$scaleY)
    if($routedX -lt $audioBounds.x1 -or $routedX -ge $audioBounds.x2 -or $routedY -lt $audioBounds.y1 -or $routedY -ge $audioBounds.y2 -or $s.audio_display.width -ne ($audioBounds.x2-$audioBounds.x1)) {throw 'Former Options point must independently target the exposed native waveform with matching logical width.'}
    if($s.audio_playback.rate -le 0 -or $s.audio_playback.samples -le 0) {throw 'Independent click-time clamp requires actual positive source rate and sample count.'}
    $sourceDuration=[long][Math]::Floor($s.audio_playback.samples*1000.0/$s.audio_playback.rate)
    $preWave=$s.audio_display
    $preProbe=$s.toolbar_waveform
    if($null -eq $preProbe -or $preProbe.current_dragging -isnot [bool] -or $preProbe.current_dragging -or $preProbe.down_count -ne 0 -or ($preWave.range -join ',') -cne '1370,241290') {throw 'Former-button input requires a non-dragging waveform with no prior waveform Down and the independently staged original range.'}
    $inputConfig=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    if($inputConfig.Audio.Auto.Commit -ne $false -or $inputConfig.Audio.Auto.Focus -ne $false -or $inputConfig.Audio.Auto.Scroll -ne $true -or $inputConfig.Audio.Snap.Enable -ne $true -or $inputConfig.Audio.Snap.Distance -ne 8 -or $inputConfig.Audio.'Lock Scroll on Cursor' -ne $true) {throw 'Event-time waveform oracle requires the audited Auto Commit/Focus off, Auto Scroll/Lock Cursor/Snap on and eight-pixel snap configuration.'}
    $clickEvidence=[ordered]@{
        status='planned';requested_point=$old.center;logical_client=$s.logical_client_size;native_client=$s.native_client_size;scale=@($scaleX,$scaleY);routed_point=@($routedX,$routedY);audio_bounds=$audioBounds
        pre_request=[ordered]@{viewport=@($preWave.start,$preWave.end);width=$preWave.width;height=$preWave.height;range=$preWave.range;down_count=$preProbe.down_count;dragging=$preProbe.current_dragging;source_generation=$s.toolbar_blank.source_generation;source_path=$s.toolbar_blank.source_path;rate=$s.audio_playback.rate;samples=$s.audio_playback.samples;duration=$sourceDuration}
        input=$null;expected_raw_range=$null;expected_fields=$null;snap_guard=$null
        scope='Native Down after-handler tuple is used only under the audited body-click configuration; it is not a generic pre-Down snapshot. No actual output range participates in expected-time calculation.'
        synchronous_contract='AudioWaveform::MouseDown body Preview: no assigned on_range_preview, Auto Commit off; visual callbacks do not set viewport, dragging suppresses cursor follow. Snapshot inputs are copied before geometry getters.'
        candidate_source_contract='At the frozen revision WorkspaceWindow::RefreshAudioMarkers builds SetSnapPoints and snapshot keyframes from the same keyframe loop; the fixture does not inject snap points. Include all context/range endpoints and video regardless of drawing for a stronger no-near-candidate guard.'
    }
    $clickEvidencePath=Join-Path $outputPath 'ToolbarHiddenNativeOldButtonClickExpected.json'
    $clickEvidence | ConvertTo-Json -Depth 15 | Set-Content -LiteralPath $clickEvidencePath -Encoding utf8NoBOM
    $target=Resolve-Target 'body'; $null=Request 'IO' $target.id "!LeftClick:$($old.center[0]),$($old.center[1])"
    $s=CommandsBar-Barrier
    $clickEvidence.input=$s.toolbar_waveform; $clickEvidence.status='observed'
    $clickEvidence | ConvertTo-Json -Depth 15 | Set-Content -LiteralPath $clickEvidencePath -Encoding utf8NoBOM
    if($s.open -or (@($s.toolbar.buttons | Select-Object before,clicked) | ConvertTo-Json -Compress) -cne $before) {throw 'Native click at the formerly visible Options button still dispatched a hidden toolbar command.'}
    if($null -eq $s.toolbar_waveform -or $s.toolbar_waveform.down_count -ne ($preProbe.down_count+1) -or $null -eq $s.toolbar_waveform.observation) {throw 'The single native old-point POST must produce exactly one fresh waveform Down.'}
    $waveInput=$s.toolbar_waveform.observation
    foreach($field in @('sequence','x','y','left','ctrl','shift','alt','handled','observer_phase','start','end','width','height','duration','dragging','contexts','keyframes','video_position','source_generation','source_path','rate','samples','bounds','logical_client','native_client')) {
        if($null -eq $waveInput.PSObject.Properties[$field] -or ($field -cne 'video_position' -and $null -eq $waveInput.$field)) {throw "Waveform Down observation is missing a required input field: $field"}
    }
    if($waveInput.sequence -ne $s.toolbar_waveform.down_count -or $waveInput.observer_phase -cne 'after-waveform-handler' -or $waveInput.left -cne $true -or $waveInput.ctrl -cne $false -or $waveInput.shift -cne $false -or $waveInput.alt -cne $false -or $waveInput.handled -cne $true -or $waveInput.dragging -cne $true) {throw 'Fresh waveform observation must be one handled left Down without modifiers in the audited after-handler dragging phase.'}
    if($waveInput.x -ne ($routedX-$audioBounds.x1) -or $waveInput.y -ne ($routedY-$audioBounds.y1) -or $waveInput.x -lt 0 -or $waveInput.x -ge $waveInput.width -or $waveInput.y -le 22 -or $waveInput.y -ge $waveInput.height) {throw 'Actual native waveform Down coordinates must match the independently routed old point inside the body, below the 22-pixel ruler.'}
    if($waveInput.width -ne $preWave.width -or $waveInput.height -ne $preWave.height -or $waveInput.width -ne ($audioBounds.x2-$audioBounds.x1) -or $waveInput.height -ne ($audioBounds.y2-$audioBounds.y1) -or ($waveInput.end-$waveInput.start) -ne ($preWave.end-$preWave.start) -or ($waveInput.logical_client -join ',') -cne ($clickEvidence.logical_client -join ',') -or ($waveInput.native_client -join ',') -cne ($clickEvidence.native_client -join ',') -or ($waveInput.bounds | ConvertTo-Json -Compress) -cne ($audioBounds | ConvertTo-Json -Compress)) {throw 'Waveform event geometry/client/zoom must match pre-request geometry without resize.'}
    if($waveInput.duration -ne $sourceDuration -or $waveInput.source_generation -ne $clickEvidence.pre_request.source_generation -or $waveInput.source_path -cne $clickEvidence.pre_request.source_path -or $waveInput.rate -ne $clickEvidence.pre_request.rate -or $waveInput.samples -ne $clickEvidence.pre_request.samples) {throw 'Waveform event duration and provider identity must match the pre-request source without replacement.'}
    $span=$waveInput.end-$waveInput.start
    $clickTime=$waveInput.start+$waveInput.x*$span/[double]$waveInput.width
    $clickStart=[long][Math]::Min($sourceDuration,[Math]::Max(0,[Math]::Round($clickTime,0,[MidpointRounding]::AwayFromZero)))
    $snapRadius=[long][Math]::Round(8.0*$span/$waveInput.width,0,[MidpointRounding]::AwayFromZero)
    $candidates=@($preWave.range)+@($waveInput.keyframes)
    foreach($context in $waveInput.contexts) {
        if(@($context).Count -ne 3) {throw 'Observed context must supply both original timing endpoints and its selected flag.'}
        $candidates+=@($context[0],$context[1])
    }
    if($null -ne $waveInput.video_position) {$candidates+=$waveInput.video_position}
    $nearCandidates=@($candidates | Where-Object {[Math]::Abs([double]$_-$clickStart) -le $snapRadius})
    $displayStartMs=10*[long][Math]::Floor(($clickStart+5)/10.0)
    $expectedOwner=$owner | ConvertFrom-Json; $expectedBackup=$expectedOwner.owner | ConvertFrom-Json
    $expectedBackup.owner_fields.start=Toolbar-AssTime $clickStart; $expectedBackup.time_fields.start=Toolbar-AssTime $clickStart; $expectedBackup.time_fields.duration=Toolbar-AssTime (241290-$displayStartMs)
    $clickEvidence.expected_raw_range=@($clickStart,241290); $clickEvidence.interpolated_ms=$clickTime
    $clickEvidence.expected_fields=[ordered]@{owner_fields_start=$expectedBackup.owner_fields.start;time_fields_start=$expectedBackup.time_fields.start;time_fields_duration=$expectedBackup.time_fields.duration}
    $clickEvidence.snap_guard=[ordered]@{enabled=$true;distance_pixels=8;radius_ms=$snapRadius;candidate_times=$candidates;near_candidates=$nearCandidates;uses_after_handler_range=$false}
    $clickEvidence.status='independently_calculated'
    $clickEvidence | ConvertTo-Json -Depth 15 | Set-Content -LiteralPath $clickEvidencePath -Encoding utf8NoBOM
    if($nearCandidates.Count -ne 0) {throw 'The stronger complete snap-candidate guard must exclude every original endpoint/keyframe/video candidate near raw event-time expected start.'}
    $expectedOwner.owner=$expectedBackup | ConvertTo-Json -Depth 30 -Compress; $owner=$expectedOwner | ConvertTo-Json -Depth 35 -Compress
    if(!$s.focus.audio -or ($s.audio_display.range -join ',') -cne "$clickStart,241290") {throw 'Former toolbar point must reach the exposed native waveform and stage only its independently calculated start, not a hidden toolbar.'}
    Toolbar-Geometry $s 64 $false; Toolbar-Unchanged $s $owner $playing; Toolbar-Case 'ToolbarHiddenNativeOldButtonClickCannotDispatch' $s
    Click 'viewMenu'; $null=Wait-State {param($s) $s.targets.optionsMenu}; Click 'optionsMenu'
    $s=Wait-State {param($s) $s.open -and $s.layout_ready}; Toolbar-Unchanged $s $owner $playing
    Toolbar-Case 'ToolbarHiddenViewOptionsMenuRemainsAvailable' $s
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $s=Toolbar-Page -Shortcut
    Toolbar-Unchanged $s $owner $playing; Toolbar-Case 'ToolbarHiddenNativeOptionsShortcutRemainsAvailable' $s
    $null=Toolbar-Edit $false '32'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.toolbar.size -eq 32}
    Toolbar-Unchanged $s $owner $playing
    Click 'audioStop'; $null=Wait-State {param($s) !$s.audio_playback.playing}; Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}
    if(($s.events -join "`n") -cne ($script:toolbarEvents -join "`n") -or $s.modified -or $s.can_undo -or $s.can_redo) {throw 'Toolbar sequence changed complete committed source or pristine history before restart.'}
    $s=CommandsBar-Restart 'toolbar-hidden32'; Toolbar-Options $s $false 32 -Disk; Toolbar-Geometry $s 32 $false
    if($s.loaded -or (Toolbar-WithoutConfig ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))) -cne $unrelated) {throw 'Hidden toolbar restart changed unrelated persisted config or unexpectedly opened a document.'}
    Toolbar-Case 'ToolbarHiddenOk32FreshRestartPersistsBothValues' $s
    $null=Toolbar-Page -Shortcut; $null=Toolbar-Edit $true '24'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.toolbar.show -and $s.toolbar.size -eq 24}
    Toolbar-Options $s $true 24 -Disk; Toolbar-Geometry $s 24
    $s=CommandsBar-Capture 'ToolbarShowOk24RestoresFullNativeComposition' 'body'; Toolbar-Case 'ToolbarShowOk24RestoresFullNativeComposition' $s
    $draft=Toolbar-PrepareDraft; $s=$draft.state; $owner=$draft.owner; $playing=$draft.playing
    $null=Toolbar-Page; $null=Toolbar-Edit $false '48'
    $generation=(Wait-State {param($s) $s.open}).generation
    $beforeReset=Without-LiveOptions ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -EditorPalette
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and (Toolbar-Value $s 'toolbarIconSize') -ceq '48'}
    Toolbar-Options $s $true 24 -Disk
    if($s.generation -ne $generation -or !$s.fields.apply_enabled -or (Toolbar-Value $s 'showToolbar') -cne 'false') {throw 'Declining reset discarded or committed pending toolbar preferences.'}
    Toolbar-Unchanged $s $owner $playing; Toolbar-Case 'ToolbarResetNoPreservesPendingAndAppliedValues' $s
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    Toolbar-Options $s $true 16 -Disk; Toolbar-Geometry $s 16
    if((Toolbar-Value $s 'toolbarIconSize') -cne '16' -or (Toolbar-Value $s 'showToolbar') -cne 'true' -or (Without-LiveOptions ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -EditorPalette) -cne $beforeReset) {throw 'Immediate reset failed to persist only approved defaults or refresh the toolbar form.'}
    Toolbar-Unchanged $s $owner $playing; Toolbar-Case 'ToolbarResetYesImmediatelyRestores16AndShown' $s
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Toolbar-Unchanged $s $owner $playing
    Click 'audioStop'; $null=Wait-State {param($s) !$s.audio_playback.playing}; Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}
    if(($s.events -join "`n") -cne ($script:toolbarEvents -join "`n") -or $s.modified -or $s.can_undo -or $s.can_redo) {throw 'Reset changed complete committed source or pristine history.'}
    $s=CommandsBar-Restart 'toolbar-restored16'; Toolbar-Options $s $true 16 -Disk; Toolbar-Geometry $s 16
    if((Without-LiveOptions ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -EditorPalette) -cne $beforeReset) {throw 'Reset/restart changed unrelated read-only persisted options.'}
    $s=CommandsBar-Capture 'ToolbarResetSurvivesCancelAndFreshRestart' 'body'; Toolbar-Case 'ToolbarResetSurvivesCancelAndFreshRestart' $s
    Toolbar-ConsumerFocusSupplement
    CommandsBar-Finish
    if(!$result.consumer_focus_supplement_passed -or $result.case_count -ne $result.expected_case_count -or $result.assertions.Count -ne $result.expected_case_count -or @($result.case_ids | Sort-Object -Unique).Count -ne $result.expected_case_count) {throw 'Toolbar report did not contain all 26 independent report-safe cases and the consumer-only focus supplement.'}
    $result.status='passed'; $result.normal_exit=$true
}
