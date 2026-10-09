function SceneChangeAuto-WaitDecision {
    return Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.scenechange_auto_complete -and $s.scenechange_auto_generation -eq $s.video_generation }
}
function SceneChangeAuto-Open {
    $null=Timeline-Open 'videoOpen' $script:sceneChangeBaseline.scenechange_media_path
    return Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.scenechange_auto_generation -eq $s.video_generation }
}
function SceneChangeAuto-Close {
    Timeline-Menu 'videoClose'
    $null=Export-WaitState { param($s) !$s.video_loaded -and !$s.video_opening -and !$s.scenechange_pending }
}
function SceneChangeAuto-Question([int] $ScannerCount) {
    $state=Export-WaitState { param($s) $s.scenechange_confirmation_open -and $s.scenechange_pending -and $s.targets.message_yes -and $s.targets.message_no }
    if ($state.owner_enabled -or $state.scenechange_cache_exists -or $state.scenechange_progress_open -or $state.scenechange_auto_complete -or $state.scenechange_auto_generation -ne $state.video_generation -or $state.message_title -cne 'Generate keyframes?') { throw 'Automatic missing-cache prompt did not use the stock modal before scanner progress.' }
    SceneChange-Scanner $state $ScannerCount
    SceneChange-Owner $state
    return $state
}
function SceneChangeAuto-Quiet($State,$Before,[int] $ScannerCount) {
    if (!$State.scenechange_auto_complete -or $State.scenechange_auto_generation -ne $State.video_generation -or $State.scenechange_pending -or $State.scenechange_confirmation_open -or $State.scenechange_progress_open -or $State.message_open -or !$State.owner_enabled -or
        $State.scenechange_confirmation_created -ne $Before.scenechange_confirmation_created -or $State.scenechange_progress_created -ne $Before.scenechange_progress_created) { throw 'Automatic cache/priority decision opened a confirmation or scanner progress.' }
    SceneChange-Scanner $State $ScannerCount
    SceneChange-Owner $State
}
function SceneChangeAuto-Keys($State,[int[]] $Expected,[string] $Source) {
    if (($State.keyframes -join ',') -cne ($Expected -join ',') -or $State.keyframes_file -cne $Source -or
        ($State.audio_keyframes -join ',') -cne (@($Expected | ForEach-Object { $_*40 }) -join ',')) { throw 'Automatic keyframe source/vector or audio-waveform projection differs from the independent 25fps oracle.' }
    SceneChange-Owner $State
}
function SceneChangeAuto-Draft {
    Export-Click 'startDraft';Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:0:00:02.25'
    $script:sceneChangeBaseline=Export-WaitState { param($s) $s.draft -and $s.start_text -ceq '0:00:02.25' -and $s.draft_range[0] -eq 2250 -and $s.draft_range[1] -gt 2250 }
    return $script:sceneChangeBaseline
}
function SceneChangeAuto-LinkedOpen([string] $PolicyKey,[int] $Mode) {
    $prior=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and !$s.scenechange_pending -and $s.scenechange_auto_complete -and $s.owner_enabled }
    SceneChangeAuto-Close
    Export-Key 'fileMenu' $PolicyKey
    $null=Export-WaitState { param($s) $s.autoload_mode -eq $Mode }
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F9'
    $null=Timeline-Open 'videoOpen' $script:sceneChangeBaseline.scenechange_media_path
    $null=Export-WaitState { param($s) $s.video_opening -and $s.video_gate_waiting -and $s.owner_enabled }
    Export-Click 'fileMenu'
    $null=Export-WaitState { param($s) $s.targets.openSubtitle }
    Export-Click 'openSubtitle'
    $null=Links-ChooseFile 'links/scenechange-linked.ass' $false
    $unsaved=Export-WaitState { param($s) $s.message_open -and $s.targets.message_yes -and $s.targets.message_no -and $s.targets.message_cancel }
    if ($unsaved.message_title -cne 'Unsaved subtitle changes' -or !$unsaved.message_text.Contains('including pending audio timing?')) { throw 'Intentional linked document Open did not acknowledge the real unsaved timing-draft question.' }
    SceneChange-Owner $unsaved
    Export-Click 'message_no'
    $null=Export-WaitState { param($s) $s.path.EndsWith('scenechange-linked.ass') -and !$s.file_open }
    $baseline=SceneChangeAuto-Draft
    if (!$baseline.video_opening -or !$baseline.video_gate_waiting -or !$baseline.document_keyframes.EndsWith('keyframes-input.txt') -or
        $baseline.keyframes_file -cne $prior.keyframes_file -or ($baseline.keyframes -join ',') -cne ($prior.keyframes -join ',') -or
        ($baseline.audio_keyframes -join ',') -cne ($prior.audio_keyframes -join ',')) { throw 'Gated unaccepted candidate replaced the prior keyframe file/vector/audio projection or applied linked keyframes prematurely.' }
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F10'
    return $baseline
}
function SceneChangeAuto-Scenario {
    if ($Transport -cne 'http') { throw 'Automatic SceneChange requires actual native HTTP automation.' }
    $result.visual_artifacts=@()
    $null=SceneChange-Disabled 'Automatic SceneChange disabled without video'
    $null=DummyVideo-Open
    foreach ($entry in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','25'),@('dummyFrames','96'))) { Export-Type $entry[0] $entry[1] }
    Export-Click 'dummyAccept'
    $null=DummyVideo-Closed
    $dummy=SceneChangeAuto-WaitDecision
    if ($dummy.video_provider -cne 'Dummy' -or $dummy.scenechange_available -or $dummy.scenechange_pending -or $dummy.scenechange_confirmation_created -ne 0 -or $dummy.scenechange_progress_created -ne 0) { throw 'Unsupported Dummy provider started automatic confirmation or scanning.' }
    SceneChange-Scanner $dummy 0
    SceneChangeAuto-Close
    Export-Click 'startDraft';Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:0:00:04.25'
    $script:sceneChangeBaseline=Export-WaitState { param($s) $s.draft -and $s.start_text -ceq '0:00:04.25' -and ($s.draft_range -join ',') -ceq '4250,5000' }
    if (!$script:sceneChangeBaseline.scenechange_media_path) { throw 'Runtime real SceneChange media fixture was not supplied.' }
    $first=SceneChangeAuto-Open
    $question=SceneChangeAuto-Question 0
    if ($first.video_provider -cne 'LsmasNative' -or $first.video_frames -ne 10000 -or $first.video_fps -ne 25) { throw 'Automatic workflow did not accept the representative native 10000-frame WWXD fixture.' }
    $providerKeys=@($question.keyframes)
    $providerAudio=@($question.audio_keyframes)
    Export-Capture 'message_no' 'Automatic missing-cache stock confirmation on actual native Video Open'
    Export-Click 'message_no'
    $declined=SceneChange-WaitTerminal 1
    if ($declined.scenechange_cache_exists -or $declined.keyframes_file -or ($declined.keyframes -join ',') -cne ($providerKeys -join ',') -or
        ($declined.audio_keyframes -join ',') -cne ($providerAudio -join ',') -or $declined.scenechange_progress_created -ne $question.scenechange_progress_created) { throw 'Declining automatic generation changed provider keyframes, created cache or opened progress.' }
    SceneChange-Scanner $declined 0
    SceneChange-Owner $declined
    SceneChangeAuto-Close
    $null=SceneChangeAuto-Open
    $null=SceneChangeAuto-Question 0
    Export-Click 'message_yes'
    $progress=SceneChange-Progress
    Export-Capture 'sceneChangeCancel' 'Automatic real WWXD scan at determinate nonzero progress'
    $generated=SceneChange-WaitTerminal 3
    $cuts=@(0..19 | ForEach-Object { $_*500 })
    SceneChangeAuto-Keys $generated $cuts $generated.scenechange_cache_path
    SceneChange-Scanner $generated 1
    if (!$generated.scenechange_cache_exists -or $generated.scenechange_staging_count -ne 0 -or $generated.scenechange_error) { throw 'Automatic real scan did not publish cache cleanly.' }
    $cacheBytes=[IO.File]::ReadAllBytes($generated.scenechange_cache_path)
    if ([IO.File]::ReadAllLines($generated.scenechange_cache_path)[0] -cne '# keyframe format v1') { throw 'Generated automatic cache has an invalid header.' }
    SceneChangeAuto-Close
    $null=SceneChangeAuto-Open
    $null=SceneChange-WaitTerminal 4
    $cached=SceneChangeAuto-WaitDecision
    SceneChangeAuto-Quiet $cached $generated 1
    SceneChangeAuto-Keys $cached $cuts $generated.scenechange_cache_path
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($cached.scenechange_cache_path)) -cne [Convert]::ToBase64String($cacheBytes)) { throw 'Automatic adoption altered the generated cache bytes.' }
    SceneChangeAuto-Close
    [IO.File]::WriteAllText($generated.scenechange_cache_path, "invalid SceneChange cache`n")
    $null=SceneChangeAuto-Open
    $invalidQuestion=SceneChangeAuto-Question 1
    if (Test-Path -LiteralPath $generated.scenechange_cache_path) { throw 'Invalid automatic cache was not removed before missing-cache confirmation.' }
    Export-Capture 'message_no' 'Invalid cache removed before automatic missing-cache confirmation'
    Export-Click 'message_no'
    $invalidDeclined=SceneChange-WaitTerminal 1
    SceneChange-Scanner $invalidDeclined 1
    SceneChange-Owner $invalidDeclined
    if ($invalidDeclined.scenechange_cache_exists -or $invalidDeclined.scenechange_staging_count -ne 0 -or $invalidDeclined.scenechange_error) { throw 'Invalid cache recovery left cache/staging or an unexpected error.' }
    [IO.File]::WriteAllBytes($generated.scenechange_cache_path,$cacheBytes)
    SceneChangeAuto-Close
    $null=SceneChangeAuto-Open
    $null=SceneChange-WaitTerminal 4
    $restored=SceneChangeAuto-WaitDecision
    SceneChangeAuto-Quiet $restored $invalidDeclined 1
    $null=Timeline-Open 'keyframeOpen' 'keyframes-input.txt'
    $manual=Export-WaitState { param($s) $s.keyframes_file.EndsWith('keyframes-input.txt') -and !$s.file_open -and $s.owner_enabled }
    $manualCuts=@(0,2,7,15,31,63)
    SceneChangeAuto-Keys $manual $manualCuts $manual.keyframes_file
    SceneChangeAuto-Quiet $manual $restored 1
    $manualBeforeLinked=$manual
    $askBaseline=SceneChangeAuto-LinkedOpen '!KeyPress:Ctrl+Shift+F6' 2
    $askNoQuestion=Export-WaitState { param($s) $s.message_open -and $s.message_title -ceq '(Un)Load files?' -and $s.targets.message_no }
    if ($askNoQuestion.scenechange_pending -or !$askNoQuestion.scenechange_auto_complete -or $askNoQuestion.scenechange_outcome -ne 4 -or
        $askNoQuestion.scenechange_confirmation_created -ne $manualBeforeLinked.scenechange_confirmation_created -or $askNoQuestion.scenechange_progress_created -ne $manualBeforeLinked.scenechange_progress_created) { throw 'Associated Ask ran before the automatic cache attempt settled, or automatic adoption prompted/scanned.' }
    SceneChangeAuto-Keys $askNoQuestion $cuts $generated.scenechange_cache_path
    SceneChange-Scanner $askNoQuestion 1
    Export-Capture 'message_no' 'Associated keyframe Ask follows automatic cache adoption'
    Links-Answer $false
    $askNo=SceneChangeAuto-WaitDecision
    SceneChangeAuto-Quiet $askNo $manualBeforeLinked 1
    SceneChangeAuto-Keys $askNo $cuts $generated.scenechange_cache_path
    $null=SceneChangeAuto-LinkedOpen '!KeyPress:Ctrl+Shift+F6' 2
    $askYesQuestion=Export-WaitState { param($s) $s.message_open -and $s.message_title -ceq '(Un)Load files?' -and $s.targets.message_yes }
    SceneChangeAuto-Keys $askYesQuestion $cuts $generated.scenechange_cache_path
    if (!$askYesQuestion.scenechange_auto_complete -or $askYesQuestion.scenechange_pending -or $askYesQuestion.scenechange_outcome -ne 4) { throw 'Associated Ask Yes did not follow automatic cache completion.' }
    Links-Answer $true
    $askYes=Export-WaitState { param($s) $s.keyframes_file.EndsWith('keyframes-input.txt') -and !$s.message_open -and $s.owner_enabled }
    SceneChangeAuto-Keys $askYes $manualCuts $askYes.keyframes_file
    SceneChangeAuto-Quiet $askYes $askNo 1
    $null=SceneChangeAuto-LinkedOpen '!KeyPress:Ctrl+Shift+F8' 1
    $always=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.scenechange_auto_generation -eq $s.video_generation -and $s.scenechange_auto_complete -and !$s.scenechange_pending -and $s.keyframes_file.EndsWith('keyframes-input.txt') -and $s.owner_enabled }
    SceneChangeAuto-Keys $always $manualCuts $always.keyframes_file
    SceneChangeAuto-Quiet $always $askYes 1
    if ($always.scenechange_outcome -ne 4) { throw 'Always linked loading did not follow the automatic cache-hit attempt.' }
    SceneChangeAuto-Close
    $null=SceneChangeAuto-Open
    $null=SceneChange-WaitTerminal 4
    $unchangedDocument=SceneChangeAuto-WaitDecision
    SceneChangeAuto-Quiet $unchangedDocument $always 1
    SceneChangeAuto-Keys $unchangedDocument $cuts $generated.scenechange_cache_path
    [IO.File]::Delete($generated.scenechange_cache_path)
    $null=SceneChangeAuto-LinkedOpen '!KeyPress:Ctrl+Shift+F7' 0
    $neverQuestion=SceneChangeAuto-Question 1
    $neverProviderKeys=@($neverQuestion.keyframes)
    $neverProviderAudio=@($neverQuestion.audio_keyframes)
    Export-Click 'message_no'
    $null=SceneChange-WaitTerminal 1
    $never=SceneChangeAuto-WaitDecision
    SceneChange-Owner $never
    SceneChange-Scanner $never 1
    if ($never.keyframes_file -or ($never.keyframes -join ',') -cne ($neverProviderKeys -join ',') -or ($never.audio_keyframes -join ',') -cne ($neverProviderAudio -join ',') -or $never.message_open -or $never.scenechange_cache_exists) { throw 'Never linked-file policy inhibited the automatic question or loaded the linked override after No.' }
    SceneChangeAuto-Close
    $null=SceneChangeAuto-Open
    $null=SceneChangeAuto-Question 1
    Export-Click 'message_yes'
    $cancelProgress=SceneChange-Progress
    Export-Capture 'sceneChangeCancel' 'Real automatic WWXD nonzero progress before late manual ownership override'
    Export-Key 'sceneChangeCancel' '!KeyPress:Ctrl+Shift+F11'
    $null=SceneChange-WaitTerminal 1
    $cancelled=SceneChangeAuto-WaitDecision
    if ($cancelled.manual_override_count -ne 1 -or !$cancelled.owner_enabled) { throw 'Owned progress-window manual override was not applied exactly once.' }
    SceneChangeAuto-Keys $cancelled $manualCuts 'keyframes-input.txt'
    SceneChange-Scanner $cancelled 2
    if ($cancelled.scenechange_outcome -ne 1 -or $cancelled.scenechange_cache_exists -or $cancelled.scenechange_staging_count -ne 0 -or $cancelled.scenechange_error -or $cancelled.message_open) { throw 'Late actual manual keyframe ownership did not cancel real automatic generation cleanly without publishing its cache.' }
    [ordered]@{
        backend='wwxd';provider=$first.video_provider;frames=$first.video_frames;fps=$first.video_fps
        provider_keyframes=$providerKeys;expected_cuts=$cuts;generated_keyframes=@($generated.keyframes);manual_keyframes=$manualCuts
        outcomes=@($declined.scenechange_outcome,$generated.scenechange_outcome,$cached.scenechange_outcome,$invalidDeclined.scenechange_outcome,$restored.scenechange_outcome)
        scanner_events=@($cancelled.scenechange_scanner_events);first_progress_fraction=$progress.scenechange_progress_fraction;cancel_progress_fraction=$cancelProgress.scenechange_progress_fraction
        cache_file=[IO.Path]::GetFileName($generated.scenechange_cache_path);invalid_cache_removed=$true
        linked_ask_no_keyframes=@($askNo.keyframes);linked_ask_yes_keyframes=@($askYes.keyframes);linked_always_keyframes=@($always.keyframes);unchanged_document_reopen_keyframes=@($unchangedDocument.keyframes)
        late_manual_keyframes=@($cancelled.keyframes);manual_override_count=$cancelled.manual_override_count;cancel_outcome=$cancelled.scenechange_outcome
        retained_owner_revision=$cancelled.revision;retained_draft=$cancelled.draft_range;staging_count=$cancelled.scenechange_staging_count
    } | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputPath 'scenechange-auto-critical-results.json') -Encoding utf8
    $result.assertions+='Automatic native Video Open: missing-cache stock No preserves provider keyframes without scan; reopen Yes runs real WWXD and adopts exact independent 20-cut vector'
    $result.assertions+='Close/reopen automatically adopts generated cache with no transient confirmation, progress or scan; invalid cache is removed before missing-cache confirmation; unsupported Dummy never prompts'
    $result.assertions+='Linked Ask No retains automatic cache cuts; Ask Yes and Always override them after automatic completion; Never still permits the automatic missing-cache question; unchanged-document source reopen resets prior manual keys without forced linked reload'
    $result.assertions+='Actual manual LoadKeyframes through an owned progress-window boundary probe cancels real automatic WWXD at nonzero progress, retains the exact manual file/vector/audio projection, and leaves no cache or staging file'
    $result.assertions+='Actual native manual keyframe Open overrides adopted cache and updates audio waveform without scan; subtitle owner/history/selection/timing draft remain unchanged'
}