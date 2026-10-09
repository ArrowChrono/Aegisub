function Links-ChooseFile([string] $Name,[bool] $Save) {
    $picker=Export-WaitState { param($s) $s.file_open -and $s.targets.fileName -and $(if($Save){$s.targets.fileSave}else{$s.targets.fileOpen}) }
    $path=[IO.Path]::GetFullPath($Name,$outputPath)
    $entry=if($picker.file_directory){[IO.Path]::GetRelativePath($picker.file_directory,$path)}else{$path}
    Export-Type 'fileName' $entry
    Export-Click $(if($Save){'fileSave'}else{'fileOpen'})
    return Export-WaitState { param($s) !$s.file_open }
}
function Links-OpenSubtitle([string] $Name) {
    $null=Export-WaitState { param($s) $s.owner_enabled -and !$s.message_open }
    Export-Click 'fileMenu';$null=Export-WaitState { param($s) $s.targets.openSubtitle }
    Export-Click 'openSubtitle'
    $null=Links-ChooseFile $Name $false
    return Export-WaitState { param($s) $s.path.EndsWith([IO.Path]::GetFileName($Name)) }
}
function Links-Answer([bool] $Yes) {
    $q=Export-WaitState { param($s) $s.message_open -and $s.targets.message_yes -and $s.targets.message_no }
    if($q.message_title -cne '(Un)Load files?' -or !$q.message_text.StartsWith('Do you want to load/unload the associated files?')) { throw 'Linked timelines did not use the existing Ask policy question.' }
    Export-Click $(if($Yes){'message_yes'}else{'message_no'})
    $null=Export-WaitState { param($s) !$s.message_open -and $s.owner_enabled }
}
function Links-Recent([bool] $Timecodes) {
    Export-Click 'videoMenu'
    $name=if($Timecodes){'timecodeRecent'}else{'keyframeRecent'}
    $null=Export-WaitState { param($s) $s.targets.$name }
    $target=Export-Resolve $name
    $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
    return Export-WaitState { param($s) $s.targets.recentFirst -or $s.targets.recentEmpty }
}
function TimelineLinks-Scenario {
    $result.visual_artifacts=@()
    $start=Export-WaitState { param($s) $s.targets.fileMenu }
    $empty=Links-Recent $true
    if(!$empty.targets.recentEmpty -or $empty.targets.recentFirst) { throw 'Empty MRU did not expose its disabled placeholder.' }
    Export-Capture 'recentEmpty' 'XML Timecodes Recent Empty placeholder'
    Export-Key 'recentEmpty' '!KeyPress:Esc'
    Export-Key 'timecodeRecent' '!KeyPress:Esc'
    $null=Links-OpenSubtitle 'links/linked.ass'
    $null=Export-WaitState { param($s) $s.message_open -and $s.targets.message_yes }
    Export-Capture 'message_yes' 'ASS linked files Ask policy question'
    Links-Answer $false
    $denied=Export-WaitState { param($s) !$s.message_open -and $s.owner_enabled }
    if($denied.timecodes_file -or $denied.keyframes_file) { throw 'Ask No loaded linked timelines.' }
    $null=Links-OpenSubtitle 'links/linked.ass'
    Links-Answer $true
    $loaded=Export-WaitState { param($s) $s.timecodes_file -and $s.keyframes_file }
    if($loaded.timeline_sample[1] -ne 30 -or $loaded.keyframes.Count -ne 6 -or $loaded.can_undo -or $loaded.modified) { throw 'Relative linked references did not load without subtitle history changes.' }
    Export-Click 'fileMenu';$null=Export-WaitState { param($s) $s.targets.saveSubtitleAs };Export-Click 'saveSubtitleAs'
    $null=Links-ChooseFile 'out/nested/relocated.ass' $true
    $saved=Export-WaitState { param($s) $s.path.EndsWith('relocated.ass') -and $s.owner_enabled }
    $headers=[IO.File]::ReadAllLines((Join-Path $outputPath 'out/nested/relocated.ass'))
    if(!($headers -ccontains 'Timecodes File: ../../timeline-input.txt') -or !($headers -ccontains 'Keyframes File: ../../keyframes-input.txt')) { throw 'Save As did not rebase the two ASS linked paths to the destination folder.' }
    Timeline-Menu 'timecodeClose';Timeline-Menu 'keyframeClose'
    $null=Links-OpenSubtitle 'out/nested/relocated.ass'
    Links-Answer $true
    $restored=Export-WaitState { param($s) $s.timecodes_file -and $s.keyframes_file }
    if($restored.document_timecodes -cne $restored.timecodes_file -or $restored.document_keyframes -cne $restored.keyframes_file) { throw 'Reopening Save As did not resolve the saved relative paths.' }
    Timeline-Menu 'timecodeClose';Timeline-Menu 'keyframeClose'
    $before=Export-WaitState { param($s) !$s.timecodes_file -and !$s.keyframes_file }
    $recent=Links-Recent $true
    if(!$recent.targets.recentFirst) { throw 'Timecodes MRU did not populate its XML template.' }
    Export-Capture 'recentFirst' 'XML Timecodes Recent entries'
    Export-Click 'recentFirst'
    $fromRecent=Export-WaitState { param($s) $s.timecodes_file -and $s.owner_enabled }
    if($fromRecent.file_created -ne $before.file_created -or $fromRecent.timeline_sample[1] -ne 30) { throw 'Recent selection opened a picker or loaded the wrong timecodes.' }
    $recentKeys=Links-Recent $false
    if(!$recentKeys.targets.recentFirst) { throw 'Keyframes MRU did not populate its XML template.' }
    Export-Click 'recentFirst'
    $both=Export-WaitState { param($s) $s.keyframes_file -and $s.owner_enabled }
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F7'
    $null=Export-WaitState { param($s) $s.autoload_mode -eq 0 }
    $null=Links-OpenSubtitle 'links/empty.ass'
    $never=Export-WaitState { param($s) $s.owner_enabled -and !$s.message_open }
    if($never.timecodes_file -cne $both.timecodes_file -or $never.keyframes_file -cne $both.keyframes_file) { throw 'Never policy unloaded active timelines.' }
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F8'
    $null=Export-WaitState { param($s) $s.autoload_mode -eq 1 }
    $null=Links-OpenSubtitle 'links/empty.ass'
    $alwaysEmpty=Export-WaitState { param($s) !$s.timecodes_file -and !$s.keyframes_file -and $s.owner_enabled }
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F9'
    Timeline-Menu 'videoOpen'
    $videoPath=Join-Path $repo 'tests/fixtures/media-seek/vfr-opus.mkv'
    $null=Links-ChooseFile $videoPath $false
    $pendingVideo=Export-WaitState { param($s) $s.video_opening -and $s.video_gate_waiting -and $s.owner_enabled }
    $null=Links-OpenSubtitle 'links/linked-video.ass'
    $pendingLinks=Export-WaitState { param($s) $s.video_opening -and $s.video_gate_waiting -and $s.owner_enabled }
    if($pendingLinks.timecodes_file -or $pendingLinks.keyframes_file -or
        !$pendingLinks.document_timecodes.EndsWith('timeline-input.txt') -or !$pendingLinks.document_keyframes.EndsWith('keyframes-input.txt') -or
        $pendingLinks.timing_revision -ne $pendingVideo.timing_revision -or $pendingLinks.video_loaded -or $pendingLinks.message_open) { throw 'Pending video applied linked timeline overrides before provider acceptance or lost document associations.' }
    Export-Click 'fileMenu';$null=Export-WaitState { param($s) $s.targets.saveSubtitleAs };Export-Click 'saveSubtitleAs'
    $null=Links-ChooseFile 'out/nested/pending.ass' $true
    $pendingSaved=Export-WaitState { param($s) $s.path.EndsWith('pending.ass') -and $s.owner_enabled }
    $pendingHeaders=[IO.File]::ReadAllLines((Join-Path $outputPath 'out/nested/pending.ass'))
    if(!$pendingSaved.video_opening -or !$pendingSaved.video_gate_waiting -or $pendingSaved.timecodes_file -or $pendingSaved.keyframes_file -or
        !($pendingHeaders -ccontains 'Timecodes File: ../../timeline-input.txt') -or !($pendingHeaders -ccontains 'Keyframes File: ../../keyframes-input.txt')) { throw 'Save As while video was pending dropped the loaded ASS timeline associations.' }
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F10'
    $always=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and !$s.video_gate_waiting -and $s.timecodes_file -and $s.keyframes_file -and $s.owner_enabled }
    if($always.video_generation -le $pendingVideo.video_generation -or !$always.video_provider -or $always.video_frames -ne 64 -or
        ($always.timeline_sample -join ',') -cne '0,30,90,150,240,270,330,390' -or ($always.keyframes -join ',') -cne '0,2,7,15,31,63' -or
        $always.document_timecodes -cne $always.timecodes_file -or $always.document_keyframes -cne $always.keyframes_file -or
        $always.modified -or $always.can_undo) { throw 'Successful real provider acceptance did not defer then apply both linked overrides as the effective timeline without subtitle history changes.' }
    Export-Click 'fileMenu';$null=Export-WaitState { param($s) $s.targets.saveSubtitleAs };Export-Click 'saveSubtitleAs'
    $null=Links-ChooseFile 'out/nested/accepted.ass' $true
    $null=Export-WaitState { param($s) $s.path.EndsWith('accepted.ass') -and $s.owner_enabled }
    $acceptedHeaders=[IO.File]::ReadAllLines((Join-Path $outputPath 'out/nested/accepted.ass'))
    if(!($acceptedHeaders -ccontains 'Timecodes File: ../../timeline-input.txt') -or !($acceptedHeaders -ccontains 'Keyframes File: ../../keyframes-input.txt')) { throw 'Save As after provider acceptance lost deferred linked overrides.' }
    $null=Links-OpenSubtitle 'links/missing.ass'
    $error=Export-WaitState { param($s) $s.message_open -and $s.targets.message_ok }
    if(!$error.message_text.Contains('missing.txt') -or $error.timecodes_file -cne $always.timecodes_file) { throw 'Missing linked file did not report failure and retain accepted timecodes.' }
    Export-Click 'message_ok'
    $final=Export-WaitState { param($s) $s.owner_enabled -and !$s.message_open }
    if($final.modified -or $final.can_undo) { throw 'Linked loading changed subtitle history.' }
    [ordered]@{timecode_reference='../../timeline-input.txt';keyframe_reference='../../keyframes-input.txt';recent_without_picker=$true;ask_yes_no=$true;never_always=$true;missing_preserved=$true;pending_video_deferred=$true;pending_save_preserved=$true;accepted_save_preserved=$true;provider=$always.video_provider;accepted_generation=$always.video_generation;effective_timecodes=@($always.timeline_sample);effective_keyframes=@($always.keyframes)} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'linked-timeline-results.json') -Encoding utf8
    $result.assertions+='ASS-linked timelines use Ask Yes/No and Never/Always policies, relative resolution, Save As rebasing and reload without subtitle history changes'
    $result.assertions+='Real VFR provider open held by a cancellation-aware bounded gate defers linked ASS overrides; pending and accepted Save As preserve both references and successful acceptance applies exact timecodes and keyframes'
    $result.assertions+='XML Recent menus show Empty or MRU entries and load the selected path directly; missing associated files report errors without replacing accepted state'
}
