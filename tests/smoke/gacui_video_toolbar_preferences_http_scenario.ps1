if ($VideoToolbar) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'video-toolbar-mode.txt'),'mounted video toolbar icon preference workflow')
}

function VideoToolbar-Contained($Outer,$Inner) {
    return $Inner.x2 -ge $Inner.x1 -and $Inner.y2 -ge $Inner.y1 -and $Inner.x1 -ge $Outer.x1 -and $Inner.y1 -ge $Outer.y1 -and $Inner.x2 -le $Outer.x2 -and $Inner.y2 -le $Outer.y2
}

function VideoToolbar-SizeReady($State,[int]$Size) {
    if($State.toolbar.size -ne $Size) {return $false}
    $toolbar=$State.video_toolbar
    $scroll=$toolbar.scroll
    if(!$scroll -or !$scroll.viewport.visible -or !$scroll.content.visible) {return $false}
    $icons=@($toolbar.groups.icons | Where-Object {$_.geometry.visible})
    if(!$icons.Count) {return $false}
    foreach($icon in $icons) {
        $bounds=$icon.geometry.bounds
        if(($bounds.x2-$bounds.x1) -ne ($Size+8) -or ($bounds.y2-$bounds.y1) -ne ($Size+8)) {return $false}
        if($icon.in_shared_rail -and (!(VideoToolbar-Contained $scroll.content.bounds $bounds) -or
            $bounds.x1 -lt $scroll.viewport.bounds.x1 -or $bounds.x2 -gt $scroll.viewport.bounds.x2)) {return $false}
        if($Size -eq 0) {
            if($icon.image.visible) {return $false}
        } elseif(!$icon.image.visible -or ($icon.image.bounds.x2-$icon.image.bounds.x1) -ne $Size -or ($icon.image.bounds.y2-$icon.image.bounds.y1) -ne $Size) {return $false}
    }
    return $true
}
function VideoToolbar-AssertOperable($icon,[int]$Size,[string]$Name) {
    if(!$icon.geometry.visible) {throw ('Revealed toolbar target is logically hidden: '+$Name)}
    $buttonBounds=$icon.geometry.bounds
    if(($buttonBounds.x2-$buttonBounds.x1) -ne ($Size+8) -or ($buttonBounds.y2-$buttonBounds.y1) -ne ($Size+8)) {throw ('Actual button extent differs from icon plus four-pixel insets: '+$Name)}
    if(($icon.native_bounds.x2-$icon.native_bounds.x1) -le 0 -or ($icon.native_bounds.y2-$icon.native_bounds.y1) -le 0) {throw ('Actual button has no positive native input area: '+$Name)}
    if(!$icon.host_is_video_window -or !$icon.native_host -or !(VideoToolbar-Contained $icon.native_client $icon.native_bounds)) {throw ('Actual button is not contained in its own video native client: '+$Name)}
    foreach($ancestor in $icon.button_ancestors) {
        if($ancestor.visible -and !(VideoToolbar-Contained $ancestor.bounds $buttonBounds)) {throw ('Actual button escaped a visible ancestor: '+$Name)}
    }
    if($Size -eq 0 -and $icon.image.visible) {throw ('Zero-size image remains visibly mounted: '+$Name)}
    if($Size -gt 0 -and !$icon.image.visible) {throw ('Positive-size image is hidden in a visible button: '+$Name)}
    if($icon.image.visible) {
        $bounds=$icon.image.bounds
        if(($bounds.x2-$bounds.x1) -ne $Size -or ($bounds.y2-$bounds.y1) -ne $Size) {throw ('Actual mounted image extent differs from requested logical size: '+$Name+' expected '+$Size)}
        if(!(VideoToolbar-Contained $icon.geometry.bounds $bounds)) {throw ('Actual icon escaped its button: '+$Name)}
        foreach($ancestor in $icon.ancestors) {
            if($ancestor.visible -and !(VideoToolbar-Contained $ancestor.bounds $bounds)) {throw ('Actual icon escaped a visible ancestor: '+$Name)}
        }
    }
}

