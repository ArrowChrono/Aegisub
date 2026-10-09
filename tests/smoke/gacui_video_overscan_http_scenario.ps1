function VideoOverscan-Capture([string] $Label) {
    $before=Export-WaitState { param($s) $s.surface_drawn_frame -eq $s.displayed_frame -and $s.targets.videoCanvas }
    Export-Key 'videoCanvas' '!KeyPress:F8'
    $state=Export-WaitState { param($s) $s.capture_error -or $s.surface_captures.Count -eq $before.surface_captures.Count+1 }
    if ($state.capture_error) { throw $state.capture_error }
    $bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath $state.surface_captures[-1]))
    if ($bytes.Length -ne $state.surface_width*$state.surface_height*4) { throw 'Incomplete retained diagnostic capture.' }
    Export-Capture 'videoCanvas' $Label
    return @{state=$state;bytes=$bytes;label=$Label;path=$state.surface_captures[-1]}
}
function VideoOverscan-Pixel($Capture,[int] $X,[int] $Y) {
    $state=$Capture.state
    if ($X -lt 0 -or $Y -lt 0 -or $X -ge $state.surface_width -or $Y -ge $state.surface_height) { throw 'Pixel oracle sampled outside retained surface.' }
    $offset=4*($Y*$state.surface_width+$X)
    return @($Capture.bytes[$offset],$Capture.bytes[$offset+1],$Capture.bytes[$offset+2])
}
function VideoOverscan-Point($Capture,[double] $X,[double] $Y) {
    $v=$Capture.state.surface_viewport
    return VideoOverscan-Pixel $Capture ($v.x+[int][Math]::Floor($X*$v.width)) ($Capture.state.surface_height-$v.y-$v.height+[int][Math]::Floor($Y*$v.height))
}
function VideoOverscan-Check($Off,$On,[double] $Ratio,[bool] $Bars=$false) {
    $a=$Off.state;$b=$On.state
    if ($a.displayed_frame -ne $b.displayed_frame -or $a.video_generation -ne $b.video_generation -or
        $a.surface_width -ne $b.surface_width -or $a.surface_height -ne $b.surface_height -or
        ($a.surface_viewport | ConvertTo-Json -Compress) -cne ($b.surface_viewport | ConvertTo-Json -Compress) -or
        $a.overscan_enabled -or !$b.overscan_enabled -or !$b.overscan_menu_selected -or
        $a.playback_phase -ne 0 -or $b.playback_phase -ne 0 -or $b.surface_present_count -le $a.surface_present_count) { throw 'Paused option toggle failed to redraw the same provider frame/viewport or synchronize the real menu mark.' }
    $samples=@()
    foreach ($entry in @(@('double-layer',.008,.5,2),@('single-layer',.025,.5,1),@('AR-branch',.042,.5,$(if($Ratio -gt 1.75){1}else{0})),@('clear-center',.25,.5,0),@('rounded-corner',.05,.05,1))) {
        $base=VideoOverscan-Point $Off $entry[1] $entry[2]
        $actual=VideoOverscan-Point $On $entry[1] $entry[2]
        $expected=@($base)
        for($layer=0;$layer -lt $entry[3];$layer++) {
            for($channel=0;$channel -lt 3;$channel++) { $expected[$channel]=(.5*$expected[$channel]+.5*@(30,70,200)[$channel]) }
        }
        for($channel=0;$channel -lt 3;$channel++) { if([Math]::Abs($actual[$channel]-$expected[$channel]) -gt 2) { throw "Overscan $($entry[0]) channel $channel mismatch: expected $($expected -join ',') actual $($actual -join ',')" } }
        $samples+=@([ordered]@{region=$entry[0];normalized=@($entry[1],$entry[2]);layers=$entry[3];off=$base;on=$actual;expected=$expected})
    }
    if ($Bars) {
        $v=$b.surface_viewport
        if ($v.y -gt 0) { $bar=VideoOverscan-Pixel $On ([int]($b.surface_width/2)) 0;$split=$b.surface_height-$v.height }
        elseif($v.x -gt 0) { $bar=VideoOverscan-Pixel $On 0 ([int]($b.surface_height/2));$split=$b.surface_width-$v.width }
        else { throw 'Odd detached resize did not create letterbox bars.' }
        if (($bar -join ',') -cne '0,0,0' -or $split%2 -ne 1) { throw 'Overscan tinted the black letterbox or did not cover odd asymmetric bar rounding.' }
        $samples+=@([ordered]@{region='black-letterbox';rgb=$bar;total_bar_pixels=$split})
    }
    VideoAspect-Owner $b
    $script:overscanEvidence+=@([ordered]@{label=$On.label;ratio=$Ratio;off_capture=$Off.path;on_capture=$On.path;frame=$b.displayed_frame;viewport=$b.surface_viewport;size=@($b.surface_width,$b.surface_height);samples=$samples})
}
function VideoOverscan-Toggle([bool] $Enabled) {
    Timeline-Menu 'videoOverscan'
    return Export-WaitState { param($s) $s.overscan_enabled -eq $Enabled -and $s.overscan_menu_selected -eq $Enabled -and !$s.targets.videoOverscan -and $s.surface_drawn_frame -eq $s.displayed_frame }
}
function VideoOverscan-Pair([string] $Label,[double] $Ratio,[bool] $Bars=$false) {
    $state=Export-WaitState { param($s) $s.targets.videoCanvas }
    if ($state.overscan_enabled) { $null=VideoOverscan-Toggle $false }
    $off=VideoOverscan-Capture "$Label mask off"
    $null=VideoOverscan-Toggle $true
    $on=VideoOverscan-Capture "$Label mask on"
    VideoOverscan-Check $off $on $Ratio $Bars
}
function VideoOverscan-Save([string] $Target,[string] $Name) {
    $canvas=VideoAspect-Resolve 'videoCanvas'
    $null=Request 'IO' $canvas.id "!RightClick:$($canvas.target.center[0]),$($canvas.target.center[1])"
    $null=VideoAspect-Resolve $Target
    Export-Click $Target
    $null=Export-WaitState { param($s) $s.file_open -and $s.targets.fileSave }
    Export-Type 'fileName' $Name
    Export-Click 'fileSave'
    $null=Export-WaitState { param($s) !$s.file_open -and $s.owner_enabled }
    if (!(Test-Path -LiteralPath (Join-Path $outputPath $Name))) { throw 'Native context Save PNG did not produce an artifact.' }
}
function VideoOverscan-Png([string] $Name) {
    $bitmap=[Drawing.Bitmap]::new((Join-Path $outputPath $Name))
    try {
        if($bitmap.Width -ne 640 -or $bitmap.Height -ne 360) { throw 'Saved source PNG inherited AR/zoom/letterbox dimensions.' }
        $samples=@()
        foreach($point in @(@(5,180),@(16,180),@(27,180),@(600,21),@(160,180))) {
            $p=$bitmap.GetPixel($point[0],$point[1]);$rgb=@([int]$p.R,[int]$p.G,[int]$p.B)
            if(($rgb -join ',') -cne '180,180,180') { throw "User PNG contains mask or corrupted provider pixel: $Name at $($point -join ',') = $($rgb -join ',')" }
            $samples+=@([ordered]@{xy=$point;rgb=$rgb})
        }
        return [ordered]@{path=$Name;width=$bitmap.Width;height=$bitmap.Height;samples=$samples}
    } finally { $bitmap.Dispose() }
}
function VideoOverscan-Subtitles {
    $raw=[Drawing.Bitmap]::new((Join-Path $outputPath 'overscan-raw.png'))
    $rendered=[Drawing.Bitmap]::new((Join-Path $outputPath 'overscan-rendered.png'))
    try {
        $samples=@();$count=0
        for($y=315;$y -lt 355;$y++) {
            for($x=200;$x -lt 440;$x++) {
                $p=$rendered.GetPixel($x,$y)
                if($p.R -gt 200 -and $p.G -gt 200 -and $p.B -lt 100) {
                    $r=$raw.GetPixel($x,$y)
                    if($r.R -ne 180 -or $r.G -ne 180 -or $r.B -ne 180) { throw 'Raw PNG retained subtitle pixels.' }
                    $count++
                    if($samples.Count -lt 12) { $samples+=@([ordered]@{xy=@($x,$y);raw=@([int]$r.R,[int]$r.G,[int]$r.B);rendered=@([int]$p.R,[int]$p.G,[int]$p.B)}) }
                }
            }
        }
        if($count -lt 20) { throw 'Rendered PNG lacks the active Accent subtitle while raw remains gray.' }
        return [ordered]@{frame=60;region=@(200,315,440,355);accent_pixel_count=$count;samples=$samples}
    } finally { $raw.Dispose();$rendered.Dispose() }
}
function VideoOverscan-Scroll([string] $Name,[bool] $Horizontal) {
    $resolved=VideoAspect-Resolve $Name
    $tree=(Request 'Controls') | ConvertFrom-Json
    $windows=@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups)
    $hosts=@($windows | Where-Object { [string]$_.windowId -ceq $resolved.id })
    if($hosts.Count -ne 1) { throw 'Native scrollbar host is not unique.' }
    $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($hosts[0].composition)
    $matches=@();$expected=$resolved.target.bounds;$kind=if($Horizontal){'HScroll'}else{'VScroll'}
    while($pending.Count) {
        $node=$pending.Pop();$b=$node.bounds
        if($node.control -ceq $kind -and $b.x1 -eq $expected.x1 -and $b.y1 -eq $expected.y1 -and $b.x2 -eq $expected.x2 -and $b.y2 -eq $expected.y2) { $matches+=@($node) }
        foreach($child in $node.children) { $pending.Push($child) }
    }
    if($matches.Count -ne 1) { throw 'Controls does not uniquely expose the actual native scrollbar.' }
    $pending=[Collections.Generic.Stack[object]]::new();$pending.Push(@{node=$matches[0];parent=$null;grandparent=$null})
    $buttons=@()
    while($pending.Count) {
        $item=$pending.Pop();$node=$item.node
        if($node.control -ceq 'Button') { $buttons+=@($item) }
        foreach($child in $node.children) { $pending.Push(@{node=$child;parent=$node;grandparent=$item.parent}) }
    }
    if($buttons.Count -ne 3) { throw 'Native image scrollbar lacks its two arrows and one actual draggable thumb.' }
    $ordered=@($buttons | Sort-Object { if($Horizontal){$_.node.bounds.x2-$_.node.bounds.x1}else{$_.node.bounds.y2-$_.node.bounds.y1} } -Descending)
    $thumb=$ordered[0];$b=$thumb.node.bounds;$track=$thumb.grandparent.bounds
    $size=if($Horizontal){$b.x2-$b.x1}else{$b.y2-$b.y1}
    $second=if($Horizontal){$ordered[1].node.bounds.x2-$ordered[1].node.bounds.x1}else{$ordered[1].node.bounds.y2-$ordered[1].node.bounds.y1}
    if($size -le $second -or !$track -or $track.x2 -le $track.x1 -or $track.y2 -le $track.y1) { throw 'Actual image scrollbar thumb or its track is ambiguous.' }
    $start=@([int](($b.x1+$b.x2)/2),[int](($b.y1+$b.y2)/2))
    $end=if($Horizontal){@(($track.x2-1),$start[1])}else{@($start[0],($track.y2-1))}
    $null=Request 'IO' $resolved.id "!LeftDown:$($start[0]),$($start[1])"
    $null=Request 'IO' $resolved.id "!MouseMove:$($end[0]),$($end[1])"
    $null=Request 'IO' $resolved.id "!LeftUp:$($end[0]),$($end[1])"
    $script:overscanScrollEvidence+=@([ordered]@{axis=$kind;thumb=$b;track=$track;start=$start;end=$end;input='owned HTTP thumb drag'})
}
function VideoOverscan-Scenario {
    if($Transport -ne 'http') { throw 'Overscan scenario requires native HTTP.' }
    Add-Type -AssemblyName System.Drawing
    $result.visual_artifacts=@();$script:overscanEvidence=@();$script:overscanScrollEvidence=@()
    $script:aspectBaseline=Export-WaitState { param($s) $s.geometry_ready -and $s.owner_enabled -and !$s.video_loaded }
    $script:dummyBaseline=$script:aspectBaseline
    if($script:aspectBaseline.overscan_menu_enabled) { throw 'No-video Overscan menu must be disabled.' }
    $null=DummyVideo-Open
    foreach($entry in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','23.976'),@('dummyFrames','128'))) { Export-Type $entry[0] $entry[1] }
    $null=DummyVideo-Color '#b4b4b4' $true
    $draft=Export-WaitState { param($s) $s.controls.dummyAccept.enabled }
    if($draft.controls.dummyPattern.selected) { Export-Click 'dummyPattern' }
    Export-Click 'dummyAccept';$null=DummyVideo-Closed
    $null=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.displayed_frame -ge 0 -and $s.surface_drawn_frame -eq $s.displayed_frame -and $s.targets.videoSeek }
    Export-Click 'videoSeek';Export-Key 'videoSeek' '!KeyPress:Home'
    $script:aspectSource=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.playback_phase -eq 0 -and $s.displayed_frame -eq 0 -and $s.surface_drawn_frame -eq 0 }
    $null=VideoAspect-Custom '1.75' 1.75 $false
    VideoOverscan-Pair 'Exact AR 1.75 narrow branch' 1.75
    $null=VideoAspect-Custom '1.76' 1.76 $false
    VideoOverscan-Pair 'AR 1.76 wide branch' 1.76
    Export-Click 'videoMenu'
    $zoomMenu=VideoAspect-Resolve 'videoZoomMenu'
    $null=Request 'IO' $zoomMenu.id "!MouseMove:$($zoomMenu.target.center[0]),$($zoomMenu.target.center[1])"
    $null=VideoAspect-Resolve 'videoZoom200'
    Export-Click 'videoZoom200'
    $null=Export-WaitState { param($s) [Math]::Abs($s.zoom-2.0) -lt .000001 -and $s.targets.videoScroll }
    VideoOverscan-Scroll 'videoScroll' $false
    VideoOverscan-Scroll 'videoScrollHorizontal' $true
    $scrolled=Export-WaitState { param($s) $s.video_scroll_position -gt 0 -and $s.video_scroll_horizontal -gt 0 }
    VideoOverscan-Pair 'Zoom 200 percent and scrolled video' 1.76
    Timeline-Menu 'videoDetach'
    $null=Export-WaitState { param($s) $s.detached -and $s.targets.videoCanvas }
    Export-Key 'videoCanvas' '!KeyPress:F7'
    $null=Export-WaitState { param($s)
        $s.detached -and ($s.video_native_client -join ',') -ceq '807,605' -and
        [Math]::Abs($s.surface_width-$s.video_canvas_pixels[0]) -le 1 -and [Math]::Abs($s.surface_height-$s.video_canvas_pixels[1]) -le 1 -and
        $s.surface_drawn_frame -eq $s.displayed_frame -and ($s.surface_width-$s.surface_viewport.width+$s.surface_height-$s.surface_viewport.height)%2 -eq 1
    }
    VideoOverscan-Pair 'Odd detached letterbox and rounded curves' 1.76 $true
    Export-Click 'videoSeek';Export-Key 'videoSeek' '!KeyPress:Home'
    foreach($page in 1..10) { Export-Key 'videoSeek' '!KeyPress:PageDown' }
    $subtitleFrame=Export-WaitState { param($s) $s.displayed_frame -eq 60 -and $s.surface_drawn_frame -eq 60 }
    VideoOverscan-Save 'videoSaveRaw' 'overscan-raw.png'
    VideoOverscan-Save 'videoSaveRendered' 'overscan-rendered.png'
    $exports=@((VideoOverscan-Png 'overscan-raw.png'),(VideoOverscan-Png 'overscan-rendered.png'))
    $subtitleEvidence=VideoOverscan-Subtitles
    Export-Click 'videoPlay'
    $playing=Export-WaitState { param($s) $s.playback_phase -eq 3 -and $s.displayed_frame -gt $subtitleFrame.displayed_frame+2 }
    Export-Click 'videoStop'
    $stopped=Export-WaitState { param($s) $s.playback_phase -eq 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
    Export-Click 'videoSeek';Export-Key 'videoSeek' '!KeyPress:Home';Export-Key 'videoSeek' '!KeyPress:Right'
    $seeked=Export-WaitState { param($s) $s.playback_phase -eq 0 -and $s.displayed_frame -eq 1 -and $s.surface_drawn_frame -eq 1 }
    VideoOverscan-Pair 'Paused after short playback and explicit seek' 1.76 $true
    Timeline-Menu 'videoDetach'
    $null=Export-WaitState { param($s) !$s.detached -and [Math]::Abs($s.zoom-2.0) -lt .000001 }
    VideoOverscan-Pair 'Redocked restores zoom with current mask' 1.76
    Timeline-Menu 'videoClose'
    $closed=Export-WaitState { param($s) !$s.video_loaded -and !$s.video_opening -and !$s.overscan_menu_enabled -and $s.surface_drawn_frame -eq -1 }
    VideoAspect-Owner $closed
    Export-Capture 'videoMenu' 'Closed video has no residual overscan display'
    [ordered]@{checks=$script:overscanEvidence;exports=$exports;scroll_position=$scrolled.video_scroll_position;horizontal_scroll=$scrolled.video_scroll_horizontal;scroll_drag_evidence=$script:overscanScrollEvidence;subtitle_samples=$subtitleEvidence;playing_frame=$playing.displayed_frame;stopped_frame=$stopped.displayed_frame;seeked_frame=$seeked.displayed_frame} | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'video-overscan-critical-results.json') -Encoding utf8
    $result.assertions+='Real checked Video Overscan menu redraws paused same-frame surface; AR 1.75 vs 1.76 branch, two alpha layers, rounded corners and clear center are sampled independently'
    $result.assertions+='200 percent zoom plus actual scroll, odd detached black bars, redock, close clears display, short play/stop/seek, native PNG raw/rendered saves omit mask while diagnostic and native screenshot retain it'
}
