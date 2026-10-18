if ($AudioDisplay) {
    $generator=Get-Content -LiteralPath 'tests/smoke/gacui_audio_playback_preferences_http_scenario.ps1' -Raw
    $generator=$generator.Substring(0,$generator.IndexOf('function AudioPlayback-Page')).Replace('if ($AudioPlayback)', 'if ($AudioDisplay)')
    Invoke-Expression $generator
    $map=Get-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Raw | ConvertFrom-Json -AsHashtable
    if (!$map.ContainsKey('Default')) {$map.Default=@{}}
    $map.Default['gacui/audio/zoom-in']=@('Ctrl-Shift-F7')
    $map.Default['gacui/audio/zoom-out']=@('Ctrl-Shift-F6')
    $map.Default['gacui/audio/pan-right']=@('Ctrl-Shift-F5')
    $map.Default['gacui/audio/pan-left']=@('Ctrl-Shift-F4')
    $map | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $header=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'})
    $script:audioDisplayEvents=@(
        'Dialogue: 0,0:00:00.20,0:00:01.40,Default,Actor,0,0,0,,Before Ω😀',
        'Comment: 0,0:00:00.70,0:00:02.30,Default,Actor,0,0,0,,Comment before',
        'Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Active overlap Ω😀',
        'Comment: 0,0:00:03.20,0:00:05.60,Default,Actor,0,0,0,,Comment after',
        'Dialogue: 0,0:00:03.50,0:00:06.00,Default,Actor,0,0,0,,After overlap',
        'Dialogue: 0,0:00:06.20,0:00:07.80,Default,Actor,0,0,0,,Distant tail')
    [IO.File]::WriteAllLines((Join-Path $outputPath 'input.ass'),@($header)+$script:audioDisplayEvents,[Text.UTF8Encoding]::new($false))
}
function AudioDisplay-Page {
    $null=Open-Preferences; Click 'page:audio'
    return Wait-State {param($s) $s.open -and $s.layout_ready -and $s.targets.audioLineBoundariesThickness -and $s.targets.audioCursorTime}
}
function AudioDisplay-Edit([bool]$Lock,[int]$Thickness,[int]$Mode,[bool]$Comments,[bool]$Cursor) {
    Text 'audioLineBoundariesThickness' ([string]$Thickness)
    Media-Choice 'audioInactiveLinesDisplayMode' $Mode
    foreach($pair in @(@('audioLockScrollOnCursor',$Lock),@('audioInactiveComments',$Comments),@('audioCursorTime',$Cursor))) {
        $s=Wait-State {param($s) $s.open}
        if((@($s.previews | Where-Object name -ceq $pair[0])[0].value -ceq 'true') -ne $pair[1]) {Click $pair[0]}
    }
    return AudioPlayback-Barrier
}
function AudioDisplay-Options($s,[bool]$Lock,[int]$Thickness,[int]$Mode,[bool]$Comments,[bool]$Cursor,[switch]$Disk) {
    $a=$s.audio_display
    if($a.lock -ne $Lock -or $a.thickness -ne $Thickness -or $a.mode -ne $Mode -or $a.comments -ne $Comments -or $a.cursor_time -ne $Cursor) {throw 'AudioDisplay active values differ from expected literals.'}
    if($Disk) {
        $c=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
        if($c.Audio['Lock Scroll on Cursor'] -ne $Lock -or $c.Audio['Line Boundaries Thickness'] -ne $Thickness -or $c.Audio['Inactive Lines Display Mode'] -ne $Mode -or $c.Audio.Display.Draw['Inactive Comments'] -ne $Comments -or $c.Audio.Display.Draw['Cursor Time'] -ne $Cursor) {throw 'AudioDisplay persisted values differ from expected literals.'}
    }
}
function AudioDisplay-Apply([bool]$Lock,[int]$Thickness,[int]$Mode,[bool]$Comments,[bool]$Cursor) {
    $null=AudioDisplay-Page; $null=AudioDisplay-Edit $Lock $Thickness $Mode $Comments $Cursor
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    AudioDisplay-Options $s $Lock $Thickness $Mode $Comments $Cursor -Disk
    Click 'cancel';return Wait-State {param($s) !$s.open}
}
function AudioDisplay-Contexts([string]$Expected,[string]$Id) {
    $s=Wait-State {param($s) (ConvertTo-Json -InputObject @($s.audio_display.contexts) -Depth 8 -Compress) -ceq $Expected}
    Preferences-Evidence $Id $s;return $s
}
function AudioDisplay-Frame([int]$Thickness,[string]$Id,[int]$Kind) {
    $s=Wait-State {param($s) $s.audio_display.frame -and $s.audio_display.frame.kind -eq $Kind -and @($s.audio_display.frame.markers | Where-Object {!$_.dotted}).Count -ge 2 -and $s.audio_display.frame.styles.Count -gt 1 -and !$s.audio_display.frame.pending -and $s.audio_display.frame.tiles -gt 0 -and $s.audio_display.frame.drawn -eq $s.audio_display.frame.revision}
    $expected=[Math]::Max(1,[Math]::Round($Thickness*$s.audio_display.frame.scale))
    if(@($s.audio_display.frame.markers | Where-Object {!$_.dotted -and $_.width -ne $expected}).Count) {throw 'Actual Skia boundary width differs from logical thickness times device scale.'}
    $sum=($s.audio_display.frame.styles | Measure-Object width -Sum).Sum
    if([Math]::Abs($sum-$s.audio_display.frame.width) -gt 0.1 -or @($s.audio_display.frame.styles | Where-Object {$_.width -le 0}).Count) {throw 'Actual Skia overlap style partition does not cover the frame exactly.'}
    $s=CommandsBar-Capture $Id 'body'
    $rawName='audio-display-'+$s.captureDone+'.rgba'
    $pixels=[IO.File]::ReadAllBytes((Join-Path $outputPath $rawName));$f=$s.audio_display.frame
    if($pixels.Length -ne [int64]$f.surface_width*$f.surface_height*4) {throw 'Actual Skia RGBA capture dimensions differ.'}
    $verified=0;$measurements=@()
    foreach($marker in ($f.markers | Where-Object {!$_.dotted})) {
        $x=[int][Math]::Floor($marker.x+$f.x);$y=[int]($f.y+$f.height*0.23)
        if($x -lt ($expected+3) -or $x -ge ($f.surface_width-$expected-3)) {continue}
        if(@($f.markers | Where-Object {$_.x -ne $marker.x -and [Math]::Abs($_.x-$marker.x) -lt ($expected+3)}).Count) {continue}
        if($f.cursor -and [Math]::Abs($f.cursor.x-$marker.x) -lt ($expected+3)) {continue}
        $matches=0
        for($px=$x-$expected-2;$px -le $x+$expected+2;$px++) {
            $offset=($y*$f.surface_width+$px)*4;$ok=$true
            for($ch=0;$ch -lt 3;$ch++) {if([Math]::Abs([int]$pixels[$offset+$ch]-[int](($marker.color -shr ((2-$ch)*8)) -band 255)) -gt 2) {$ok=$false}}
            if($ok) {$matches++}
        }
        if($matches -lt [Math]::Max(1,$expected-1) -or $matches -gt ($expected+1)) {throw 'Actual Skia marker pixel width differs from its frame stroke width.'}
        $verified++;$measurements+=@{x=$marker.x;stroke_width=$marker.width;matching_pixels=$matches}
    }
    if($verified -eq 0) {throw 'No isolated visible actual boundary marker was measured in Skia pixels.'}
    [ordered]@{image=$rawName;width=$f.surface_width;height=$f.surface_height;markers=$measurements} | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath ($Id+'-pixels.json')) -Encoding utf8NoBOM
    Preferences-Evidence $Id $s;return $s
}
function AudioDisplay-ViewportKey([string]$Action) {
    $keys=@{In='F7';Out='F6';Right='F5';Left='F4'}
    $s=Wait-State {param($s) !$s.open -and $s.commands_ready};$before=$s.audio_display.native_viewport.sequence;$inputStart=[int64]$s.audio_display.start;$inputEnd=[int64]$s.audio_display.end;$wasPlaying=[bool]$s.audio_playback.playing
    Key 'body' ('Ctrl+Shift+'+$keys[$Action])
    $s=Wait-State {param($s) $s.audio_display.native_viewport.sequence -eq ($before+1) -and $s.audio_display.native_viewport.chord -ceq ('Ctrl-Shift-'+$keys[$Action])}
    $v=$s.audio_display.native_viewport;$span=$inputEnd-$inputStart; $s.audio_display | Add-Member -NotePropertyName input_viewport -NotePropertyValue @($inputStart,$inputEnd) -Force
    if($Action -in @('In','Out')) {
        $expectedSpan=[Math]::Min(8000,[Math]::Max(1,[int64]($span*$(if($Action -ceq 'In'){0.5}else{2.0}))))
        if(($v.after_end-$v.after_start) -ne $expectedSpan) {throw 'Native audio zoom dispatcher did not apply exact 0.5/2 factor with source clipping.'}
    } elseif (!$wasPlaying) {
        $expected=[Math]::Clamp([int64]($inputStart+$(if($Action -ceq 'Right'){1}else{-1})*[Math]::Floor($span/2)),[int64]0,[int64](8000-$span))
        if($v.after_start -ne $expected -or ($v.after_end-$v.after_start) -ne $span) {throw 'Native audio pan dispatcher did not move exactly half the viewport with source clipping.'}
    }
    Preferences-Evidence ('AudioDisplayNativeViewport'+$Action+$v.sequence) $s
    return $s
}
function AudioDisplay-Move([double]$Fraction) {
    $t=Resolve-Target 'audioDisplay';$b=$t.target.bounds
    $x=[int]($b.x1+($b.x2-$b.x1)*$Fraction);$y=[int]($b.y1+($b.y2-$b.y1)*0.6)
    $null=Request 'IO' $t.id "!MouseMove:$x,$y"
    return Wait-State {param($s) $s.audio_display.frame.cursor -and !$s.audio_display.frame.cursor.playback}
}
function AudioDisplay-Load {
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass');Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 6}
    $s=AudioPlayback-OpenMedia 'audioMenu' 'audioOpen' 'audio.wav'
    if($s.audio_playback.rate -ne 48000 -or $s.audio_playback.samples -ne 384000 -or !$s.audio_playback.provider) {throw 'AudioDisplay real WAV metadata mismatch.'}
    Click 'gridRow2';$null=Wait-State {param($s) $s.active -eq 2 -and ($s.grid.selected -join ',') -ceq '2'}
}
function Run-AudioDisplay {
    $result.screenshots=@()
    $s=Wait-State {param($s) !$s.open -and $s.commands_ready -and $s.geometry_ready}
    $initial=$s.audio_display
    $before=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $null=AudioDisplay-Page
    foreach($name in @('audioLockScrollOnCursor','audioLineBoundariesThickness','audioInactiveLinesDisplayMode','audioInactiveComments','audioCursorTime')) {$s=Wait-State {param($s) $s.open};if(!@($s.previews | Where-Object name -ceq $name)[0].enabled) {throw 'AudioDisplay native preference control is disabled.'}}
    $null=AudioDisplay-Edit (!$initial.lock) 5 0 (!$initial.comments) (!$initial.cursor_time)
    $s=Wait-State {param($s) $s.open};AudioDisplay-Options $s $initial.lock $initial.thickness $initial.mode $initial.comments $initial.cursor_time
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    AudioDisplay-Options $s $initial.lock $initial.thickness $initial.mode $initial.comments $initial.cursor_time
    if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $before) {throw 'AudioDisplay Cancel changed config bytes.'}
    Preferences-Evidence 'AudioDisplayCancelDiscardsFivePendingValuesAndPreservesConfigBytes' $s
    $null=AudioDisplay-Page;$null=AudioDisplay-Edit $false 5 0 $true $false;Click 'apply'
    $s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled};AudioDisplay-Options $s $false 5 0 $true $false -Disk
    $after=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $diff=Preferences-ConfigDiff $before $after
    $allowed=@('/Audio/Lock Scroll on Cursor','/Audio/Line Boundaries Thickness','/Audio/Inactive Lines Display Mode','/Audio/Display/Draw/Inactive Comments','/Audio/Display/Draw/Cursor Time')
    if(@($diff | Where-Object {$_.path -cnotin $allowed}).Count -or $diff.Count -ne 5) {throw 'AudioDisplay Apply changed unrelated option keys.'}
    $diff | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'audio-display-apply-diff.json') -Encoding utf8NoBOM
    $s=CommandsBar-Capture 'AudioDisplayNativeAudioPreferencesEditableControls' 'audioLineBoundariesThickness'
    Preferences-Evidence 'AudioDisplayNativeAudioPreferencesEditableControls' $s
    Preferences-Evidence 'AudioDisplayApplyCommitsFiveValuesWithoutClosingAndOnlyFiveKeyScope' $s
    $null=AudioDisplay-Edit $false 3 2 $false $true;Click 'accept';$s=Wait-State {param($s) !$s.open}
    AudioDisplay-Options $s $false 3 2 $false $true -Disk
    $s=CommandsBar-Restart 'audio-display-edited';AudioDisplay-Options $s $false 3 2 $false $true -Disk
    Preferences-Evidence 'AudioDisplayOkFiveValuesSurviveFreshProcessRestart' $s
    AudioDisplay-Load
    $null=AudioDisplay-Apply $false 3 0 $false $true
    $null=AudioDisplay-Contexts '[]' 'AudioDisplayModeNoneOmitsAllInactiveUnselectedRanges'
    $null=AudioDisplay-Apply $false 3 1 $false $true
    $null=AudioDisplay-Contexts '[[200,1400,false]]' 'AudioDisplayModePreviousSkipsCommentBeforeActive'
    $null=AudioDisplay-Apply $false 3 2 $false $true
    $null=AudioDisplay-Contexts '[[200,1400,false],[3500,6000,false]]' 'AudioDisplayModePreviousNextSkipsCommentsAroundActive'
    $null=AudioDisplay-Apply $false 3 3 $false $true
    $null=AudioDisplay-Contexts '[[200,1400,false],[3500,6000,false],[6200,7800,false]]' 'AudioDisplayModeAllIncludesDistantNonCommentRange'
    $null=AudioDisplay-Apply $false 3 3 $true $true
    $null=AudioDisplay-Contexts '[[200,1400,false],[700,2300,false],[3200,5600,false],[3500,6000,false],[6200,7800,false]]' 'AudioDisplayCommentsToggleIncludesBothOverlappingComments'
    $null=AudioDisplay-Apply $false 3 2 $true $true
    $null=AudioDisplay-Contexts '[[700,2300,false],[3200,5600,false]]' 'AudioDisplayPreviousNextIncludesNearestCommentRowsWhenEnabled'
    Click 'gridRow4';$null=Wait-State {param($s) $s.active -eq 4}
    $null=AudioDisplay-Contexts '[[3200,5600,false],[6200,7800,false]]' 'AudioDisplayPreviousNextRecomputesAfterActiveRowChange'
    Click 'gridRow2';$null=Wait-State {param($s) $s.active -eq 2}
    $null=AudioDisplay-Apply $false 3 0 $false $true
    Native-Click 'gridRow4' 'Left' 'ctrl';$null=Wait-State {param($s) $s.active -eq 4 -and ($s.grid.selected -join ',') -ceq '2,4'}
    $null=AudioDisplay-Contexts '[[1000,4000,true]]' 'AudioDisplaySelectedRangeRemainsVisibleInNoneMode'
    Text 'start' '0:00:03.10';Text 'end' '0:00:06.40'
    $s=Wait-State {param($s) $s.draft -and ($s.audio_display.range -join ',') -ceq '3100,6400'}
    if(($s.event_times[4] -join ',') -cne '3500,6000') {throw 'AudioDisplay timing draft committed document unexpectedly.'}
    Preferences-Evidence 'AudioDisplayMultiSelectActiveTimingDraftUpdatesPrimaryWithoutCommitting' $s
    $null=AudioDisplay-Contexts '[[3100,6400,true]]' 'AudioDisplayMultiSelectTimingDraftUpdatesSelectedContext'
    $s=Wait-State {param($s) $s.audio_display.frame -and !$s.audio_display.frame.pending -and $s.audio_display.frame.tiles -gt 0 -and $s.audio_display.frame.drawn -eq $s.audio_display.frame.revision -and @($s.audio_display.frame.markers | Where-Object {!$_.dotted}).Count -eq 4}
    $selectedWidth=[Math]::Max(1,[Math]::Round(3*$s.audio_display.frame.scale))
    if(@($s.audio_display.frame.markers | Where-Object {!$_.dotted -and $_.width -ne $selectedWidth}).Count) {throw 'Actual selected and primary timing draft markers do not share the applied thickness.'}
    $s=CommandsBar-Capture 'AudioDisplaySelectedAndPrimaryDraftBoundaryWidths' 'body'
    Preferences-Evidence 'AudioDisplaySelectedAndPrimaryDraftBoundaryWidths' $s
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}
    Click 'gridRow2';$null=Wait-State {param($s) $s.active -eq 2}
    Text 'body' 'Audio display staged Ω😀 終'
    $s=Wait-State {param($s) !$s.draft -and $s.owner_fields.body -ceq 'Audio display staged Ω😀 終' -and $s.events[2].EndsWith(',,Audio display staged Ω😀 終')}
    $singleCommitted=$s.events -join "`n"
    Text 'start' '0:00:00.90';Text 'end' '0:00:04.10';Text 'actor' 'Cursor actor Ω😀'
    $s=Wait-State {param($s) $s.draft -and ($s.audio_display.range -join ',') -ceq '900,4100' -and $s.owner_fields.body -ceq 'Audio display staged Ω😀 終' -and $s.owner_fields.actor -ceq 'Cursor actor Ω😀'}
    if(($s.events -join "`n") -cne $singleCommitted -or ($s.event_times[2] -join ',') -cne '1000,4000') {throw 'AudioDisplay active draft unexpectedly committed.'}
    Preferences-Evidence 'AudioDisplaySingleActiveTimingDraftChangesPrimaryOnly' $s
    $singleDraft=Srt-Snapshot $s
    $null=AudioDisplay-Apply $false 3 3 $true $true
    $s=Wait-State {param($s) !$s.open};Srt-Unchanged $s $singleDraft
    Preferences-Evidence 'AudioDisplayApplyPreservesCompleteUnicodeMetadataAndTimingDraft' $s
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft -and $s.owner_fields.actor -ceq 'Actor' -and $s.owner_fields.body -ceq 'Audio display staged Ω😀 終' -and ($s.audio_display.range -join ',') -ceq '1000,4000'}
    if(($s.events -join "`n") -cne $singleCommitted) {throw 'Explicit draft cleanup changed complete committed events.'}
    Preferences-Evidence 'AudioDisplayExplicitDraftCleanupKeepsCompleteCommittedEvents' $s
    Click 'audioFit';$null=Wait-State {param($s) $s.audio_display.frame}
    $s=Wait-State {param($s) $s.audio_display.frame};if($s.audio_display.frame.kind -eq 1) {Click 'audioSpectrum';$null=Wait-State {param($s) $s.audio_display.frame.kind -eq 0}}
    foreach($kind in @('Waveform','Spectrum')) {
        $expectedKind=$(if($kind -ceq 'Waveform'){0}else{1})
        if($kind -ceq 'Spectrum') {Click 'audioSpectrum';$null=Wait-State {param($s) $s.audio_display.frame.kind -eq 1}}
        foreach($zoom in @('Fit','In','Out')) {
            if($zoom -ceq 'In') {$null=AudioDisplay-ViewportKey 'In'} elseif($zoom -ceq 'Out') {$null=AudioDisplay-ViewportKey 'Out';$null=AudioDisplay-ViewportKey 'Out'}
            $null=AudioDisplay-Frame 3 ('AudioDisplayActual'+$kind+'BoundaryWidthsAndOverlapPartition'+$zoom) $expectedKind
        }
    }
    $null=AudioDisplay-Apply $false 5 3 $true $true
    $null=AudioDisplay-Frame 5 'AudioDisplayAppliedThicknessFiveRebuildsActualSkiaFrame' 1
    $s=AudioDisplay-Move 0.37
    $ms=[int]$s.audio_display.frame.cursor.time; $ms=[int]([Math]::Floor(($ms+5)/10)*10)
    $expected='{0}:{1:00}:{2:00}.{3:00}' -f ([int][Math]::Floor($ms/3600000)),([int][Math]::Floor($ms/60000)%60),([int][Math]::Floor($ms/1000)%60),([int][Math]::Floor(($ms%1000)/10))
    if($s.audio_display.frame.cursor.label -cne $expected) {throw 'AudioDisplay mouse cursor actual label does not match ASS time.'}
    $s=CommandsBar-Capture 'AudioDisplayMouseCursorLabelMatchesActualTime' 'body';Preferences-Evidence 'AudioDisplayMouseCursorLabelMatchesActualTime' $s
    $null=AudioDisplay-Apply $false 5 3 $true $false
    $s=AudioDisplay-Move 0.43
    if($s.audio_display.frame.cursor.label -cne '') {throw 'AudioDisplay disabled cursor time still has label.'}
    Preferences-Evidence 'AudioDisplayCursorTimeDisabledHidesLabelButRetainsMouseCursor' $s
    $t=Resolve-Target 'body';$null=Request 'IO' $t.id "!MouseMove:$($t.target.center[0]),$($t.target.center[1])"
    $s=Wait-State {param($s) $null -eq $s.audio_display.frame.cursor};Preferences-Evidence 'AudioDisplayMouseLeaveRemovesCursorAndLabel' $s
    foreach($lock in @($false,$true)) {
        $null=AudioDisplay-Apply $lock 5 3 $true $true
        Click 'audioFit';$null=AudioDisplay-ViewportKey 'In';$null=AudioDisplay-ViewportKey 'In';Click 'audioPlay'
        $s=Wait-State {param($s) $s.audio_playback.playing -and $s.audio_display.frame.cursor.playback}
        if($s.audio_display.frame.cursor.label -cne '') {throw 'Playback cursor displays mouse time label.'}
        $null=AudioDisplay-ViewportKey 'Right';$s=AudioDisplay-ViewportKey 'Right'
        $v=$s.audio_display.native_viewport;$manual=$v.after_start;$id=$v.id;$sample=$v.current
        if($manual -eq $s.audio_display.input_viewport[0]) {throw 'Playback pan fixture hit source clipping without a real manual viewport change.'}
        if($lock) {
            $s=Wait-State {param($s) $s.audio_playback.id -eq $id -and $s.audio_playback.playing -and $s.audio_playback.current -gt $sample -and $s.audio_display.start -ne $manual}
            $time=$s.audio_playback.current*1000.0/$s.audio_playback.rate;$span=$s.audio_display.end-$s.audio_display.start
            if($time -lt $s.audio_display.start-50 -or $time -gt $s.audio_display.end+50) {throw 'Locked playback cursor remains outside visible viewport.'}
            Preferences-Evidence 'AudioDisplayLockedPlaybackRestoresViewportAfterManualPan' $s
        } else {
            $s=Wait-State {param($s) $s.audio_playback.id -eq $id -and $s.audio_playback.playing -and $s.audio_playback.current -gt ($sample+4800)}
            if($s.audio_display.start -ne $manual) {throw 'Unlocked playback undid manual pan.'}
            Preferences-Evidence 'AudioDisplayUnlockedPlaybackRetainsManualPanAcrossRealTicks' $s
        }
        Click 'audioStop';$null=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting -and !$s.audio_playback.stopping}
    }
    $null=AudioDisplay-Page;$null=AudioDisplay-Edit $true 4 1 $true $false
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm}
    if(@($s.previews | Where-Object name -ceq 'audioLineBoundariesThickness')[0].value -cne '4') {throw 'Restore No discarded pending thickness.'}
    Preferences-Evidence 'AudioDisplayRestoreNoRetainsPendingFiveValues' $s
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes';$s=Wait-State {param($s) !$s.confirm -and !$s.fields.apply_enabled}
    AudioDisplay-Options $s $false 2 3 $false $true -Disk
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $s=CommandsBar-Restart 'audio-display-restored';AudioDisplay-Options $s $false 2 3 $false $true -Disk
    Preferences-Evidence 'AudioDisplayConfirmedRestoreDefaultsSurviveCancelAndFreshRestart' $s
    CommandsBar-Finish;$result.status='passed';$result.normal_exit=$true
}
