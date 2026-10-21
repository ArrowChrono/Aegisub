function File03-Fixture {
    $container=Mkv-Fixture
    $container.path=Join-Path $outputPath 'Current video 日本語 Ω.mkv'
    Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/subtitle-intake/currentmulti-ass-utf8.mkv') -Destination $container.path
    $container.bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($container.path))
    $script:matroskaLabels=@('2 (S_TEXT/ASS jpn): ASS review Ω','3 (S_TEXT/UTF8 eng): UTF8 notes')
    return $container
}
function File03-Command($Sample,[bool]$Enabled) {
    $command=$Sample.state.grid.fold_commands.'subtitle/open/video'
    foreach($field in 'exists','enabled'){Folding-RequireField $command $field ([bool])}
    if(!$command.exists -or $command.enabled -ne $Enabled){throw 'Current-video subtitle command disagrees with its actual loaded text-track prerequisite.'}
}
function File03-Menu($Before,[bool]$Enabled) {
    File03-Command $Before $Enabled;$script:file03MenuSequence++;$inputId='file03-current-video-'+$file03MenuSequence
    Entry-ClickTarget (Folding-MenuTarget 'File' ($inputId+'-bar') -MenuBar)
    $target=Folding-MenuTarget 'Open Subtitles from Video' ($inputId+'-command')
    Entry-ClickTarget $target
    $result.current_video_inputs+=@{id=$inputId;process_id=$session.Process.Id;window_id=$target.window.windowId;enabled=$Enabled;caption='Open Subtitles from Video';actual_target_verified=$true}
    if(!$Enabled){Entry-Key 'Esc'}
    if('subtitle/open/video' -cnotin $result.commands){$result.commands+='subtitle/open/video'}
}
function File03-MediaReadiness($Sample,$Reference,[int]$Frame,[switch]$Redraw) {
    $v=$Sample.state.video;$a=$Sample.state.audio
    foreach($field in 'loaded','opening','frame_pending','current_frame_drawn','subtitles_pending','subtitles_ready','visual_pending','failed'){Folding-RequireField $v $field ([bool])}
    foreach($field in 'source_generation','open_revision','timing_revision','frame_revision','subtitle_renderer_revision','drawn_revision','upload_revision','requested_frame','drawn_frame_number','frame_number','displayed_frame'){Folding-RequireField $v $field ([long])}
    foreach($field in 'loaded','opening'){Folding-RequireField $a $field ([bool])}
    foreach($field in 'source_generation','open_revision'){Folding-RequireField $a $field ([long])}
    Folding-RequireField $v 'path' ([string]);Folding-RequireField $a 'path' ([string])
    if($v.failed -or $v.subtitles_error){throw 'FILE03 actual video presentation or subtitle rendering failed.'}
    if($Reference) {
        if(!$v.loaded -or $v.opening -or $a.opening){throw 'Current-video intake changed an already settled media source lifecycle.'}
        foreach($field in 'path','source_generation','open_revision','timing_revision') {
            if($v.$field -cne $Reference.state.video.$field){throw ('Current-video subtitle intake changed its retained video '+$field)}
        }
        foreach($field in 'loaded','path','source_generation','open_revision') {
            if($a.$field -cne $Reference.state.audio.$field){throw ('Current-video subtitle intake changed its retained audio '+$field)}
        }
        if($v.requested_frame -ne $Frame){throw 'Current-video subtitle intake sought away from the retained nonzero requested frame.'}
    }
    if(!$Reference -and $Frame -lt 0){$Frame=[int]$v.requested_frame}
    $ready=$v.loaded -and !$v.opening -and !$v.frame_pending -and $v.current_frame_drawn -and !$v.subtitles_pending -and !$v.visual_pending -and $v.subtitles_ready -and
        $v.requested_frame -eq $Frame -and $v.drawn_frame_number -eq $Frame -and $v.frame_number -eq $Frame -and $v.displayed_frame -eq $Frame -and $v.upload_revision -eq $v.drawn_revision
    if($Redraw -and ($v.frame_revision -le $Reference.state.video.frame_revision -or $v.upload_revision -le $Reference.state.video.upload_revision -or $v.drawn_revision -le $Reference.state.video.drawn_revision)){$ready=$false}
    if($ready -and (!$v.host.visible -or !$v.host.display_host_matches -or $v.host.process_id -ne $session.Process.Id -or $v.host.hwnd -ne $Sample.state.hwnd -or $v.host.window_id -cne $Sample.state.window_id)){throw 'FILE03 drawn video is not on the actual owned current main window.'}
    return $ready
}
function File03-WaitMedia([string]$Id,$Reference,[int]$Frame,[switch]$Redraw,[int]$Seconds=20) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $sample=Grid-Observe $Id
        if(File03-MediaReadiness $sample $Reference $Frame -Redraw:$Redraw){return $sample}
    }while($deadline.Elapsed.TotalSeconds -lt $Seconds)
    throw ('FILE03 actual media draw did not finish within its declared finite job boundary: '+$Id)
}
function File03-Seek75($Before,[string]$Id) {
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -ceq 'Jump to').Count -eq 1}
    Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '75';Entry-Click 'OK' 'Jump to'
    $sample=File03-WaitMedia $Id $null 75
    if(!(File03-MediaReadiness $sample $Before 75)){throw 'Explicit FILE03 seek changed its actual source rather than only the requested frame.'}
    return $sample
}
function File03-RecordMedia([string]$Id,$Sample,$Reference,[bool]$Redraw) {
    $result.media_preservation+=@{id=$Id;process_id=$session.Process.Id;path=[IO.Path]::GetFileName($Sample.state.video.path);frame=$Sample.state.video.drawn_frame_number;
        video_source_generation=$Sample.state.video.source_generation;video_open_revision=$Sample.state.video.open_revision;timing_revision=$Sample.state.video.timing_revision;
        audio_path=$Sample.state.audio.path;audio_source_generation=$Sample.state.audio.source_generation;audio_open_revision=$Sample.state.audio.open_revision;
        previous_renderer_revision=$Reference.state.video.subtitle_renderer_revision;renderer_revision=$Sample.state.video.subtitle_renderer_revision;
        previous_frame_revision=$Reference.state.video.frame_revision;frame_revision=$Sample.state.video.frame_revision;previous_upload_revision=$Reference.state.video.upload_revision;upload_revision=$Sample.state.video.upload_revision;
        previous_drawn_revision=$Reference.state.video.drawn_revision;drawn_revision=$Sample.state.video.drawn_revision;required_redraw=$Redraw;linked_policy=[long](Entry-Config).App.Auto.'Load Linked Files'}
}
function File03-Track([string]$Id,[int]$Index,[switch]$Cancel) {
    $dialog=Mkv-TrackDialog $Id
    $result.track_choices+=@{id=$Id;process_id=$session.Process.Id;window_id=$dialog.window.windowId;cancel=$Cancel.IsPresent;index=$(if($Cancel){$null}else{[long]$Index})}
    if($Cancel){Entry-Click 'Cancel' 'Multiple subtitle tracks found'}else{Mkv-Choose $dialog $Index}
    return $dialog
}
function File03-NoTrack {
    TextCharset-NoOptions;$tree=Entry-Tree
    if(@($tree.SubWindows|Where-Object title -ceq 'Multiple subtitle tracks found').Count){throw 'Cancelled/guarded current-video route unexpectedly retained track options.'}
}
function File03-NeverLinked {
    $registered=@((Get-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Raw|ConvertFrom-Json).Default.'app/options')
    if(($registered -join ',') -cne 'Ctrl-Shift-P'){throw 'FILE03 Preferences input differs from its actual accepted fixture binding.'}
    $main=Entry-Window (Entry-Tree);Entry-Key 'Ctrl+Shift+P'
    $receipt=Get-Content (Join-Path $outputPath 'requests.jsonl') -Tail 1|ConvertFrom-Json
    if($receipt.operation -cne 'IO' -or $receipt.command -cne '!KeyPress:Ctrl+Shift+P' -or $receipt.window_id -cne $main.windowId -or $receipt.process_id -ne $session.Process.Id){throw 'FILE03 Preferences did not issue its exact owned registered shortcut request.'}
    $proof=[ordered]@{id='file03-preferences-open';process_id=$session.Process.Id;window_id=$main.windowId;chord='Ctrl+Shift+P';registered_chords=$registered;request_sequence=$receipt.sequence;request=$receipt}
    $proof|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'file03-preferences-input.json') -Encoding utf8NoBOM
    $result.preferences_inputs+=@{id=$proof.id;process_id=$proof.process_id;window_id=$proof.window_id;chord=$proof.chord;registered_chords=$registered;request_sequence=$receipt.sequence}
    $null=Entry-WaitPreferences;Entry-Page 'General'
    $null=Entry-FormReadback 'Automatically load linked files' 'Always' -Kind 'ComboBox'
    Entry-ClickTarget (Entry-Field 'Automatically load linked files' -Kind 'ComboBox')
    $tree=Entry-Wait {param($t)
        $rows=@(foreach($popup in $t.Popups){Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin @('Never','Always','Ask')}})|Sort-Object {$_.node.bounds.y1}
        if($rows.Count -ne 3 -or (@($rows|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne 'Never,Always,Ask'){return $false}
        for($i=0;$i -lt 3;$i++) {
            foreach($bounds in @($rows[$i].window.bounds)+@($rows[$i].ancestors|ForEach-Object bounds)){if(!(Entry-Visible $rows[$i].node ([pscustomobject]@{bounds=$bounds}))){return $false}}
            if($i -gt 0 -and $rows[$i-1].node.bounds.y2 -gt $rows[$i].node.bounds.y1){return $false}
        }
        return $true
    }
    $never=@(foreach($popup in $tree.Popups){Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -ceq 'Never'}})
    $popup=$never[0].window;$bounds=$never[0].node.bounds|ConvertTo-Json -Compress
    Entry-CaptureImage 'file03-linked-policy-popup' $tree -NativeWindow $popup
    $fresh=Entry-Tree;$freshPopup=@($fresh.Popups|Where-Object windowId -ceq $popup.windowId)
    if($freshPopup.Count -ne 1){throw 'Linked-policy popup changed its actual native window identity before input.'}
    $never=@(Entry-Nodes $freshPopup[0]|Where-Object {(Entry-NodeText $_.node) -ceq 'Never' -and ($_.node.bounds|ConvertTo-Json -Compress) -ceq $bounds})
    if($never.Count -ne 1){throw 'Linked-policy input target changed its exact realized allocation before input.'}
    foreach($clip in @($popup.bounds)+@($never[0].ancestors|ForEach-Object bounds)){if(!(Entry-Visible $never[0].node ([pscustomobject]@{bounds=$clip}))){throw 'Linked-policy target is clipped before native input.'}}
    Entry-ClickTarget $never[0];$null=Entry-FormReadback 'Automatically load linked files' 'Never' -Kind 'ComboBox'
    Entry-Click 'OK' 'Preferences';$null=Entry-Wait {param($t) !@($t.SubWindows|Where-Object title -ceq 'Preferences').Count}
    Folding-RequireField (Entry-Config).App.Auto 'Load Linked Files' ([long])
    if((Entry-Config).App.Auto.'Load Linked Files' -ne 0){throw 'Ordinary-input phase did not explicitly accept the Never linked-file policy.'}
    $result.linked_policy_transition=@{from=[long]1;to=[long]0;route='app/options';actual_choice='Never'}
    $result.commands+='app/options'
}
function Assert-File03CompositionReport($Report,[string]$Directory,[int]$ExpectedPort) {
    foreach($field in 'normal_exit','encoding_configuration_unchanged','text_settings_persisted'){if($Report.$field -isnot [bool] -or !$Report.$field){throw 'FILE03 completion/settings/encoding proofs must be typed true.'}}
    $cases=@('EntryFile03NoVideoCommandIsDisabledWithoutReplacement','EntryFile03SharedProfileFullCharsetFamilyComposesBeforeVideo','EntryFile03CurrentVideoDirtyCancelPrecedesTrackSelection',
        'EntryFile03CurrentVideoTrackCancelRetainsDocumentVideoAndConfiguration','EntryFile03CurrentVideoAssTrackAdoptsFullMetadataWithVideoIdentityRetained',
        'EntryFile03CurrentVideoAssConversionCancelAndSavePreserveContainer','EntryFile03CurrentVideoUtf8TrackAdoptsIndependentRawTimes',
        'EntryFile03OrdinaryRecentUsesContainerReplacementWithoutCharsetOverride','EntryFile03RestartSavedAssAndOriginalContainerComposeWithThreeNormalProcesses')
    $routes=@('subtitle/open','subtitle/open/video','subtitle/open/charset','audio/open/blank','video/open','video/jump','grid/selection/anchor','subtitle/save/as','app/options','recent/subtitle/1','subtitle/save')
    if($Report.scenario -cne 'real-entry-file03-composition' -or $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($cases -join ',') -or
        $Report.commands -isnot [array] -or ($Report.commands -join ',') -cne ($routes -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count){throw 'FILE03 exact nine-case/route/failure inventory differs.'}
    $phases=@('file03-first','file03-saved-restart','file03-container-restart')
    if($Report.launches -isnot [array] -or $Report.launches.Count -ne 3 -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 3){throw 'FILE03 requires three distinct normal GUI process lifetimes.'}
    for($i=0;$i -lt 3;$i++) {
        $launch=$Report.launches[$i]
        if($launch.phase -cne $phases[$i] -or $launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'FILE03 exact process phase/PID/typed zero exit differs.'}
    }
    $uia=$Report.uia_client
    foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'FILE03 UIA completion must be explicitly typed.'}}
    if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
        $uia.requests -isnot [long] -or $uia.requests -ne 3 -or $uia.process_id -isnot [long] -or $uia.process_id -le 0){throw 'FILE03 requires one exact three-request normal UIA client.'}
    if($Report.current_video_inputs -isnot [array] -or $Report.current_video_inputs.Count -ne 5){throw 'FILE03 requires five actual current-video menu input boundaries.'}
    for($i=0;$i -lt 5;$i++) {
        $inputRecord=$Report.current_video_inputs[$i]
        if($inputRecord.id -cne ('file03-current-video-'+($i+1)) -or $inputRecord.process_id -isnot [long] -or $inputRecord.process_id -ne $Report.launches[0].process_id -or
            $inputRecord.window_id -isnot [string] -or !$inputRecord.window_id -or $inputRecord.enabled -isnot [bool] -or $inputRecord.enabled -ne ($i -gt 0) -or
            $inputRecord.caption -cne 'Open Subtitles from Video' -or $inputRecord.actual_target_verified -isnot [bool] -or !$inputRecord.actual_target_verified){throw 'FILE03 current-video actual menu target/typed availability differs.'}
    }
    $sources=@('legacy-windows1252.txt','legacy-windows1252-no-header.sub','legacy café €.ass','forced 日本語 Ω.srt')
    $choiceIds=@('file03-txt-charset','file03-sub-charset','file03-ass-charset','file03-srt-charset')
    if($Report.charset_pickers -isnot [array] -or $Report.charset_pickers.Count -ne 4 -or $Report.charset_choices -isnot [array] -or ($Report.charset_choices.id -join ',') -cne ($choiceIds -join ',')){throw 'FILE03 full charset-family picker/choice inventory differs.'}
    for($i=0;$i -lt 4;$i++) {
        $picker=$Report.charset_pickers[$i];$choice=$Report.charset_choices[$i];$expectedPhase=if($i -eq 0){'TextFrontend'}else{'Worker'};$label=if($i -eq 3){'Unicode (UTF-16LE)'}else{'Western (Windows-1252)'}
        if($picker.id -cne ('charset-picker-'+($i+1)) -or $picker.source -cne $sources[$i] -or $picker.process_id -isnot [long] -or $picker.process_id -ne $Report.launches[0].process_id -or
            $picker.title -cne 'Open ASS / SSA / SRT / TXT / MicroDVD subtitles with charset' -or $picker.cancel -isnot [bool] -or $picker.cancel -or $picker.menu -isnot [bool] -or $picker.menu -ne ($i -eq 0) -or
            $choice.process_id -isnot [long] -or $choice.process_id -ne $Report.launches[0].process_id -or $choice.window_id -isnot [string] -or !$choice.window_id -or
            $choice.cancel -isnot [bool] -or $choice.cancel -or $choice.label -cne $label -or $choice.pending_phase -cne $expectedPhase -or $choice.pending_loading -isnot [bool] -or
            $choice.pending_loading -ne ($i -ne 0) -or $choice.realized_target_verified -isnot [bool] -or !$choice.realized_target_verified){throw 'FILE03 charset family source, process, phase or exact realized label differs.'}
    }
    if($Report.text_options -isnot [array] -or $Report.text_options.Count -ne 1 -or $Report.text_options[0].id -cne 'file03-txt-options' -or
        $Report.text_options[0].process_id -isnot [long] -or $Report.text_options[0].loading -isnot [bool] -or $Report.text_options[0].loading -or $Report.text_options[0].process_id -ne $Report.launches[0].process_id -or
        $Report.text_options[0].window_id -isnot [string] -or !$Report.text_options[0].window_id){throw 'FILE03 TXT frontend options inventory differs.'}
    if($Report.fps_choices -isnot [array] -or $Report.fps_choices.Count -ne 1 -or $Report.fps_choices[0].id -cne 'file03-sub-fps' -or
        $Report.fps_choices[0].process_id -isnot [long] -or $Report.fps_choices[0].cancel -isnot [bool] -or $Report.fps_choices[0].cancel -or $Report.fps_choices[0].index -isnot [long] -or $Report.fps_choices[0].index -ne 3 -or
        $Report.fps_choices[0].process_id -ne $Report.launches[0].process_id -or $Report.fps_choices[0].window_id -isnot [string] -or !$Report.fps_choices[0].window_id){throw 'FILE03 SUB worker FPS inventory differs.'}
    $trackIds=@('file03-track-cancel','file03-ass-track','file03-utf8-track','file03-recent-track','file03-startup-track')
    if($Report.track_choices -isnot [array] -or ($Report.track_choices.id -join ',') -cne ($trackIds -join ',')){throw 'FILE03 exact current/Recent/startup track inventory differs.'}
    for($i=0;$i -lt 5;$i++) {
        $track=$Report.track_choices[$i];$pidIndex=if($i -eq 4){2}else{0}
        if($track.process_id -isnot [long] -or $track.process_id -ne $Report.launches[$pidIndex].process_id -or $track.window_id -isnot [string] -or !$track.window_id -or
            $track.cancel -isnot [bool] -or $track.cancel -ne ($i -eq 0) -or $null -eq $track.PSObject.Properties['index'] -or ($i -eq 0 -and $null -ne $track.index) -or
            ($i -gt 0 -and ($track.index -isnot [long] -or $track.index -ne $(if($i -eq 1){0}else{1})))){throw 'FILE03 track process/typed cancellation/independent index differs.'}
    }
    if($Report.progress_jobs -isnot [array] -or ($Report.progress_jobs.id -join ',') -cne 'current-ass,current-utf8,ordinary-recent,ordinary-startup'){throw 'FILE03 accepted runner job inventory differs.'}
    for($i=0;$i -lt 4;$i++) {
        $job=$Report.progress_jobs[$i];$pidIndex=if($i -eq 3){2}else{0}
        foreach($field in 'observed_progress_controls','normal_adoption','no_pending_progress'){if($job.$field -isnot [bool]){throw 'FILE03 runner completion fields must be typed.'}}
        if(!$job.normal_adoption -or !$job.no_pending_progress -or $job.process_id -isnot [long] -or $job.process_id -ne $Report.launches[$pidIndex].process_id -or
            $job.source -cne 'Current video 日本語 Ω.mkv' -or $job.progress_windows -isnot [array] -or ($job.observed_progress_controls -ne ($job.progress_windows.Count -gt 0))){throw 'FILE03 runner must finish adoption and retire optional observed progress on its own process/source.'}
    }
    $mediaIds=@('dirty-cancel','track-cancel','ass-adopt','ass-save','utf8-adopt')
    if($Report.media_preservation -isnot [array] -or ($Report.media_preservation.id -join ',') -cne ($mediaIds -join ',')){throw 'FILE03 exact media preservation boundaries differ.'}
    $firstMedia=$Report.media_preservation[0]
    for($i=0;$i -lt 5;$i++) {
        $media=$Report.media_preservation[$i]
        foreach($field in 'video_source_generation','video_open_revision','timing_revision','audio_source_generation','audio_open_revision','previous_renderer_revision','renderer_revision','previous_frame_revision','frame_revision','previous_upload_revision','upload_revision','previous_drawn_revision','drawn_revision','frame','linked_policy'){if($media.$field -isnot [long]){throw 'FILE03 media identity/frame/policy must be explicitly typed.'}}
        if($media.process_id -isnot [long] -or $media.process_id -ne $Report.launches[0].process_id -or $media.path -cne 'Current video 日本語 Ω.mkv' -or $media.frame -ne 75 -or $media.linked_policy -ne 1 -or $media.upload_revision -ne $media.drawn_revision -or
            $media.audio_path -cne 'dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000' -or $media.required_redraw -isnot [bool] -or $media.required_redraw -ne ($i -in @(2,4)) -or
            ($media.required_redraw -and ($media.frame_revision -le $media.previous_frame_revision -or $media.upload_revision -le $media.previous_upload_revision -or $media.drawn_revision -le $media.previous_drawn_revision))){throw 'FILE03 current-video adoption must preserve actual nonzero source/frame/audio with Always policy and fresh draw when required.'}
        foreach($field in 'video_source_generation','video_open_revision','timing_revision','audio_source_generation','audio_open_revision') {
            if($media.$field -le 0 -or $media.$field -ne $firstMedia.$field){throw 'FILE03 current-video intake changed its exact retained audio/video source identity.'}
        }
    }
    if($Report.preferences_inputs -isnot [array] -or $Report.preferences_inputs.Count -ne 1){throw 'FILE03 requires one actual owned Preferences shortcut receipt.'}
    $inputRecord=$Report.preferences_inputs[0];$inputProof=Get-Content (Join-Path $Directory 'file03-preferences-input.json') -Raw|ConvertFrom-Json
    if($inputRecord.id -cne 'file03-preferences-open' -or $inputRecord.process_id -isnot [long] -or $inputRecord.process_id -ne $Report.launches[0].process_id -or
        $inputRecord.window_id -isnot [string] -or !$inputRecord.window_id -or $inputRecord.chord -cne 'Ctrl+Shift+P' -or $inputRecord.registered_chords -isnot [array] -or
        ($inputRecord.registered_chords -join ',') -cne 'Ctrl-Shift-P' -or $inputRecord.request_sequence -isnot [long] -or $inputRecord.request_sequence -le 0 -or
        $inputProof.request.process_id -ne $inputRecord.process_id -or $inputProof.request.sequence -ne $inputRecord.request_sequence -or $inputProof.request.window_id -cne $inputRecord.window_id -or
        $inputProof.request.operation -cne 'IO' -or $inputProof.request.command -cne '!KeyPress:Ctrl+Shift+P'){throw 'FILE03 Preferences seed/input/owned actual request linkage differs.'}
    $transition=$Report.linked_policy_transition
    if($transition.from -isnot [long] -or $transition.from -ne 1 -or $transition.to -isnot [long] -or $transition.to -ne 0 -or $transition.route -cne 'app/options' -or $transition.actual_choice -cne 'Never'){throw 'FILE03 ordinary phase must explicitly follow the accepted real Preferences policy transition.'}
    $backupIds=@('file03-legacy-ass','file03-forced-srt','file03-saved-ass-recovery','file03-saved-ass-restart');$backupSources=@('legacy café €.ass','forced 日本語 Ω.srt','FILE03 video saved.ass','FILE03 video saved.ass')
    if($Report.backup_evidence -isnot [array] -or ($Report.backup_evidence.id -join ',') -cne ($backupIds -join ',')){throw 'FILE03 exact enabled source-backup inventory differs.'}
    for($i=0;$i -lt 4;$i++) {
        $backup=$Report.backup_evidence[$i];$expected=[IO.Path]::GetFileNameWithoutExtension($backupSources[$i])+'.ORIGINAL'+[IO.Path]::GetExtension($backupSources[$i])
        if($backup.source -cne $backupSources[$i] -or $backup.backup -cne $expected -or $backup.bytes_match -isnot [bool] -or !$backup.bytes_match){throw 'FILE03 original-source backup bytes or identity differ.'}
    }
    if($Report.startup_inputs -isnot [array] -or $Report.startup_inputs.Count -ne 2){throw 'FILE03 requires ordinary saved-ASS and original-container positional startups.'}
    for($i=0;$i -lt 2;$i++) {
        $inputRecord=$Report.startup_inputs[$i];$phase=$phases[$i+1];$filename=if($i -eq 0){'FILE03 video saved.ass'}else{'Current video 日本語 Ω.mkv'};$modalCount=if($i -eq 0){3}else{2}
        $spawn=Get-Content (Join-Path $Directory ('spawn-'+$phase+'.json')) -Raw|ConvertFrom-Json;$native=Get-Content (Join-Path $Directory ('startup-'+$phase+'-native.json')) -Raw|ConvertFrom-Json
        if($inputRecord.phase -cne $phase -or $inputRecord.expected_modals -isnot [long] -or $inputRecord.expected_modals -ne $modalCount -or $inputRecord.operand -isnot [string] -or [IO.Path]::GetFileName($inputRecord.operand) -cne $filename -or
            $inputRecord.arguments -isnot [array] -or $inputRecord.arguments.Count -ne 5 -or @($inputRecord.arguments|Where-Object {$_ -isnot [string]}).Count -or $inputRecord.arguments[0] -cne '--profile-dir' -or $inputRecord.arguments[2] -cne '--automation-port' -or $inputRecord.arguments[3] -cne [string]$ExpectedPort -or
            $spawn.process_id -ne $Report.launches[$i+1].process_id -or ($spawn.arguments -join "`n") -cne ($inputRecord.arguments -join "`n") -or $spawn.arguments[-1] -cne $inputRecord.operand -or
            $native.process_id -ne $Report.launches[$i+1].process_id -or $null -eq $native.PSObject.Properties['error'] -or $null -ne $native.error -or $native.readiness_timeout_seconds -isnot [long] -or $native.readiness_timeout_seconds -ne 5 -or $native.readiness_elapsed_ms -isnot [long] -or $native.readiness_elapsed_ms -lt 0 -or $native.readiness_elapsed_ms -ge 5000 -or
            $native.modals -isnot [array] -or $native.modals.Count -ne $modalCount -or @($native.modals.hwnd|Sort-Object -Unique).Count -ne $modalCount){throw 'FILE03 ordinary startup process/argv/deadline/init-modal inventory differs.'}
        foreach($field in 'expected_load_error','expected_text_import','expected_fps_choice'){if($native.$field -isnot [bool] -or $native.$field){throw 'FILE03 ordinary startup requested an unrelated pending phase.'}}
        if($native.expected_matroska_track -isnot [bool] -or $native.expected_matroska_track -ne ($i -eq 1) -or $native.owner.Enabled -isnot [bool] -or $native.owner.Enabled -ne ($i -eq 0) -or
            $native.owner.Handle -isnot [long] -or $native.owner.Handle -le 0 -or $native.owner.Visible -isnot [bool] -or !$native.owner.Visible -or $native.owner.Class -cne 'VczhWindow' -or $native.owner.ProcessId -isnot [long] -or $native.owner.ProcessId -ne $Report.launches[$i+1].process_id -or $native.owner.Text -cne $(if($i -eq 0){'AegisubGac | FILE03 video saved.ass'}else{'AegisubGac | No document'})){throw 'FILE03 startup did not retain its exact saved-ASS or pending empty native owner.'}
        if($i -eq 1 -and ($native.matroska_track.Text -cne 'Multiple subtitle tracks found' -or $native.matroska_track.Class -cne 'VczhWindow' -or
            $native.matroska_track.ProcessId -isnot [long] -or $native.matroska_track.ProcessId -ne $Report.launches[2].process_id -or $native.matroska_track.Visible -isnot [bool] -or !$native.matroska_track.Visible -or $native.matroska_track.Enabled -isnot [bool] -or !$native.matroska_track.Enabled -or $native.matroska_track.Owner -ne $native.owner.Handle)){throw 'FILE03 original-container startup lacks its owned enabled track chooser.'}
        foreach($modal in $native.modals) {if($modal.process_id -ne $Report.launches[$i+1].process_id -or $modal.owner -ne $native.owner.Handle -or $modal.seen_closed -isnot [bool] -or !$modal.seen_closed -or $modal.hwnd -isnot [long] -or $modal.hwnd -le 0 -or $modal.seen_ms -isnot [long] -or $modal.seen_ms -lt 0 -or $modal.closed_ms -isnot [long] -or $modal.closed_ms -lt $modal.seen_ms){throw 'FILE03 startup initialization modal identities/retirement differ.'}}
    }
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.startup_inputs=@();$result.charset_pickers=@();$result.charset_choices=@();$result.backup_evidence=@();$result.text_options=@();$result.fps_choices=@();$result.track_choices=@();$result.progress_jobs=@();$result.media_preservation=@();$result.current_video_inputs=@();$result.preferences_inputs=@()
    $script:file03MenuSequence=0;$script:entryCharsetPickerSequence=0;$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    TextCharset-Config;$configuration=Entry-Config;$configuration.App.Auto.'Load Linked Files'=[long]1;$configuration.Video.'Script Resolution Mismatch'=[long]0;$configuration.Video.'Open Audio'=$false;$configuration.Video.'Subtitle Sync'=$true
    $configuration|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'subtitle/save/as'=@('Ctrl-Shift-S');'subtitle/open/charset'=@('Ctrl-Shift-O');'app/options'=@('Ctrl-Shift-P');'video/jump'=@('Ctrl-G')}}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $textFixture=TextCharset-Fixtures;$charsetFixture=Char-Fixtures;$container=File03-Fixture;$ownerFixture=Recent-Fixture (Join-Path $outputPath 'FILE03 previous.ass') 'FILE03 previous'
    $videoSaved=Join-Path $outputPath 'FILE03 video saved.ass';$startupSaved=Join-Path $outputPath 'FILE03 startup saved.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;initial_task_attempt_budget=3;additional_authorized_attempts=0;task_attempt_budget=3;
        text=$textFixture.txt;microdvd=$textFixture.sub;ass=$charsetFixture.ass;srt=$charsetFixture.srt;container_ass=$container.ass;container_utf8=$container.utf8;track_labels=$script:matroskaLabels;
        current_video_policy=[long]1;ordinary_policy=[long]0;retained_frame=[long]75;media_open_job_seconds=45;publication_seconds=20;progress='optional observed modal; required complete adoption and no pending progress'}|
        ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'file03-composition-literal-oracle.json') -Encoding utf8NoBOM
    $encodingBefore=Char-EncodingConfiguration;$null=Entry-Start 'file03-first';$session.Resize(1920,1000)
    $null=Entry-Wait {param($t) $b=$t.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $empty=Grid-Wait 'file03-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Entry-Picker $ownerFixture.path;$result.commands+='subtitle/open';$order=@($ownerFixture.path);$owner=Recent-WaitAdopt 'file03-owner' $ownerFixture.path $order -Clean;Recent-Content $owner $ownerFixture -Clean
    File03-Menu $owner $false;$kept=Recent-WaitAdopt 'file03-no-video-retained' $ownerFixture.path $order;Recent-Preserve $kept $owner;Recent-Store $kept $order -Disk;File03-NoTrack
    Entry-Evidence 'EntryFile03NoVideoCommandIsDisabledWithoutReplacement' $kept.tree -Image
    Entry-Picker $textFixture.sources.txt.path -Charset -CharsetMenu;$result.commands+='subtitle/open/charset'
    $dialog=Char-Dialog 'file03-txt-charset' -PendingPhase TextFrontend;Char-Choose $dialog 'Western (Windows-1252)' 'file03-txt-charset'
    $options=TextCharset-Options 'file03-txt-options' $owner $order;Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'OK' 'Text import options'
    $prior=$order;$order=@($textFixture.sources.txt.path)+$order;$txt=Char-WaitContent 'file03-txt' $textFixture.sources.txt.path $order $textFixture.txt $prior;Char-Content $txt $textFixture.sources.txt.path $textFixture.txt -Adopted;$txt=Char-RawTimes $txt $textFixture.txt.times 'file03-txt'
    Entry-Picker $textFixture.sources.sub.path -Charset;$dialog=Char-Dialog 'file03-sub-charset';Char-Choose $dialog 'Western (Windows-1252)' 'file03-sub-charset'
    $fps=Micro-FpsDialog 'file03-sub-fps';$result.fps_choices+=@{id='file03-sub-fps';process_id=$session.Process.Id;window_id=$fps.window.windowId;cancel=$false;index=[long]3};Micro-Choose $fps 3
    $prior=$order;$order=@($textFixture.sources.sub.path)+$order;$sub=Char-WaitContent 'file03-sub' $textFixture.sources.sub.path $order $textFixture.sub $prior;Char-Content $sub $textFixture.sources.sub.path $textFixture.sub -Adopted;$sub=Char-RawTimes $sub $textFixture.sub.times 'file03-sub'
    Entry-Picker $charsetFixture.legacy.path -Charset;$dialog=Char-Dialog 'file03-ass-charset';Char-Choose $dialog 'Western (Windows-1252)' 'file03-ass-charset'
    $prior=$order;$order=@($charsetFixture.legacy.path)+$order;$ass=Char-WaitContent 'file03-ass' $charsetFixture.legacy.path $order $charsetFixture.ass $prior;Char-Content $ass $charsetFixture.legacy.path $charsetFixture.ass -Adopted;Char-Backup 'file03-legacy-ass' $charsetFixture.legacy.path $charsetFixture.legacy.bytes
    Entry-Picker $charsetFixture.utf16.path -Charset;$dialog=Char-Dialog 'file03-srt-charset';Char-Choose $dialog 'Unicode (UTF-16LE)' 'file03-srt-charset'
    $prior=$order;$order=@($charsetFixture.utf16.path)+$order;$srt=Char-WaitContent 'file03-srt' $charsetFixture.utf16.path $order $charsetFixture.srt $prior;Char-Content $srt $charsetFixture.utf16.path $charsetFixture.srt -Adopted;$srt=Char-RawTimes $srt $charsetFixture.srt.times 'file03-srt';Char-Backup 'file03-forced-srt' $charsetFixture.utf16.path $charsetFixture.utf16.bytes;TextCharset-NoOptions;TextCharset-Sources $textFixture;Char-Sources $charsetFixture
    Entry-Evidence 'EntryFile03SharedProfileFullCharsetFamilyComposesBeforeVideo' $srt.tree -Image
    $script:recombineTimingCaptions=@{audio='Audio';silence='Open 2h30 Blank Audio'};$audio=RecombineTiming-OpenSilence $srt 'file03-audio'
    Entry-Picker $container.path -Video;$result.commands+='video/open'
    $video=File03-WaitMedia 'file03-video-open' $null -1 -Seconds 45
    if($video.state.video.path -cne $container.path -or !$video.state.audio.loaded -or $video.state.video.frame_width -ne 64 -or $video.state.video.frame_height -ne 48){throw 'FILE03 did not open its actual playable Matroska and independent blank audio sources.'}
    $media=File03-Seek75 $video 'file03-frame75';$result.commands+='video/jump';File03-Command $media $true
    $null=Structural-Select $media @(1,2);Selection-Menu 'grid/selection/anchor';$retainedBody='FILE03 retained SRT café Ω😀'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'file03-pinned') 'body') $retainedBody;$dirty=Grid-Wait 'file03-dirty' {param($s) $s.document.modified}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'file03-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5};Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.753'
    $pending=Grid-Wait 'file03-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.753'};$media=File03-Seek75 $media 'file03-draft-drawn'
    $configBefore=Visual-ConfigBytes;File03-Menu $pending $true;Recent-Decision $pending 2 'file03-dirty-cancel'
    $kept=Recent-WaitAdopt 'file03-dirty-retained' $charsetFixture.utf16.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5;File03-NoTrack;$kept=File03-WaitMedia 'file03-dirty-media' $media 75;File03-RecordMedia 'dirty-cancel' $kept $media $false;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Current-video dirty cancellation changed full configuration.'}
    Entry-Evidence 'EntryFile03CurrentVideoDirtyCancelPrecedesTrackSelection' $kept.tree -Image
    File03-Menu $kept $true;Recent-Decision $kept 7 'file03-track-discard-cancel' -NextPrompt;$track=File03-Track 'file03-track-cancel' 0 -Cancel
    $kept=Recent-WaitAdopt 'file03-track-retained' $charsetFixture.utf16.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5;Recent-Store $kept $order -Disk;File03-NoTrack;$kept=File03-WaitMedia 'file03-track-media' $media 75;File03-RecordMedia 'track-cancel' $kept $media $false;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Current-video track cancellation changed full configuration.'}
    Entry-Evidence 'EntryFile03CurrentVideoTrackCancelRetainsDocumentVideoAndConfiguration' $kept.tree -Image
    $assMediaBefore=$kept;File03-Menu $kept $true;Recent-Decision $kept 7 'file03-ass-discard-accept' -NextPrompt;$track=File03-Track 'file03-ass-track' 0
    $prior=$order;$order=@($container.path)+$order;$currentAss=Mkv-WaitImport 'file03-current-ass' $container.path $order 'current-ass' $container.ass $prior;Mkv-Content $currentAss $container.path $container.ass -Adopted
    $currentAss=File03-WaitMedia 'file03-current-ass-drawn' $assMediaBefore 75 -Redraw;File03-RecordMedia 'ass-adopt' $currentAss $assMediaBefore $true;Mkv-Content $currentAss $container.path $container.ass -Adopted;Recent-Store $currentAss $order -Disk;File03-NoTrack;Mkv-Source $container
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Current-video accepted ASS intake changed complete configuration.'}
    Entry-Evidence 'EntryFile03CurrentVideoAssTrackAdoptsFullMetadataWithVideoIdentityRetained' $currentAss.tree -Image
    Entry-TypeTarget (Grid-Field $currentAss 'body') 'FILE03 converted video café Ω😀';$edited=Grid-Wait 'file03-save-edited' {param($s) $s.document.modified};$result.commands+='subtitle/save/as'
    Entry-Picker $videoSaved -SaveAs -Cancel;$kept=Recent-WaitAdopt 'file03-save-retained' $container.path $order;Recent-Preserve $kept $edited
    if((Test-Path -LiteralPath $videoSaved) -or (Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled current-video ASS conversion created output or changed full configuration.'}
    Entry-Picker $videoSaved -SaveAs;$savedOracle=$container.ass|ConvertTo-Json -Depth 12|ConvertFrom-Json;$savedOracle.events[0]='Dialogue: 3,0:00:01.23,0:00:03.45,Default,語り手,11,22,33,review,{=0}FILE03 converted video café Ω😀';$savedOracle.editor_bodies[0]='FILE03 converted video café Ω😀'
    $prior=$order;$order=@($videoSaved)+$order;$saved=Mkv-WaitContent 'file03-video-saved' $videoSaved $order $savedOracle $prior;Mkv-Content $saved $videoSaved $savedOracle;Mkv-Disk $videoSaved $savedOracle 'file03-video-saved';Mkv-Source $container
    $saved=File03-WaitMedia 'file03-saved-media' $media 75;File03-RecordMedia 'ass-save' $saved $media $false;Mkv-Content $saved $videoSaved $savedOracle;Recent-Store $saved $order -Disk
    Entry-Evidence 'EntryFile03CurrentVideoAssConversionCancelAndSavePreserveContainer' $saved.tree -Image
    File03-Menu $saved $true;$track=File03-Track 'file03-utf8-track' 1;$prior=$order;$order=@($container.path)+@($order|Where-Object {$_ -cne $container.path})
    $currentUtf8=Mkv-WaitImport 'file03-current-utf8' $container.path $order 'current-utf8' $container.utf8 $prior;Mkv-Content $currentUtf8 $container.path $container.utf8 -Adopted
    $currentUtf8=File03-WaitMedia 'file03-current-utf8-drawn' $saved 75 -Redraw;File03-RecordMedia 'utf8-adopt' $currentUtf8 $saved $true;Mkv-Content $currentUtf8 $container.path $container.utf8 -Adopted;Recent-Store $currentUtf8 $order -Disk;$currentUtf8=Mkv-RawTimes $currentUtf8 $container.utf8.times 'file03-current-utf8';$currentUtf8=File03-Seek75 $currentUtf8 'file03-utf8-inspected-frame75';File03-NoTrack;TextCharset-Sources $textFixture;Char-Sources $charsetFixture;Mkv-Source $container
    Entry-Evidence 'EntryFile03CurrentVideoUtf8TrackAdoptsIndependentRawTimes' $currentUtf8.tree -Image
    File03-NeverLinked;$savedBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($videoSaved));Entry-Picker $videoSaved;$prior=$order;$order=@($videoSaved)+@($order|Where-Object {$_ -cne $videoSaved})
    $recovered=Mkv-WaitContent 'file03-ordinary-ass' $videoSaved $order $savedOracle $prior;Char-Backup 'file03-saved-ass-recovery' $videoSaved $savedBytes
    $prior=$order;$null=Recent-Popup $order 1;$track=File03-Track 'file03-recent-track' 1;$order=@($container.path)+@($order|Where-Object {$_ -cne $container.path})
    $recent=Mkv-WaitImport 'file03-recent-adopted' $container.path $order 'ordinary-recent' $container.utf8 $prior;Mkv-Content $recent $container.path $container.utf8 -Adopted;$recent=Mkv-RawTimes $recent $container.utf8.times 'file03-ordinary-recent';File03-NoTrack
    Entry-Evidence 'EntryFile03OrdinaryRecentUsesContainerReplacementWithoutCharsetOverride' $recent.tree -Image
    Entry-Stop;$script:gridIdentity=$null;Txt-Config '=' '!!' $true
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$videoSaved)
    $result.startup_inputs+=@{phase='file03-saved-restart';arguments=$arguments;operand=$videoSaved;expected_modals=3}
    $null=Entry-Start 'file03-saved-restart' -Arguments $arguments -ReadyTitle ('AegisubGac | '+[IO.Path]::GetFileName($videoSaved)) -ExpectedAutomationModals 3
    $prior=$order;$order=@($videoSaved)+@($order|Where-Object {$_ -cne $videoSaved});$restarted=Mkv-WaitContent 'file03-saved-restarted' $videoSaved $order $savedOracle $prior;$script:gridIdentity=@{instance=$restarted.state.grid.instance;hwnd=$restarted.state.hwnd;window=$restarted.state.window_id}
    $restarted=TextCharset-Resize 'file03-saved-resized' $videoSaved $order $savedOracle;Char-Backup 'file03-saved-ass-restart' $videoSaved $savedBytes
    Entry-TypeTarget (Grid-Field $restarted 'body') 'FILE03 restarted saved ASS Ω😀';$null=Grid-Wait 'file03-saved-restart-edited' {param($s) $s.document.modified};Entry-Key 'Ctrl+S';$result.commands+='subtitle/save'
    $restartOracle=$savedOracle|ConvertTo-Json -Depth 12|ConvertFrom-Json;$restartOracle.events[0]='Dialogue: 3,0:00:01.23,0:00:03.45,Default,語り手,11,22,33,review,{=0}FILE03 restarted saved ASS Ω😀';$restartOracle.editor_bodies[0]='FILE03 restarted saved ASS Ω😀'
    $savedFinal=Char-WaitContent 'file03-saved-restart-final' $videoSaved $order $restartOracle $order -SavingExisting;Mkv-Content $savedFinal $videoSaved $restartOracle;Mkv-Disk $videoSaved $restartOracle 'file03-saved-restart-final';File03-NoTrack;Entry-Stop;$script:gridIdentity=$null
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$container.path)
    $result.startup_inputs+=@{phase='file03-container-restart';arguments=$arguments;operand=$container.path;expected_modals=2}
    $native=Entry-Start 'file03-container-restart' -Arguments $arguments -ExpectMatroskaTrack;$tree=Entry-Tree;$null=$session.ValidateEntryWindow($tree.MainWindow.windowId)
    $pending=Grid-Observe 'file03-container-startup-empty';$script:gridIdentity=@{instance=$pending.state.grid.instance;hwnd=$pending.state.hwnd;window=$pending.state.window_id}
    if($pending.state.hwnd -ne $native.owner.Handle -or $pending.state.document.path -cne '' -or !$pending.state.document.loading -or $pending.state.ass.events.Count -or $pending.state.ass.row_ids.Count){throw 'Ordinary Matroska startup adopted source before owned track acceptance.'}
    TextCharset-PendingMru $pending $order;$track=File03-Track 'file03-startup-track' 1;$prior=$order;$order=@($container.path)+@($order|Where-Object {$_ -cne $container.path})
    $startup=Mkv-WaitImport 'file03-container-startup' $container.path $order 'ordinary-startup' $container.utf8 $prior;Mkv-Content $startup $container.path $container.utf8 -Adopted;$startup=TextCharset-Resize 'file03-container-resized' $container.path $order $container.utf8;$startup=Mkv-RawTimes $startup $container.utf8.times 'file03-startup';File03-NoTrack
    Entry-TypeTarget (Grid-Field $startup 'body') 'FILE03 complete continuation Ω😀';$null=Grid-Wait 'file03-startup-edited' {param($s) $s.document.modified};Entry-Picker $startupSaved -SaveAs
    $finalOracle=$container.utf8|ConvertTo-Json -Depth 12|ConvertFrom-Json;$finalOracle.events[0]=Ttxt-Event '0:00:00.13' '0:00:01.88' 'FILE03 complete continuation Ω😀';$finalOracle.editor_bodies[0]='FILE03 complete continuation Ω😀'
    $prior=$order;$order=@($startupSaved)+$order;$final=Mkv-WaitContent 'file03-final' $startupSaved $order $finalOracle $prior;Mkv-Content $final $startupSaved $finalOracle;Mkv-Disk $startupSaved $finalOracle 'file03-final';TextCharset-Sources $textFixture;Char-Sources $charsetFixture;Mkv-Source $container;Txt-Config '=' '!!' $true
    $result.encoding_configuration_unchanged=(Char-EncodingConfiguration) -ceq $encodingBefore
    if(!$result.encoding_configuration_unchanged){throw 'FILE03 composition persisted a one-shot charset override.'}
    Entry-Evidence 'EntryFile03RestartSavedAssAndOriginalContainerComposeWithThreeNormalProcesses' $final.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 3){throw 'FILE03 requires one exact three-request normal dirty-prompt UIA client.'}
    Entry-Stop;Txt-Config '=' '!!' $true;$result.text_settings_persisted=$true
}
