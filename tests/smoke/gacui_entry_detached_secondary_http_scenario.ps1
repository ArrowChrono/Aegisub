$script:detachedSecondaryCases=@(
    'EntryDetachedSecondaryDockedIntakePreservesDirtyPrimary',
    'EntryDetachedSecondaryBothSurfacesMoveToOwnedDetachedHost',
    'EntryDetachedSecondarySeekAndTimecodesRedrawIndependentSource',
    'EntryDetachedSecondaryHideShowRetainsSourcesAndRedraws',
    'EntryDetachedSecondaryNativeCloseReattachesBothSurfaces',
    'EntryDetachedSecondaryCachedRedetachAndNormalDirtyExit'
)
function Detached-Geometry($Pane,$Client,[long]$Dpi) {
    foreach($name in 'display_bounds','ancestor_clip_bounds') {
        foreach($axis in 'x1','y1','x2','y2'){if($Pane.$name.$axis -isnot [long]){throw 'Detached pane bounds are missing or incorrectly typed.'}}
    }
    foreach($axis in 'Left','Top','Right','Bottom'){if($Client.$axis -isnot [int] -and $Client.$axis -isnot [long]){throw 'Detached native client bounds are missing or incorrectly typed.'}}
    if($Dpi -le 0 -or $Client.Left -ne 0 -or $Client.Top -ne 0 -or $Client.Right -le 0 -or $Client.Bottom -le 0){throw 'Detached native client or DPI is invalid.'}
    $display=$Pane.display_bounds
    if($display.x1 -lt 0 -or $display.y1 -lt 0 -or $display.x2 -le $display.x1 -or $display.y2 -le $display.y1 -or
        [long]$display.x2*$Dpi -gt [long]$Client.Right*96 -or [long]$display.y2*$Dpi -gt [long]$Client.Bottom*96){return $false}
    foreach($axis in 'x1','y1','x2','y2'){if($Pane.ancestor_clip_bounds.$axis -ne $display.$axis){return $false}}
    return $true
}
function Assert-DetachedSecondaryReport($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-detached-secondary' -or $Report.assertions -isnot [array] -or
        ($Report.assertions -join ',') -cne ($detachedSecondaryCases -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count -or
        $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -gt 600000){throw 'Detached secondary exact cases, failures, exit or immutable deadline differ.'}
    if($Report.launches -isnot [array] -or $Report.launches.Count -ne 1 -or $Report.launches[0].phase -cne 'detached-secondary' -or
        $Report.launches[0].process_id -isnot [long] -or $Report.launches[0].process_id -le 0 -or $Report.launches[0].exit_code -isnot [long] -or $Report.launches[0].exit_code -ne 0){throw 'Detached secondary requires one real normal process lifetime.'}
    $pidExpected=$Report.launches[0].process_id
    $spawn=Get-Content (Join-Path $Directory 'spawn-detached-secondary.json') -Raw|ConvertFrom-Json
    $startup=Get-Content (Join-Path $Directory 'startup-detached-secondary-native.json') -Raw|ConvertFrom-Json
    if($spawn.process_id -ne $pidExpected -or $startup.process_id -ne $pidExpected -or $startup.error -or $startup.modals.Count -ne 2 -or @($startup.modals|Where-Object {!$_.seen_closed}).Count){throw 'Detached lifecycle lost actual initialized process identity.'}
    $ids=@('docked','detached','timing','reshown','reattached','redetached');$detached=@($false,$true,$true,$true,$false,$true)
    $frames=@(0,0,39,39,39,39);$times=@(0,0,1560,1560,1560,1560)
    if($Report.lifecycle_receipts -isnot [array] -or ($Report.lifecycle_receipts.id -join ',') -cne ($ids -join ',')){throw 'Detached lifecycle receipt inventory differs.'}
    $first=$Report.lifecycle_receipts[0];$detachedReceipt=$Report.lifecycle_receipts[1];$lastSequence=0
    if($first.main_hwnd -le 0 -or $first.video_source_generation -le 0 -or $first.video_open_revision -le 0 -or $first.secondary_source_revision -le 0){throw 'Detached lifecycle initial accepted identities are invalid.'}
    for($i=0;$i -lt $ids.Count;$i++) {
        $r=$Report.lifecycle_receipts[$i]
        foreach($field in 'detached','visible','primary_unchanged','geometry_ready','main_drawn','secondary_drawn'){if($r.$field -isnot [bool]){throw 'Detached lifecycle boolean receipt is missing or untyped.'}}
        foreach($field in 'process_id','main_hwnd','hwnd','sequence','frame','time_ms','video_source_generation','video_open_revision','timing_revision','main_upload_revision','main_drawn_revision','secondary_source_revision','secondary_drawn_revision','dpi'){if($r.$field -isnot [long]){throw 'Detached lifecycle integer receipt is missing or untyped.'}}
        if($r.process_id -ne $pidExpected -or $r.hwnd -le 0 -or $r.main_hwnd -le 0 -or $r.main_hwnd -ne $first.main_hwnd -or $r.sequence -le $lastSequence -or $r.detached -ne $detached[$i] -or
            !$r.visible -or !$r.primary_unchanged -or !$r.geometry_ready -or !$r.main_drawn -or !$r.secondary_drawn -or $r.window_id -isnot [string] -or !$r.window_id -or $r.dpi -le 0 -or
            $r.frame -ne $frames[$i] -or $r.time_ms -ne $times[$i] -or $r.video_source_generation -ne $first.video_source_generation -or
            $r.video_open_revision -ne $first.video_open_revision -or $r.secondary_source_revision -ne $first.secondary_source_revision -or
            $r.main_upload_revision -ne $r.main_drawn_revision -or $r.main_drawn_revision -le 0 -or $r.secondary_drawn_revision -le 0 -or
            $r.hwnd -ne $(if($detached[$i]){$detachedReceipt.hwnd}else{$first.main_hwnd}) -or
            $r.window_id -cne $(if($detached[$i]){$detachedReceipt.window_id}else{$first.window_id}) -or
            $r.timing_revision -ne $(if($i -lt 2){$first.timing_revision}else{$Report.lifecycle_receipts[2].timing_revision})){throw 'Detached lifecycle lost exact owned host/frame/source/draw identity.'}
        if(!(Detached-Geometry $r.primary_geometry $r.native_client $r.dpi) -or !(Detached-Geometry $r.secondary_geometry $r.native_client $r.dpi)){throw 'Detached lifecycle primary or secondary allocation is clipped by its ancestors or actual native host.'}
        $lastSequence=$r.sequence
        $capture=Get-Content (Join-Path $Directory ($r.id+'-host-capture.json')) -Raw|ConvertFrom-Json
        if($capture.success -isnot [bool] -or !$capture.success -or $capture.hwnd -ne $r.hwnd -or $capture.process_id -ne $pidExpected -or $capture.window_id -cne $r.window_id){throw 'Detached lifecycle capture does not belong to its drawn host.'}
    }
    if($detachedReceipt.hwnd -eq $first.main_hwnd -or $Report.lifecycle_receipts[2].timing_revision -le $detachedReceipt.timing_revision){throw 'Detachment or explicit replacement timing did not change the intended identity.'}
    $seek=$Report.detached_seek;$hidden=$Report.hidden_transition;$close=$Report.native_close
    foreach($record in @($seek,$hidden,$close)){
        foreach($field in 'process_id','hwnd'){if($record.$field -isnot [long] -or $record.$field -le 0){throw 'Detached lifecycle action receipt lacks positive typed native identity.'}}
        if($record.window_id -isnot [string] -or $record.window_id -cne $detachedReceipt.window_id){throw 'Detached lifecycle action receipt lost its owned window ID.'}
    }
    foreach($field in 'frame','time_ms','main_upload_revision','secondary_drawn_revision'){if($seek.$field -isnot [long]){throw 'Detached seek lacks typed frame/draw evidence.'}}
    if($seek.process_id -ne $pidExpected -or $seek.hwnd -ne $detachedReceipt.hwnd -or $seek.frame -ne 39 -or $seek.time_ms -ne 1950 -or
        $seek.main_drawn -isnot [bool] -or !$seek.main_drawn -or $seek.secondary_drawn -isnot [bool] -or !$seek.secondary_drawn -or
        $seek.main_upload_revision -le $detachedReceipt.main_upload_revision -or $seek.secondary_drawn_revision -le $detachedReceipt.secondary_drawn_revision -or
        $Report.lifecycle_receipts[2].main_upload_revision -le $seek.main_upload_revision -or $Report.lifecycle_receipts[2].secondary_drawn_revision -le $seek.secondary_drawn_revision){throw 'Detached seek/timing requires actual fresh paired draws at both independent millisecond boundaries.'}
    if($hidden.process_id -ne $pidExpected -or $hidden.hwnd -ne $detachedReceipt.hwnd -or $hidden.native_visible -isnot [bool] -or $hidden.native_visible -or
        $hidden.secondary_drawn -isnot [bool] -or $hidden.secondary_drawn -or $hidden.sequence -isnot [long] -or $hidden.sequence -le $Report.lifecycle_receipts[2].sequence -or $hidden.sequence -ge $Report.lifecycle_receipts[3].sequence -or
        $hidden.primary_unchanged -isnot [bool] -or !$hidden.primary_unchanged -or $hidden.sources_preserved -isnot [bool] -or !$hidden.sources_preserved -or
        $close.process_id -ne $pidExpected -or $close.hwnd -ne $detachedReceipt.hwnd -or $close.message -isnot [long] -or $close.message -ne 0x10 -or $close.reattached -isnot [bool] -or !$close.reattached){throw 'Actual hidden/native-close lifecycle receipts differ.'}
    if($Report.project_jobs -isnot [array] -or ($Report.project_jobs.id -join ',') -cne 'video-tc,secondary,timing' -or
        @($Report.project_jobs|Where-Object {$_.process_id -isnot [long] -or $_.process_id -ne $pidExpected -or $_.hwnd -isnot [long] -or $_.hwnd -ne $first.main_hwnd -or $_.busy -isnot [bool] -or $_.busy -or $_.generation -isnot [long] -or $_.generation -le 0 -or $_.paths -isnot [array] -or !$_.paths.Count}).Count){throw 'Detached lifecycle requires three exact settled input jobs.'}
    if($Report.project_jobs[0].generation -ge $Report.project_jobs[1].generation -or $Report.project_jobs[1].generation -ge $Report.project_jobs[2].generation){throw 'Detached input job generations did not advance in order.'}
    if($Report.project_choices -isnot [array] -or $Report.project_choices.Count -ne 1 -or $Report.project_choices[0].id -cne 'secondary-destination' -or
        $Report.project_choices[0].index -isnot [long] -or $Report.project_choices[0].index -ne 1 -or ($Report.project_choices[0].labels -join ',') -cne 'Main subtitles,Secondary subtitles' -or
        $Report.project_choices[0].geometry_ready -isnot [bool] -or !$Report.project_choices[0].geometry_ready -or $Report.project_choices[0].cancel -isnot [bool] -or $Report.project_choices[0].cancel){throw 'Detached lifecycle secondary destination differs.'}
    $choice=$Report.project_choices[0]
    if($choice.process_id -isnot [long] -or $choice.process_id -ne $pidExpected -or $choice.hwnd -isnot [long] -or $choice.hwnd -le 0 -or $choice.owner -isnot [long] -or $choice.owner -ne $first.main_hwnd -or
        $choice.labels -isnot [array] -or !$choice.window_id -or $choice.title -cne 'Subtitle destination' -or $choice.message -cne 'Where do you want to load the subtitle file?'){throw 'Secondary destination lost its exact owned modal identity.'}
    if($Report.drop_inputs -isnot [array] -or ($Report.drop_inputs.id -join ',') -cne 'detached-video-tc,detached-secondary,detached-timing'){throw 'Detached lifecycle exact native drop inventory differs.'}
    for($i=0;$i -lt $Report.drop_inputs.Count;$i++) {
        $drop=$Report.drop_inputs[$i];$job=$Report.project_jobs[$i]
        foreach($field in 'posted','ownership_transferred','accept_files','unicode','double_nul'){if($drop.$field -isnot [bool] -or !$drop.$field){throw 'Detached lifecycle input lost native HDROP ownership proof.'}}
        if($drop.process_id -isnot [long] -or $drop.process_id -ne $pidExpected -or $drop.hwnd -isnot [long] -or $drop.hwnd -ne $first.main_hwnd -or $drop.message -ne 0x233 -or
            $drop.before_controls -isnot [long] -or $drop.after_controls -isnot [long] -or $drop.after_controls -le $drop.before_controls -or
            $drop.paths -isnot [array] -or ($drop.paths -join "`n") -cne ($job.paths -join "`n")){throw 'Detached input was not delivered to the registered original main HWND with fresh Controls and exact accepted paths.'}
    }
    if($Report.source_receipts -isnot [array] -or ($Report.source_receipts.id -join ',') -cne 'primary,secondary,video,timecodes-a,timecodes-b' -or
        @($Report.source_receipts|Where-Object {$_.bytes_preserved -isnot [bool] -or !$_.bytes_preserved -or $_.sha256 -cnotmatch '^[A-F0-9]{64}$'}).Count -or
        $Report.secondary_backup_created -isnot [bool] -or $Report.secondary_backup_created -or $Report.primary_backup_exact -isnot [bool] -or !$Report.primary_backup_exact -or
        $Report.settings_persisted -isnot [bool] -or !$Report.settings_persisted){throw 'Detached lifecycle source bytes, backup or normal-exit settings differ.'}
    $uia=$Report.uia_client
    foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'Detached lifecycle UIA boolean status is missing or untyped.'}}
    foreach($field in 'exit_code','requests'){if($uia.$field -isnot [long]){throw 'Detached lifecycle UIA integer status is missing or untyped.'}}
    if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -ne 0 -or $uia.requests -ne 1){throw 'Detached lifecycle requires one normal dirty-decision UIA read.'}
    $terminal=$Report.normal_exit_prompt
    foreach($field in 'choice_queued','dialog_closed','followed_by_prompt','exits_process','process_exited','owner_retired','process_windows_retired'){if($terminal.$field -isnot [bool]){throw 'Detached terminal prompt boolean proof is missing or untyped.'}}
    foreach($field in 'process_id','main_hwnd','requested_choice','exit_code'){if($terminal.$field -isnot [long]){throw 'Detached terminal prompt integer proof is missing or untyped.'}}
    $dirtyMessage="Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    if($terminal.process_id -ne $pidExpected -or $terminal.main_hwnd -ne $first.main_hwnd -or $terminal.requested_choice -ne 7 -or $terminal.exit_code -ne 0 -or
        !$terminal.choice_queued -or !$terminal.dialog_closed -or $terminal.followed_by_prompt -or !$terminal.exits_process -or !$terminal.process_exited -or !$terminal.owner_retired -or !$terminal.process_windows_retired -or
        $terminal.expected_title -cne 'Unsaved subtitle changes' -or $terminal.expected_message -cne $dirtyMessage -or $terminal.message -isnot [string] -or $terminal.message.Replace("`r`n","`n") -cne $dirtyMessage -or
        $terminal.expected_choices -isnot [array] -or ($terminal.expected_choices -join ',') -cne '6,7,2' -or $terminal.native_choices -isnot [array] -or $terminal.native_choices.Count -ne 3 -or
        (($terminal.native_choices.native.Id|Sort-Object) -join ',') -cne '2,6,7' -or $terminal.choice_button.Id -ne 7){throw 'Detached normal exit lacks its exact owned dirty decision and terminal zero-exit proof.'}
}
function Detached-Fixtures {
    $primary=Recent-Fixture (Join-Path $outputPath 'primary.ass') 'detached primary'
    $secondary=Join-Path $outputPath 'secondary.ass';$events=@((Ttxt-Event '0:00:00.00' '0:00:01.80' '{\an7\pos(20,20)\p1}m 0 0 l 40 0 40 40 0 40'),(Ttxt-Event '0:00:00.20' '0:00:01.90' 'Secondary café Ω😀'))
    $info=@('Title: Default Aegisub file','ScriptType: v4.00+','WrapStyle: 0','ScaledBorderAndShadow: yes','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: None')
    $style='Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1'
    [IO.File]::WriteAllText($secondary,"[Script Info]`r`n"+($info -join "`r`n")+"`r`n[V4+ Styles]`r`nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding`r`n"+$style+"`r`n[Events]`r`nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text`r`n"+($events -join "`r`n"))
    $video=Join-Path $outputPath 'video.mkv';Copy-Item (Join-Path $repo 'tests/fixtures/media-workflow/primary.mkv') $video
    $tcA=Join-Path $outputPath 'timecodes-a.txt';$tcB=Join-Path $outputPath 'timecodes-b.txt'
    $timesA=@(0..49|ForEach-Object {[long]($_*50)});$timesB=@(0..49|ForEach-Object {[long]($_*40)})
    [IO.File]::WriteAllText($tcA,"# timecode format v2`r`n"+($timesA -join "`r`n"));[IO.File]::WriteAllText($tcB,"# timecode format v2`r`n"+($timesB -join "`r`n"))
    return [pscustomobject]@{primary=$primary;secondary=$secondary;secondary_events=$events;video=$video;tcA=$tcA;tcB=$tcB;timesA=$timesA;timesB=$timesB}
}
function Detached-Preserve($Sample) {
    Grid-PreserveEditor $Sample $script:detachedBaseline
    Project-PreserveMain $Sample $script:detachedBaseline
    Recent-Content $Sample $script:detachedFixture.primary;Recent-Store $Sample @($script:detachedFixture.primary.path) -Disk
    $native=@(Grid-NativeBodies $Sample $script:detachedBody)
    if($native.Count -ne 1 -or $native[0].node.element -cne $script:detachedNativeBookmark){throw 'Detached lifecycle changed the exact main native body or UTF-16 bookmark.'}
    if(Test-Path -LiteralPath $script:detachedSecondaryBackup){throw 'Read-only secondary intake created a primary source backup.'}
    foreach($source in $script:detachedSources){if([Convert]::ToBase64String([IO.File]::ReadAllBytes($source.path)) -cne $source.bytes){throw 'Detached lifecycle changed original input bytes.'}}
}
function Detached-SourceIdentity($Sample) {
    $v=$Sample.state.video;$s=$Sample.state.secondary;$b=$script:detachedSourceIdentity
    if($v.source_generation -ne $b.video_source_generation -or $v.open_revision -ne $b.video_open_revision -or $s.source_revision -ne $b.secondary_source_revision -or
        $s.path -cne $script:detachedFixture.secondary -or !$s.loaded -or $s.revision -ne $b.secondary_revision){throw 'Host lifecycle replaced an accepted video or secondary source identity.'}
    Ttxt-Ass $s.ass $script:detachedFixture.secondary_events
}
function Detached-Paired([string]$Id,[bool]$Detached,[int]$Frame,[string]$Timecodes,[long[]]$Times) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $sample=Grid-Observe $Id;$v=$sample.state.video;$s=$sample.state.secondary
        foreach($field in 'loaded','opening','frame_pending','current_frame_drawn','subtitles_pending','subtitles_ready','failed','visual_pending'){Folding-RequireField $v $field ([bool])}
        foreach($field in 'source_generation','open_revision','timing_revision','frame_revision','requested_frame','displayed_frame','drawn_frame_number','upload_revision','drawn_revision'){Folding-RequireField $v $field ([long])}
        foreach($field in 'loaded','frame_pending','current_frame_drawn'){Folding-RequireField $s $field ([bool])}
        foreach($field in 'source_revision','drawn_source_revision','video_source_generation','drawn_video_source_generation','video_open_revision','drawn_video_open_revision','requested_frame','drawn_frame_number','drawn_revision'){Folding-RequireField $s $field ([long])}
        if($sample.state.project_input.busy -or $sample.state.document.loading -or !$v.loaded -or $v.opening -or $v.path -cne $script:detachedFixture.video -or
            $v.frame_pending -or !$v.current_frame_drawn -or $v.subtitles_pending -or !$v.subtitles_ready -or $v.failed -or $v.visual_pending -or
            $v.requested_frame -ne $Frame -or $v.displayed_frame -ne $Frame -or $v.drawn_frame_number -ne $Frame -or $v.upload_revision -ne $v.drawn_revision -or $v.drawn_revision -le 0 -or
            $v.timecodes_file -cne $Timecodes -or ($v.frame_times_ms -join ',') -cne ($Times -join ',') -or
            !$s.loaded -or $s.path -cne $script:detachedFixture.secondary -or $s.frame_pending -or !$s.current_frame_drawn -or
            $s.source_revision -le 0 -or $s.source_revision -ne $s.drawn_source_revision -or $s.video_source_generation -ne $v.source_generation -or
            $s.drawn_video_source_generation -ne $v.source_generation -or $s.video_open_revision -ne $v.open_revision -or $s.drawn_video_open_revision -ne $v.open_revision -or
            $s.requested_frame -ne $Frame -or $s.drawn_frame_number -ne $Frame -or $s.drawn_revision -le 0){continue}
        $expectedHandle=if($Detached){$script:detachedHandle}else{$sample.state.hwnd}
        if($Detached -and !$expectedHandle){
            if($v.host.hwnd -eq $sample.state.hwnd){continue}
            $script:detachedHandle=[long]$v.host.hwnd;$script:detachedWindowId=[string]$v.host.window_id;$expectedHandle=$script:detachedHandle
        }
        if($v.host.hwnd -ne $expectedHandle -or $s.host.hwnd -ne $expectedHandle -or !$v.host.visible -or !$s.host.visible){continue}
        foreach($hostData in @($v.host,$s.host)) {
            if($hostData.process_id -ne $session.Process.Id -or !$hostData.display_host_matches -or $hostData.window_id -cne $(if($Detached){$script:detachedWindowId}else{$sample.state.window_id})){throw 'Paired draws do not identify the expected owned native host.'}
        }
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle));$native=@($tops|Where-Object {$_.Handle -eq $expectedHandle -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled -and $_.Class -ceq 'VczhWindow'})
        if($native.Count -ne 1 -or ($Detached -and $native[0].Owner -ne $sample.state.hwnd)){throw 'Paired host lacks its actual visible native ownership chain.'}
        $client=$session.OwnedClientBounds($session.ValidateOwnedWindow([long]$expectedHandle));$dpi=$session.OwnedWindowDpi([long]$expectedHandle);$display=$v.display_bounds
        if(!(Detached-Geometry $v $client $dpi) -or !(Detached-Geometry $s $client $dpi)){continue}
        $clipped=$false;foreach($axis in 'x1','y1','x2','y2'){if($v.ancestor_clip_bounds.$axis -ne $display.$axis -or $v.clip_bounds.$axis -ne $display.$axis){$clipped=$true}}
        if($clipped){continue}
        Detached-Preserve $sample;Ttxt-Ass $s.ass $script:detachedFixture.secondary_events
        if($script:detachedSourceIdentity){Detached-SourceIdentity $sample}
        return $sample
    }while($deadline.Elapsed.TotalSeconds -lt 45)
    throw ('Detached paired source/frame/host draw did not settle: '+$Id)
}
function Detached-Receipt([string]$Id,$Sample,[bool]$Detached) {
    $v=$Sample.state.video;$s=$Sample.state.secondary;$handle=[long]$v.host.hwnd
    $receipt=[ordered]@{id=$Id;sequence=$Sample.state.sequence;process_id=$session.Process.Id;main_hwnd=$Sample.state.hwnd;hwnd=$handle;window_id=$v.host.window_id;
        detached=$Detached;visible=$v.host.visible;primary_unchanged=$true;geometry_ready=$true;frame=$v.drawn_frame_number;time_ms=$v.frame_times_ms[$v.drawn_frame_number];
        main_drawn=$v.current_frame_drawn;secondary_drawn=$s.current_frame_drawn;video_source_generation=$v.source_generation;video_open_revision=$v.open_revision;timing_revision=$v.timing_revision;
        main_upload_revision=$v.upload_revision;main_drawn_revision=$v.drawn_revision;secondary_source_revision=$s.source_revision;secondary_drawn_revision=$s.drawn_revision;
        primary_geometry=@{display_bounds=$v.display_bounds;ancestor_clip_bounds=$v.ancestor_clip_bounds};secondary_geometry=@{display_bounds=$s.display_bounds;ancestor_clip_bounds=$s.ancestor_clip_bounds};
        native_client=$session.OwnedClientBounds($handle);dpi=$session.OwnedWindowDpi($handle)}
    $windows=@(@($Sample.tree.MainWindow)+@($Sample.tree.SubWindows)|Where-Object windowId -CEQ $v.host.window_id)
    if($windows.Count -ne 1){throw 'Actual paired host is absent or duplicated in current Controls.'}
    Entry-CaptureImage ($Id+'-host') $Sample.tree -NativeWindow $windows[0]
    $result.lifecycle_receipts+=@($receipt);Drop-CompleteReceipts $Sample.tree
    if($Id -cne 'redetached'){Entry-Evidence $detachedSecondaryCases[$result.lifecycle_receipts.Count-1] $Sample.tree -Image}
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.drop_inputs=@();$result.project_choices=@();$result.project_jobs=@();$result.lifecycle_receipts=@();$result.source_receipts=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text');$script:detachedHandle=0;$script:detachedSourceIdentity=$null;$script:gridIdentity=$null;Drop-NativeHelper
    $configuration=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $configuration.App.Language='en_US';$configuration.App.'First Start'=$false;$configuration.App.Auto.Save=$false;$configuration.App.Auto.'Save on Every Change'=$false;$configuration.App.Auto.Backup=$true;$configuration.App.Auto.'Load Linked Files'=0
    $configuration.Discord.Enabled=$false;$configuration.Audio.Auto.Commit=$false;$configuration.Video.'Open Audio'=$false;$configuration.Video.'Script Resolution Mismatch'=0;$configuration.Video.'Subtitle Sync'=$false
    $configuration.Video.Detached.Enabled=$false;$configuration.Video.'Secondary Subtitles'.Enabled=$true;$configuration.Video.'Secondary Subtitles'.'Auto Load From Video'=$false
    $configuration.Subtitle.Grid.'Show Folding Column'=$true;$configuration.Subtitle.Grid.'Hide Overrides'=0;$configuration.Subtitle.Grid.'Focus Allow'=$true;$configuration.Subtitle.'Edit Box'.'Display Height'=180
    $configuration|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'video/jump'=@('Ctrl-G')}}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $script:detachedFixture=Detached-Fixtures;$f=$script:detachedFixture
    $paths=@($f.primary.path,$f.secondary,$f.video,$f.tcA,$f.tcB);$ids=@('primary','secondary','video','timecodes-a','timecodes-b')
    $script:detachedSources=@(for($i=0;$i -lt $paths.Count;$i++){[pscustomobject]@{id=$ids[$i];path=$paths[$i];bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($paths[$i]))}})
    $script:detachedSecondaryBackup=Join-Path $outputPath 'profile/user/autoback/secondary.ORIGINAL.ass'
    if(Test-Path -LiteralPath $script:detachedSecondaryBackup){throw 'Secondary backup must be absent before intake.'}
    [ordered]@{deadline_seconds=600;cases=$detachedSecondaryCases;primary=$f.primary;secondary_events=$f.secondary_events;timecodes_a=$f.timesA;timecodes_b=$f.timesB;frame=39;time_a_ms=1950;time_b_ms=1560}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'detached-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'detached-secondary';$session.Resize(1920,1000);Entry-Picker $f.primary.path
    $owner=Drop-WaitReady 'detached-primary' $f.primary.path @($f.primary.path) ($f.primary.events[0].Split(',',10)[9]) 0;Recent-Content $owner $f.primary -Clean
    $script:gridIdentity=@{instance=$owner.state.grid.instance;hwnd=$owner.state.hwnd;window=$owner.state.window_id}
    Project-Drop 'detached-video-tc' @($f.video,$f.tcA);$null=Project-Wait 'video-tc' @($f.video,$f.tcA)
    $null=Structural-Select (Folding-Wait 'detached-before-edit') @(1)
    $script:detachedBody='Retained {i1}primary café Ω😀';Entry-TypeTarget (Grid-Field (Folding-Wait 'detached-body-target') 'body') $script:detachedBody
    Grid-EditEvent $f.primary.events 1 9 $script:detachedBody
    $dirty=Folding-Wait 'detached-dirty' {param($s) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50'
    $script:detachedBaseline=Folding-Wait 'detached-pending' {param($s) $s.document.modified -and $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    Recent-Content $script:detachedBaseline $f.primary;Visual-Bookmark $script:detachedBaseline $script:detachedBody $script:detachedBody.Length $script:detachedBody.Length
    $script:detachedBaseline.state|ConvertTo-Json -Depth 22|Set-Content (Join-Path $outputPath 'detached-primary-baseline.json') -Encoding utf8NoBOM
    $body=@(Grid-NativeBodies $script:detachedBaseline $script:detachedBody)
    if($body.Count -ne 1){throw 'Pending baseline lacks one exact actual native body.'};$script:detachedNativeBookmark=$body[0].node.element
    Project-Drop 'detached-secondary' @($f.secondary);Project-Choice 'secondary-destination' $script:detachedBaseline @('Main subtitles','Secondary subtitles') 1 -Destination
    $null=Project-Wait 'secondary' @($f.secondary)
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -CEQ 'Jump to').Count -eq 1};Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '0';Entry-Click 'OK' 'Jump to'
    $docked=Detached-Paired 'docked' $false 0 $f.tcA $f.timesA
    $script:detachedSourceIdentity=@{video_source_generation=$docked.state.video.source_generation;video_open_revision=$docked.state.video.open_revision;secondary_source_revision=$docked.state.secondary.source_revision;secondary_revision=$docked.state.secondary.revision}
    Detached-Receipt 'docked' $docked $false
    Entry-Menu 'Video' 'Detach Video';$detached=Detached-Paired 'detached' $true 0 $f.tcA $f.timesA;Detached-Receipt 'detached' $detached $true
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -CEQ 'Jump to').Count -eq 1};Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '39';Entry-Click 'OK' 'Jump to'
    $seek=Detached-Paired 'detached-seek' $true 39 $f.tcA $f.timesA
    if($seek.state.video.upload_revision -le $detached.state.video.upload_revision -or $seek.state.secondary.drawn_revision -le $detached.state.secondary.drawn_revision){throw 'Detached seek reused old paired draw acknowledgements.'}
    $result.detached_seek=@{process_id=$session.Process.Id;hwnd=$script:detachedHandle;window_id=$script:detachedWindowId;frame=$seek.state.video.drawn_frame_number;time_ms=$seek.state.video.frame_times_ms[39];main_drawn=$seek.state.video.current_frame_drawn;secondary_drawn=$seek.state.secondary.current_frame_drawn;main_upload_revision=$seek.state.video.upload_revision;secondary_drawn_revision=$seek.state.secondary.drawn_revision}
    Entry-CaptureImage 'detached-seek-before-timing' $seek.tree -Title 'Video: video.mkv'
    Project-Drop 'detached-timing' @($f.tcB);$null=Project-Wait 'timing' @($f.tcB);$timed=Detached-Paired 'timing' $true 39 $f.tcB $f.timesB
    if($timed.state.video.timing_revision -le $seek.state.video.timing_revision -or $timed.state.video.upload_revision -le $seek.state.video.upload_revision -or $timed.state.secondary.drawn_revision -le $seek.state.secondary.drawn_revision){throw 'Explicit timing did not publish fresh paired draws.'}
    Detached-Receipt 'timing' $timed $true
    Entry-Menu 'View' 'Subtitles only';$hiddenWatch=[Diagnostics.Stopwatch]::StartNew();$hidden=$null
    do {
        $sample=Grid-Observe 'detached-hidden';$nativeHidden=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.Handle -eq $script:detachedHandle -and $_.ProcessId -eq $session.Process.Id -and !$_.Visible})
        Folding-RequireField $sample.state.secondary 'current_frame_drawn' ([bool])
        if($nativeHidden.Count -eq 1 -and !$sample.state.video.host.visible -and !$sample.state.secondary.host.visible -and !$sample.state.secondary.current_frame_drawn){Detached-Preserve $sample;Detached-SourceIdentity $sample;$hidden=$sample;break}
    }while($hiddenWatch.Elapsed.TotalSeconds -lt 20)
    if(!$hidden){throw 'Detached host did not become actually hidden within twenty seconds.'}
    $result.hidden_transition=@{process_id=$session.Process.Id;hwnd=$script:detachedHandle;window_id=$script:detachedWindowId;native_visible=$false;secondary_drawn=$hidden.state.secondary.current_frame_drawn;primary_unchanged=$true;sources_preserved=$true;sequence=$hidden.state.sequence}
    Entry-Menu 'View' 'Video and subtitles';$shown=Detached-Paired 'reshown' $true 39 $f.tcB $f.timesB;Detached-Receipt 'reshown' $shown $true
    $session.CloseOwnedWindow($script:detachedHandle);$reattached=Detached-Paired 'reattached' $false 39 $f.tcB $f.timesB
    $cached=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.Handle -eq $script:detachedHandle -and $_.ProcessId -eq $session.Process.Id -and !$_.Visible})
    if($cached.Count -ne 1){throw 'Native WM_CLOSE did not retain the hidden cached detached host.'}
    $result.native_close=@{process_id=$session.Process.Id;hwnd=$script:detachedHandle;window_id=$script:detachedWindowId;message=0x10;reattached=$true};Detached-Receipt 'reattached' $reattached $false
    Entry-Menu 'Video' 'Detach Video';$final=Detached-Paired 'redetached' $true 39 $f.tcB $f.timesB;Detached-Receipt 'redetached' $final $true
    $primaryBackup=Join-Path $outputPath 'profile/user/autoback/primary.ORIGINAL.ass'
    $result.primary_backup_exact=(Test-Path -LiteralPath $primaryBackup) -and [Convert]::ToBase64String([IO.File]::ReadAllBytes($primaryBackup)) -ceq $script:detachedSources[0].bytes
    $result.secondary_backup_created=[bool](Test-Path -LiteralPath $script:detachedSecondaryBackup)
    if(!$result.primary_backup_exact -or $result.secondary_backup_created){throw 'Primary/secondary source backup ownership policy differs.'}
    $session.CloseEntryWindow($final.state.window_id)
    $dirtyMessage="Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    $result.normal_exit_prompt=Entry-NativePrompt -BeforeState $final.state -Title 'Unsaved subtitle changes' -ExpectedMessage $dirtyMessage -Artifact 'detached-normal-dirty-exit' -Choices @(6,7,2) -Choice 7 -ExitsProcess
    $exit=$session.WaitForExit(5000);$result.launches+=@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0){throw 'Detached main normal close did not exit zero.'};$session.Dispose();$script:session=$null;$script:base=$null
    foreach($source in $script:detachedSources){
        $preserved=[Convert]::ToBase64String([IO.File]::ReadAllBytes($source.path)) -ceq $source.bytes
        if(!$preserved){throw 'Normal dirty discard changed an original input source.'}
        $result.source_receipts+=@{id=$source.id;bytes_preserved=$preserved;sha256=(Get-FileHash -LiteralPath $source.path -Algorithm SHA256).Hash}
    }
    $stored=Entry-Config;$result.settings_persisted=($stored.Video.Detached.Enabled -is [bool] -and $stored.Video.Detached.Enabled -and $stored.Video.'Secondary Subtitles'.Enabled -and !$stored.Video.'Subtitle Sync')
    $result.uia_client=Stop-IsolatedDesktopUia
    foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($result.uia_client.$field -isnot [bool]){throw 'Detached normal-exit UIA status is missing or untyped.'}}
    foreach($field in 'exit_code','requests'){if($result.uia_client.$field -isnot [int] -and $result.uia_client.$field -isnot [long]){throw 'Detached normal-exit UIA completion is missing or untyped.'}}
    if(!$result.settings_persisted -or !$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 1){throw 'Detached normal-exit settings or dirty-decision UIA client did not complete.'}
    Entry-Evidence $detachedSecondaryCases[5] $final.tree
}
