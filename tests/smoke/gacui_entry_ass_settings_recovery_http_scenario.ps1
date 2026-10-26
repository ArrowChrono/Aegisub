$script:assSettingsRecoveryCases=@(
    'EntrySettingsOnlyPreservesCleanOwnerAndOriginalCopy',
    'EntrySettingsPeriodicWriterPreservesCommittedAssAndPendingDraft',
    'EntrySettingsRecoveryPickerAndDirtyCancelPreserveOwner',
    'EntrySettingsRecoveryAdoptsActualCopyAndReexecutesTypedExport',
    'EntrySettingsEveryChangeWritesChosenTargetAndPreservesSourceCopies',
    'EntrySettingsRecoverySameProfileRestartContinuesEditing'
)
function Assert-AssSettingsRecoveryReport($Report,[string]$Directory,[string]$Mode='recovery') {
    $cases=@($assSettingsRecoveryCases)
    if($Mode -ceq 'recovery-composition'){$cases=@($cases[0..3])+@('EntrySettingsRecoveredNumericHistoryPreservesExportMetadata')+@($cases[4..5])}
    if($Report.status -cne 'passed' -or $Report.scenario -cne ('real-entry-endpoint-'+$Mode) -or
       $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or $Report.failures -isnot [array] -or $Report.failures.Count -or
       ($Report.assertions -join ',') -cne ($cases -join ',') -or $Report.launches.Count -ne 2 -or
       ($Report.launches.phase -join ',') -cne 'settings-recovery,settings-recovery-restart' -or
       $Report.business_elapsed_ms -isnot [long] -or $Report.business_elapsed_ms -ge 300000 -or
       $Report.cleanup_elapsed_ms -isnot [long] -or $Report.cleanup_elapsed_ms -ge 20000){throw 'Settings recovery lacks its exact successful matrix and bounded two lifetimes.'}
    $closes=@(Get-Content (Join-Path $Directory 'block-move-owned-close.jsonl')|ForEach-Object {ConvertFrom-Json $_})
    if($closes.Count -ne 2 -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2){throw 'Settings recovery requires two distinct normal process lifetimes.'}
    for($i=0;$i -lt 2;$i++) {
        $close=$closes[$i];$launch=$Report.launches[$i]
        if($close.process_id -ne $launch.process_id -or $close.phase -cne $launch.phase -or $close.hwnd -le 0 -or !$close.window_id -or
           $close.normal_exit -isnot [bool] -or !$close.normal_exit -or $close.disposed -isnot [bool] -or !$close.disposed -or $close.exit_code -ne 0 -or $launch.exit_code -ne 0){throw 'Settings recovery normal close lacks mapped window/process ownership.'}
    }
    if($Report.recovery_inputs -isnot [array] -or $Report.recovery_inputs.Count -ne 3 -or $Report.recovery_pickers -isnot [array] -or $Report.recovery_pickers.Count -ne 3 -or
       $Report.recovery_choices -isnot [array] -or $Report.recovery_choices.Count -ne 3 -or ($Report.recovery_choices.id -join ',') -cne 'settings-picker-cancel,settings-dirty-cancel,settings-copy-accept'){throw 'Settings recovery lacks its exact picker/cancellation/confirmation inventory.'}
    for($i=0;$i -lt 3;$i++) {
        $picker=$Report.recovery_pickers[$i];$input=$Report.recovery_inputs[$i];$choice=$Report.recovery_choices[$i]
        if($picker.process_id -ne $Report.launches[0].process_id -or $input.process_id -ne $picker.process_id -or $choice.process_id -ne $picker.process_id -or
           $picker.geometry_ready -isnot [bool] -or !$picker.geometry_ready -or $picker.hwnd -le 0 -or $picker.owner -le 0 -or $picker.hwnd -eq $picker.owner -or
           $picker.loading -isnot [bool] -or $picker.loading -or $choice.window_id -cne $picker.window_id -or $choice.actual_target_verified -isnot [bool] -or !$choice.actual_target_verified -or
           $choice.cancel -isnot [bool] -or $choice.cancel -ne ($i -eq 0)){throw 'Recovery picker lost actual geometry, owner, or cancel/confirm identity.'}
    }
    $writer=Get-Content (Join-Path $Directory 'recovery-periodic-writer.json') -Raw|ConvertFrom-Json
    if($Report.recovery_choices[1].filename -cne [IO.Path]::GetFileName($writer.path) -or $Report.recovery_choices[2].filename -cne [IO.Path]::GetFileName($writer.path) -or
       $writer.full_bytes_verified -isnot [bool] -or !$writer.full_bytes_verified -or $writer.target_committed_revision -ne $writer.confirmed_committed_revision){throw 'Picker did not select the fully verified target-revision writer copy.'}
    foreach($id in $cases){if(!(Test-Path -LiteralPath (Join-Path $Directory ($id+'.json')))){throw ('Missing recovery case evidence: '+$id)}}
    foreach($id in 'recovery-initial','recovery-adopted-execute','recovery-restart-execute') {
        $job=Get-Content (Join-Path $Directory ($id+'-job.json')) -Raw|ConvertFrom-Json
        $gate=Get-Content (Join-Path $Directory ($id+'-gate.json')) -Raw|ConvertFrom-Json
        $process=$Report.launches[$(if($id -ceq 'recovery-restart-execute'){1}else{0})].process_id
        if($job.id -cne $id -or $job.process_id -ne $process -or !$job.dialog_id -or $job.actual_dialog_id -cne $job.dialog_id -or
           $job.actual_outcome -cne 'exported' -or $job.busy_true_observed -isnot [bool] -or !$job.busy_true_observed -or
           $job.busy_at_completion -isnot [bool] -or $job.busy_at_completion -or $job.owner_matches -isnot [bool] -or !$job.owner_matches -or
           $gate.id -cne $id -or $gate.released -isnot [bool] -or !$gate.released -or $gate.busy_snapshot_sequence -ne $job.busy_snapshot_sequence){throw 'Settings recovery Export lacks actual job/gate/owner association.'}
    }
    $uia=Get-Content (Join-Path $Directory 'uia-client-process.json') -Raw|ConvertFrom-Json
    foreach($record in @($Report.uia_client,$uia)) {
        if($null -eq $record -or $record.requests -isnot [long] -or $record.requests -ne 2 -or $record.normal_exit -isnot [bool] -or !$record.normal_exit -or
           $record.aborted -isnot [bool] -or $record.aborted -or $record.timed_out -isnot [bool] -or $record.timed_out -or
           $record.output_drained -isnot [bool] -or !$record.output_drained -or $record.exit_code -ne 0){throw 'Settings recovery lacks a normal two-request native prompt UIA lifecycle.'}
    }
    $proof=Get-Content (Join-Path $Directory 'settings-recovery-lifetimes.json') -Raw|ConvertFrom-Json
    foreach($key in 'source_unchanged','original_copy_unchanged','periodic_copy_unchanged','full_saved_bytes_verified','full_config_verified','full_hotkeys_verified') {
        if($proof.$key -isnot [bool] -or !$proof.$key){throw ('Settings recovery missing '+$key)}
    }
    if($proof.reseeded -isnot [bool] -or $proof.reseeded -or $proof.crash_writer_executed -isnot [bool] -or $proof.crash_writer_executed){throw 'Settings recovery claims unsupported reseed or crash writer.'}
}
function SettingsRecovery-Bytes([string]$Path) {return [Convert]::ToBase64String([IO.File]::ReadAllBytes($Path))}
function SettingsRecovery-Copies {
    $inventory=@{}
    foreach($category in 'autosave','autoback') {
        $directory=Join-Path $outputPath ('profile/user/'+$category)
        foreach($file in @(Get-ChildItem -LiteralPath $directory -File)){$inventory[$category+'/'+$file.Name]=SettingsRecovery-Bytes $file.FullName}
    }
    return ,$inventory
}
function SettingsRecovery-Preserve($After,$Before,[string]$Id) {
    AssSettings-Preserve $After $Before $Id
    $left=ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 35) -AsHashtable -Depth 35
    $right=ConvertFrom-Json ($After.state.ass|ConvertTo-Json -Depth 35) -AsHashtable -Depth 35
    $documentBefore=ConvertFrom-Json ($Before.state.document|ConvertTo-Json -Depth 20) -AsHashtable -Depth 20
    $documentAfter=ConvertFrom-Json ($After.state.document|ConvertTo-Json -Depth 20) -AsHashtable -Depth 20
    if((Config-Diff $documentBefore $documentAfter).Count -or (Config-Diff $left $right).Count -or $After.state.document.path -cne $Before.state.document.path -or
       ($After.state.grid.subtitle_recent.path -join "`n") -cne ($Before.state.grid.subtitle_recent.path -join "`n")){throw ('Recovery changed complete ASS, path or live MRU: '+$Id)}
}
function SettingsRecovery-PublicationState($After,$Before,[string]$Target,[string]$Id) {
    if($Before.state.document.modified -isnot [bool] -or $After.state.document.modified -isnot [bool] -or $After.state.document.modified -or
       $Before.state.document.draft -isnot [bool] -or $Before.state.document.draft -or $After.state.document.draft -isnot [bool] -or $After.state.document.draft -or
       $Before.state.document.path -cne $Target -or $After.state.document.path -cne $Target -or $After.state.grid.instance -cne $Before.state.grid.instance -or
       $After.state.document.active_row -ne $Before.state.document.active_row){throw 'Automatic publication changed target, grid owner, active row or draft state.'}
    if($Before.state.document.modified){Block-SaveState $After $Before $Id}
    else {SettingsRecovery-Preserve $After $Before $Id}
    [ordered]@{id=$Id;target=[IO.Path]::GetRelativePath($outputPath,$Target);before_sequence=$Before.state.sequence;after_sequence=$After.state.sequence;first_observation_already_saved=(!$Before.state.document.modified);source_id=$After.state.inline_thesaurus.document_source_id;before_document=$Before.state.document;after_document=$After.state.document;before_ass=$Before.state.ass;after_ass=$After.state.ass}|ConvertTo-Json -Depth 35|Set-Content (Join-Path $outputPath ($Id+'-publication-state.json')) -Encoding utf8NoBOM
}
function SettingsRecovery-AutomaticFile([string]$Directory,[string]$Pattern,$Events,$Before,[string]$Id) {
    $started=$watch.ElapsedMilliseconds;$written=$null;$seen=@{}
    do {
        $live=Grid-Observe ($Id+'-live')
        if($live.state.document.committed_revision -ne $Before.state.document.committed_revision){throw 'Automatic writer wait crossed an unexpected committed revision.'}
        $files=@(Get-ChildItem -LiteralPath $Directory -File|Where-Object Name -clike $Pattern|Sort-Object LastWriteTimeUtc,Name -Descending)
        foreach($file in $files) {
            $bytes=[IO.File]::ReadAllBytes($file.FullName);$encoded=[Convert]::ToBase64String($bytes)
            $lines=[Text.UTF8Encoding]::new($false,$true).GetString($bytes) -split '\r?\n'
            $actual=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'})
            $matches=($actual -join "`n") -ceq ($Events -join "`n")
            if(!$seen.ContainsKey($file.Name) -or $seen[$file.Name] -cne $encoded) {
                $seen[$file.Name]=$encoded
                $ordinal=$seen.Count.ToString('D3')+'-'+$watch.ElapsedMilliseconds
                $receipt=Join-Path $outputPath ($Id+'-observed-'+$ordinal+'.ass');[IO.File]::WriteAllBytes($receipt,$bytes)
                [ordered]@{sequence=$live.state.sequence;elapsed_ms=$watch.ElapsedMilliseconds;target_committed_revision=$Before.state.document.committed_revision;file=$file.Name;bytes=$bytes.Length;final_committed_events=$matches;snapshot=[IO.Path]::GetRelativePath($outputPath,$receipt)}|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath ($Id+'-inventory.jsonl')) -Encoding utf8NoBOM
            }
            if($matches -and !$written){$written=$file.FullName}
        }
        if($written){break}
        Start-Sleep -Milliseconds 40
    } while($watch.ElapsedMilliseconds-$started -lt 15000)
    if(!$written){throw ('Automatic writer did not publish the target committed content within fifteen seconds: '+$Id)}
    $null=EndpointBatch-SavedFile $written $Events $Id $true
    $final=Grid-Observe ($Id+'-confirmed')
    if($final.state.document.committed_revision -ne $Before.state.document.committed_revision){throw 'Automatic writer receipt belongs to a superseded revision.'}
    [ordered]@{id=$Id;target_committed_revision=$Before.state.document.committed_revision;confirmed_committed_revision=$final.state.document.committed_revision;source_id=$final.state.inline_thesaurus.document_source_id;path=[IO.Path]::GetRelativePath($outputPath,$written);full_bytes_verified=$true;candidate_count=$files.Count}|ConvertTo-Json|Set-Content (Join-Path $outputPath ($Id+'-writer.json')) -Encoding utf8NoBOM
    return $written
}
function Entry-Scenario {
    if($EndpointBatch -cnotin @('recovery','recovery-composition') -or $workerTimeout -ne 300 -or $supervisorTimeout -ne 325){throw 'Settings recovery requires its fixed 300-second business and 20-second cleanup budget.'}
    $cases=@($assSettingsRecoveryCases);if($EndpointBatch -ceq 'recovery-composition'){$cases=@($cases[0..3])+@('EntrySettingsRecoveredNumericHistoryPreservesExportMetadata')+@($cases[4..5])}
    [ordered]@{business_seconds=300;cleanup_seconds=20;supervisor_seconds=325;attempts=1;automatic_retry=$false;case_ids=$cases;settings_only_policy='unchanged';crash_writer_executed=$false}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'settings-recovery-plan.json') -Encoding utf8NoBOM
    $composition=$EndpointBatch -ceq 'recovery-composition'
    $result.commands=@();$result.recovery_inputs=@();$result.recovery_pickers=@();$result.recovery_choices=@()
    $script:calltipSizes=@{};$script:thesaurusInteraction=0
    $seed=AssSettings-Seed (Block-Seed);$seed.App.Auto.Save=$true;$seed.App.Auto.'Save Every Seconds'=1;$seed.App.Auto.Backup=$true;$seed.App.Auto.'Save on Every Change'=$false
    $seed.Path.Auto.Save='?user/autosave';$seed.Path.Auto.Backup='?user/autoback'
    $seed|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $accepted=ConvertFrom-Json ($seed|ConvertTo-Json -Depth 100) -AsHashtable -Depth 100;$hotkeys=Block-HotkeyRows
    $fixture=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/numeric-step.ass.in'));$lines=$fixture -split '\r?\n'
    $events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});$original=@($events)
    $script:gridStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:blockInfo=@(($fixture -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -cmatch '^[^\[;\s][^:]*:'})
    $script:blockStyleFormat=@($lines|Where-Object {$_ -cmatch '^Format: Name'})[0];$script:blockEventFormat=@($lines|Where-Object {$_ -cmatch '^Format: Layer'})[0]
    $script:gridInput=Join-Path $outputPath 'settings-recovery Ω.ass';[IO.File]::WriteAllText($gridInput,$fixture);$script:gridInputBytes=SettingsRecovery-Bytes $gridInput
    $auto=Join-Path $outputPath 'profile/user/autosave';$backup=Join-Path $outputPath 'profile/user/autoback/settings-recovery Ω.ORIGINAL.ass'
    $null=New-Item -ItemType Directory -Force $auto
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$gridInput)
    $null=Entry-Start 'settings-recovery' -ReadyTitle 'AegisubGac | settings-recovery Ω.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $at=Grid-WaitDocumentBinding 'recovery-initial' $gridInput 10;$at=Thesaurus-WaitState 'en_US' 'Ready'
    $script:gridIdentity=@{instance=$at.state.grid.instance;hwnd=$at.state.hwnd;window=$at.state.window_id};Grid-Content $at $events 0 @(0)
    if($at.state.document.modified -or $at.state.document.can_undo -or $at.state.document.draft -or (SettingsRecovery-Bytes $backup) -cne $gridInputBytes){throw 'Recovery did not start with a pristine owner and its actual original-byte backup.'}
    $before=$at;$expected=AssSettings-ExpectedMap $before;$at=AssSettings-Open $at;AssSettings-Readback $at -Defaults;$at=AssSettings-Configure $at
    $export=Join-Path $outputPath 'recovery-initial-export.ass';AssSettings-Picker $at $export 'recovery-initial'
    $at=AssSettings-Wait 'recovery-settings-accepted' {param($s) !$s.ass_settings_export.open -and $s.ass_settings_export.outcome -ceq 'exported'} -Job
    AssSettings-JobReceipt $at 'exported';AssSettings-Preserve $at $before 'recovery-settings-only';AssSettings-AssertMap $at $expected 'recovery-settings-only';AssSettings-ExportFile $export $events 'recovery-initial'
    $settingsOnlyStart=$watch.ElapsedMilliseconds
    do {$at=Grid-Observe 'recovery-settings-only-observe';AssSettings-Preserve $at $before 'recovery-settings-only-observe';Start-Sleep -Milliseconds 40}while($watch.ElapsedMilliseconds-$settingsOnlyStart -lt 1100)
    if(@(Get-ChildItem -LiteralPath $auto -File).Count -or (SettingsRecovery-Bytes $gridInput) -cne $gridInputBytes -or (SettingsRecovery-Bytes $backup) -cne $gridInputBytes){throw 'Settings-only acceptance unexpectedly wrote source, original copy or periodic copy.'}
    [ordered]@{observed_ms=$watch.ElapsedMilliseconds-$settingsOnlyStart;modified=$at.state.document.modified;can_undo=$at.state.document.can_undo;save_enabled=$null;save_enabled_observation='not exposed by workflow snapshot';periodic_candidates=0;policy_changed=$false}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'settings-only-observed.json') -Encoding utf8NoBOM
    Entry-Evidence $assSettingsRecoveryCases[0] $at.tree -Image
    $at=Block-Row $at 1;Entry-Key 'Shift+Up';$at=Grid-Wait 'recovery-multi-selection' {param($s) $s.document.active_row -eq 0 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    foreach($row in 0,1){Block-SetBody $events $row 'Recovery committed café Ω😀'}
    Entry-TypeTarget (Grid-Field $at 'body') 'Recovery committed café Ω😀'
    $dirty=Grid-Wait 'recovery-content-committed' {param($s) ($s.ass.events -join "`n") -ceq ($events -join "`n") -and $s.document.modified}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:03.87'
    $pending=Grid-Wait 'recovery-pending-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.87'}
    $periodicRevision=$pending.state.document.committed_revision
    $written=SettingsRecovery-AutomaticFile $auto 'settings-recovery Ω.ass.*.AUTOSAVE.ass' $events $pending 'recovery-periodic'
    $copyBytes=SettingsRecovery-Bytes $written;$after=Grid-Observe 'recovery-after-periodic';SettingsRecovery-Preserve $after $pending 'recovery-after-periodic'
    Ui-Policies $false $false;$accepted.App.Auto.Save=$false
    $after=Grid-Observe 'recovery-periodic-disabled';SettingsRecovery-Preserve $after $pending 'recovery-periodic-disabled'
    if((Config-Diff $accepted (Calltip-Config)).Count){throw 'Disabling periodic scheduling changed unrelated complete profile configuration.'}
    [ordered]@{sequence=$after.state.sequence;source_id=$after.state.inline_thesaurus.document_source_id;target_committed_revision=$periodicRevision;current_committed_revision=$after.state.document.committed_revision;periodic_enabled=(Calltip-Config).App.Auto.Save;every_change_enabled=(Calltip-Config).App.Auto.'Save on Every Change';pending_preserved=$after.state.document.draft;full_config_verified=$true}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'settings-periodic-disabled.json') -Encoding utf8NoBOM
    Entry-Evidence $assSettingsRecoveryCases[1] $after.tree -Image
    $configBytes=SettingsRecovery-Bytes (Join-Path $outputPath 'profile/user/config.json');$mruPath=Join-Path $outputPath 'profile/user/mru.json';$mruBytes=SettingsRecovery-Bytes $mruPath
    Recovery-Menu $after 'settings-picker-cancel';$dialog=Recovery-Dialog 'settings-picker-cancel' @('settings-recovery Ω.ass','settings-recovery Ω');Recovery-Cancel $dialog 'settings-picker-cancel'
    $kept=Grid-Wait 'settings-picker-kept' {param($s) $s.grid.fold_commands.'subtitle/open/autosave'.enabled};SettingsRecovery-Preserve $kept $pending 'settings-picker-kept'
    Recovery-Menu $kept 'settings-dirty-cancel';$dialog=Recovery-Dialog 'settings-dirty-cancel' @('settings-recovery Ω.ass','settings-recovery Ω');Recovery-Select $dialog 'settings-recovery Ω.ass' ([IO.Path]::GetFileName($written)) 'autosave' 'settings-dirty-cancel';Recent-Decision $pending 2 'settings-dirty-cancel'
    $kept=Grid-Wait 'settings-dirty-kept' {param($s) $s.grid.fold_commands.'subtitle/open/autosave'.enabled};SettingsRecovery-Preserve $kept $pending 'settings-dirty-kept'
    if((SettingsRecovery-Bytes $mruPath) -cne $mruBytes -or (SettingsRecovery-Bytes (Join-Path $outputPath 'profile/user/config.json')) -cne $configBytes){throw 'Recovery cancellations changed persisted MRU or profile.'}
    Entry-TypeTarget (Grid-Field $kept 'end') '0:00:03.00'
    $kept=Grid-Wait 'settings-original-draft-cleared' {param($s) !$s.document.draft}
    $undone=Numeric-History $kept 'Ctrl+Z' $original $false $false $true
    AssSettings-AssertMap $undone $expected 'settings-old-owner-undo'
    $redone=Numeric-History $undone 'Ctrl+Y' $events $true $true $false
    AssSettings-AssertMap $redone $expected 'settings-old-owner-redo'
    Entry-TypeTarget (Grid-Field $redone 'end') '0:00:03.87'
    $pending=Grid-Wait 'settings-original-draft-restored' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.87'}
    $null=EndpointBatch-SavedFile $written $events 'recovery-selected-original-publication-after-history' $true
    if((SettingsRecovery-Bytes $written) -cne $copyBytes){throw 'Selected original periodic publication changed during history checks.'}
    $kept=Grid-Observe 'settings-after-history-copy';SettingsRecovery-Preserve $kept $pending 'settings-after-history-copy'
    [ordered]@{selected_writer_target_committed_revision=$periodicRevision;current_committed_revision=$kept.state.document.committed_revision;new_writer_claimed=$false;undo_sequence=$undone.state.sequence;redo_sequence=$redone.state.sequence;undo_events=$undone.state.ass.events;redo_events=$redone.state.ass.events;source_id=$kept.state.inline_thesaurus.document_source_id;draft_restored=$kept.state.document.draft}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'settings-old-owner-history.json') -Encoding utf8NoBOM
    Entry-Evidence $assSettingsRecoveryCases[2] $kept.tree -Image
    Recovery-Menu $kept 'settings-copy-accept';$dialog=Recovery-Dialog 'settings-copy-accept' @('settings-recovery Ω.ass','settings-recovery Ω');Recovery-Select $dialog 'settings-recovery Ω.ass' ([IO.Path]::GetFileName($written)) 'autosave' 'settings-copy-accept';Recent-Decision $pending 7 'settings-copy-discard'
    $restored=Grid-WaitDocumentBinding 'settings-copy-adopted' $written 10;Grid-Content $restored $events 0 @(0)
    if($restored.state.inline_thesaurus.document_source_id -ceq $pending.state.inline_thesaurus.document_source_id -or $restored.state.document.modified -or $restored.state.document.can_undo -or $restored.state.document.can_redo -or $restored.state.document.draft){throw 'Recovery did not publish a new clean owner with fresh history and drafts.'}
    $priorAss=ConvertFrom-Json ($pending.state.ass|ConvertTo-Json -Depth 35) -AsHashtable -Depth 35
    $restoredAss=ConvertFrom-Json ($restored.state.ass|ConvertTo-Json -Depth 35) -AsHashtable -Depth 35
    $priorAss.Remove('row_ids');$restoredAss.Remove('row_ids')
    if((Config-Diff $priorAss $restoredAss).Count){throw 'Recovery changed complete committed content or metadata beyond fresh row identity.'}
    $restored=AssSettings-AfterRestart $restored 'recovery-adopted';Entry-Evidence $assSettingsRecoveryCases[3] $restored.tree -Image
    if($composition) {
        $prior=@($events);$next=Numeric-Expected $events @(0) 'margin_left' 13 @(13,-23,34)
        $restored=Numeric-Step $restored 'margin_left' 'up' $next -Mouse
        AssSettings-AssertMap $restored $expected 'recovery-composed-step'
        $restored=Numeric-History $restored 'Ctrl+Z' $prior $false $false $true
        AssSettings-AssertMap $restored $expected 'recovery-composed-undo'
        $restored=Numeric-History $restored 'Ctrl+Y' $next $true $true $false
        AssSettings-AssertMap $restored $expected 'recovery-composed-redo';$events=@($next)
        Entry-Evidence 'EntrySettingsRecoveredNumericHistoryPreservesExportMetadata' $restored.tree -Image
    }
    $savedPath=Join-Path $outputPath 'recovered-working Ω😀.ass';$beforeSave=$restored;Entry-Picker $savedPath -SaveAs
    $saved=Grid-Wait 'recovery-save-as' {param($s) $s.document.path -ceq $savedPath -and !$s.document.modified};Grid-Content $saved $events 0 @(0);Block-SaveState $saved $beforeSave 'recovery-save-as';$null=EndpointBatch-SavedFile $savedPath $events 'recovery-save-as' $true
    Ui-Policies $true $false;$accepted.App.Auto.'Save on Every Change'=$true
    if((Config-Diff $accepted (Calltip-Config)).Count){throw 'Every-change preference modified unrelated full configuration.'}
    $copiesBefore=SettingsRecovery-Copies
    $copiesBefore|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'settings-before-everychange-copy-inventory.json') -Encoding utf8NoBOM
    $at=Grid-Observe 'recovery-everychange-before';Block-SetBody $events 0 'Every-change committed Ω😀'
    Entry-TypeTarget (Grid-Field $at 'body') 'Every-change committed Ω😀'
    $changed=Grid-Wait 'recovery-everychange-content' {param($s) ($s.ass.events -join "`n") -ceq ($events -join "`n")}
    Numeric-Content $changed $events $at
    $null=SettingsRecovery-AutomaticFile $outputPath 'recovered-working Ω😀.ass' $events $changed 'recovery-everychange'
    $saved=Grid-Wait 'recovery-everychange-saved' {param($s) !$s.document.modified -and $s.document.can_undo -and !$s.document.draft};Grid-Content $saved $events 0 @(0);SettingsRecovery-PublicationState $saved $changed $savedPath 'recovery-everychange'
    if((SettingsRecovery-Bytes $gridInput) -cne $gridInputBytes -or (SettingsRecovery-Bytes $backup) -cne $gridInputBytes -or (SettingsRecovery-Bytes $written) -cne $copyBytes){throw 'Every-change overwrote the original source or recovery evidence instead of its chosen current target.'}
    $copiesAfter=SettingsRecovery-Copies
    if((Config-Diff $copiesBefore $copiesAfter).Count){throw 'Every-change unexpectedly created or changed an autosave/original-copy catalog file.'}
    Entry-Evidence $assSettingsRecoveryCases[4] $saved.tree -Image;Block-Stop;Block-HotkeyMap $hotkeys
    if((Config-Diff $accepted (Calltip-Config)).Count){throw 'Normal close did not persist the accepted complete profile.'}
    $script:gridIdentity=$null;$arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath)
    $null=Entry-Start 'settings-recovery-restart' -ReadyTitle 'AegisubGac | recovered-working Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $at=Grid-WaitDocumentBinding 'settings-restart' $savedPath 10;$at=Thesaurus-WaitState 'en_US' 'Ready';$script:gridIdentity=@{instance=$at.state.grid.instance;hwnd=$at.state.hwnd;window=$at.state.window_id};Grid-Content $at $events 0 @(0)
    if($at.state.document.modified -or $at.state.document.can_undo -or $at.state.document.can_redo -or $at.state.document.draft -or (Config-Diff $accepted (Calltip-Config)).Count){throw 'Same-profile restart retained stale history/drafts or lost accepted settings.'}
    $at=AssSettings-AfterRestart $at 'recovery-restart';$left=if($composition){14}else{13};$next=Numeric-Expected $events @(0) 'margin_left' $left @($left,-23,34)
    $at=Numeric-Step $at 'margin_left' 'up' $next -Mouse;$events=@($next)
    $null=SettingsRecovery-AutomaticFile $outputPath 'recovered-working Ω😀.ass' $events $at 'recovery-restart-everychange'
    $saved=Grid-Wait 'recovery-restart-saved' {param($s) !$s.document.modified -and $s.document.can_undo};Grid-Content $saved $events 0 @(0);SettingsRecovery-PublicationState $saved $at $savedPath 'recovery-restart-everychange'
    Block-Stop;Block-HotkeyMap $hotkeys
    if((Config-Diff $accepted (Calltip-Config)).Count){throw 'Final normal close changed unrelated complete profile configuration.'}
    $proof=[ordered]@{source_unchanged=((SettingsRecovery-Bytes $gridInput) -ceq $gridInputBytes);original_copy_unchanged=((SettingsRecovery-Bytes $backup) -ceq $gridInputBytes);periodic_copy_unchanged=((SettingsRecovery-Bytes $written) -ceq $copyBytes);full_saved_bytes_verified=$true;full_config_verified=$true;full_hotkeys_verified=$true;reseeded=$false;crash_writer_executed=$false;launches=$result.launches}
    $proof|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'settings-recovery-lifetimes.json') -Encoding utf8NoBOM
    foreach($key in 'source_unchanged','original_copy_unchanged','periodic_copy_unchanged'){if(!$proof[$key]){throw ('Final preservation failed: '+$key)}}
    $result.uia_client=Stop-IsolatedDesktopUia
    if($result.uia_client.requests -ne 2 -or !$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0){throw 'Recovery native prompt UIA client did not finish its exact two requests normally.'}
    Entry-Evidence $assSettingsRecoveryCases[5] $saved.tree
}
