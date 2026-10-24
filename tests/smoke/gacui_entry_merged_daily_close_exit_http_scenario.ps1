$script:mergedDailyCases=@($script:dailyCases[0..3])+@(
    'EntryMergedDailyPendingPreferencesDisablesCloseExitAndCancels',
    'EntryMergedDailyDirtyCloseCancelPreservesHistoryAndContinuesEditing')+@($script:dailyCases[4..6])
function MergedDaily-Commands($Sample,[bool]$Enabled) {
    foreach($name in 'subtitle/close','app/exit') {
        $command=$Sample.state.grid.close_commands.$name
        foreach($field in 'editor_exists','media_exists','item_exists') {
            if($command.$field -isnot [bool] -or !$command.$field){throw ('Merged daily lacks the actual Close/Exit command binding: '+$name+'/'+$field)}
        }
        foreach($field in 'editor_enabled','media_enabled') {
            if($command.$field -isnot [bool] -or $command.$field -ne $Enabled){throw ('Merged daily Close/Exit live guard differs: '+$name+'/'+$field)}
        }
    }
}
function MergedDaily-Colors {
    $colors=(Entry-Config).Colour.Subtitle
    if($colors.Background -cne 'rgb(23, 29, 37)' -or $colors.Syntax.Normal -cne 'rgb(17, 34, 51)' -or
       $colors.Syntax.'Drawing X' -cne 'rgb(12, 34, 56)' -or $colors.Syntax.Background.Error -cne 'rgb(90, 80, 70)' -or
       $colors.Syntax.'Karaoke Variable' -cne 'rgb(65, 43, 21)'){throw 'Merged daily changed independently seeded custom RGB configuration.'}
}
function MergedDaily-PendingPreferences($Before) {
    MergedDaily-Commands $Before $true
    $configPath=Join-Path $outputPath 'profile/user/config.json'
    $beforeBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath))
    Entry-Key 'Ctrl+Shift+P';$null=Entry-WaitPreferences
    Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '11'
    $null=Entry-FormReadback 'Font Size (pt)' '11'
    $pending=Grid-Wait 'merged-preferences-pending' {param($s) $s.grid.preferences.open -and $s.grid.preferences.apply_enabled}
    MergedDaily-Commands $pending $false;Grid-PreserveEditor $pending $Before
    $native=Entry-ObservePreferences $pending.tree
    if(!$native -or !$native.ready){throw 'Pending Preferences lost its actual modal owner or complete footer allocation.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $beforeBytes){throw 'Pending Preferences wrote the profile before acceptance.'}
    Entry-CaptureImage 'merged-preferences-pending' $pending.tree 'Preferences'
    Entry-Click 'Cancel' 'Preferences'
    $null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -CEQ 'Preferences').Count -eq 0}
    $cancelled=Grid-Observe 'merged-preferences-cancelled'
    MergedDaily-Commands $cancelled $true;Grid-PreserveEditor $cancelled $Before
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $beforeBytes){throw 'Preferences Cancel changed the original profile bytes.'}
    MergedDaily-Colors
    Entry-Evidence $mergedDailyCases[4] $cancelled.tree
    return $cancelled
}
function MergedDaily-FileMenu([ValidateSet('Close','Exit')][string]$Item,[string]$Id,[switch]$ExitsProcess) {
    $before=Grid-Observe ($Id+'-before-menu');MergedDaily-Commands $before $true
    Entry-Click 'File'
    $identity=@{owner=$before.state.window_id;window=$null;hwnd=$null;native=$null};$deadline=[Diagnostics.Stopwatch]::StartNew();$target=$null
    do {
        Check-Process
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        $snapshot=Grid-Observe ($Id+'-menu-ready')
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        $target=Daily-Candidate $snapshot $Item $identity
        if($target){break}
        Start-Sleep -Milliseconds 40
    } while($deadline.ElapsedMilliseconds -lt 5000)
    if(!$target -or $deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('File popup did not complete its original five-second native layout deadline.')}
    Entry-CaptureImage $Id $snapshot.tree -NativeWindow $target.window
    Check-Process
    if($deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('File popup capture exceeded its original input deadline.')}
    $snapshot=Grid-Observe ($Id+'-menu');MergedDaily-Commands $snapshot $true
    if($deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('File popup observation exceeded its original input deadline.')}
    $target=Daily-Candidate $snapshot $Item $identity
    if(!$target){throw 'File popup lost its complete native allocation after capture.'}
    $native=$identity.native;$handle=$native.hwnd;$clientBounds=$native.client;$dpi=$native.dpi;$b=$target.node.bounds
    $command=if($Item -ceq 'Close'){'subtitle/close'}else{'app/exit'}
    if($snapshot.state.grid.close_commands.$command.cached_enabled -isnot [bool] -or !$snapshot.state.grid.close_commands.$command.cached_enabled){throw 'Rendered File popup has a disabled command item.'}
    [ordered]@{id=$Id;command=$command;process_id=$session.Process.Id;owner=$snapshot.state.hwnd;window_id=$target.window.windowId;hwnd=$handle;native_mapping=$native.mapping;owner_chain=$native.owner_chain;target=$b;ancestors=@($target.ancestors|ForEach-Object bounds);dpi=$dpi;native_client=$clientBounds;observation_sequence=$snapshot.state.sequence;controls_sequence=$sequence;input_sequence=$sequence+1;ready_elapsed_ms=$deadline.ElapsedMilliseconds}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-menu.json')) -Encoding utf8NoBOM
    Check-Process
    if($deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('File popup target exceeded its original input deadline.')}
    try {Entry-ClickTarget $target}
    catch {
        $failure=$_;$remaining=$workerTimeout*1000-$watch.ElapsedMilliseconds
        $transport=$failure.Exception -is [Net.Http.HttpRequestException] -or $failure.Exception.InnerException -is [Net.Http.HttpRequestException]
        if(!$ExitsProcess -or !$transport -or $remaining -le 0 -or !$session.Process.WaitForExit([Math]::Min(5000,$remaining)) -or $session.Process.ExitCode -ne 0){throw}
        [ordered]@{boundary='normal-exit-before-http-response';process_id=$session.Process.Id;input_sequence=$sequence;error=$failure.Exception.Message;exit_code=$session.Process.ExitCode}|ConvertTo-Json|Set-Content (Join-Path $outputPath ($Id+'-terminal-response.json')) -Encoding utf8NoBOM
    }
}
function MergedDaily-CancelCloseAndContinue($Before,$Events,[string]$Document) {
    $disk=[Convert]::ToBase64String([IO.File]::ReadAllBytes($Document))
    $body='Merged close café 😀 {\b1}正文 continued after Cancel'
    Entry-TypeTarget (Grid-Field $Before 'body') $body
    $edited=Grid-Wait 'merged-dirty-body' {param($s) $s.grid.fields.body.text -ceq $body -and $s.document.modified -and $s.document.can_undo}
    Grid-EditEvent $Events 1 9 $body;Daily-Content $edited $Events 1 @(1)
    if($edited.state.document.draft -or $edited.state.document.can_redo -or $edited.state.document.committed_revision -le $Before.state.document.committed_revision){throw 'Independent body input did not create a real applied dirty history transaction.'}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:01.83'
    $pending=Grid-Wait 'merged-dirty-timing' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:01.83'}
    Daily-Content $pending $Events 1 @(1)
    if($pending.state.document.committed_revision -ne $edited.state.document.committed_revision){throw 'Dirty-close timing draft committed before Save.'}
    MergedDaily-FileMenu 'Close' 'merged-close-cancel'
    $message="Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    $null=Entry-NativePrompt -BeforeState $pending.state -Title 'Unsaved subtitle changes' -ExpectedMessage $message -Artifact 'merged-close-cancel' -Choices @(6,7,2) -Choice 2
    $null=Stop-IsolatedDesktopUia
    $cancelled=Grid-Observe 'merged-close-cancelled';Grid-PreserveEditor $cancelled $pending;MergedDaily-Commands $cancelled $true
    Daily-Content $cancelled $Events 1 @(1)
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Document)) -cne $disk){throw 'Actual File Close Cancel rewrote the saved document.'}
    Entry-ClickTarget (Grid-Field $cancelled 'body');Entry-Key 'Ctrl+End'
    $null=Entry-Request 'IO' $cancelled.state.window_id '!Type: Ω'
    $continued=Grid-Wait 'merged-continued-body' {param($s) $s.grid.fields.body.text -ceq ($body+' Ω') -and $s.document.committed_revision -gt $cancelled.state.document.committed_revision}
    Grid-EditEvent $Events 1 9 ($body+' Ω');Daily-Content $continued $Events 1 @(1)
    if(!$continued.state.document.modified -or !$continued.state.document.can_undo -or $continued.state.document.can_redo -or
       !$continued.state.document.draft -or $continued.state.grid.fields.end.text -cne '0:00:01.83'){throw 'Continuing after actual Close Cancel lost dirty history or the independent timing draft.'}
    Entry-Evidence $mergedDailyCases[5] $continued.tree -Image
    return $continued
}
function MergedDaily-Stop([ValidateSet('Close','Exit')][string]$Item) {
    $before=Grid-Observe ('merged-before-'+$Item.ToLowerInvariant())
    if($before.state.document.modified -or $before.state.document.draft){throw 'Normal File command exit requires the preceding real Save checkpoint.'}
    $id='merged-'+$phase+'-'+$Item.ToLowerInvariant()
    MergedDaily-FileMenu $Item $id -ExitsProcess
    $remaining=$workerTimeout*1000-$watch.ElapsedMilliseconds
    if($remaining -le 0){throw 'Merged daily reached its original scenario deadline before exit.'}
    $exit=$session.WaitForExit([Math]::Min(5000,$remaining))
    $result.launches+=[ordered]@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0){throw 'Actual File menu close/exit did not exit normally.'}
    $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object ProcessId -EQ $session.Process.Id)
    if($tops.Count){throw 'Normally exited merged daily process retained owned windows.'}
    [ordered]@{command=$Item;process_id=$session.Process.Id;exit_code=$exit;owner_retired=$true;remaining_owned_windows=$tops.Count;forced=$false}|ConvertTo-Json|Set-Content (Join-Path $outputPath ($id+'-exit.json')) -Encoding utf8NoBOM
    $session.Dispose();$script:session=$null;$script:base=$null
    MainMaximized-Config ($phase+'-closed') $true;MergedDaily-Colors
    if((Entry-Config).Subtitle.Grid.'Font Size' -ne 10){throw 'Cancelled Preferences font value was persisted at normal exit.'}
}
function Assert-MergedDailyReport($Report,[string]$Directory,[string]$Scenario='real-entry-merged-daily-close-exit',[string[]]$Cases=$script:mergedDailyCases) {
    if(($Report.assertions -join "`n") -cne ($Cases -join "`n") -or $Report.scenario -cne $Scenario){throw 'Merged daily report lacks its exact ordered combined workflow markers.'}
    Assert-DailyReport $Report $Directory $Scenario $Cases
    foreach($phase in @(@('daily-edit','close'),@('daily-restart','exit'))) {
        $exit=Get-Content -LiteralPath (Join-Path $Directory ('merged-'+$phase[0]+'-'+$phase[1]+'-exit.json')) -Raw|ConvertFrom-Json
        $launch=@($Report.launches|Where-Object phase -CEQ $phase[0])
        if($launch.Count -ne 1 -or $exit.process_id -ne $launch[0].process_id -or $exit.exit_code -ne 0 -or
           $exit.command.ToLowerInvariant() -cne $phase[1] -or $exit.owner_retired -isnot [bool] -or !$exit.owner_retired -or $exit.remaining_owned_windows -ne 0 -or $exit.forced -isnot [bool] -or $exit.forced){throw 'Merged daily lacks actual File Close/Exit normal teardown receipts.'}
    }
    $cancel=Get-Content -LiteralPath (Join-Path $Directory 'merged-close-cancel-native.json') -Raw|ConvertFrom-Json
    if($cancel.process_id -ne $Report.launches[0].process_id -or $cancel.requested_choice -ne 2 -or ($cancel.expected_choices -join ',') -cne '6,7,2' -or
       $cancel.choice_queued -isnot [bool] -or !$cancel.choice_queued -or $cancel.dialog_closed -isnot [bool] -or !$cancel.dialog_closed){throw 'Merged daily lacks the actual owned native Cancel transaction.'}
}
