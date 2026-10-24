$script:dailyCases=@(
    'EntryDailyMetadataChoicesStageAndCommitOneSelectedTransaction',
    'EntryDailyFreeMetadataUnicodeUndoRedoPreservesUnselectedRows',
    'EntryDailySeekFocusRoundTripAndDisplayedKeyframeHintPreserveEditor',
    'EntryDailySeparatedSelectionExportsOwnedExactAppliedPcmRange',
    'EntryDailySavePreservesMetadataMediaAndCompleteSubtitleContent',
    'EntryDailyNormalCloseRestartsSameProfileMaximizedAndSavedDocument',
    'EntryDailyRestartContinuesMetadataEditingAndNormalSaveClose')
function Assert-DailyReport($Report,[string]$Directory,[string]$Scenario='real-entry-daily-workflow',[string[]]$Cases=$script:dailyCases) {
    if($Report.scenario -cne $Scenario -or $Report.status -cne 'passed' -or
       $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or $Report.assertions -isnot [array] -or
       ($Report.assertions -join "`n") -cne ($Cases -join "`n") -or
       $Report.failures -isnot [array] -or $Report.failures.Count -ne 0 -or $Report.launches.Count -ne 2 -or
       ($Report.launches.phase -join ',') -cne 'daily-edit,daily-restart' -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2 -or @($Report.launches|Where-Object exit_code -NE 0).Count) {throw 'Daily workflow report lacks its exact ordered behavior cases and two normal owned lifetimes.'}
    foreach($launch in $Report.launches){if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'Daily workflow lacks typed process ownership and normal exit receipts.'}}
    $proof=Get-Content -LiteralPath (Join-Path $Directory 'daily-proof.json') -Raw|ConvertFrom-Json
    if($proof.clip.status -ne 2 -or $proof.clip.error -cne '' -or $proof.clip.source_generation -le 0 -or $proof.clip.request_id -ne 1 -or $proof.clip.start_ms -ne 20 -or $proof.clip.end_ms -ne 1550 -or
       $proof.pcm.first_sample -ne 882 -or $proof.pcm.end_sample -ne 68355 -or $proof.pcm.samples -ne 67473 -or
       $proof.pcm.all_samples_equal -isnot [bool] -or !$proof.pcm.all_samples_equal -or
       $proof.first_process -eq $proof.restart_process -or $proof.restart_maximized -isnot [bool] -or !$proof.restart_maximized -or
       $proof.same_profile -isnot [bool] -or !$proof.same_profile -or $proof.document -cne 'daily-workflow.ass') {throw 'Daily workflow proof lacks exact clip, restart, profile or document identity.'}
    foreach($name in 'daily-saved.ass','daily-restarted.ass','daily-final.ass','daily-export.wav','daily-source.wav','daily-proof.json') {
        if(!(Test-Path -LiteralPath (Join-Path $Directory $name) -PathType Leaf)){throw ('Daily workflow artifact missing: '+$name)}
    }
}
function Daily-Content($Sample,$Events,[int]$Active,[int[]]$Selected) {
    Grid-Content $Sample $Events $Active $Selected
    if(($Sample.state.ass.info -join "`n") -cne ($script:dailyInfo -join "`n") -or $Sample.state.ass.extradata.Count -ne 0 -or $Sample.state.ass.attachments.Count -ne 0){throw 'Daily operation changed Script Info or introduced unrelated attachments/extradata.'}
    if(($Sample.state.ass.row_ids -join ',') -cne ($script:dailyRowIds -join ',')) {throw 'Daily edits replaced subtitle source-row identities.'}
}
function Daily-Choices($Sample,$Events) {
    foreach($name in 'actor','effect') {
        $column=if($name -ceq 'actor'){4}else{8};$expected=[Collections.Generic.List[string]]::new()
        foreach($event in $Events){$value=$event.Split(',',10)[$column];if($value -and !($expected -ccontains $value)){$expected.Add($value)}}
        if(($Sample.state.grid.metadata_choices.$name -join "`n") -cne ($expected -join "`n")){throw ('Metadata candidate inventory is not exact nonempty first-source-order values: '+$name)}
    }
}
function Daily-Select($Sample,[int]$First,[int]$Second) {
    Grid-Focus $Sample $First
    $selected=Grid-Wait 'select-first' {param($s) $s.document.active_row -eq $First -and ($s.document.selected_rows -join ',') -ceq [string]$First}
    $null=Entry-Request 'IO' $selected.state.window_id '!KeyDown:Ctrl'
    try {Grid-Focus $selected $Second} finally {$null=Entry-Request 'IO' $selected.state.window_id '!KeyUp:Ctrl'}
    return Grid-Wait 'select-separated' {param($s) $s.document.active_row -eq $Second -and ($s.document.selected_rows -join ',') -ceq (@($First,$Second|Sort-Object) -join ',')}
}
function Daily-PopupNative($Sample,$Window) {
    if($Sample.tree.MainWindow.windowId -cne $Sample.state.window_id -or $Sample.state.process_id -ne $session.Process.Id){throw 'Popup observation does not belong to the current main-window sample.'}
    if($Window.windowId -isnot [string] -or !$Window.windowId){throw 'Popup Controls identity is not an opaque string.'}
    $native=Entry-NativeWindow $Sample $Window
    if($native.mapping.window_id -isnot [string]){throw 'Popup native mapping lost its typed opaque identifier.'}
    $main=@($native.inventory|Where-Object {$_.Handle -eq $Sample.state.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
    if($main.Count -ne 1 -or !$native.window.Enabled -or $native.hwnd -eq $Sample.state.hwnd -or $Window.windowId -ceq $Sample.state.window_id){throw 'Modeless popup is not distinct from its visible enabled native main owner.'}
    $current=$native.window;$visited=@{};$chain=@($current)
    while($current.Handle -ne $main[0].Handle) {
        if($visited.ContainsKey([string]$current.Handle) -or $visited.Count -ge $native.inventory.Count){throw 'Popup native owner chain contains a cycle.'}
        $visited[[string]$current.Handle]=$true
        $parents=@($native.inventory|Where-Object {$_.Handle -eq $current.Owner -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
        if($parents.Count -ne 1){throw 'Popup does not reach its visible enabled native main owner.'}
        $current=$parents[0];$chain+= $current
    }
    $native|Add-Member -NotePropertyName owner_chain -NotePropertyValue $chain
    return $native
}
function Daily-Candidate($Sample,[string]$Value,$Identity) {
    $Tree=$Sample.tree
    if($Tree.MainWindow.windowId -cne $Identity.owner){throw 'Metadata candidate observation changed the original main-window identity.'}
    if($Tree.Popups.Count -gt 1){throw 'Metadata selection opened more than one actual popup.'}
    if(!$Tree.Popups.Count) {
        if($Identity.window){throw 'Metadata popup disappeared before its input target became ready.'}
        return $null
    }
    $popup=$Tree.Popups[0];$native=Daily-PopupNative $Sample $popup;$handle=$native.hwnd
    if($null -eq $Identity.window){$Identity.window=$popup.windowId;$Identity.hwnd=$handle}
    elseif($Identity.window -cne $popup.windowId -or $Identity.hwnd -ne $handle){throw 'Metadata popup changed native identity while awaiting its actual layout.'}
    $Identity.native=$native
    $matches=@(Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -ceq $Value})
    if($matches.Count -gt 1){throw 'Metadata candidate is not unique in its actual popup.'}
    if(!$matches.Count){return $null}
    $hit=$matches[0]
    if(!(Entry-Visible $hit.node $hit.window)){return $null}
    foreach($ancestor in $hit.ancestors){if(!(Entry-Visible $hit.node ([pscustomobject]@{bounds=$ancestor.bounds}))){return $null}}
    $clientBounds=$native.client;$dpi=$native.dpi;$b=$hit.node.bounds
    if($dpi -le 0 -or $clientBounds.Left -ne 0 -or $clientBounds.Top -ne 0){throw 'Metadata popup has invalid native client coordinates or DPI.'}
    if([long]$b.x1*$dpi -lt [long]$clientBounds.Left*96 -or [long]$b.y1*$dpi -lt [long]$clientBounds.Top*96 -or
       [long]$b.x2*$dpi -gt [long]$clientBounds.Right*96 -or [long]$b.y2*$dpi -gt [long]$clientBounds.Bottom*96){return $null}
    [ordered]@{caption=$Value;process_id=$session.Process.Id;observation_sequence=$Sample.state.sequence;controls_sequence=$sequence;window_id=$popup.windowId;hwnd=$handle;mapping=$native.mapping;owner_chain=$native.owner_chain;native_client=$clientBounds;dpi=$dpi;target=$b;ancestors=@($hit.ancestors|ForEach-Object bounds)}|ConvertTo-Json -Depth 10 -Compress|Add-Content (Join-Path $outputPath 'daily-popup-targets.jsonl') -Encoding utf8NoBOM
    return $hit
}
function Daily-Choose([string]$Field,[string]$Value) {
    $before=Grid-Observe ('choose-'+$Field+'-before');$combo=$before.state.grid.fields.($Field+'_combo').bounds;$edit=$before.state.grid.fields.$Field.bounds
    if($edit.x1 -lt $combo.x1 -or $edit.y1 -lt $combo.y1 -or $edit.y2 -gt $combo.y2 -or $edit.x2 -ge $combo.x2){throw 'Editable metadata combo does not allocate a distinct native drop-down area.'}
    $arrow=@{x1=$edit.x2;x2=$combo.x2;y1=$combo.y1;y2=$combo.y2}
    Entry-ClickTarget (Grid-Target $before $arrow)
    $identity=@{owner=$before.state.window_id;window=$null;hwnd=$null;target=$null;native=$null};$deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        $sample=Grid-Observe ('choose-'+$Field+'-ready')
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        $identity.target=Daily-Candidate $sample $Value $identity
        if($identity.target){break}
        Start-Sleep -Milliseconds 40
    } while($deadline.ElapsedMilliseconds -lt 5000)
    if(!$identity.target -or $deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('Metadata popup did not complete its original five-second native layout deadline.')}
    $hit=$identity.target
    Check-Process
    if($deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('Metadata popup target exceeded its original input deadline.')}
    Entry-ClickTarget $hit
    $null=Entry-Wait {param($t) @($t.Popups|Where-Object windowId -CEQ $hit.window.windowId).Count -eq 0}
    $after=Grid-Wait ('choose-'+$Field+'-draft') {param($s) $s.grid.fields.$Field.text -ceq $Value}
    if(($after.state.document|ConvertTo-Json -Depth 8 -Compress) -cne ($before.state.document|ConvertTo-Json -Depth 8 -Compress) -or
       ($after.state.ass|ConvertTo-Json -Depth 8 -Compress) -cne ($before.state.ass|ConvertTo-Json -Depth 8 -Compress)){throw 'Selecting a metadata candidate committed before Enter or changed subtitle ownership.'}
    return $after
}
function Daily-Commit($Before,$Events,[string]$Field,[int]$Active,[int[]]$Selected,[string]$Id) {
    Entry-ClickTarget (Grid-Field $Before $Field);Entry-Key 'Enter'
    $after=Grid-Wait $Id {param($s) $s.document.committed_revision -gt $Before.state.document.committed_revision}
    Daily-Content $after $Events $Active $Selected;Daily-Choices $after $Events
    if($after.state.document.committed_revision -ne $Before.state.document.committed_revision+1 -or !$after.state.document.modified -or !$after.state.document.can_undo){throw 'Metadata Enter did not create exactly one modified committed revision.'}
    return $after
}
function Daily-History($Sample,$Events,$Before,[bool]$Modified,[bool]$CanUndo,[bool]$CanRedo) {
    Daily-Content $Sample $Events 2 @(0,2);Daily-Choices $Sample $Events
    $document=$Sample.state.document;$fields=$Sample.state.grid.fields;$active=$Events[2].Split(',',10)
    if($document.revision -ne $Before.state.document.revision+1 -or $document.committed_revision -ne $Before.state.document.committed_revision+1 -or
       $document.draft -or $document.modified -ne $Modified -or $document.can_undo -ne $CanUndo -or $document.can_redo -ne $CanRedo -or
       $fields.actor.text -cne $active[4] -or $fields.effect.text -cne $active[8]){throw 'Global metadata history did not restore its exact coalesced transaction, revision, checkpoint and active field projection.'}
}
function Daily-Drawn([string]$Id,[int]$Frame) {
    $sample=Grid-Wait $Id {param($s)
        if($s.video.failed -or $s.video.subtitles_error){throw 'Daily video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and !$s.video.frame_pending -and !$s.video.subtitles_pending -and $s.video.subtitles_ready -and
        $s.video.current_frame_drawn -and $s.video.requested_frame -eq $Frame -and $s.video.displayed_frame -eq $Frame -and
        $s.video.frame_number -eq $Frame -and $s.video.drawn_frame_number -eq $Frame -and $s.video.upload_revision -eq $s.video.drawn_revision}
    $v=$sample.state.video
    if(!$v.host.visible -or !$v.host.display_host_matches -or $v.host.process_id -ne $session.Process.Id -or
       $v.host.window_id -cne $sample.state.window_id -or $v.host.hwnd -ne $sample.state.hwnd){throw 'Daily frame was not drawn by the current owned main video host.'}
    return $sample
}
function Daily-Seek([int]$Frame) {
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -CEQ 'Jump to').Count -eq 1}
    Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') ([string]$Frame);Entry-Click 'OK' 'Jump to'
    return Daily-Drawn ('seek-'+$Frame) $Frame
}
function Daily-Saved([string]$Path,$Events,[string]$Id) {
    $raw=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($Path)).TrimStart([char]0xfeff)
    $lines=$raw -split '\r?\n'
    if((@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}) -join "`n") -cne ($Events -join "`n") -or
       (@($lines|Where-Object {$_ -cmatch '^Style:'}) -join "`n") -cne ($script:gridStyles -join "`n")){throw 'Saved daily document differs from complete independent event/style oracle.'}
    $info=@(($raw -split '\[Aegisub Project Garbage\]|\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -cmatch '^[^\[;\s][^:]*:'})
    if(($info -join "`n") -cne ($script:dailyInfo -join "`n")){throw 'Saved daily document changed independent Script Info.'}
    if((@($lines|Where-Object {$_ -cmatch '^Video Position:'}) -join "`n") -cne 'Video Position: 26'){throw 'Saved daily document did not persist exactly video frame 26.'}
    Copy-Item -LiteralPath $Path -Destination (Join-Path $outputPath ($Id+'.ass'))
}
function Daily-Wave([string]$Path) {
    $writer=[IO.BinaryWriter]::new([IO.File]::Create($Path))
    try {
        $writer.Write([Text.Encoding]::ASCII.GetBytes('RIFF'));$writer.Write([int](36+88200*2));$writer.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '));$writer.Write([int]16)
        $writer.Write([int16]1);$writer.Write([int16]1);$writer.Write([int]44100);$writer.Write([int]88200);$writer.Write([int16]2);$writer.Write([int16]16)
        $writer.Write([Text.Encoding]::ASCII.GetBytes('data'));$writer.Write([int](88200*2))
        for($i=0;$i -lt 88200;$i++){$writer.Write([int16](($i*37)%24001-12000))}
    } finally {$writer.Dispose()}
}
function Daily-Pcm([string]$Path) {
    $bytes=[IO.File]::ReadAllBytes($Path);$first=882;$end=68355;$count=$end-$first
    if($bytes.Length -ne 44+$count*2 -or [Text.Encoding]::ASCII.GetString($bytes,0,4) -cne 'RIFF' -or
       [Text.Encoding]::ASCII.GetString($bytes,8,8) -cne 'WAVEfmt ' -or [Text.Encoding]::ASCII.GetString($bytes,36,4) -cne 'data' -or
       [BitConverter]::ToInt32($bytes,4) -ne 36+$count*2 -or [BitConverter]::ToInt32($bytes,16) -ne 16 -or
       [BitConverter]::ToInt16($bytes,20) -ne 1 -or [BitConverter]::ToInt16($bytes,22) -ne 1 -or [BitConverter]::ToInt32($bytes,24) -ne 44100 -or
       [BitConverter]::ToInt32($bytes,28) -ne 88200 -or [BitConverter]::ToInt16($bytes,32) -ne 2 -or [BitConverter]::ToInt16($bytes,34) -ne 16 -or
       [BitConverter]::ToInt32($bytes,40) -ne $count*2){throw 'Exported WAV format, exact applied sample interval or file length is wrong.'}
    for($i=0;$i -lt $count;$i++){if([BitConverter]::ToInt16($bytes,44+2*$i) -ne (($i+$first)*37)%24001-12000){throw ('Exported WAV differs at selected-interval sample '+$i)}}
    return @{first_sample=$first;end_sample=$end;samples=$count;all_samples_equal=$true}
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Maximized=$false;'Save UI State'=$true;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=1}};Discord=@{Enabled=$false};Audio=@{Provider='PCM';Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};Video=@{'Script Resolution Mismatch'=0;'Subtitle Sync'=$false;'Open Audio'=$false;Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    if($MergedDailyCloseExitWorkflow) {
        $config.Subtitle.Grid['Font Size']=10
        $config.Colour=@{Subtitle=@{Background='rgb(23, 29, 37)';Syntax=@{Normal='rgb(17, 34, 51)';'Drawing X'='rgb(12, 34, 56)';Background=@{Error='rgb(90, 80, 70)'};'Karaoke Variable'='rgb(65, 43, 21)'}}}
    }
    if($IntegratedCommands){$config.App['Show Toolbar']=$true}
    $config|ConvertTo-Json -Depth 16|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $hotkeys=@{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y');'video/jump'=@('Ctrl-G');'video/focus_seek'=@('F6')}}
    if($MergedDailyCloseExitWorkflow){$hotkeys.Default['app/options']=@('Ctrl-Shift-P')}
    if($IntegratedCommands){Integrated-Hotkeys $hotkeys}
    $hotkeys|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in')) -replace '(PlayResX|LayoutResX): 320','$1: 640' -replace '(PlayResY|LayoutResY): 180','$1: 480'
    $header=(@($raw -split '\r?\n'|Where-Object {$_ -cnotmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -cmatch '^Style:'})
    $script:dailyInfo=@(($header -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -cmatch '^[^\[;\s][^:]*:'})
    $events=@('Dialogue: 0,0:00:00.02,0:00:00.40,Default,Alice,0,0,0,scroll up,{\i1}First café 😀',
              'Comment: 1,0:00:00.00,0:00:01.90,Note,語り手 🌏,12,23,34,効果 Ω,Unselected comment, preserve tags {\b1}',
              'Dialogue: 2,0:00:00.80,0:00:01.55,Default,alice,1,2,3,banner,Third 東京 Ω',
              'Dialogue: 3,0:00:01.60,0:00:01.80,Note,Alice,0,0,0,scroll up,Repeated candidates remain distinct once')
    $initialEvents=@($events)
    $document=Join-Path $outputPath 'daily-workflow.ass';[IO.File]::WriteAllText($document,$header+"`n"+($events -join "`n"))
    $audio=Join-Path $outputPath 'daily-source.wav';Daily-Wave $audio
    $keyframes=Join-Path $outputPath 'daily-keyframes.txt';[IO.File]::WriteAllText($keyframes,"# keyframe format v1`nfps 25`n0`n25`n50`n")
    $clip=Join-Path $outputPath 'daily-export.wav';$script:gridSequence=0;$script:gridIdentity=$null
    $null=Entry-Start 'daily-edit';$firstProcess=$session.Process.Id;$session.Resize(1600,1000);Entry-Picker $document
    $initial=Grid-WaitDocumentBinding 'daily-initial' $document 4;$script:dailyRowIds=@($initial.state.ass.row_ids)
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Daily-Content $initial $events 0 @(0);Daily-Choices $initial $events
    if($IntegratedCommands){$initial=Integrated-NoMedia $initial}
    $selected=Daily-Select $initial 0 2;Daily-Content $selected $events 2 @(0,2)
    $actor=Daily-Choose 'actor' '語り手 🌏';$chosen=Daily-Choose 'effect' '効果 Ω'
    foreach($row in 0,2){Grid-EditEvent $events $row 0 'Dialogue: 2';Grid-EditEvent $events $row 4 '語り手 🌏';Grid-EditEvent $events $row 8 '効果 Ω'}
    $committed=Daily-Commit $chosen $events 'effect' 2 @(0,2) 'candidate-enter'
    Entry-Evidence $dailyCases[0] $committed.tree -Image
    Entry-TypeTarget (Grid-Field $committed 'actor') '自由な演者 😀';$draft=Grid-Observe 'free-actor'
    Entry-TypeTarget (Grid-Field $draft 'effect') '自由な効果 Ω';$draft=Grid-Observe 'free-effect'
    if($draft.state.document.committed_revision -ne $committed.state.document.committed_revision){throw 'Free metadata text committed before Enter.'}
    foreach($row in 0,2){Grid-EditEvent $events $row 4 '自由な演者 😀';Grid-EditEvent $events $row 8 '自由な効果 Ω'}
    $free=Daily-Commit $draft $events 'effect' 2 @(0,2) 'free-enter'
    Entry-Key 'Ctrl+Z';$undo=Grid-Wait 'free-undo' {param($s) $s.document.revision -gt $free.state.document.revision};Daily-History $undo $initialEvents $free $false $false $true
    Entry-Key 'Ctrl+Y';$redo=Grid-Wait 'free-redo' {param($s) $s.document.revision -gt $undo.state.document.revision};Daily-History $redo $events $undo $true $true $false
    Entry-Evidence $dailyCases[1] $redo.tree
    Entry-Dummy;Entry-Picker $keyframes -Keyframes
    $plain=Daily-Seek 24;$normalColor=$plain.state.video.frame_time_color|ConvertTo-Json -Compress
    if($plain.state.video.frame_time_color.Count -ne 4 -or ($plain.state.video.frame_time_color -join ',') -ceq '255,191,63,255'){throw 'Non-keyframe baseline lacks its distinct resolved normal foreground.'}
    if(($plain.state.video.keyframes -join ',') -cne '0,25,50'){throw 'Daily displayed-frame test did not load the independent keyframe fixture.'}
    Entry-ClickTarget (Grid-Field $plain 'effect');$focusBefore=Grid-Observe 'effect-focused'
    if(!$focusBefore.state.grid.fields.effect.focused){throw 'Focus toggle did not start from the actual metadata editor.'}
    Entry-Key 'F6';$seek=Grid-Wait 'seek-focused' {param($s) $s.video.seek_focused};Grid-PreserveEditor $seek $focusBefore
    Entry-Key 'Right';$keyframe=Daily-Drawn 'seek-keyframe-25' 25
    if(($keyframe.state.video.frame_time_color -join ',') -cne '255,191,63,255'){throw 'Displayed keyframe does not use the exact theme foreground.'}
    Entry-Key 'F6';$returned=Grid-Wait 'effect-focus-restored' {param($s) $s.grid.fields.effect.focused -and !$s.video.seek_focused};Grid-PreserveEditor $returned $keyframe
    $nonkey=Daily-Seek 26
    if(($nonkey.state.video.frame_time_color|ConvertTo-Json -Compress) -cne $normalColor){throw 'Non-keyframe presentation did not restore its resolved normal field foreground.'}
    Grid-PreserveEditor $nonkey $focusBefore
    Daily-Content $nonkey $events 2 @(0,2);Entry-Evidence $dailyCases[2] $nonkey.tree -Image
    Entry-Picker $audio -Audio
    $loaded=Grid-Wait 'daily-audio-loaded' {param($s) $s.audio.loaded -and !$s.audio.opening -and $s.audio.path -ceq $audio}
    if($loaded.state.audio.selected_provider -cne 'PCM' -or $loaded.state.audio.sample_rate -ne 44100 -or $loaded.state.audio.total_samples -ne 88200){throw 'Daily audio did not accept the exact deterministic PCM fixture.'}
    $loaded=Daily-Select $loaded 0 2
    Entry-TypeTarget (Grid-Field $loaded 'end') '0:00:01.77';$pending=Grid-Observe 'clip-pending-timing';Daily-Content $pending $events 2 @(0,2)
    if(!$pending.state.document.draft -or $pending.state.grid.fields.end.text -cne '0:00:01.77'){throw 'Audio clip oracle requires a distinct uncommitted timing draft.'}
    Entry-Picker $clip -AudioClip
    $deadline=[Diagnostics.Stopwatch]::StartNew();$export=$null
    do {
        $sample=Grid-Observe 'clip-job';$job=$sample.state.audio.clip_export
        if($job.status -eq 3){throw ('Owned daily audio export failed: '+$job.error)}
        if($job.request_id -ne 1 -or $job.source_generation -ne $loaded.state.audio.source_generation -or $job.source_path -cne $audio -or $job.path -cne $clip -or $job.start_ms -ne 20 -or $job.end_ms -ne 1550){throw 'Audio clip lost accepted request/source identity or used draft/active-only/contiguous timing.'}
        Grid-PreserveEditor $sample $pending
        if($job.status -eq 2){$export=$sample;break}
        if($job.status -ne 1){throw 'Accepted audio clip has an invalid lifecycle state.'}
    } while($deadline.Elapsed.TotalSeconds -lt 60)
    if(!$export){throw 'Owned audio clip did not complete within its bounded 60-second job deadline.'}
    $pcm=Daily-Pcm $clip;Entry-Evidence $dailyCases[3] $export.tree
    if($IntegratedCommands){$export=Integrated-Pending $export}
    if($MergedDailyCloseExitWorkflow){$export=MergedDaily-PendingPreferences $export}
    Grid-Focus $export 1;$reset=Grid-Wait 'discard-pending-by-rebind' {param($s) $s.document.active_row -eq 1 -and !$s.document.draft}
    Daily-Content $reset $events 1 @(1);Daily-Choices $reset $events
    if($MergedDailyCloseExitWorkflow) {
        $reset=MergedDaily-CancelCloseAndContinue $reset $events $document
        Grid-EditEvent $events 1 2 '0:00:01.83'
    }
    Entry-Key 'Ctrl+S';$saved=Grid-Wait 'daily-saved' {param($s) !$s.document.modified -and !$s.document.draft}
    Daily-Content $saved $events 1 @(1);Daily-Saved $document $events 'daily-saved'
    if($MergedDailyCloseExitWorkflow -and ($saved.state.document.committed_revision -ne $reset.state.document.committed_revision+1 -or !$saved.state.document.can_undo -or $saved.state.document.can_redo)){throw 'Merged daily Save did not apply exactly one pending timing transaction and retain history at its clean checkpoint.'}
    if($saved.state.ass.project_properties.video_position -ne 26){throw 'Save did not checkpoint the intended video frame in document properties.'}
    if(!$saved.state.audio.loaded -or !$saved.state.video.loaded -or $saved.state.audio.source_generation -ne $loaded.state.audio.source_generation -or $saved.state.video.source_generation -ne $nonkey.state.video.source_generation){throw 'Save changed accepted media ownership.'}
    Entry-Evidence $dailyCases[4] $saved.tree
    $null=MainMaximized-Change 'daily-before-close-maximized' Maximize
    if($MergedDailyCloseExitWorkflow){MergedDaily-Stop 'Close'}else{MainMaximized-Stop $true}
    $script:gridIdentity=$null
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$document)
    $null=Entry-Start 'daily-restart' -Arguments $arguments -ReadyTitle 'AegisubGac | daily-workflow.ass' -ExpectedAutomationModals 3
    $restartProcess=$session.Process.Id;$maximized=MainMaximized-Wait 'daily-restart-maximized' $true
    $null=Grid-Wait 'daily-restart-media' {param($s)
        $s.project_input.busy -is [bool] -and !$s.project_input.busy -and $s.project_input.generation -is [long] -and $s.project_input.generation -eq 0 -and
        $s.project_input.paths -is [array] -and $s.project_input.paths.Count -eq 0 -and
        $s.document.loading -is [bool] -and !$s.document.loading -and $s.document.path -ceq $document -and
        $s.video.loaded -and !$s.video.opening -and $s.video.source_generation -gt 0 -and
        $s.video.path -ceq $nonkey.state.video.path -and $s.video.keyframes_file -ceq $keyframes -and ($s.video.keyframes -join ',') -ceq '0,25,50' -and
        $s.audio.loaded -and !$s.audio.opening -and $s.audio.source_generation -gt 0 -and $s.audio.path -ceq $audio -and
        $s.audio.selected_provider -ceq 'PCM' -and $s.audio.sample_rate -eq 44100 -and $s.audio.total_samples -eq 88200}
    $null=Daily-Drawn 'daily-restart-frame-26' 26
    $restarted=Grid-WaitDocumentBinding 'daily-restarted' $document 4;$script:dailyRowIds=@($restarted.state.ass.row_ids)
    $script:gridIdentity=@{instance=$restarted.state.grid.instance;hwnd=$restarted.state.hwnd;window=$restarted.state.window_id}
    if(($restarted.state.ass.events -join "`n") -cne ($events -join "`n") -or $restarted.state.document.modified -or $restarted.state.document.can_undo -or $restarted.state.document.can_redo){throw 'Same-profile restart did not load exactly the saved clean document.'}
    if($restarted.state.ass.project_properties.video_position -ne 26){throw 'Restart did not read back the persisted video frame checkpoint.'}
    Daily-Choices $restarted $events;Daily-Saved $document $events 'daily-restarted'
    if($IntegratedCommands){Integrated-Restart $restarted}
    $spawns=@(foreach($name in 'daily-edit','daily-restart'){Get-Content -LiteralPath (Join-Path $outputPath ('spawn-'+$name+'.json')) -Raw|ConvertFrom-Json})
    if($spawns[0].profile_directory -cne $spawns[1].profile_directory -or $spawns[0].executable_sha256 -cne $spawns[1].executable_sha256){throw 'Restart changed the profile directory or executable identity.'}
    Entry-Evidence $dailyCases[5] $restarted.tree -Image
    Grid-Focus $restarted 1;$continued=Grid-Wait 'restart-row-one' {param($s) $s.document.active_row -eq 1}
    Entry-TypeTarget (Grid-Field $continued 'actor') 'Restart 演者 🌏';$continued=Grid-Observe 'restart-free-draft';Grid-EditEvent $events 1 4 'Restart 演者 🌏'
    $continued=Daily-Commit $continued $events 'actor' 1 @(1) 'restart-enter'
    Entry-Key 'Ctrl+S';$final=Grid-Wait 'daily-final-save' {param($s) !$s.document.modified -and !$s.document.draft};Daily-Content $final $events 1 @(1);Daily-Saved $document $events 'daily-final'
    Entry-Evidence $dailyCases[6] $final.tree
    if($MergedDailyCloseExitWorkflow){MergedDaily-Stop 'Exit'}else{MainMaximized-Stop $true}
    [ordered]@{first_process=$firstProcess;restart_process=$restartProcess;same_profile=$true;document='daily-workflow.ass';restart_maximized=$maximized.state.Maximized;clip=$export.state.audio.clip_export;pcm=$pcm;keyframe_frames=@(24,25,26);normal_time_color=$plain.state.video.frame_time_color;keyframe_time_color=$keyframe.state.video.frame_time_color;normal_exit=$true}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'daily-proof.json') -Encoding utf8NoBOM
    if($IntegratedCommands){Integrated-Finish}
    if($MergedDailyCloseExitWorkflow){Check-Process}
}
