$script:projectInputCases=@(
    'EntryProjectInputStartupBatchCancelRetainsEmptyMainAndLoadsExplicitResources',
    'EntryProjectInputMainAdoptsFullAssAndFirstExplicitResourcesOverrideLinkedPlan',
    'EntryProjectInputChoiceDestinationAndDirtyCancelRetainOwnerButLoadMedia',
    'EntryProjectInputMainTextAndFpsCancelRetainDirtyOwnerAndContinueResources',
    'EntryProjectInputSecondaryTextOptionsShareSettingsWithoutPrimaryMutation',
    'EntryProjectInputSecondaryMicrodvdFpsDrawsIndependentSourceOnActualFrame',
    'EntryProjectInputFailedVideoSkipsDependentTimelineButLoadsExplicitAudio',
    'EntryProjectInputMainSaveRecentAndSourcePoliciesComposeBeforeNormalExit',
    'EntryProjectInputMixedStartupAcceptsTextAndPersistsConvertedAssAndSettings',
    'EntryProjectInputThirdProcessReopensSavedAssAndDrawsSecondaryWithoutPrimaryChanges'
)
function Assert-ProjectInputReport($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-project-input' -or $Report.assertions -isnot [array] -or
        ($Report.assertions -join "`n") -cne ($projectInputCases -join "`n") -or $Report.failures -isnot [array] -or $Report.failures.Count -or
        $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -gt 600000){throw 'Project intake exact cases, normal exit or immutable deadline differ.'}
    $phases=@('project-input-first','project-input-text','project-input-restart')
    if($Report.launches -isnot [array] -or $Report.launches.Count -ne 3 -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or
        $Report.startup_inputs -isnot [array] -or $Report.startup_inputs.Count -ne 3){throw 'Project intake requires three distinct owned normal process lifetimes.'}
    for($i=0;$i -lt 3;$i++) {
        $launch=$Report.launches[$i];$inputReceipt=$Report.startup_inputs[$i]
        $native=Get-Content (Join-Path $Directory ('startup-'+$phases[$i]+'-native.json')) -Raw|ConvertFrom-Json
        $spawn=Get-Content (Join-Path $Directory ('spawn-'+$phases[$i]+'.json')) -Raw|ConvertFrom-Json
        if($launch.phase -cne $phases[$i] -or $launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or
            $spawn.process_id -ne $launch.process_id -or ($spawn.arguments -join "`n") -cne ($inputReceipt.arguments -join "`n") -or
            $native.process_id -ne $launch.process_id -or $native.modals.Count -ne 2 -or @($native.modals|Where-Object {!$_.seen_closed}).Count -or
            $native.error -or $native.expected_intake_title -cne 'Open subtitle file' -or $native.owner.Enabled -or !$native.intake.Enabled -or
            $native.intake.Owner -ne $native.owner.Handle -or $native.intake.ProcessId -ne $launch.process_id){throw 'Project startup did not stop after the actual two initialization modals at its owned input chooser.'}
    }
    $choiceIds=@('startup-cancel','main-candidate','main-destination','choice-cancel','destination-cancel','dirty-cancel','text-main','fps-main','text-secondary-cancel','text-secondary-accept','fps-secondary-cancel','fps-secondary-accept','failed-video-secondary','startup-text','startup-text-destination','startup-saved','startup-saved-destination','restart-secondary')
    if($Report.project_choices -isnot [array] -or ($Report.project_choices.id -join ',') -cne ($choiceIds -join ',')){throw 'Project intake exact owned candidate/destination choice inventory differs.'}
    foreach($choice in $Report.project_choices) {
        if($choice.process_id -isnot [long] -or $choice.process_id -cnotin $Report.launches.process_id -or $choice.hwnd -isnot [long] -or $choice.hwnd -le 0 -or
            $choice.owner -isnot [long] -or $choice.owner -le 0 -or !$choice.window_id -or $choice.geometry_ready -isnot [bool] -or !$choice.geometry_ready -or
            $choice.cancel -isnot [bool] -or $choice.labels -isnot [array] -or !$choice.labels.Count){throw 'Project chooser receipt lost owned native identity, ordered labels or typed action.'}
    }
    $jobIds=@('startup-cancelled','main-adopted','choice-cancelled','destination-cancelled','dirty-cancelled','text-main-cancelled','fps-main-cancelled','secondary-text-cancelled','secondary-text-adopted','secondary-fps-cancelled','secondary-fps-adopted','failed-video-settled','startup-text-adopted','startup-saved-adopted','restart-secondary-adopted')
    if($Report.project_jobs -isnot [array] -or ($Report.project_jobs.id -join ',') -cne ($jobIds -join ',') -or
        @($Report.project_jobs|Where-Object {$_.busy -isnot [bool] -or $_.busy -or $_.generation -isnot [long] -or $_.generation -le 0 -or !$_.paths.Count}).Count){throw 'Project intake requires fifteen settled identity-bound aggregate jobs.'}
    $dropIds=@('project-main','project-choice-cancel','project-destination-cancel','project-dirty-cancel','project-text-main-cancel','project-fps-main-cancel','project-secondary-text-cancel','project-secondary-text-accept','project-secondary-fps-cancel','project-secondary-fps-accept','project-failed-video','project-restart-secondary')
    if($Report.drop_inputs -isnot [array] -or ($Report.drop_inputs.id -join ',') -cne ($dropIds -join ',')){throw 'Project intake exact native HDROP inventory differs.'}
    foreach($drop in $Report.drop_inputs) {
        foreach($field in 'posted','ownership_transferred','accept_files','unicode','double_nul'){if($drop.$field -isnot [bool] -or !$drop.$field){throw 'Project intake requires actual owned Unicode HDROP transfer receipts.'}}
        if($drop.process_id -isnot [long] -or $drop.process_id -notin $Report.launches.process_id -or $drop.hwnd -isnot [long] -or $drop.hwnd -le 0 -or
            $drop.message -ne 0x233 -or $drop.after_controls -isnot [long] -or $drop.after_controls -le $drop.before_controls){throw 'Project HDROP lost current PID/HWND, message or fresh Controls boundary.'}
    }
    if($Report.secondary_receipts -isnot [array] -or ($Report.secondary_receipts.id -join ',') -cne 'secondary-text,secondary-microdvd,restart-secondary' -or
        @($Report.secondary_receipts|Where-Object {$_.drawn -isnot [bool] -or !$_.drawn -or $_.primary_unchanged -isnot [bool] -or !$_.primary_unchanged -or
            $_.backup_created -isnot [bool] -or $_.backup_created -or $_.backup_before_created -isnot [bool] -or $_.backup_before_created}).Count){throw 'Secondary sources require exact actual draw and primary/source-policy receipts.'}
    if($Report.source_receipts -isnot [array] -or $Report.source_receipts.Count -ne 13 -or
        @($Report.source_receipts|Where-Object {$_.bytes_preserved -isnot [bool] -or !$_.bytes_preserved}).Count){throw 'Project intake must preserve all thirteen original input sources.'}
    if($Report.settings_persisted -isnot [bool] -or !$Report.settings_persisted){throw 'Project intake settings did not persist through three normal processes.'}
    $uia=$Report.uia_client
    if($uia.normal_exit -isnot [bool] -or !$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -ne 0 -or $uia.requests -ne 3){throw 'Project intake requires exactly three normal dirty-decision UIA reads.'}
}
function Project-Start([string]$Phase,[string[]]$Arguments,[string[]]$Paths) {
    $script:phase=$Phase;$script:gridIdentity=$null;$script:projectAfterGeneration=-1
    $script:session=[ResizeProbeDesktop]::new($executablePath,$Arguments,$outputPath)
    $native=[AttachmentShellInput]::WaitForStartup($session.OwnedDesktopHandle,$session.Process,($workerTimeout*1000-$watch.ElapsedMilliseconds),'Automation','AegisubGac | No document',$false,2,$false,$false,$false,'Open subtitle file')
    $native|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath ('startup-'+$Phase+'-native.json')) -Encoding utf8NoBOM
    if($native.error){throw $native.error};Check-Process
    $script:base="http://localhost:$Port/Automation/AegisubGac-$($session.Process.Id)"
    $spawn=[ordered]@{phase=$Phase;process_id=$session.Process.Id;executable=[IO.Path]::GetRelativePath($repo,$executablePath);executable_sha256=(Get-FileHash -LiteralPath $executablePath -Algorithm SHA256).Hash;
        http_base=$base;profile_directory=[IO.Path]::GetRelativePath($repo,(Join-Path $outputPath 'profile'));arguments=@($Arguments);expected_automation_modals=2;expected_load_error=$false;native_inventory_status='not_requested'}
    Entry-DiagnosticInventory $spawn;$spawn|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ('spawn-'+$Phase+'.json')) -Encoding utf8NoBOM
    $tree=Entry-Tree;$null=Entry-Window $tree
    if($session.ValidateEntryWindow($tree.MainWindow.windowId) -ne $native.owner.Handle){throw 'Startup intake Controls did not bind its verified native owner.'}
    $empty=Grid-Observe ($Phase+'-empty');$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    if($empty.state.document.path -or $empty.state.document.loading -or $empty.state.document.modified -or $empty.state.document.draft -or $empty.state.ass.events.Count){throw 'Startup chooser adopted a primary source before any choice.'}
    $result.startup_inputs+=@{phase=$Phase;arguments=@($Arguments);paths=@($Paths);process_id=$session.Process.Id;owner=$native.owner.Handle;intake=$native.intake.Handle}
    return $empty
}
function Project-ListView($Window,$NativeBounds,[string[]]$Labels,[string]$Message) {
    $rows=@(Entry-Nodes $Window|Where-Object {$_.node.elementText -and @($_.ancestors|Where-Object control -match 'TextList').Count}|Sort-Object {$_.node.bounds.y1})
    if($rows.Count -ne $Labels.Count -or (@($rows|ForEach-Object {Entry-NodeText $_.node}) -join "`n") -cne ($Labels -join "`n")){return $null}
    $targets=@();$owner=$null;$bottom=$null
    foreach($row in $rows) {
        $lists=@($row.ancestors|Where-Object control -match 'TextList');$allocations=@($row.ancestors|Where-Object control -ceq 'ListItemBackground')
        if($lists.Count -ne 1 -or $allocations.Count -ne 1 -or ($owner -and ![object]::ReferenceEquals($owner,$lists[0]))){return $null};$owner=$lists[0]
        $allocation=$allocations[0].bounds
        if($null -ne $bottom -and $allocation.y1 -ne $bottom){return $null};$bottom=$allocation.y2
        foreach($bounds in @($allocation,$Window.bounds,$NativeBounds)+@($row.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $row.node ([pscustomobject]@{bounds=$bounds}))){return $null}}
        $targets+=$row
    }
    foreach($caption in @($Message,'OK','Cancel')) {
        $target=Entry-Caption $Window $caption
        foreach($bounds in @($Window.bounds,$NativeBounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$bounds}))){return $null}}
    }
    return [pscustomobject]@{targets=$targets}
}
function Project-Choice([string]$Id,$Before,[string[]]$Labels,[int]$Index=0,[switch]$Destination,[switch]$Cancel) {
    $title=if($Destination){'Subtitle destination'}else{'Open subtitle file'}
    $message=if($Destination){'Where do you want to load the subtitle file?'}else{'Select one subtitle file to load with the other project files.'}
    $tree=Entry-Wait {
        param($t)
        $windows=@($t.SubWindows|Where-Object title -ceq $title);if($windows.Count -gt 1){throw 'Aggregate intake exposed duplicate owned chooser windows.'};if(!$windows.Count -or !$windows[0].composition){return $false}
        $handle=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $modals=@($tops|Where-Object {$_.Text -ceq $title -and $_.Class -ceq 'VczhWindow' -and $_.Enabled -and $_.Owner -eq $handle})
        if($modals.Count -ne 1 -or @($tops|Where-Object {$_.Handle -eq $handle -and !$_.Enabled}).Count -ne 1){throw 'Aggregate chooser lost its actual enabled native modal/disabled owner relationship.'}
        $clientBounds=$session.OwnedClientBounds($modals[0].Handle);$dpi=$session.OwnedWindowDpi($modals[0].Handle)
        $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
        return $null -ne (Project-ListView $windows[0] $nativeBounds $Labels $message)
    }
    $window=Entry-Window $tree $title;$handle=$session.ValidateEntryWindow($tree.MainWindow.windowId)
    $modals=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Text -ceq $title -and $_.Owner -eq $handle -and $_.Enabled -and $_.Visible})
    if($modals.Count -ne 1){throw 'Aggregate chooser changed native identity before input.'}
    $clientBounds=$session.OwnedClientBounds($modals[0].Handle);$dpi=$session.OwnedWindowDpi($modals[0].Handle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
    $view=Project-ListView $window $nativeBounds $Labels $message;if(!$view){throw 'Aggregate compact labels or input geometry regressed.'}
    $pending=Grid-Observe ($Id+'-pending');Project-PreserveMain $pending $Before
    if($pending.state.document.loading -or !$pending.state.project_input.busy){throw 'Aggregate frontend chooser must own a pending intake before the subtitle reader starts.'}
    $result.project_choices+=@{id=$Id;process_id=$session.Process.Id;hwnd=[long]$modals[0].Handle;owner=[long]$handle;window_id=$window.windowId;title=$title;message=$message;labels=@($Labels);cancel=$Cancel.IsPresent;index=$(if($Cancel){$null}else{[long]$Index});geometry_ready=$true}
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-choice-controls.json')) -Encoding utf8NoBOM
    Entry-CaptureImage ($Id+'-choice') $tree -Title $title
    if(!$Cancel){if($Index -lt 0 -or $Index -ge $view.targets.Count){throw 'Aggregate chooser index is absent.'};Entry-ClickTarget $view.targets[$Index]}
    Entry-Click $(if($Cancel){'Cancel'}else{'OK'}) $title
}
function Project-PreserveMain($After,$Before) {
    if(($After.state.document|Select-Object * -ExcludeProperty loading|ConvertTo-Json -Depth 10 -Compress) -cne
        ($Before.state.document|Select-Object * -ExcludeProperty loading|ConvertTo-Json -Depth 10 -Compress)){throw 'Project intake changed primary source, revision, draft, history or bookmark.'}
    foreach($field in 'events','styles','info','row_ids','extradata','attachments') {
        if(($After.state.ass.$field|ConvertTo-Json -Depth 12 -Compress) -cne ($Before.state.ass.$field|ConvertTo-Json -Depth 12 -Compress)){throw ('Project intake changed primary ASS '+$field)}
    }
    foreach($field in 'body','start','end','actor','style'){if($After.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text){throw 'Project intake changed a pending primary editor field.'}}
    if(($After.state.grid.subtitle_recent.path -join "`n") -cne ($Before.state.grid.subtitle_recent.path -join "`n")){throw 'Cancelled/secondary intake changed primary subtitle MRU.'}
}
function Project-Drop([string]$Id,[string[]]$Paths) {
    $before=Grid-Observe ($Id+'-before')
    Folding-RequireField $before.state.project_input 'busy' ([bool]);Folding-RequireField $before.state.project_input 'generation' ([long])
    if($before.state.project_input.busy){throw 'New aggregate request was sent before its preceding owned job completed.'}
    $script:projectAfterGeneration=$before.state.project_input.generation
    Drop-Post $Id $Paths
}
function Project-Wait([string]$Id,[string[]]$Paths,[long]$AfterGeneration=$script:projectAfterGeneration) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $sample=Grid-Observe $Id;$job=$sample.state.project_input
        Folding-RequireField $job 'busy' ([bool]);Folding-RequireField $job 'generation' ([long]);Folding-RequireField $job 'paths' ([array])
        if(!$job.busy -and !$sample.state.document.loading -and $job.generation -gt $AfterGeneration -and ($job.paths -join "`n") -ceq ($Paths -join "`n")) {
            $result.project_jobs+=@{id=$Id;process_id=$session.Process.Id;hwnd=$sample.state.hwnd;generation=$job.generation;busy=$job.busy;paths=@($job.paths)}
            Drop-CompleteReceipts $sample.tree
            return $sample
        }
    }while($deadline.Elapsed.TotalSeconds -lt 45)
    throw ('Aggregate job did not settle within its immutable finite work boundary: '+$Id)
}
function Project-Media($Sample,$Media,[switch]$FailedVideo,$Before=$null,[switch]$EmptyPrimary) {
    $v=$Sample.state.video;$a=$Sample.state.audio
    foreach($field in 'loaded','opening','frame_pending','current_frame_drawn','subtitles_pending','subtitles_ready','visual_pending','failed'){Folding-RequireField $v $field ([bool])}
    foreach($field in 'source_generation','open_revision','requested_frame','drawn_frame_number','drawn_revision','upload_revision'){Folding-RequireField $v $field ([long])}
    foreach($field in 'timecodes_file','keyframes_file'){Folding-RequireField $v $field ([string])};Folding-RequireField $v 'keyframes' ([array]);Folding-RequireField $v 'frame_times_ms' ([array])
    if($EmptyPrimary) {
        $document=$Sample.state.document
        Folding-RequireField $document 'path' ([string]);Folding-RequireField $document 'selected_rows' ([array])
        foreach($field in 'revision','committed_revision','active_row'){Folding-RequireField $document $field ([long])}
        foreach($field in 'loading','modified','draft','can_undo','can_redo'){Folding-RequireField $document $field ([bool])}
        if($document.path -cne '' -or $document.revision -ne 0 -or $document.committed_revision -ne 0 -or $document.active_row -ne -1 -or $document.selected_rows.Count -or
            $document.loading -or $document.modified -or $document.draft -or $document.can_undo -or $document.can_redo -or
            $document.bookmark.insertion_point -ne 0 -or $document.bookmark.selection_start -ne 0 -or $document.bookmark.selection_end -ne 0 -or
            $null -eq $Sample.state.ass -or @($Sample.state.ass.PSObject.Properties).Count -ne 0 -or $Sample.state.grid.subtitle_recent.Count){throw 'Empty-primary media boundary contains an adopted source, history, draft, selection or MRU.'}
    }
    $expectedSubtitleReady=!$EmptyPrimary.IsPresent
    if(!$v.loaded -or $v.opening -or !$a.loaded -or $a.opening -or $v.frame_pending -or !$v.current_frame_drawn -or $v.subtitles_pending -or $v.subtitles_ready -ne $expectedSubtitleReady -or
        $v.visual_pending -or $v.failed -or $v.path -cne $Media.video -or $a.path -cne $Media.audio -or $v.timecodes_file -cne $Media.timecodes -or $v.keyframes_file -cne $Media.keyframes -or
        ($v.keyframes -join ',') -cne ($Media.keys -join ',') -or ($v.frame_times_ms -join ',') -cne ($Media.times -join ',') -or
        $v.drawn_frame_number -ne $v.requested_frame -or $v.upload_revision -ne $v.drawn_revision){return $false}
    if(!$v.host.visible -or !$v.host.display_host_matches -or $v.host.process_id -ne $session.Process.Id -or $v.host.hwnd -ne $Sample.state.hwnd){throw 'Aggregate media draw belongs to a foreign or clipped native host.'}
    if($FailedVideo) {
        Folding-RequireField $v 'open_error' ([string])
        $errorLabels=@(Entry-Nodes (Entry-Window $Sample.tree)|Where-Object {(Entry-NodeText $_.node).Contains($v.open_error) -and (Entry-Visible $_.node $Sample.tree.MainWindow)})
        if(!$v.open_error -or !$errorLabels.Count -or $v.source_generation -ne $Before.state.video.source_generation -or $v.open_revision -le $Before.state.video.open_revision){throw 'Failed video lost its actual Controls diagnostic or replaced the accepted source identity.'}
    }
    return $true
}
function Project-WaitMedia([string]$Id,$Media,[switch]$FailedVideo,$Before=$null,[switch]$EmptyPrimary) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {$sample=Grid-Observe $Id;if(Project-Media $sample $Media -FailedVideo:$FailedVideo -Before $Before -EmptyPrimary:$EmptyPrimary){return $sample}}while($deadline.Elapsed.TotalSeconds -lt 45)
    throw ('Actual project media/timeline/draw did not settle: '+$Id)
}
function Project-MainAss($Ass,[string[]]$Events) {
    foreach($field in 'events','styles','info','extradata','attachments'){Folding-RequireField $Ass $field ([array])}
    $style='Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1'
    $info=@('Title: Default Aegisub file','ScriptType: v4.00+','WrapStyle: 0','ScaledBorderAndShadow: yes','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: TV.601')
    if(($Ass.events -join "`n") -cne ($Events -join "`n") -or $Ass.styles.Count -ne 1 -or $Ass.styles[0] -cne $style -or
        ($Ass.info -join "`n") -cne ($info -join "`n") -or $Ass.extradata.Count -ne 0 -or $Ass.attachments.Count -ne 0){throw 'Main imported ASS differs from complete literal content and accepted-video TV.601 metadata.'}
}
function Project-MainReady($Sample,[string]$Path,[string[]]$Order,[string[]]$Events,[long]$Revision,[long]$Committed,[bool]$Modified,[bool]$Undo) {
    $s=$Sample.state;$d=$s.document;$mode=if([IO.Path]::GetExtension($Path) -ieq '.txt'){1}else{0}
    foreach($field in 'revision','committed_revision','active_row'){Folding-RequireField $d $field ([long])}
    foreach($field in 'loading','modified','draft','can_undo','can_redo'){Folding-RequireField $d $field ([bool])}
    if($d.path -cne $Path -or $d.loading -or $d.revision -ne $Revision -or $d.committed_revision -ne $Committed -or $d.modified -ne $Modified -or
        $d.can_undo -ne $Undo -or $d.can_redo -or $d.draft -or $d.active_row -ne 0 -or ($d.selected_rows -join ',') -cne '0' -or
        $s.grid.anchor_row -ne 0 -or $s.grid.selection_navigation.can_back -or $s.grid.selection_navigation.can_forward -or $null -ne $s.grid.selection_navigation.anchor -or
        $s.grid.time_mode -ne $mode -or $s.grid.total_source_rows -ne $Events.Count -or $s.grid.total_rows -ne $Events.Count -or $s.grid.folding.groups.Count -ne 0 -or
        $s.ass.row_ids.Count -ne $Events.Count -or @($s.ass.row_ids|Sort-Object -Unique).Count -ne $Events.Count -or
        ($s.grid.subtitle_recent.path -join "`n") -cne ($Order -join "`n")){return $false}
    if($mode -eq 1 -and ($s.grid.fields.start.text -cne '0:00:00.000' -or $s.grid.fields.end.text -cne '0:00:00.000')){return $false}
    foreach($field in 'body','start','end','actor','style'){if(!$s.grid.fields.$field.enabled){return $false}}
    Project-MainAss $s.ass $Events
    return (Grid-EditorBinding $Sample).ready
}
function Project-WaitMain([string]$Id,[string]$Path,[string[]]$Order,[string[]]$Events,[long]$Revision,[long]$Committed,[bool]$Modified,[bool]$Undo) {
    $null=Recent-WaitAdopt ($Id+'-owner') $Path $Order
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {$sample=Grid-Observe $Id;if(Project-MainReady $sample $Path $Order $Events $Revision $Committed $Modified $Undo){return $sample}}while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Main project import did not reach its exact content/history/native binding within twenty seconds: '+$Id)
}
function Project-MainDisk([string]$Path,[string[]]$Events,[string]$Id) {
    $lines=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($Path)).TrimStart([char]0xfeff) -split '\r?\n'
    $section='';$info=@();$attachments=@();$extra=@()
    foreach($line in $lines) {
        if($line -match '^\['){$section=$line}
        elseif($section -ceq '[Script Info]' -and $line -match '^[^;\s][^:]*:'){$info+=$line}
        elseif($section -cin @('[Fonts]','[Graphics]') -and $line){$attachments+=$line}
        elseif($section -ceq '[Aegisub Extradata]' -and $line -match '^Data:'){$extra+=$line}
    }
    Project-MainAss ([pscustomobject]@{events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});styles=@($lines|Where-Object {$_ -cmatch '^Style:'});info=$info;extradata=$extra;attachments=$attachments}) $Events
    [ordered]@{id=$Id;relative_path=[IO.Path]::GetRelativePath($outputPath,$Path);events=$Events;sha256=(Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath ($Id+'-disk.json')) -Encoding utf8NoBOM
}
function Project-Secondary([string]$Id,[string]$Path,[string[]]$Events,$Before,[string[]]$Order,[switch]$NoReceipt) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $sample=Grid-Observe $Id;$secondary=$sample.state.secondary
        foreach($field in 'loaded','frame_pending','current_frame_drawn'){Folding-RequireField $secondary $field ([bool])}
        foreach($field in 'source_revision','drawn_source_revision','video_source_generation','drawn_video_source_generation','video_open_revision','drawn_video_open_revision','requested_frame','drawn_frame_number','drawn_revision'){Folding-RequireField $secondary $field ([long])}
        if($secondary.loaded -and $secondary.path -ceq $Path -and !$secondary.frame_pending -and $secondary.current_frame_drawn -and
            $secondary.source_revision -gt 0 -and $secondary.source_revision -eq $secondary.drawn_source_revision -and $secondary.video_source_generation -eq $sample.state.video.source_generation -and
            $secondary.drawn_video_source_generation -eq $secondary.video_source_generation -and $secondary.drawn_frame_number -eq $secondary.requested_frame -and
            $secondary.video_open_revision -eq $sample.state.video.open_revision -and $secondary.drawn_video_open_revision -eq $secondary.video_open_revision -and
            $secondary.requested_frame -eq $sample.state.video.requested_frame -and $secondary.drawn_revision -gt 0) {
            Ttxt-Ass $secondary.ass $Events;Project-PreserveMain $sample $Before;Recent-Store $sample $Order -Disk
            if(!$secondary.host.visible -or !$secondary.host.display_host_matches -or $secondary.host.process_id -ne $session.Process.Id -or $secondary.host.hwnd -ne $sample.state.hwnd){throw 'Secondary strip did not draw on its actual owned native host.'}
            $backup=Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($Path)+'.ORIGINAL'+[IO.Path]::GetExtension($Path))
            if(!$script:projectSecondaryBackupBefore.ContainsKey($Path) -or $script:projectSecondaryBackupBefore[$Path] -or (Test-Path -LiteralPath $backup)){throw 'Read-only secondary intake requires source-backup absence before and after adoption.'}
            if(!$NoReceipt) {
                $result.secondary_receipts+=@{id=$Id;process_id=$session.Process.Id;path=$Path;drawn=$true;source_revision=$secondary.source_revision;video_source_generation=$secondary.video_source_generation;frame=$secondary.drawn_frame_number;drawn_revision=$secondary.drawn_revision;primary_unchanged=$true;backup_before_created=$false;backup_created=$false}
                Entry-CaptureImage ($Id+'-drawn') $sample.tree
            }
            return $sample
        }
    }while($deadline.Elapsed.TotalSeconds -lt 45)
    throw ('Secondary source did not reach its actual drawn frame identity: '+$Id)
}
function Project-Fps([string]$Id,[switch]$Cancel) {
    $labels=@('From video (VFR)')+@(Micro-Choices)
    $tree=Entry-Wait {
        param($t)
        $windows=@($t.SubWindows|Where-Object title -ceq 'FPS');if($windows.Count -gt 1){throw 'Project FPS exposed duplicate owned choices.'};if(!$windows.Count -or !$windows[0].composition){return $false}
        $ownerHandle=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $modals=@($tops|Where-Object {$_.Text -ceq 'FPS' -and $_.Class -ceq 'VczhWindow' -and $_.Enabled -and $_.Owner -eq $ownerHandle})
        if($modals.Count -ne 1 -or @($tops|Where-Object {$_.Handle -eq $ownerHandle -and !$_.Enabled}).Count -ne 1){throw 'Project FPS lost its actual enabled native modal and disabled owner.'}
        $boundsNow=$session.OwnedClientBounds($modals[0].Handle);$dpiNow=$session.OwnedWindowDpi($modals[0].Handle)
        $nativeNow=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$boundsNow.Right*96/$dpiNow);y2=[long][Math]::Truncate([long]$boundsNow.Bottom*96/$dpiNow)}
        return $null -ne (Project-ListView $windows[0] $nativeNow $labels 'Please choose the appropriate FPS for the subtitles:')
    }
    $window=Entry-Window $tree 'FPS';$mainHandle=$session.ValidateEntryWindow($tree.MainWindow.windowId)
    $dialogs=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Text -ceq 'FPS' -and $_.Visible -and $_.Enabled -and $_.Owner -eq $mainHandle})
    if($dialogs.Count -ne 1){throw 'Project FPS choice must be its actual owned native modal.'}
    $clientBounds=$session.OwnedClientBounds($dialogs[0].Handle);$dpi=$session.OwnedWindowDpi($dialogs[0].Handle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
    $view=Project-ListView $window $nativeBounds $labels 'Please choose the appropriate FPS for the subtitles:'
    if(!$view){throw 'Project FPS choices lost the exact video-plus-eleven ordered labels or geometry.'}
    Entry-CaptureImage ($Id+'-fps') $tree -Title 'FPS'
    if(!$Cancel){Entry-ClickTarget $view.targets[4]}
    Entry-Click $(if($Cancel){'Cancel'}else{'OK'}) 'FPS'
}
function Project-Fixtures {
    $owner=Recent-Fixture (Join-Path $outputPath 'owner.ass') 'project owner';$text=Txt-Fixture;$micro=Micro-Fixture
    $secondary=Join-Path $outputPath 'secondary.ass';$secondaryEvents=@((Ttxt-Event '0:00:00.00' '0:00:01.80' '{\an7\pos(20,20)\p1}m 0 0 l 40 0 40 40 0 40'),(Ttxt-Event '0:00:00.20' '0:00:01.90' 'Secondary café Ω😀'))
    $info=@('Title: Default Aegisub file','ScriptType: v4.00+','WrapStyle: 0','ScaledBorderAndShadow: yes','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: None')
    $style='Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1'
    [IO.File]::WriteAllText($secondary,('[Script Info]'+"`r`n"+($info -join "`r`n")+"`r`n[V4+ Styles]`r`nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding`r`n"+$style+"`r`n[Events]`r`nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text`r`n"+($secondaryEvents -join "`r`n")))
    $media=@()
    for($i=0;$i -lt 2;$i++) {
        $name=@('a','b')[$i];$video=Join-Path $outputPath ('video-'+$name+'.mkv');$audio=Join-Path $outputPath ('audio-'+$name+@('.m4a','.mp3')[$i]);$tc=Join-Path $outputPath ('timecodes-'+$name+'.txt');$kf=Join-Path $outputPath ('keyframes-'+$name+'.txt')
        Copy-Item (Join-Path $repo @('tests/fixtures/media-workflow/primary.mkv','tests/fixtures/media-workflow/replacement.mkv')[$i]) $video
        Copy-Item (Join-Path $repo @('tests/fixtures/audio/synthetic-tone.m4a','tests/fixtures/audio/synthetic-tone.mp3')[$i]) $audio
        $times=@(for($frame=0;$frame -lt 50;$frame++){[long]($frame*@([int]50,[int]40)[$i])});$keys=@(@(0,7,19,41),@(0,11,29,49))[$i]
        [IO.File]::WriteAllText($tc,"# timecode format v2`r`n"+($times -join "`r`n"));[IO.File]::WriteAllText($kf,"# keyframe format v1`r`nfps 25.000000`r`n"+($keys -join "`r`n"))
        $media+=[pscustomobject]@{video=$video;audio=$audio;timecodes=$tc;keyframes=$kf;times=$times;keys=$keys;paths=@($video,$audio,$tc,$kf)}
    }
    [IO.File]::AppendAllText($owner.path,"`r`n[Aegisub Project Garbage]`r`nVideo File: video-a.mkv`r`nAudio File: audio-a.m4a`r`nTimecodes File: timecodes-a.txt`r`nKeyframes File: keyframes-a.txt`r`n")
    $bad=Join-Path $outputPath 'broken-video.mkv';[IO.File]::WriteAllText($bad,'This is not a video container.')
    return [pscustomobject]@{owner=$owner;text=$text;micro=$micro;secondary=$secondary;secondary_events=$secondaryEvents;media=$media;bad=$bad}
}
function Project-Case([int]$Index,$Sample) {Drop-CompleteReceipts $Sample.tree;Entry-Evidence $projectInputCases[$Index] $Sample.tree -Image}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.drop_inputs=@();$result.startup_inputs=@();$result.project_choices=@();$result.project_jobs=@();$result.secondary_receipts=@();$result.source_receipts=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text');Drop-NativeHelper
    $configuration=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $configuration.App.Language='en_US';$configuration.App.'First Start'=$false;$configuration.App.Auto.Save=$false;$configuration.App.Auto.'Save on Every Change'=$false;$configuration.App.Auto.Backup=$true;$configuration.App.Auto.'Load Linked Files'=1
    $configuration.Discord.Enabled=$false;$configuration.Limits.MRU=10;$configuration.Audio.Auto.Commit=$false;$configuration.Video.'Open Audio'=$true;$configuration.Video.'Script Resolution Mismatch'=0;$configuration.Video.'Subtitle Sync'=$false;$configuration.Video.'Secondary Subtitles'.Enabled=$true;$configuration.Video.'Secondary Subtitles'.'Auto Load From Video'=$false
    $configuration.Subtitle.'Default Resolution'.Auto=$false;$configuration.Subtitle.'Default Resolution'.Width=640;$configuration.Subtitle.'Default Resolution'.Height=480
    $configuration.Subtitle.Grid.'Show Folding Column'=$true;$configuration.Subtitle.Grid.'Hide Overrides'=0;$configuration.Subtitle.Grid.'Focus Allow'=$true;$configuration.Subtitle.'Edit Box'.'Display Height'=180
    $configuration.'Subtitle Format'.MicroDVD=@{'Default Style Catalog'=''};$configuration.Tool.Import.Text.'Actor Separator'=':';$configuration.Tool.Import.Text.'Comment Starter'='#';$configuration.Tool.Import.Text.'Include Blank'=$false
    $configuration|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'subtitle/save/as'=@('Ctrl-Shift-S');'video/jump'=@('Ctrl-G')}}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $fixture=Project-Fixtures;$a=$fixture.media[0];$b=$fixture.media[1];$destinations=@('Main subtitles','Secondary subtitles');$richSaved=Join-Path $outputPath 'project-rich-saved.ass';$textSaved=Join-Path $outputPath 'project-text-saved.ass'
    $script:projectSecondaryBackupBefore=@{}
    foreach($path in @($fixture.text.path,$fixture.micro.path,$fixture.secondary)) {
        $present=Test-Path (Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($path)+'.ORIGINAL'+[IO.Path]::GetExtension($path)))
        if($present){throw 'Secondary policy baseline unexpectedly contains a source backup.'};$script:projectSecondaryBackupBefore[$path]=[bool]$present
    }
    $sourcePaths=@($fixture.owner.path,$fixture.text.path,$fixture.micro.path,$fixture.secondary)+$a.paths+$b.paths+@($fixture.bad)
    $sourceBytes=@(foreach($path in $sourcePaths){[pscustomobject]@{path=$path;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path))}})
    [ordered]@{scenario_deadline_seconds=600;supervisor_deadline_seconds=610;ctest_deadline_seconds=625;maximum_native_cycles=3;resources=$fixture.media;secondary_events=$fixture.secondary_events;txt_events=$fixture.text.primary;microdvd_events=$fixture.micro.pal;microdvd_raw=$fixture.micro.pal_raw}|
        ConvertTo-Json -Depth 14|Set-Content (Join-Path $outputPath 'project-input-literal-oracle.json') -Encoding utf8NoBOM
    $paths=@($fixture.owner.path,$a.video,$fixture.secondary,$a.audio,$a.timecodes,$a.keyframes,$fixture.owner.path)
    $arguments=@('owner.ass','--profile-dir',(Join-Path $outputPath 'profile'),'video-a.mkv','--automation-port',[string]$Port,'secondary.ass','audio-a.m4a','timecodes-a.txt','keyframes-a.txt','owner.ass')
    $empty=Project-Start 'project-input-first' $arguments $paths;$order=@()
    Project-Choice 'startup-cancel' $empty @('owner.ass','secondary.ass','owner.ass') -Cancel
    $empty=Project-Wait 'startup-cancelled' $paths;$empty=Project-WaitMedia 'startup-explicit-media' $a -EmptyPrimary
    if($empty.state.document.path -or $empty.state.ass.events.Count -or $empty.state.document.modified -or $empty.state.document.draft -or $empty.state.grid.subtitle_recent.Count){throw 'Cancelled startup batch mutated the empty primary source or MRU.'}
    $session.Resize(1920,1000);$empty=Grid-Wait 'project-resized';Project-Case 0 $empty
    $paths=@($fixture.owner.path,$b.video,$a.video,$b.audio,$a.audio,$b.timecodes,$a.timecodes,$b.keyframes,$a.keyframes,$fixture.secondary,$fixture.owner.path)
    Project-Drop 'project-main' $paths;Project-Choice 'main-candidate' $empty @('owner.ass','secondary.ass','owner.ass');Project-Choice 'main-destination' $empty $destinations -Destination
    $owner=Project-Wait 'main-adopted' $paths;$order=@($fixture.owner.path);$owner=Drop-WaitReady 'main-fields' $fixture.owner.path $order ($fixture.owner.events[0].Split(',',10)[9]) 0;Recent-Content $owner $fixture.owner -Clean
    $owner=Project-WaitMedia 'main-explicit-overrides' $b;Recent-Content $owner $fixture.owner -Clean;Project-Case 1 $owner
    $null=Structural-Select $owner @(1,2);Selection-Menu 'grid/selection/anchor';Entry-TypeTarget (Grid-Field (Grid-Wait 'project-pinned') 'body') 'Project retained café Ω😀'
    $dirty=Grid-Wait 'project-dirty' {param($s) $s.document.modified};Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Grid-Wait 'project-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    $paths=@($fixture.secondary,$fixture.owner.path)+$a.paths;Project-Drop 'project-choice-cancel' $paths;Project-Choice 'choice-cancel' $pending @('secondary.ass','owner.ass') -Cancel;$kept=Project-Wait 'choice-cancelled' $paths;$kept=Project-WaitMedia 'choice-cancel-media' $a;Project-PreserveMain $kept $pending
    $paths=@($fixture.secondary)+$b.paths;Project-Drop 'project-destination-cancel' $paths;Project-Choice 'destination-cancel' $pending $destinations -Destination -Cancel;$kept=Project-Wait 'destination-cancelled' $paths;$kept=Project-WaitMedia 'destination-cancel-media' $b;Project-PreserveMain $kept $pending
    $paths=@($fixture.secondary)+$a.paths;Project-Drop 'project-dirty-cancel' $paths;Project-Choice 'dirty-cancel' $pending $destinations -Destination;Recent-Decision $pending 2 'project-dirty-cancel';$kept=Project-Wait 'dirty-cancelled' $paths;$kept=Project-WaitMedia 'dirty-cancel-media' $a;Project-PreserveMain $kept $pending;Project-Case 2 $kept
    $paths=@($fixture.text.path)+$b.paths;Project-Drop 'project-text-main-cancel' $paths;Project-Choice 'text-main' $pending $destinations -Destination;Recent-Decision $pending 7 'project-main-text-discard' -NextPrompt
    $options=Txt-Dialog ':' '#' 'project-main-text-options';Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'Cancel' 'Text import options';$kept=Project-Wait 'text-main-cancelled' $paths;$kept=Project-WaitMedia 'text-main-media' $b;Project-PreserveMain $kept $pending;Txt-Config ':' '#' $false
    $paths=@($fixture.micro.path)+$a.paths;Project-Drop 'project-fps-main-cancel' $paths;Project-Choice 'fps-main' $pending $destinations -Destination;Recent-Decision $pending 7 'project-main-fps-discard' -NextPrompt;Project-Fps 'project-main-fps' -Cancel
    $kept=Project-Wait 'fps-main-cancelled' $paths;$kept=Project-WaitMedia 'fps-main-media' $a;Project-PreserveMain $kept $pending;Project-Case 3 $kept
    $paths=@($fixture.text.path);Project-Drop 'project-secondary-text-cancel' $paths;Project-Choice 'text-secondary-cancel' $pending $destinations 1 -Destination;$options=Txt-Dialog ':' '#' 'project-secondary-text-cancel';Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'Cancel' 'Text import options'
    $kept=Project-Wait 'secondary-text-cancelled' $paths;Project-PreserveMain $kept $pending;Txt-Config ':' '#' $false
    Project-Drop 'project-secondary-text-accept' $paths;Project-Choice 'text-secondary-accept' $pending $destinations 1 -Destination;$options=Txt-Dialog ':' '#' 'project-secondary-text-accept';Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'OK' 'Text import options'
    $kept=Project-Wait 'secondary-text-adopted' $paths;$secondary=Project-Secondary 'secondary-text' $fixture.text.path $fixture.text.primary $pending $order;Project-Case 4 $secondary
    $paths=@($fixture.micro.path);Project-Drop 'project-secondary-fps-cancel' $paths;Project-Choice 'fps-secondary-cancel' $pending $destinations 1 -Destination;Project-Fps 'project-secondary-fps-cancel' -Cancel;$kept=Project-Wait 'secondary-fps-cancelled' $paths;Project-PreserveMain $kept $pending
    Project-Drop 'project-secondary-fps-accept' $paths;Project-Choice 'fps-secondary-accept' $pending $destinations 1 -Destination;Project-Fps 'project-secondary-fps-accept';$kept=Project-Wait 'secondary-fps-adopted' $paths
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -ceq 'Jump to').Count -eq 1};Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '30';Entry-Click 'OK' 'Jump to'
    $secondary=Project-Secondary 'secondary-microdvd' $fixture.micro.path $fixture.micro.pal $pending $order;Project-Case 5 $secondary
    $paths=@($fixture.secondary,$fixture.bad,$b.audio,$b.timecodes,$b.keyframes);$beforeFailure=$secondary;Project-Drop 'project-failed-video' $paths;Project-Choice 'failed-video-secondary' $pending $destinations 1 -Destination;$kept=Project-Wait 'failed-video-settled' $paths
    $retainedMedia=[pscustomobject]@{video=$a.video;audio=$b.audio;timecodes=$a.timecodes;keyframes=$a.keyframes;times=$a.times;keys=$a.keys}
    $kept=Project-WaitMedia 'failed-video-retained' $retainedMedia -FailedVideo -Before $beforeFailure;Project-PreserveMain $kept $pending
    $kept=Project-Secondary 'failed-video-secondary-redrawn' $fixture.micro.path $fixture.micro.pal $pending $order -NoReceipt
    if($kept.state.secondary.path -cne $fixture.micro.path -or $kept.state.secondary.source_revision -ne $beforeFailure.state.secondary.source_revision -or
        $kept.state.secondary.drawn_source_revision -ne $beforeFailure.state.secondary.drawn_source_revision){throw 'Failed explicit video published a new secondary source on the old accepted video.'}
    Ttxt-Ass $kept.state.secondary.ass $fixture.micro.pal;Project-Case 6 $kept
    Entry-Picker $richSaved -SaveAs;$order=@($richSaved)+$order;$saved=Recent-WaitAdopt 'project-rich-saved' $richSaved $order -Clean
    $savedFixture=$fixture.owner|ConvertTo-Json -Depth 12|ConvertFrom-Json;$savedFixture.path=$richSaved
    foreach($row in @(1,2)){Grid-EditEvent $savedFixture.events $row 1 '0:00:01.50';Grid-EditEvent $savedFixture.events $row 2 '0:00:07.50';Grid-EditEvent $savedFixture.events $row 9 'Project retained café Ω😀'}
    Recent-Content $saved $savedFixture;Folding-Disk $richSaved $savedFixture.events $savedFixture.groups @(0,3) 'project-rich-saved'
    $null=Recent-Popup $order 1;$order=@($fixture.owner.path,$richSaved);$recent=Drop-WaitReady 'project-rich-recent' $fixture.owner.path $order ($fixture.owner.events[0].Split(',',10)[9]) 0;Recent-Content $recent $fixture.owner -Clean
    $backup=Join-Path $outputPath 'profile/user/autoback/owner.ORIGINAL.ass';if(!(Test-Path $backup) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($backup)) -cne $sourceBytes[0].bytes){throw 'Main aggregate source did not retain its ordinary original-byte backup.'}
    foreach($path in @($fixture.text.path,$fixture.micro.path,$fixture.secondary)){if(Test-Path (Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($path)+'.ORIGINAL'+[IO.Path]::GetExtension($path)))){throw 'Cancelled/read-only secondary intake created a primary backup.'}}
    Project-Case 7 $recent;Entry-Stop;$script:gridIdentity=$null
    $paths=@($fixture.text.path)+$b.paths+@($fixture.owner.path,$fixture.text.path)
    $arguments=@('plain 日本語 Ω.txt','--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,'--','video-b.mkv','audio-b.mp3','timecodes-b.txt','keyframes-b.txt','owner.ass','plain 日本語 Ω.txt')
    $empty=Project-Start 'project-input-text' $arguments $paths;Project-Choice 'startup-text' $empty @('plain 日本語 Ω.txt','owner.ass','plain 日本語 Ω.txt');Project-Choice 'startup-text-destination' $empty $destinations -Destination
    $options=Txt-Dialog '=' '!!' 'project-startup-text';Entry-Click 'OK' 'Text import options';$txt=Project-Wait 'startup-text-adopted' $paths;$order=@($fixture.text.path)+$order
    $txt=Project-WaitMain 'startup-text-fields' $fixture.text.path $order $fixture.text.primary 2 2 $true $true;$txt=Project-WaitMedia 'startup-text-media' $b
    Entry-Picker $textSaved -SaveAs;$order=@($textSaved)+$order;$converted=Project-WaitMain 'startup-text-converted' $textSaved $order $fixture.text.primary 3 2 $false $true;Project-MainDisk $textSaved $fixture.text.primary 'project-text-saved';Project-Case 8 $converted;Entry-Stop;$script:gridIdentity=$null
    $paths=@($textSaved,$fixture.owner.path)+$a.paths
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,'--','project-text-saved.ass','owner.ass','video-a.mkv','audio-a.m4a','timecodes-a.txt','keyframes-a.txt')
    $empty=Project-Start 'project-input-restart' $arguments $paths;Project-Choice 'startup-saved' $empty @('project-text-saved.ass','owner.ass');Project-Choice 'startup-saved-destination' $empty $destinations -Destination
    $restarted=Project-Wait 'startup-saved-adopted' $paths;$restarted=Project-WaitMain 'startup-saved-fields' $textSaved $order $fixture.text.primary 1 1 $false $false;$restarted=Project-WaitMedia 'startup-saved-media' $a
    $paths=@($fixture.secondary);Project-Drop 'project-restart-secondary' $paths;Project-Choice 'restart-secondary' $restarted $destinations 1 -Destination;$null=Project-Wait 'restart-secondary-adopted' $paths
    $final=Project-Secondary 'restart-secondary' $fixture.secondary $fixture.secondary_events $restarted $order
    foreach($source in $sourceBytes){if([Convert]::ToBase64String([IO.File]::ReadAllBytes($source.path)) -cne $source.bytes){throw 'Aggregate intake changed an original resource.'};$result.source_receipts+=@{relative_path=[IO.Path]::GetRelativePath($outputPath,$source.path);bytes_preserved=$true}}
    Txt-Config '=' '!!' $true;if(!(Entry-Config).Video.'Secondary Subtitles'.Enabled){throw 'Secondary strip enable setting did not persist.'};$result.settings_persisted=$true
    Project-Case 9 $final;$result.uia_client=Stop-IsolatedDesktopUia;Entry-Stop
}