function VideoToolbar-Wheel([string]$Direction) {
    $target=Resolve-Target 'videoToolbarRailViewport'
    $State=$target.state
    $before=$State.video_toolbar.scroll
    $hostIdentity=$before.native_host
    $display=$State.video_toolbar.display | ConvertTo-Json -Depth 8 -Compress
    $imageScroll=$State.video_toolbar.image_scroll | ConvertTo-Json -Depth 8 -Compress
    $zoom=$State.video_toolbar.zoom
    if(!$State.video_toolbar.image_scroll -or $null -eq $zoom) {throw 'Native rail wheel requires actual video image scroll and zoom observations.'}
    $transportGeometry=$State.video_toolbar.groups[0].icons.geometry | ConvertTo-Json -Depth 8 -Compress
    $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
    $null=Request 'IO' $target.id "!MouseWheel${Direction}:1"
    $next=Wait-State {
        param($s)
        $scroll=$s.video_toolbar.scroll
        return $scroll.content -and ($scroll.position -join ',') -cne ($before.position -join ',') -and
            $scroll.content.bounds.x1 -eq ($scroll.viewport.bounds.x1-$scroll.position[0]) -and
            $scroll.content.bounds.y1 -eq ($scroll.viewport.bounds.y1-$scroll.position[1])
    }
    if($next.video_toolbar.scroll.native_host -cne $hostIdentity) {throw 'Native rail wheel changed the observed host identity.'}
    if(($next.video_toolbar.display | ConvertTo-Json -Depth 8 -Compress) -cne $display -or ($next.video_toolbar.groups[0].icons.geometry | ConvertTo-Json -Depth 8 -Compress) -cne $transportGeometry) {throw 'Rail wheel moved the video display or transport instead of only shared tools.'}
    if(($next.video_toolbar.image_scroll | ConvertTo-Json -Depth 8 -Compress) -cne $imageScroll -or $next.video_toolbar.zoom -ne $zoom) {throw 'Rail wheel changed the actual video image viewport position/size or zoom.'}
    if(($Direction -ceq 'Down' -and $next.video_toolbar.scroll.position[1] -le $before.position[1]) -or ($Direction -ceq 'Up' -and $next.video_toolbar.scroll.position[1] -ge $before.position[1])) {throw 'Native rail wheel did not move the actual shared view position in the requested direction.'}
    return $next
}

function VideoToolbar-Reach($State,[int]$Size,[string]$Only='') {
    $tool=$State.video_toolbar.tool
    $mode=$State.video_toolbar.measure_mode
    $hostId=$State.video_toolbar.scroll.native_host
    $State=Wait-State {
        param($s)
        $s.video_toolbar.tool -eq $tool -and $s.video_toolbar.measure_mode -eq $mode -and
            $s.video_toolbar.scroll.native_host -ceq $hostId -and (VideoToolbar-SizeReady $s $Size)
    }
    if(!$State.video_toolbar.scroll) {throw 'Actual main toolbar parent chain has no shared GuiScrollContainer.'}
    if(!(VideoToolbar-Contained $State.video_toolbar.scroll.native_client $State.video_toolbar.scroll.native_bounds)) {throw 'Actual shared rail viewport escaped its native client.'}
    $seen=@{}; $evidence=@(); $wheels=@()
    for($step=0;$step -le 40;$step++) {
        $remaining=@()
        foreach($group in $State.video_toolbar.groups) {
            foreach($icon in $group.icons) {
                $key=$group.name+':'+$icon.index
                if(!$icon.geometry.visible -or ($Only -and $key -cne $Only)) {continue}
                if($group.name -cne 'video' -and !$icon.in_shared_rail) {throw ('Tool is outside the shared rail: '+$key)}
                if($group.name -ceq 'video' -or $icon.viewport_contained) {
                    VideoToolbar-AssertOperable $icon $Size $key
                    if(!$seen.ContainsKey($key)) {$evidence+=@{target=$key;position=@($State.video_toolbar.scroll.position)}; $seen[$key]=$true}
                }
                if(!$seen.ContainsKey($key)) {$remaining+=,$icon}
            }
        }
        if(!$remaining.Count) {
            if($Only -and !$seen.ContainsKey($Only)) {throw ('Requested real toolbar target is not logically visible: '+$Only)}
            $State.video_toolbar | Add-Member -NotePropertyName reachability -NotePropertyValue $evidence -Force
            $State.video_toolbar | Add-Member -NotePropertyName wheel_positions -NotePropertyValue $wheels -Force
            return $State
        }
        if($step -eq 40) {throw 'Shared rail reachability exceeded the predeclared 40 native wheel operations.'}
        $viewport=$State.video_toolbar.scroll.viewport.bounds
        $direction=if(@($remaining | Where-Object {$_.geometry.bounds.y1 -lt $viewport.y1}).Count) {'Up'} else {'Down'}
        $State=VideoToolbar-Wheel $direction
        $wheels+=@{direction=$direction;position=@($State.video_toolbar.scroll.position)}
    }
}

