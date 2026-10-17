function AudioOpen-Owner($State) {
    foreach ($field in @('path','revision','can_undo','can_redo','modified','info','styles','events','extradata','event_extradata','event_addresses','rows','ids','active_row','anchor_row','selected_rows','text_selection','draft','draft_range','start_text')) {
        if (($State.$field | ConvertTo-Json -Depth 8 -Compress) -cne ($script:audioOpenBaseline.$field | ConvertTo-Json -Depth 8 -Compress)) { throw "Audio Open changed subtitle owner $field." }
    }
    if ($State.errors.Count) { throw 'Audio Open raised an unexpected fixture error.' }
}
function AudioOpen-Menu([string] $Item) {
    $null=Export-WaitState { param($s) $s.owner_enabled -and !$s.file_open -and !$s.message_open -and !$s.choice_open -and !$s.audio_menu_open -and !$s.video_menu_open }
    Export-Click 'audioMenu'
    $null=Export-WaitState { param($s) $s.audio_menu_open -and $s.targets.$Item }
    Export-Click $Item
}
function AudioOpen-DismissMenu([string] $Target) {
    Export-Key $Target '!KeyPress:ESC'
    $null=Request 'IO' (Window-Id $false) '!KeyPress:ESC'
    $null=Export-WaitState { param($s) !$s.audio_menu_open -and !$s.video_menu_open }
}
function AudioOpen-CheckEnabled([bool] $Expected) {
    $null=Export-WaitState { param($s) $s.owner_enabled -and !$s.audio_menu_open -and !$s.video_menu_open }
    Export-Click 'audioMenu'
    $state=Export-WaitState { param($s) $s.audio_menu_open -and $s.targets.audioFromVideo -and $s.targets.audioBlank -and $s.targets.audioNoise }
    if ($state.audio_from_video_enabled -ne $Expected -or !$state.audio_blank_enabled -or !$state.audio_noise_enabled) { throw 'Actual Audio menu validation differs from wx HasAudio/unconditional debug commands.' }
    Export-Capture 'audioFromVideo' $(if($Expected){'Audio from accepted multitrack video enabled'}else{'Audio from Video disabled without an audio-bearing provider'})
    AudioOpen-DismissMenu 'audioFromVideo'
    AudioOpen-Owner $state
}
function AudioOpen-Waveform([string] $Path,[uint64] $AfterGeneration) {
    return Export-WaitState {
        param($s)
        $s.audio_loaded -and !$s.audio_opening -and !$s.audio_starting -and !$s.audio_playing -and !$s.audio_stopping -and
        $s.audio_path -ceq $Path -and $s.audio_generation -gt $AfterGeneration -and
        $s.audio_waveform_generation -eq $s.audio_generation -and $s.audio_waveform_ready_columns -gt 0
    }
}
function AudioOpen-Silence($State) {
    if ($State.audio_waveform_encoding -ceq 'unorm16') {
        if ($State.audio_waveform_encoded_peak_min -ne 32768 -or $State.audio_waveform_encoded_peak_max -ne 32768) { throw 'Real silence waveform upload endpoints are not both the exact UNORM16 zero encoding 32768.' }
    } elseif ($State.audio_waveform_encoding -ceq 'float') {
        if ($State.audio_waveform_peak_min -ne 0 -or $State.audio_waveform_peak_max -ne 0) { throw 'Real legacy silence waveform endpoints are not exactly zero.' }
    } else { throw 'Unknown actual waveform endpoint representation.' }
}
function AudioOpen-Noise($State) {
    $limit=5000/32768.0
    if ($State.audio_waveform_peak_min -ge 0 -or $State.audio_waveform_peak_max -le 0) { throw 'Actual analyzed noise waveform omitted independently expected negative or positive PCM samples.' }
    if ($State.audio_waveform_encoding -ceq 'unorm16') {
        $encodedMin=[int][Math]::Round((1-$limit)*0.5*65535,[MidpointRounding]::AwayFromZero)
        $encodedMax=[int][Math]::Round((1+$limit)*0.5*65535,[MidpointRounding]::AwayFromZero)
        $rawMin=$State.audio_waveform_encoded_peak_min
        $rawMax=$State.audio_waveform_encoded_peak_max
        $unit=2/65535.0
        if ($rawMin -lt $encodedMin -or $rawMin -ge 32768 -or $rawMax -le 32768 -or $rawMax -gt $encodedMax -or
            [Math]::Abs($State.audio_waveform_peak_min-($rawMin/65535.0*2-1)) -gt $unit -or
            [Math]::Abs($State.audio_waveform_peak_max-($rawMax/65535.0*2-1)) -gt $unit) { throw 'Actual noise endpoints violate independently encoded +/-5000 signed16 PCM bounds or disagree with their UNORM16 payload by more than one quantization unit.' }
    } elseif ($State.audio_waveform_encoding -ceq 'float') {
        if ($State.audio_waveform_peak_min -lt -$limit -or $State.audio_waveform_peak_max -gt $limit) { throw 'Actual legacy noise extrema exceed independently specified +/-5000 signed16 PCM bounds.' }
    } else { throw 'Unknown actual waveform endpoint representation.' }
}
function AudioOpen-Choose([int] $Ordinal,[bool] $Cancel=$false) {
    $choice=Export-WaitState { param($s) $s.choice_open -and !$s.owner_enabled -and $s.targets.choices -and $s.targets.choiceAccept -and $s.targets.choiceCancel }
    Export-Capture 'choices' $(if($Cancel){'Cancel real audio track selection without replacing accepted source'}else{'Actual multitrack choice dialog, distinct media ordinal and global stream index'})
    if ($Cancel) { Export-Click 'choiceCancel'; return }
    Export-Click 'choices'
    Export-Key 'choices' '!KeyPress:Home'
    for($i=0;$i -lt $Ordinal;$i++) { Export-Key 'choices' '!KeyPress:Down' }
    Export-Click 'choiceAccept'
}
function AudioOpen-DeclineLayoutRes {
    $choice=Export-WaitState { param($s) $s.choice_open -and $s.choice_title -ceq 'LayoutRes not set' -and $s.video_loaded -and !$s.owner_enabled -and $s.targets.choices -and $s.targets.choiceAccept }
    if ($choice.choice_title -cne 'LayoutRes not set' -or ($choice.choice_items -join '|') -cne 'Set to video resolution|Not now') { throw 'Video opening did not expose the exact existing LayoutRes choices.' }
    Export-Click 'choices'
    Export-Key 'choices' '!KeyPress:Home'
    Export-Key 'choices' '!KeyPress:Down'
    $null=Export-WaitState { param($s) $s.choice_open -and $s.choice_title -ceq 'LayoutRes not set' -and $s.choice_selected -eq 1 }
    Export-Click 'choiceAccept'
    $closed=Export-WaitState { param($s) $s.owner_enabled -and !$s.choice_open }
    AudioOpen-Owner $closed
}
function AudioOpen-Scenario {
    if ($Transport -cne 'http') { throw 'Audio Open requires actual native HTTP automation.' }
    $videoPath=[IO.Path]::GetFullPath($AudioOpenVideo,$repo)
    if (!(Test-Path -LiteralPath $videoPath -PathType Leaf)) { throw 'Audio Open needs the existing lossless multitrack fixture.' }
    $result.visual_artifacts=@()
    $script:audioOpenBaseline=Export-WaitState { param($s) $s.geometry_ready -and $s.owner_enabled -and $s.targets.audioMenu -and $s.targets.videoMenu }
    AudioOpen-CheckEnabled $false
    Export-Click 'startDraft';Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:0:00:00.25'
    $script:audioOpenBaseline=Export-WaitState { param($s) $s.draft -and $s.start_text -ceq '0:00:00.25' -and ($s.draft_range -join ',') -ceq '250,5000' }
    $silencePath='dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000'
    $noisePath='dummy-audio:noise?sr=44100&bd=16&ch=1&ln=396900000'
    AudioOpen-Menu 'audioBlank'
    $blank=AudioOpen-Waveform $silencePath 0
    if ($blank.audio_provider -cne 'Dummy' -or $blank.audio_sample_rate -ne 44100 -or $blank.audio_total_samples -ne 396900000 -or $blank.audio_decoded_samples -ne 396900000) { throw 'Blank source metadata or actual analyzed silence differs from the 150-minute wx contract.' }
    AudioOpen-Silence $blank
    if ($blank.file_created -ne $script:audioOpenBaseline.file_created) { throw 'Debug blank opening unexpectedly invoked a file picker.' }
    AudioOpen-Owner $blank
    Export-Capture 'audioDisplay' '150-minute on-demand Dummy silence with retained nontrivial timing draft'
    Export-Click 'audioPlaySelection'
    $playing=Export-WaitState { param($s) $s.audio_playing -and !$s.audio_starting }
    $expectedFirst=[int64][Math]::Ceiling(250*$blank.audio_sample_rate/1000.0)
    $expectedCount=[int64][Math]::Ceiling(4750*$blank.audio_sample_rate/1000.0)
    if ($playing.audio_generation -ne $blank.audio_generation -or $playing.audio_path -cne $silencePath -or
        $playing.audio_pcm_read_blocks -ne 3 -or $playing.audio_pcm_read_samples -ne 3072 -or
        $playing.audio_pcm_peak_min -ne 0 -or $playing.audio_pcm_peak_max -ne 0 -or $playing.audio_pcm_wrong_thread -or
        $playing.audio_pcm_first -ne $expectedFirst -or $playing.audio_pcm_count -ne $expectedCount -or
        $playing.audio_pcm_sample_rate -ne $blank.audio_sample_rate -or $playing.audio_pcm_total_samples -ne $blank.audio_total_samples) { throw 'Quiet sink did not consume exactly three bounded real-provider silence PCM blocks on the audio worker with the draft range and accepted source metadata.' }
    AudioOpen-Owner $playing
    AudioOpen-Menu 'audioNoise'
    $noise=AudioOpen-Waveform $noisePath $blank.audio_generation
    if ($noise.audio_provider -cne 'Dummy' -or $noise.audio_sample_rate -ne 44100 -or $noise.audio_total_samples -ne 396900000 -or $noise.audio_decoded_samples -ne 396900000) { throw 'Noise source metadata or actual analyzed samples differ from wx on-demand +/-5000 PCM noise.' }
    AudioOpen-Noise $noise
    if ($noise.audio_pcm_stops -le $playing.audio_pcm_stops -or $noise.audio_pcm_wrong_thread -or
        $noise.audio_pcm_read_blocks -ne $playing.audio_pcm_read_blocks -or $noise.audio_pcm_read_samples -ne $playing.audio_pcm_read_samples -or
        $noise.audio_pcm_first -ne $expectedFirst -or $noise.audio_pcm_count -ne $expectedCount -or
        $noise.audio_pcm_sample_rate -ne $blank.audio_sample_rate -or $noise.audio_pcm_total_samples -ne $blank.audio_total_samples -or
        $noise.audio_pcm_peak_min -ne 0 -or $noise.audio_pcm_peak_max -ne 0) { throw 'Noise replacement did not stop preceding real silence playback, or silently consumed stale/unauthorized PCM after replacing its generation.' }
    AudioOpen-Owner $noise
    Export-Capture 'audioDisplay' 'Noise replacement cancels playback and publishes signed nonzero waveform for the new generation'
    AudioOpen-Menu 'audioOpen'
    $picker=Export-WaitState { param($s) $s.file_open -and !$s.owner_enabled -and $s.targets.fileCancel }
    Export-Click 'fileCancel'
    $cancelPicker=Export-WaitState { param($s) !$s.file_open -and $s.owner_enabled }
    if ($cancelPicker.audio_generation -ne $noise.audio_generation -or $cancelPicker.audio_path -cne $noisePath) { throw 'Audio file picker Cancel changed the accepted debug source.' }
    AudioOpen-Owner $cancelPicker
    Timeline-Menu 'videoOpen'
    $videoPicker=Export-WaitState { param($s) $s.file_open -and $s.targets.fileName -and $s.targets.fileOpen }
    $videoEntry=if($videoPicker.file_directory){[IO.Path]::GetRelativePath($videoPicker.file_directory,$videoPath)}else{$videoPath}
    Export-Type 'fileName' $videoEntry
    Export-Click 'fileOpen'
    AudioOpen-Choose 1
    AudioOpen-DeclineLayoutRes
    $video=Export-WaitState { param($s) $s.owner_enabled -and !$s.choice_open -and $s.video_loaded -and !$s.video_opening -and $s.video_path -ceq $videoPath -and $s.video_has_audio -and $s.displayed_frame -ge 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
    AudioOpen-Owner $video
    AudioOpen-CheckEnabled $true
    $beforeAudio=$video.audio_generation
    AudioOpen-Menu 'audioFromVideo'
    AudioOpen-Choose 1 $true
    $cancelChoice=Export-WaitState { param($s) $s.owner_enabled -and !$s.choice_open -and !$s.audio_opening }
    if ($cancelChoice.audio_generation -ne $beforeAudio -or $cancelChoice.audio_path -cne $video.audio_path -or $cancelChoice.video_generation -ne $video.video_generation) { throw 'Cancelling real audio track choice replaced an accepted audio or video source.' }
    AudioOpen-Owner $cancelChoice
    AudioOpen-Menu 'audioFromVideo'
    AudioOpen-Choose 1
    $fromVideo=AudioOpen-Waveform $videoPath $beforeAudio
    if ($fromVideo.file_created -ne $cancelChoice.file_created -or $fromVideo.audio_sample_rate -ne 48000 -or $fromVideo.audio_total_samples -ne 96000 -or $fromVideo.audio_waveform_peak_min -ge 0 -or $fromVideo.audio_waveform_peak_max -le 0 -or $fromVideo.video_generation -ne $video.video_generation) { throw 'Audio from accepted Video used a picker, wrong source metadata, or mutated the accepted video.' }
    AudioOpen-Owner $fromVideo
    Export-Capture 'audioDisplay' 'Audio from accepted multitrack Video after Cancel and retry, independent accepted video generation'
    Timeline-Menu 'videoClose'
    $videoClosed=Export-WaitState { param($s) !$s.video_loaded -and $s.owner_enabled }
    if ($videoClosed.audio_generation -ne $fromVideo.audio_generation -or $videoClosed.audio_path -cne $videoPath) { throw 'Closing Video discarded independently accepted audio from Video.' }
    AudioOpen-CheckEnabled $false
    $null=DummyVideo-Open
    foreach ($entry in @(@('dummyWidth','640'),@('dummyHeight','360'),@('dummyFps','25'),@('dummyFrames','96'))) { Export-Type $entry[0] $entry[1] }
    Export-Click 'dummyAccept'
    $dummy=Export-WaitState { param($s) !$s.dummy_open -and $s.owner_enabled -and $s.video_loaded -and !$s.video_opening -and $s.video_provider -ceq 'Dummy' -and !$s.video_has_audio -and $s.video_width -eq 640 -and $s.video_height -eq 360 }
    AudioOpen-Owner $dummy
    AudioOpen-CheckEnabled $false
    AudioOpen-Menu 'audioBlank'
    $blankAgain=AudioOpen-Waveform $silencePath $fromVideo.audio_generation
    AudioOpen-Silence $blankAgain
    if ($blankAgain.video_generation -ne $dummy.video_generation) { throw 'Returning to blank published stale real audio analysis or mutated the dummy video.' }
    AudioOpen-Owner $blankAgain
    AudioOpen-Menu 'audioClose'
    Timeline-Menu 'videoClose'
    $final=Export-WaitState { param($s) !$s.audio_loaded -and !$s.audio_opening -and !$s.video_loaded -and !$s.audio_playing -and !$s.audio_starting -and !$s.audio_stopping }
    AudioOpen-Owner $final
    [ordered]@{ blank_generation=$blank.audio_generation; noise_generation=$noise.audio_generation; blank_samples=$blank.audio_total_samples; silence_pcm_blocks=$playing.audio_pcm_read_blocks; silence_pcm_samples=$playing.audio_pcm_read_samples; silence_pcm_extrema=@($playing.audio_pcm_peak_min,$playing.audio_pcm_peak_max); silence_pcm_range=@($playing.audio_pcm_first,$playing.audio_pcm_count); silence_pcm_wrong_thread=$playing.audio_pcm_wrong_thread; pcm_stops_before_replacement=$playing.audio_pcm_stops; pcm_stops_after_replacement=$noise.audio_pcm_stops; pcm_cancellations_after_replacement=$noise.audio_pcm_cancellations; noise_extrema=@($noise.audio_waveform_peak_min,$noise.audio_waveform_peak_max); waveform_encoding=$noise.audio_waveform_encoding; blank_encoded_extrema=@($blank.audio_waveform_encoded_peak_min,$blank.audio_waveform_encoded_peak_max); noise_encoded_extrema=@($noise.audio_waveform_encoded_peak_min,$noise.audio_waveform_encoded_peak_max); video_choice_ordinal=1; audio_choice_ordinal=1; audio_choice_cancel_retains_generation=$cancelChoice.audio_generation; audio_from_video_generation=$fromVideo.audio_generation; audio_from_video_samples=$fromVideo.audio_total_samples; audio_from_video_rate=$fromVideo.audio_sample_rate; retained_video_generation=$video.video_generation; dummy_video_without_audio_generation=$dummy.video_generation; blank_again_generation=$blankAgain.audio_generation; owner_revision=$final.revision; owner_draft=$final.draft_range } |
        ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputPath 'audio-open-critical-results.json') -Encoding utf8
    $result.assertions+='Native Audio validation without video, real audio-bearing video, and medium Dummy video without audio'
    $result.assertions+='Quiet device-free sink consumes exactly three real accepted-provider silence PCM blocks (3072 samples), ceil-converted draft range, correct provider metadata and worker thread; replacement stops playback without extra stale reads'
    $result.assertions+='Exact 150-minute mono 44.1kHz Dummy silence/noise metadata and actual analyzed sample extrema; active playback replacement; picker Cancel preserves source'
    $result.assertions+='Real multitrack Video ordinal 1 and audio ordinal 1; audio choice Cancel preserves old source; retry opens accepted video path without picker and keeps video generation'
    $result.assertions+='Video close retains independent audio; real-to-blank source generation replaces analyzed content; complete subtitle owner and timing draft preserved throughout'
}
