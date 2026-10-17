function Timeline-Menu([string] $Item) {
    $null=Export-WaitState { param($s) $s.owner_enabled -and !$s.file_open -and !$s.message_open }
    Export-Click 'videoMenu'
    $null=Export-WaitState { param($s) $s.targets.$Item }
    Export-Click $Item
}
function Timeline-Open([string] $Item,[string] $Name,[switch] $ExpectVideoProperties) {
    Timeline-Menu $Item
    $picker=Export-WaitState { param($s) $s.file_open -and $s.targets.fileName -and $s.targets.fileOpen }
    $fullPath=[IO.Path]::GetFullPath($Name,$outputPath)
    $entry=if($picker.file_directory){[IO.Path]::GetRelativePath($picker.file_directory,$fullPath)}else{$fullPath}
    Export-Type 'fileName' $entry
    Export-Click 'fileOpen'
    return Export-WaitState { param($s) !$s.file_open -and ($s.owner_enabled -or $s.message_open -or ($ExpectVideoProperties -and $s.choice_open)) }
}
function Timeline-Save([string] $Item,[string] $Name) {
    Timeline-Menu $Item
    $picker=Export-WaitState { param($s) $s.file_open -and $s.targets.fileSave }
    $fullPath=[IO.Path]::GetFullPath($Name,$outputPath)
    $entry=if($picker.file_directory){[IO.Path]::GetRelativePath($picker.file_directory,$fullPath)}else{$fullPath}
    Export-Type 'fileName' $entry
    Export-Click 'fileSave'
    return Export-WaitState { param($s) !$s.file_open -and $s.owner_enabled }
}
function Timeline-Owner($State) {
    if($State.revision -ne $script:timelineBaseline.revision -or $State.modified -ne $script:timelineBaseline.modified -or
        $State.can_undo -ne $script:timelineBaseline.can_undo -or $State.can_redo -ne $script:timelineBaseline.can_redo -or
        ($State.selected_rows -join ',') -cne ($script:timelineBaseline.selected_rows -join ',')) { throw 'Timeline files changed subtitle history or selection.' }
    foreach($name in @('info','styles','events','ids')) {
        if(($State.$name | ConvertTo-Json -Depth 8 -Compress) -cne ($script:timelineBaseline.$name | ConvertTo-Json -Depth 8 -Compress)) {throw "Timeline files changed subtitle $name."}
    }
}
function Timeline-Scenario {
    $result.visual_artifacts=@()
    $beforeMenu=Export-WaitState { param($s) $s.owner_enabled -and $s.targets.videoMenu }
    $beforeMenu | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath (Join-Path $outputPath 'initial-before-video-menu.json') -Encoding utf8NoBOM
    Export-Click 'videoMenu'
    $script:timelineBaseline=Export-WaitState { param($s) $s.targets.timecodeOpen -and $s.timeline_menu.'timecode/open' }
    $script:timelineBaseline | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath (Join-Path $outputPath 'initial-open-video-menu.json') -Encoding utf8NoBOM
    $initialOwner=$beforeMenu.PSObject.Copy()
    if($script:timelineBaseline.timeline_menu.'timecode/save' -or $script:timelineBaseline.timeline_menu.'timecode/close' -or
        !$script:timelineBaseline.timeline_menu.'keyframe/open' -or $script:timelineBaseline.timeline_menu.'keyframe/save' -or $script:timelineBaseline.timeline_menu.'keyframe/close') { throw 'Initial no-video timeline menu enablement mismatch.' }
    $openedMenu=$script:timelineBaseline
    $script:timelineBaseline=$initialOwner
    Timeline-Owner $openedMenu
    Export-Capture 'timecodeOpen' 'Initial no-video timeline menu enablement'
    Export-Click 'timecodeOpen'
    $null=Export-WaitState { param($s) $s.file_open -and $s.targets.fileCancel }
    Export-Capture 'fileCancel' 'Timecodes stock Open dialog'
    Export-Click 'fileCancel'
    $cancelled=Export-WaitState { param($s) !$s.file_open }
    if($cancelled.timing_revision -ne 0 -or $cancelled.timeline_loaded) { throw 'Open Cancel installed a timeline.' }
    $null=Timeline-Open 'timecodeOpen' 'timeline-input.txt'
    $loaded=Export-WaitState { param($s) $s.timeline_loaded -and $s.timecodes_file -and $s.timeline_menu.'timecode/close' }
    if($loaded.video_loaded -or ($loaded.timeline_sample -join ',') -cne '0,30,90,150,240,270,330,390') { throw 'External timecodes did not become effective without video.' }
    Export-Click 'frameMode'
    Export-Click 'startDraft';Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:4'
    $draft=Export-WaitState { param($s) $s.draft -and $s.start_text -ceq '4' -and $s.draft_range.Count -eq 2 }
    $videoPath=Join-Path $repo 'tests/fixtures/media-seek/vfr-opus.mkv'
    $null=Timeline-Open 'videoOpen' $videoPath -ExpectVideoProperties
    $resolution=Export-WaitState {param($s) $s.choice_open -and $s.targets.choices -and $s.targets.choiceAccept }
    if($resolution.owner_enabled -or $resolution.choice_title -cne 'LayoutRes not set' -or ($resolution.choice_items -join "`n") -cne "Set to video resolution`nNot now" -or $resolution.choice_selected -ne 0) {throw 'Timeline video open did not expose the expected modal LayoutRes choice.'}
    Timeline-Owner $resolution
    Export-Click 'choices';Export-Key 'choices' '!KeyPress:End'
    $null=Export-WaitState {param($s) $s.choice_open -and $s.choice_selected -eq 1 }
    Export-Capture 'choiceAccept' 'Timeline video LayoutRes native Not now selection'
    Export-Click 'choiceAccept'
    $matrix=Export-WaitState {param($s) !$s.choice_open -and $s.owner_enabled -and $s.modified -and $s.can_undo }
    $script:timelineBaseline=$initialOwner.PSObject.Copy()
    $script:timelineBaseline.info=@($initialOwner.info)+@('YCbCr Matrix: TV.601')
    $script:timelineBaseline.revision=$initialOwner.revision+1
    $script:timelineBaseline.modified=$true;$script:timelineBaseline.can_undo=$true;$script:timelineBaseline.can_redo=$false
    Timeline-Owner $matrix
    $matrix | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath (Join-Path $outputPath 'video-property-matrix-only.json') -Encoding utf8NoBOM
    $video=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and !$s.timecodes_file }
    if(($video.draft_range -join ',') -cne ($draft.draft_range -join ',') -or ($video.timeline_sample -join ',') -cne '0,20,80,120,200,220,280,320') { throw 'Successful video open did not clear old override or preserve the millisecond timing draft.' }
    Timeline-Owner $video
    $generation=$video.video_generation
    $providerKeys=@($video.keyframes)
    $null=Timeline-Open 'timecodeOpen' 'timeline-input.txt'
    $override=Export-WaitState { param($s) $s.timecodes_file -and !$s.video_opening -and ($s.timeline_sample -join ',') -ceq '0,30,90,150,240,270,330,390' }
    if($override.video_generation -ne $generation -or ($override.draft_range -join ',') -cne ($draft.draft_range -join ',')) { throw 'Timeline override replaced media or reinterpreted the draft.' }
    $null=Export-Open
    $export=Export-WaitState { param($s) $s.export_open -and $s.controls.variable.enabled }
    if(!$export.controls.variable.selected -or $export.controls.input.text -cne '20.192') { throw 'Export did not distinguish raw video input FPS from effective VFR output.' }
    Export-Click 'cancel';$null=Export-Closed
    $null=Timeline-Open 'keyframeOpen' 'keyframes-input.txt'
    $keys=Export-WaitState { param($s) $s.keyframes_file -and $s.timeline_menu.'keyframe/close' }
    if($keys.keyframes.Count -ne 6 -or $keys.keyframes[1] -ne 2 -or $keys.keyframes[-1] -ne 63 -or
        $keys.audio_keyframes.Count -ne 6 -or $keys.audio_keyframes[1] -ne 90 -or $keys.audio_keyframes[-1] -ne 3750) { throw 'External keyframes or effective-timecode audio markers were not published.' }
    Export-Click 'videoMenu';$null=Export-WaitState { param($s) $s.targets.timecodeClose }
    Export-Capture 'timecodeClose' 'Video menu with both external files active'
    Export-Key 'timecodeClose' '!KeyPress:ESC'
    $null=Timeline-Save 'timecodeSave' 'timeline-saved.txt'
    $savedLines=[IO.File]::ReadAllLines((Join-Path $outputPath 'timeline-saved.txt'))
    if(!$savedLines[0].Contains('timecode format v2') -or [double]$savedLines[2] -ne 30 -or [double]$savedLines[8] -ne 390) { throw 'Saved timecodes critical header/timestamps mismatch.' }
    $null=Timeline-Save 'keyframeSave' 'keyframes-saved.txt'
    $keyLines=[IO.File]::ReadAllLines((Join-Path $outputPath 'keyframes-saved.txt'))
    if($keyLines[0] -cne '# keyframe format v1' -or $keyLines[3] -cne '2' -or $keyLines[-1] -cne '63') { throw 'Saved keyframe format or representative values mismatch.' }
    foreach($case in @(@('timecodeOpen','invalid-timecodes.txt','Failed to parse timecodes file:'),@('keyframeOpen','invalid-keyframes.txt','Failed to parse keyframes file:'))) {
        $before=Export-WaitState { param($s) !$s.message_open -and !$s.file_open }
        $null=Timeline-Open $case[0] $case[1]
        $error=Export-WaitState { param($s) $s.message_open -and $s.targets.message_ok }
        if(!$error.message_text.StartsWith($case[2]) -or $error.timing_revision -ne $before.timing_revision -or
            $error.timecodes_file -cne $before.timecodes_file -or $error.keyframes_file -cne $before.keyframes_file) { throw 'Failed parse replaced an accepted timeline or lost its error route.' }
        Export-Click 'message_ok';$null=Export-WaitState { param($s) !$s.message_open }
    }
    Timeline-Menu 'timecodeClose'
    $restored=Export-WaitState { param($s) !$s.timecodes_file -and !$s.timeline_menu.'timecode/close' }
    if(($restored.timeline_sample -join ',') -cne '0,20,80,120,200,220,280,320') { throw 'Timecode Close failed to restore provider timecodes.' }
    Timeline-Menu 'keyframeClose'
    $restoredKeys=Export-WaitState { param($s) !$s.keyframes_file -and !$s.timeline_menu.'keyframe/close' }
    if(($restoredKeys.keyframes -join ',') -cne ($providerKeys -join ',')) { throw 'Keyframe Close failed to restore provider keyframes.' }
    $null=Timeline-Open 'timecodeOpen' 'timeline-input.txt'
    $null=Timeline-Open 'keyframeOpen' 'keyframes-input.txt'
    Timeline-Menu 'videoClose'
    $closed=Export-WaitState { param($s) !$s.video_loaded -and $s.timeline_loaded -and $s.timecodes_file -and $s.keyframes_file }
    if(($closed.timeline_sample -join ',') -cne '0,30,90,150,240,270,330,390' -or !$closed.timeline_menu.'timecode/save' -or !$closed.timeline_menu.'keyframe/save') { throw 'Video Close discarded effective external files or disabled their Save commands.' }
    Timeline-Menu 'timecodeClose';Timeline-Menu 'keyframeClose'
    $empty=Export-WaitState { param($s) !$s.timeline_loaded -and !$s.timecodes_file -and !$s.keyframes_file }
    if($empty.keyframes.Count -or $empty.timeline_menu.'timecode/save' -or $empty.timeline_menu.'keyframe/save') { throw 'Closing external files without provider did not clear them.' }
    Export-Click 'startDraft';Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:0:00:04.00'
    $final=Export-WaitState { param($s) $s.start_text -ceq '0:00:04.00' }
    Timeline-Owner $final
    Export-Key 'startDraft' '!KeyPress:Ctrl+Z'
    $restored=Export-WaitState {param($s) $s.revision -eq ($initialOwner.revision+2) -and !$s.modified -and !$s.can_undo }
    $script:timelineBaseline=$initialOwner.PSObject.Copy()
    $script:timelineBaseline.revision=$initialOwner.revision+2;$script:timelineBaseline.can_redo=$true
    Timeline-Owner $restored
    $restored | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath (Join-Path $outputPath 'final-metadata-undo-restores-owner.json') -Encoding utf8NoBOM
    Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:0:00:03.50'
    $pendingExit=Export-WaitState {param($s) $s.draft -and $s.start_text -ceq '0:00:03.50' -and ($s.draft_range -join ',') -ceq '3500,5000' }
    Timeline-Owner $pendingExit
    $pendingExit | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath (Join-Path $outputPath 'pending-timing-owner-before-exit.json') -Encoding utf8NoBOM
    $result.assertions+='InitialNativeVideoMenuOpenRefreshesExactTimelineEnablement'
    $result.assertions+='NativeLayoutResNotNowMatrixOnlyTransactionAndFinalUndoWithTimelineOwnerPreservation'
    [ordered]@{timecode_header=$savedLines[0];selected_times=@($savedLines[2],$savedLines[8]);keyframe_header=$keyLines[0];selected_keyframes=@($keyLines[3],$keyLines[-1]);preserved_draft=$draft.draft_range;video_generation=$generation} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $outputPath 'timeline-critical-results.json') -Encoding utf8
    $result.assertions+='Native no-video Open/Cancel, frame draft rebasing across media/timeline changes, raw video FPS versus effective Export VFR, keyframe override and stock dialogs'
    $result.assertions+='Critical saved timecode/keyframe fields, rejected parse preserving accepted state, provider fallback restoration and external timelines retained after Video Close'
}
