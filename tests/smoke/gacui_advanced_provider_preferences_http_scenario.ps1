if ($AdvancedProvider) {
    $generator=Get-Content -LiteralPath 'tests/smoke/gacui_audio_playback_preferences_http_scenario.ps1' -Raw
    $generator=$generator.Substring(0,$generator.IndexOf('    $wav=')).Replace('if ($AudioPlayback)', 'if ($AdvancedProvider)')+'}'
    Invoke-Expression $generator
    $providerMediaDirectory=Join-Path $outputPath 'provider-media'
    $null=New-Item -ItemType Directory -Path $providerMediaDirectory
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $config.Audio.Provider='ffmpegsource';$config.Video.Provider='ffmpegsource'
    if(!$config.ContainsKey('Path')) {$config.Path=@{}}
    if(!$config.Path.ContainsKey('Last')) {$config.Path.Last=@{}}
    $config.Path.Last.Audio=$providerMediaDirectory;$config.Path.Last.Video=$providerMediaDirectory
    $config.Audio.Cache=@{Type=91;HD=@{Location='default'}}
    if(!$config.ContainsKey('Provider')) {$config.Provider=@{}}
    foreach($group in @('Audio','Video','FFmpegSource','SceneChange')) {if(!$config.Provider.ContainsKey($group)) {$config.Provider[$group]=@{}}}
    foreach($group in @('Audio','Video')) {if(!$config.Provider[$group].ContainsKey('FFmpegSource')) {$config.Provider[$group].FFmpegSource=@{}}}
    $config.Provider.Video.FFmpegSource['Unsafe Seeking']=$true
    $config.Provider.Audio.FFmpegSource.Downmix=$true
    $config.Provider.Audio.FFmpegSource['Decode Error Handling']='UNKNOWN-error-Ω'
    $config.Provider.FFmpegSource['Log Level']='UNKNOWN-log-Ω'
    $config.Provider.SceneChange.Backend='UNKNOWN-scene-Ω'
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $null=New-Item -ItemType Directory -Path (Join-Path $outputPath 'pcm-cache')
    $start=[Diagnostics.ProcessStartInfo]::new((Get-Command ffmpeg -ErrorAction Stop).Source)
    $start.WorkingDirectory=$providerMediaDirectory;$start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardError=$true;$start.RedirectStandardOutput=$true
    foreach($arg in @('-nostdin','-y','-f','lavfi','-i','testsrc2=size=640x360:rate=25:duration=8','-f','lavfi','-i','aevalsrc=0.25*sin(2*PI*440*t)|0.125*sin(2*PI*880*t):s=48000:d=8','-f','lavfi','-i','aevalsrc=0.125*sin(2*PI*220*t)|0.25*sin(2*PI*660*t):s=48000:d=8','-map','0:v','-map','1:a','-map','2:a','-c:v','ffv1','-c:a','pcm_f32le','-metadata:s:a:0','title=Stereo float 440 and 880','-metadata:s:a:1','title=Stereo float 220 and 660','multitrack.mkv','-map','0:v','-map','1:a','-c:v','ffv1','-c:a','pcm_f32le','stereo.mkv')) {$start.ArgumentList.Add($arg)}
    $media=[Diagnostics.Process]::new();$media.StartInfo=$start
    try {
        if(!$media.Start()) {throw 'Could not generate real stereo float multitrack media.'}
        $stderr=$media.StandardError.ReadToEndAsync();$stdout=$media.StandardOutput.ReadToEndAsync()
        if(!$media.WaitForExit(30000)) {$media.Kill($true);$null=$media.WaitForExit(3000);throw 'Stereo float media generation exceeded 30 seconds.'}
        [IO.File]::WriteAllText((Join-Path $outputPath 'ffmpeg-provider-fixture.log'),$stderr.GetAwaiter().GetResult())
        if($media.ExitCode -ne 0) {throw 'Stereo float media generation failed.'}
    } finally {$media.Dispose()}
    [ordered]@{video_codec='ffv1';width=640;height=360;fps=25;frames=200;duration_ms=8000;audio_codec='pcm_f32le';rate=48000;samples=384000;channels=2;bytes_per_sample=4;float_samples=$true;single_track='provider-media/stereo.mkv';two_tracks='provider-media/multitrack.mkv';frequencies=@(@(440,880),@(220,660))} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'advanced-provider-media-oracle.json') -Encoding utf8NoBOM
}
$script:providerKeys=@('/Audio/Cache/Type','/Audio/Cache/HD/Location','/Provider/Audio/FFmpegSource/Decode Error Handling','/Provider/FFmpegSource/Index All Tracks','/Provider/Audio/FFmpegSource/Downmix','/Provider/Audio/LsmasNative/Downmix','/Provider/Video/Cache/Size','/Provider/FFmpegSource/Log Level','/Provider/Video/FFmpegSource/Decoding Threads','/Provider/Video/FFmpegSource/Unsafe Seeking','/Provider/Video/LsmasNative/Decoding Threads','/Provider/SceneChange/Backend')
function AdvancedProvider-Values($State,$Expected,[switch] $Disk) {
    foreach($key in $Expected.Keys) {if((ConvertTo-Json -InputObject $State.options.advanced_provider.$key -Compress) -cne (ConvertTo-Json -InputObject $Expected[$key] -Compress)) {throw ('Independent active provider option differs: '+$key)}}
    if($Disk) {
        $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
        $values=@($config.Audio.Cache.Type,$config.Audio.Cache.HD.Location,$config.Provider.Audio.FFmpegSource.'Decode Error Handling',$config.Provider.FFmpegSource.'Index All Tracks',$config.Provider.Audio.FFmpegSource.Downmix,$config.Provider.Audio.LsmasNative.Downmix,$config.Provider.Video.Cache.Size,$config.Provider.FFmpegSource.'Log Level',$config.Provider.Video.FFmpegSource.'Decoding Threads',$config.Provider.Video.FFmpegSource.'Unsafe Seeking',$config.Provider.Video.LsmasNative.'Decoding Threads',$config.Provider.SceneChange.Backend)
        $names=@('audio_cache_type','audio_cache_path','ffms_audio_error_handling','ffms_audio_index_all_tracks','ffms_audio_downmix','lsmas_audio_downmix','video_cache_memory','ffms_log_level','ffms_video_threads','ffms_unsafe_seeking','lsmas_threads','scenechange_backend')
        for($i=0;$i -lt $names.Count;$i++) {if($Expected.Contains($names[$i]) -and (ConvertTo-Json -InputObject $values[$i] -Compress) -cne (ConvertTo-Json -InputObject $Expected[$names[$i]] -Compress)) {throw ('Independent persisted provider option differs: '+$names[$i])}}
    }
}
function AdvancedProvider-Toggle([string] $Name,[bool] $Value) {
    $s=Wait-State {param($s) $s.open}
    if([bool]::Parse([string]@($s.previews | Where-Object name -ceq $Name)[0].value) -ne $Value) {Click $Name}
    $null=Wait-State {param($s) [bool]::Parse([string]@($s.previews | Where-Object name -ceq $Name)[0].value) -eq $Value}
}
function AdvancedProvider-Edit($Value) {
    $null=AdvancedMedia-Page
    Media-Choice 'audioCacheType' $Value.audio_cache_type;Text 'audioCachePath' $Value.audio_cache_path
    Media-Choice 'ffmsAudioErrorHandling' (@('ignore','clear','stop','abort').IndexOf($Value.ffms_audio_error_handling))
    AdvancedProvider-Toggle 'ffmsAudioIndexAllTracks' $Value.ffms_audio_index_all_tracks
    AdvancedProvider-Toggle 'ffmsAudioDownmix' $Value.ffms_audio_downmix;AdvancedProvider-Toggle 'lsmasAudioDownmix' $Value.lsmas_audio_downmix
    $null=AdvancedMedia-Page 'advancedVideo'
    Text 'videoCacheMemory' ([string]$Value.video_cache_memory)
    Media-Choice 'ffmsLogLevel' (@('quiet','panic','fatal','error','warning','info','verbose','debug').IndexOf($Value.ffms_log_level))
    Text 'ffmsVideoThreads' ([string]$Value.ffms_video_threads);AdvancedProvider-Toggle 'ffmsUnsafeSeeking' $Value.ffms_unsafe_seeking
    Text 'lsmasThreads' ([string]$Value.lsmas_threads)
    Media-Choice 'sceneChangeBackend' (@('auto','scxvid','wwxd').IndexOf($Value.scenechange_backend))
    return Wait-State {param($s) $s.open -and $s.fields.accept_enabled}
}
function AdvancedProvider-Apply($Value,[string] $Case,[switch] $ExactTwelve) {
    $before=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'));$hotkeys=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))
    $null=AdvancedProvider-Edit $Value;Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    AdvancedProvider-Values $s $Value -Disk
    $diff=Preferences-ConfigDiff $before ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    if(@($diff | Where-Object path -NotIn $script:providerKeys).Count -or ($ExactTwelve -and ($diff.Count -ne 12 -or (@($diff.path | Sort-Object) -join '|') -cne (@($script:providerKeys | Sort-Object) -join '|')))) {throw 'Provider Apply changed keys outside exact twelve-option scope or omitted a required changed key.'}
    if(([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))) -cne $hotkeys) {throw 'Provider Apply changed unrelated complete Hotkey bytes.'}
    Preferences-Evidence $Case $s;Click 'cancel';return Wait-State {param($s) !$s.open}
}
function AdvancedProvider-OpenMedia([string] $Menu,[string] $Item,[string] $MediaName='stereo.mkv') {
    $case=$null
    $s=Wait-State {param($s) !$s.open -and !$s.confirm -and $s.commands_ready}
    $oldGeneration=if($Menu -ceq 'audioMenu') {$s.advanced_media_runtime.audio_generation} else {$s.advanced_media_runtime.video_generation}
    AudioPlayback-Menu $Menu $Item
    $picker=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    $targetPath=[IO.Path]::GetFullPath((Join-Path (Join-Path $outputPath 'provider-media') $MediaName))
    $mediaDirectory=[IO.Path]::GetDirectoryName($targetPath)
    if($null -eq $picker.file_folder -or $picker.file_folder -isnot [string]) {throw 'Stock picker folder must be an observed string, including its explicit empty SDK root.'}
    $rawFolder=[string]$picker.file_folder
    $sdkRoot=$rawFolder -ceq ''
    $folder=if($sdkRoot) {''} else {[IO.Path]::GetFullPath($rawFolder)}
    if($sdkRoot) {
        $inputName=$targetPath
    } elseif([string]::Equals($folder.TrimEnd('\','/'),$mediaDirectory.TrimEnd('\','/'),[StringComparison]::OrdinalIgnoreCase)) {
        $inputName=$MediaName
    } elseif([string]::Equals($folder,[IO.Path]::GetPathRoot($folder),[StringComparison]::OrdinalIgnoreCase) -and [string]::Equals($folder,[IO.Path]::GetPathRoot($targetPath),[StringComparison]::OrdinalIgnoreCase)) {
        $inputName=$targetPath
    } else {throw 'The stock picker initial folder does not support the expected rooted first input or basename reopen input.'}
    Text 'fileName' $inputName; Key 'fileName' 'F12'
    $s=Wait-State {param($s) $s.file_open -and $s.file_active -and !$s.file_loading -and $s.file_text -ceq $inputName -and $s.file_parsed_names.Count -eq 1 -and $s.file_parsed_names[0] -ceq $inputName -and $s.file_accept_enabled -and $s.file_accept_visually_enabled}
    if($null -eq $s.file_folder -or $s.file_folder -isnot [string]) {throw 'Stock picker folder observation lost its string value.'}
    $finalRawFolder=[string]$s.file_folder
    $finalFolder=if($finalRawFolder -ceq '') {''} else {[IO.Path]::GetFullPath($finalRawFolder)}
    if(($sdkRoot -ne ($finalRawFolder -ceq '')) -or ![string]::Equals($folder,$finalFolder,[StringComparison]::OrdinalIgnoreCase)) {throw 'Stock picker folder changed during filename preparation.'}
    $resolved=if([IO.Path]::IsPathRooted($s.file_parsed_names[0])) {
        if(!$sdkRoot -and ![string]::Equals($finalFolder,[IO.Path]::GetPathRoot($finalFolder),[StringComparison]::OrdinalIgnoreCase)) {throw 'SDK rooted filename input requires its root folder.'}
        [IO.Path]::GetFullPath([string]$s.file_parsed_names[0])
    } else {
        if($sdkRoot) {throw 'An explicit SDK root must use the rooted generated media input.'}
        [IO.Path]::GetFullPath([string]$s.file_parsed_names[0],$finalFolder)
    }
    if(![string]::Equals($resolved,$targetPath,[StringComparison]::OrdinalIgnoreCase) -or !(Test-Path -LiteralPath $resolved -PathType Leaf)) {throw 'Independent picker folder/raw-name resolution does not reach the generated real media.'}
    $script:advancedMediaOpenCount++
    [ordered]@{raw_input=$inputName;picker_folder=$finalRawFolder;folder_is_sdk_root=$sdkRoot;resolved_media=$resolved;expected_media=$targetPath;state=$s} | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('AdvancedMediaNativePickerReady'+$script:advancedMediaOpenCount+'.json')) -Encoding utf8NoBOM
    $acceptBefore=$s.file_accept_before; $acceptAfter=$s.file_accept_after
    Click 'fileAccept'
    $choice=Wait-State {param($s) !$s.file_open -and ($s.audio_choice.open -or (!$s.audio_playback.opening -and !$s.video.opening))}
    if($choice.audio_choice.open) {
        if($Menu -cne 'audioMenu' -or $MediaName -cne 'multitrack.mkv' -or $choice.audio_choice.items.Count -ne 2 -or !$choice.audio_choice.accept_enabled -or $choice.audio_choice.selected -ne 0) {throw 'Real multitrack selector must expose exactly two independent stereo float tracks with the first selected.'}
        $choice | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('AdvancedProviderNativeTrackChoice'+$script:advancedMediaOpenCount+'.json')) -Encoding utf8NoBOM
        Key 'audioChoiceList' 'Home';Click 'audioChoiceAccept'
    }
    $s=Wait-State {param($s) $s.file_accept_before -eq ($acceptBefore+1) -and $s.file_accept_after -eq ($acceptAfter+1) -and !$s.file_open -and !$s.audio_playback.opening -and !$s.video.opening -and $(if($Menu -ceq 'audioMenu') {$s.audio_playback.loaded -and $s.advanced_media_runtime.audio_generation -gt $oldGeneration} else {$s.video.loaded -and $s.video.drawn -and $s.advanced_media_runtime.video_generation -gt $oldGeneration})}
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
function AdvancedProvider-AudioOracle($State,[int] $Channels,[int] $Bytes,[bool] $Float,[string] $Storage,[int] $Policy,[int] $Log,[int] $IndexedTracks,[string] $Case) {
    $o=$State.provider_observation
    if(!$State.audio_playback.loaded -or $State.audio_playback.rate -ne 48000 -or $State.audio_playback.samples -ne 384000 -or $o.rate -ne 48000 -or $o.samples -ne 384000 -or $o.channels -ne $Channels -or $o.bytes_per_sample -ne $Bytes -or $o.float_samples -ne $Float -or $o.storage_kind -cne $Storage) {throw 'Real provider/cache native format differs from independent 48k eight-second stereo-float/downmixed PCM oracle.'}
    if($Policy -ge 0) {
        $index=$o.ffms_index
        if($null -eq $index -or $index.error_handling -ne $Policy -or $index.log_level -ne $Log -or !(Test-Path -LiteralPath $index.cache_file -PathType Leaf)) {throw 'Real FFMS cached index policy or loaded-library log getter differs from native enum oracle.'}
        $tracks=@($index.tracks | Where-Object {$_.type -eq 1 -and $_.frames -gt 0})
        if($tracks.Count -ne $IndexedTracks) {throw 'Actual FFMS index populated audio tracks differs from independent multitrack indexing oracle.'}
    } elseif($null -ne $o.ffms_index) {throw 'LsmasNative must not manufacture FFMS runtime evidence.'}
    $files=@(Get-ChildItem -LiteralPath (Join-Path $outputPath 'pcm-cache') -File -Filter 'audio-*')
    if($Storage -ceq 'disk') {
        $expectedBytes=384000*$Channels*$Bytes
        if($files.Count -ne 1 -or $files[0].Length -ne $expectedBytes -or $o.storage_bytes -ne $expectedBytes) {throw 'Live delete-on-close HD raw PCM file count/length differs from native sample-format byte oracle.'}
        $stream=[IO.FileStream]::new($files[0].FullName,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
        try {$pcm=[byte[]]::new($expectedBytes);$stream.ReadExactly($pcm)} finally {$stream.Dispose()}
        $minimum=1.0;$maximum=-1.0
        for($i=48000*$Channels*$Bytes;$i -lt 72000*$Channels*$Bytes;$i+=$Bytes) {
            $sample=if($Float) {[BitConverter]::ToSingle($pcm,$i)} else {[BitConverter]::ToInt16($pcm,$i)/32768.0}
            if([double]::IsNaN($sample) -or [Math]::Abs($sample) -gt 1) {throw 'HD cache raw PCM contains invalid or out-of-range native samples.'}
            $minimum=[Math]::Min($minimum,$sample);$maximum=[Math]::Max($maximum,$sample)
        }
        if($minimum -ge -0.01 -or $maximum -le 0.01) {throw 'HD cache file is silent or not bipolar raw PCM.'}
        [IO.File]::WriteAllBytes((Join-Path $outputPath ($Case+'-raw.pcm')),$pcm)
        [ordered]@{cache_file=[IO.Path]::GetFileName($files[0].FullName);bytes=$expectedBytes;has_wav_header=$false;minimum=$minimum;maximum=$maximum;sha256=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($pcm))} | ConvertTo-Json | Set-Content (Join-Path $outputPath ($Case+'-cache.json')) -Encoding utf8NoBOM
    } elseif($files.Count -ne 0) {throw 'RAM/uncached/Lsmas source left a live HD cache file behind.'}
    Preferences-Evidence $Case $State
}
function AdvancedProvider-VideoProvider([string] $FactoryToken,[string] $Case) {
    $s=AdvancedMedia-Page 'advancedVideo'
    $id=AdvancedMedia-Id $s 'videoProvider' $FactoryToken
    $before=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $hotkeys=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))
    $oldGeneration=$s.advanced_media_runtime.video_generation
    AdvancedMedia-Choice 'videoProvider' $id;Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    $diff=Preferences-ConfigDiff $before ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    $configAfter=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $hotkeysAfter=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath ($Case+'ConfigBefore.json')),$before)
    [IO.File]::WriteAllText((Join-Path $outputPath ($Case+'ConfigAfter.json')),$configAfter)
    [IO.File]::WriteAllText((Join-Path $outputPath ($Case+'HotkeysBefore.json')),$hotkeys)
    [IO.File]::WriteAllText((Join-Path $outputPath ($Case+'HotkeysAfter.json')),$hotkeysAfter)
    [ordered]@{factory_token=$FactoryToken;selected_id=$id;config_diff=@($diff);old_source_generation=$oldGeneration;current_source_generation=$s.advanced_media_runtime.video_generation;hotkeys_bytes_equal=($hotkeysAfter -ceq $hotkeys);state=$s} | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Case+'ApplyScope.json')) -Encoding utf8NoBOM
    if($diff.Count -ne 1 -or $diff[0].path -cne '/Video/Provider' -or $s.advanced_media_runtime.video_generation -ne $oldGeneration -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) -cne $hotkeys) {throw 'Native video provider Apply exceeded exact one-key scope, changed Hotkeys, or replaced the loaded source.'}
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $s=AdvancedProvider-OpenMedia 'videoMenu' 'videoOpen'
    if(($s.advanced_media_runtime.video_selected -replace '[^a-zA-Z0-9]','').ToLowerInvariant() -cne $FactoryToken -or $s.advanced_media_runtime.video_generation -le $oldGeneration) {throw 'Actual next video open did not consume its chosen real factory preference.'}
    Preferences-Evidence $Case $s
    return $s
}
function AdvancedProvider-Scene([string] $Backend) {
    $null=AdvancedMedia-Page 'advancedVideo';Media-Choice 'sceneChangeBackend' (@('auto','scxvid','wwxd').IndexOf($Backend));Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled};Click 'cancel';$s=Wait-State {param($s) !$s.open -and $s.video.scene_available}
    $generation=$s.advanced_media_runtime.video_generation;$revision=$s.video.keyframe_revision
    AudioPlayback-Menu 'videoMenu' 'sceneGenerate'
    $prompt=Wait-State {param($s) $s.confirm -and $s.targets.confirmYes}
    if($prompt.targets.confirmYes.window_title -cne 'Generate keyframes?') {throw 'Manual scene generation must present the real Generate keyframes confirmation.'}
    $prompt | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('AdvancedProviderActualSceneGeneration'+$Backend+'Confirmation.json')) -Encoding utf8NoBOM
    Click 'confirmYes'
    $s=Wait-State {param($s) !$s.video.scene_pending -and $s.video.keyframe_revision -gt $revision -and $s.video.scene_outcome -in @(3,4)}
    if($s.video.scene_error -cne '' -or $s.advanced_media_runtime.video_generation -ne $generation -or $s.video.keyframes.Count -lt 1 -or [IO.Path]::GetFileName($s.video.keyframes_path) -cnotmatch ('_'+$Backend+'\.kf\.txt$') -or !(Test-Path -LiteralPath $s.video.keyframes_path -PathType Leaf)) {throw 'Native keyframe generation did not publish actual selected backend cache artifact without replacing video.'}
    $previous=-1
    foreach($frame in $s.video.keyframes) {if($frame -le $previous -or $frame -lt 0 -or $frame -ge 200) {throw 'Actual generated keyframes must be unique ascending indices within the independent 200-frame video.'};$previous=$frame}
    Preferences-Evidence ('AdvancedProviderActualSceneGeneration'+$Backend) $s
}
function Run-AdvancedProvider {
    $result.screenshots=@();$script:advancedSceneChangePromptCount=0;$script:advancedMediaOpenCount=0
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    if(!$s.options.advanced_provider.ffms_available -or !$s.options.advanced_provider.lsmas_available -or !$s.options.advanced_provider.scene_available) {throw 'This focused workflow requires actual FFMS, LsmasNative and SceneChange compiled capabilities.'}
    $unknown=[ordered]@{audio_cache_type=91;ffms_audio_error_handling='UNKNOWN-error-Ω';ffms_log_level='UNKNOWN-log-Ω';scenechange_backend='UNKNOWN-scene-Ω'}
    AdvancedProvider-Values $s $unknown -Disk
    $s=AdvancedMedia-Page;Check-Readonly $s
    foreach($item in @(@('audioCacheType','91'),@('ffmsAudioErrorHandling','UNKNOWN-error-Ω'),@('ffmsLogLevel','UNKNOWN-log-Ω'),@('sceneChangeBackend','UNKNOWN-scene-Ω'))) {
        $choice=$s.fields.advanced_provider_choices.($item[0]);if($choice.index -ne -1 -or $choice.text -cne $item[1]) {throw 'Unknown enum seed must remain visible and unselected without normalization.'}
    }
    $before=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $s=Select-Page 0;Text 'findHistory' '17';Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    AdvancedProvider-Values $s $unknown -Disk
    $diff=Preferences-ConfigDiff $before ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    if($diff.Count -ne 1 -or $diff[0].path -cne '/Limits/Find Replace') {throw 'Unrelated Apply normalized unknown provider enums.'}
    Preferences-Evidence 'AdvancedProviderUnknownEnumsSurviveUnrelatedApply' $s
    $providerBaseline=[ordered]@{audio_cache_type=0;audio_cache_path=(Join-Path $outputPath 'pcm-cache');ffms_audio_error_handling='clear';ffms_audio_index_all_tracks=$false;ffms_audio_downmix=$false;lsmas_audio_downmix=$true;video_cache_memory=0;ffms_log_level='info';ffms_video_threads=2;ffms_unsafe_seeking=$false;lsmas_threads=2;scenechange_backend='scxvid'}
    $before=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $null=AdvancedProvider-Edit $providerBaseline;Click 'cancel';$s=Wait-State {param($s) !$s.open}
    AdvancedProvider-Values $s $unknown -Disk
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $before) {throw 'Provider Cancel changed complete configuration bytes.'}
    Preferences-Evidence 'AdvancedProviderCancelDiscardsAllTwelvePendingFieldsWithExactBytes' $s
    $s=AdvancedMedia-Page 'advancedVideo'
    foreach($case in @(@('videoCacheMemory','-1','BelowMinimum'),@('videoCacheMemory','2147483648','AboveMaximum'),@('videoCacheMemory','bad','NonInteger'),@('videoCacheMemory','','Empty'),@('ffmsVideoThreads','-2','BelowMinimum'),@('ffmsVideoThreads','2147483648','AboveMaximum'),@('ffmsVideoThreads','2.5','NonInteger'),@('ffmsVideoThreads','','Empty'),@('lsmasThreads','-1','BelowMinimum'),@('lsmasThreads','2147483648','AboveMaximum'),@('lsmasThreads','bad','NonInteger'),@('lsmasThreads','','Empty'))) {
        $old=@($s.previews | Where-Object name -ceq $case[0])[0].value
        Text $case[0] $case[1];Key $case[0] 'Enter'
        $s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.fields.accept_enabled -and @($s.previews | Where-Object name -ceq $case[0])[0].value -ceq $case[1]}
        Click 'apply';Click 'accept';$s=Wait-State {param($s) $s.open -and !$s.fields.accept_enabled}
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $before) {throw 'Invalid provider numeric boundary changed complete persisted bytes.'}
        Preferences-Evidence ('AdvancedProviderInvalidNumeric'+$case[0]+$case[2]) $s;Text $case[0] $old
        $s=Wait-State {param($s) $s.fields.accept_enabled}
    }
    foreach($case in @(@('videoCacheMemory','0','Down'),@('videoCacheMemory','2147483647','Up'),@('ffmsVideoThreads','-1','Down'),@('ffmsVideoThreads','2147483647','Up'),@('lsmasThreads','0','Down'),@('lsmasThreads','2147483647','Up'))) {
        Text $case[0] $case[1];$s=Wait-State {param($s) $s.fields.accept_enabled};Key $case[0] $case[2];Key $case[0] 'F12'
        $s=Wait-State {param($s) @($s.previews | Where-Object name -ceq $case[0])[0].value -ceq $case[1]}
        Preferences-Evidence ('AdvancedProviderInclusiveBoundary'+$case[0]+$(if($case[2] -ceq 'Up') {'Maximum'} else {'Minimum'})) $s
    }
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $null=AdvancedMedia-Page;Click 'chooseAudioCachePath';$shell=Backup-FindShell 'Preferences';Backup-NativeClick $shell 2
    $s=Wait-State {param($s) $s.open -and @($s.previews | Where-Object name -ceq 'audioCachePath')[0].value -ceq 'default'}
    Click 'chooseAudioCachePath';$shell=Backup-FindShell 'Preferences'
    [AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle,$providerBaseline.audio_cache_path)
    Backup-CaptureShell $shell 'provider-cache-accept';Backup-NativeClick $shell 1
    $s=Wait-State {param($s) $s.open -and @($s.previews | Where-Object name -ceq 'audioCachePath')[0].value -ceq $providerBaseline.audio_cache_path -and $s.fields.apply_enabled}
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $before) {throw 'Native directory Browse accepted directly into persisted options rather than pending form.'}
    Preferences-Evidence 'AdvancedProviderNativeCacheFolderBrowseCancelAcceptRemainsPending' $s;Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $s=AdvancedProvider-Apply $providerBaseline 'AdvancedProviderApplyPersistsExactlyTwelveKeysAndPreservesHotkeys' -ExactTwelve
    $s=AdvancedMedia-Page;$s=CommandsBar-Capture 'AdvancedProviderNativeAudioControls' 'ffmsAudioErrorHandling';Preferences-Evidence 'AdvancedProviderNativeAudioControls' $s
    $s=AdvancedMedia-Page 'advancedVideo';$s=CommandsBar-Capture 'AdvancedProviderNativeVideoControls' 'ffmsVideoThreads';Preferences-Evidence 'AdvancedProviderNativeVideoControls' $s
    Click 'accept';$null=Wait-State {param($s) !$s.open};$s=CommandsBar-Restart 'advanced-provider-applied';AdvancedProvider-Values $s $providerBaseline -Disk
    Preferences-Evidence 'AdvancedProviderOKAndFreshProcessPreserveAllTwelvePreferences' $s
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'input.ass');Key 'fileName' 'F12';Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    $s=AdvancedProvider-OpenMedia 'audioMenu' 'audioOpen' 'multitrack.mkv'
    AdvancedProvider-AudioOracle $s 2 4 $true '' 1 32 1 'AdvancedProviderFFMSUncachedStereoFloatSelectedTrackIndexClearAndActualInfoLog'
    $s=AdvancedProvider-OpenMedia 'videoMenu' 'videoOpen'
    if($s.provider_observation.video_cache_bytes -ne 0 -or $s.provider_observation.video_cache_bgra_frames -ne 0 -or $s.provider_observation.video_cache_native_frames -ne 0) {throw 'Real FFMS frame cache at zero MB retained preflight frame payloads.'}
    Preferences-Evidence 'AdvancedProviderActualFFMSZeroFrameCacheAfterFourRealFrameReads' $s
    $s=AdvancedProvider-VideoProvider 'lsmasnative' 'AdvancedProviderExactOneKeyLsmasSelectionEnablesActualSceneConsumer'
    AdvancedProvider-Scene 'scxvid';AdvancedProvider-Scene 'wwxd'
    $s=AdvancedProvider-VideoProvider 'ffmpegsource' 'AdvancedProviderExactOneKeyReturnToFFMSBeforeComplexDraft'
    if($s.provider_observation.video_cache_bytes -ne 0 -or $s.provider_observation.video_cache_bgra_frames -ne 0 -or $s.provider_observation.video_cache_native_frames -ne 0) {throw 'Returning to the real FFMS provider must still obey the unchanged zero-cache preference.'}
    Preferences-Evidence 'AdvancedProviderReturnToFFMSKeepsActualZeroFrameCache' $s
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
    $oldRuntime=$draft.advanced_media_runtime;$oldObservation=$draft.provider_observation | ConvertTo-Json -Depth 20 -Compress
    $ram=[ordered]@{};foreach($key in $providerBaseline.Keys) {$ram[$key]=$providerBaseline[$key]}
    $ram.audio_cache_type=1;$ram.ffms_audio_error_handling='stop';$ram.ffms_audio_index_all_tracks=$true;$ram.ffms_audio_downmix=$true;$ram.video_cache_memory=1;$ram.ffms_log_level='debug';$ram.ffms_video_threads=4;$ram.ffms_unsafe_seeking=$true;$ram.lsmas_threads=3;$ram.scenechange_backend='wwxd'
    $s=AdvancedProvider-Apply $ram 'AdvancedProviderApplyPreservesComplexDraftAndExistingUncachedMedia'
    AdvancedMedia-DraftUnchanged $s $draft $events
    if($s.advanced_media_runtime.audio_generation -ne $oldRuntime.audio_generation -or $s.advanced_media_runtime.video_generation -ne $oldRuntime.video_generation -or ($s.provider_observation | ConvertTo-Json -Depth 20 -Compress) -cne $oldObservation) {throw 'Provider preferences Apply replaced existing sources or changed recorded native opening observations.'}
    $s=AdvancedProvider-OpenMedia 'audioMenu' 'audioOpen' 'multitrack.mkv'
    $s=Wait-State {param($s) $s.audio_playback.decoded_samples -eq 384000}
    AdvancedProvider-AudioOracle $s 1 2 $false 'memory' 2 48 2 'AdvancedProviderNextOpenRAMMonoS16AllAudioTracksStopPolicyAndActualDebugLog'
    $s=AdvancedProvider-OpenMedia 'videoMenu' 'videoOpen'
    if($s.provider_observation.video_cache_bytes -le 0 -or ($s.provider_observation.video_cache_bgra_frames+$s.provider_observation.video_cache_native_frames) -lt 1) {throw 'Real FFMS positive frame cache did not retain any of four diagnostic frame reads.'}
    AdvancedMedia-DraftUnchanged $s $draft $events
    Preferences-Evidence 'AdvancedProviderNextOpenPositiveFrameCacheKeepsComplexDraft' $s
    $disk=[ordered]@{};foreach($key in $ram.Keys) {$disk[$key]=$ram[$key]};$disk.audio_cache_type=2;$disk.ffms_audio_error_handling='ignore';$disk.ffms_audio_downmix=$false;$disk.ffms_log_level='quiet'
    $s=AdvancedProvider-Apply $disk 'AdvancedProviderDiskCachePreferenceIsNextOpenOnly';AdvancedMedia-DraftUnchanged $s $draft $events
    if($s.provider_observation.storage_kind -cne 'memory' -or @(Get-ChildItem (Join-Path $outputPath 'pcm-cache') -Filter 'audio-*' -File).Count) {throw 'Applying HD preference prematurely replaced loaded RAM or created an HD cache.'}
    $s=AdvancedProvider-OpenMedia 'audioMenu' 'audioOpen' 'multitrack.mkv';$s=Wait-State {param($s) $s.audio_playback.decoded_samples -eq 384000}
    AdvancedProvider-AudioOracle $s 2 4 $true 'disk' 3 -8 2 'AdvancedProviderNextOpenHDCacheContainsExactStereoFloatRawPCMAndIgnorePolicy'
    AdvancedMedia-DraftUnchanged $s $draft $events
    $disk.ffms_audio_error_handling='abort';$disk.ffms_audio_downmix=$true
    $s=AdvancedProvider-Apply $disk 'AdvancedProviderAbortIndexPolicyAndDownmixRemainPendingUntilOpen';AdvancedMedia-DraftUnchanged $s $draft $events
    $s=AdvancedProvider-OpenMedia 'audioMenu' 'audioOpen' 'multitrack.mkv';$s=Wait-State {param($s) $s.audio_playback.decoded_samples -eq 384000}
    AdvancedProvider-AudioOracle $s 1 2 $false 'disk' 0 -8 2 'AdvancedProviderHDCacheNextOpenMonoS16AndActualAbortPolicy'
    AdvancedMedia-DraftUnchanged $s $draft $events
    $disk.lsmas_threads=2
    $s=AdvancedProvider-Apply $disk 'AdvancedProviderLsmasTwoThreadPreferenceBeforeActualOpen';AdvancedMedia-DraftUnchanged $s $draft $events
    $null=AdvancedMedia-Page
    $s=Wait-State {param($s) $s.open};$lsAudio=AdvancedMedia-Id $s 'audioProvider' 'lsmasnative';$lsVideo=AdvancedMedia-Id $s 'videoProvider' 'lsmasnative'
    AdvancedMedia-Choice 'audioProvider' $lsAudio;$null=AdvancedMedia-Page 'advancedVideo';AdvancedMedia-Choice 'videoProvider' $lsVideo
    $before=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'));Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    $diff=Preferences-ConfigDiff $before ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    if($diff.Count -ne 2 -or (@($diff.path | Sort-Object) -join '|') -cne '/Audio/Provider|/Video/Provider') {throw 'Native provider switch exceeded its exact two-key independent scope.'}
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $s=AdvancedProvider-OpenMedia 'audioMenu' 'audioOpen';$s=Wait-State {param($s) $s.audio_playback.decoded_samples -eq 384000};AdvancedProvider-AudioOracle $s 1 2 $false 'disk' -1 0 0 'AdvancedProviderLsmasRealMonoS16DownmixHonorsRequestedHDCache'
    $s=AdvancedProvider-OpenMedia 'videoMenu' 'videoOpen';AdvancedMedia-DraftUnchanged $s $draft $events
    $disk.lsmas_audio_downmix=$false;$disk.lsmas_threads=3
    $s=AdvancedProvider-Apply $disk 'AdvancedProviderLsmasStereoAndThreadEditsPreserveLoadedMedia';AdvancedMedia-DraftUnchanged $s $draft $events
    $s=AdvancedProvider-OpenMedia 'audioMenu' 'audioOpen';$s=Wait-State {param($s) $s.audio_playback.decoded_samples -eq 384000};AdvancedProvider-AudioOracle $s 2 2 $false 'disk' -1 0 0 'AdvancedProviderNextOpenLsmasStereoS16WithHDCache'
    $s=AdvancedProvider-OpenMedia 'videoMenu' 'videoOpen';AdvancedMedia-DraftUnchanged $s $draft $events
    $null=AdvancedProvider-Edit $providerBaseline;$s=Wait-State {param($s) $s.fields.apply_enabled};$generation=$s.generation
    $pending=@($s.previews | Where-Object {$_.name -in @('audioCacheType','audioCachePath','ffmsAudioErrorHandling','ffmsAudioIndexAllTracks','ffmsAudioDownmix','lsmasAudioDownmix','videoCacheMemory','ffmsLogLevel','ffmsVideoThreads','ffmsUnsafeSeeking','lsmasThreads','sceneChangeBackend')} | Select-Object name,value) | ConvertTo-Json -Compress
    $before=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'));$restoreScope=Without-LiveOptions $before
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.fields.apply_enabled}
    if($s.generation -ne $generation -or (@($s.previews | Where-Object {$_.name -in @('audioCacheType','audioCachePath','ffmsAudioErrorHandling','ffmsAudioIndexAllTracks','ffmsAudioDownmix','lsmasAudioDownmix','videoCacheMemory','ffmsLogLevel','ffmsVideoThreads','ffmsUnsafeSeeking','lsmasThreads','sceneChangeBackend')} | Select-Object name,value) | ConvertTo-Json -Compress) -cne $pending -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $before) {throw 'Restore No changed pending provider fields, generation, or persisted configuration bytes.'}
    AdvancedMedia-DraftUnchanged $s $draft $events;Preferences-Evidence 'AdvancedProviderRestoreNoPreservesAllPendingFieldsAndComplexDraft' $s
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes';$s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    $defaults=[ordered]@{audio_cache_type=1;audio_cache_path='default';ffms_audio_error_handling='ignore';ffms_audio_index_all_tracks=$true;ffms_audio_downmix=$false;lsmas_audio_downmix=$false;video_cache_memory=128;ffms_log_level='quiet';ffms_video_threads=-1;ffms_unsafe_seeking=$false;lsmas_threads=0;scenechange_backend='wwxd'}
    AdvancedProvider-Values $s $defaults -Disk;AdvancedMedia-DraftUnchanged $s $draft $events
    $restored=Disk-Defaults
    if((Without-LiveOptions $restored) -cne $restoreScope) {throw 'Restore exceeded exact capability-gated 78-option live scope.'}
    Click 'cancel';$s=Wait-State {param($s) !$s.open};AdvancedMedia-DraftUnchanged $s $draft $events
    Preferences-Evidence 'AdvancedProviderRestoreYesImmediateDefaultsKeepCompleteOwnerDraftAndReadonlySentinels' $s
    $cleanupBefore=$s;Click 'discardDraft';$s=Wait-State {param($s) !$s.draft -and $s.owner_fields.body -ceq 'Provider draft Ω😀 café'}
    foreach($field in @('events','source_events','revision','committed_revision','modified','can_undo','can_redo','active','anchor','source')) {if((ConvertTo-Json -InputObject $s.$field -Depth 30 -Compress) -cne (ConvertTo-Json -InputObject $cleanupBefore.$field -Depth 30 -Compress)) {throw ('Native cleanup discard changed committed document/history: '+$field)}}
    if(($s.grid.document_ids -join ',') -cne ($cleanupBefore.grid.document_ids -join ',') -or ($s.grid.selected -join ',') -cne ($cleanupBefore.grid.selected -join ',')) {throw 'Native cleanup discard changed line identities or selection.'}
    $s=CommandsBar-Restart 'advanced-provider-restored';AdvancedProvider-Values $s $defaults -Disk
    if($s.audio_playback.loaded -or $s.video.loaded -or $s.draft -or @(Get-ChildItem (Join-Path $outputPath 'pcm-cache') -Filter 'audio-*' -File).Count) {throw 'Fresh restored process resurrected media/draft or left delete-on-close HD cache files.'}
    Preferences-Evidence 'AdvancedProviderRestoreDefaultsSurviveFreshProcessAndHDCacheLifecycle' $s
    CommandsBar-Finish
    $result.status='passed';$result.normal_exit=$true
}
