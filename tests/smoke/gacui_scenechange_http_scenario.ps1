function SceneChange-Owner($State) {
    foreach ($field in @('path','revision','can_undo','can_redo','modified','info','styles','events','extradata','event_extradata','event_addresses','rows','ids','active_row','anchor_row','selected_rows','text_selection','draft','draft_range','start_text')) {
        if (($State.$field | ConvertTo-Json -Depth 8 -Compress) -cne ($script:sceneChangeBaseline.$field | ConvertTo-Json -Depth 8 -Compress)) { throw "SceneChange changed subtitle owner $field." }
    }
    if ($State.errors.Count) { throw 'SceneChange raised an unexpected fixture error.' }
}
function SceneChange-WaitTerminal([int] $Outcome) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $published=Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File | Sort-Object Name -Descending | Select-Object -First 1
        if ($published) {
            $state=(Read-SharedText $published.FullName) | ConvertFrom-Json
            if (!$state.scenechange_pending -and $state.scenechange_outcome -eq $Outcome -and !$state.scenechange_progress_open -and !$state.scenechange_confirmation_open) { return $state }
            if (!$state.scenechange_pending -and $state.scenechange_outcome -ne 0) { throw "SceneChange ended with unexpected outcome $($state.scenechange_outcome): $($state.scenechange_error)" }
        }
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalSeconds -lt 40)
    throw 'Real SceneChange operation exceeded its bounded 40-second completion deadline.'
}
function SceneChange-Confirm([bool] $CacheExists) {
    Timeline-Menu 'videoSceneChangeGenerate'
    $confirmation=Export-WaitState { param($s) $s.scenechange_pending -and $s.scenechange_confirmation_open -and $s.message_open -and $s.targets.message_yes -and $s.targets.message_no }
    if ($confirmation.owner_enabled -or $confirmation.scenechange_cache_exists -ne $CacheExists -or $confirmation.scenechange_progress_open) { throw 'SceneChange confirmation did not disable its owner or distinguish existing cache before opening progress.' }
    SceneChange-Owner $confirmation
    return $confirmation
}
function SceneChange-Progress {
    return Export-WaitState { param($s) $s.scenechange_pending -and $s.scenechange_progress_open -and $s.scenechange_progress_determinate -and $s.scenechange_progress_fraction -gt 0 -and $s.scenechange_progress_fraction -lt 1 -and $s.targets.sceneChangeCancel }
}
function SceneChange-PreservedCache($State,$Before,[byte[]] $Bytes) {
    if (!$State.scenechange_cache_exists -or $State.scenechange_cache_path -cne $Before.scenechange_cache_path -or
        $State.keyframes_file -cne $Before.keyframes_file -or ($State.keyframes -join ',') -cne ($Before.keyframes -join ',') -or
        ($State.audio_keyframes -join ',') -cne ($Before.audio_keyframes -join ',') -or $State.scenechange_staging_count -ne 0) { throw 'Unpublished SceneChange operation changed accepted keyframes or left a staging file.' }
    $actual=[IO.File]::ReadAllBytes($State.scenechange_cache_path)
    if ([Convert]::ToBase64String($actual) -cne [Convert]::ToBase64String($Bytes)) { throw 'Unpublished SceneChange operation replaced the old cache contents.' }
    SceneChange-Owner $State
}
function SceneChange-Disabled([string] $Label) {
    $state=Export-WaitState { param($s) $s.owner_enabled -and !$s.scenechange_available }
    if ($state.scenechange_menu_enabled) { throw 'Unsupported SceneChange source left the actual generation menu row enabled.' }
    Export-Click 'videoMenu'
    $null=Export-WaitState { param($s) $s.targets.videoSceneChangeGenerate }
    Export-Capture 'videoSceneChangeGenerate' $Label
    Export-Key 'videoSceneChangeGenerate' '!KeyPress:ESC'
    return $state
}
function SceneChange-Scanner($State,[int] $Count) {
    $events=@($State.scenechange_scanner_events)
    if ($events.Count -ne $Count -or @($events | Where-Object { $_ -cne 'Scanning scene changes with backend: wwxd-provider' }).Count) { throw 'Actual scanner event count or WWXD backend does not match the requested operation history.' }
}
function SceneChange-Scenario {
    if ($Transport -cne 'http') { throw 'SceneChange requires actual native HTTP automation.' }
    $result.visual_artifacts=@()
    $null=SceneChange-Disabled 'SceneChange disabled without video in actual Video menu'
    $null=DummyVideo-Open
    foreach ($entry in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','25'),@('dummyFrames','96'))) { Export-Type $entry[0] $entry[1] }
    Export-Click 'dummyAccept'
    $null=DummyVideo-Closed
    $dummy=SceneChange-Disabled 'SceneChange disabled for accepted Dummy provider'
    if (!$dummy.video_loaded -or $dummy.video_provider -cne 'Dummy') { throw 'Unsupported-source check did not use the actual Dummy provider.' }
    Timeline-Menu 'videoClose'
    Export-Click 'startDraft';Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:0:00:04.25'
    $script:sceneChangeBaseline=Export-WaitState { param($s) $s.draft -and $s.start_text -ceq '0:00:04.25' -and ($s.draft_range -join ',') -ceq '4250,5000' }
    if (!$script:sceneChangeBaseline.scenechange_media_path) { throw 'Runtime real SceneChange video fixture was not supplied.' }
    $null=Timeline-Open 'videoOpen' $script:sceneChangeBaseline.scenechange_media_path
    $video=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.scenechange_available -and $s.video_frames -eq 10000 -and $s.displayed_frame -ge 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
    SceneChange-Owner $video
    if ($video.video_fps -ne 25 -or $video.video_provider -cne 'LsmasNative' -or !$video.scenechange_menu_enabled) { throw 'Real SceneChange fixture did not use the expected native provider, FPS, or enabled menu row.' }
    SceneChange-Scanner $video 0
    if ($video.scenechange_cache_exists) { throw 'Isolated SceneChange profile unexpectedly contains a cache before generation.' }
    $null=SceneChange-Confirm $false
    Export-Capture 'message_yes' 'Actual stock SceneChange generation confirmation without cache'
    Export-Click 'message_yes'
    $progress=SceneChange-Progress
    if ($progress.owner_enabled) { throw 'SceneChange progress failed to disable its owner.' }
    Export-Capture 'sceneChangeCancel' 'Real WWXD scanner determinate progress with nonzero fraction'
    $generated=SceneChange-WaitTerminal 3
    SceneChange-Owner $generated
    SceneChange-Scanner $generated 1
    $expectedCuts=@(0..19 | ForEach-Object { $_*500 })
    if (($generated.keyframes -join ',') -cne ($expectedCuts -join ',')) { throw 'WWXD full cut vector differs from the independently specified 20-second segment recipe.' }
    if (!$generated.owner_enabled -or !$generated.scenechange_cache_exists -or $generated.scenechange_error -or
        $generated.keyframes_file -cne $generated.scenechange_cache_path -or $generated.keyframes.Count -lt 2 -or
        $generated.keyframes[0] -ne 0 -or $generated.keyframes[-1] -ge $video.video_frames -or $generated.scenechange_staging_count -ne 0) { throw 'Real scanner did not publish valid generated keyframes/cache and clean staging state.' }
    $cacheBytes=[IO.File]::ReadAllBytes($generated.scenechange_cache_path)
    $cacheLines=[IO.File]::ReadAllLines($generated.scenechange_cache_path)
    if ($cacheLines[0] -cne '# keyframe format v1') { throw 'Generated SceneChange cache has an invalid keyframe header.' }
    $existingConfirmation=SceneChange-Confirm $true
    Export-Capture 'message_no' 'Actual stock existing-cache regenerate confirmation'
    Export-Click 'message_no'
    $declined=SceneChange-WaitTerminal 1
    SceneChange-PreservedCache $declined $generated $cacheBytes
    SceneChange-Scanner $declined 1
    if ($declined.scenechange_progress_created -ne $existingConfirmation.scenechange_progress_created) { throw 'Declining regeneration opened scanner progress.' }
    Timeline-Menu 'keyframeClose'
    $null=Export-WaitState { param($s) !$s.keyframes_file }
    $null=Timeline-Open 'keyframeOpen' $generated.scenechange_cache_path
    $loadedCache=Export-WaitState { param($s) $s.keyframes_file -ceq $generated.scenechange_cache_path -and !$s.file_open }
    SceneChange-PreservedCache $loadedCache $generated $cacheBytes
    SceneChange-Scanner $loadedCache 1
    if ($loadedCache.scenechange_pending -or $loadedCache.scenechange_progress_created -ne $declined.scenechange_progress_created) { throw 'Native keyframe Open unexpectedly started scanner generation.' }
    $null=SceneChange-Confirm $true
    Export-Click 'message_yes'
    $cancelProgress=SceneChange-Progress
    Export-Click 'sceneChangeCancel'
    $cancelled=SceneChange-WaitTerminal 1
    SceneChange-PreservedCache $cancelled $loadedCache $cacheBytes
    SceneChange-Scanner $cancelled 2
    if (!$cancelled.owner_enabled -or $cancelled.message_open -or $cancelled.scenechange_error) { throw 'User cancellation left an error modal or disabled owner.' }
    $null=SceneChange-Confirm $true
    Export-Click 'message_yes'
    $escapeProgress=SceneChange-Progress
    Export-Key 'sceneChangeCancel' '!KeyPress:ESC'
    $escapeCancelled=SceneChange-WaitTerminal 1
    SceneChange-PreservedCache $escapeCancelled $loadedCache $cacheBytes
    SceneChange-Scanner $escapeCancelled 3
    if (!$escapeCancelled.owner_enabled -or $escapeCancelled.message_open -or $escapeCancelled.scenechange_error) { throw 'Escape cancellation left an error modal or disabled owner.' }
    $null=SceneChange-Confirm $true
    Export-Click 'message_yes'
    $captionProgress=SceneChange-Progress
    $caption=Export-Resolve 'sceneChangeClose'
    $session.CloseOwnedCaption([long]$caption.target.native_handle, 'Generating keyframes')
    [ordered]@{pid=$session.Process.Id;native_handle=$caption.target.native_handle;title='Generating keyframes';message='WM_SYSCOMMAND';command='SC_CLOSE';owned_desktop_membership=$true;global_input=$false} |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'scenechange-native-caption-close.json') -Encoding utf8
    $captionCancelled=SceneChange-WaitTerminal 1
    SceneChange-PreservedCache $captionCancelled $loadedCache $cacheBytes
    SceneChange-Scanner $captionCancelled 4
    if (!$captionCancelled.owner_enabled -or $captionCancelled.message_open -or $captionCancelled.scenechange_error) { throw 'Caption-close cancellation left an error modal or disabled owner.' }
    $lock=[IO.File]::Open($generated.scenechange_cache_path,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try {
        $null=SceneChange-Confirm $true
        Export-Click 'message_yes'
        $null=SceneChange-Progress
        $failed=SceneChange-WaitTerminal 2
        SceneChange-Scanner $failed 5
        $errorModal=Export-WaitState { param($s) $s.message_open -and $s.targets.message_ok -and $s.scenechange_error }
        if ($errorModal.owner_enabled -or $errorModal.message_title -cne 'Error generating keyframes' -or !$errorModal.message_text.Replace("`r",'').Replace("`n",'').Contains($errorModal.scenechange_error.Replace("`r",'').Replace("`n",''))) { throw 'Locked publication failure did not route the scanner error to its real stock modal.' }
        SceneChange-PreservedCache $errorModal $loadedCache $cacheBytes
        Export-Capture 'message_ok' 'Locked SceneChange cache publication reports controlled stock error'
        Export-Click 'message_ok'
        $null=Export-WaitState { param($s) !$s.message_open -and $s.owner_enabled }
    } finally { $lock.Dispose() }
    $null=SceneChange-Confirm $true
    Export-Click 'message_yes'
    $null=SceneChange-Progress
    $regenerated=SceneChange-WaitTerminal 3
    SceneChange-PreservedCache $regenerated $loadedCache $cacheBytes
    SceneChange-Scanner $regenerated 6
    if (!$regenerated.owner_enabled -or $regenerated.scenechange_error -or $regenerated.message_open) { throw 'Explicit generation after unlocking failed to recover.' }
    [ordered]@{
        backend='wwxd';provider=$video.video_provider;fps=$video.video_fps;frames=$video.video_frames;generation=$video.video_generation;generated_keyframes=@($generated.keyframes)
        expected_cuts=$expectedCuts;scanner_events=@($regenerated.scenechange_scanner_events)
        cache_header=$cacheLines[0];cache_file=[IO.Path]::GetFileName($generated.scenechange_cache_path)
        first_progress_fraction=$progress.scenechange_progress_fraction;cancel_progress_fraction=$cancelProgress.scenechange_progress_fraction
        escape_cancel_progress_fraction=$escapeProgress.scenechange_progress_fraction;caption_cancel_progress_fraction=$captionProgress.scenechange_progress_fraction
        outcomes=@($generated.scenechange_outcome,$declined.scenechange_outcome,$cancelled.scenechange_outcome,$escapeCancelled.scenechange_outcome,$captionCancelled.scenechange_outcome,$failed.scenechange_outcome,$regenerated.scenechange_outcome)
        cache_reuse_route='Native keyframe Open of generated cache; no automatic video-open adoption asserted'
        retained_owner_revision=$regenerated.revision;retained_draft=$regenerated.draft_range;staging_count=$regenerated.scenechange_staging_count
    } | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputPath 'scenechange-critical-results.json') -Encoding utf8
    $result.assertions+='No-video and Dummy unsupported menu states; native real 10000-frame media open, actual stock confirmation and WWXD determinate nonzero progress'
    $result.assertions+='Successful generation and valid cache publication; No declines regeneration without scanner; actual native keyframe Open loads generated cache'
    $result.assertions+='Nonzero-progress button, Escape and actual caption-close cancellations and locked publication failure retain exact old cache/keyframes; stock error acknowledgement followed by separate explicit successful regeneration after unlock'
    $result.assertions+='Subtitle owner, selection, history, staged timing draft and accepted source retained; every operation has finite completion bound and no failed-action retry'
}
