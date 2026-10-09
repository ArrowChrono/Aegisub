function DummyVideo-Owner($State) {
    foreach ($field in @('path','revision','can_undo','can_redo','modified','active_row','anchor_row')) {
        if ($State.$field -cne $script:dummyBaseline.$field) { throw "Dummy video changed subtitle $field." }
    }
    if (($State.selected_rows -join ',') -cne ($script:dummyBaseline.selected_rows -join ',') -or
        ($State.ids -join ',') -cne ($script:dummyBaseline.ids -join ',') -or $State.errors.Count) { throw 'Dummy video changed subtitle selection/identity or reported an error.' }
}
function DummyVideo-Unchanged($State, $Before) {
    DummyVideo-Owner $State
    foreach ($field in @('width','height','fps','frames','pattern')) {
        if ($State.dummy_options.$field -ne $Before.dummy_options.$field) { throw "Unaccepted dummy form persisted $field." }
    }
    if (($State.dummy_options.color -join ',') -cne ($Before.dummy_options.color -join ',') -or
        $State.video_loaded -ne $Before.video_loaded -or $State.video_generation -ne $Before.video_generation -or
        $State.video_opening -or $State.video_provider -cne $Before.video_provider) { throw 'Unaccepted dummy form changed color options or the current video source.' }
}
function DummyVideo-Open {
    Timeline-Menu 'dummyOpen'
    return Export-WaitState { param($s) $s.dummy_open -and !$s.dummy_color_open -and !$s.owner_enabled -and $s.targets.dummyWidth -and $s.targets.dummyAccept }
}
function DummyVideo-Closed {
    return Export-WaitState { param($s) !$s.dummy_open -and !$s.dummy_color_open -and $s.owner_enabled -and !$s.video_opening }
}
function DummyVideo-Preset {
    $beforeTree=(Request 'Controls') | ConvertFrom-Json
    $previous=@($beforeTree.Popups | ForEach-Object { [string]$_.windowId })
    Export-Click 'dummyResolution'
    $resolved=@{}
    $null=Export-WaitState {
        param($s)
        $tree=(Request 'Controls') | ConvertFrom-Json
        if ($tree.WindowManagement -cne 'MultiWindow') { throw 'Dummy resolution requires actual native multi-window Controls.' }
        $matches=@()
        foreach ($popup in @($tree.Popups)) {
            if (!$popup.windowId -or !$popup.composition -or [string]$popup.windowId -cin $previous) { continue }
            $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($popup.composition)
            while ($pending.Count) {
                $node=$pending.Pop()
                if ($node.control -ceq 'ListItemBackground') {
                    $labels=[Collections.Generic.Stack[object]]::new();$labels.Push($node);$found=$false
                    while ($labels.Count) {
                        $label=$labels.Pop()
                        if ($label.elementText -ceq '1280x720 (HD 720p)') { $found=$true }
                        foreach ($child in $label.children) { $labels.Push($child) }
                    }
                    if ($found -and $node.bounds.x2 -gt $node.bounds.x1 -and $node.bounds.y2 -gt $node.bounds.y1) { $matches+=@{id=[string]$popup.windowId;bounds=$node.bounds} }
                }
                foreach ($child in $node.children) { $pending.Push($child) }
            }
        }
        if ($matches.Count -gt 1) { throw 'Dummy resolution preset is not unique in the newly opened native popup.' }
        if ($matches.Count -ne 1) { return $false }
        $resolved.id=$matches[0].id;$resolved.bounds=$matches[0].bounds
        return $true
    }
    $x=[int](($resolved.bounds.x1+$resolved.bounds.x2)/2);$y=[int](($resolved.bounds.y1+$resolved.bounds.y2)/2)
    $null=Request 'IO' $resolved.id "!LeftClick:$x,$y"
    return Export-WaitState { param($s) $s.controls.dummyWidth.text -ceq '1280' -and $s.controls.dummyHeight.text -ceq '720' -and $s.controls.dummyResolution.text -ceq '1280x720 (HD 720p)' }
}
function DummyVideo-Color([string] $Html, [bool] $Accept) {
    $before=Export-WaitState { param($s) $s.dummy_open -and !$s.dummy_color_open }
    Export-Click 'dummyColor'
    $null=Export-WaitState { param($s) $s.dummy_color_open -and $s.targets.colorHtml -and $s.targets.colorAccept -and $s.targets.colorCancel -and !$s.owner_enabled }
    Export-Type 'colorHtml' $Html
    $null=Export-WaitState { param($s) $s.controls.colorAccept.enabled }
    Export-Capture 'colorHtml' "Dummy color child $Html"
    Export-Click $(if ($Accept) { 'colorAccept' } else { 'colorCancel' })
    $closed=Export-WaitState { param($s) $s.dummy_open -and !$s.dummy_color_open -and !$s.owner_enabled -and $s.targets.dummyColor }
    if (!$Accept -and ($closed.dummy_color -join ',') -cne ($before.dummy_color -join ',')) { throw 'Color child Cancel changed the parent color draft.' }
    DummyVideo-Unchanged $closed $script:dummyBaseline
    return $closed
}
function DummyVideo-Scenario {
    if ($Transport -ne 'http') { throw 'Dummy video representative scenario requires native HTTP.' }
    $result.visual_artifacts=@()
    $script:dummyBaseline=Export-WaitState { param($s) $s.geometry_ready -and $s.targets.videoMenu -and $s.owner_enabled -and !$s.dummy_open }
    if ($script:dummyBaseline.video_loaded -or $script:dummyBaseline.modified -or $script:dummyBaseline.can_undo) { throw 'Expected independently loaded subtitle baseline without video/history edits.' }
    foreach ($close in @('cancel','escape')) {
        $null=DummyVideo-Open
        foreach ($entry in @(@('dummyWidth','321'),@('dummyHeight','241'),@('dummyFps','29.97'),@('dummyFrames','77'))) { Export-Type $entry[0] $entry[1] }
        $draft=Export-WaitState { param($s) $s.controls.dummyAccept.enabled }
        DummyVideo-Unchanged $draft $script:dummyBaseline
        if ($close -ceq 'cancel') { Export-Click 'dummyCancel' } else { Export-Key 'dummyWidth' '!KeyPress:ESC' }
        DummyVideo-Unchanged (DummyVideo-Closed) $script:dummyBaseline
    }
    $null=DummyVideo-Open
    $null=DummyVideo-Preset
    Export-Type 'dummyWidth' '1'
    Export-Click 'dummyWidthDown'
    $null=Export-WaitState { param($s) $s.controls.dummyWidth.text -ceq '1' }
    Export-Click 'dummyWidthUp'
    $null=Export-WaitState { param($s) $s.controls.dummyWidth.text -ceq '2' }
    Export-Type 'dummyWidth' '10000'
    Export-Click 'dummyWidthUp'
    $null=Export-WaitState { param($s) $s.controls.dummyWidth.text -ceq '10000' }
    Export-Click 'dummyWidthDown'
    $null=Export-WaitState { param($s) $s.controls.dummyWidth.text -ceq '9999' }
    Export-Type 'dummyWidth' '640'
    foreach ($invalid in @('','0','1000.1','23.976023976023978')) {
        if ($invalid.Length) { Export-Type 'dummyFps' $invalid } else {
            Export-Click 'dummyFps';Export-Key 'dummyFps' '!KeyPress:Ctrl+A';Export-Key 'dummyFps' '!KeyPress:Backspace'
            $null=Export-WaitState { param($s) $s.controls.dummyFps.text -ceq '' }
        }
        $disabled=Export-WaitState { param($s) !$s.controls.dummyAccept.enabled -and $s.controls.dummyFps.text -ceq $invalid }
        DummyVideo-Unchanged $disabled $script:dummyBaseline
        if ($invalid -ceq '23.976023976023978') { Export-Capture 'dummyFps' 'Full precision FPS draft rejected without rounding the input' }
        Export-Key 'dummyFps' '!KeyPress:Enter'
        $stillOpen=Export-WaitState { param($s) $s.dummy_open -and !$s.controls.dummyAccept.enabled -and $s.controls.dummyFps.text -ceq $invalid }
        DummyVideo-Unchanged $stillOpen $script:dummyBaseline
    }
    Export-Type 'dummyFps' '23.976024'
    $sixDigit=Export-WaitState { param($s) $s.controls.dummyAccept.enabled -and $s.controls.dummyFps.text -ceq '23.976024' }
    DummyVideo-Unchanged $sixDigit $script:dummyBaseline
    Export-Capture 'dummyFps' 'Six decimal FPS draft accepted without truncating the input'
    Export-Type 'dummyFps' '23.976'
    Export-Click 'dummyFpsUp'
    $fpsUp=Export-WaitState { param($s) $s.controls.dummyAccept.enabled -and [Math]::Abs([double]$s.controls.dummyFps.text-24.076) -lt 0.000000001 }
    DummyVideo-Unchanged $fpsUp $script:dummyBaseline
    Export-Capture 'dummyFps' 'FPS mouse step up preserving six decimal numeric precision'
    Export-Click 'dummyFpsDown'
    $fpsDown=Export-WaitState { param($s) $s.controls.dummyAccept.enabled -and [Math]::Abs([double]$s.controls.dummyFps.text-23.976) -lt 0.000000001 }
    DummyVideo-Unchanged $fpsDown $script:dummyBaseline
    Export-Type 'dummyFrames' '1'
    $invalidFrames=Export-WaitState { param($s) !$s.controls.dummyAccept.enabled }
    DummyVideo-Unchanged $invalidFrames $script:dummyBaseline
    Export-Key 'dummyFrames' '!KeyPress:Enter'
    $null=Export-WaitState { param($s) $s.dummy_open -and !$s.controls.dummyAccept.enabled }
    Export-Type 'dummyFrames' '128'
    $null=DummyVideo-Color '#abcdef' $false
    $acceptedColor=DummyVideo-Color '#123456' $true
    if (($acceptedColor.dummy_color -join ',') -cne '18,52,86') { throw 'Accepted color child did not update the RGB draft.' }
    Export-Click 'dummyPattern'
    $null=Export-WaitState { param($s) $s.dummy_pattern -ne $script:dummyBaseline.dummy_options.pattern }
    Export-Click 'dummyCancel'
    DummyVideo-Unchanged (DummyVideo-Closed) $script:dummyBaseline
    $seed=DummyVideo-Open
    if (($seed.dummy_color -join ',') -cne ($script:dummyBaseline.dummy_options.color -join ',') -or
        $seed.dummy_pattern -ne $script:dummyBaseline.dummy_options.pattern) { throw 'Cancelled parent form leaked color/pattern drafts into reopen seeds.' }
    foreach ($entry in @(@('dummyWidth','width'),@('dummyHeight','height'),@('dummyFps','fps'),@('dummyFrames','frames'))) {
        if ([double]$seed.controls.($entry[0]).text -ne [double]$script:dummyBaseline.dummy_options.($entry[1])) { throw "Cancelled dummy form leaked numeric seed: $($entry[0])" }
    }
    foreach ($entry in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','23.976'),@('dummyFrames','128'))) { Export-Type $entry[0] $entry[1] }
    $null=DummyVideo-Color '#123456' $true
    $pattern=Export-WaitState { param($s) $s.dummy_open -and !$s.dummy_color_open }
    if (!$pattern.controls.dummyPattern.selected) { Export-Click 'dummyPattern' }
    $prepared=Export-WaitState { param($s) $s.controls.dummyAccept.enabled -and $s.dummy_pattern -and $s.controls.dummyPattern.selected -and ($s.dummy_color -join ',') -ceq '18,52,86' }
    if ($prepared.controls.dummyDuration.text -notlike 'Resulting duration: *' -or $prepared.controls.dummyDuration.text -like '*—*') { throw 'Valid custom duration was not calculated.' }
    DummyVideo-Unchanged $prepared $script:dummyBaseline
    Export-Capture 'dummyWidth' 'Complete custom dummy video form'
    Export-Click 'dummyAccept'
    $video=Export-WaitState { param($s) !$s.dummy_open -and $s.owner_enabled -and $s.video_loaded -and !$s.video_opening -and $s.video_provider -ceq 'Dummy' -and $s.video_width -eq 640 -and $s.video_height -eq 360 -and $s.video_frames -eq 128 -and [Math]::Abs($s.video_fps-23.976) -lt 0.000000001 -and $s.displayed_frame -ge 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
    DummyVideo-Owner $video
    if ($video.video_generation -le $script:dummyBaseline.video_generation -or $video.dummy_options.width -ne 640 -or $video.dummy_options.height -ne 360 -or
        $video.dummy_options.frames -ne 128 -or [Math]::Abs($video.dummy_options.fps-23.976) -ge 0.000000001 -or
        ($video.dummy_options.color -join ',') -cne '18,52,86' -or !$video.dummy_options.pattern) { throw 'Accepted dummy provider or persisted options mismatch.' }
    Export-Capture 'videoMenu' 'Owner displaying accepted checkerboard dummy provider'
    $reopen=DummyVideo-Open
    foreach ($entry in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','23.976'),@('dummyFrames','128'))) {
        if ($reopen.controls.($entry[0]).text -cne $entry[1]) { throw "Accepted dummy reopen seed mismatch: $($entry[0])" }
    }
    if (($reopen.dummy_color -join ',') -cne '18,52,86' -or !$reopen.controls.dummyPattern.selected) { throw 'Accepted dummy reopen lost color/pattern.' }
    Export-Type 'dummyWidth' '800'
    Export-Click 'dummyCancel'
    $final=DummyVideo-Closed
    DummyVideo-Unchanged $final $video
    [ordered]@{preset='1280x720 (HD 720p)';six_decimal_fps_draft=$sixDigit.controls.dummyFps.text;fps_mouse_step_up=$fpsUp.controls.dummyFps.text;fps_mouse_step_down=$fpsDown.controls.dummyFps.text;width=$video.video_width;height=$video.video_height;fps=$video.video_fps;frames=$video.video_frames;color=$video.dummy_options.color;checkerboard=$video.dummy_options.pattern;duration=$prepared.controls.dummyDuration.text;provider=$video.video_provider;generation=$video.video_generation;displayed_frame=$video.displayed_frame;surface_drawn_frame=$video.surface_drawn_frame;subtitle_revision=$final.revision;subtitle_modified=$final.modified;subtitle_can_undo=$final.can_undo;reopen_cancel_preserved_generation=$final.video_generation} |
        ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $outputPath 'dummy-video-critical-results.json') -Encoding utf8
    $result.assertions+='Native dummy Cancel/Escape isolation, real resolution popup row selection, mouse spinner bounds, invalid FPS/frames Enter rejection, color child Cancel/Accept and parent rollback'
    $result.assertions+='FPS precision limit retains over-precision text with OK disabled and Enter ignored; six decimal valid input and mouse 23.976 -> 24.076 -> 23.976 stepping preserve numeric value'
    $result.assertions+='Custom 640x360/23.976/128 RGB checkerboard accepted through the real Dummy provider and rendered surface; persisted reopen seeds and subtitle history/source preservation after Cancel'
}
