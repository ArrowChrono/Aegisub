function VideoAspect-Resolve([string] $Name) {
    $resolved=@{}
    $null=Export-WaitState {
        param($s)
        if (!$s.geometry_ready -or !$s.targets.$Name) { return $false }
        $target=$s.targets.$Name
        if ($target.center.Count -ne 2) { throw "Missing AR native target center: $Name" }
        $tree=(Request 'Controls') | ConvertFrom-Json
        if ($tree.WindowManagement -cne 'MultiWindow') { throw 'AR scenario requires actual native multi-window Controls.' }
        $windows=@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups)
        $hosts=@($windows | Where-Object { [string]$_.windowId -ceq [string]$target.window_id })
        if (!$hosts.Count) { return $false }
        if ($hosts.Count -ne 1 -or $hosts[0].title -cne $target.window_title -or !$hosts[0].composition) { throw "AR native host ID/title is not unique: $Name" }
        $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($hosts[0].composition)
        $matches=@()
        while ($pending.Count) {
            $node=$pending.Pop();$b=$node.bounds;$expected=$target.bounds
            if (($node.control -or $target.kind -ceq 'composition') -and
                $b.x1 -eq $expected.x1 -and $b.y1 -eq $expected.y1 -and $b.x2 -eq $expected.x2 -and $b.y2 -eq $expected.y2) { $matches+=@($node) }
            foreach ($child in $node.children) { $pending.Push($child) }
        }
        if (!$matches.Count) { return $false }
        if ($matches.Count -ne 1) { throw "AR native control geometry is not unique: $Name ($($matches.Count))" }
        if ($target.bounds.x2 -le $target.bounds.x1 -or $target.bounds.y2 -le $target.bounds.y1) { return $false }
        $resolved.target=$target;$resolved.id=[string]$hosts[0].windowId
        return $true
    }
    return $resolved
}
function VideoAspect-Click([string] $Name) {
    $resolved=VideoAspect-Resolve $Name
    $null=Request 'IO' $resolved.id "!LeftClick:$($resolved.target.center[0]),$($resolved.target.center[1])"
}
function VideoAspect-Menu([string] $Leaf) {
    $null=Export-WaitState { param($s) $s.owner_enabled -and !$s.aspect_open -and !$s.message_open }
    $null=VideoAspect-Resolve 'videoMenu'
    Export-Click 'videoMenu'
    $away=VideoAspect-Resolve 'videoClose'
    $null=Request 'IO' $away.id "!MouseMove:$($away.target.center[0]),$($away.target.center[1])"
    $parent=VideoAspect-Resolve 'videoAspectMenu'
    if ($parent.id -cne $away.id -or
        ($parent.target.center[0] -eq $away.target.center[0] -and $parent.target.center[1] -eq $away.target.center[1])) { throw 'AR hover transition requires distinct rows in the same actual Video popup.' }
    $null=Request 'IO' $parent.id "!MouseMove:$($parent.target.center[0]),$($parent.target.center[1])"
    $null=VideoAspect-Resolve $Leaf
    if (!$script:aspectMenuCaptured) {
        $null=VideoAspect-Resolve 'aspectDefault'
        Export-Capture 'aspectDefault' 'Native aspect ratio submenu with selected Default radio item'
        $script:aspectMenuCaptured=$true
    }
    VideoAspect-Click $Leaf
}
function VideoAspect-Owner($State) {
    foreach ($name in @('path','revision','can_undo','can_redo','modified','active_row','anchor_row','selected_rows','rows','ids','info','styles','events','extradata')) {
        if (($State.$name | ConvertTo-Json -Depth 8 -Compress) -cne ($script:aspectBaseline.$name | ConvertTo-Json -Depth 8 -Compress)) { throw "AR changed subtitle owner/history: $name" }
    }
    if ($State.errors.Count) { throw 'AR reported an unexpected application error.' }
}
function VideoAspect-Source($State) {
    VideoAspect-Owner $State
    foreach ($name in @('video_width','video_height','video_generation','video_provider','video_frames','displayed_frame')) {
        if ($State.$name -cne $script:aspectSource.$name) { throw "AR stretched or replaced raw video source: $name" }
    }
    if (!$State.video_loaded -or $State.video_opening -or $State.surface_drawn_frame -ne $State.displayed_frame) { throw 'AR lost the loaded, drawn source frame.' }
}
function VideoAspect-State([double] $Ratio,[string] $Mode,[bool] $Detached) {
    $state=Export-WaitState {
        param($s)
        $v=$s.surface_viewport
        if ($s.aspect_open -or $s.message_open -or !$s.owner_enabled -or $s.detached -ne $Detached -or
            $s.aspect_mode -cne $Mode -or [Math]::Abs($s.aspect_ratio-$Ratio) -gt 0.000000001 -or
            $s.surface_drawn_frame -ne $s.displayed_frame -or $v.width -le 0 -or $v.height -le 0) { return $false }
        return [Math]::Abs($v.width-$Ratio*$v.height) -le [Math]::Max(1.0,$Ratio)
    }
    VideoAspect-Source $state
    if ($Detached) {
        $v=$state.surface_viewport;$w=$state.surface_width;$h=$state.surface_height
        if ($w -le 0 -or $h -le 0 -or $v.width -gt $w -or $v.height -gt $h -or
            $v.x -ne [Math]::Floor(($w-$v.width)/2) -or $v.y -ne [Math]::Floor(($h-$v.height)/2) -or
            ($v.width -ne $w -and $v.height -ne $h)) { throw 'Detached AR viewport is not a centered letterbox fit.' }
    }
    $script:aspectChecks+=@([ordered]@{mode=$Mode;ratio=$state.aspect_ratio;detached=$Detached;viewport=$state.surface_viewport;output_width=$state.surface_width;output_height=$state.surface_height;raw_width=$state.video_width;raw_height=$state.video_height;generation=$state.video_generation;provider=$state.video_provider;frame=$state.displayed_frame;drawn_frame=$state.surface_drawn_frame})
    return $state
}
function VideoAspect-Open {
    VideoAspect-Menu 'aspectCustom'
    $state=Export-WaitState { param($s) $s.aspect_open -and !$s.owner_enabled -and $s.targets.aspectInput -and $s.targets.aspectAccept -and $s.targets.aspectCancel }
    foreach ($name in @('aspectInput','aspectAccept','aspectCancel')) { $null=VideoAspect-Resolve $name }
    VideoAspect-Source $state
    if ([Math]::Abs([double]$state.controls.aspectInput.text-$state.aspect_ratio) -gt 0.000001) { throw 'AR form was not seeded with the current display aspect ratio.' }
    return $state
}
function VideoAspect-Custom([string] $AspectText,[double] $Ratio,[bool] $Detached) {
    $null=VideoAspect-Open
    Export-Type 'aspectInput' $AspectText
    $null=VideoAspect-Resolve 'aspectInput'
    Export-Capture 'aspectInput' "Complete custom aspect ratio form: $AspectText"
    VideoAspect-Click 'aspectAccept'
    $state=VideoAspect-State $Ratio 'custom' $Detached
    $null=VideoAspect-Resolve 'videoCanvas'
    Export-Capture 'videoCanvas' "Rendered custom AR $AspectText (detached=$Detached)"
    return $state
}
function VideoAspect-Dummy {
    $null=DummyVideo-Open
    foreach ($entry in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','23.976'),@('dummyFrames','128'))) { Export-Type $entry[0] $entry[1] }
    $null=Export-WaitState { param($s) $s.controls.dummyAccept.enabled }
    Export-Capture 'dummyWidth' 'AR source: real 640x360 Dummy provider form'
    Export-Click 'dummyAccept'
    $null=DummyVideo-Closed
    return Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.video_provider -ceq 'Dummy' -and $s.video_width -eq 640 -and $s.video_height -eq 360 -and $s.video_frames -eq 128 -and $s.displayed_frame -ge 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
}
function VideoAspect-Scenario {
    if ($Transport -ne 'http') { throw 'AR representative scenario requires native HTTP.' }
    $result.visual_artifacts=@();$script:aspectChecks=@();$script:aspectMenuCaptured=$false
    $script:aspectBaseline=Export-WaitState { param($s) $s.geometry_ready -and $s.owner_enabled -and $s.targets.videoMenu -and !$s.video_loaded }
    $script:dummyBaseline=$script:aspectBaseline
    if ($script:aspectBaseline.modified -or $script:aspectBaseline.can_undo) { throw 'AR expected an independently loaded clean subtitle baseline.' }
    foreach ($name in @('videoAspectMenu','aspectDefault','aspect43','aspect169','aspect235','aspectCustom')) {
        if ($name -cnotin @($script:aspectBaseline.aspect_menu.PSObject.Properties.Name)) { throw "Missing no-video AR menu observation: $name" }
        if ($script:aspectBaseline.aspect_menu.$name) { throw "No-video AR menu is enabled: $name" }
    }
    $script:aspectSource=VideoAspect-Dummy
    $null=VideoAspect-State (16.0/9.0) 'default' $false
    foreach ($entry in @(@('aspect43',(4.0/3.0),'4:3'),@('aspect169',(16.0/9.0),'16:9'),@('aspect235',2.35,'2.35'),@('aspectDefault',(16.0/9.0),'default'))) {
        VideoAspect-Menu $entry[0]
        $null=VideoAspect-State $entry[1] $entry[2] $false
    }
    foreach ($close in @('cancel','escape')) {
        $before=VideoAspect-Open
        Export-Type 'aspectInput' '2.1'
        if ($close -ceq 'cancel') { VideoAspect-Click 'aspectCancel' } else { Export-Key 'aspectInput' '!KeyPress:ESC' }
        $null=VideoAspect-State $before.aspect_ratio $before.aspect_mode $false
    }
    $beforeBlank=VideoAspect-Open
    Export-Click 'aspectInput'
    Export-Key 'aspectInput' '!KeyPress:Ctrl+A'
    Export-Key 'aspectInput' '!KeyPress:Backspace'
    $blank=Export-WaitState { param($s) $s.aspect_open -and !$s.message_open -and $s.controls.aspectInput.text -ceq '' }
    VideoAspect-Source $blank
    VideoAspect-Click 'aspectAccept'
    $null=VideoAspect-State $beforeBlank.aspect_ratio $beforeBlank.aspect_mode $false
    foreach ($entry in @(@('16:9',(16.0/9.0)),@('853x480',(853.0/480.0)),@('.5',0.5),@('5.0',5.0))) { $null=VideoAspect-Custom $entry[0] $entry[1] $false }
    foreach ($invalid in @('1:0','5.01','nonsense')) {
        $before=VideoAspect-Open
        Export-Type 'aspectInput' $invalid
        VideoAspect-Click 'aspectAccept'
        $error=Export-WaitState { param($s) $s.message_open -and $s.targets.message_ok }
        VideoAspect-Source $error
        if ($error.message_title -cne 'Invalid Aspect Ratio' -or $error.message_text -cne 'Invalid value! Aspect ratio must be between 0.5 and 5.0.' -or
            !$error.aspect_open -or $error.owner_enabled -or $error.aspect_ratio -ne $before.aspect_ratio -or $error.aspect_mode -cne $before.aspect_mode) { throw 'Invalid AR did not produce the correctly owned stock error while preserving the display ratio.' }
        $null=VideoAspect-Resolve 'message_ok'
        Export-Capture 'message_ok' "Stock invalid aspect ratio error: $invalid"
        VideoAspect-Click 'message_ok'
        $retained=Export-WaitState { param($s) !$s.message_open -and $s.aspect_open -and !$s.owner_enabled -and $s.targets.aspectInput }
        if ($retained.aspect_ratio -ne $before.aspect_ratio -or $retained.aspect_mode -cne $before.aspect_mode -or $retained.controls.aspectInput.text -cne $invalid) { throw 'Dismissed AR error lost the draft or changed the ratio.' }
        VideoAspect-Click 'aspectCancel'
        $null=VideoAspect-State $before.aspect_ratio $before.aspect_mode $false
    }
    Timeline-Menu 'videoDetach'
    $null=VideoAspect-State 5.0 'custom' $true
    VideoAspect-Menu 'aspect43'
    $null=VideoAspect-State (4.0/3.0) '4:3' $true
    $null=VideoAspect-Custom '853x480' (853.0/480.0) $true
    Timeline-Menu 'videoDetach'
    $null=VideoAspect-State (853.0/480.0) 'custom' $false
    $oldGeneration=$script:aspectSource.video_generation
    $script:aspectSource=VideoAspect-Dummy
    if ($script:aspectSource.video_generation -le $oldGeneration) { throw 'Accepted replacement Dummy source did not advance generation.' }
    $final=VideoAspect-State (16.0/9.0) 'default' $false
    $null=VideoAspect-Resolve 'videoCanvas'
    Export-Capture 'videoCanvas' 'Replacement source restores default 16:9 AR without subtitle edits'
    [ordered]@{checks=$script:aspectChecks;invalid_inputs=@('1:0','5.01','nonsense');legal_inputs=@('16:9','853x480','.5','5.0');replacement_generation=$final.video_generation;subtitle_revision=$final.revision;subtitle_modified=$final.modified;subtitle_can_undo=$final.can_undo} |
        ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'video-aspect-critical-results.json') -Encoding utf8
    $result.assertions+='Native nested AR menu hover, no-video disabled state, default and 4:3/16:9/2.35 presets preserve provider raw geometry/generation and subtitle history'
    $result.assertions+='Custom AR Cancel/Escape and blank Accept cancellation, fraction/resolution/boundary parsing, exact stock errors and draft preservation, detached letterbox fit and source-replacement reset'
}