function VideoToolbar-ClickIcon([string]$Group,[int]$Index) {
    $state=Wait-State {param($s) $true}
    $null=VideoToolbar-Reach $state ([int]$state.toolbar.size) ($Group+':'+$Index)
    Click ('videoToolbarIcon'+$Group+$Index)
}

function VideoToolbar-Assert($State,[int]$Size,[string]$VisibleGroup='') {
    Toolbar-Options $State $true $Size -Disk
    if(($State.video_toolbar.groups.name -join ',') -cne 'video,visual,geometry,motion,vector,measure') {throw 'Video toolbar six-group inventory is incomplete or reordered.'}
    $counts=@(5,12,1,1,9,9)
    $deviceWidth=[Math]::Max(1,[Math]::Floor($Size*[double]$State.toolbar.system_dpi/96))
    $resourceWidth=@(16,24,32,48,64 | Where-Object {$_ -ge $deviceWidth} | Select-Object -First 1)
    if(!$resourceWidth.Count) {$resourceWidth=@(64)}
    for($i=0;$i -lt 6;$i++) {
        $group=$State.video_toolbar.groups[$i]
        if($group.icons.Count -ne $counts[$i]) {throw ('Incomplete mounted icon inventory: '+$group.name)}
        if($group.name -cin @('video','geometry','motion') -and @($group.icons | Where-Object {$_.geometry.visible}).Count -ne $counts[$i]) {throw ('Persistent toolbar group is not fully visible: '+$group.name)}
        foreach($icon in $group.icons) {
            if(!$icon.native_digest -or $icon.native_digest -cne $icon.expected_resource_digest) {throw ('Native resource pixels differ from independent bitmap oracle: '+$group.name)}
            if(($icon.pixels -join ',') -cne ($resourceWidth[0].ToString()+','+$resourceWidth[0])) {throw ('Actual native bitmap width differs from independently requested size/DPI resource slot: '+$group.name)}
        }
    }
    if($VisibleGroup) {
        $visible=@(($State.video_toolbar.groups | Where-Object name -CEQ $VisibleGroup).icons | Where-Object {$_.geometry.visible})
        if($VisibleGroup -ceq 'measure') {
            $expected=if($State.video_toolbar.measure_mode -eq 0) {@(0,1,2)} elseif($State.video_toolbar.measure_mode -eq 1) {@(0,1,3,4,5,6,7,8)} else {throw 'Unknown actual Measure mode.'}
            $actual=@(for($i=0;$i -lt 9;$i++) {if($State.video_toolbar.groups[5].icons[$i].geometry.visible) {$i}})
            if(($actual -join ',') -cne ($expected -join ',')) {throw 'Actual Measure mode visibility mask differs from the exact segment/perspective contract.'}
        } elseif(($VisibleGroup -ceq 'visual' -and $visible.Count -lt 9) -or ($VisibleGroup -cne 'visual' -and $visible.Count -ne $counts[[array]::IndexOf(@('video','visual','geometry','motion','vector','measure'),$VisibleGroup)])) {throw ('Requested sub-toolbar is not actually visible: '+$VisibleGroup)}
    }
}

