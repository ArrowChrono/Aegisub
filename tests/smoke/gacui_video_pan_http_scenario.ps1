function VideoPan-State {
    $s=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.surface_drawn_frame -eq $s.displayed_frame -and $s.playback_phase -eq 0 -and $s.targets.videoCanvas -and [Math]::Abs($s.surface_width-$s.video_canvas_pixels[0]) -le 1 -and [Math]::Abs($s.surface_height-$s.video_canvas_pixels[1]) -le 1 }
    VideoAspect-Source $s
    return $s
}
function VideoPan-Same($Before,$After,[bool] $Transform=$true) {
    VideoAspect-Source $After
    foreach($name in @('displayed_frame','dummy_options')) {
        if(($Before.$name | ConvertTo-Json -Depth 8 -Compress) -cne ($After.$name | ConvertTo-Json -Depth 8 -Compress)) { throw "Pan changed frame or persisted Dummy draft: $name" }
    }
    if($Transform) {
        foreach($name in @('content_zoom','content_pan_x','content_pan_y')) {
            if([Math]::Abs($Before.$name-$After.$name) -gt .000001) { throw "Unexpected display transform mutation: $name" }
        }
    }
}
function VideoPan-VisiblePoint($r,[double] $X=.5,[double] $Y=.5) {
    $b=$r.target.bounds
    $tree=(Request 'Controls') | ConvertFrom-Json
    $nativeHost=@(@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups) | Where-Object { [string]$_.windowId -ceq $r.id })[0]
    $clientBounds=$nativeHost.composition.bounds
    $left=[Math]::Max($b.x1,$clientBounds.x1);$right=[Math]::Min($b.x2,$clientBounds.x2)
    $top=[Math]::Max($b.y1,$clientBounds.y1);$bottom=[Math]::Min($b.y2,$clientBounds.y2)
    if($right -le $left -or $bottom -le $top) { throw 'Video canvas has no visible native pointer area.' }
    $x1=$left+[int](($right-$left)*$X);$y1=$top+[int](($bottom-$top)*$Y)
    return @($x1,$y1)
}
function VideoPan-Wheel([string] $Direction,[int] $Ticks,[string] $Modifiers='', [double] $X=.37,[double] $Y=.43,[switch] $ObserveAnchor) {
    $r=VideoAspect-Resolve 'videoCanvas';$b=$r.target.bounds
        $point=VideoPan-VisiblePoint $r $X $Y; $x1=$point[0];$y1=$point[1]
    $null=Request 'IO' $r.id "!MouseMove:$x1,$y1"
    if($ObserveAnchor) { $script:panWheelAnchor=@{before=(VideoPan-State);point=@($x1,$y1);bounds=$b} }
    $command="!MouseWheel${Direction}:$Ticks$Modifiers"
    $reply=Request 'IO' $r.id $command
    if($reply -notmatch 'Queued') { throw "Native HTTP rejected wheel: $reply" }
    $script:panInputs+=@([ordered]@{command=$command;window_id=$r.id;point=@($x1,$y1)})
}
function VideoPan-Capture([string] $Label) {
    $c=VideoOverscan-Capture $Label
    VideoPan-Same $script:panReference $c.state $false
    $script:panStates+=@([ordered]@{label=$Label;capture=$c.path;specified_zoom=$c.state.zoom;content_zoom=$c.state.content_zoom;pan=@($c.state.content_pan_x,$c.state.content_pan_y);base=$c.state.surface_base_viewport;actual=$c.state.surface_viewport;scroll=@($c.state.video_scroll_horizontal,$c.state.video_scroll_position);present_count=$c.state.surface_present_count})
    return $c
}
function VideoPan-Pixels($Capture) {
    $s=$Capture.state;$v=$s.surface_viewport
    $raw=[Drawing.Bitmap]::new((Join-Path $outputPath 'pan-source-raw.png'))
    try {
        $samples=@();$different=0
        $contentTop=$s.surface_height-$v.y-$v.height
        $sampleLeft=[int][Math]::Max(0,[Math]::Ceiling($v.x))
        $sampleRight=[int][Math]::Min($s.surface_width,[Math]::Floor($v.x+$v.width))
        $sampleTop=[int][Math]::Max(0,[Math]::Ceiling($contentTop))
        $sampleBottom=[int][Math]::Min($s.surface_height,[Math]::Floor($contentTop+$v.height*250/360))
        if($sampleRight -le $sampleLeft -or $sampleBottom -le $sampleTop) { throw 'Transformed checker has no visible unsubtitled source ROI.' }
        $sourceLeft=($sampleLeft-$v.x)*640/$v.width
        $sourceRight=($sampleRight-$v.x)*640/$v.width
        $sourceTop=($sampleTop-$contentTop)*360/$v.height
        $sourceBottom=($sampleBottom-$contentTop)*360/$v.height
        $firstCellX=[int][Math]::Max(0,[Math]::Ceiling(($sourceLeft-4)/8))
        $lastCellX=[int][Math]::Min(79,[Math]::Floor(($sourceRight-4)/8))
        $firstCellY=[int][Math]::Max(0,[Math]::Ceiling(($sourceTop-4)/8))
        $lastCellY=[int][Math]::Min(30,[Math]::Floor(($sourceBottom-4)/8))
        $cellStepX=[int][Math]::Max(1,[Math]::Ceiling(($lastCellX-$firstCellX+1)/12))
        $cellStepY=[int][Math]::Max(1,[Math]::Ceiling(($lastCellY-$firstCellY+1)/12))
        $visited=[Collections.Generic.HashSet[string]]::new();$colors=[Collections.Generic.HashSet[string]]::new()
        for($cellY=$firstCellY;$cellY -le $lastCellY;$cellY+=$cellStepY) {
            for($column=$firstCellX;$column -le $lastCellX;$column+=$cellStepX) {
                foreach($cellX in @($column,($column+1))) {
                if($cellX -gt $lastCellX -or !$visited.Add("$cellX,$cellY")) { continue }
                $x=[int][Math]::Floor($v.x+(8*$cellX+4)*$v.width/640)
                $y=[int][Math]::Floor($contentTop+(8*$cellY+4)*$v.height/360)
                if($x -lt $sampleLeft -or $x -ge $sampleRight -or $y -lt $sampleTop -or $y -ge $sampleBottom) { continue }
                $sx=($x+.5-$v.x)*640/$v.width
                $sy=($y+.5-($s.surface_height-$v.y-$v.height))*360/$v.height
                if($sx -lt 1 -or $sy -lt 1 -or $sx -ge 639 -or $sy -ge 250) { continue }
                if(($sx%8) -lt 1.5 -or ($sx%8) -gt 6.5 -or ($sy%8) -lt 1.5 -or ($sy%8) -gt 6.5) { continue }
                $p=$raw.GetPixel([int][Math]::Floor($sx),[int][Math]::Floor($sy));$expected=@([int]$p.R,[int]$p.G,[int]$p.B)
                $actual=VideoOverscan-Pixel $Capture $x $y
                for($channel=0;$channel -lt 3;$channel++) { if([Math]::Abs($actual[$channel]-$expected[$channel]) -gt 3) { throw "Transformed checker pixel mismatch at $x,$y source=$sx,$sy expected=$expected actual=$actual" } }
                if(($expected -join ',') -cne '180,180,180') { $different++ }
                $null=$colors.Add(($expected -join ','))
                $samples+=@([ordered]@{display=@($x,$y);source=@($sx,$sy);expected=$expected;actual=$actual})
            }
        }
        }
        if($samples.Count -lt 5 -or !$different -or $colors.Count -lt 2) { throw 'Insufficient nonuniform checker mapping samples.' }
        $script:panPixels+=@([ordered]@{capture=$Capture.path;valid_display_roi=@($sampleLeft,$sampleTop,$sampleRight,$sampleBottom);samples=$samples})
    } finally { $raw.Dispose() }
}
function VideoPan-Reset([bool] $Context) {
    $before=VideoPan-State
    if($Context) {
        $r=VideoAspect-Resolve 'videoCanvas'
        $point=VideoPan-VisiblePoint $r
        $null=Request 'IO' $r.id "!RightClick:$($point[0]),$($point[1])"
        $null=VideoAspect-Resolve 'videoContextPanReset';Export-Click 'videoContextPanReset'
    } else { Timeline-Menu 'videoPanReset' }
    $after=Export-WaitState { param($s) $s.content_zoom -eq 1 -and $s.content_pan_x -eq 0 -and $s.content_pan_y -eq 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
    foreach($name in @('zoom','video_scroll_horizontal','video_scroll_position')) { if($before.$name -ne $after.$name) { throw "Reset Pan changed specified zoom/scroll: $name" } }
    VideoPan-Same $before $after $false
    $script:panResetEvidence+=@([ordered]@{context=$Context;specified_zoom=$before.zoom;expected_scroll=@($before.video_scroll_horizontal,$before.video_scroll_position);actual_scroll=@($after.video_scroll_horizontal,$after.video_scroll_position);before_transform=@($before.content_zoom,$before.content_pan_x,$before.content_pan_y);after_transform=@($after.content_zoom,$after.content_pan_x,$after.content_pan_y)})
}
function VideoPan-SetSpecifiedZoom([string] $Target,[double] $Zoom) {
    Export-Click 'videoMenu'
    $r=VideoAspect-Resolve 'videoZoomMenu'
    $null=Request 'IO' $r.id "!MouseMove:$($r.target.center[0]),$($r.target.center[1])"
    $null=VideoAspect-Resolve $Target
    Export-Click $Target
    $null=Export-WaitState { param($s) [Math]::Abs($s.zoom-$Zoom) -lt .000001 -and !$s.targets.$Target -and $s.surface_drawn_frame -eq $s.displayed_frame }
}
function VideoPan-Cleared([bool] $Detached) {
    $s=Export-WaitState { param($s) $s.detached -eq $Detached -and !$s.aspect_open -and $s.targets.videoCanvas -and $s.content_zoom -eq 1 -and $s.content_pan_x -eq 0 -and $s.content_pan_y -eq 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
    VideoAspect-Source $s
    return $s
}
function VideoPan-DragDetached {
    $before=VideoPan-State
    if(!$before.detached -or $before.content_zoom -ne 1) { throw 'Detached drag requires a fitted source with content zoom one.' }
    $r=VideoAspect-Resolve 'videoCanvas';$start=$r.target.center;$end=@(($start[0]+31),($start[1]+19))
    $null=Request 'IO' $r.id "!MiddleDown:$($start[0]),$($start[1])"
    $null=Request 'IO' $r.id "!MouseMove:$($end[0]),$($end[1])"
    $null=Request 'IO' $r.id "!MiddleUp:$($end[0]),$($end[1])"
    $after=Export-WaitState { param($s) $s.detached -and $s.content_zoom -eq 1 -and $s.content_pan_x -ne $before.content_pan_x -and $s.content_pan_y -ne $before.content_pan_y -and $s.surface_drawn_frame -eq $s.displayed_frame }
    VideoPan-Same $before $after $false
    $script:panInputs+=@([ordered]@{gesture='detached fitted middle drag';window_id=$r.id;start=$start;end=$end;pan=@($after.content_pan_x,$after.content_pan_y);content_zoom=$after.content_zoom})
}
function VideoPan-Scenario {
    if($Transport -ne 'http') { throw 'Content pan scenario requires native HTTP.' }
    Add-Type -AssemblyName System.Drawing
    $result.visual_artifacts=@();$script:panStates=@();$script:panPixels=@();$script:panInputs=@();$script:overscanScrollEvidence=@();$script:panResetEvidence=@()
    $script:aspectBaseline=Export-WaitState { param($s) $s.geometry_ready -and $s.owner_enabled -and !$s.video_loaded }
    $script:dummyBaseline=$script:aspectBaseline
    $null=DummyVideo-Open
    foreach($e in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','23.976'),@('dummyFrames','128'))) { Export-Type $e[0] $e[1] }
    $null=DummyVideo-Color '#b4b4b4' $true
    $draft=Export-WaitState { param($s) $s.controls.dummyAccept.enabled }
    if(!$draft.controls.dummyPattern.selected) { Export-Click 'dummyPattern' }
    Export-Click 'dummyAccept';$null=DummyVideo-Closed
    $null=Export-WaitState { param($s) $s.targets.videoSeek -and $s.video_loaded }
    Export-Click 'videoSeek';Export-Key 'videoSeek' '!KeyPress:Home'
    $script:aspectSource=Export-WaitState { param($s) $s.displayed_frame -eq 0 -and $s.surface_drawn_frame -eq 0 }
    $script:panReference=$script:aspectSource
    VideoOverscan-Save 'videoSaveRaw' 'pan-source-raw.png'
    $initialCapture=VideoPan-Capture 'Nonuniform checker source before content transformation'
    VideoPan-Pixels $initialCapture
    VideoPan-Wheel 'Up' 1
    $ordinary=Export-WaitState { param($s) $s.zoom -gt $initialCapture.state.zoom -and $s.surface_present_count -gt $initialCapture.state.surface_present_count }
    VideoPan-Same $initialCapture.state $ordinary
    $null=VideoPan-Capture 'Specified zoom layout before pointer-anchored content zoom'
    VideoPan-Wheel 'Up' 3 ',ctrl' -ObserveAnchor
    $anchorBefore=$script:panWheelAnchor.before
    $zoomed=Export-WaitState { param($s) $s.content_zoom -gt 1 -and $s.surface_present_count -gt $ordinary.surface_present_count }
    if($zoomed.zoom -ne $ordinary.zoom) { throw 'Ctrl wheel changed specified zoom.' }
    $v0=$anchorBefore.surface_viewport;$v1=$zoomed.surface_viewport
    $inputBounds=$script:panWheelAnchor.bounds
    $px=($script:panWheelAnchor.point[0]-$inputBounds.x1)*$anchorBefore.surface_width/($inputBounds.x2-$inputBounds.x1)
    $py=($script:panWheelAnchor.point[1]-$inputBounds.y1)*$anchorBefore.surface_height/($inputBounds.y2-$inputBounds.y1)
    $sourceBefore=@((($px-$v0.x)/$v0.width),(($py-($anchorBefore.surface_height-$v0.y-$v0.height))/$v0.height))
    $sourceAfter=@((($px-$v1.x)/$v1.width),(($py-($zoomed.surface_height-$v1.y-$v1.height))/$v1.height))
    if([Math]::Abs($sourceBefore[0]-$sourceAfter[0])*640 -gt 2 -or [Math]::Abs($sourceBefore[1]-$sourceAfter[1])*360 -gt 2) { throw 'Ctrl wheel failed to preserve the source anchor under the actual pointer.' }
    $script:panInputs+=@([ordered]@{gesture='Ctrl wheel source anchor';requested_pointer=$script:panWheelAnchor.point;canvas_bounds=$inputBounds;physical_pointer=@($px,$py);before_viewport=$v0;after_viewport=$v1;source_before=$sourceBefore;source_after=$sourceAfter})
    $c=VideoPan-Capture 'Ctrl wheel anchor content zoom while paused';VideoPan-Pixels $c
    VideoPan-Wheel 'Up' 1 ',shift'
    $vertical=Export-WaitState { param($s) $s.content_pan_y -ne $zoomed.content_pan_y }
    VideoPan-Wheel 'Right' 1 ',shift'
    $horizontal=Export-WaitState { param($s) $s.content_pan_x -ne $vertical.content_pan_x }
    if($horizontal.content_zoom -ne $zoomed.content_zoom -or $horizontal.zoom -ne $ordinary.zoom) { throw 'Shift pan changed zoom.' }
    $c=VideoPan-Capture 'Shift wheel pans both axes';VideoPan-Pixels $c
    VideoPan-Wheel 'Up' 1 ',ctrl,shift'
    $noop=VideoPan-Capture 'Ctrl Shift wheel leaves the display unchanged';VideoPan-Same $horizontal $noop.state
    $r=VideoAspect-Resolve 'videoCanvas';$start=$r.target.center;$end=@(($start[0]+31),($start[1]+19))
    $null=Request 'IO' $r.id "!MiddleDown:$($start[0]),$($start[1])"
    $null=Request 'IO' $r.id "!MouseMove:$($end[0]),$($end[1])"
    $dragged=Export-WaitState { param($s) $s.content_pan_x -ne $horizontal.content_pan_x -and $s.content_pan_y -ne $horizontal.content_pan_y }
    $leave=@(($r.target.bounds.x2+10),($r.target.bounds.y2+10))
    $null=Request 'IO' $r.id "!MouseMove:$($leave[0]),$($leave[1])"
    $boundary=Export-WaitState { param($s) $s.content_pan_x -ne $dragged.content_pan_x -and $s.content_pan_y -ne $dragged.content_pan_y -and $s.surface_drawn_frame -eq $s.displayed_frame }
    $bh=$boundary.surface_base_viewport.height
    $limitX=(.5*[Math]::Round($boundary.surface_base_viewport.width*$boundary.content_zoom)+.4*$bh)/$bh
    $limitY=(.5*[Math]::Round($bh*$boundary.content_zoom)+.4*$bh)/$bh
    $expectedX=[Math]::Clamp($dragged.content_pan_x+($leave[0]-$end[0])*$boundary.surface_width/($r.target.bounds.x2-$r.target.bounds.x1)/$bh,-$limitX,$limitX)
    $expectedY=[Math]::Clamp($dragged.content_pan_y+($leave[1]-$end[1])*$boundary.surface_height/($r.target.bounds.y2-$r.target.bounds.y1)/$bh,-$limitY,$limitY)
    if([Math]::Abs($boundary.content_pan_x-$expectedX) -gt .005 -or [Math]::Abs($boundary.content_pan_y-$expectedY) -gt .005) { throw 'Captured middle drag lost the move across the display boundary.' }
    $script:panInputs+=@([ordered]@{gesture='captured move across display boundary';expected_pan=@($expectedX,$expectedY);actual_pan=@($boundary.content_pan_x,$boundary.content_pan_y)})
    $null=Request 'IO' $r.id "!MiddleUp:$($leave[0]),$($leave[1])"
    $released=VideoPan-State
    $null=Request 'IO' $r.id "!MouseMove:$($start[0]),$($start[1])"
    $afterRelease=VideoPan-Capture 'Pointer reentry after middle release is inert';VideoPan-Same $released $afterRelease.state
    $script:panInputs+=@([ordered]@{gesture='middle drag then leave and release';window_id=$r.id;start=$start;move=$end;leave_release=$leave})
    $c=VideoPan-Capture 'Middle drag leave and release stops motion';VideoPan-Pixels $c
    VideoPan-Wheel 'Up' 1000 ',shift'
    $clamped=Export-WaitState { param($s)
        $limit=(.5*[Math]::Round($s.surface_base_viewport.height*$s.content_zoom)+.4*$s.surface_base_viewport.height)/$s.surface_base_viewport.height
        [Math]::Abs($s.content_pan_y-$limit) -lt .000001
    }
    $baseView=$clamped.surface_base_viewport;$limit=(.5*[Math]::Round($baseView.height*$clamped.content_zoom)+.4*$baseView.height)/$baseView.height
    if([Math]::Abs($clamped.content_pan_y) -gt $limit+.000001) { throw 'Pan exceeded normalized content clamp.' }
    VideoPan-Wheel 'Up' 1000 ',shift';$clampRepeat=VideoPan-Capture 'Repeated Shift wheel saturates at the finite content pan boundary';VideoPan-Same $clamped $clampRepeat.state
    VideoPan-SetSpecifiedZoom 'videoZoom200' 2
    VideoOverscan-Scroll 'videoScroll' $false
    VideoOverscan-Scroll 'videoScrollHorizontal' $true
    $overflow=Export-WaitState { param($s) $s.video_scroll_position -gt 0 -and $s.video_scroll_horizontal -gt 0 }
    VideoPan-Wheel 'Up' 2 ',ctrl'
    $beforeReset=Export-WaitState { param($s) $s.content_zoom -gt 1 }
    VideoPan-Reset $false
    VideoPan-Wheel 'Up' 2 ',ctrl'
    $beforeContextReset=Export-WaitState { param($s) $s.content_zoom -gt 1 }
    VideoPan-Reset $true
    VideoPan-SetSpecifiedZoom 'videoZoom100' 1
    VideoPan-Wheel 'Up' 2 ',ctrl';$preserved=Export-WaitState { param($s) $s.content_zoom -gt 1 }
    VideoAspect-Menu 'aspect43'
    $ar=Export-WaitState { param($s) $s.aspect_mode -ceq '4:3' -and !$s.aspect_open -and $s.surface_drawn_frame -eq $s.displayed_frame }
    VideoPan-Same $preserved $ar
    VideoPan-Wheel 'Up' 2 ',ctrl';$beforeDetach=Export-WaitState { param($s) $s.content_zoom -gt 1 }
    Timeline-Menu 'videoDetach'
    $detached=VideoPan-Cleared $true
    VideoPan-Same $beforeDetach $detached $false
    VideoPan-DragDetached
    $detachedPan=VideoPan-Capture 'Detached middle drag moves fitted content at content zoom one';VideoPan-Pixels $detachedPan
    if($detachedPan.state.content_zoom -ne 1) { throw 'Detached middle pan introduced content zoom.' }
    VideoPan-Wheel 'Up' 1
    $fit=VideoPan-Cleared $true
    VideoPan-Same $detachedPan.state $fit $false
    if($fit.zoom -eq $detachedPan.state.zoom) { throw 'Detached fit wheel did not apply specified zoom.' }
    VideoPan-DragDetached
    $beforeResize=VideoPan-State
    Export-Key 'videoCanvas' '!KeyPress:F7'
    $resized=Export-WaitState { param($s) $s.detached -and ($s.surface_width -ne $beforeResize.surface_width -or $s.surface_height -ne $beforeResize.surface_height) -and $s.content_zoom -eq 1 -and $s.content_pan_x -eq 0 -and $s.content_pan_y -eq 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
    VideoPan-Same $beforeResize $resized $false
    $null=VideoPan-Capture 'Real detached native resize clears middle pan'
    VideoPan-DragDetached
    $beforeRedock=VideoPan-State
    Timeline-Menu 'videoDetach'
    $redocked=VideoPan-Cleared $false
    VideoPan-Same $beforeRedock $redocked $false
    VideoPan-Wheel 'Up' 2 ',ctrl'
    $redocked=Export-WaitState { param($s) !$s.detached -and $s.content_zoom -gt 1 }
    $c=VideoPan-Capture 'Redocked content zoom remains independent of source exports';VideoPan-Pixels $c
    VideoOverscan-Save 'videoSaveRaw' 'pan-transformed-raw.png'
    VideoOverscan-Save 'videoSaveRendered' 'pan-transformed-rendered.png'
    $exports=@()
    foreach($name in @('pan-source-raw.png','pan-transformed-raw.png','pan-transformed-rendered.png')) {
        $bmp=[Drawing.Bitmap]::new((Join-Path $outputPath $name))
        try {
            if($bmp.Width -ne 640 -or $bmp.Height -ne 360) { throw 'Saved PNG inherited display transform dimensions.' }
            $samples=@();foreach($xy in @(@(2,2),@(10,2),@(18,26),@(301,101))) { $p=$bmp.GetPixel($xy[0],$xy[1]);$samples+=@([ordered]@{xy=$xy;rgb=@([int]$p.R,[int]$p.G,[int]$p.B)}) }
            $exports+=@([ordered]@{path=$name;width=$bmp.Width;height=$bmp.Height;samples=$samples})
        } finally { $bmp.Dispose() }
    }
    if(($exports[0].samples | ConvertTo-Json -Depth 6 -Compress) -cne ($exports[1].samples | ConvertTo-Json -Depth 6 -Compress) -or ($exports[0].samples | ConvertTo-Json -Depth 6 -Compress) -cne ($exports[2].samples | ConvertTo-Json -Depth 6 -Compress)) { throw 'User rendered/raw PNG selected source pixels inherited display transform.' }
    $null=DummyVideo-Open;Export-Type 'dummyWidth' '800';Export-Click 'dummyCancel';$cancelled=DummyVideo-Closed;VideoPan-Same $redocked $cancelled
    $old=$redocked.video_generation
    $script:aspectSource=VideoAspect-Dummy
    $replacement=VideoPan-State
    if($replacement.video_generation -le $old -or $replacement.content_zoom -ne 1 -or $replacement.content_pan_x -ne 0 -or $replacement.content_pan_y -ne 0) { throw 'Successful replacement did not reset content transform.' }
    [ordered]@{states=$script:panStates;reset_evidence=$script:panResetEvidence;scroll_drag_evidence=$script:overscanScrollEvidence;pixel_mapping=$script:panPixels;inputs=$script:panInputs;exports=$exports;replacement_generation=$replacement.video_generation;uncovered=@('failed source replacement','color picker transformed mapping')} | ConvertTo-Json -Depth 14 | Set-Content -LiteralPath (Join-Path $outputPath 'video-pan-critical-results.json') -Encoding utf8
    $result.assertions+='Owned native HTTP ordinary/Ctrl/Shift/Ctrl+Shift wheel, middle drag leave/release, clamp, both Reset Pan routes, paused redraw, checker pixel mapping and unchanged source/frame/subtitle history/draft'
    $result.assertions+='Docked AR preserves transform and detach/redock clear it; detached middle pan works at zoom one and fit wheel/real resize clear it; cancelled Dummy replacement retains transform and successful replacement resets; rendered/raw Save PNG dimensions and selected source pixels omit display transform'
}
