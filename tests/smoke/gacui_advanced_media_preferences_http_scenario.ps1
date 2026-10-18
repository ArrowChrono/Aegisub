if ($AdvancedMedia) {
    $generator=Get-Content -LiteralPath 'tests/smoke/gacui_audio_playback_preferences_http_scenario.ps1' -Raw
    $generator=$generator.Substring(0,$generator.IndexOf('function AudioPlayback-Page')).Replace('if ($AudioPlayback)', 'if ($AdvancedMedia)')
    Invoke-Expression $generator
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $config.Audio.Provider='unknown-audio-provider-Ω'; $config.Audio.Player='unknown-audio-player-Ω'; $config.Video.Provider='unknown-video-provider-Ω'
    if (!$config.ContainsKey('Player')) {$config.Player=@{}}
    if (!$config.Player.ContainsKey('Audio')) {$config.Player.Audio=@{}}
    $config.Player.Audio.DirectSound=@{'Buffer Latency'=137;'Buffer Length'=7}
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
function AdvancedMedia-Page([string] $Page='advancedAudio') {
    $s=Wait-State {param($s) $true}
    if (!$s.open) {$null=Open-Preferences}
    Click ('page:'+$Page)
    $tag=if($Page -ceq 'advancedAudio') {13} else {14}
    return Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq $tag}
}
function AdvancedMedia-Values($State,[string[]] $Providers,[int] $Latency,[int] $Length,[switch] $Disk) {
    $a=$State.options.advanced_media
    if (@($a.audio_provider,$a.audio_player,$a.video_provider) -join '|' -cne ($Providers -join '|') -or $a.latency -ne $Latency -or $a.length -ne $Length) {throw 'Advanced media active five-value oracle differs.'}
    if($Disk) {
        $c=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
        if(@($c.Audio.Provider,$c.Audio.Player,$c.Video.Provider) -join '|' -cne ($Providers -join '|') -or $c.Player.Audio.DirectSound.'Buffer Latency' -ne $Latency -or $c.Player.Audio.DirectSound.'Buffer Length' -ne $Length) {throw 'Advanced media persisted five-value oracle differs.'}
    }
}
function AdvancedMedia-Choice([string] $Name,[string] $Id) {
    $s=Wait-State {param($s) $s.open}
    $items=@($s.fields.advanced_media_choices.$Name.items)
    $index=-1
    for($i=0;$i -lt $items.Count;$i++) {if($items[$i].id -ceq $Id) {$index=$i;break}}
    if($index -lt 0) {throw ('Required real provider/player factory choice missing: '+$Name+' '+$Id)}
    Media-Choice $Name $index
    $s=Wait-State {param($s) $s.fields.advanced_media_choices.$Name.index -eq $index}
    if($s.fields.advanced_media_choices.$Name.text -cne $items[$index].display) {throw 'Selected native factory caption differs.'}
}
function AdvancedMedia-Id($State,[string] $Name,[string] $Token) {
    $matches=@($State.fields.advanced_media_choices.$Name.items | Where-Object {($_.id -replace '[^a-zA-Z0-9]','').ToLowerInvariant() -ceq $Token})
    if($matches.Count -ne 1) {throw ('Required unambiguous real factory capability unavailable: '+$Name+' '+$Token)}
    return [string]$matches[0].id
}
function AdvancedMedia-Edit([string[]] $Providers,[int] $Latency,[int] $Length) {
    $null=AdvancedMedia-Page
    AdvancedMedia-Choice 'audioProvider' $Providers[0]; AdvancedMedia-Choice 'audioPlayer' $Providers[1]
    Text 'audioBufferLatency' ([string]$Latency); Text 'audioBufferLength' ([string]$Length)
    $null=AdvancedMedia-Page 'advancedVideo'; AdvancedMedia-Choice 'videoProvider' $Providers[2]
    return Wait-State {param($s) $s.fields.apply_enabled}
}
function AdvancedMedia-TraceRows {
    $path=Join-Path $outputPath 'advanced-media-perf/trace.ndjson'
    if(!(Test-Path -LiteralPath $path)) {throw 'Real audio perf trace artifact missing.'}
    $stream=[IO.FileStream]::new($path,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader=[IO.StreamReader]::new($stream,[Text.Encoding]::UTF8)
    try {$raw=$reader.ReadToEnd()} finally {$reader.Dispose()}
    $end=$raw.LastIndexOf("`n")
    if($end -lt 0) {return @()}
    $complete=$raw.Substring(0,$end+1)
    [IO.File]::WriteAllText((Join-Path $outputPath 'advanced-media-runtime-trace.ndjson'),$complete,[Text.UTF8Encoding]::new($false))
    return @($complete -split "`n" | Where-Object {$_} | ForEach-Object {$_ | ConvertFrom-Json} | Where-Object name -ceq 'audio_output_snapshot')
}
function AdvancedMedia-Play([int] $Latency,[string] $Case,[int] $FirstMs=1000,[int] $ExpectedLength=3) {
    $before=@(AdvancedMedia-TraceRows).Count
    AudioPlayback-Play 'audioBegin' $FirstMs ($FirstMs+500) $Case
    $rows=@(AdvancedMedia-TraceRows | Select-Object -Skip $before)
    $submitted=@($rows | Where-Object {$_.payload.backend -ceq 'xaudio2' -and $_.payload.submitted_frames -gt 0})
    $frames=$Latency*48
    if($submitted.Count -eq 0 -or @($submitted | Where-Object {$_.payload.submitted_frames -eq $frames -and $_.payload.source_rate_hz -eq 48000}).Count -eq 0 -or @($submitted | Where-Object {$_.payload.submitted_frames -gt $frames}).Count -gt 0) {throw 'Real XAudio2 output did not submit PCM buffers at the configured latency.'}
    $queue=@($rows | Where-Object {$_.payload.backend -ceq 'xaudio2' -and $null -ne $_.payload.queued_buffers})
    if($queue.Count -eq 0 -or @($queue | Where-Object {$_.payload.queued_buffers -lt 0 -or $_.payload.queued_buffers -gt $ExpectedLength}).Count -gt 0 -or @($queue | Where-Object {$_.payload.queued_buffers -eq $ExpectedLength}).Count -eq 0) {throw 'Real XAudio2 queue did not reach and obey the configured buffer-slot length.'}
    $rows | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath ($Case+'Output.json')) -Encoding utf8NoBOM
}
function AdvancedMedia-OpenMedia([string] $Menu,[string] $Item,[switch] $DriveRoot) {
    $case=$null
    $s=Wait-State {param($s) !$s.open -and !$s.confirm -and $s.commands_ready}
    $oldGeneration=if($Menu -ceq 'audioMenu') {$s.advanced_media_runtime.audio_generation} else {$s.advanced_media_runtime.video_generation}
    AudioPlayback-Menu $Menu $Item
    $picker=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    $file=[IO.Path]::GetFullPath((Join-Path $outputPath 'media.mkv'))
    if($DriveRoot) {
        $root=[IO.Path]::GetPathRoot($outputPath)
        if($env:AEGISUB_GACUI_DRIVE_ROOT_FIXTURE -cne $root -or !(Test-Path -LiteralPath (Join-Path $root 'isolated-subst-fixture.txt') -PathType Leaf)) {throw 'Drive-root picker trial requires the explicit isolated temporary mount.'}
        $file=Join-Path $root 'root-fixture.mkv'
        Copy-Item -LiteralPath (Join-Path $outputPath 'media.mkv') -Destination $file
        Text 'fileName' $root; Click 'fileAccept'
        $picker=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.file_folder -ceq $root.TrimEnd('\')}
    }
    $mediaDirectory=[IO.Path]::GetDirectoryName($file)
    if($null -eq $picker.file_folder -or $picker.file_folder -isnot [string]) {throw 'Stock picker folder must be an observed string, including its explicit empty SDK root.'}
    $rawFolder=[string]$picker.file_folder
    $sdkRoot=$rawFolder -ceq ''
    $folder=if($sdkRoot) {''} elseif($DriveRoot) {$root} else {[IO.Path]::GetFullPath($rawFolder)}
    # First opens and the audio reopen deliberately use fully-qualified input,
    # including after the picker remembers a non-root directory. Keep the video
    # reopen relative so this same real-media workflow covers both contracts.
    $relativeReopen=$script:advancedMediaOpenCount -eq 3
    if($DriveRoot) {
        $inputName=[IO.Path]::GetFileName($file)
    } elseif($relativeReopen) {
        if($sdkRoot -or ![string]::Equals($folder.TrimEnd('\','/'),$mediaDirectory.TrimEnd('\','/'),[StringComparison]::OrdinalIgnoreCase)) {throw 'Relative reopen must start in the observed real media directory.'}
        $inputName='media.mkv'
    } else {
        if($script:advancedMediaOpenCount -eq 2 -and ($sdkRoot -or ![string]::Equals($folder.TrimEnd('\','/'),$mediaDirectory.TrimEnd('\','/'),[StringComparison]::OrdinalIgnoreCase))) {throw 'Absolute audio reopen must retain the observed non-root media directory.'}
        $inputName=$file
    }
    Text 'fileName' $inputName; Key 'fileName' 'F12'
    $s=Wait-State {param($s) $s.file_open -and $s.file_active -and !$s.file_loading -and $s.file_text -ceq $inputName -and $s.file_parsed_names.Count -eq 1 -and $s.file_parsed_names[0] -ceq $inputName -and $s.file_accept_enabled -and $s.file_accept_visually_enabled}
    if($null -eq $s.file_folder -or $s.file_folder -isnot [string]) {throw 'Stock picker folder observation lost its string value.'}
    $finalRawFolder=[string]$s.file_folder
    $finalFolder=if($finalRawFolder -ceq '') {''} elseif($DriveRoot -and $finalRawFolder -ceq $root.TrimEnd('\')) {$root} else {[IO.Path]::GetFullPath($finalRawFolder)}
    if(($sdkRoot -ne ($finalRawFolder -ceq '')) -or ![string]::Equals($folder,$finalFolder,[StringComparison]::OrdinalIgnoreCase)) {throw 'Stock picker folder changed during filename preparation.'}
    $resolved=if([IO.Path]::IsPathRooted($s.file_parsed_names[0])) {
        [IO.Path]::GetFullPath([string]$s.file_parsed_names[0])
    } else {
        if($sdkRoot) {throw 'An explicit SDK root must use the rooted generated media input.'}
        [IO.Path]::GetFullPath([string]$s.file_parsed_names[0],$finalFolder)
    }
    if(![string]::Equals($resolved,$file,[StringComparison]::OrdinalIgnoreCase) -or !(Test-Path -LiteralPath $resolved -PathType Leaf)) {throw 'Independent picker folder/raw-name resolution does not reach the generated real media.'}
    $script:advancedMediaOpenCount++
    [ordered]@{raw_input=$inputName;picker_folder=$finalRawFolder;folder_is_sdk_root=$sdkRoot;resolved_media=$resolved;expected_media=$file;state=$s} | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('AdvancedMediaNativePickerReady'+$script:advancedMediaOpenCount+'.json')) -Encoding utf8NoBOM
    if($DriveRoot -and ([string]::Equals($s.drive_relative_probe,$file,[StringComparison]::OrdinalIgnoreCase) -or !$s.process_directory.StartsWith($root,[StringComparison]::OrdinalIgnoreCase))) {throw 'Drive-root trial must distinguish the actual nested per-drive working directory from the selected root.'}
    $acceptBefore=$s.file_accept_before; $acceptAfter=$s.file_accept_after
    Click 'fileAccept'
    $s=Wait-State {param($s) $s.file_accept_before -eq ($acceptBefore+1) -and $s.file_accept_after -eq ($acceptAfter+1) -and !$s.file_open -and !$s.audio_playback.opening -and !$s.video.opening -and $(if($Menu -ceq 'audioMenu') {$s.audio_playback.loaded -and $s.advanced_media_runtime.audio_generation -gt $oldGeneration} else {$s.video.loaded -and $s.video.drawn -and $s.advanced_media_runtime.video_generation -gt $oldGeneration})}
    if($s.file_full_paths.Count -ne 1 -or ![string]::Equals([string]$s.file_full_paths[0],$file,[StringComparison]::OrdinalIgnoreCase)) {throw 'Actual stock picker result differs from the independently resolved real media path.'}
    if($DriveRoot) {Preferences-Evidence 'FilePickerDriveRootBasenameIgnoresPerDriveWorkingDirectory' $s}
    if($Menu -ceq 'videoMenu' -and $s.video.scene_available) {
        $s=Wait-State {param($s) $s.confirm -or (!$s.video.scene_pending -and $s.video.scene_outcome -ne 0)}
        if($s.video.scene_outcome -eq 2) {throw ('Automatic SceneChange failed while opening advanced media: '+$s.video.scene_error)}
    }
    if($s.confirm) {
        if(!$s.notification_text.StartsWith("Generate keyframes?`n",[StringComparison]::Ordinal) -or !$s.notification_text.Contains('No cached SceneChange keyframe file was found for this video.') -or !$s.targets.confirmNo) {throw 'Unexpected media-open modal interaction blocks the advanced media workflow.'}
        $script:advancedSceneChangePromptCount++
        $case='AdvancedMediaNativeSceneChangePromptRejected'+$script:advancedSceneChangePromptCount
        $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($case+'Before.json')) -Encoding utf8NoBOM
        Click 'confirmNo'
    }
    $s=Wait-State {param($s) !$s.confirm -and $s.commands_ready -and $s.owner_enabled -and !$s.audio_playback.opening -and !$s.video.opening -and !$s.video.scene_pending}
    if($case) {Preferences-Evidence $case $s}
    return $s
}
function AdvancedMedia-Runtime($State,[string] $Audio,[string] $Video) {
    $r=$State.advanced_media_runtime
    if(($r.audio_preferred -replace '[^a-zA-Z0-9]','').ToLowerInvariant() -cne $Audio -or ($r.video_preferred -replace '[^a-zA-Z0-9]','').ToLowerInvariant() -cne $Video -or !$r.audio_selected -or !$r.video_selected -or !$r.video_decoder -or $State.audio_playback.rate -ne 48000 -or $State.audio_playback.samples -ne 384000 -or $State.video.frames -ne 200 -or $State.video.provider -ceq 'Dummy') {throw 'Real provider selection report, actual video decoder or PCM/FFV1 metadata differs.'}
    if(($r.audio_selected -replace '[^a-zA-Z0-9]','').ToLowerInvariant() -cne $Audio -or ($r.video_selected -replace '[^a-zA-Z0-9]','').ToLowerInvariant() -cne $Video) {throw 'Requested real factory provider did not open this representative media.'}
}
function AdvancedMedia-DraftUnchanged($State,$Baseline,[string[]] $Events) {
    Autosave-Unchanged $State (Autosave-Snapshot $Baseline)
    if(!$State.draft -or ($State.events -join "`n") -cne ($Events -join "`n") -or
        ($State.owner_fields | ConvertTo-Json -Compress) -cne ($Baseline.owner_fields | ConvertTo-Json -Compress) -or
        ($State.body_caret -join ',') -cne ($Baseline.body_caret -join ',') -or ($State.selection -join ',') -cne ($Baseline.selection -join ',') -or
        $State.modified -ne $Baseline.modified -or $State.can_undo -ne $Baseline.can_undo -or $State.can_redo -ne $Baseline.can_redo -or
        $State.revision -ne $Baseline.revision -or $State.committed_revision -ne $Baseline.committed_revision -or $State.active -ne $Baseline.active -or $State.anchor -ne $Baseline.anchor) {throw 'Advanced media workflow altered committed Unicode body/history or pending timing/metadata/caret/selection.'}
}
function Run-AdvancedMedia {
    $result.screenshots=@()
    $script:advancedSceneChangePromptCount=0
    $script:advancedMediaOpenCount=0
    $unknown=@('unknown-audio-provider-Ω','unknown-audio-player-Ω','unknown-video-provider-Ω')
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    AdvancedMedia-Values $s $unknown 137 7 -Disk
    if($s.audio_playback.loaded -or $s.video.loaded) {throw 'Advanced media trial must start without media.'}
    $s=AdvancedMedia-Page
    if(!$s.options.advanced_media.buffer_available) {throw 'Advanced media XAudio2 trial requires the real buffer capability.'}
    Check-Readonly $s
    $ffAudio=AdvancedMedia-Id $s 'audioProvider' 'ffmpegsource'
    $lsAudio=AdvancedMedia-Id $s 'audioProvider' 'lsmasnative'
    $player=AdvancedMedia-Id $s 'audioPlayer' 'xaudio2'
    $ffVideo=AdvancedMedia-Id $s 'videoProvider' 'ffmpegsource'
    $lsVideo=AdvancedMedia-Id $s 'videoProvider' 'lsmasnative'
    for($i=0;$i -lt 3;$i++) {
        $name=@('audioProvider','audioPlayer','videoProvider')[$i]
        $choice=$s.fields.advanced_media_choices.$name
        if($choice.index -ne -1 -or $choice.text -cne $unknown[$i] -or @($choice.items | Where-Object id -ceq $unknown[$i]).Count -ne 0) {throw 'Unknown stored value must remain visible and unselected without polluting factory choices.'}
    }
    $s=CommandsBar-Capture 'AdvancedMediaNativeAudioFactoryChoicesAndBufferControls' 'audioProvider'
    Preferences-Evidence 'AdvancedMediaNativeAudioFactoryChoicesAndBufferControls' $s
    $s=AdvancedMedia-Page 'advancedVideo'
    $s=CommandsBar-Capture 'AdvancedMediaNativeVideoFactoryChoicesAndFixedSubtitleProvider' 'videoProvider'
    Preferences-Evidence 'AdvancedMediaNativeVideoFactoryChoicesAndFixedSubtitleProvider' $s
    $configBefore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $hotkeysBefore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))
    $s=Select-Page 0; Text 'findHistory' '17'; Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled}
    AdvancedMedia-Values $s $unknown 137 7 -Disk
    $diff=Preferences-ConfigDiff $configBefore ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    if($diff.Count -ne 1 -or $diff[0].path -cne '/Limits/Find Replace') {throw 'Unrelated Apply silently normalized unknown provider/player preferences.'}
    Preferences-Evidence 'AdvancedMediaUnknownSeedSurvivesUnrelatedApply' $s
    $configBefore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $null=AdvancedMedia-Page
    foreach($case in @(@('audioBufferLatency','0'),@('audioBufferLatency','1001'),@('audioBufferLatency','bad'),@('audioBufferLength','0'),@('audioBufferLength','101'),@('audioBufferLength','3.5'),@('audioBufferLatency',''),@('audioBufferLength',''))) {
        $restored=$(if($case[0] -ceq 'audioBufferLatency') {'137'} else {'7'})
        Text $case[0] $case[1]; Key $case[0] 'Enter'
        $s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.fields.accept_enabled -and @($s.previews | Where-Object name -ceq $case[0])[0].value -ceq $case[1]}
        Click 'apply'; Click 'accept'; $s=Wait-State {param($s) $s.open -and !$s.fields.accept_enabled}
        AdvancedMedia-Values $s $unknown 137 7
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $configBefore) {throw 'Rejected buffer boundary changed persisted configuration bytes.'}
        Preferences-Evidence ('AdvancedMediaInvalidBufferRejected'+$case[0]+$(if($case[1] -ceq '') {'Empty'} elseif($case[1] -ceq '0') {'BelowMinimum'} elseif($case[1] -in @('1001','101')) {'AboveMaximum'} else {'NonInteger'})) $s
        Text $case[0] $restored
        $s=Wait-State {param($s) $s.layout_ready -and $s.fields.accept_enabled -and @($s.previews | Where-Object name -ceq $case[0])[0].value -ceq $restored}
    }
    foreach($case in @(@('audioBufferLatency','1'),@('audioBufferLatency','1000'),@('audioBufferLength','1'),@('audioBufferLength','100'))) {
        $restored=$(if($case[0] -ceq 'audioBufferLatency') {'137'} else {'7'})
        Text $case[0] $case[1]
        $s=Wait-State {param($s) $s.fields.accept_enabled -and @($s.previews | Where-Object name -ceq $case[0])[0].value -ceq $case[1]}
        Key $case[0] $(if($case[1] -ceq '1') {'Down'} else {'Up'})
        $before=$s.capture_native.key_ups; Key $case[0] 'F12'
        $s=Wait-State {param($s) $s.capture_native.key_ups -gt $before}
        if(@($s.previews | Where-Object name -ceq $case[0])[0].value -cne $case[1]) {throw 'Buffer spinner crossed its exact accepted boundary.'}
        Preferences-Evidence ('AdvancedMediaAcceptedBoundary'+$case[0]+$(if($case[1] -ceq '1') {'Minimum'} else {'Maximum'})) $s
        Text $case[0] $restored
        $s=Wait-State {param($s) $s.layout_ready -and $s.fields.accept_enabled -and @($s.previews | Where-Object name -ceq $case[0])[0].value -ceq $restored}
    }
    $s=CommandsBar-Capture 'AdvancedMediaNativeAudioAcceptedBufferBoundaries' 'audioBufferLatency'
    Preferences-Evidence 'AdvancedMediaNativeAudioAcceptedBufferBoundaries' $s
    $first=@($ffAudio,$player,$lsVideo)
    $null=AdvancedMedia-Edit $first 23 4; Click 'cancel';$s=Wait-State {param($s) !$s.open}
    AdvancedMedia-Values $s $unknown 137 7 -Disk
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $configBefore) {throw 'Cancel wrote advanced preference bytes.'}
    Preferences-Evidence 'AdvancedMediaCancelPreservesUnknownValuesAndExactConfigBytes' $s
    $null=AdvancedMedia-Edit $first 23 4;Click 'apply'
    $s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    AdvancedMedia-Values $s $first 23 4 -Disk
    if($s.audio_playback.loaded -or $s.video.loaded) {throw 'Preferences Apply opened unloaded media.'}
    $diff=Preferences-ConfigDiff $configBefore ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    $allowed=@(('/Audio'+'/Provider'),('/Audio'+'/Player'),('/Video'+'/Provider'),('/Player/Audio/DirectSound/'+'Buffer Latency'),('/Player/Audio/DirectSound/'+'Buffer Length'))
    if($diff.Count -ne 5 -or @($diff | Where-Object {$_.path -cnotin $allowed}).Count -ne 0 -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) -cne $hotkeysBefore) {throw 'Apply omitted an intended advanced key or wrote outside the exact five-key scope/Hotkeys.'}
    $diff | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'advanced-media-apply-diff.json') -Encoding utf8NoBOM
    Preferences-Evidence 'AdvancedMediaApplyExactFiveKeyScopeAndUnloadedMediaPreserved' $s
    $null=AdvancedMedia-Edit $first 31 3; Click 'accept'; $s=Wait-State {param($s) !$s.open}
    AdvancedMedia-Values $s $first 31 3 -Disk
    $s=CommandsBar-Restart 'advanced-media-edited'; AdvancedMedia-Values $s $first 31 3 -Disk
    Preferences-Evidence 'AdvancedMediaOkFreshRestartPersistsFiveValues' $s
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'input.ass');Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    $s=AdvancedMedia-OpenMedia 'audioMenu' 'audioOpen'
    $s=AdvancedMedia-OpenMedia 'videoMenu' 'videoOpen'
    AdvancedMedia-Runtime $s 'ffmpegsource' 'lsmasnative'
    AdvancedMedia-Play 31 'AdvancedMediaRealSelectedProvidersAndXAudio2BufferLatency'
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'body' 'Provider draft Ω😀 café';Text 'actor' 'Provider actor Ω😀';Text 'effect' 'Effect café';Text 'layer' '-';Text 'margin' 'oops'
    $draft=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:01.37' -and $s.owner_fields.end -ceq '0:00:04.29' -and $s.owner_fields.body -ceq 'Provider draft Ω😀 café' -and $s.owner_fields.effect -ceq 'Effect café' -and $s.owner_fields.actor -ceq 'Provider actor Ω😀' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops'}
    $unrefreshedDraft=$draft
    $sameModeCycle={
        param($state)
        if(!$state.draft) {throw 'Native time display mode cycle committed the pending timing draft.'}
        foreach($field in @('events','source_events','revision','committed_revision','modified','can_undo','can_redo','active','anchor','source','body_caret','selection')) {
            if((ConvertTo-Json -InputObject $state.$field -Depth 30 -Compress) -cne (ConvertTo-Json -InputObject $unrefreshedDraft.$field -Depth 30 -Compress)) {throw ('Native time mode refresh changed complete committed document/history/caret field: '+$field)}
        }
        foreach($field in @('actor','effect','layer','margin','body')) {
            if($state.owner_fields.$field -cne $unrefreshedDraft.owner_fields.$field) {throw ('Native time mode refresh changed pending metadata or committed Unicode body: '+$field)}
        }
        if(($state.grid.document_ids -join ',') -cne ($unrefreshedDraft.grid.document_ids -join ',') -or ($state.grid.selected -join ',') -cne ($unrefreshedDraft.grid.selected -join ',')) {throw 'Native time mode refresh changed line identity or selection.'}
    }
    Click 'modeExact'
    $exactDraft=Wait-State {param($s) $s.time_mode -eq 1 -and $s.time_fields.start -ceq '0:00:01.370' -and $s.time_fields.end -ceq '0:00:04.290' -and $s.time_fields.duration -ceq '0:00:02.920'}
    & $sameModeCycle $exactDraft
    Click 'modeAss'
    $draft=Wait-State {param($s) $s.time_mode -eq 0 -and $s.time_fields.start -ceq '0:00:01.37' -and $s.time_fields.end -ceq '0:00:04.29' -and $s.time_fields.duration -ceq '0:00:02.92'}
    & $sameModeCycle $draft
    if(($draft.owner_fields | ConvertTo-Json -Compress) -cne ($unrefreshedDraft.owner_fields | ConvertTo-Json -Compress)) {throw 'Returning to ASS time display changed the complete owner input fields.'}
    Preferences-Evidence 'AdvancedMediaNativeModeCycleEstablishesExactDerivedDurationWithoutCommittingDraft' $draft
    $events=@(Get-Content -LiteralPath (Join-Path $outputPath 'input.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $events[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Provider draft Ω😀 café'
    if(($draft.events -join "`n") -cne ($events -join "`n") -or !$draft.modified -or !$draft.can_undo -or $draft.can_redo -or $draft.committed_revision -ne $draft.revision -or ($draft.body_caret -join ',') -cne '0,23,0,23' -or ($draft.selection -join ',') -cne '23,23,23') {throw 'Independent baseline must contain committed Unicode body and undo history while timing/actor/effect/layer/margin remain pending.'}
    Preferences-Evidence 'AdvancedMediaCommittedBodyAndPendingMetadataBaseline' $draft
    $runtime=$draft.advanced_media_runtime
    $second=@($lsAudio,$player,$ffVideo)
    $null=AdvancedMedia-Edit $second 29 4;Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    AdvancedMedia-DraftUnchanged $s $draft $events
    if($s.advanced_media_runtime.audio_generation -ne $runtime.audio_generation -or $s.advanced_media_runtime.video_generation -ne $runtime.video_generation) {throw 'Advanced Apply replaced already loaded media.'}
    AdvancedMedia-Runtime $s 'ffmpegsource' 'lsmasnative'
    Click 'cancel';$s=Wait-State {param($s) !$s.open};AdvancedMedia-DraftUnchanged $s $draft $events
    AdvancedMedia-Play 31 'AdvancedMediaLoadedMediaContinuesWithExistingPlayerAfterApply' 1370
    $s=AdvancedMedia-OpenMedia 'audioMenu' 'audioOpen'
    $s=AdvancedMedia-OpenMedia 'videoMenu' 'videoOpen'
    AdvancedMedia-Runtime $s 'lsmasnative' 'ffmpegsource';AdvancedMedia-DraftUnchanged $s $draft $events
    AdvancedMedia-Play 29 'AdvancedMediaNextOpenUsesNewProviderPreferencesAndBufferLatency' 1370 4
    if($env:AEGISUB_GACUI_DRIVE_ROOT_FIXTURE) {$s=AdvancedMedia-OpenMedia 'audioMenu' 'audioOpen' -DriveRoot;AdvancedMedia-DraftUnchanged $s $draft $events}
    $null=AdvancedMedia-Edit $first 17 2;$s=Wait-State {param($s) $s.fields.apply_enabled};$generation=$s.generation
    $pending=@($s.previews | Where-Object {$_.name -in @('audioProvider','audioPlayer','audioBufferLatency','audioBufferLength','videoProvider')} | Select-Object name,value) | ConvertTo-Json -Compress
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.fields.apply_enabled};AdvancedMedia-DraftUnchanged $s $draft $events
    AdvancedMedia-Values $s $second 29 4 -Disk
    if($s.generation -ne $generation -or (@($s.previews | Where-Object {$_.name -in @('audioProvider','audioPlayer','audioBufferLatency','audioBufferLength','videoProvider')} | Select-Object name,value) | ConvertTo-Json -Compress) -cne $pending) {throw 'Restore No reopened Preferences or discarded pending edits.'}
    Preferences-Evidence 'AdvancedMediaRestoreNoPreservesPendingPreferenceAndComplexOwnerDrafts' $s
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    AdvancedMedia-Values $s @('ffmpegsource','XAudio2','ffmpegsource') 100 5 -Disk;AdvancedMedia-DraftUnchanged $s $draft $events
    AdvancedMedia-Runtime $s 'lsmasnative' 'ffmpegsource'
    Click 'cancel';$s=Wait-State {param($s) !$s.open};AdvancedMedia-DraftUnchanged $s $draft $events
    $s=AdvancedMedia-Page;AdvancedMedia-Values $s @('ffmpegsource','XAudio2','ffmpegsource') 100 5 -Disk;AdvancedMedia-DraftUnchanged $s $draft $events
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    Preferences-Evidence 'AdvancedMediaRestoreYesImmediateDefaultsSurviveCancelAndReopenWithoutReplacingMediaOrDraft' $s
    $cleanupBefore=$s
    Click 'discardDraft'
    $s=Wait-State {param($s) !$s.draft -and $s.owner_fields.start -ceq '0:00:01.00' -and $s.owner_fields.end -ceq '0:00:04.00' -and $s.owner_fields.actor -ceq 'Actor' -and $s.owner_fields.effect -ceq '' -and $s.owner_fields.layer -ceq '0' -and $s.owner_fields.margin -ceq '0' -and $s.owner_fields.body -ceq 'Provider draft Ω😀 café'}
    foreach($field in @('events','source_events','revision','committed_revision','modified','can_undo','can_redo','active','anchor','source')) {
        if((ConvertTo-Json -InputObject $s.$field -Depth 30 -Compress) -cne (ConvertTo-Json -InputObject $cleanupBefore.$field -Depth 30 -Compress)) {throw ('Explicit cleanup discard changed committed document/history field: '+$field)}
    }
    if(($s.grid.document_ids -join ',') -cne ($cleanupBefore.grid.document_ids -join ',') -or ($s.grid.selected -join ',') -cne ($cleanupBefore.grid.selected -join ',')) {throw 'Explicit cleanup discard changed committed line identity or selection.'}
    Preferences-Evidence 'AdvancedMediaExplicitNativeCleanupDiscardPreservesCommittedUnicodeBodyHistoryAndSelection' $s
    $s=CommandsBar-Restart 'advanced-media-restored'
    AdvancedMedia-Values $s @('ffmpegsource','XAudio2','ffmpegsource') 100 5 -Disk
    if($s.audio_playback.loaded -or $s.video.loaded -or $s.draft) {throw 'Restored process restart must not resurrect media sessions or unsaved owner drafts.'}
    Preferences-Evidence 'AdvancedMediaRestoreDefaultsSurviveFreshProcessRestart' $s
    CommandsBar-Finish
    $result.status='passed';$result.normal_exit=$true
}
