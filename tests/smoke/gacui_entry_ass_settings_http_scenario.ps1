$script:assSettingsFilter='ASS settings Ω'
$script:assSettingsKey='ASS settings #CE#A9'
$script:assSettingsText='值Ω😀:|#,tail  '
$script:assSettingsPayload='assText:#E5#80#BC#CE#A9#F0#9F#98#80#3A#7C#23#2Ctail#20#20|assInteger:42|assDecimal:0.3|assEnabled:1|assFail:0|assCancel:0'
$script:assSettingsSuffix='|ass-settings:值Ω😀:|#,tail  :42:0.3:true'

function AssSettings-Seed($Seed) {
    if($workerTimeout -ne 300){throw 'ASS settings requires the declared non-resetting 300-second scenario deadline.'}
    [ordered]@{worker_seconds=300;cleanup_seconds=20;uses_original_watch=$true;busy_accessor='ExportDialog::IsBusy';gate_seconds=15;extra_native_input=0;native_diagnostics=0;cdb=0}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'ass-settings-deadline-contract.json') -Encoding utf8NoBOM
    $directory=Join-Path $outputPath 'profile/user/automation/ass-settings'
    New-Item -ItemType Directory -Force $directory | Out-Null
    New-Item -ItemType Directory -Force (Join-Path $outputPath 'profile/user/artifacts') | Out-Null
    Copy-Item -LiteralPath (Join-Path $repo 'tests/smoke/fixtures/gacui/ass-settings-entry.lua.in') -Destination (Join-Path $directory 'ass-settings.lua')
    $Seed.Path.Automation.Autoload='?user/automation/ass-settings/'
    return $Seed
}
function AssSettings-Remaining {
    Check-Process
    $remaining=$workerTimeout*1000-$watch.ElapsedMilliseconds
    if($remaining -le 0){throw [TimeoutException]::new('ASS settings exceeded the original scenario deadline.')}
    return $remaining
}
function AssSettings-Wait([string]$Id,[scriptblock]$Condition,[switch]$Job) {
    $started=$watch.ElapsedMilliseconds
    do {
        $null=AssSettings-Remaining
        $sample=Grid-Observe $Id
        if(&$Condition $sample.state){
            if($Job -and ($sample.state.ass_settings_export.busy_observed -isnot [bool] -or !$sample.state.ass_settings_export.busy_observed -or $sample.state.ass_settings_export.busy -isnot [bool] -or $sample.state.ass_settings_export.busy)){throw 'Export completion did not observe the real worker idle boundary.'}
            return $sample
        }
        if(!$Job -and $watch.ElapsedMilliseconds-$started -ge 5000){throw ('ASS settings UI response exceeded five seconds: '+$Id)}
        Start-Sleep -Milliseconds 40
    } while((AssSettings-Remaining) -gt 0)
    throw ('ASS settings exceeded its non-resetting scenario deadline: '+$Id)
}
function AssSettings-Map($Sample) {
    $map=$Sample.state.ass.project_properties.automation_settings
    if($null -eq $map){throw 'Current ASS observation omitted automation_settings.'}
    return ,(ConvertFrom-Json ($map|ConvertTo-Json -Depth 15) -AsHashtable)
}
function AssSettings-ExpectedMap($Before) {
    $map=AssSettings-Map $Before
    $map[$assSettingsKey]=$assSettingsPayload
    return ,$map
}
function AssSettings-AssertMap($Sample,$Expected,[string]$Id) {
    $actual=AssSettings-Map $Sample
    $diff=Config-Diff $Expected $actual
    [ordered]@{id=$Id;sequence=$Sample.state.sequence;process_id=$Sample.state.process_id;source_id=$Sample.state.inline_thesaurus.document_source_id;expected=$Expected;actual=$actual;differences=$diff}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath ($Id+'-accepted-map.json')) -Encoding utf8NoBOM
    if($diff.Count){throw ('ASS settings accepted map differs from independent literal oracle: '+$Id)}
}
function AssSettings-Preserve($After,$Before,[string]$Id) {
    if($After.state.inline_thesaurus.document_source_id -cne $Before.state.inline_thesaurus.document_source_id -or $After.state.grid.instance -cne $Before.state.grid.instance -or
       ($After.state.ass.events -join "`n") -cne ($Before.state.ass.events -join "`n") -or ($After.state.ass.row_ids -join ',') -cne ($Before.state.ass.row_ids -join ',') -or
       $After.state.document.active_row -ne $Before.state.document.active_row -or ($After.state.document.selected_rows -join ',') -cne ($Before.state.document.selected_rows -join ',')) {throw ('ASS Export changed source, rows or selection: '+$Id)}
    foreach($key in 'revision','committed_revision','modified','can_undo','can_redo','draft') {if($After.state.document.$key -ne $Before.state.document.$key){throw ('ASS Export changed document '+$key+': '+$Id)}}
    foreach($field in 'body','start','end','actor','effect','layer','margin_left','margin_right','margin_vertical') {if($After.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text){throw ('ASS Export changed field '+$field+': '+$Id)}}
}
function AssSettings-Window($Sample) {
    $state=$Sample.state.ass_settings_export
    if(!$state.open -or !$state.window_id -or !$state.hwnd){throw 'ASS settings requires its actual open Export owner.'}
    $windows=@(@($Sample.tree.SubWindows)+@($Sample.tree.Popups)+@($Sample.tree.MainWindow)|Where-Object windowId -CEQ $state.window_id)
    if($windows.Count -ne 1){throw 'Export observation does not identify one actual Controls window.'}
    $native=Entry-NativeWindow $Sample $windows[0]
    if($native.hwnd -ne $state.hwnd -or !$native.window.Enabled){throw 'Export form is not the observed enabled native owner.'}
    return $windows[0]
}
function AssSettings-Target($Sample,[string]$Name) {
    $state=$Sample.state.ass_settings_export;$window=AssSettings-Window $Sample
    if($Name -cmatch '^row(\d+)$') {
        $index=[int]$Matches[1]
        if($index -ge $state.filters.Count){throw 'Export row index exceeds the actual filter list.'}
        $target=Entry-Caption $window $state.filters[$index].name 'TextList'
    } else {
        $field=$state.targets.$Name
        if($null -eq $field -or !$field.enabled -or !$field.visible){throw ('Export target is absent, disabled or hidden: '+$Name)}
        $b=$field.bounds
        $targets=@(Entry-Nodes $window|Where-Object {$_.node.control -ceq $field.control -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2})
        if($targets.Count -ne 1){throw ('Export target has no unique actual Controls allocation: '+$Name)}
        $target=$targets[0]
    }
    $native=Entry-NativeWindow $Sample $window;$b=$target.node.bounds
    foreach($clip in @($window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw ('Export target is clipped by its actual ancestor: '+$Name)}}
    if($b.x1 -lt 0 -or $b.y1 -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw ('Export target escapes its actual native client: '+$Name)}
    return $target
}
function AssSettings-Open($Before) {
    Entry-Menu 'File' 'Export...'
    $at=AssSettings-Wait 'ass-settings-open' {param($s) $s.ass_settings_export.open -and $s.ass_settings_export.filters.Count -gt 0}
    AssSettings-Preserve $at $Before 'ass-settings-open'
    Entry-ClickTarget (AssSettings-Target $at 'none')
    $at=AssSettings-Wait 'ass-settings-none' {param($s) !@($s.ass_settings_export.filters|Where-Object checked).Count}
    $indices=@(for($i=0;$i -lt $at.state.ass_settings_export.filters.Count;$i++){if($at.state.ass_settings_export.filters[$i].name -ceq $assSettingsFilter){$i}})
    if($indices.Count -ne 1){throw 'The true Lua ASS settings filter was not registered exactly once.'}
    $index=$indices[0];Entry-ClickTarget (AssSettings-Target $at ('row'+$index))
    $at=AssSettings-Wait 'ass-settings-selected-row' {param($s) $s.ass_settings_export.selected_index -eq $index -and $null -ne $s.ass_settings_export.fields.assText}
    $null=Entry-Request 'IO' $at.state.ass_settings_export.window_id '!KeyPress:Space'
    return AssSettings-Wait 'ass-settings-checked-row' {param($s) @($s.ass_settings_export.filters|Where-Object checked).Count -eq 1 -and $s.ass_settings_export.filters[$index].checked}
}
function AssSettings-SetCheck($Sample,[string]$Name,[bool]$Value) {
    if($Sample.state.ass_settings_export.fields.$Name.selected -isnot [bool]){throw ('Export checkbox omitted its actual bool: '+$Name)}
    if($Sample.state.ass_settings_export.fields.$Name.selected -ne $Value){Entry-ClickTarget (AssSettings-Target $Sample $Name)}
    return AssSettings-Wait ('ass-settings-check-'+$Name) {param($s) $s.ass_settings_export.fields.$Name.selected -is [bool] -and $s.ass_settings_export.fields.$Name.selected -eq $Value}
}
function AssSettings-Configure($Sample,[string]$Text=$assSettingsText,[bool]$Fail=$false,[bool]$Cancel=$false) {
    Entry-TypeTarget (AssSettings-Target $Sample 'assText') $Text
    $at=AssSettings-Wait 'ass-settings-text' {param($s) $s.ass_settings_export.fields.assText.text -ceq $Text}
    Entry-TypeTarget (AssSettings-Target $at 'assInteger') '42'
    $at=AssSettings-Wait 'ass-settings-integer' {param($s) $s.ass_settings_export.fields.assInteger.text -ceq '42'}
    Entry-TypeTarget (AssSettings-Target $at 'assDecimal') '0.2'
    $at=AssSettings-Wait 'ass-settings-decimal-input' {param($s) $s.ass_settings_export.fields.assDecimal.text -ceq '0.2'}
    Entry-ClickTarget (AssSettings-Target $at 'assDecimalUp')
    $at=AssSettings-Wait 'ass-settings-decimal-step' {param($s) $s.ass_settings_export.fields.assDecimal.text -ceq '0.3'}
    $at=AssSettings-SetCheck $at 'assEnabled' $true
    $at=AssSettings-SetCheck $at 'assFail' $Fail
    return AssSettings-SetCheck $at 'assCancel' $Cancel
}
function AssSettings-Readback($Sample,[switch]$Defaults) {
    $f=$Sample.state.ass_settings_export.fields
    $text=if($Defaults){'default'}else{$assSettingsText};$integer=if($Defaults){'7'}else{'42'};$decimal=if($Defaults){'0.2'}else{'0.3'}
    if($f.assText.text -cne $text -or $f.assInteger.text -cne $integer -or $f.assDecimal.text -cne $decimal -or
       $f.assEnabled.selected -isnot [bool] -or $f.assEnabled.selected -ne (!$Defaults) -or $f.assFail.selected -isnot [bool] -or $f.assFail.selected -or $f.assCancel.selected -isnot [bool] -or $f.assCancel.selected){throw 'Reconstructed real Export form differs from the independent typed/literal values.'}
}
function AssSettings-PrepareGate([string]$Id) {
    if($Id -cnotmatch '^[A-Za-z][A-Za-z0-9-]+$'){throw 'Export gate requires a hand-written safe unique request Id.'}
    $directory=Join-Path $outputPath 'profile/user/artifacts'
    if(!(Test-Path -LiteralPath $directory -PathType Container)){throw 'Export gate artifact directory was not seeded.'}
    $request=Join-Path $directory 'ass-settings-request.txt';$temporary=Join-Path $directory 'ass-settings-request.tmp';$stem=Join-Path $directory ('ass-settings-'+$Id)
    foreach($path in @($temporary,($stem+'-request.txt'),($stem+'-started.tmp'),($stem+'-started.txt'),($stem+'-release.tmp'),($stem+'-release.txt'))){if(Test-Path -LiteralPath $path){throw 'Export gate Id was reused or an earlier transaction remains incomplete.'}}
    $bytes=[Text.UTF8Encoding]::new($false,$true).GetBytes($Id)
    [IO.File]::WriteAllBytes($temporary,$bytes)
    [IO.File]::Move($temporary,$request,$true)
    $actual=[IO.File]::ReadAllBytes($request)
    if([Convert]::ToBase64String($actual) -cne [Convert]::ToBase64String($bytes)){throw 'Export gate request did not publish its exact literal Id.'}
    [IO.File]::WriteAllBytes(($stem+'-request.txt'),$actual)
    $script:assSettingsGate=[ordered]@{id=$Id;request_path=[IO.Path]::GetRelativePath($outputPath,$request);started_path=[IO.Path]::GetRelativePath($outputPath,($stem+'-started.txt'));release_path=[IO.Path]::GetRelativePath($outputPath,($stem+'-release.txt'));request_base64=[Convert]::ToBase64String($actual);started_base64=$null;release_base64=$null;gate_seconds=15;wait_started_elapsed_ms=$null;released_elapsed_ms=$null;busy_snapshot_sequence=$null;busy_true_observed=$false;released=$false;owner=$null;progress=$null}
}
function AssSettings-ReleaseGate($Before,[string]$Id) {
    $gate=$script:assSettingsGate
    if($gate.id -cne $Id){throw 'Export gate belongs to another pending request.'}
    $gate.wait_started_elapsed_ms=$watch.ElapsedMilliseconds
    $stem=Join-Path $outputPath ('profile/user/artifacts/ass-settings-'+$Id)
    $expected=[Text.UTF8Encoding]::new($false,$true).GetBytes($Id)
    try {
        while(!(Test-Path -LiteralPath ($stem+'-started.txt'))){
            $null=AssSettings-Remaining
            if($watch.ElapsedMilliseconds-$gate.wait_started_elapsed_ms -ge 15000){throw [TimeoutException]::new('Export gate did not start within its original fifteen seconds.')}
            Start-Sleep -Milliseconds 40
        }
        $actual=[IO.File]::ReadAllBytes(($stem+'-started.txt'));$gate.started_base64=[Convert]::ToBase64String($actual)
        if($gate.started_base64 -cne [Convert]::ToBase64String($expected)){throw 'Export gate published a foreign or partial ready Id.'}
        $sample=Grid-Observe ($Id+'-busy-gate')
        $export=$sample.state.ass_settings_export;$prior=$Before.state.ass_settings_export
        if($export.busy_observed -isnot [bool] -or !$export.busy_observed -or $export.busy -isnot [bool] -or !$export.busy -or !$export.open -or $export.outcome -cne 'exporting' -or
           $sample.state.process_id -ne $Before.state.process_id -or $sample.state.hwnd -ne $Before.state.hwnd -or $sample.state.window_id -cne $Before.state.window_id -or $export.dialog_id -cne $prior.dialog_id -or $export.window_id -cne $prior.window_id -or $export.hwnd -ne $prior.hwnd){throw 'Fresh busy response does not belong to the current Export job and main owner.'}
        AssSettings-Preserve $sample $Before ($Id+'-busy-gate')
        $windows=@(@($sample.tree.SubWindows)+@($sample.tree.Popups)|Where-Object windowId -CEQ $export.window_id)
        $progress=@(@($sample.tree.SubWindows)+@($sample.tree.Popups)|Where-Object title -CEQ $assSettingsFilter)
        if($windows.Count -ne 1 -or $progress.Count -ne 1){throw 'Busy Export does not have one actual owner and one real Lua progress window.'}
        $owner=Entry-NativeWindow $sample $windows[0];$child=Entry-NativeWindow $sample $progress[0]
        if($owner.hwnd -ne $prior.hwnd -or $owner.window.Enabled -or !$owner.window.Visible -or !$child.window.Enabled -or !$child.window.Visible -or $child.window.Owner -ne $owner.hwnd -or $owner.window.ProcessId -ne $session.Process.Id -or $child.window.ProcessId -ne $session.Process.Id){throw 'Busy Export lost its actual disabled-owner/enabled-owned-progress modal boundary.'}
        $gate.owner=$owner.window;$gate.progress=$child.window;$gate.busy_snapshot_sequence=$sample.state.sequence;$gate.busy_true_observed=$true
        $null=AssSettings-Remaining
        if($watch.ElapsedMilliseconds-$gate.wait_started_elapsed_ms -ge 15000){throw [TimeoutException]::new('Export gate expired before validated release; it will not be released during cleanup.')}
        [IO.File]::WriteAllBytes(($stem+'-release.tmp'),$expected)
        [IO.File]::Move(($stem+'-release.tmp'),($stem+'-release.txt'))
        $released=[IO.File]::ReadAllBytes(($stem+'-release.txt'));$gate.release_base64=[Convert]::ToBase64String($released)
        if($gate.release_base64 -cne [Convert]::ToBase64String($expected)){throw 'Export gate release differs from its exact original Id.'}
        $gate.released=$true;$gate.released_elapsed_ms=$watch.ElapsedMilliseconds
        $script:assSettingsLastJob.busy_true_observed=$true;$script:assSettingsLastJob.busy_snapshot_sequence=$sample.state.sequence
    } finally {$gate|ConvertTo-Json -Depth 15|Set-Content (Join-Path $outputPath ($Id+'-gate.json')) -Encoding utf8NoBOM}
}
function AssSettings-Picker($Before,[string]$Path,[string]$Id,[switch]$Cancel) {
    $script:assSettingsLastJob=[ordered]@{id=$Id;process_id=$Before.state.process_id;source_id=$Before.state.inline_thesaurus.document_source_id;revision=$Before.state.document.revision;dialog_id=$Before.state.ass_settings_export.dialog_id;owner_window_id=$Before.state.ass_settings_export.window_id;owner_hwnd=$Before.state.ass_settings_export.hwnd;path=$Path;started_elapsed_ms=$watch.ElapsedMilliseconds;busy_observed=$Before.state.ass_settings_export.busy_observed;busy_at_request=$Before.state.ass_settings_export.busy}
    $owner=$Before.state.ass_settings_export
    $null=AssSettings-Window $Before
    if($Path -and (Test-Path -LiteralPath $Path)){throw 'ASS Export picker target must be a new artifact, not an overwrite.'}
    if(!$Cancel){AssSettings-PrepareGate $Id}
    Entry-ClickTarget (AssSettings-Target $Before 'accept')
    $started=$watch.ElapsedMilliseconds;$shell=$null
    do {
        $null=AssSettings-Remaining
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $hosts=@($tops|Where-Object {$_.Handle -eq $owner.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and !$_.Enabled})
        $dialogs=@($tops|Where-Object {$_.Owner -eq $owner.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled -and $_.Text -ceq 'Export subtitles file'})
        if($hosts.Count -eq 1 -and $dialogs.Count -eq 1){
            $children=@([AttachmentShellInput]::Children($dialogs[0].Handle));$edits=@($children|Where-Object {$_.Class -ceq 'Edit' -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
            $buttons=@($children|Where-Object {$_.Class -ceq 'Button' -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled -and $_.Id -eq $(if($Cancel){2}else{1})})
            if($edits.Count -eq 1 -and $buttons.Count -eq 1){$shell=@{dialog=$dialogs[0];owner=$hosts[0];edit=$edits[0];button=$buttons[0]};break}
        }
        Start-Sleep -Milliseconds 40
    } while($watch.ElapsedMilliseconds-$started -lt 5000)
    if(!$shell){throw 'Real Export chooser lacks a unique current-process Export owner, filename and action button.'}
    $proof=[ordered]@{id=$Id;process_id=$session.Process.Id;window_id=$owner.window_id;owner=$shell.owner;dialog=$shell.dialog;edit=$shell.edit;button=$shell.button;cancel=$Cancel.IsPresent;requested_path=$Path;actual_path=$null;posted=$false}
    try {
        $proof.owner_dpi=$session.OwnedWindowDpi($shell.owner.Handle)
        $proof.chooser_dpi=$session.OwnedWindowDpi($shell.dialog.Handle)
        if(!$Cancel){
            [AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle,$Path)
            $proof.actual_path=[AttachmentShellInput]::ReadPath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle)
            if($proof.actual_path -cne $Path){throw 'Export chooser did not read back the entire requested artifact path.'}
        }
        [AttachmentShellInput]::PostClick($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.button.Handle,$shell.button.Id)
        $proof.posted=$true
    } finally {$proof|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-picker.json')) -Encoding utf8NoBOM}
    if(!$Cancel){AssSettings-ReleaseGate $Before $Id}
}
function AssSettings-DismissFailure($Before,[string]$Id) {
    do {
        $null=AssSettings-Remaining
        $at=Grid-Observe ($Id+'-lua-failure-progress')
        $windows=@(@($at.tree.SubWindows)+@($at.tree.Popups)|Where-Object title -CEQ $assSettingsFilter)
        if($windows.Count -gt 1){throw 'Lua failure exposed multiple same-title progress owners.'}
        if($windows.Count -eq 1){
            $window=$windows[0];$native=Entry-NativeWindow $at $window
            if($native.window.Owner -ne $Before.state.ass_settings_export.hwnd -or !$native.window.Enabled){throw 'Lua failure progress lost its enabled actual Export modal owner.'}
            $logs=@(Entry-Nodes $window|Where-Object {$_.node.elementDocument -and (Entry-NodeText $_.node).Contains('ASS settings deliberate failure')})
            $close=@(Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq 'Close' -and @($_.ancestors|Where-Object control -CEQ 'Button').Count -eq 1})
            if($logs.Count -eq 1 -and $close.Count -eq 1){
                AssSettings-Preserve $at $Before ($Id+'-actual-lua-failure')
                [ordered]@{id=$Id;sequence=$at.state.sequence;process_id=$at.state.process_id;source_id=$at.state.inline_thesaurus.document_source_id;export=$at.state.ass_settings_export;progress_native=$native.window;actual_log=(Entry-NodeText $logs[0].node);close_bounds=$close[0].node.bounds;expected_legacy_export_outcome='cancelled'}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath ($Id+'-lua-failure.json')) -Encoding utf8NoBOM
                foreach($clip in @($window.bounds)+@($close[0].ancestors|ForEach-Object bounds)){if(!(Entry-Visible $close[0].node ([pscustomobject]@{bounds=$clip}))){throw 'Actual Lua failure Close is clipped by its ancestor.'}}
                $b=$close[0].node.bounds
                if($b.x1 -lt 0 -or $b.y1 -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Actual Lua failure Close escapes its actual native client.'}
                Entry-ClickTarget $close[0]
                return
            }
        }
    } while((AssSettings-Remaining) -gt 0)
    throw 'Deliberate Lua failure did not publish its actual progress log and Close boundary.'
}
function AssSettings-JobReceipt($After,[string]$Outcome) {
    $proof=$script:assSettingsLastJob
    $proof.completed_elapsed_ms=$watch.ElapsedMilliseconds
    $proof.actual_dialog_id=$After.state.ass_settings_export.dialog_id
    $proof.actual_outcome=$After.state.ass_settings_export.outcome
    $proof.busy_observed=$After.state.ass_settings_export.busy_observed
    $proof.busy_at_completion=$After.state.ass_settings_export.busy
    $proof.owner_matches=$After.state.process_id -eq $proof.process_id -and $After.state.inline_thesaurus.document_source_id -ceq $proof.source_id -and $After.state.document.revision -eq $proof.revision -and $proof.actual_dialog_id -ceq $proof.dialog_id
    $proof|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($proof.id+'-job.json')) -Encoding utf8NoBOM
    if(!$proof.owner_matches -or $proof.busy_true_observed -isnot [bool] -or !$proof.busy_true_observed -or $proof.actual_outcome -cne $Outcome -or $After.state.ass_settings_export.open -or $proof.busy_observed -isnot [bool] -or !$proof.busy_observed -or $proof.busy_at_completion -isnot [bool] -or $proof.busy_at_completion){throw 'Export completion belongs to a different dialog, process, source or document revision.'}
}
function AssSettings-ExportFile([string]$Path,$Events,[string]$Id) {
    $bytes=[IO.File]::ReadAllBytes($Path);$text=[Text.UTF8Encoding]::new($false,$true).GetString($bytes);$lines=@($text -split '\r?\n')
    $actual=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});$expected=@($Events|ForEach-Object {$_+$assSettingsSuffix})
    if(($actual -join "`n") -cne ($expected -join "`n")){throw 'Actual ASS Export events differ from the independent typed Lua literal oracle.'}
    if(@($lines|Where-Object {$_ -ceq '[Aegisub Project Garbage]' -or $_ -cmatch '^Automation Settings '}).Count){throw 'ASS Export leaked project metadata.'}
    [ordered]@{id=$Id;bytes=$bytes.Length;expected_events=$expected;actual_events=$actual;project_metadata_excluded=$true;typed_lua_assertions_executed=$true}|ConvertTo-Json -Depth 15|Set-Content (Join-Path $outputPath ($Id+'-export.json')) -Encoding utf8NoBOM
}
function AssSettings-BeforeSave($Before,[string]$Id='ass-settings') {
    if($Before.state.document.draft){throw 'Complete timing drafts before the existing Export Accept ApplyDraft boundary.'}
    $expected=AssSettings-ExpectedMap $Before;$initial=AssSettings-Map $Before
    $at=AssSettings-Open $Before;AssSettings-Readback $at -Defaults
    $at=AssSettings-Configure $at
    AssSettings-Picker $at '' ($Id+'-chooser-cancel') -Cancel
    $at=AssSettings-Wait ($Id+'-chooser-cancelled') {param($s) $s.ass_settings_export.open -and $s.ass_settings_export.outcome -ceq 'save-cancelled'}
    AssSettings-AssertMap $at $initial ($Id+'-chooser-cancelled');AssSettings-Preserve $at $Before ($Id+'-chooser-cancelled')
    $path=Join-Path $outputPath ($Id+'-accepted-export.ass');AssSettings-Picker $at $path ($Id+'-accepted')
    $at=AssSettings-Wait ($Id+'-accepted') {param($s) !$s.ass_settings_export.open -and $s.ass_settings_export.outcome -ceq 'exported'} -Job
    AssSettings-JobReceipt $at 'exported'
    AssSettings-Preserve $at $Before ($Id+'-accepted');AssSettings-AssertMap $at $expected ($Id+'-accepted');AssSettings-ExportFile $path $Before.state.ass.events ($Id+'-accepted')
    $at=AssSettings-Open $at;AssSettings-Readback $at
    $at=AssSettings-Configure $at 'cancelled pending Ω  '
    Entry-ClickTarget (AssSettings-Target $at 'cancel')
    $at=AssSettings-Wait ($Id+'-form-cancelled') {param($s) !$s.ass_settings_export.open}
    AssSettings-AssertMap $at $expected ($Id+'-form-cancelled');AssSettings-Preserve $at $Before ($Id+'-form-cancelled')
    $at=AssSettings-Open $at;AssSettings-Readback $at
    $at=AssSettings-Configure $at 'failed pending Ω  ' $true
    $path=Join-Path $outputPath ($Id+'-failed-export.ass');AssSettings-Picker $at $path ($Id+'-failed')
    AssSettings-DismissFailure $at ($Id+'-failed')
    $at=AssSettings-Wait ($Id+'-failed') {param($s) !$s.ass_settings_export.open -and $s.ass_settings_export.outcome -ceq 'cancelled'} -Job
    AssSettings-JobReceipt $at 'cancelled'
    AssSettings-AssertMap $at $expected ($Id+'-failed');AssSettings-Preserve $at $Before ($Id+'-failed')
    $at=AssSettings-Open $at;AssSettings-Readback $at
    $at=AssSettings-Configure $at 'cancelled worker Ω  ' $false $true
    $path=Join-Path $outputPath ($Id+'-cancelled-export.ass');AssSettings-Picker $at $path ($Id+'-cancelled')
    $at=AssSettings-Wait ($Id+'-worker-cancelled') {param($s) !$s.ass_settings_export.open -and $s.ass_settings_export.outcome -ceq 'cancelled'} -Job
    AssSettings-JobReceipt $at 'cancelled'
    AssSettings-AssertMap $at $expected ($Id+'-worker-cancelled');AssSettings-Preserve $at $Before ($Id+'-worker-cancelled')
    $at=AssSettings-Open $at;AssSettings-Readback $at;Entry-CaptureImage ($Id+'-accepted-form') $at.tree -NativeWindow (AssSettings-Window $at)
    Entry-ClickTarget (AssSettings-Target $at 'cancel');$at=AssSettings-Wait ($Id+'-ready-for-save') {param($s) !$s.ass_settings_export.open}
    AssSettings-AssertMap $at $expected ($Id+'-ready-for-save');AssSettings-Preserve $at $Before ($Id+'-ready-for-save')
    return $at
}
function AssSettings-ProjectFile([string]$Path,[string]$Id) {
    $bytes=[IO.File]::ReadAllBytes($Path);$text=[Text.UTF8Encoding]::new($false,$true).GetString($bytes);$lines=@($text -split '\r?\n')
    $expected='Automation Settings '+$assSettingsKey+': '+$assSettingsPayload
    $actual=@($lines|Where-Object {$_ -cmatch '^Automation Settings '})
    if(@($lines|Where-Object {$_ -ceq '[Aegisub Project Garbage]'}).Count -ne 1 -or $actual.Count -ne 1 -or $actual[0] -cne $expected){throw 'Ordinary project ASS lacks the independent literal settings line or contains extra settings.'}
    [ordered]@{id=$Id;bytes=$bytes.Length;expected_line=$expected;actual_lines=$actual;trailing_spaces_encoded=$true}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-project.json')) -Encoding utf8NoBOM
}
function AssSettings-PristineRebind($Sample,[string]$Id='ass-settings-pristine-rebind') {
    AssSettings-AssertMap $Sample @{} $Id
    $at=AssSettings-Open $Sample;AssSettings-Readback $at -Defaults
    Entry-ClickTarget (AssSettings-Target $at 'cancel')
    $at=AssSettings-Wait ($Id+'-closed') {param($s) !$s.ass_settings_export.open}
    AssSettings-AssertMap $at @{} ($Id+'-closed')
    return $at
}
function AssSettings-AfterRestart($Sample,[string]$Id='ass-settings-restart') {
    $expected=@{};$expected[$assSettingsKey]=$assSettingsPayload
    AssSettings-AssertMap $Sample $expected ($Id+'-loaded')
    $at=AssSettings-Open $Sample;AssSettings-Readback $at
    Entry-CaptureImage ($Id+'-restored-form') $at.tree -NativeWindow (AssSettings-Window $at)
    $path=Join-Path $outputPath ($Id+'-export.ass');AssSettings-Picker $at $path ($Id+'-execute')
    $at=AssSettings-Wait ($Id+'-executed') {param($s) !$s.ass_settings_export.open -and $s.ass_settings_export.outcome -ceq 'exported'} -Job
    AssSettings-JobReceipt $at 'exported'
    AssSettings-Preserve $at $Sample ($Id+'-executed');AssSettings-AssertMap $at $expected ($Id+'-executed');AssSettings-ExportFile $path $Sample.state.ass.events ($Id+'-executed')
    return $at
}
