if ($AudioPlayback) {
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    if (!$config.ContainsKey('App')) {$config.App=@{}}
    if (!$config.App.ContainsKey('Auto')) {$config.App.Auto=@{}}
    $config.App['Hotkey Migrations']=@('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','duplicate -> split') | ForEach-Object { @{string=$_} }
    $config.App.Auto.Save=$false; $config.App.Auto['Save on Every Change']=$false
    if (!$config.ContainsKey('Video')) {$config.Video=@{}}
    if(!$config.ContainsKey('Subtitle')) {$config.Subtitle=@{}}
    if(!$config.Subtitle.ContainsKey('Edit Box')) {$config.Subtitle['Edit Box']=@{}}
    $config.Subtitle['Edit Box']['Command Buttons']=@{Enabled=$true;Commands=@(@{string='video/frame/next|Next frame audition'},@{string='video/frame/prev|Previous frame audition'})}
    $config.Video['Open Audio']= $false
    if (!$config.ContainsKey('Audio')) {$config.Audio=@{}}
    $config.Audio.Player='XAudio2'
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $audioPlaybackHotkeyMap=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) | ConvertFrom-Json -AsHashtable
    $audioPlaybackHotkeyMap.Video=@{'video/frame/next'=@('Right');'video/frame/prev'=@('Left')}
    $audioPlaybackHotkeyMap | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $ffmpeg=(Get-Command ffmpeg -ErrorAction Stop).Source
    $start=[Diagnostics.ProcessStartInfo]::new($ffmpeg)
    $start.WorkingDirectory=$outputPath; $start.UseShellExecute=$false; $start.CreateNoWindow=$true
    $start.RedirectStandardError=$true; $start.RedirectStandardOutput=$true
    foreach($arg in @('-nostdin','-y','-f','lavfi','-i','testsrc2=size=640x360:rate=25:duration=8','-f','lavfi','-i','sine=frequency=440:sample_rate=48000:duration=8','-map','0:v','-map','1:a','-c:v','ffv1','-c:a','pcm_s16le','media.mkv','-map','1:a','-c:a','pcm_s16le','audio.wav')) {$start.ArgumentList.Add($arg)}
    $media=[Diagnostics.Process]::new(); $media.StartInfo=$start
    try {
        if(!$media.Start()) {throw 'Could not generate real audio/video fixture.'}
        $stderr=$media.StandardError.ReadToEndAsync(); $stdout=$media.StandardOutput.ReadToEndAsync()
        if(!$media.WaitForExit(30000)) {$media.Kill($true);$null=$media.WaitForExit(3000);throw 'Real fixture generation exceeded 30 seconds.'}
        [IO.File]::WriteAllText((Join-Path $outputPath 'ffmpeg-fixture.log'),$stderr.GetAwaiter().GetResult())
        if($media.ExitCode -ne 0) {throw 'Real fixture generation failed.'}
    } finally {$media.Dispose()}
    $wav=[IO.File]::ReadAllBytes((Join-Path $outputPath 'audio.wav')); $offset=12;$dataOffset=0;$dataBytes=0
    while($offset+8 -le $wav.Length) {
        $chunk=[Text.Encoding]::ASCII.GetString($wav,$offset,4);$bytes=[BitConverter]::ToUInt32($wav,$offset+4)
        if($chunk -ceq 'fmt ') {if([BitConverter]::ToUInt16($wav,$offset+8) -ne 1 -or [BitConverter]::ToUInt16($wav,$offset+10) -ne 1 -or [BitConverter]::ToUInt32($wav,$offset+12) -ne 48000 -or [BitConverter]::ToUInt16($wav,$offset+22) -ne 16) {throw 'Generated WAV must be mono signed16 PCM at 48000Hz.'}}
        if($chunk -ceq 'data') {$dataOffset=$offset+8;$dataBytes=$bytes;break}
        $offset+=8+$bytes+($bytes%2)
    }
    if($dataBytes -ne 768000 -or $dataOffset+$dataBytes -gt $wav.Length) {throw 'Generated WAV does not contain exactly eight seconds of PCM.'}
    $pcmMin=32767;$pcmMax=-32768
    for($i=$dataOffset;$i -lt $dataOffset+$dataBytes;$i+=2) {$sample=[BitConverter]::ToInt16($wav,$i);$pcmMin=[Math]::Min($pcmMin,$sample);$pcmMax=[Math]::Max($pcmMax,$sample)}
    if($pcmMin -ge 0 -or $pcmMax -le 0) {throw 'Real WAV fixture is silent or lacks bipolar PCM.'}
    [ordered]@{video='media.mkv';width=640;height=360;fps=25;frames=200;duration_ms=8000;audio='audio.wav';sample_rate=48000;samples=384000;frequency_hz=440;pcm_min=$pcmMin;pcm_max=$pcmMax;player='XAudio2'} | ConvertTo-Json | Set-Content (Join-Path $outputPath 'media-fixture.json') -Encoding utf8NoBOM
}
function AudioPlayback-Page {
    $null=Open-Preferences; Click 'page:audio'
    return Wait-State {param($s) $s.open -and $s.layout_ready -and $s.targets.audioPlayBefore -and $s.targets.audioPlayEnd}
}
$script:audioPlaybackControls=@('audioPlayBefore','audioPlayAfter','audioPlayBegin','audioPlayEnd')
function AudioPlayback-Options($State,[int[]] $Lengths,[bool] $Step,[switch] $Disk) {
    if(($State.options.audio_playback_lengths -join ',') -cne ($Lengths -join ',') -or $State.options.audio_when_video_stepping -ne $Step) {throw 'Active audio playback options differ from the literal expected values.'}
    if($Disk) {
        $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
        for($i=0;$i -lt 4;$i++) {
            $node=$config
            foreach($segment in $script:audioPlaybackKeys[$i].Split('/')) {if(!$node.ContainsKey($segment)) {throw 'Stored audio option key is missing.'};$node=$node[$segment]}
            if($node -ne $Lengths[$i]) {throw 'Stored audio duration differs.'}
        }
        if($config.Audio['Plays When Stepping Video'] -ne $Step) {throw 'Stored step audio toggle differs.'}
    }
}
function AudioPlayback-Edit([int[]] $Lengths,[bool] $Step) {
    for($i=0;$i -lt 4;$i++) {Text $script:audioPlaybackControls[$i] ([string]$Lengths[$i])}
    $s=Wait-State {param($s) $s.open}
    $toggle=@($s.previews | Where-Object name -ceq 'audioWhenVideoStepping')[0]
    if(($toggle.value -ceq 'true') -ne $Step) {Click 'audioWhenVideoStepping'}
    return Wait-State {param($s) $s.fields.apply_enabled}
}
function AudioPlayback-ClickMenuLeaf([string] $Item) {
    $resolved=@{}
    $null=Wait-State {
        param($s)
        if(!$s.geometry_ready -or $null -eq $s.targets.$Item) {return $false}
        $target=$s.targets.$Item
        $tree=(Request 'Controls') | ConvertFrom-Json
        if($tree.WindowManagement -cne 'MultiWindow') {throw 'Expected the actual native multi-window menu tree.'}
        $windows=@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups)
        $matches=[Collections.Generic.List[object]]::new()
        foreach($window in $windows) {
            if(!$window -or $window.title -cne $target.window_title) {continue}
            if(!$window.windowId -or !$window.composition) {throw 'Actual menu candidate lacks its native window identity or composition.'}
            $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($window.composition)
            $found=$false
            while($pending.Count) {
                $node=$pending.Pop();$b=$node.bounds;$expected=$target.bounds
                if($b.x1 -eq $expected.x1 -and $b.y1 -eq $expected.y1 -and $b.x2 -eq $expected.x2 -and $b.y2 -eq $expected.y2) {$found=$true;break}
                foreach($child in $node.children) {$pending.Push($child)}
            }
            if($found) {$matches.Add($window)}
        }
        if($matches.Count -gt 1) {throw 'Actual menu geometry matches multiple native windows.'}
        if($matches.Count -eq 0) {return $false}
        $resolved.id=[string]$matches[0].windowId;$resolved.target=$target;return $true
    }
    $target=$resolved.target
    $null=Request 'IO' $resolved.id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function AudioPlayback-Menu([string] $Menu,[string] $Item) {
    Click $Menu; AudioPlayback-ClickMenuLeaf $Item
}
function AudioPlayback-OpenMedia([string] $Menu,[string] $Item,[string] $File) {
    AudioPlayback-Menu $Menu $Item
    $null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath $File); Click 'fileAccept'
    return Wait-State {param($s) !$s.file_open -and !$s.audio_playback.opening -and !$s.video.opening -and $(if($Menu -ceq 'audioMenu') {$s.audio_playback.loaded} else {$s.video.loaded -and $s.video.drawn})}
}
function AudioPlayback-Log {
    $path=Join-Path $outputPath 'audio-playback-observations.jsonl'
    $raw=Read-SharedText $path
    $lastNewline=$raw.LastIndexOf("`n")
    if($lastNewline -lt 0) {return @()}
    $complete=$raw.Substring(0,$lastNewline+1)
    return @($complete -split "`n" | Where-Object {$_} | ForEach-Object {$_ | ConvertFrom-Json})
}
function AudioPlayback-Play([string] $Target,[int] $FirstMs,[int] $EndMs,[string] $Id) {
    $s=Wait-State {param($s) !$s.open -and !$s.audio_playback.opening -and !$s.audio_playback.stopping}
    $s=AudioPlayback-Barrier
    $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'Before.json')) -Encoding utf8NoBOM
    $before=[uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum
    $owner=Autosave-Snapshot $s
    Click $Target
    $first=[int64]($FirstMs*48);$end=[int64]($EndMs*48)
    $s=Wait-State {param($s) $s.audio_playback.id -gt $before -and $s.audio_playback.first -eq $first -and $s.audio_playback.end -eq $end -and ($s.audio_playback.playing -or $s.audio_playback.completed)}
    $playId=$s.audio_playback.id
    $progress=Wait-State {param($s) $s.audio_playback.id -eq $playId -and $s.audio_playback.playing -and $s.audio_playback.current -gt $first -and $s.audio_playback.current -le $end}
    Preferences-Evidence ($Id+'Started') $progress
    $completed=Wait-State {param($s) $s.audio_playback.id -eq $playId -and $s.audio_playback.completed -and !$s.audio_playback.playing -and !$s.audio_playback.starting -and $s.audio_playback.current -eq $end}
    Autosave-Unchanged $completed $owner
    Preferences-Evidence ($Id+'Completed') $completed
    Click 'audioStop'; $s=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting -and !$s.audio_playback.stopping}
    if($s.audio_playback.error) {throw ('Real section audition failed: '+$s.audio_playback.error)}
    Autosave-Unchanged $s $owner
    Preferences-Evidence $Id $s
}
function AudioPlayback-Barrier {
    $s=Wait-State {param($s) $true}
    if($s.open) {
        $before=$s.capture_native.key_ups;Key 'audioPlayBefore' 'F12'
        return Wait-State {param($s) $s.capture_native.key_ups -gt $before}
    }
    $before=$s.owner_key_sequence;Key 'finish' 'F12'
    return Wait-State {param($s) $s.owner_key_sequence -gt $before}
}
function AudioPlayback-NoPlay([string] $Target,[string] $Id) {
    $s=Wait-State {param($s) $true}; $before=[uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum
    $owner=Autosave-Snapshot $s; Click $Target; $s=AudioPlayback-Barrier
    if([uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum -ne $before -or (Autosave-Snapshot $s) -cne $owner) {throw 'Guarded playback dispatched audio or changed owner.'}
    Preferences-Evidence $Id $s
}
function Run-AudioPlayback {
    $result.screenshots=@()
    $s=Wait-State {param($s) !$s.open -and $s.commands_ready -and $s.geometry_ready}
    $initial=@($s.options.audio_playback_lengths);$initialStep=$s.options.audio_when_video_stepping
    $owner=Autosave-Snapshot $s;Click 'audioUnloadedGuard'
    $s=Wait-State {param($s) $null -ne $s.audio_unloaded_guard}
    $guard=$s.audio_unloaded_guard
    if($guard.loaded -or $guard.opening -or $guard.commands.Count -ne 4 -or @($guard.commands | Where-Object {$_.enabled -or !$_.recognized -or $_.before_id -ne $_.after_id}).Count -or $guard.before_id -ne $guard.after_id -or (Autosave-Snapshot $s) -cne $owner) {throw 'Real disabled command dispatch started audition without a loaded source.'}
    Preferences-Evidence 'AudioPlaybackNoLoadedAudioDoesNotDispatch' $s
    $s=AudioPlayback-Page
    $script:audioPlaybackKeys=@($script:audioPlaybackControls | ForEach-Object {$name=$_;@($s.previews | Where-Object name -ceq $name)[0].key})
    foreach($name in @('audioWhenVideoStepping','audioPlayBefore','audioPlayAfter','audioPlayBegin','audioPlayEnd')) {if(!@($s.previews | Where-Object name -ceq $name)[0].enabled) {throw 'Playback preference is not editable.'}}
    $s=CommandsBar-Capture 'AudioPlaybackEditableControls' 'audioPlayBefore';Preferences-Evidence 'AudioPlaybackEditableControls' $s
    $configBefore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    Text 'audioPlayBefore' '701'; Key 'audioPlayBefore' 'Up'
    $s=Wait-State {param($s) @($s.previews | Where-Object name -ceq 'audioPlayBefore')[0].value -ceq '702'}
    Key 'audioPlayBefore' 'Down';$s=Wait-State {param($s) @($s.previews | Where-Object name -ceq 'audioPlayBefore')[0].value -ceq '701'}
    Preferences-Evidence 'AudioPlaybackSpinnerNativeUpDownStepExactlyOnce' $s
    foreach($invalid in @(@('audioPlayBefore','-1'),@('audioPlayAfter','36001'),@('audioPlayBegin','not-a-number'),@('audioPlayEnd','3.5'))) {
        Text $invalid[0] $invalid[1]; Key $invalid[0] 'Enter'
        $s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.fields.accept_enabled -and @($s.previews | Where-Object name -ceq $invalid[0])[0].value -ceq $invalid[1]}
        Click 'apply';Click 'accept';$s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        AudioPlayback-Options $s $initial $initialStep
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $configBefore) {throw 'Invalid duration changed persistent configuration.'}
        Preferences-Evidence ('AudioPlaybackInvalidDurationRejected'+$invalid[0]) $s
        Text $invalid[0] '500'
    }
    $null=AudioPlayback-Edit @(701,1103,907,1209) (!$initialStep)
    AudioPlayback-Options (Wait-State {param($s) $true}) $initial $initialStep
    Click 'cancel';$s=Wait-State {param($s) !$s.open};AudioPlayback-Options $s $initial $initialStep
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $configBefore) {throw 'Cancel changed configuration bytes.'}
    Preferences-Evidence 'AudioPlaybackCancelPreservesActiveValuesAndConfigBytes' $s
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(701,1103,907,1209) $true;Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled};AudioPlayback-Options $s @(701,1103,907,1209) $true -Disk
    $afterApply=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $diff=Preferences-ConfigDiff $configBefore $afterApply
    $allowed=@($script:audioPlaybackKeys | ForEach-Object {'/'+$_})+@('/Audio/Plays When Stepping Video')
    $diff | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'audio-config-apply-diff.json') -Encoding utf8NoBOM
    if(@($diff | Where-Object {$_.path -cnotin $allowed}).Count -or $diff.Count -ne 5) {throw 'Audio Apply changed unrelated options or omitted one of five intended changes.'}
    Copy-Item (Join-Path $outputPath 'profile/user/config.json') (Join-Path $outputPath 'audio-config-after-apply.json')
    Preferences-Evidence 'AudioPlaybackApplyCommitsAllFiveValuesWithoutClosing' $s
    $null=AudioPlayback-Edit @(700,1000,9000,9000) $true;Click 'accept'
    $s=Wait-State {param($s) !$s.open};AudioPlayback-Options $s @(700,1000,9000,9000) $true -Disk
    $s=CommandsBar-Restart 'audio-edited';AudioPlayback-Options $s @(700,1000,9000,9000) $true -Disk
    Preferences-Evidence 'AudioPlaybackOkFreshRestartPersistsFiveValues' $s
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'input.ass');Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    $s=AudioPlayback-OpenMedia 'audioMenu' 'audioOpen' 'audio.wav'
    if($s.audio_playback.rate -ne 48000 -or $s.audio_playback.samples -ne 384000 -or !$s.audio_playback.provider) {throw 'Real WAV metadata differs from the generated fixture.'}
    AudioPlayback-Play 'audioBefore' 300 1000 'AudioPlaybackBeforeReadsApplied700Milliseconds'
    AudioPlayback-Play 'audioAfter' 4000 5000 'AudioPlaybackAfterReadsApplied1000Milliseconds'
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(701,1103,907,1209) $true;Click 'apply';Click 'cancel';$null=Wait-State {param($s) !$s.open}
    AudioPlayback-Play 'audioBegin' 1000 1907 'AudioPlaybackBeginReadsFreshApplied907Milliseconds'
    AudioPlayback-Play 'audioEnd' 2791 4000 'AudioPlaybackEndReadsFreshApplied1209Milliseconds'
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(700,1000,9000,9000) $true;Click 'accept';$null=Wait-State {param($s) !$s.open}
    Text 'start' '0:00:00.25';Text 'end' '0:00:07.60';Text 'body' 'Audio audition draft Ω😀';Text 'actor' 'Audition actor Ω'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:00.25' -and $s.owner_fields.end -ceq '0:00:07.60' -and $s.owner_fields.body -ceq 'Audio audition draft Ω😀' -and $s.owner_fields.actor -ceq 'Audition actor Ω'}
    AudioPlayback-Play 'audioBefore' 0 250 'AudioPlaybackBeforeClipsToSourceStartWithComplexDraft'
    AudioPlayback-Play 'audioAfter' 7600 8000 'AudioPlaybackAfterClipsToSourceEndWithComplexDraft'
    Text 'start' '0:00:03.10';Text 'end' '0:00:03.60'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:03.10' -and $s.owner_fields.end -ceq '0:00:03.60' -and $s.owner_fields.body -ceq 'Audio audition draft Ω😀' -and $s.owner_fields.actor -ceq 'Audition actor Ω'}
    AudioPlayback-Play 'audioBegin' 3100 3600 'AudioPlaybackBeginClipsToSelectionEndWithComplexDraft'
    AudioPlayback-Play 'audioEnd' 3100 3600 'AudioPlaybackEndClipsToSelectionStartWithComplexDraft'
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(0,0,0,0) $true;Click 'apply';Click 'cancel';$null=Wait-State {param($s) !$s.open}
    foreach($target in @('audioBefore','audioAfter','audioBegin','audioEnd')) {AudioPlayback-NoPlay $target ('AudioPlaybackZeroDuration'+$target+'DoesNotDispatch')}
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(700,1000,9000,9000) $true;Click 'accept';$null=Wait-State {param($s) !$s.open}
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(701,1103,907,1209) $true
    AudioPlayback-NoPlay 'audioBegin' 'AudioPlaybackModalBlocksPlaybackAndPreservesComplexDraft'
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $s=AudioPlayback-OpenMedia 'videoMenu' 'videoOpen' 'media.mkv'
    if($s.video.frames -ne 200 -or $s.video.provider -ceq 'Dummy') {throw 'Video stepping did not load the real 200-frame provider.'}
    AudioPlayback-Menu 'videoMenu' 'videoJump';$null=Wait-State {param($s) $s.video.jump_open};Text 'jumpFrame' '40';Click 'jumpAccept'
    $null=Wait-State {param($s) !$s.video.jump_open -and $s.video.frame -eq 40 -and $s.video.drawn}
    $null=AudioPlayback-Page; $s=Wait-State {param($s) $s.open};$modalOwner=Autosave-Snapshot $s;$modalFrame=$s.video.frame;$modalRequested=$s.video.requested;$modalAudio=[uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum
    Click 'commandBar0';$s=AudioPlayback-Barrier
    if($s.video.frame -ne $modalFrame -or $s.video.requested -ne $modalRequested -or [uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum -ne $modalAudio -or (Autosave-Snapshot $s) -cne $modalOwner) {throw 'Preferences modal allowed a video step, audio audition, or owner edit.'}
    Preferences-Evidence 'AudioPlaybackModalBlocksVideoStepAndAuditionPreservesComplexDraft' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open};$stepOwner=Autosave-Snapshot $s
    $before=[uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum;Click 'commandBar0'
    $s=Wait-State {param($s) $s.video.frame -eq 41 -and $s.video.drawn -and @(AudioPlayback-Log | Where-Object {$_.id -gt $before -and $_.first -eq 76800 -and $_.end -eq 78720 -and ($_.playing -or $_.completed)}).Count -gt 0}
    if((Autosave-Snapshot $s) -cne $stepOwner) {throw 'Video Next audition changed the complete owner or draft.'}
    Preferences-Evidence 'AudioPlaybackVideoNextAuditionsExactlyCrossedRealFrameWithDraft' $s
    $null=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting};$before=[uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum;Click 'commandBar1'
    $s=Wait-State {param($s) $s.video.frame -eq 40 -and $s.video.drawn -and @(AudioPlayback-Log | Where-Object {$_.id -gt $before -and $_.first -eq 76800 -and $_.end -eq 78720 -and ($_.playing -or $_.completed)}).Count -gt 0}
    if((Autosave-Snapshot $s) -cne $stepOwner) {throw 'Video Previous audition changed the complete owner or draft.'}
    Preferences-Evidence 'AudioPlaybackVideoPreviousAuditionsExactlyCrossedRealFrameWithDraft' $s
    $null=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting}
    $null=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting}
    Click 'videoDisplay';$before=[uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum;Key 'videoDisplay' 'Right'
    $s=Wait-State {param($s) $s.video.frame -eq 41 -and $s.video.drawn -and @(AudioPlayback-Log | Where-Object {$_.id -gt $before -and $_.first -eq 76800 -and $_.end -eq 78720 -and ($_.playing -or $_.completed)}).Count -gt 0}
    if((Autosave-Snapshot $s) -cne $stepOwner) {throw 'Video keyboard Next audition changed the complete owner or draft.'}
    Preferences-Evidence 'AudioPlaybackNativeVideoHotkeyNextUsesEnabledStepAuditionAndPreservesDraft' $s
    $null=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting};Key 'videoDisplay' 'Left'
    $s=Wait-State {param($s) $s.video.frame -eq 40 -and $s.video.drawn}
    if((Autosave-Snapshot $s) -cne $stepOwner) {throw 'Video keyboard Previous changed the complete owner or draft.'}
    $null=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting}
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(700,1000,9000,9000) $false;Click 'apply';Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $before=[uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum;Click 'commandBar0';$s=Wait-State {param($s) $s.video.frame -eq 41 -and $s.video.drawn}
    if([uint64](AudioPlayback-Log | Measure-Object id -Maximum).Maximum -ne $before) {throw 'Disabled video stepping still requested audio.'}
    Preferences-Evidence 'AudioPlaybackDisabledStepAdvancesVideoWithoutAudioRequest' $s
    $s=CommandsBar-Capture 'AudioPlaybackRealWaveformVideoAndComplexDraft' 'body';Preferences-Evidence 'AudioPlaybackRealWaveformVideoAndComplexDraft' $s
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(700,1000,9000,9000) $true;Click 'accept';$null=Wait-State {param($s) !$s.open}
    $s=Wait-State {param($s) $true};$owner=Autosave-Snapshot $s
    Click 'audioOpeningGuard'
    $s=Wait-State {param($s) $null -ne $s.audio_opening_guard -and !$s.audio_playback.opening -and $s.audio_playback.loaded -and $s.video.drawn}
    $guard=$s.audio_opening_guard
    if(!$guard.audio_opening -or $guard.video_opening -or $guard.audio_enabled -or !$guard.step_enabled -or !$guard.audio_recognized -or !$guard.step_recognized -or $guard.audio_after_id -ne $guard.audio_before_id -or $guard.video_after_frame -ne ($guard.video_before_frame+1) -or (Autosave-Snapshot $s) -cne $owner) {throw 'Real audio opening must suppress audition while allowing ready-video step without audition or draft edits.'}
    Preferences-Evidence 'AudioPlaybackRealAudioOpeningRejectsAuditionButAllowsSilentVideoStep' $s
    Click 'videoOpeningGuard'
    $s=Wait-State {param($s) $null -ne $s.video_opening_guard -and !$s.video.opening -and $s.video.loaded -and $s.video.drawn}
    $guard=$s.video_opening_guard
    if(!$guard.video_opening -or $guard.step_enabled -or !$guard.step_recognized -or $guard.video_after_frame -ne $guard.video_before_frame -or $guard.audio_after_id -ne $guard.audio_before_id -or (Autosave-Snapshot $s) -cne $owner) {throw 'Real video opening must reject step and audio audition without draft edits.'}
    Preferences-Evidence 'AudioPlaybackRealVideoOpeningRejectsStepAndAudition' $s
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(700,1000,9000,9000) $false;Click 'accept';$null=Wait-State {param($s) !$s.open}
    $null=AudioPlayback-Page;$null=AudioPlayback-Edit @(400,600,800,1000) $true
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm};AudioPlayback-Options $s @(700,1000,9000,9000) $false -Disk
    if(@($s.previews | Where-Object name -ceq 'audioPlayBefore')[0].value -cne '400') {throw 'Restore No discarded pending duration.'}
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes';$s=Wait-State {param($s) !$s.confirm -and !$s.fields.apply_enabled}
    AudioPlayback-Options $s @(500,500,500,500) $false -Disk
    Click 'cancel';$s=Wait-State {param($s) !$s.open -and $s.commands_ready}
    Preferences-Evidence 'AudioPlaybackCleanupBeforeDiscardVerifiedComplexDraft' $s
    $cleanupEvents=$s.events -join "`n";$cleanupRevision=$s.revision;$cleanupActive=$s.active;$cleanupSelection=$s.grid.selected -join ','
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft -and $s.owner_fields.start -ceq '0:00:01.00' -and $s.owner_fields.end -ceq '0:00:04.00' -and $s.owner_fields.actor -ceq 'Actor'}
    if(($s.events -join "`n") -cne $cleanupEvents -or $s.revision -ne $cleanupRevision -or $s.active -ne $cleanupActive -or ($s.grid.selected -join ',') -cne $cleanupSelection) {throw 'Explicit test cleanup discard changed committed events, history or selection.'}
    Preferences-Evidence 'AudioPlaybackCleanupNativeDiscardLeavesCommittedDocumentAndSelectionUntouched' $s
    $s=CommandsBar-Restart 'audio-restored';AudioPlayback-Options $s @(500,500,500,500) $false -Disk
    Preferences-Evidence 'AudioPlaybackRestoreNoPreservesDraftYesDefaultsSurviveCancelRestart' $s
    CommandsBar-Finish;$result.status='passed';$result.normal_exit=$true
}
