$script:recoveryCases=@(
    'EntryRecoveryEmptyCatalogDisablesOpenAndCancelRetainsOwner',
    'EntryRecoveryRealBackupAndPeriodicAutosavePreserveSourceAndDraft',
    'EntryRecoveryPickerCancelRetainsDirtyOwnerBeforeReplacementPrompt',
    'EntryRecoverySelectedCopyDirtyCancelRetainsCompleteOwner',
    'EntryRecoveryOlderAutosaveAdoptsCompleteAssThroughSharedReplacement',
    'EntryRecoveryOriginalAndRecoveredCategoriesUseRealPathsWithoutSourceOverwrite',
    'EntryRecoveryOriginalTxtOptionsCancelAndAcceptUseSharedConfiguration',
    'EntryRecoveryOriginalMicrodvdFpsCancelAndAcceptKeepExactTimes',
    'EntryRecoverySaveAsRecentAndRestartComposeWithPersistedMru'
)
function Assert-RecoveryReport($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-autosave-recovery' -or $Report.assertions -isnot [array] -or
        ($Report.assertions -join "`n") -cne ($recoveryCases -join "`n") -or $Report.failures -isnot [array] -or $Report.failures.Count -or
        $Report.launches.Count -ne 2 -or ($Report.launches.phase -join ',') -cne 'recovery-first,recovery-restart' -or
        $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -gt 600000){throw 'Recovery composition lacks its exact cases, two normal process phases, or bounded failure inventory.'}
    if($Report.recovery_inputs -isnot [array] -or $Report.recovery_inputs.Count -ne 10 -or
        @($Report.recovery_inputs|Where-Object {$_.actual_target_verified -isnot [bool] -or !$_.actual_target_verified -or $_.caption -cne 'Open Autosaved Subtitles...' -or $_.process_id -ne $Report.launches[0].process_id}).Count){throw 'Recovery invocation lacks ten genuine first-process File menu inputs.'}
    if($Report.recovery_pickers -isnot [array] -or $Report.recovery_pickers.Count -ne 10){throw 'Recovery report lacks ten owned catalog picker snapshots.'}
    foreach($picker in $Report.recovery_pickers) {
        if($picker.process_id -ne $Report.launches[0].process_id -or !$picker.window_id -or $picker.hwnd -isnot [long] -or $picker.hwnd -le 0 -or
            $picker.owner -isnot [long] -or $picker.owner -le 0 -or $picker.loading -isnot [bool] -or $picker.loading -or
            $picker.geometry_ready -isnot [bool] -or !$picker.geometry_ready -or !(Test-Path -LiteralPath (Join-Path $Directory ($picker.id+'-recovery-dialog.json')))){throw 'Recovery catalog snapshot lacks actual owner, frontend phase or verified geometry.'}
    }
    $selected=@($Report.recovery_choices|Where-Object {!$_.cancel})
    if($selected.Count -ne 8 -or ($selected.kind -join ',') -cne 'autosave,autosave,original,recovered,txt,txt,microdvd,microdvd' -or
        @($selected|Where-Object {$_.actual_target_verified -isnot [bool] -or !$_.actual_target_verified -or !$_.filename -or !$_.group}).Count){throw 'Recovery selected-copy/category sequence differs from the complete independent oracle.'}
    if($Report.writer_receipts.Count -ne 2 -or ($Report.writer_receipts.kind -join ',') -cne 'original,periodic' -or
        @($Report.writer_receipts|Where-Object {$_.source_preserved -isnot [bool] -or !$_.source_preserved -or $_.content_verified -isnot [bool] -or !$_.content_verified}).Count){throw 'Recovery lacks real original/periodic writer content and source-preservation receipts.'}
    if(($Report.text_options.cancel -join ',') -cne 'True,False' -or ($Report.fps_choices.cancel -join ',') -cne 'True,False' -or
        $Report.fps_choices[1].index -ne 3){throw 'Recovery conversion handoff lacks TXT and FPS cancellation/acceptance receipts.'}
    if($Report.selected_copy_receipts -isnot [array] -or $Report.selected_copy_receipts.Count -ne 5 -or @($Report.selected_copy_receipts|Where-Object {$_.bytes_preserved -isnot [bool] -or !$_.bytes_preserved -or !$_.relative_path}).Count){throw 'Recovery report lacks exact preservation receipts for all five consumed recovery copies.'}
    $mruProofPath=Join-Path $Directory 'recovery-initial-mru-preservation.jsonl'
    if(!(Test-Path -LiteralPath $mruProofPath)){throw 'Recovery empty persistence proof is missing.'}
    $mruProof=@(Get-Content -LiteralPath $mruProofPath|ForEach-Object {$_|ConvertFrom-Json})
    if($mruProof.Count -ne 2 -or ($mruProof.id -join ',') -cne 'empty-open,empty-cancel'){throw 'Recovery empty persistence proof lacks its exact two ordered stages.'}
    foreach($receipt in $mruProof) {
        if($receipt.initial_present -isnot [bool] -or $receipt.current_present -isnot [bool] -or $receipt.initial_present -ne $receipt.current_present -or
            $receipt.bytes_preserved -isnot [bool] -or !$receipt.bytes_preserved){throw 'Recovery empty persistence proof conflates missing files with unchanged bytes or lacks typed preservation.'}
    }
    foreach($id in $recoveryCases){if(!(Test-Path -LiteralPath (Join-Path $Directory ($id+'.json')))){throw ('Missing recovery evidence: '+$id)}}
    if(!(Test-Path -LiteralPath (Join-Path $Directory 'recovery-literal-oracle.json'))){throw 'Recovery independent authored/writer distinction oracle is missing.'}
}
function Recovery-Menu($Before,[string]$Id) {
    $command=$Before.state.grid.fold_commands.'subtitle/open/autosave'
    foreach($field in 'exists','enabled'){Folding-RequireField $command $field ([bool])}
    if(!$command.exists -or !$command.enabled){throw 'Autosave recovery command is absent or disabled before a valid frontend request.'}
    Entry-ClickTarget (Folding-MenuTarget 'File' ($Id+'-bar') -MenuBar)
    $target=Folding-MenuTarget 'Open Autosaved Subtitles...' ($Id+'-menu')
    Entry-ClickTarget $target
    $result.recovery_inputs+=@{id=$Id;process_id=$session.Process.Id;window_id=$target.window.windowId;caption='Open Autosaved Subtitles...';actual_target_verified=$true}
    if('subtitle/open/autosave' -cnotin $result.commands){$result.commands+='subtitle/open/autosave'}
}
function Recovery-View($Window,$NativeBounds) {
    $rows=@(Entry-Nodes $Window|Where-Object {$_.node.elementText -and @($_.ancestors|Where-Object control -match 'TextList').Count})
    $ready=@();$allocations=@()
    foreach($row in $rows) {
        $lists=@($row.ancestors|Where-Object control -match 'TextList');$background=@($row.ancestors|Where-Object control -ceq 'ListItemBackground')
        if($lists.Count -ne 1 -or $background.Count -ne 1){return $null}
        $backgroundIndex=[Array]::IndexOf($row.ancestors,$background[0])
        if($backgroundIndex -lt 2){return $null}
        $clip=[pscustomobject]@{x1=$Window.bounds.x1;y1=$Window.bounds.y1;x2=$Window.bounds.x2;y2=$Window.bounds.y2}
        foreach($bounds in @($NativeBounds)+@($row.ancestors[0..($backgroundIndex-2)]|ForEach-Object bounds)) {
            if(!$bounds -or $bounds.x2 -le $bounds.x1 -or $bounds.y2 -le $bounds.y1){return $null}
            $clip.x1=[Math]::Max($clip.x1,$bounds.x1);$clip.y1=[Math]::Max($clip.y1,$bounds.y1)
            $clip.x2=[Math]::Min($clip.x2,$bounds.x2);$clip.y2=[Math]::Min($clip.y2,$bounds.y2)
        }
        $allocation=$background[0].bounds
        if(!$allocation -or $allocation.y2 -le $allocation.y1 -or $allocation.x2 -le $allocation.x1){return $null}
        if($allocation.y2 -le $clip.y1 -or $allocation.y1 -ge $clip.y2){continue}
        if($allocation.y1 -lt $clip.y1 -or $allocation.y2 -gt $clip.y2){continue}
        $input=[pscustomobject]@{x1=[Math]::Max($allocation.x1,$clip.x1);y1=$allocation.y1;x2=[Math]::Min($allocation.x2,$clip.x2);y2=$allocation.y2}
        if($input.x2 -le $input.x1){return $null}
        foreach($previous in $allocations) {
            if([object]::ReferenceEquals($previous.list,$lists[0]) -and $allocation.y1 -lt $previous.bounds.y2 -and $allocation.y2 -gt $previous.bounds.y1){return $null}
        }
        $allocations+=@{list=$lists[0];bounds=$allocation}
        $target=[pscustomobject]@{node=[pscustomobject]@{bounds=$input};window=$Window;ancestors=$row.ancestors}
        $ready+=[pscustomobject]@{text=(Entry-NodeText $row.node);target=$target;list=$lists[0];ink_bounds=$row.node.bounds;allocation=$allocation;viewport=$clip}
    }
    return [pscustomobject]@{rows=$ready}
}
function Recovery-Dialog([string]$Id,[string[]]$ExpectedFiles,[switch]$Empty,[string]$ExpectedVersion='') {
    $geometry=$null
    $tree=Entry-Wait {
        param($t)
        $windows=@($t.SubWindows|Where-Object title -ceq 'Open autosave file')
        if($windows.Count -gt 1){throw 'Recovery picker has multiple modal Controls identities.'}
        if(!$windows.Count -or !$windows[0].composition){return $false}
        $candidate=$windows[0];$mainHandle=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $dialogs=@($native|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Open autosave file' -and $_.Enabled -and $_.Owner -eq $mainHandle})
        $owners=@($native|Where-Object {$_.Handle -eq $mainHandle -and !$_.Enabled})
        if($dialogs.Count -ne 1 -or $owners.Count -ne 1){throw 'Recovery picker lost enabled owned modal/disabled same main window identity.'}
        if(@($native|Where-Object Class -ceq '#32770').Count){throw 'Recovery frontend incorrectly exposed a native filename or dirty-decision dialog.'}
        $clientBounds=$session.OwnedClientBounds($session.ValidateOwnedWindow($dialogs[0].Handle));$dpi=$session.OwnedWindowDpi($dialogs[0].Handle)
        $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
        $view=Recovery-View $candidate $nativeBounds
        if(!$view){return $false}
        foreach($caption in @('Files','Versions','Open','Cancel')) {
            $item=Entry-Caption $candidate $caption
            foreach($clip in @($candidate.bounds,$nativeBounds)+@($item.ancestors|ForEach-Object bounds)) {
                if(!(Entry-Visible $item.node ([pscustomobject]@{bounds=$clip}))){return $false}
            }
        }
        foreach($name in $ExpectedFiles){if(@($view.rows|Where-Object text -ceq $name).Count -ne 1){return $false}}
        if($Empty -and $view.rows.Count){throw 'Empty recovery catalog unexpectedly contains a candidate.'}
        if($ExpectedVersion) {
            $left=@($view.rows|Sort-Object {$_.list.bounds.x1})[0].list
            $files=@($view.rows|Where-Object {[object]::ReferenceEquals($_.list,$left)}|Sort-Object {$_.target.node.bounds.y1})
            if(($files.text -join "`n") -cne (@('Recovery owner.ass','Recovered notes','Recovery owner','Plain original','Frame original') -join "`n")){return $false}
            $versions=@($view.rows|Where-Object {![object]::ReferenceEquals($_.list,$left)}|Sort-Object {$_.target.node.bounds.y1})
            if($versions.Count -ne $script:recoveryInitialVersions.Count){return $false}
            for($i=0;$i -lt $versions.Count;$i++){if(!$versions[$i].text.EndsWith($script:recoveryInitialVersions[$i],[StringComparison]::Ordinal)){return $false}}
            if(!$versions[0].text.EndsWith($ExpectedVersion,[StringComparison]::Ordinal)){throw 'Newest recovery timestamp differs from the final committed periodic writer receipt.'}
        }
        return $true
    }
    $window=Entry-Window $tree 'Open autosave file';$mainHandle=$session.ValidateEntryWindow($tree.MainWindow.windowId)
    $dialog=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Text -ceq 'Open autosave file'})[0]
    $clientBounds=$session.OwnedClientBounds($session.ValidateOwnedWindow($dialog.Handle));$dpi=$session.OwnedWindowDpi($dialog.Handle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
    $view=Recovery-View $window $nativeBounds
    if(!$view){throw 'Recovery final Controls snapshot lost its verified row allocation.'}
    $open=Entry-Caption $window 'Open';$buttons=@($open.ancestors|Where-Object control -ceq 'Button')
    if($buttons.Count -ne 1 -or $null -eq $buttons[0].bounds){throw 'Recovery Open caption is not owned by one actual Button allocation.'}
    $pending=Grid-Observe ($Id+'-picker-pending')
    if($pending.state.document.loading -or $pending.state.grid.fold_commands.'subtitle/open/autosave'.enabled){throw 'Recovery picker must gate commands before starting any loader.'}
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-recovery-dialog.json')) -Encoding utf8NoBOM
    [ordered]@{id=$Id;window_id=$window.windowId;native_client=$nativeBounds;rows=@($view.rows|ForEach-Object text);owner=$mainHandle;hwnd=$dialog.Handle}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath ($Id+'-recovery-geometry.json')) -Encoding utf8NoBOM
    Entry-CaptureImage ($Id+'-recovery-modal') $tree -Title 'Open autosave file'
    $result.recovery_pickers+=@{id=$Id;process_id=$session.Process.Id;window_id=$window.windowId;hwnd=$dialog.Handle;owner=$mainHandle;loading=$false;geometry_ready=$true}
    return [pscustomobject]@{tree=$tree;window=$window;view=$view;pending=$pending}
}
function Recovery-Select($Dialog,[string]$Group,[string]$Filename,[string]$Kind,[string]$Id) {
    $groupRows=@($Dialog.view.rows|Where-Object text -ceq $Group)
    if($groupRows.Count -ne 1){throw 'Recovery selection cannot identify one actual file group.'}
    Entry-ClickTarget $groupRows[0].target
    $resolved=@{}
    $tree=Entry-Wait {
        param($t)
        $w=Entry-Window $t 'Open autosave file'
        $dialog=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Text -ceq 'Open autosave file'})
        if($dialog.Count -ne 1){throw 'Recovery selected file lost its native modal.'}
        $clientBounds=$session.OwnedClientBounds($session.ValidateOwnedWindow($dialog[0].Handle));$dpi=$session.OwnedWindowDpi($dialog[0].Handle)
        $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
        $view=Recovery-View $w $nativeBounds
        if(!$view){return $false}
        $matches=@($view.rows|Where-Object {$_.text.EndsWith($Filename,[StringComparison]::Ordinal)})
        if($matches.Count -ne 1){return $false}
        $resolved.choice=$matches[0]
        return $true
    }
    $window=Entry-Window $tree 'Open autosave file'
    if($window.windowId -cne $Dialog.window.windowId){throw 'Recovery file selection changed the owned picker identity.'}
    $choice=$resolved.choice.target
    $text=$resolved.choice.text
    if(($Kind -eq 'original' -and !$text.Contains('ORIGINAL BACKUP')) -or ($Kind -eq 'recovered' -and !$text.Contains('RECOVERED'))){throw 'Recovery selected version lost its localized source category.'}
    Entry-ClickTarget $choice
    $result.recovery_choices+=@{id=$Id;process_id=$session.Process.Id;window_id=$window.windowId;group=$Group;filename=$Filename;kind=$Kind;cancel=$false;actual_target_verified=$true}
    Entry-Click 'Open' 'Open autosave file'
}
function Recovery-Cancel($Dialog,[string]$Id) {
    $result.recovery_choices+=@{id=$Id;process_id=$session.Process.Id;window_id=$Dialog.window.windowId;cancel=$true;actual_target_verified=$true}
    Entry-Click 'Cancel' 'Open autosave file'
}
function Recovery-WaitAss([string]$Id,$Fixture,[string[]]$Order,[switch]$Clean) {
    $sample=Grid-Wait $Id {param($s)
        $s.document.path -ceq $Fixture.path -and !$s.document.loading -and !$s.document.draft -and
        $s.grid.fields.body.text -ceq $Fixture.events[0].Split(',',10)[9] -and $s.grid.fields.end.text -ceq $Fixture.events[0].Split(',',10)[2] -and
        ($s.grid.subtitle_recent.path -join "`n") -ceq ($Order -join "`n") -and
        @($s.grid.subtitle_recent|Where-Object {!$_.enabled}).Count -eq 0 -and $s.grid.fold_commands.'subtitle/open/autosave'.enabled
    }
    Recent-Content $sample $Fixture -Clean:$Clean;Recent-Store $sample $Order -Disk
    return $sample
}
function Recovery-InitialMru($Snapshot,[string]$Id) {
    $path=Join-Path $outputPath 'profile/user/mru.json';$present=Test-Path -LiteralPath $path
    if($present -ne $Snapshot.present){throw 'Empty recovery interaction changed persisted MRU file presence before the first real adoption.'}
    if($present -and [Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -cne $Snapshot.bytes){throw 'Empty recovery interaction changed preexisting persisted MRU bytes.'}
    [ordered]@{id=$Id;initial_present=$Snapshot.present;current_present=$present;bytes_preserved=$true}|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'recovery-initial-mru-preservation.jsonl') -Encoding utf8NoBOM
}
function Recovery-SourceBytes($Fixture,[string]$Expected) {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Fixture.path)) -cne $Expected){throw 'Recovery workflow modified original source bytes.'}
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.recovery_inputs=@();$result.recovery_pickers=@();$result.recovery_choices=@();$result.writer_receipts=@();$result.selected_copy_receipts=@();$result.text_options=@();$result.fps_choices=@();$result.backup_evidence=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    TextCharset-Config;$configuration=Entry-Config;$configuration.App.Auto.Save=$true;$configuration.App.Auto.'Save Every Seconds'=[long]1
    $configuration|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $owner=Recent-Fixture (Join-Path $outputPath 'Recovery owner.ass') 'recovery owner';$sourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($owner.path))
    $autoDirectory=Join-Path $outputPath 'profile/user/autosave';$backupDirectory=Join-Path $outputPath 'profile/user/autoback';$recoveredDirectory=Join-Path $outputPath 'profile/user/recovered'
    $null=New-Item -ItemType Directory -Force $autoDirectory,$backupDirectory,$recoveredDirectory
    $saved=Join-Path $outputPath 'Recovery accepted saved.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;task_attempt_budget=3;real_writers=@('BackupLoadedSubtitles','PeriodicAutosave');authored_candidates='older autosave, recovered-format ASS, TXT and MicroDVD original-copy fixtures; not crash writer execution';source_events=$owner.events;source_styles=$owner.styles;source_info=$owner.info;raw_groups='Recovery owner.ass autosaves; Recovery owner original'}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'recovery-literal-oracle.json') -Encoding utf8NoBOM
    $initialMruPath=Join-Path $outputPath 'profile/user/mru.json';$initialMruPresent=Test-Path -LiteralPath $initialMruPath
    $initialMru=[pscustomobject]@{present=$initialMruPresent;bytes=$(if($initialMruPresent){[Convert]::ToBase64String([IO.File]::ReadAllBytes($initialMruPath))}else{$null})}
    $null=Entry-Start 'recovery-first';$session.Resize(1920,1000)
    $null=Entry-Wait {param($t) $b=$t.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $empty=Grid-Wait 'recovery-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Recovery-Menu $empty 'recovery-empty';$dialog=Recovery-Dialog 'recovery-empty' @() -Empty
    Entry-Click 'Open' 'Open autosave file'
    $afterOpen=Entry-Tree;$afterWindow=Entry-Window $afterOpen 'Open autosave file'
    if($afterWindow.windowId -cne $dialog.window.windowId){throw 'Empty recovery Open changed or closed the owned modal after actual input.'}
    $emptyPending=Grid-Observe 'recovery-empty-open-noop';Recent-Preserve $emptyPending $empty;Recent-Store $emptyPending @()
    if($emptyPending.state.document.loading -or $emptyPending.state.grid.fold_commands.'subtitle/open/autosave'.enabled){throw 'Empty recovery Open started a loader or released the owned modal command gate.'}
    Recovery-InitialMru $initialMru 'empty-open'
    Recovery-Cancel $dialog 'recovery-empty'
    $kept=Grid-Wait 'recovery-empty-retained';Recent-Preserve $kept $empty;Recent-Store $kept @();Recent-NoPicker
    if($kept.state.document.loading -or !$kept.state.grid.fold_commands.'subtitle/open/autosave'.enabled){throw 'Empty recovery cancellation failed to retain the idle owner and release the modal command gate.'}
    Recovery-InitialMru $initialMru 'empty-cancel'
    Entry-Evidence $recoveryCases[0] $kept.tree -Image
    Entry-Picker $owner.path;$order=@($owner.path);$opened=Recovery-WaitAss 'recovery-owner' $owner $order -Clean
    Char-Backup 'recovery-real-original' $owner.path $sourceBytes;$original=Char-BackupPath $owner.path
    $result.writer_receipts+=@{kind='original';source_preserved=$true;content_verified=$true;relative_path=[IO.Path]::GetRelativePath($outputPath,$original)}
    $null=Structural-Select $opened @(1,2);Selection-Menu 'grid/selection/anchor'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'recovery-pin') 'body') 'Recovery unsaved café Ω😀'
    $dirty=Grid-Wait 'recovery-dirty' {param($s) $s.document.modified -and $s.document.active_row -eq 2 -and $s.grid.fields.body.text -ceq 'Recovery unsaved café Ω😀'};Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50'
    $pending=Grid-Wait 'recovery-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    $autoEvents=@($owner.events);foreach($row in @(1,2)){$parts=$autoEvents[$row].Split(',',10);$parts[9]='Recovery unsaved café Ω😀';$autoEvents[$row]=$parts -join ','}
    $autoWatch=[Diagnostics.Stopwatch]::StartNew();$written=$null
    do {
        Check-Process
        $candidates=@(Get-ChildItem -LiteralPath $autoDirectory -File|Where-Object Name -clike 'Recovery owner.ass.*.AUTOSAVE.ass'|Sort-Object LastWriteTimeUtc -Descending)
        foreach($candidate in $candidates) {
            $raw=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($candidate.FullName))
            $events=@($raw -split '\r?\n'|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
            $matches=($events -join "`n") -ceq ($autoEvents -join "`n")
            [ordered]@{elapsed_ms=$autoWatch.ElapsedMilliseconds;filename=$candidate.Name;rows=$events.Count;final_committed_events=$matches}|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'recovery-periodic-publication.jsonl') -Encoding utf8NoBOM
            if($matches){$written=$candidate.FullName;break}
        }
        if($written){break}
        Start-Sleep -Milliseconds 50
    }while($autoWatch.Elapsed.TotalSeconds -lt 15)
    if(!$written){throw 'Actual one-second periodic autosave did not publish the complete final committed source within fifteen seconds.'}
    $script:foldingStyles=$owner.styles;$script:foldingInfo=$owner.info;$script:foldingAttachments=$owner.attachments
    $null=Folding-Disk $written $autoEvents $owner.groups @(0,3) 'recovery-real-periodic'
    Recovery-SourceBytes $owner $sourceBytes;$afterAutosave=Grid-Wait 'recovery-after-autosave';Recent-Preserve $afterAutosave $pending
    $result.writer_receipts+=@{kind='periodic';source_preserved=$true;content_verified=$true;relative_path=[IO.Path]::GetRelativePath($outputPath,$written)}
    Entry-Evidence $recoveryCases[1] $afterAutosave.tree -Image
    $older=Join-Path $autoDirectory 'Recovery owner.ass.2001-02-03-04-05-06.AUTOSAVE.ass';Copy-Item -LiteralPath $owner.path -Destination $older
    $script:recoveryInitialVersions=@(Get-ChildItem -LiteralPath $autoDirectory -File|Where-Object Name -clike 'Recovery owner.ass.*.AUTOSAVE.ass'|Sort-Object Name -Descending|ForEach-Object Name)
    $script:recoveryInitialVersions|ConvertTo-Json|Set-Content (Join-Path $outputPath 'recovery-initial-version-oracle.json') -Encoding utf8NoBOM
    $recovered=Recent-Fixture (Join-Path $recoveredDirectory 'Recovered notes.2002-03-04-05-06-07.ass') 'recovered notes'
    $txtFixture=Txt-Fixture;$txtCopy=Join-Path $backupDirectory 'Plain original.ORIGINAL.TXT';Copy-Item -LiteralPath $txtFixture.path -Destination $txtCopy
    $microFixture=Micro-Fixture;$microCopy=Join-Path $backupDirectory 'Frame original.ORIGINAL.sub';Copy-Item -LiteralPath $microFixture.path -Destination $microCopy
    [IO.File]::SetLastWriteTime($original,[datetime]::new(1999,1,1));[IO.File]::SetLastWriteTime($txtCopy,[datetime]::new(1998,1,1));[IO.File]::SetLastWriteTime($microCopy,[datetime]::new(1997,1,1))
    $expectedFiles=@('Recovery owner.ass','Recovery owner','Recovered notes','Plain original','Frame original')
    $selectedCopyBytes=@(foreach($copy in @($older,$original,$recovered.path,$txtCopy,$microCopy)){[pscustomobject]@{path=$copy;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($copy))}})
    $configurationBefore=Visual-ConfigBytes
    Recovery-Menu $pending 'recovery-picker-cancel';$dialog=Recovery-Dialog 'recovery-picker-cancel' $expectedFiles -ExpectedVersion ([IO.Path]::GetFileName($written));TextCharset-Pending $dialog.pending $pending $order $false;Recovery-Cancel $dialog 'recovery-picker-cancel'
    $kept=Recent-WaitAdopt 'recovery-picker-kept' $owner.path $order;Recent-Preserve $kept $pending;Recent-NoPicker
    if((Visual-ConfigBytes) -cne $configurationBefore){throw 'Recovery picker cancellation changed full shared configuration.'}
    Entry-Evidence $recoveryCases[2] $kept.tree -Image
    Recovery-Menu $kept 'recovery-dirty-cancel';$dialog=Recovery-Dialog 'recovery-dirty-cancel' $expectedFiles;Recovery-Select $dialog 'Recovery owner.ass' ([IO.Path]::GetFileName($older)) 'autosave' 'recovery-dirty-cancel';Recent-Decision $pending 2 'recovery-dirty-decision-cancel'
    $kept=Recent-WaitAdopt 'recovery-dirty-kept' $owner.path $order;Recent-Preserve $kept $pending;Recent-Store $kept $order -Disk
    if((Visual-ConfigBytes) -cne $configurationBefore){throw 'Recovery dirty cancellation changed full shared configuration.'}
    Entry-Evidence $recoveryCases[3] $kept.tree -Image
    Recovery-Menu $kept 'recovery-older';$dialog=Recovery-Dialog 'recovery-older' $expectedFiles;Recovery-Select $dialog 'Recovery owner.ass' ([IO.Path]::GetFileName($older)) 'autosave' 'recovery-older';Recent-Decision $pending 7 'recovery-discard-accept'
    $olderFixture=$owner|Select-Object *;$olderFixture.path=$older;$order=@($older)+$order;$accepted=Recovery-WaitAss 'recovery-older-adopt' $olderFixture $order -Clean
    Recovery-SourceBytes $owner $sourceBytes;Entry-Evidence $recoveryCases[4] $accepted.tree -Image
    Recovery-Menu $accepted 'recovery-original';$dialog=Recovery-Dialog 'recovery-original' $expectedFiles;Recovery-Select $dialog 'Recovery owner' ([IO.Path]::GetFileName($original)) 'original' 'recovery-original'
    $originalFixture=$owner|Select-Object *;$originalFixture.path=$original;$order=@($original)+$order;$accepted=Recovery-WaitAss 'recovery-original-adopt' $originalFixture $order -Clean
    Recovery-Menu $accepted 'recovery-recovered';$dialog=Recovery-Dialog 'recovery-recovered' $expectedFiles;Recovery-Select $dialog 'Recovered notes' ([IO.Path]::GetFileName($recovered.path)) 'recovered' 'recovery-recovered'
    $order=@($recovered.path)+$order;$accepted=Recovery-WaitAss 'recovery-recovered-adopt' $recovered $order -Clean;Recovery-SourceBytes $owner $sourceBytes
    Entry-Evidence $recoveryCases[5] $accepted.tree -Image
    Recovery-Menu $accepted 'recovery-txt-cancel';$dialog=Recovery-Dialog 'recovery-txt-cancel' $expectedFiles;Recovery-Select $dialog 'Plain original' ([IO.Path]::GetFileName($txtCopy)) 'txt' 'recovery-txt-cancel'
    $options=Txt-Dialog ':' '#' 'recovery-txt-cancel';$result.text_options+=@{cancel=$true;process_id=$session.Process.Id;window_id=$options.window.windowId};Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'Cancel' 'Text import options'
    $kept=Recovery-WaitAss 'recovery-txt-cancel-kept' $recovered $order -Clean;Recent-Preserve $kept $accepted
    if((Visual-ConfigBytes) -cne $configurationBefore){throw 'Unaccepted recovered TXT options changed full shared configuration.'}
    Recovery-Menu $kept 'recovery-txt-accept';$dialog=Recovery-Dialog 'recovery-txt-accept' $expectedFiles;Recovery-Select $dialog 'Plain original' ([IO.Path]::GetFileName($txtCopy)) 'txt' 'recovery-txt-accept'
    $options=Txt-Dialog ':' '#' 'recovery-txt-accept';$result.text_options+=@{cancel=$false;process_id=$session.Process.Id;window_id=$options.window.windowId};Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'OK' 'Text import options'
    $order=@($txtCopy)+$order;$txt=Recent-WaitAdopt 'recovery-txt' $txtCopy $order -Clean;$txt=Grid-WaitDocumentBinding 'recovery-txt-bound' $txtCopy $txtFixture.primary.Count;Txt-Content $txt $txtCopy $txtFixture.primary -Adopted;Recent-Store $txt $order -Disk;Txt-Source $txtFixture
    Entry-Evidence $recoveryCases[6] $txt.tree -Image
    Recovery-Menu $txt 'recovery-sub-cancel';$dialog=Recovery-Dialog 'recovery-sub-cancel' $expectedFiles;Recovery-Select $dialog 'Frame original' ([IO.Path]::GetFileName($microCopy)) 'microdvd' 'recovery-sub-cancel'
    $fps=Micro-FpsDialog 'recovery-sub-cancel';$result.fps_choices+=@{cancel=$true;process_id=$session.Process.Id;window_id=$fps.window.windowId;index=$null};Entry-Click 'Cancel' 'FPS'
    $kept=Recent-WaitAdopt 'recovery-sub-cancel-kept' $txtCopy $order -Clean;Recent-Preserve $kept $txt
    Recovery-Menu $kept 'recovery-sub-accept';$dialog=Recovery-Dialog 'recovery-sub-accept' $expectedFiles;Recovery-Select $dialog 'Frame original' ([IO.Path]::GetFileName($microCopy)) 'microdvd' 'recovery-sub-accept'
    $fps=Micro-FpsDialog 'recovery-sub-accept';$result.fps_choices+=@{cancel=$false;process_id=$session.Process.Id;window_id=$fps.window.windowId;index=[long]3};Micro-Choose $fps 3
    $order=@($microCopy)+$order;$micro=Recent-WaitAdopt 'recovery-sub' $microCopy $order -Clean;$micro=Grid-WaitDocumentBinding 'recovery-sub-bound' $microCopy $microFixture.pal.Count;Micro-Content $micro $microCopy $microFixture.pal -Adopted;$micro=Micro-RawTimes $micro $microFixture.pal_raw 'recovery-sub';Recent-Store $micro $order -Disk;Micro-Source $microFixture
    Entry-Evidence $recoveryCases[7] $micro.tree -Image
    Entry-Picker $saved -SaveAs -Cancel;$kept=Recent-WaitAdopt 'recovery-save-cancel' $microCopy $order -Clean;Recent-Preserve $kept $micro
    if(Test-Path -LiteralPath $saved){throw 'Cancelled recovery conversion created output.'}
    Entry-Picker $saved -SaveAs;$order=@($saved)+$order;$converted=Recent-WaitAdopt 'recovery-saved' $saved $order -Clean;Ttxt-Disk $saved $microFixture.pal 'recovery-converted'
    $null=Recent-Popup $order ([Array]::IndexOf($order,$older));$order=@($older)+@($order|Where-Object {$_ -cne $older});$again=Recovery-WaitAss 'recovery-recent-older' $olderFixture $order -Clean
    $null=Recent-Popup $order ([Array]::IndexOf($order,$saved));$order=@($saved)+@($order|Where-Object {$_ -cne $saved});$again=Recent-WaitAdopt 'recovery-recent-saved' $saved $order -Clean
    $again=Grid-WaitDocumentBinding 'recovery-recent-bound' $saved $microFixture.pal.Count;Micro-Content $again $saved $microFixture.pal -Adopted
    Entry-Stop;$script:gridIdentity=$null;Txt-Config '=' '!!' $true
    $null=Entry-Start 'recovery-restart';$empty=Grid-Wait 'recovery-restart-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id};Recent-Store $empty $order -Disk
    $null=Recent-Popup $order 0;$reopened=Recent-WaitAdopt 'recovery-restart-adopt' $saved $order -Clean;$reopened=Grid-WaitDocumentBinding 'recovery-restart-bound' $saved $microFixture.pal.Count;Micro-Content $reopened $saved $microFixture.pal -Adopted;Ttxt-Disk $saved $microFixture.pal 'recovery-restart-disk'
    Recovery-SourceBytes $owner $sourceBytes;Txt-Source $txtFixture;Micro-Source $microFixture;Txt-Config '=' '!!' $true
    foreach($copy in $selectedCopyBytes) {
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($copy.path)) -cne $copy.bytes){throw 'Recovery adoption, conversion or restart changed a consumed recovery copy byte.'}
        $result.selected_copy_receipts+=@{relative_path=[IO.Path]::GetRelativePath($outputPath,$copy.path);bytes_preserved=$true}
    }
    Entry-Evidence $recoveryCases[8] $reopened.tree -Image;Entry-Stop
}
