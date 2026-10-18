if ($VideoSliderKeyframes) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'video-slider-keyframes-mode.txt'),'real tracker keyframes and native final paint')
    [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'),'native renderer capture and uncluttered owner')
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' -Destination (Join-Path $outputPath 'input.ass')
    $seed=[IO.File]::ReadAllText((Join-Path $outputPath 'input.ass'))
    if([regex]::Matches($seed,'(?m)^PlayResY: 360\r?$').Count -ne 1) {throw 'Slider fixture must retain its original 640x360 subtitle resolution.'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'input.ass'),$seed.Replace('PlayResY: 360',"PlayResY: 360`nLayoutResX: 640`nLayoutResY: 360"))
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Video')) {$config.Video=@{}}
    if(!$config.Video.ContainsKey('Slider')) {$config.Video.Slider=@{}}
    $config.Video.Slider['Show Keyframes']=$true
    $config.Video['Open Audio']=$false
    $config.Video.Provider='ffmpegsource'
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'irregular.kf.txt'),"# keyframe format v1`nfps 0`n0`n1`n2`n3`n17`n97`n101`n233`n997`n998`n999`n2301`n5003`n7001`n9973`n10005`n10006`n")
    [IO.File]::WriteAllText((Join-Path $outputPath 'short.kf.txt'),"# keyframe format v1`nfps 0`n0`n1`n2`n7`n19`n43`n72`n95`n96`n")
    [IO.File]::WriteAllText((Join-Path $outputPath 'replacement.kf.txt'),"# keyframe format v1`nfps 0`n0`n1`n7`n29`n41`n58`n96`n100`n")
    $start=[Diagnostics.ProcessStartInfo]::new((Get-Command ffmpeg -ErrorAction Stop).Source)
    $start.WorkingDirectory=$outputPath;$start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardError=$true;$start.RedirectStandardOutput=$true
    foreach($arg in @('-nostdin','-y','-f','lavfi','-i','testsrc2=size=320x180:rate=25','-f','lavfi','-i','anullsrc=r=48000:cl=mono','-map','0:v','-map','1:a','-frames:v','97','-c:v','mpeg4','-g','17','-bf','0','-sc_threshold','0','-c:a','pcm_s16le','-t','3.88','-shortest','provider.avi')) {$start.ArgumentList.Add($arg)}
    $media=[Diagnostics.Process]::new();$media.StartInfo=$start
    try {
        if(!$media.Start()) {throw 'Could not generate real provider keyframe video.'}
        $stderr=$media.StandardError.ReadToEndAsync();$stdout=$media.StandardOutput.ReadToEndAsync()
        if(!$media.WaitForExit(30000)) {$media.Kill($true);$null=$media.WaitForExit(3000);throw 'Provider keyframe fixture generation exceeded 30 seconds.'}
        [IO.File]::WriteAllText((Join-Path $outputPath 'ffmpeg-slider-fixture.log'),$stderr.GetAwaiter().GetResult())
        if($media.ExitCode -ne 0) {throw 'Provider keyframe fixture generation failed.'}
    } finally {$media.Dispose()}
}
function VideoSlider-Case([string] $Id,$State) {
    if($Id -cnotmatch '^VideoSlider[A-Za-z0-9]+$' -or $Id -cin $script:videoSliderCases) {throw 'Video slider case IDs must be unique and report safe.'}
    $script:videoSliderCases += $Id
    Preferences-Evidence $Id $State
}
function VideoSlider-Menu([string] $Target) {
    Click 'videoMenu';$null=Wait-State {param($s) $s.targets.$Target};Click $Target
}
function VideoSlider-Idle {
    return Wait-State {param($s) !$s.open -and $s.video.loaded -and !$s.video.opening -and !$s.video.pending -and $s.video.drawn -and $s.video.phase -eq 0 -and !$s.video.scene_pending -and $s.video_slider.drawn -eq $s.video_slider.revision}
}
# Windows INativeWindow::Convert performs integer logical->device and then
# integer device->logical conversion. Choose exact device-grid click points;
# splitter drags precompute a reachable pair with the exact requested delta.
function VideoSlider-NativeCoordinate([int] $Logical,[double] $Scale) {
    $dpi=[int][Math]::Round($Scale*96)
    return [int][Math]::Floor([Math]::Floor([double]$Logical*$dpi/96)*96/$dpi)
}
function VideoSlider-Grid([double] $Scale) {
    $a=[int][Math]::Round($Scale*96);$b=96
    while($b -ne 0) {$r=$a%$b;$a=$b;$b=$r}
    return [int](96/$a)
}
function VideoSlider-Snap([int] $Logical,[double] $Scale) {
    $grid=VideoSlider-Grid $Scale
    $point=[int]([Math]::Floor($Logical/$grid)*$grid)
    if((VideoSlider-NativeCoordinate $point $Scale) -ne $point) {throw 'Native input grid must round-trip to the exact intended logical coordinate.'}
    return $point
}
function VideoSlider-DragSplitter([int] $Delta) {
    $s=Wait-State {param($s) $s.geometry_ready};$scale=$s.video_slider.scale_x
    $target=Resolve-Target 'videoSplitter';$bounds=$target.target.bounds;$grid=VideoSlider-Grid $scale
    $pair=$null
    for($requestStart=[int]$bounds.x1+1;$requestStart -lt $bounds.x2-1 -and $null -eq $pair;$requestStart++) {
        $receivedStart=VideoSlider-NativeCoordinate $requestStart $scale
        if($receivedStart -lt $bounds.x1 -or $receivedStart -ge $bounds.x2) {continue}
        $desiredEnd=$receivedStart+$Delta
        for($requestEnd=$desiredEnd;$requestEnd -le $desiredEnd+$grid+1;$requestEnd++) {
            if((VideoSlider-NativeCoordinate $requestEnd $scale) -eq $desiredEnd) {$pair=@($requestStart,$requestEnd,$receivedStart,$desiredEnd);break}
        }
    }
    if($null -eq $pair) {throw 'No native-reachable exact splitter delta exists within the actual splitter; the test will not approximate or retry it.'}
    $y=VideoSlider-Snap ([int]$target.target.center[1]) $s.video_slider.scale_y
    $null=Request 'IO' $target.id "!LeftDown:$($pair[0]),$y"
    $null=Request 'IO' $target.id "!MouseMove:$($pair[1]),$y"
    $null=Request 'IO' $target.id "!LeftUp:$($pair[1]),$y"
    $script:videoSliderInputEvidence += [ordered]@{kind='splitter';requested=@($pair[0],$pair[1]);native_received=@($pair[2],$pair[3]);exact_delta=$Delta;dpi_scale=$scale}
}
function VideoSlider-Dummy([int] $Frames) {
    VideoSlider-Menu 'dummyOpen';$null=Wait-State {param($s) $s.video.dummy_open}
    foreach($entry in @(@('dummyWidth','317'),@('dummyHeight','239'),@('dummyFps','25'),@('dummyFrames',[string]$Frames))) {Text $entry[0] $entry[1]}
    Click 'dummyaccept'
    return Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and !$s.video.dummy_open -and $s.video.frames -eq $Frames -and !$s.video.pending -and $s.video.drawn}
}
function VideoSlider-Picker([string] $Item,[string] $File) {
    VideoSlider-Menu $Item
    $picker=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    $expectedPath=[IO.Path]::GetFullPath($File,$outputPath)
    if($null -eq $picker.file_folder -or $picker.file_folder -isnot [string]) {throw 'Stock picker folder must be an observed string, including its explicit empty SDK root.'}
    $rawFolder=[string]$picker.file_folder
    $folder=if($rawFolder -ceq '') {''} else {[IO.Path]::GetFullPath($rawFolder)}
    $inputName=if($folder -cne '' -and [string]::Equals($folder.TrimEnd('\','/'),[IO.Path]::GetDirectoryName($expectedPath).TrimEnd('\','/'),[StringComparison]::OrdinalIgnoreCase)) {$File} else {$expectedPath}
    Text 'fileName' $inputName;Key 'fileName' 'F12'
    $picker=Wait-State {param($s) $s.file_open -and $s.file_active -and !$s.file_loading -and $s.file_text -ceq $inputName -and $s.file_accept_enabled -and $s.file_accept_visually_enabled -and $s.file_parsed_names.Count -eq 1 -and $s.file_parsed_names[0] -ceq $inputName}
    if($null -eq $picker.file_folder -or $picker.file_folder -isnot [string] -or $picker.file_folder -cne $rawFolder) {throw 'Stock picker folder changed during filename preparation.'}
    $resolvedPath=if([IO.Path]::IsPathRooted([string]$picker.file_parsed_names[0])) {[IO.Path]::GetFullPath([string]$picker.file_parsed_names[0])} else {if($folder -ceq '') {throw 'An explicit SDK root requires a rooted filename.'};[IO.Path]::GetFullPath([string]$picker.file_parsed_names[0],$folder)}
    if(![string]::Equals($resolvedPath,$expectedPath,[StringComparison]::OrdinalIgnoreCase) -or !(Test-Path -LiteralPath $resolvedPath -PathType Leaf)) {throw 'Independent native picker folder and raw filename do not resolve to the generated artifact.'}
    $acceptBefore=$picker.file_accept_before;$acceptAfter=$picker.file_accept_after
    Click 'fileAccept'
    $null=Wait-State {param($s) $s.file_accept_before -eq ($acceptBefore+1) -and $s.file_accept_after -eq ($acceptAfter+1) -and !$s.file_open -and !$s.video.opening}
    return VideoSlider-Idle
}
function VideoSlider-Jump([int] $Frame) {
    VideoSlider-Menu 'videoJump';$null=Wait-State {param($s) $s.video.jump_open -and $s.targets.jumpFrame}
    Text 'jumpFrame' ([string]$Frame);Click 'jumpAccept'
    return Wait-State {param($s) !$s.video.jump_open -and $s.video.frame -eq $Frame -and $s.video.requested -eq $Frame -and !$s.video.pending -and $s.video.drawn}
}
function VideoSlider-Page {
    $null=Open-Preferences;Click 'page:video';return Ensure-Target 'videoSliderKeyframes'
}
function VideoSlider-Owner($State) {
    return [ordered]@{owner=(FastJump-Owner $State);requested=$State.video.requested;frame=$State.video.frame;frame_revision=$State.video.frame_revision;generation=$State.video.source_generation;accepted=$State.video_slider.accepted_frames;phase=$State.video.phase} | ConvertTo-Json -Depth 40 -Compress
}
function VideoSlider-Preserved($State,[string] $Baseline) {
    if((VideoSlider-Owner $State) -cne $Baseline) {throw 'Slider visibility changed complete ASS/events/history/revisions/selection/IDs/drafts/caret or requested/displayed video frame, source or accepted uploads.'}
}
function VideoSlider-Option($State,[bool] $Expected) {
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    if($null -eq $State.options.video_slider_keyframes -or $State.options.video_slider_keyframes -ne $Expected -or $config.Video.Slider.'Show Keyframes' -isnot [bool] -or $config.Video.Slider.'Show Keyframes' -ne $Expected) {throw 'Live and immediately persisted slider keyframes boolean differ from independent literal.'}
}
function VideoSlider-PaintFence {
    $before=Wait-State {param($s) !$s.open -and $s.geometry_ready -and (!$s.video.loaded -or (!$s.video.pending -and $s.video.drawn))}
    $captureTarget=if($before.video.loaded) {'videoDisplay'} else {'load'}
    $title=$before.targets.$captureTarget.window_title
    Key $captureTarget 'F10'
    return Wait-State {param($s) $s.captureDone -eq ($before.captureDone+1) -and $s.capture_native.source -ceq 'direct2d-final-composition' -and $s.capture_native.title -ceq $title -and ((!$s.video.loaded -and !$s.video_slider.control_visible) -or ($s.video.loaded -and $s.video_slider.drawn -eq $s.video_slider.revision -and $s.video_slider.painted_position -eq $s.video_slider.position -and $s.video_slider.position -eq $s.video.requested))}
}
function VideoSlider-Native([string] $Id,[int[]] $Frames,[bool] $Visible=$true) {
    $pixelFile=Join-Path $outputPath (Preferences-EvidenceFile ($Id+'Pixels'))
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($pixelFile))
    $s=VideoSlider-PaintFence
    $image='preferences-'+$s.captureDone+'.bmp';$bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath $image))
    if($bytes.Length -lt 54 -or [BitConverter]::ToUInt16($bytes,0) -ne 19778 -or [BitConverter]::ToUInt16($bytes,28) -ne 32) {throw 'Slider native final composition is not a complete 32-bit BMP.'}
    $width=[BitConverter]::ToInt32($bytes,18);$height=[BitConverter]::ToInt32($bytes,22);$offset=[BitConverter]::ToInt32($bytes,10)
    if($width -ne $s.capture_native.width -or $height -ne -$s.capture_native.height -or $bytes.Length -ne ($offset+[int64]$width*(-$height)*4)) {throw 'Slider native final composition dimensions or complete byte count differ.'}
    $p=$s.video_slider
    if(!$s.video.loaded) {
        if($p.control_visible -or $p.control_enabled -or $p.visible) {throw 'Unloaded video must hide and disable the actual tracker; no invented own-paint completion is accepted.'}
        $formerRegion=$null;$measured=$null
        if($p.paints -gt 0) {
            $left=[int][Math]::Ceiling($p.bounds.x1*$p.scale_x);$right=[int][Math]::Floor($p.bounds.x2*$p.scale_x)
            $top=$p.pixel_top;$bottom=$p.pixel_bottom
            if($left -lt 0 -or $right -gt $width -or $top -lt 0 -or $bottom -gt (-$height) -or $bottom -le $top) {throw 'Former tracker region is outside the unchanged owner capture.'}
            $measured=@()
            for($x=$left;$x -lt $right;$x++) {
                $y=[int][Math]::Floor(($top+$bottom-1)/2);$i=$offset+($y*$width+$x)*4
                if([Math]::Abs([int]$bytes[$i]-64) -le 1 -and [Math]::Abs([int]$bytes[$i+1]-191) -le 1 -and [Math]::Abs([int]$bytes[$i+2]-255) -le 1) {$measured+=$x}
            }
            if($measured.Count) {throw 'Native final owner capture retains keyframe-colored pixels in the former tracker tick row after video close.'}
            $formerRegion=@($left,$top,$right,$bottom)
        }
        [ordered]@{image=$image;source=$s.capture_native.source;actual_control_visible=$p.control_visible;actual_control_enabled=$p.control_enabled;own_paint_count=$p.paints;own_drawn_revision=$p.drawn;requested_revision=$p.revision;former_tick_region=$formerRegion;measured_former_row_pixels=$measured;note=if($p.paints -eq 0) {'Tracker has never been visible or painted; final owner capture and actual hidden composition are the evidence, not a fabricated marker paint.'} else {'Tracker is hidden; final owner capture proves former tick pixels are absent. Last own-paint revision is retained honestly.'}} | ConvertTo-Json -Depth 10 | Set-Content $pixelFile -Encoding utf8NoBOM
        $result.screenshots += [ordered]@{case=$Id;image=$image;state=(Preferences-EvidenceFile $Id);pixels=(Preferences-EvidenceFile ($Id+'Pixels'));source=$s.capture_native.source}
        return $s
    }
    $b=$p.bounds;$h=$p.handle
    $handleWidth=$h.x2-$h.x1;$travel=$b.x2-$b.x1-$handleWidth
    $expectedHandleOffset=[int][Math]::Floor(([double]$p.position/$p.maximum)*$travel)
    if(($h.x1-$b.x1) -ne $expectedHandleOffset) {throw 'Final native capture still has stale thumb cached geometry; data/paint position alone is not a layout fence.'}
    $expected=@()
    if($Visible -and $s.video.loaded -and $s.video.frames -gt 1) {
        $expected=@($Frames | Where-Object {$_ -ge 0 -and $_ -lt $s.video.frames} | ForEach-Object {[int][Math]::Floor(($b.x1+[Math]::Floor($handleWidth/2)+[Math]::Floor(([double]$_/($s.video.frames-1))*$travel))*$p.scale_x)} | Sort-Object -Unique)
    }
    if($p.visible -ne ($Visible -and $s.video.loaded) -or ($p.pixels -join ',') -cne ($expected -join ',') -or $p.paints -le 0 -or $p.drawn -ne $p.revision) {throw 'Actual native paint tick inventory does not follow independent frame/real-thumb mapping and visibility.'}
    $left=[int][Math]::Ceiling($b.x1*$p.scale_x);$right=[int][Math]::Floor($b.x2*$p.scale_x)
    $thumbLeft=[int][Math]::Floor($h.x1*$p.scale_x)-1;$thumbRight=[int][Math]::Ceiling($h.x2*$p.scale_x)+1
    $y=[int][Math]::Floor(($p.pixel_top+$p.pixel_bottom-1)/2)
    if($left -lt 0 -or $right -ge $width -or $p.pixel_top -lt 0 -or $p.pixel_bottom -ge (-$height) -or $p.pixel_bottom -le $p.pixel_top) {throw 'Actual slider paint region is outside captured client pixels or has no tick height.'}
    $actual=@()
    for($x=$left;$x -lt $right;$x++) {
        if($x -ge $thumbLeft -and $x -le $thumbRight) {continue}
        $i=$offset+($y*$width+$x)*4
        if([Math]::Abs([int]$bytes[$i]-64) -le 1 -and [Math]::Abs([int]$bytes[$i+1]-191) -le 1 -and [Math]::Abs([int]$bytes[$i+2]-255) -le 1) {$actual += $x}
    }
    $unoccluded=@($expected | Where-Object {$_ -lt $thumbLeft -or $_ -gt $thumbRight})
    if(($actual -join ',') -cne ($unoccluded -join ',')) {throw ('Native final slider pixels differ: expected '+($unoccluded -join ',')+' actual '+($actual -join ','))}
    foreach($x in $unoccluded) {
        for($y2=$p.pixel_top;$y2 -lt $p.pixel_bottom;$y2++) {
            $i=$offset+($y2*$width+$x)*4
            if([Math]::Abs([int]$bytes[$i]-64) -gt 1 -or [Math]::Abs([int]$bytes[$i+1]-191) -gt 1 -or [Math]::Abs([int]$bytes[$i+2]-255) -gt 1) {throw 'Native final slider tick is not a complete one-device-pixel column.'}
        }
    }
    [ordered]@{image=$image;source=$s.capture_native.source;expected_pixels=$expected;measured_pixels=$actual;thumb_exclusion=@($thumbLeft,$thumbRight);tick_y=@($p.pixel_top,$p.pixel_bottom);input_frames=$Frames;frame_count=$s.video.frames;bounds=$b;handle=$h;scale_x=$p.scale_x;scale_y=$p.scale_y} | ConvertTo-Json -Depth 10 | Set-Content $pixelFile -Encoding utf8NoBOM
    $result.screenshots += [ordered]@{case=$Id;image=$image;state=(Preferences-EvidenceFile $Id);pixels=(Preferences-EvidenceFile ($Id+'Pixels'));source=$s.capture_native.source}
    return $s
}
function Run-VideoSliderKeyframes {
    $script:videoSliderCases=@();$script:videoSliderInputEvidence=@();$result.screenshots=@()
    $irregular=@(0,1,2,3,17,97,101,233,997,998,999,2301,5003,7001,9973,10005,10006)
    $short=@(0,1,2,7,19,43,72,95,96)
    $s=VideoSlider-Native 'VideoSliderUnloadedHiddenTrackerAndFinalOwnerCapture' @() $false
    if($s.video.loaded -or $s.video_slider.pixels.Count) {throw 'Unloaded tracker retained keyframe ticks.'}
    VideoSlider-Case 'VideoSliderUnloadedHiddenTrackerAndFinalOwnerCapture' $s
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 4}
    $null=VideoSlider-Dummy 10007;$null=VideoSlider-Picker 'keyframesOpen' 'irregular.kf.txt';$null=VideoSlider-Jump 4321
    $s=VideoSlider-Native 'VideoSliderIrregularEndpointsAndDenseNativePixels' $irregular
    if(($s.video.keyframes -join ',') -cne ($irregular -join ',') -or $s.video_slider.pixels.Count -ge $irregular.Count -or $s.video_slider.pixels.Count -lt 7) {throw 'Irregular source must preserve complete data and collapse same-device-pixel dense ticks.'}
    VideoSlider-Case 'VideoSliderIrregularEndpointsAndDenseNativePixels' $s
    $target=Resolve-Target 'videoSeek';$bounds=$target.target.bounds
    $x=VideoSlider-Snap ([int]($bounds.x1+[Math]::Floor(($bounds.x2-$bounds.x1)*0.35))) $s.video_slider.scale_x
    $y=VideoSlider-Snap ([int](($bounds.y1+$bounds.y2)/2)) $s.video_slider.scale_y
    $expected=[int][Math]::Floor((($x-$bounds.x1)*10006+[Math]::Floor(($bounds.x2-$bounds.x1-1)/2))/($bounds.x2-$bounds.x1-1))
    $null=Request 'IO' $target.id "!LeftClick:$x,$y"
    $s=Wait-State {param($s) $s.video.frame -eq $expected -and $s.video.requested -eq $expected -and $s.video_slider.focused -and $s.video.drawn -and !$s.video.pending}
    $s=VideoSlider-Native 'VideoSliderTrackClickRetainsExactSeekAndFocus' $irregular
    VideoSlider-Case 'VideoSliderTrackClickRetainsExactSeekAndFocus' $s
    $p=$s.video_slider;$h=$p.handle
    $x=VideoSlider-Snap ([int](($h.x1+$h.x2)/2)) $p.scale_x;$y=VideoSlider-Snap ([int](($h.y1+$h.y2)/2)) $p.scale_y
    $grid=VideoSlider-Grid $p.scale_x;$delta=[int]([Math]::Ceiling(47/$grid)*$grid)
    $totalPixels=$p.bounds.x2-$p.bounds.x1;$newOffset=$h.x1-$p.bounds.x1+$delta
    $newPosition=[int][Math]::Round(([double]$newOffset/$totalPixels)*10006,[MidpointRounding]::AwayFromZero)
    $offset1=[int][Math]::Round(([double]$newPosition/10006)*$totalPixels,[MidpointRounding]::AwayFromZero)
    $offset2=[int][Math]::Round(([double]($newPosition+1)/10006)*$totalPixels,[MidpointRounding]::AwayFromZero)
    $expectedDrag=if([Math]::Abs($offset1-$newOffset) -lt [Math]::Abs($offset2-$newOffset)) {$newPosition} else {$newPosition+1}
    $expectedDrag=[Math]::Clamp($expectedDrag,0,10006)
    $null=Request 'IO' $target.id "!LeftDown:$x,$y";$null=Request 'IO' $target.id "!MouseMove:$($x+$delta),$y";$null=Request 'IO' $target.id "!LeftUp:$($x+$delta),$y"
    $s=Wait-State {param($s) $s.video.requested -eq $expectedDrag -and $s.video.frame -eq $expectedDrag -and !$s.video.pending -and $s.video.drawn -and $s.video_slider.focused}
    $script:videoSliderInputEvidence += [ordered]@{kind='thumb';requested=@($x,$x+$delta);native_received=@($x,$x+$delta);exact_delta=$delta;expected_frame=$expectedDrag;actual_frame=$s.video.frame;dpi_scale=$p.scale_x}
    $dragged=$s.video.requested;Key 'videoSeek' 'Right';$null=Wait-State {param($s) $s.video.frame -eq ($dragged+1) -and !$s.video.pending -and $s.video.drawn};Key 'videoSeek' 'Left'
    $s=Wait-State {param($s) $s.video.frame -eq $dragged -and $s.video_slider.focused -and !$s.video.pending -and $s.video.drawn}
    VideoSlider-Case 'VideoSliderThumbDragAndArrowKeyboardRemainNative' $s
    $oldWidth=$s.video_slider.bounds.x2-$s.video_slider.bounds.x1
    $session.ResizeCommandsBarOwner(1200,1000,[string]$s.targets.videoDisplay.window_title)
    $null=Wait-State {param($s) $s.logical_client_size[0] -eq 1200 -and $s.logical_client_size[1] -eq 1000}
    $s=VideoSlider-Native 'VideoSliderWindowResizeKeepsFixedPaneMarkers' $irregular
    VideoSlider-DragSplitter 73
    $null=Wait-State {param($s) ($s.video_slider.bounds.x2-$s.video_slider.bounds.x1) -eq ($oldWidth+73)}
    $s=VideoSlider-Native 'VideoSliderResizeReprojectsEndpointsAndDensePixels' $irregular
    VideoSlider-Case 'VideoSliderResizeReprojectsEndpointsAndDensePixels' $s
    Text 'body' '{\i1}Slider Ω😀 café العربية\N第二行{\i0}'
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending slider Ω';Text 'effect' 'Pending slider é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,3' -and !$s.video.pending -and $s.video.drawn}
    $owner=VideoSlider-Owner $s;$events=$s.events
    $fences=$s.default_config_fences;Click 'defaultConfigFence';$null=Wait-State {param($s) $s.default_config_fences -eq ($fences+1)}
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $s=VideoSlider-Page;Click 'videoSliderKeyframes';Click 'cancel';$s=VideoSlider-Idle
    VideoSlider-Preserved $s $owner;VideoSlider-Option $s $true
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancelled slider preference changed complete persisted config.'}
    VideoSlider-Case 'VideoSliderCancelPreservesConfigPaintAndComplexDraft' $s
    $null=VideoSlider-Page;Click 'videoSliderKeyframes';Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.options.video_slider_keyframes}
    VideoSlider-Preserved $s $owner;VideoSlider-Option $s $false
    $after=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'));$diff=Preferences-ConfigDiff $store $after
    $diff | ConvertTo-Json -Depth 15 | Set-Content (Join-Path $outputPath 'VideoSliderApplyConfigDiff.json') -Encoding utf8NoBOM
    if($diff.Count -ne 1 -or $diff[0].path -cne '/Video/Slider/Show Keyframes' -or $diff[0].before_value -ne $true -or $diff[0].after_value -ne $false) {throw 'Apply must persist exactly the slider Show Keyframes boolean.'}
    Click 'cancel';$s=VideoSlider-Native 'VideoSliderApplyOnlyOneKeyHidesNativePixelsNoSeek' $irregular $false
    VideoSlider-Preserved $s $owner;VideoSlider-Case 'VideoSliderApplyOnlyOneKeyHidesNativePixelsNoSeek' $s
    $null=VideoSlider-Page;Click 'videoSliderKeyframes';Click 'cancel';$s=VideoSlider-Idle
    VideoSlider-Preserved $s $owner;VideoSlider-Option $s $false
    if($s.video_slider.visible -or $s.video_slider.pixels.Count) {throw 'Cancel after an earlier Apply undid the applied hidden state.'}
    VideoSlider-Case 'VideoSliderApplyThenCancelRetainsHiddenState' $s
    $null=VideoSlider-Page;Click 'videoSliderKeyframes';Click 'accept';$s=VideoSlider-Native 'VideoSliderOKShowsNativeMarkersWithoutSeek' $irregular
    VideoSlider-Preserved $s $owner;VideoSlider-Option $s $true;VideoSlider-Case 'VideoSliderOKShowsNativeMarkersWithoutSeek' $s
    $s=VideoSlider-Page;$generation=$s.generation;Click 'videoSliderKeyframes';Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.fields.apply_enabled}
    VideoSlider-Preserved $s $owner;VideoSlider-Option $s $true
    if($s.generation -ne $generation -or @($s.previews | Where-Object name -ceq 'videoSliderKeyframes')[0].value -cne 'false') {throw 'Restore No lost the staged slider toggle.'}
    VideoSlider-Case 'VideoSliderRestoreNoPreservesStagedToggleAndDraft' $s
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.options.video_slider_keyframes}
    VideoSlider-Preserved $s $owner;VideoSlider-Option $s $false
    Click 'videoSliderKeyframes'
    $restoreBefore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    VideoSlider-Preserved $s $owner;VideoSlider-Option $s $true
    $restoreAfter=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    if((Without-LiveOptions $restoreBefore) -cne (Without-LiveOptions $restoreAfter)) {throw 'Restore wrote outside capability-gated editable preference keys.'}
    Click 'cancel';$s=VideoSlider-Native 'VideoSliderRestoreYesImmediatelyPersistsAndCancelKeepsNativeMarkers' $irregular
    VideoSlider-Preserved $s $owner;VideoSlider-Case 'VideoSliderRestoreYesImmediatelyPersistsAndCancelKeepsNativeMarkers' $s
    VideoSlider-Menu 'keyframesClose';$s=VideoSlider-Native 'VideoSliderCloseKeyframesRestoresEmptyDummyProvider' @()
    if($s.video.keyframes.Count -or $s.video.keyframes_path -cne '') {throw 'Close keyframe file did not restore the empty dummy provider inventory.'}
    VideoSlider-Case 'VideoSliderCloseKeyframesRestoresEmptyDummyProvider' $s
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}
    $s=VideoSlider-Picker 'videoOpen' 'provider.avi'
    if($s.video.scene_available -and $s.video.scene_outcome -eq 0) {
        $s=Wait-State {param($s) $s.confirm -or $s.video.scene_outcome -ne 0}
        if($s.confirm) {Click 'confirmNo';$s=VideoSlider-Idle}
    }
    if($s.video.frames -ne 97 -or $s.video.provider -cnotmatch 'FFmpegSource' -or $s.video.keyframes.Count -lt 2 -or $s.video.keyframes_path -cne '') {throw 'Real switched video did not publish its own nonempty provider keyframes.'}
    $provider=@($s.video.keyframes);$null=VideoSlider-Jump 37
    $s=VideoSlider-Native 'VideoSliderVideoSwitchUsesRealProviderNativeMarkers' $provider
    VideoSlider-Case 'VideoSliderVideoSwitchUsesRealProviderNativeMarkers' $s
    $null=VideoSlider-Picker 'keyframesOpen' 'short.kf.txt'
    $s=VideoSlider-Native 'VideoSliderExternalFileReplacesRealProviderNativeMarkers' $short
    if(($s.video.keyframes -join ',') -cne ($short -join ',')) {throw 'External keyframe load failed to replace the real provider inventory.'}
    VideoSlider-Case 'VideoSliderExternalFileReplacesRealProviderNativeMarkers' $s
    VideoSlider-Menu 'keyframesClose';$s=VideoSlider-Native 'VideoSliderCloseFileRestoresExactRealProviderPixels' $provider
    if(($s.video.keyframes -join ',') -cne ($provider -join ',') -or $s.video.keyframes_path -cne '') {throw 'Close file failed to restore the exact pre-load real provider keyframes.'}
    VideoSlider-Case 'VideoSliderCloseFileRestoresExactRealProviderPixels' $s
    VideoSlider-Menu 'videoClose';$null=Wait-State {param($s) !$s.video.loaded}
    $s=VideoSlider-Native 'VideoSliderVideoCloseHidesTrackerAndClearsFormerPixels' @() $false
    VideoSlider-Case 'VideoSliderVideoCloseHidesTrackerAndClearsFormerPixels' $s
    $null=VideoSlider-Dummy 101;$null=VideoSlider-Picker 'keyframesOpen' 'replacement.kf.txt';$s=VideoSlider-PaintFence
    $travel=$s.video_slider.bounds.x2-$s.video_slider.bounds.x1-($s.video_slider.handle.x2-$s.video_slider.handle.x1)
    VideoSlider-DragSplitter (400-$travel)
    $s=Wait-State {param($s) ($s.video_slider.bounds.x2-$s.video_slider.bounds.x1-($s.video_slider.handle.x2-$s.video_slider.handle.x1)) -eq 400}
    $thumbEvidence=@()
    foreach($sample in @(0,1,7,29,41,58,96,100)) {
        $null=VideoSlider-Jump $sample;$s=VideoSlider-PaintFence
        $p=$s.video_slider;$h=$p.handle
        $actualThumbPixel=[int][Math]::Floor(($h.x1+[Math]::Floor(($h.x2-$h.x1)/2))*$p.scale_x)
        if($actualThumbPixel -notin $p.pixels) {throw 'A loaded keyframe tick does not align with the actual native thumb at that frame.'}
        $thumbEvidence += [ordered]@{frame=$sample;actual_handle=$h;actual_center_pixel=$actualThumbPixel;painted_pixels=$p.pixels}
        if($sample -eq 29 -and ($h.x1-$p.bounds.x1) -ne 115) {throw 'The real 400-DIP-travel/frame-29-of-100 counterexample must truncate the native double ratio to offset 115, not integer offset 116.'}
    }
    $thumbEvidence | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'VideoSliderActualThumbRoundingEvidence.json') -Encoding utf8NoBOM
    $null=VideoSlider-Jump 50
    $s=VideoSlider-Native 'VideoSliderReloadRealThumbRoundingAndFreshEndpoints' @(0,1,7,29,41,58,96,100)
    if(($s.events -join "`n") -cne ($events -join "`n")) {throw 'Complete committed ASS changed through slider media transitions.'}
    VideoSlider-Case 'VideoSliderReloadRealThumbRoundingAndFreshEndpoints' $s
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Video slider fixture did not complete normal exit.'}
    $final=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($final -join "`n") -cne ($events -join "`n")) {throw 'Saved final ASS differs from complete committed source events.'}
    if($script:videoSliderCases.Count -ne 17 -or @($script:videoSliderCases | Sort-Object -Unique).Count -ne 17 -or $result.assertions.Count -ne 17) {throw 'Video slider report omitted or duplicated a planned case.'}
    $script:videoSliderInputEvidence | ConvertTo-Json -Depth 12 | Set-Content (Join-Path $outputPath 'VideoSliderNativeInputCoordinates.json') -Encoding utf8NoBOM
    $result.case_ids=$script:videoSliderCases;$result.case_count=17;$result.expected_case_count=17;$result.status='passed';$result.normal_exit=$true
}
