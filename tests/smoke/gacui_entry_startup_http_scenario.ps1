function Startup-Reject([string]$Id,[string[]]$Tail,[string]$Message) {
    if($watch.Elapsed.TotalSeconds -ge $workerTimeout){throw 'Startup CLI matrix exceeded the immutable scene deadline.'}
    $profile=Join-Path $outputPath ('rejected-'+$Id);$receipt=Join-Path $outputPath ('cli-'+$Id+'.json')
    $arguments=@('--profile-dir',$profile)+$Tail
    $payload=@{executable=$executablePath;arguments=$arguments;receipt=$receipt;cwd=$outputPath;timeout_ms=[Math]::Min(5000,($workerTimeout*1000-$watch.ElapsedMilliseconds))}|ConvertTo-Json -Depth 5 -Compress
    $encoded=[Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($payload))
    $wrapper=@'
$ErrorActionPreference='Stop'
$data=[Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('PAYLOAD'))|ConvertFrom-Json
$start=[Diagnostics.ProcessStartInfo]::new($data.executable);$start.UseShellExecute=$false;$start.WorkingDirectory=$data.cwd
$start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
foreach($arg in $data.arguments){$start.ArgumentList.Add([string]$arg)}
$child=[Diagnostics.Process]::Start($start);$stdout=$child.StandardOutput.ReadToEndAsync();$stderr=$child.StandardError.ReadToEndAsync()
$record=[ordered]@{process_id=$child.Id;arguments=@($data.arguments);window_handles=@();timed_out=$false;exit_code=$null;stdout=$null;stderr=$null;output_drained=$false}
$clock=[Diagnostics.Stopwatch]::StartNew()
try {
    while(!$child.WaitForExit(10)) {
        $child.Refresh();if($child.MainWindowHandle -ne 0){$record.window_handles+= $child.MainWindowHandle.ToInt64()}
        if($clock.ElapsedMilliseconds -ge $data.timeout_ms){$record.timed_out=$true;$child.Kill($true);if(!$child.WaitForExit(1000)){throw 'Rejected CLI process tree did not terminate.'};break}
    }
    $record.exit_code=$child.ExitCode
    if(![Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout,$stderr),1000)){throw 'Rejected CLI output drain timed out.'}
    $record.stdout=$stdout.Result;$record.stderr=$stderr.Result;$record.output_drained=$true
} finally {if(!$child.HasExited){$child.Kill($true);if(!$child.WaitForExit(1000)){throw 'Rejected CLI cleanup did not terminate the owned tree.'}};$record.elapsed_ms=$clock.ElapsedMilliseconds;$record|ConvertTo-Json -Depth 6|Set-Content -LiteralPath $data.receipt -Encoding utf8NoBOM;$child.Dispose()}
exit $record.exit_code
'@
    $wrapper=$wrapper.Replace('PAYLOAD',$encoded)
    $probe=[ResizeProbeDesktop]::new((Get-Process -Id $PID).Path,[string[]]@('-NoLogo','-NoProfile','-NonInteractive','-EncodedCommand',[Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($wrapper))),$outputPath)
    try {
        $wrapperPid=$probe.Process.Id;$exit=$probe.WaitForExit([Math]::Min(8000,($workerTimeout*1000-$watch.ElapsedMilliseconds)))
        $actual=Get-Content -LiteralPath $receipt -Raw|ConvertFrom-Json
        $visible=@([AttachmentShellInput]::TopWindows($probe.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $actual.process_id -and $_.Visible})
        $exists=Test-Path -LiteralPath $profile
        $result.cli_rejections+= [ordered]@{id=$Id;wrapper_process_id=$wrapperPid;wrapper_exit_code=$exit;process_id=$actual.process_id;arguments=@($actual.arguments);expected_message=$Message;exit_code=$actual.exit_code;stderr=$actual.stderr;timed_out=$actual.timed_out;output_drained=$actual.output_drained;window_handles=@($actual.window_handles);visible_windows=$visible.Count;profile_created=$exists}
        if($exit -ne 2 -or $actual.exit_code -isnot [long] -or $actual.exit_code -ne 2 -or $actual.process_id -isnot [long] -or $actual.process_id -le 0 -or $actual.process_id -eq $wrapperPid -or $actual.timed_out -or !$actual.output_drained -or $actual.window_handles.Count -or $visible.Count -or $exists -or !$actual.stderr.Contains($Message)){throw ('CLI rejection violated exit/stderr/no-profile/no-window contract: '+$Id)}
    } finally {$probe.Dispose()}
}
function Startup-Identity($Sample) {
    $script:gridIdentity=@{instance=$Sample.state.grid.instance;hwnd=$Sample.state.hwnd;window=$Sample.state.window_id}
}
function Startup-Error([string]$Phase,[string]$Path,[string[]]$Order,[switch]$Missing) {
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$Path)
    $result.startup_inputs+=@{phase=$Phase;operand=$Path;resolved_path=$Path;arguments=$arguments;expected_modals=2}
    $native=Entry-Start $Phase -Arguments $arguments -ExpectLoadError
    $baseline=[pscustomobject]@{process_id=$native.process_id;hwnd=$native.owner.Handle;desktop_name=$native.desktop_name}
    $proof=Entry-NativePrompt -BeforeState $baseline -Title 'AegisubGac' -Artifact ($Phase+'-prompt') -Choices @(2) -Choice 2
    if($proof.dialog.Handle -ne $native.load_error.Handle -or $proof.owner_before.Handle -ne $native.owner.Handle -or $proof.owner_after.Handle -ne $native.owner.Handle){throw 'Startup error acknowledgement changed its verified native dialog or main-window identity.'}
    if($Missing) {
        if($proof.message.IndexOf($Path,[StringComparison]::OrdinalIgnoreCase) -lt 0){throw 'Missing startup error did not identify the attempted path.'}
    } elseif(!$proof.message.Contains('Failed loading TTXT XML file.')){throw 'Malformed startup error did not report the TTXT XML parse-failure category.'}
    $null=Entry-Window (Entry-Tree)
    if($session.MainWindow.ToInt64() -ne $native.owner.Handle){throw 'Resumed startup Controls did not bind the original verified native main window.'}
    $session.Resize(1920,1000)
    $empty=Recent-WaitAdopt ($Phase+'-usable-empty') '' $Order -Clean;Startup-Identity $empty
    if($empty.state.process_id -ne $native.process_id -or $empty.state.hwnd -ne $native.owner.Handle -or $empty.state.desktop_name -cne $native.desktop_name -or
       $empty.state.grid.total_source_rows -ne 0 -or $empty.state.ass.events.Count -ne 0 -or $empty.state.ass.row_ids.Count -ne 0 -or
       $empty.state.document.modified -or $empty.state.document.draft -or $empty.state.document.can_undo -or $empty.state.document.can_redo){throw 'Acknowledged startup load failure did not preserve the same empty usable workspace.'}
    Recent-Store $empty $Order -Disk;Recent-NoPicker
    return $empty
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.cli_rejections=@();$result.startup_inputs=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    foreach($case in @(
        @{id='unknown-long';args=@('--unknown');message='Unknown command-line argument'},
        @{id='unknown-short';args=@('-x');message='Unknown command-line argument'},
        @{id='missing-profile';args=@('--profile-dir');message='Command-line argument requires a nonempty value'},
        @{id='empty-profile';args=@('--profile-dir','');message='Command-line argument requires a nonempty value'},
        @{id='duplicate-profile';args=@('--profile-dir','other');message='--profile-dir'},
        @{id='missing-port';args=@('--automation-port');message='Command-line argument requires a nonempty value'},
        @{id='empty-port';args=@('--automation-port','');message='Command-line argument requires a nonempty value'},
        @{id='duplicate-port';args=@('--automation-port','9030','--automation-port','9031');message='--automation-port'},
        @{id='port-zero';args=@('--automation-port','0');message='--automation-port'},
        @{id='port-overflow';args=@('--automation-port','65536');message='--automation-port'},
        @{id='port-partial';args=@('--automation-port','9030tail');message='--automation-port'},
        @{id='later-empty-file';args=@('first.ass','');message='Startup subtitle filename must be nonempty'},
        @{id='empty-file';args=@('');message='Startup subtitle filename must be nonempty'},
        @{id='dash-file';args=@('-startup.ass');message='Unknown command-line argument'},
        @{id='terminator-later-empty-file';args=@('--','first.ass','');message='Startup subtitle filename must be nonempty'}
    )){Startup-Reject $case.id $case.args $case.message}
    $result.assertions+='EntryStartupCliSyntaxRejectsBeforeProfileOrWindow'
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Limits=@{MRU=10};Audio=@{Auto=@{Commit=$false}};Subtitle=@{'Default Resolution'=@{Auto=$false;Width=640;Height=480};Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Hide Overrides Char'='◇😀';'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};'Subtitle Format'=@{TTXT=@{'Default Style Catalog'=''}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'recent/subtitle/1'=@('Ctrl-Shift-F4');'grid/tags/simplify'=@('Ctrl-Shift-F8')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $fixture=Recent-Fixture (Join-Path $outputPath 'startup 日本語/initial Ω.ass') 'Startup'
    $ttxt=Ttxt-Fixtures;$dash=Join-Path $outputPath '-startup café 😀.TTXT';Move-Item -LiteralPath $ttxt.modern -Destination $dash;$ttxt.modern=$dash
    $missing=Join-Path $outputPath 'missing startup Ω.ass';$bad=Join-Path $outputPath 'malformed startup.ttxt';[IO.File]::WriteAllText($bad,'<TextStream version="1.1"><TextSample>broken')
    $srt=Join-Path $outputPath 'recovery 日本語.srt'
    [IO.File]::WriteAllText($srt,"1`r`n00:00:01,000 --> 00:00:03,250`r`nRecovery café Ω😀`r`nsecond line`r`n`r`n2`r`n00:00:04,500 --> 00:00:06,750`r`n日本語 & 東京`r`n`r`n3`r`n00:00:07,000 --> 00:00:09,500`r`nالعربية`r`n")
    $srtEvents=@((Ttxt-Event '0:00:01.00' '0:00:03.25' 'Recovery café Ω😀\Nsecond line'),(Ttxt-Event '0:00:04.50' '0:00:06.75' '日本語 & 東京'),(Ttxt-Event '0:00:07.00' '0:00:09.50' 'العربية'))
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;task_attempt_budget=3;ass_events=$fixture.events;ass_styles=$fixture.styles;ass_info=$fixture.info;ass_attachments=$fixture.attachments;ass_groups=$fixture.groups;ttxt_events=$ttxt.modern_events;srt_events=$srtEvents;expected_startup_modals=@(3,3,2,2)}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'startup-literal-oracle.json') -Encoding utf8NoBOM
    $relative=[IO.Path]::GetRelativePath($outputPath,$fixture.path)
    $args1=@($relative,'--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port)
    $result.startup_inputs+=@{phase='startup-first';operand=$relative;resolved_path=$fixture.path;arguments=$args1;expected_modals=3}
    $null=Entry-Start 'startup-first' -ReadyTitle ('AegisubGac | '+[IO.Path]::GetFileName($fixture.path)) -Arguments $args1 -ExpectedAutomationModals 3;$session.Resize(1920,1000)
    $order=@($fixture.path);$initial=Recent-WaitAdopt 'startup-ass-adopted' $fixture.path $order -Clean;Startup-Identity $initial;Recent-Content $initial $fixture -Clean;Recent-Store $initial $order -Disk;Recent-NoPicker
    Entry-Evidence 'EntryStartupRelativeUnicodeAssBeforeOptionsAdoptsCompleteSource' $initial.tree -Image
    $result.commands+='grid/tags/simplify';Entry-Key 'Ctrl+Shift+F8';$simple=Grid-Wait 'startup-ass-tags' {param($s) $s.grid.override_mode -eq 1};Recent-Preserve $simple $initial
    $row=@($simple.state.grid.rows|Where-Object index -eq 0);$labels=@($row[0].labels|Sort-Object {$_.bounds.x1})
    if($row.Count -ne 1 -or $labels.Count -ne 8 -or $labels[7].text -cne ('◇😀'+$fixture.first)){throw 'Startup ASS and direct tag simplification did not compose at the actual grid label.'}
    $body='{\i1}Startup saved café Ω😀';$bodyTarget=Grid-Field $simple 'body';Entry-TypeTarget $bodyTarget ''
    $null=Entry-Request 'IO' $bodyTarget.window.windowId ("!Type:"+$body);$edited=Grid-Wait 'startup-ass-body' {param($s) $s.document.modified}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:04.75';$draft=Grid-Wait 'startup-ass-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:04.75'}
    Entry-ClickTarget (Grid-Field $draft 'end');Entry-Key 'Enter';$null=Grid-Wait 'startup-ass-committed' {param($s) !$s.document.draft -and $s.document.modified}
    $result.commands+='subtitle/save';Entry-Key 'Ctrl+S';$saved=Recent-WaitAdopt 'startup-ass-saved' $fixture.path $order -Clean
    Grid-EditEvent $fixture.events 0 2 '0:00:04.75';Grid-EditEvent $fixture.events 0 9 $body;Recent-Content $saved $fixture;Folding-Disk $fixture.path $fixture.events $fixture.groups @(0,3) 'startup-first-saved';Recent-Store $saved $order -Disk
    Entry-Evidence 'EntryStartupEditTagsTimingSaveRetainsCompleteFoldedAss' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $args2=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,'--',[IO.Path]::GetFileName($dash))
    $result.startup_inputs+=@{phase='startup-second';operand=[IO.Path]::GetFileName($dash);resolved_path=$dash;arguments=$args2;expected_modals=3}
    $null=Entry-Start 'startup-second' -ReadyTitle ('AegisubGac | '+[IO.Path]::GetFileName($dash)) -Arguments $args2 -ExpectedAutomationModals 3;$session.Resize(1920,1000)
    $order=@($dash,$fixture.path);$modern=Recent-WaitAdopt 'startup-ttxt-adopted' $dash $order -Clean;Startup-Identity $modern;Ttxt-Content $modern $dash $ttxt.modern_events -Adopted;Recent-Store $modern $order -Disk;Ttxt-SourceUnchanged $ttxt;Recent-NoPicker
    Entry-Evidence 'EntryStartupTerminatorDashUtf16TtxtAdoptsWithoutPicker' $modern.tree -Image
    $result.commands+='recent/subtitle/1';Entry-Key 'Ctrl+Shift+F4';$order=@($fixture.path,$dash)
    $reopened=Recent-WaitAdopt 'startup-recent-ass' $fixture.path $order -Clean;Recent-Content $reopened $fixture -Clean;Recent-Store $reopened $order -Disk;Recent-NoPicker
    Entry-Evidence 'EntryStartupSameProfileRecentReopensSavedAss' $reopened.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $mruPath=Join-Path $outputPath 'profile/user/mru.json';$mru=Get-Content $mruPath -Raw|ConvertFrom-Json;$mru.Subtitle=@($missing)+$order;$mru|ConvertTo-Json -Depth 8|Set-Content $mruPath -Encoding utf8NoBOM
    $empty=Startup-Error 'startup-missing' $missing $order -Missing
    $result.commands+='subtitle/open';Entry-Picker $srt;$order=@($srt)+$order
    $recovered=Recent-WaitAdopt 'startup-missing-recovered' $srt $order -Clean;Ttxt-Ass $recovered.state.ass $srtEvents
    if($recovered.state.grid.time_mode -ne 1 -or $recovered.state.grid.fields.start.text -cne '0:00:01.000' -or $recovered.state.grid.fields.end.text -cne '0:00:03.250' -or $recovered.state.grid.total_source_rows -ne 3 -or $recovered.state.ass.row_ids.Count -ne 3 -or @($recovered.state.ass.row_ids|Sort-Object -Unique).Count -ne 3){throw 'Ordinary SRT recovery did not adopt complete exact-time content.'}
    Recent-Store $recovered $order -Disk
    Entry-Evidence 'EntryStartupMissingFilePrunesOnlyAttemptedMruAndRecoversSrt' $recovered.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $empty=Startup-Error 'startup-malformed' $bad $order
    Entry-Picker $fixture.path;$order=@($fixture.path,$srt,$dash)
    $recovered=Recent-WaitAdopt 'startup-malformed-recovered' $fixture.path $order -Clean;Recent-Content $recovered $fixture -Clean;Recent-Store $recovered $order -Disk
    Entry-Evidence 'EntryStartupMalformedFileRetainsEmptyOwnerAndRecoversAss' $recovered.tree -Image
    $selected=Structural-Select $recovered @(1,2);Selection-Menu 'grid/selection/anchor'
    $pendingBody='Recovery draft Ω😀';Entry-TypeTarget (Grid-Field (Grid-Wait 'startup-recovery-pinned') 'body') $pendingBody;$dirty=Grid-Wait 'startup-recovery-body' {param($s) $s.document.modified}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'startup-recovery-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Grid-Wait 'startup-recovery-timing' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    Entry-Picker $dash;Recent-Decision $pending 2 'startup-recovery-cancel'
    $kept=Recent-WaitAdopt 'startup-recovery-retained' $fixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $pendingBody 0 5;Recent-Store $kept $order -Disk
    Entry-ClickTarget (Grid-Field $kept 'end');Entry-Key 'Enter';$null=Grid-Wait 'startup-recovery-committed' {param($s) !$s.document.draft -and $s.document.modified}
    Entry-Key 'Ctrl+S';$final=Recent-WaitAdopt 'startup-recovery-saved' $fixture.path $order -Clean
    foreach($index in @(1,2)){Grid-EditEvent $fixture.events $index 1 '0:00:01.50';Grid-EditEvent $fixture.events $index 2 '0:00:07.50';Grid-EditEvent $fixture.events $index 9 $pendingBody}
    Recent-Content $final $fixture;Folding-Disk $fixture.path $fixture.events $fixture.groups @(0,3) 'startup-final-saved';Recent-Store $final $order -Disk;Ttxt-SourceUnchanged $ttxt
    Entry-Evidence 'EntryStartupRecoveryDirtyCancelAndSaveComposeAcrossFourProcesses' $final.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 3){throw 'Startup requires one normal three-request prompt-client lifecycle across owned processes.'}
    Entry-Stop
}
