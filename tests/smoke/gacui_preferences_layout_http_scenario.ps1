function Assert-PageLayout($State, [int] $Groups) {
    if (!$State.layout_ready -or !$State.open -or $State.owner_enabled) { throw 'Page geometry requires a stable modal Preferences window.' }
    $l=$State.layout; $m=$l.matrix
    $client=@{x1=0;y1=0;x2=$l.client_width;y2=$l.client_height}
    foreach($name in @('pages','viewport','restore','accept','cancel','apply','help')) {
        if (!$l.$name.visible -or !(Contains-Bounds $client $l.$name.bounds)) { throw "Preferences $name is hidden or outside the client." }
    }
    if($l.pages.bounds.x2 -gt $l.viewport.bounds.x1 -or $l.viewport.bounds.y2 -gt $l.accept.bounds.y1) { throw 'Page viewport overlaps the tree or footer.' }
    foreach($pair in @(@('restore','accept'),@('accept','cancel'),@('cancel','apply'),@('apply','help'))) {
        if($l.($pair[0]).bounds.x2 -gt $l.($pair[1]).bounds.x1) { throw 'Preferences footer buttons overlap or change order.' }
    }
    if($m.groups.Count -ne $Groups) { throw "Expected $Groups actual groups on page $($l.selected_page), found $($m.groups.Count)." }
    foreach($group in $m.groups) {
        if(!$group.geometry.visible -or !(Contains-Bounds $m.content.bounds $group.geometry.bounds) -or $group.content_count -ne 1) { throw "Group '$($group.title)' lost its page containment or independent content owner." }
        if(($group.contents[0].insets -join ',') -cne '6,6,6,6') { throw "Actual group '$($group.title)' does not retain its six-pixel content inset." }
    }
    foreach($axis in @('horizontal','vertical')) {
        $scroll=$m.$axis
        if($scroll.total -lt 0 -or $scroll.page -lt 0 -or $scroll.position -lt 0 -or (!$scroll.enabled -and $scroll.position -ne 0) -or $scroll.position -gt [Math]::Max(0,$scroll.total-$scroll.page)) { throw 'Native page scroll range is inconsistent.' }
    }
}
function Move-LayoutPage([string] $Axis, [bool] $End) {
    $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    $direction=if($Axis -ceq 'vertical'){if($End){'Down'}else{'Up'}}else{if($End){'Right'}else{'Left'}}
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {
        if($clock.Elapsed.TotalSeconds -ge 5) { throw 'Native page scrolling did not reach its boundary within five seconds.' }
        $before=$s.layout.matrix.$Axis.position
        $destination=if($End -and $s.layout.matrix.$Axis.enabled){[Math]::Max(0,$s.layout.matrix.$Axis.total-$s.layout.matrix.$Axis.page)}else{0}
        $target=Resolve-Target 'viewport'
        $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
        $null=Request 'IO' $target.id "!MouseWheel${direction}:20"
        $s=Wait-State {param($s) $s.layout_ready -and ($s.layout.matrix.$Axis.position -eq $destination -or $(if($End){$s.layout.matrix.$Axis.position -gt $before}else{$s.layout.matrix.$Axis.position -lt $before}))}
    } while($s.layout.matrix.$Axis.position -ne $destination)
    return $s
}
function Assert-LayoutOwner($State, $Baseline) {
    foreach($name in @('loaded','revision','modified','can_undo','can_redo','events','options')) {
        if(!$State.PSObject.Properties[$name] -or !$Baseline.PSObject.Properties[$name]) {throw "Layout owner observation lacks $name."}
        if(($State.$name | ConvertTo-Json -Depth 30 -Compress) -cne ($Baseline.$name | ConvertTo-Json -Depth 30 -Compress)) {throw "Layout-only navigation changed owner $name."}
    }
}
function Run-LayoutMatrix {
    $s=Wait-State {param($s) $s.commands_ready -and $s.targets.open}
    $baseline=$s
    $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Click 'open';$s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.matrix}
    $session.SelectPreferences();$window=$session.Windows()[0].Bounds
    $width=$window.Right-$window.Left;$height=$window.Bottom-$window.Top
    $initialClientWidth=$s.layout.client_width;$initialClientHeight=$s.layout.client_height
    $ids=@('general','defaultStyles','discord','audio','video','visualTools','interface','colors','commandsBar','hotkeys','backup','automation','advanced','advancedAudio','advancedVideo')
    $counts=@(3,1,2,3,2,3,6,5,0,0,3,3,1,9,6)
    $natural=@{};$records=@();$overflow=0;$shortPages=0
    foreach($size in @('compact','taller')) {
        $session.Resize($width, $(if($size -ceq 'compact'){[Math]::Max(1,$height-120)}else{$height+120}))
        $s=Wait-State {param($s) $s.layout_ready -and $s.layout.client_width -eq $initialClientWidth -and $(if($size -ceq 'compact'){$s.layout.client_height -lt $initialClientHeight}else{$s.layout.client_height -gt $initialClientHeight})}
        for($tag=0;$tag -lt $ids.Count;$tag++) {
            Click "page:$($ids[$tag])"
            $s=Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq $tag -and $s.layout.tree_tag -eq $tag}
            $s=Move-LayoutPage 'horizontal' $false;$s=Move-LayoutPage 'vertical' $false
            Assert-PageLayout $s $counts[$tag]
            $origin=$s.layout.matrix.content.bounds
            $contentHeight=$origin.y2-$origin.y1
            if($size -ceq 'compact') {$natural[$tag]=$contentHeight}
            elseif($contentHeight -ne $natural[$tag]) {throw "Page $($ids[$tag]) stretched its natural content height when only the viewport height changed."}
            if($size -ceq 'taller' -and $contentHeight -lt ($s.layout.viewport.bounds.y2-$s.layout.viewport.bounds.y1)) {$shortPages++}
            $top=$s.layout
            $s=Move-LayoutPage 'horizontal' $true;$s=Move-LayoutPage 'vertical' $true
            Assert-PageLayout $s $counts[$tag]
            $m=$s.layout.matrix;$v=$s.layout.viewport.bounds
            if($origin.x1-$m.content.bounds.x1 -ne $m.horizontal.position -or $origin.y1-$m.content.bounds.y1 -ne $m.vertical.position) {throw 'Actual content movement differs from native scroll positions.'}
            $expectedX=[Math]::Max(0,$origin.x2-$v.x2);$expectedY=[Math]::Max(0,$origin.y2-$v.y2)
            if($m.horizontal.position -ne $expectedX -or $m.vertical.position -ne $expectedY -or
                $m.content.bounds.x2 -gt $v.x2 -or $m.content.bounds.y2 -gt $v.y2 -or
                ($expectedX -gt 0 -and $m.content.bounds.x2 -ne $v.x2) -or ($expectedY -gt 0 -and $m.content.bounds.y2 -ne $v.y2)) {throw 'Native end scrolling does not match the independent content boundary or leaves blank overscroll.'}
            if($m.vertical.position -gt 0) {$overflow++}
            $bottom=$s.layout
            if($CaptureDialogs -and $tag -in @(0,9,13)) {$s=Capture-Layout $s}
            $s=Move-LayoutPage 'horizontal' $false;$s=Move-LayoutPage 'vertical' $false
            Assert-PageLayout $s $counts[$tag]
            if($s.layout.matrix.content.bounds.x1 -ne $origin.x1 -or $s.layout.matrix.content.bounds.y1 -ne $origin.y1) {throw 'Native reverse scrolling did not restore the page origin.'}
            Assert-LayoutOwner $s $baseline
            if($s.fields.apply_enabled) {throw 'Layout-only navigation staged preference changes.'}
            $records+=@{size=$size;page=$ids[$tag];top=$top;bottom=$bottom;returned=$s.layout}
            $records[-1] | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath "layout-$size-$($ids[$tag]).json") -Encoding utf8NoBOM
        }
    }
    if($records.Count -ne 30 -or $overflow -eq 0 -or $shortPages -eq 0) {throw 'Layout matrix did not exercise every page at both sizes, actual overflowing content and short natural-height content.'}
    Click 'cancel';$s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Assert-LayoutOwner $s $baseline
    if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Layout-only navigation changed persistent options.'}
    $records | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'preferences-page-layout-matrix.json') -Encoding utf8NoBOM
    $result.assertions+=@('All15Pages47GroupsRetainActualSixPixelInsetsAndReachableFooterAtTwoNativeSizes','NativePageScrollReachesBothEndsAndReturnsContentToOrigin','SameWidthHeightResizePreservesNaturalPageHeights','LayoutNavigationPreservesDocumentHistoryOptionsAndPersistentStore')
    $resolved=Resolve-Target 'open';$null=Request 'IO' $resolved.id '!Exit'
    if($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) {throw 'Layout matrix fixture failed normal bounded shutdown.'}
    $result.normal_exit=$true;$result.status='passed'
}