function VideoToolbar-Case([string]$Id,$State,[int]$Size,[string]$VisibleGroup='') {
    if($Id -cnotmatch '^VideoToolbar[A-Za-z0-9]+$' -or $Id -cin $result.case_ids) {throw 'Video toolbar cases must be unique and report safe.'}
    $State=VideoToolbar-Reach $State $Size
    VideoToolbar-Assert $State $Size $VisibleGroup
    $result.case_ids += $Id
    $result.case_count=$result.case_ids.Count
    Preferences-Evidence $Id $State
}

function Run-VideoToolbar {
    $result.case_ids=@(); $result.case_count=0; $result.expected_case_count=44; $result.screenshots=@(); $result.resize_checks=@()
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready -and $s.video_toolbar.groups.Count -eq 6}
    foreach($name in @('videoToolbarOpen','videoToolbarDrag','videoToolbarVector','videoToolbarMeasure','videoToolbarScale','videoToolbarMove','videoToolbarDetach')) {
        $target=$s.targets.$name.bounds; $load=$s.targets.load.bounds
        if(!$target -or !$load -or ($target.x1 -lt $load.x2 -and $target.x2 -gt $load.x1 -and $target.y1 -lt $load.y2 -and $target.y2 -gt $load.y1)) {throw ('Video toolbar fixture action overlaps the real Load target: '+$name)}
    }
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 4}
    Text 'body' '{\pos(100,200)\clip(m 20 20 l 200 20 200 180 20 180)}Toolbar Ω😀 geometry'
    Click 'videoToolbarOpen'
    $s=Wait-State {param($s) $s.video_toolbar.loaded -and $s.video_toolbar.drawn}
    VideoToolbar-ClickIcon 'visual' 1; $s=Wait-State {param($s) $s.video_toolbar.tool -eq 1}
    VideoToolbar-Case 'VideoToolbarInitial16MountedConsumers' $s 16 'visual'
    foreach($size in @(13,20,32,0,16,48,64)) {
        $s=Wait-State {param($s) $s.video_toolbar.drawn -and $s.video.drawn}
        $owner=Toolbar-Owner $s
        $null=Toolbar-Page
        $null=Toolbar-Apply $true $size
        Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.video_toolbar.drawn -and (VideoToolbar-SizeReady $s $size)}
        Toolbar-Unchanged $s $owner
        $resizeBaseline=$null
        if($size -ge 48) {
            $resizeBaseline=$s; $resizeOwner=Toolbar-Owner $s
            $restoreSize=@($s.logical_client_size)
            $narrowSize=@(1200,[int]$restoreSize[1])
            $session.ResizeCommandsBarOwner([int]$narrowSize[0],[int]$narrowSize[1],[string]$s.targets.body.window_title)
            $s=Wait-State {param($s) $s.logical_client_size[0] -eq $narrowSize[0] -and $s.logical_client_size[1] -eq $narrowSize[1] -and $s.video_toolbar.drawn -and $s.grid.column_layout_publications -gt $resizeBaseline.grid.column_layout_publications}
            Toolbar-ResizeUnchanged $s $resizeOwner $resizeBaseline $null
            $rail=Resolve-Target 'videoToolbarRailViewport'
            $native=$session.CommandsBarOwnerClient([string]$rail.target.window_title)
            if(($rail.state.native_client_size -join ',') -cne "$($native[2]),$($native[3])" -or
                ($rail.state.logical_client_size -join ',') -cne ($narrowSize -join ',')) {throw 'Narrow video rail Controls and owned native client have different allocations.'}
            $result.resize_checks+=@{size=$size;requested=$narrowSize;logical=@($s.logical_client_size);native=@($s.native_client_size);restore_requested=$restoreSize;window_id=$rail.id;hwnd=$native[0];actual_os_dpi=$native[1]}
        }
        VideoToolbar-Case ('VideoToolbarLive'+$size+'AllSixResources') $s $size 'visual'
        VideoToolbar-ClickIcon 'visual' 10; $s=Wait-State {param($s) @($s.video_toolbar.groups[4].icons | Where-Object {$_.geometry.visible}).Count -eq 9}
        VideoToolbar-Case ('VideoToolbarVectorReveals'+$size+'HiddenIcons') $s $size 'vector'
        VideoToolbar-ClickIcon 'visual' 11; $null=Wait-State {param($s) $s.video_toolbar.tool -eq 9 -and $s.targets.videoToolbarMeasureMode0 -and $s.targets.videoToolbarMeasureMode1}
        VideoToolbar-ClickIcon 'measure' 0; $s=Wait-State {param($s) $s.video_toolbar.measure_mode -eq 0}
        VideoToolbar-Case ('VideoToolbarMeasureSegmentReveals'+$size+'Icons') $s $size 'measure'
        VideoToolbar-ClickIcon 'measure' 1; $s=Wait-State {param($s) $s.video_toolbar.measure_mode -eq 1}
        VideoToolbar-Case ('VideoToolbarMeasurePerspectiveReveals'+$size+'Icons') $s $size 'measure'
        VideoToolbar-ClickIcon 'visual' 1; $s=Wait-State {param($s) $s.video_toolbar.tool -eq 1 -and $s.video_toolbar.drawn -and $s.video.drawn}
        if($null -ne $resizeBaseline) {
            $narrowBaseline=$s; $narrowOwner=Toolbar-Owner $s
            $session.ResizeCommandsBarOwner([int]$restoreSize[0],[int]$restoreSize[1],[string]$s.targets.body.window_title)
            $s=Wait-State {param($s) $s.logical_client_size[0] -eq $restoreSize[0] -and $s.logical_client_size[1] -eq $restoreSize[1] -and $s.video_toolbar.drawn -and $s.grid.column_layout_publications -gt $narrowBaseline.grid.column_layout_publications}
            Toolbar-ResizeUnchanged $s $narrowOwner $narrowBaseline $null
            $s=VideoToolbar-Reach $s $size
            $rail=Resolve-Target 'videoToolbarRailViewport'
            $native=$session.CommandsBarOwnerClient([string]$rail.target.window_title)
            $narrow=$result.resize_checks[-1]
            if($rail.id -cne $narrow.window_id -or $native[0] -ne $narrow.hwnd -or $native[1] -ne $narrow.actual_os_dpi -or
                ($rail.state.native_client_size -join ',') -cne "$($native[2]),$($native[3])" -or
                ($rail.state.logical_client_size -join ',') -cne ($restoreSize -join ',')) {throw 'Restored video rail Controls and native owner no longer match.'}
            $result.resize_checks[-1].restore_logical=@($s.logical_client_size)
            $result.resize_checks[-1].restore_native=@($s.native_client_size)
            $result.resize_checks[-1].restore_reachability=@($s.video_toolbar.reachability)
            $result.resize_checks[-1].restore_wheel_positions=@($s.video_toolbar.wheel_positions)
        }
    }
    $null=Toolbar-Page; $null=Toolbar-Apply $true 32; Click 'cancel'; $s=Wait-State {param($s) !$s.open -and (VideoToolbar-SizeReady $s 32)}
    VideoToolbar-ClickIcon 'visual' 5; $s=Wait-State {param($s) $s.video_toolbar.tool -eq 5}
    VideoToolbar-Case 'VideoToolbarScaleRevealsNormalize32' $s 32 'visual'
    VideoToolbar-ClickIcon 'visual' 1; $s=Wait-State {param($s) $s.video_toolbar.tool -eq 1}
    $before=$s.video_toolbar.groups[1].icons[6].native_digest
    VideoToolbar-ClickIcon 'visual' 6
    $s=Wait-State {param($s) $s.video_toolbar.groups[1].icons[6].native_digest -cne $before}
    VideoToolbar-Case 'VideoToolbarMoveResourceChangeKeeps32' $s 32 'visual'
    Click 'videoToolbarDetach'; $s=Wait-State {param($s) $s.video_toolbar.detached -and $s.video_toolbar.drawn}
    VideoToolbar-Case 'VideoToolbarDetached32RetainsMountedGeometry' $s 32 'visual'
    $null=Toolbar-Page; $null=Toolbar-Apply $true 20; Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.video_toolbar.detached -and (VideoToolbar-SizeReady $s 20)}
    VideoToolbar-Case 'VideoToolbarDetachedLive20UpdatesActualHost' $s 20 'visual'
    foreach($size in @(48,64)) {
        $s=Wait-State {param($s) $s.video_toolbar.drawn -and $s.video.drawn}
        $owner=Toolbar-Owner $s
        $null=Toolbar-Page; $null=Toolbar-Apply $true $size; Click 'cancel'
        $s=Wait-State {param($s) !$s.open -and $s.video_toolbar.detached -and $s.video_toolbar.drawn -and (VideoToolbar-SizeReady $s $size)}
        Toolbar-Unchanged $s $owner
        VideoToolbar-Case ('VideoToolbarDetachedLive'+$size+'AllSixResources') $s $size 'visual'
        VideoToolbar-ClickIcon 'visual' 10; $s=Wait-State {param($s) $s.video_toolbar.detached -and @($s.video_toolbar.groups[4].icons | Where-Object {$_.geometry.visible}).Count -eq 9}
        VideoToolbar-Case ('VideoToolbarDetachedVectorReveals'+$size+'HiddenIcons') $s $size 'vector'
        VideoToolbar-ClickIcon 'visual' 11; $null=Wait-State {param($s) $s.video_toolbar.detached -and $s.video_toolbar.tool -eq 9 -and $s.targets.videoToolbarMeasureMode0 -and $s.targets.videoToolbarMeasureMode1}
        VideoToolbar-ClickIcon 'measure' 0; $s=Wait-State {param($s) $s.video_toolbar.detached -and $s.video_toolbar.measure_mode -eq 0}
        VideoToolbar-Case ('VideoToolbarDetachedMeasureSegmentReveals'+$size+'Icons') $s $size 'measure'
        VideoToolbar-ClickIcon 'measure' 1; $s=Wait-State {param($s) $s.video_toolbar.detached -and $s.video_toolbar.measure_mode -eq 1}
        VideoToolbar-Case ('VideoToolbarDetachedMeasurePerspectiveReveals'+$size+'Icons') $s $size 'measure'
        VideoToolbar-ClickIcon 'visual' 1; $s=Wait-State {param($s) $s.video_toolbar.detached -and $s.video_toolbar.tool -eq 1 -and $s.video_toolbar.drawn -and $s.video.drawn}
    }
    $null=Toolbar-Page; $null=Toolbar-Apply $true 32; Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.video_toolbar.detached -and (VideoToolbar-SizeReady $s 32)}
    VideoToolbar-Case 'VideoToolbarDetachedLive32RestoresActualHost' $s 32 'visual'
    Click 'videoToolbarDetach'; $s=Wait-State {param($s) !$s.video_toolbar.detached -and $s.video_toolbar.drawn}
    VideoToolbar-Case 'VideoToolbarRedocked32RetainsMountedGeometry' $s 32 'visual'
    $s=CommandsBar-Restart 'video-toolbar32'
    Click 'videoToolbarOpen'; $s=Wait-State {param($s) $s.video_toolbar.loaded -and $s.video_toolbar.drawn}
    VideoToolbar-Case 'VideoToolbarFreshProcessReloads32' $s 32
    CommandsBar-Finish
    if($result.case_count -ne $result.expected_case_count -or $result.assertions.Count -ne $result.expected_case_count -or @($result.case_ids | Sort-Object -Unique).Count -ne $result.expected_case_count) {throw 'Video toolbar report omitted a planned independently asserted case.'}
    $result.status='passed'; $result.normal_exit=$true
}
