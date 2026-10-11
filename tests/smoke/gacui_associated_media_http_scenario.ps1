function AssociatedMedia-Fixtures {
    New-Item -ItemType Directory -Path (Join-Path $outputPath 'links'),(Join-Path $outputPath 'out/nested') | Out-Null
    $source=[IO.File]::ReadAllText((Join-Path $outputPath 'export-input.ass'),[Text.Encoding]::UTF8)
    $video=[IO.Path]::GetRelativePath((Join-Path $outputPath 'links'),(Resolve-Path -LiteralPath $SceneChangeVideo).Path).Replace('\','/')
    $audio=[IO.Path]::GetRelativePath((Join-Path $outputPath 'links'),(Join-Path $repo 'tests/fixtures/media-seek/cfr-aac.mp4')).Replace('\','/')
    $headers="[Aegisub Project Garbage]`nVideo File: $video`nAudio File: $audio`nTimecodes File: ../timeline-input.txt`nKeyframes File: ../keyframes-input.txt`nVideo Position: 73`nVideo AR Mode: 4`nVideo AR Value: 1.6`nVideo Zoom Percent: 0.5"
    $linked=$source.Replace('[Aegisub Project Garbage]',$headers)
    foreach($entry in @(@('associated.ass',$linked),@('empty.ass',$source),@('replacement.ass',$linked.Replace("Video File: $video","Video File: $audio")),@('missing-video.ass',$linked.Replace("Video File: $video",'Video File: ../missing-video.mkv')),@('missing-audio.ass',$linked.Replace("Audio File: $audio",'Audio File: ../missing-audio.wav')),@('pseudo.ass',$linked.Replace("Audio File: $audio",'Audio File: dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000')))) {
        [IO.File]::WriteAllText((Join-Path $outputPath ('links/'+$entry[0])),$entry[1],[Text.UTF8Encoding]::new($false))
    }
    $primary=[IO.Path]::GetRelativePath((Join-Path $outputPath 'links'),(Join-Path $repo 'tests/fixtures/media-workflow/primary.mkv')).Replace('\','/')
    $replacement=[IO.Path]::GetRelativePath((Join-Path $outputPath 'links'),(Join-Path $repo 'tests/fixtures/media-workflow/replacement.mkv')).Replace('\','/')
    $explicit=$linked.Replace("Video File: $video","Video File: $primary").Replace("Audio File: $audio","Audio File: $replacement").Replace('Video Position: 73','Video Position: 10')
    [IO.File]::WriteAllText((Join-Path $outputPath 'links/preferences-explicit.ass'),$explicit,[Text.UTF8Encoding]::new($false))
}
function AssociatedMedia-Preferences([int] $Policy,[bool] $Audio,[bool] $Cancel=$false) {
    $before=Export-WaitState {param($s) $s.owner_enabled -and !$s.preferences_open -and $s.associated_complete -and !$s.audio_opening -and !$s.video_opening}
    $configPath=Join-Path $outputPath 'profile/user/config.json'
    $stored=if(Test-Path -LiteralPath $configPath){Read-SharedText $configPath}else{$null}
    Export-Click 'viewMenu'; $null=Export-WaitState {param($s) $s.targets.openPreferences}; Export-Click 'openPreferences'
    $null=Export-WaitState {param($s) $s.preferences_open -and !$s.owner_enabled -and $s.targets.prefGeneral}
    Export-Click 'prefGeneral'; $null=Export-WaitState {param($s) $s.targets.prefLinked}
    Export-Click 'prefLinked'; Export-Key 'prefLinked' '!KeyPress:Home'
    for($step=0;$step -lt $Policy;$step++){Export-Key 'prefLinked' '!KeyPress:Down'}
    Export-Key 'prefLinked' '!KeyPress:Enter'
    $s=Export-WaitState {param($s) $s.preferences_linked_index -eq $Policy}
    if(($s.preferences_linked_items -join ',') -cne 'Never,Always,Ask' -or $s.preferences_linked_text -cne @('Never','Always','Ask')[$Policy]) {throw 'Actual Preferences linked policy labels or selected text differ from literal contract.'}
    if($Cancel -or $Policy -eq 1){Export-Capture 'prefLinked' 'Real General Preferences policy selection before Apply or Cancel'}
    Export-Click 'prefVideo'; $s=Export-WaitState {param($s) $s.targets.prefAudio}
    if($s.preferences_audio_checked -ne $Audio){Export-Click 'prefAudio'}
    $s=Export-WaitState {param($s) $s.preferences_audio_checked -eq $Audio}
    AssociatedMedia-Owner $s $before
    if($s.autoload_mode -ne $before.autoload_mode -or $s.video_open_audio -ne $before.video_open_audio -or
        $s.video_generation -ne $before.video_generation -or $s.audio_generation -ne $before.audio_generation){throw 'Pending real Preferences changed policy, media generation or automatic audio option.'}
    $pending=if(Test-Path -LiteralPath $configPath){Read-SharedText $configPath}else{$null}
    if($pending -cne $stored){throw 'Pending real Preferences flushed the store.'}
    if($Cancel){Export-Click 'prefCancel'}else{
        if($s.preferences_apply_enabled){
            Export-Capture 'prefAudio' 'Real Video Preferences before applying media consumer settings'
            Export-Click 'prefApply'; $null=Export-WaitState {param($s) !$s.preferences_apply_enabled -and $s.autoload_mode -eq $Policy -and $s.video_open_audio -eq $Audio}
            $disk=Read-SharedText $configPath | ConvertFrom-Json
            if($disk.App.Auto.'Load Linked Files' -ne $Policy -or $disk.Video.'Open Audio' -ne $Audio){throw 'Preferences Apply did not persist the two literal media settings.'}
        }
        Export-Click 'prefCancel'
    }
    $final=Export-WaitState {param($s) !$s.preferences_open -and $s.owner_enabled}
    AssociatedMedia-Owner $final $before
    if($final.video_generation -ne $before.video_generation -or $final.audio_generation -ne $before.audio_generation -or
        $final.video_path -cne $before.video_path -or $final.audio_path -cne $before.audio_path){throw 'Applying Preferences reopened or replaced existing media.'}
    if($Cancel){
        if($final.autoload_mode -ne $before.autoload_mode -or $final.video_open_audio -ne $before.video_open_audio){throw 'Cancel retained pending consumer settings.'}
    }elseif($final.autoload_mode -ne $Policy -or $final.video_open_audio -ne $Audio){throw 'Applied consumer settings lost after closing Preferences.'}
    return $final
}
function AssociatedMedia-OrdinaryVideo([string] $Name) {
    $before=AssociatedMedia-Settled
    Timeline-Menu 'videoOpen'; $picker=Export-WaitState {param($s) $s.file_open -and $s.targets.fileName -and $s.targets.fileOpen}
    $path=Join-Path $repo ('tests/fixtures/media-workflow/'+$Name)
    $entry=if($picker.file_directory){[IO.Path]::GetRelativePath($picker.file_directory,$path)}else{$path}
    Export-Type 'fileName' $entry; Export-Click 'fileOpen'
    $s=Export-WaitState {param($s) $s.video_loaded -and !$s.video_opening -and $s.video_path -ceq $path -and $s.video_generation -gt $before.video_generation -and $s.scenechange_auto_generation -eq $s.video_generation -and ($s.scenechange_confirmation_open -or ($s.scenechange_auto_complete -and $s.associated_complete))}
    if($s.scenechange_confirmation_open){Export-Click 'message_no'}
    return AssociatedMedia-Settled
}
function AssociatedMedia-Owner($State,$Before) {
    foreach($field in @('path','revision','modified','can_undo','can_redo','info','attachments','transient_fonts_address','styles','events','extradata','event_extradata','event_addresses','ids','rows','active_row','anchor_row','selected_rows','text_selection','draft','draft_range','start_text')) {
        if(($State.$field | ConvertTo-Json -Depth 8 -Compress) -cne ($Before.$field | ConvertTo-Json -Depth 8 -Compress)) { throw "Associated loading changed owner $field." }
    }
}
function AssociatedMedia-Question([bool] $All = $false) {
    $q=Export-WaitState { param($s) $s.message_open -and $s.message_title -ceq '(Un)Load files?' -and $s.targets.message_yes }
    if($q.owner_enabled -or $q.video_opening -or $q.audio_opening -or $q.scenechange_pending -or $q.associated_complete) { throw 'Associated Ask must be modal and precede its owned video/audio candidates.' }
    foreach($name in $(if($All){@('audio','video','timecodes','keyframes')}else{@()})) {
        if(!$q.message_text.Contains($name)) { throw "Combined Ask omitted $name reference." }
    }
    return $q
}
function AssociatedMedia-Open([string] $Name) {
    $null=Links-OpenSubtitle ('links/'+$Name)
    return AssociatedMedia-Question
}
function AssociatedMedia-Settled {
    return Export-WaitState { param($s) $s.associated_complete -and !$s.audio_opening -and !$s.video_opening -and !$s.scenechange_pending -and !$s.message_open -and $s.owner_enabled -and (!$s.video_loaded -or ($s.scenechange_auto_complete -and $s.scenechange_auto_generation -eq $s.video_generation)) }
}
function AssociatedMedia-Vectors($State) {
    if(($State.timeline_sample -join ',') -cne '0,30,90,150,240,270,330,390' -or ($State.keyframes -join ',') -cne '0,2,7,15,31,63' -or
        ($State.audio_keyframes -join ',') -cne '0,90,390,870,1830,3750') { throw 'Associated timecodes/keyframes/waveform projections differ from independently specified VFR vectors.' }
}
function AssociatedMedia-Save([string] $Name) {
    Export-Click 'fileMenu'; $null=Export-WaitState { param($s) $s.targets.saveSubtitleAs }; Export-Click 'saveSubtitleAs'
    $null=Links-ChooseFile ('out/nested/'+$Name) $true
    return Export-WaitState { param($s) $s.path.EndsWith($Name) -and $s.owner_enabled }
}
function AssociatedMedia-Scenario {
    if($Transport -cne 'http') { throw 'Associated media requires actual native HTTP automation.' }
    $result.visual_artifacts=@()
    $initial=Export-WaitState { param($s) $s.targets.fileMenu -and $s.associated_complete }
    $null=AssociatedMedia-Preferences 0 $true $true
    $null=AssociatedMedia-Preferences 2 $false
    $q=AssociatedMedia-Open 'associated.ass'
    $null=AssociatedMedia-Question $true
    Export-Capture 'message_no' 'Combined ASS associated audio video timecodes keyframes Ask before media candidates'
    $owner=$q
    Export-Click 'message_no'
    $no=AssociatedMedia-Settled
    AssociatedMedia-Owner $no $owner
    if($no.video_loaded -or $no.audio_loaded -or $no.timecodes_file -or $no.keyframes_file) { throw 'Associated Ask No loaded media.' }
    $q=AssociatedMedia-Open 'associated.ass'
    Export-Click 'message_yes'
    $auto=Export-WaitState { param($s) $s.scenechange_confirmation_open -and $s.video_loaded -and $s.targets.message_no }
    if($auto.video_provider -cne 'LsmasNative' -or $auto.video_frames -ne 10000 -or $auto.audio_loaded -or $auto.timecodes_file -or $auto.keyframes_file -or $auto.associated_complete) { throw 'Video acceptance must precede automatic settlement, associated timelines and explicit audio.' }
    Export-Capture 'message_no' 'Automatic SceneChange settles before associated timelines and explicit audio'
    $owner=$auto
    Export-Click 'message_no'
    $null=AssociatedMedia-Settled
    $accepted=Export-WaitState { param($s) $s.associated_complete -and $s.owner_enabled -and $s.requested_frame -eq 73 -and $s.displayed_frame -eq 73 -and $s.surface_drawn_frame -eq 73 }
    if($accepted.video_aspect_mode -ne 4 -or [Math]::Abs($accepted.video_aspect_ratio-1.6) -gt 0.000001 -or [Math]::Abs($accepted.video_zoom-0.5) -gt 0.000001) { throw 'Associated video did not restore custom aspect1.6 and zoom0.5 at saved real frame73.' }
    AssociatedMedia-Owner $accepted $owner
    AssociatedMedia-Vectors $accepted
    if(!$accepted.audio_loaded -or !$accepted.audio_path.EndsWith('cfr-aac.mp4') -or !$accepted.scenechange_auto_complete -or
        $accepted.document_video -cne $accepted.video_path -or $accepted.document_audio -cne $accepted.audio_path -or $accepted.audio_sample_rate -ne 48000) { throw 'Associated acceptance did not use explicit real audio after video/timeline settlement.' }
    Export-Capture 'audioWaveform' 'Accepted associated real audio and retained owner timing waveform'
    $saved=AssociatedMedia-Save 'relocated.ass'
    $lines=[IO.File]::ReadAllLines((Join-Path $outputPath 'out/nested/relocated.ass'))
    foreach($entry in @(@('Video File: ',$saved.document_video),@('Audio File: ',$saved.document_audio))) {
        $expected=$entry[0]+[IO.Path]::GetRelativePath((Join-Path $outputPath 'out/nested'),$entry[1]).Replace('\','/')
        if(!($lines -ccontains $expected)) { throw 'Save As failed to rebase associated media relative to destination.' }
    }
    foreach($header in @('Video Position: 73','Video AR Mode: 4','Video AR Value: 1.600000','Video Zoom Percent: 0.500000')) {
        if(!($lines -ccontains $header)) { throw "Save As lost restored associated video metadata: $header" }
    }
    if(!($lines -ccontains 'Timecodes File: ../../timeline-input.txt') -or !($lines -ccontains 'Keyframes File: ../../keyframes-input.txt')) { throw 'Save As lost associated timeline references.' }
    $q=AssociatedMedia-Open 'missing-video.ass'; Export-Click 'message_yes'
    $failed=AssociatedMedia-Settled
    if($failed.video_path -cne $accepted.video_path -or $failed.audio_path -cne $accepted.audio_path -or !$failed.video_open_error -or !$failed.video_error_visible) { throw 'Failed associated video did not retain previous accepted media and visible diagnostic.' }
    AssociatedMedia-Vectors $failed
    $q=AssociatedMedia-Open 'missing-audio.ass'; Export-Click 'message_yes'
    $failedAudio=AssociatedMedia-Settled
    if($failedAudio.audio_path -cne $accepted.audio_path -or !$failedAudio.audio_open_error -or !$failedAudio.audio_error_visible) { throw 'Failed explicit associated audio replaced retained accepted audio or hid failure.' }
    AssociatedMedia-Vectors $failedAudio
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F9'
    $q=AssociatedMedia-Open 'replacement.ass'; Export-Click 'message_yes'
    $gated=Export-WaitState { param($s) $s.video_gate_waiting -and $s.video_opening -and $s.owner_enabled }
    if($gated.audio_path -cne $accepted.audio_path -or $gated.video_path -cne $accepted.video_path) { throw 'Unaccepted associated candidate replaced retained media.' }
    $q=AssociatedMedia-Open 'empty.ass'; Export-Click 'message_no'
    Export-Key 'fileMenu' '!KeyPress:Ctrl+Shift+F10'
    $cancelled=AssociatedMedia-Settled
    if($cancelled.video_gate_waiting -or $cancelled.video_path -cne $accepted.video_path -or $cancelled.audio_path -cne $accepted.audio_path -or !$cancelled.path.EndsWith('empty.ass')) { throw 'Document generation replacement allowed stale owned media candidate publication.' }
    $null=AssociatedMedia-Preferences 0 $false
    $null=Links-OpenSubtitle 'links/pseudo.ass'
    $never=AssociatedMedia-Settled
    if($never.audio_path -cne $accepted.audio_path -or $never.video_path -cne $accepted.video_path -or $never.document_audio -cne 'dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000') { throw 'Never policy loaded associated media or normalized a pseudo-path.' }
    $pseudo=AssociatedMedia-Save 'pseudo-saved.ass'
    if(!([IO.File]::ReadAllLines((Join-Path $outputPath 'out/nested/pseudo-saved.ass')) -ccontains 'Audio File: dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000')) { throw 'Save As rebased a pseudo-path as a filesystem path.' }
    Timeline-Menu 'videoClose'
    $closed=Export-WaitState { param($s) !$s.video_loaded -and !$s.video_opening -and $s.associated_complete -and $s.owner_enabled }
    AssociatedMedia-Owner $closed $pseudo
    if(!$closed.audio_loaded -or $closed.audio_path -cne $pseudo.audio_path -or $closed.audio_generation -ne $pseudo.audio_generation) { throw 'Actual Video Close changed retained audio source.' }
    $closedSaved=AssociatedMedia-Save 'closed-video.ass'
    $closedHeaders=[IO.File]::ReadAllLines((Join-Path $outputPath 'out/nested/closed-video.ass'))
    foreach($prefix in @('Video File:','Video Position:','Video AR Mode:','Video AR Value:')) {
        if(@($closedHeaders | Where-Object { $_.StartsWith($prefix,[StringComparison]::Ordinal) }).Count) { throw "Video Close Save As retained unloaded video metadata: $prefix" }
    }
    if(!($closedHeaders -ccontains 'Video Zoom Percent: 0.500000') -or !($closedHeaders -ccontains 'Audio File: dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000') -or $closedSaved.document_video -or $closedSaved.audio_path -cne $accepted.audio_path) { throw 'Video Close Save As did not preserve zoom0.5 and exact pseudo audio association while clearing unloaded video.' }
    $null=AssociatedMedia-Preferences 0 $true
    $null=Export-WaitState { param($s) $s.video_open_audio -and $s.autoload_mode -eq 0 }
    Timeline-Menu 'videoOpen'
    $picker=Export-WaitState { param($s) $s.file_open -and $s.targets.fileName -and $s.targets.fileOpen }
    $ordinaryPath=Join-Path $repo 'tests/fixtures/media-workflow/multitrack.mkv'
    $ordinaryEntry=if($picker.file_directory){[IO.Path]::GetRelativePath($picker.file_directory,$ordinaryPath)}else{$ordinaryPath}
    Export-Type 'fileName' $ordinaryEntry; Export-Click 'fileOpen'
    $videoChoice=Export-WaitState { param($s) $s.choice_open -and $s.targets.choices -and $s.targets.choiceAccept }
    if($videoChoice.targets.choices.window_title -cne 'Choose video track') { throw 'Ordinary multitrack Video Open did not expose actual native video track selection.' }
    AssociatedMedia-Owner $videoChoice $closedSaved
    Export-Click 'choices'; Export-Key 'choices' '!KeyPress:Home'; Export-Key 'choices' '!KeyPress:Down'; Export-Click 'choiceAccept'
    $ordinaryQuestion=Export-WaitState { param($s) $s.scenechange_confirmation_open -and $s.targets.message_no -and $s.video_loaded -and !$s.video_opening }
    if($ordinaryQuestion.message_title -cne 'Generate keyframes?' -or $ordinaryQuestion.owner_enabled -or !$ordinaryQuestion.scenechange_pending -or $ordinaryQuestion.scenechange_auto_complete -or
        $ordinaryQuestion.video_path -cne $ordinaryPath -or $ordinaryQuestion.video_frames -ne 50 -or $ordinaryQuestion.video_fps -ne 25 -or !$ordinaryQuestion.video_has_audio -or
        $ordinaryQuestion.audio_path -cne $closedSaved.audio_path -or $ordinaryQuestion.audio_generation -ne $closedSaved.audio_generation -or $ordinaryQuestion.audio_opening -or $ordinaryQuestion.choice_open) { throw 'Ordinary accepted multitrack video must settle stock automatic SceneChange before opening associated audio-track choice.' }
    AssociatedMedia-Owner $ordinaryQuestion $closedSaved
    Export-Capture 'message_no' 'Ordinary multitrack Video automatic SceneChange confirmation before audio track selection'
    Export-Click 'message_no'
    $audioChoice=Export-WaitState { param($s) $s.choice_open -and $s.targets.choiceCancel -and $s.scenechange_auto_complete -and !$s.scenechange_pending -and !$s.message_open }
    if($audioChoice.targets.choiceCancel.window_title -cne 'Choose audio track' -or !$audioChoice.audio_opening -or $audioChoice.owner_enabled -or
        $audioChoice.audio_path -cne $closedSaved.audio_path -or $audioChoice.audio_generation -ne $closedSaved.audio_generation -or $audioChoice.video_generation -ne $ordinaryQuestion.video_generation) { throw 'Real automatic Audio choice did not follow completed SceneChange with prior accepted audio and video generation retained.' }
    AssociatedMedia-Owner $audioChoice $closedSaved
    Export-Capture 'choiceCancel' 'Automatic audio track choice follows stock Generate No; Cancel retains previously accepted explicit audio'
    Export-Click 'choiceCancel'
    $ordinaryFinal=Export-WaitState { param($s) $s.owner_enabled -and !$s.choice_open -and !$s.audio_opening -and !$s.scenechange_pending -and $s.scenechange_auto_complete -and $s.video_loaded -and !$s.video_opening -and $s.surface_drawn_frame -eq $s.displayed_frame -and $s.displayed_frame -ge 0 }
    if($ordinaryFinal.audio_path -cne $closedSaved.audio_path -or $ordinaryFinal.audio_generation -ne $closedSaved.audio_generation -or
        $ordinaryFinal.video_path -cne $ordinaryPath -or $ordinaryFinal.video_generation -ne $ordinaryQuestion.video_generation -or $ordinaryFinal.autoload_mode -ne 0) { throw 'Cancel of ordered automatic Audio choice failed to retain prior real audio and newly accepted multitrack video.' }
    AssociatedMedia-Owner $ordinaryFinal $closedSaved
    $settings=AssociatedMedia-Preferences 1 $true
    $messages=$settings.message_created
    $primaryPath=Join-Path $repo 'tests/fixtures/media-workflow/primary.mkv'
    $replacementPath=Join-Path $repo 'tests/fixtures/media-workflow/replacement.mkv'
    $null=Links-OpenSubtitle 'links/preferences-explicit.ass'
    $always=Export-WaitState {param($s) $s.message_open -or ($s.video_loaded -and $s.associated_complete -and $s.video_path -ceq $primaryPath -and $s.audio_path -ceq $replacementPath)}
    if($always.message_open){
        if(!$always.scenechange_confirmation_open -or $always.message_title -cne 'Generate keyframes?'){throw 'Always linked policy unexpectedly asked for associated files.'}
        Export-Click 'message_no'
    }
    $explicit=AssociatedMedia-Settled
    if($explicit.autoload_mode -ne 1 -or !$explicit.video_open_audio -or !$explicit.video_has_audio -or
        $explicit.video_path -cne $primaryPath -or $explicit.audio_path -cne $replacementPath -or
        $explicit.video_provider -cne 'LsmasNative' -or $explicit.video_frames -ne 50 -or !$explicit.video_vfr -or $explicit.video_fps -ne 16.8 -or
        $explicit.audio_sample_rate -ne 48000 -or $explicit.audio_decoded_samples -ne 96000 -or
        $explicit.document_video -cne $primaryPath -or $explicit.document_audio -cne $replacementPath -or
        $explicit.audio_generation -le $ordinaryFinal.audio_generation -or $explicit.message_created -gt $messages+1){throw 'Always did not consume real linked video and changed explicit audio ahead of automatic embedded audio.'}
    AssociatedMedia-Vectors $explicit
    Export-Capture 'audioWaveform' 'Always policy accepts real associated video and changed explicit audio with auto audio enabled'
    $beforeFalse=AssociatedMedia-Preferences 0 $false
    $falseVideo=AssociatedMedia-OrdinaryVideo 'primary.mkv'
    AssociatedMedia-Owner $falseVideo $beforeFalse
    if($falseVideo.video_generation -le $beforeFalse.video_generation -or $falseVideo.video_path -cne $primaryPath -or !$falseVideo.video_has_audio -or
        $falseVideo.audio_path -cne $replacementPath -or $falseVideo.audio_generation -ne $beforeFalse.audio_generation -or $falseVideo.autoload_mode -ne 0 -or $falseVideo.video_open_audio){throw 'Disabled automatic audio replaced the existing explicit audio during real video open.'}
    Export-Click 'audioMenu'; $null=Export-WaitState {param($s) $s.targets.audioFromVideo}; Export-Click 'audioFromVideo'
    $manual=Export-WaitState {param($s) $s.audio_loaded -and !$s.audio_opening -and $s.audio_path -ceq $primaryPath -and $s.audio_decoded_samples -eq 96000}
    AssociatedMedia-Owner $manual $falseVideo
    if($manual.video_open_audio -or $manual.audio_generation -le $falseVideo.audio_generation -or $manual.audio_sample_rate -ne 48000 -or $manual.video_generation -ne $falseVideo.video_generation){throw 'Manual audio from video did not operate independently of disabled automatic audio.'}
    Export-Click 'audioMenu'; $null=Export-WaitState {param($s) $s.targets.audioClose}; Export-Click 'audioClose'
    $emptyAudio=Export-WaitState {param($s) !$s.audio_loaded -and !$s.audio_opening}
    $enabled=AssociatedMedia-Preferences 0 $true
    if($enabled.audio_loaded){throw 'Applying true automatic audio retroactively opened current video audio.'}
    $autoAudio=AssociatedMedia-OrdinaryVideo 'replacement.mkv'
    AssociatedMedia-Owner $autoAudio $enabled
    if($autoAudio.video_path -cne $replacementPath -or $autoAudio.audio_path -cne $replacementPath -or !$autoAudio.video_open_audio -or
        $autoAudio.audio_sample_rate -ne 48000 -or $autoAudio.audio_decoded_samples -ne 96000 -or $autoAudio.audio_generation -le $manual.audio_generation -or
        $autoAudio.video_frames -ne 50 -or $autoAudio.video_fps -ne 25 -or !$autoAudio.video_has_audio){throw 'Enabled automatic audio did not consume the new real single-track video audio.'}
    Export-Capture 'audioWaveform' 'Automatic audio consumes a new real video after applying Video Preferences'
    [ordered]@{
        tests=@('PreferencesNativeCancelPreservesMedia','PreferencesAlwaysConsumesExplicitAudio','PreferencesDisabledAutoAudioRetainsSource','ManualAudioIgnoresAutomaticPreference','PreferencesEnabledAutoAudioConsumesNewVideo')
        native_policy_labels=@('Never','Always','Ask')
        always=@{policy=$explicit.autoload_mode;automatic_audio=$explicit.video_open_audio;video=[IO.Path]::GetFileName($explicit.video_path);audio=[IO.Path]::GetFileName($explicit.audio_path);video_frames=$explicit.video_frames;active_vfr_fps=$explicit.video_fps;audio_samples=$explicit.audio_decoded_samples;audio_sample_rate=$explicit.audio_sample_rate;combined_question_skipped=$true}
        disabled=@{policy=$falseVideo.autoload_mode;automatic_audio=$falseVideo.video_open_audio;retained_audio=[IO.Path]::GetFileName($falseVideo.audio_path);before_audio_generation=$beforeFalse.audio_generation;after_audio_generation=$falseVideo.audio_generation;before_video_generation=$beforeFalse.video_generation;after_video_generation=$falseVideo.video_generation}
        manual=@{automatic_audio=$manual.video_open_audio;audio=[IO.Path]::GetFileName($manual.audio_path);audio_samples=$manual.audio_decoded_samples;audio_generation=$manual.audio_generation}
        enabled=@{policy=$autoAudio.autoload_mode;automatic_audio=$autoAudio.video_open_audio;audio=[IO.Path]::GetFileName($autoAudio.audio_path);video=[IO.Path]::GetFileName($autoAudio.video_path);audio_samples=$autoAudio.audio_decoded_samples;audio_sample_rate=$autoAudio.audio_sample_rate;video_fps=$autoAudio.video_fps;previous_accepted_audio_generation=$manual.audio_generation;after_audio_generation=$autoAudio.audio_generation}
        owner_revision=$autoAudio.revision;owner_ids=@($autoAudio.ids)
    } | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputPath 'preferences-media-results.json') -Encoding utf8NoBOM
    $result.assertions+=@('PreferencesNativeCancelPreservesMedia','PreferencesAlwaysConsumesExplicitAudio','PreferencesDisabledAutoAudioRetainsSource','ManualAudioIgnoresAutomaticPreference','PreferencesEnabledAutoAudioConsumesNewVideo')
    $result.assertions+='Real Preferences Cancel preserves Ask/disabled audio; native Never/Always/Ask labels, Apply disk values and unchanged current media feed subsequent actual associated and ordinary provider opens'
    $result.assertions+='Always skips associated confirmation and changed explicit replacement audio wins over embedded primary audio; false auto audio retains previous audio; manual from-video works while false; applying true alone does not reopen media, subsequent real replacement video loads its 96000 samples'
    [ordered]@{ video_provider=$accepted.video_provider;video_frames=$accepted.video_frames;restored_requested_frame=$accepted.requested_frame;restored_displayed_frame=$accepted.displayed_frame;restored_drawn_frame=$accepted.surface_drawn_frame;restored_aspect_mode=$accepted.video_aspect_mode;restored_aspect_ratio=$accepted.video_aspect_ratio;restored_zoom=$accepted.video_zoom;audio_provider=$accepted.audio_provider;audio_rate=$accepted.audio_sample_rate;timecodes=@($accepted.timeline_sample);keyframes=@($accepted.keyframes);audio_keyframes=@($accepted.audio_keyframes);failed_video_retained=$true;failed_audio_retained=$true;stale_owned_candidate_cancelled=$true;save_rebased=$true;pseudo_reference='dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000';owner_revision=$closedSaved.revision;closed_video_headers=@($closedHeaders | Where-Object { $_.StartsWith('Video ',[StringComparison]::Ordinal) });closed_video_metadata_cleared=$true;close_retained_audio_generation=$closed.audio_generation;ordinary_auto_audio_ordered=$true;ordinary_video_frames=$ordinaryFinal.video_frames;ordinary_video_generation=$ordinaryFinal.video_generation;ordinary_generate_question_prior_audio_generation=$ordinaryQuestion.audio_generation;ordinary_audio_choice_generation=$audioChoice.audio_generation;ordinary_audio_cancel_retained_generation=$ordinaryFinal.audio_generation;ordinary_choice_title=$audioChoice.targets.choiceCancel.window_title } | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'associated-media-results.json') -Encoding utf8NoBOM
    $result.assertions+='Combined modal Ask No preserves media; Yes accepts real native video, settles automatic SceneChange, applies independent VFR timeline/keyframe vectors, then opens explicit real audio'
    $result.assertions+='Associated failures preserve prior accepted sources with visible diagnostics; document replacement cancels a bounded gated owned candidate without stale publication'
    $result.assertions+='Saved video frame73 is requested, displayed and drawn by the real native source; custom aspect1.6 and zoom0.5 restore after usable presentation and persist with all exact Save As metadata headers'
    $result.assertions+='Actual native Video Close preserves audio, complete subtitle owner and history; subsequent Save As omits unloaded video path/position/aspect metadata while retaining canonical zoom0.500000 and exact pseudo audio reference'
    $result.assertions+='Ordinary native multitrack Video Open with auto-audio enabled settles stock Generate No before real Audio track selection; Cancel retains prior explicit audio and newly accepted video with complete subtitle owner preserved under Never linked policy'
    $result.assertions+='Four ASS associations survive destination-relative Save As; Never preserves media and pseudo-audio reference is never filesystem-rebased'
}
