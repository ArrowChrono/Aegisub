function Assert-IsolatedDesktopUia($Window) {
    $start=[Diagnostics.ProcessStartInfo]::new('powershell.exe')
    $start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    foreach($arg in @('-NoProfile','-NonInteractive','-Mta','-File',
        (Join-Path $repo 'tests/smoke/assert-gacui-isolated-desktop-uia.ps1'),
        '-NativeWindowHandle',[string]$Window.Handle,'-ExpectedProcessId',[string]$session.Process.Id,
        '-DesktopName',$session.PreferencesDesktopName,
        '-OutputPath',(Join-Path $outputPath 'preferences-uia.json'))) {$start.ArgumentList.Add($arg)}
    $client=[Diagnostics.Process]::new();$client.StartInfo=$start
    try {
        if(!$client.Start()) {throw 'Isolated-desktop UIA client did not start.'}
        $stdout=$client.StandardOutput.ReadToEndAsync();$stderr=$client.StandardError.ReadToEndAsync()
        if(!$client.WaitForExit(10000)) {
            $client.Kill($true)
            if(!$client.WaitForExit(2000)) {throw 'Timed-out UIA client did not terminate.'}
            throw 'Isolated-desktop UIA client exceeded ten seconds.'
        }
        $stdout.GetAwaiter().GetResult() | Set-Content (Join-Path $outputPath 'preferences-uia.stdout.log') -Encoding utf8NoBOM
        $stderr.GetAwaiter().GetResult() | Set-Content (Join-Path $outputPath 'preferences-uia.stderr.log') -Encoding utf8NoBOM
        if($client.ExitCode -ne 0) {throw 'Isolated-desktop UIA identity/provider inspection failed.'}
        $report=Get-Content -Raw (Join-Path $outputPath 'preferences-uia.json') | ConvertFrom-Json
        if($report.status -cne 'passed') {throw 'UIA report did not confirm its concrete assertions.'}
    } finally {$client.Dispose()}
}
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
    } while($s.layout.matrix.$Axis.position -ne $(if($End -and $s.layout.matrix.$Axis.enabled){[Math]::Max(0,$s.layout.matrix.$Axis.total-$s.layout.matrix.$Axis.page)}else{0}))
    return $s
}
function Move-LayoutList([bool] $End) {
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.matrix.list}
    $direction=if($End){'Right'}else{'Left'};$clock=[Diagnostics.Stopwatch]::StartNew()
    do {
        if($clock.Elapsed.TotalSeconds -ge 5) {throw 'Native list horizontal scrolling did not reach its boundary within five seconds.'}
        $before=$s.layout.matrix.list.horizontal.position
        $destination=if($End){[Math]::Max(0,$s.layout.matrix.list.horizontal.total-$s.layout.matrix.list.horizontal.page)}else{0}
        $target=Resolve-Target $s.layout.matrix.list.target
        $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
        $null=Request 'IO' $target.id "!MouseWheel${direction}:20"
        $s=Wait-State {param($s) $s.layout_ready -and ($s.layout.matrix.list.horizontal.position -eq $destination -or $(if($End){$s.layout.matrix.list.horizontal.position -gt $before}else{$s.layout.matrix.list.horizontal.position -lt $before}))}
    } while($s.layout.matrix.list.horizontal.position -ne $(if($End){[Math]::Max(0,$s.layout.matrix.list.horizontal.total-$s.layout.matrix.list.horizontal.page)}else{0}))
    return $s
}
function Assert-NarrowListOverflow {
    $s=Move-LayoutList $false;$first=$s.layout.matrix.list
    if($first.headers.Count -ne 3 -or !$first.header_strip.visible -or !$first.horizontal.enabled -or $first.horizontal.position -ne 0) {throw 'Narrow detail list does not expose its three actual headers and real horizontal overflow.'}
    $s=Move-LayoutList $true;$last=$s.layout.matrix.list;$v=$last.viewport.bounds
    $left=$last.headers[0].geometry.bounds;$strip=$last.header_strip.bounds
    $expected=[Math]::Max(0,($strip.x2-$strip.x1)-($v.x2-$v.x1))
    if($expected -le 0 -or $last.horizontal.position -ne $expected -or $strip.x2 -ne $v.x2 -or
        $first.headers[0].geometry.bounds.x1-$left.x1 -ne $last.horizontal.position) {throw 'Native list horizontal end does not match actual header overflow or leaves blank overscroll.'}
    $s=Move-LayoutList $true
    if($s.layout.matrix.list.horizontal.position -ne $last.horizontal.position -or
        ($s.layout.matrix.list.header_strip.bounds | ConvertTo-Json -Compress) -cne ($last.header_strip.bounds | ConvertTo-Json -Compress)) {throw 'An additional native right wheel moved the list beyond its exact end.'}
    if($CaptureDialogs) {$s=Capture-Layout $s}
    $s=Move-LayoutList $false;$s=Move-LayoutList $false;$returned=$s.layout.matrix.list
    for($i=0;$i -lt 3;$i++) {
        if($returned.headers[$i].title -cne $first.headers[$i].title -or
            $returned.headers[$i].geometry.bounds.x1 -ne $first.headers[$i].geometry.bounds.x1 -or
            $returned.headers[$i].geometry.bounds.x2 -ne $first.headers[$i].geometry.bounds.x2) {throw 'Native list reverse scrolling did not restore all header origins.'}
    }
    [ordered]@{top=$first;end=$last;returned=$returned} | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath "layout-narrow-list-$($first.target).json") -Encoding utf8NoBOM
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
    $session.SelectPreferences();$nativeWindow=$session.Windows()[0];$window=$nativeWindow.Bounds
    [ordered]@{process_id=$session.Process.Id;handle=$nativeWindow.Handle;title=$nativeWindow.Text} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'preferences-native-window.json') -Encoding utf8NoBOM
    Assert-IsolatedDesktopUia $nativeWindow
    $result.assertions+='UIAReadsExactOwnedPreferencesWindowAndRealButtonsOnItsIsolatedDesktop'
    $height=$window.Bottom-$window.Top
    $session.Resize(1600,$height)
    $s=Wait-State {param($s) $s.layout_ready -and $s.layout.client_width -eq 1600}
    $window=$session.Windows()[0].Bounds;$width=$window.Right-$window.Left
    $initialClientWidth=$s.layout.client_width;$initialClientHeight=$s.layout.client_height
    $ids=@('general','defaultStyles','discord','audio','video','visualTools','interface','colors','commandsBar','hotkeys','backup','automation','advanced','advancedAudio','advancedVideo')
    $counts=@(3,1,2,3,2,3,6,5,0,0,3,3,1,9,6)
    $natural=@{};$records=@();$overflow=0;$shortPages=0;$horizontalOverflow=0
    foreach($size in @('compact','taller','narrow')) {
        if($size -ceq 'narrow') {$session.Resize(520,$height)}
        else {$session.Resize($width, $(if($size -ceq 'compact'){[Math]::Max(1,$height-120)}else{$height+120}))}
        $s=Wait-State {param($s) $s.layout_ready -and $(if($size -ceq 'narrow'){$s.layout.client_width -eq 520 -and $s.layout.client_width -lt ($initialClientWidth-300)}else{$s.layout.client_width -eq $initialClientWidth -and $(if($size -ceq 'compact'){$s.layout.client_height -lt $initialClientHeight}else{$s.layout.client_height -gt $initialClientHeight})})}
        for($tag=0;$tag -lt $ids.Count;$tag++) {
            Click "page:$($ids[$tag])"
            $s=Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq $tag -and $s.layout.tree_tag -eq $tag}
            $s=Move-LayoutPage 'horizontal' $false;$s=Move-LayoutPage 'vertical' $false
            Assert-PageLayout $s $counts[$tag]
            $origin=$s.layout.matrix.content.bounds
            $contentHeight=$origin.y2-$origin.y1
            if($size -ceq 'compact') {$natural[$tag]=$contentHeight}
            elseif($size -ceq 'taller' -and $contentHeight -ne $natural[$tag]) {throw "Page $($ids[$tag]) stretched its natural content height when only the viewport height changed."}
            if($size -ceq 'taller' -and $contentHeight -lt ($s.layout.viewport.bounds.y2-$s.layout.viewport.bounds.y1)) {$shortPages++}
            $top=$s.layout
            $s=Move-LayoutPage 'horizontal' $true;$s=Move-LayoutPage 'vertical' $true
            Assert-PageLayout $s $counts[$tag]
            $m=$s.layout.matrix;$v=$s.layout.viewport.bounds
            if($origin.x1-$m.content.bounds.x1 -ne $m.horizontal.position -or $origin.y1-$m.content.bounds.y1 -ne $m.vertical.position) {throw 'Actual content movement differs from native scroll positions.'}
            $expectedX=[Math]::Max(0,($m.content.bounds.x2-$m.content.bounds.x1)-($v.x2-$v.x1));$expectedY=[Math]::Max(0,($m.content.bounds.y2-$m.content.bounds.y1)-($v.y2-$v.y1))
            if($m.horizontal.position -ne $expectedX -or $m.vertical.position -ne $expectedY -or
                $m.content.bounds.x2 -gt $v.x2 -or $m.content.bounds.y2 -gt $v.y2 -or
                ($expectedX -gt 0 -and $m.content.bounds.x2 -ne $v.x2) -or ($expectedY -gt 0 -and $m.content.bounds.y2 -ne $v.y2)) {throw 'Native end scrolling does not match the independent content boundary or leaves blank overscroll.'}
            if($m.vertical.position -gt 0) {$overflow++}
            $bottom=$s.layout
            if($CaptureDialogs -and $tag -in @(0,9,13)) {$s=Capture-Layout $s}
            $s=Move-LayoutPage 'horizontal' $false;$s=Move-LayoutPage 'vertical' $false
            Assert-PageLayout $s $counts[$tag]
            if($s.layout.matrix.content.bounds.x1 -ne $origin.x1 -or $s.layout.matrix.content.bounds.y1 -ne $origin.y1) {throw 'Native reverse scrolling did not restore the page origin.'}
            if($size -ceq 'narrow' -and $tag -in @(8,9)) {$s=Assert-NarrowListOverflow;$horizontalOverflow++}
            Assert-LayoutOwner $s $baseline
            if($s.fields.apply_enabled) {throw 'Layout-only navigation staged preference changes.'}
            $records+=@{size=$size;page=$ids[$tag];top=$top;bottom=$bottom;returned=$s.layout}
            $records[-1] | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath "layout-$size-$($ids[$tag]).json") -Encoding utf8NoBOM
        }
    }
    if($records.Count -ne 45 -or $overflow -eq 0 -or $shortPages -eq 0 -or $horizontalOverflow -ne 2) {throw "Layout matrix coverage is incomplete: cases=$($records.Count), vertical=$overflow, horizontal=$horizontalOverflow, short=$shortPages."}
    Click 'page:general';$s=Ensure-Target 'findHistory';$history=$s.fields.findHistory
    Text 'findHistory' '7';Click 'historyUp'
    $null=Wait-State {param($s) $s.fields.findHistory -ceq '8'}
    Click 'historyDown';$null=Wait-State {param($s) $s.fields.findHistory -ceq '7'}
    Text 'findHistory' $history
    Click 'page:interface'
    foreach($row in @(@{field='fontSize';up='fontUp';down='fontDown'},@{field='gridFontSize';up='gridFontUp';down='gridFontDown'})) {
        $s=Ensure-Target $row.field;$original=$s.fields.($row.field);$incremented=[string]([int]$original+1)
        Click $row.up;$null=Wait-State {param($s) $s.fields.($row.field) -ceq $incremented}
        Click $row.down;$null=Wait-State {param($s) $s.fields.($row.field) -ceq $original}
    }
    foreach($field in @('fontFace','gridFontFace')) {
        $s=Ensure-Target $field;$original=$s.fields.$field
        Text $field 'Courier New';$null=Wait-State {param($s) $s.fields.$field -ceq 'Courier New'}
        Text $field $original;$null=Wait-State {param($s) $s.fields.$field -ceq $original}
    }
    $s=Wait-State {param($s) $s.layout_ready -and !$s.fields.apply_enabled}
    Assert-LayoutOwner $s $baseline
    $result.assertions+='NarrowHistoryAndFontRowsReceiveRealSpinnerAndTextInputWithoutClipping'
    Click 'page:interface';$s=Ensure-Target 'fontSize';$fontSize=$s.fields.fontSize
    $narrowWidth=$s.layout.client_width
    Text 'fontSize' '0'
    $s=Wait-State {param($s) $s.layout_ready -and $s.fields.validation_visible -and !$s.fields.accept_enabled -and !$s.fields.apply_enabled}
    Assert-PageLayout $s 6
    $validation=$s.layout.matrix.validation;$bounds=$validation.geometry.bounds
    if($s.layout.client_width -ne $narrowWidth -or !$validation.geometry.visible -or
        $validation.text.Length -lt 100 -or $validation.text_renderers.Count -ne 1 -or
        $validation.text_renderers[0].text -cne $validation.text -or
        $bounds.x1 -lt 0 -or $bounds.x2 -gt $s.layout.client_width -or
        $bounds.y1 -lt $s.layout.viewport.bounds.y2 -or $bounds.y2 -gt $s.layout.accept.bounds.y1 -or
        $validation.cached_minimum.height -le 16 -or $validation.cached_minimum.height -gt ($bounds.y2-$bounds.y1)) {throw 'Narrow validation text did not wrap fully between the viewport and reachable footer.'}
    $s.layout | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'layout-narrow-validation.json') -Encoding utf8NoBOM
    if($CaptureDialogs) {$s=Capture-Layout $s}
    Text 'fontSize' $fontSize
    $s=Wait-State {param($s) $s.layout_ready -and !$s.fields.validation_visible -and $s.fields.accept_enabled -and !$s.fields.apply_enabled}
    Assert-LayoutOwner $s $baseline
    $result.assertions+='NarrowValidationWrapsFullErrorWithoutGrowingWindowOrObscuringFooter'
    Click 'cancel';$s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Assert-LayoutOwner $s $baseline
    if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Layout-only navigation changed persistent options.'}
    $records | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'preferences-page-layout-matrix.json') -Encoding utf8NoBOM
    $result.assertions+='NarrowCommandsBarAndHotkeysListsExerciseActualHorizontalOverflowWithExactHeaderBoundsAndReverseScroll'
    $result.assertions+=@('All15Pages47GroupsRetainActualSixPixelInsetsAndReachableFooterAtThreeNativeSizes','NativePageScrollReachesBothEndsAndReturnsContentToOrigin','SameWidthHeightResizePreservesNaturalPageHeights','LayoutNavigationPreservesDocumentHistoryOptionsAndPersistentStore')
    $resolved=Resolve-Target 'open';$null=Request 'IO' $resolved.id '!Exit'
    if($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) {throw 'Layout matrix fixture failed normal bounded shutdown.'}
    $result.normal_exit=$true;$result.status='passed'
}
