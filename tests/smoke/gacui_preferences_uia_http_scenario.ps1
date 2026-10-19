$script:isolatedUiaClient=$null
$script:isolatedUiaStderr=$null
$script:isolatedUiaSequence=0
function Start-IsolatedDesktopUia {
    if($script:isolatedUiaClient) {return}
    $start=[Diagnostics.ProcessStartInfo]::new('powershell.exe')
    $start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardInput=$true;$start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    $start.StandardInputEncoding=[Text.UTF8Encoding]::new($false)
    $start.StandardOutputEncoding=[Text.UTF8Encoding]::new($false)
    $start.StandardErrorEncoding=[Text.UTF8Encoding]::new($false)
    $command="& '"+(Join-Path $repo 'tests/smoke/run-gacui-isolated-desktop-uia-client.ps1').Replace("'","''")+"'"
    foreach($arg in @('-NoProfile','-NonInteractive','-Mta','-EncodedCommand',[Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command)))) {$start.ArgumentList.Add($arg)}
    $process=[Diagnostics.Process]::new();$process.StartInfo=$start
    $started=$false
    try {
        if(!$process.Start()) {throw 'Isolated-desktop UIA client did not start.'}
        $started=$true
        $script:isolatedUiaStderr=$process.StandardError.ReadToEndAsync()
        $script:isolatedUiaClient=$process
    } catch {
        try {
            if($started -and !$process.HasExited) {
                $process.Kill($true)
                if(!$process.WaitForExit(2000)) {throw 'Partially started UIA client did not terminate.'}
            }
        } finally {$process.Dispose()}
        throw
    }
}
function Stop-IsolatedDesktopUia([switch] $Abort) {
    if(!$script:isolatedUiaClient) {return}
    $process=$script:isolatedUiaClient
    $lifecycle=[ordered]@{process_id=$process.Id;requests=$script:isolatedUiaSequence;aborted=$Abort.IsPresent;timed_out=$false;exit_code=$null;output_drained=$false;normal_exit=$false}
    try {
        if(!$process.HasExited) {
            if($Abort) {$process.Kill($true)} else {$process.StandardInput.Close()}
            if(!$process.WaitForExit(2000)) {
                $lifecycle.timed_out=$true
                $process.Kill($true)
                if(!$process.WaitForExit(2000)) {throw 'UIA client did not terminate after its bounded shutdown.'}
            }
        }
        $lifecycle.exit_code=$process.ExitCode
        if(!$script:isolatedUiaStderr.Wait(2000)) {throw 'Exited UIA client stderr did not drain within two seconds.'}
        $script:isolatedUiaStderr.GetAwaiter().GetResult() | Set-Content (Join-Path $outputPath 'uia-client.stderr.log') -Encoding utf8NoBOM
        $lifecycle.output_drained=$true
        if(!$Abort -and ($lifecycle.timed_out -or $process.ExitCode -ne 0)) {throw 'UIA client failed normal bounded shutdown.'}
        $lifecycle.normal_exit=!$Abort -and !$lifecycle.timed_out -and $process.ExitCode -eq 0
        return $lifecycle
    } finally {
        $lifecycle | ConvertTo-Json | Set-Content (Join-Path $outputPath 'uia-client-process.json') -Encoding utf8NoBOM
        $process.Dispose();$script:isolatedUiaClient=$null;$script:isolatedUiaStderr=$null
    }
}
function Invoke-IsolatedDesktopUia([long] $Handle, [string] $Title, [string] $Desktop, [string] $Artifact,
    [string] $Action='Read', [string] $Name='', [string] $Value='', [string] $Label='', [string] $Group='') {
    Check-Process
    $elapsed=[Diagnostics.Stopwatch]::StartNew()
    Start-IsolatedDesktopUia
    $process=$script:isolatedUiaClient
    $parameters=[ordered]@{NativeWindowHandle=[string]$Handle;ExpectedProcessId=[string]$session.Process.Id;
        DesktopName=$Desktop;ExpectedWindowName=$Title;OutputPath=(Join-Path $outputPath "$Artifact.json");
        Action=$Action;Name=$Name;Value=$Value;Label=$Label;Group=$Group}
    $script:isolatedUiaSequence++
    $invocation=[ordered]@{action=$Action;parameters=$parameters;sequence=$script:isolatedUiaSequence;process_id=$process.Id;timed_out=$false;has_exited=$false;exit_code=$null;acknowledged=$false}
    try {
        $invocation | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $outputPath "$Artifact.invocation.json") -Encoding utf8NoBOM
        $request=@{sequence=$script:isolatedUiaSequence;parameters=$parameters} | ConvertTo-Json -Depth 4 -Compress
        $write=$process.StandardInput.WriteLineAsync($request)
        if(!$write.Wait([Math]::Max(0,10000-[int]$elapsed.ElapsedMilliseconds))) {$invocation.timed_out=$true}
        if(!$invocation.timed_out) {
            $write.GetAwaiter().GetResult()
            $response=$process.StandardOutput.ReadLineAsync()
            if(!$response.Wait([Math]::Max(0,10000-[int]$elapsed.ElapsedMilliseconds))) {$invocation.timed_out=$true}
        }
        if($invocation.timed_out) {
            $process.Kill($true)
            if(!$process.WaitForExit(2000)) {throw 'Timed-out UIA client did not terminate.'}
            throw 'Isolated-desktop UIA request exceeded ten seconds.'
        }
        $line=$response.GetAwaiter().GetResult()
        $line | Set-Content (Join-Path $outputPath "$Artifact.stdout.log") -Encoding utf8NoBOM
        if($null -eq $line) {throw "Isolated-desktop UIA $Action failed; inspect $Artifact and uia-client.stderr.log evidence."}
        $ack=$line | ConvertFrom-Json
        if($ack.sequence -ne $script:isolatedUiaSequence -or $ack.status -cne 'passed') {throw 'UIA client response does not match the current operation.'}
        $invocation.acknowledged=$true
        $report=Get-Content -Raw (Join-Path $outputPath "$Artifact.json") | ConvertFrom-Json
        if($report.status -cne 'passed') {throw 'UIA report did not confirm its concrete assertions.'}
        Check-Process
        return $report
    } finally {
        $invocation.elapsed_ms=$elapsed.Elapsed.TotalMilliseconds
        $invocation.has_exited=$process.HasExited
        if($process.HasExited) {$invocation.exit_code=$process.ExitCode}
        $invocation | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $outputPath "$Artifact.invocation.json") -Encoding utf8NoBOM
    }
}
function Invoke-PreferencesUia([string] $Action, [string] $Name='', [string] $Value='', [string] $Label='', [switch] $Owner, [string] $Group='') {
    $script:uiaSequence++
    $window=if($Owner){$script:uiaOwner}else{$script:uiaPreferences}
    $report=Invoke-IsolatedDesktopUia $window.Handle $window.Text $script:uiaDesktop ("uia-step-{0:D2}-$Action" -f $script:uiaSequence) $Action $Name $Value $Label $Group
    if($Action -cne 'Read' -and !$report.observation.Action.Completed) {throw 'UIA action did not report pattern completion.'}
    if(!$Owner -and (!$report.observation.WindowPatternAvailable -or !$report.observation.IsModal)) {throw 'Preferences UIA root is not an actual modal window.'}
    return $report
}
function Open-UiaPreferences {
    $before=Wait-State {param($s) !$s.open -and $s.owner_enabled -and $s.commands_ready}
    $bytes=Uia-StoreBytes
    $null=Invoke-PreferencesUia 'ExpandMenu' 'View' -Owner
    $menu=Wait-State {param($s) !$s.open -and $s.owner_enabled -and $s.targets.optionsMenu}
    Assert-UiaOwner $menu $before;Assert-UiaOptions $menu $before.options $bytes
    if($menu.applied -ne $before.applied -or $menu.generation -ne $before.generation) {throw 'Expanding View changed the Preferences transaction or generation.'}
    $menu | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath ("uia-menu-{0:D2}.json" -f $script:uiaMenuOpenings)) -Encoding utf8NoBOM
    $null=Invoke-PreferencesUia 'InvokeMenu' 'Options...' -Label 'View' -Owner
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and !$s.owner_enabled}
    Assert-UiaOwner $s $before;Assert-UiaOptions $s $before.options $bytes
    if($s.applied -ne $before.applied -or $s.generation -ne ($before.generation+1)) {throw 'UIA menu entry did not open exactly one unchanged Preferences transaction.'}
    foreach($key in @('fixture_before','fixture_clicked','toolbar_before','toolbar_clicked')) {
        if(!$before.preferences_entry.PSObject.Properties[$key] -or !$s.preferences_entry.PSObject.Properties[$key]) {throw "Preferences entry observation lacks $key."}
        if($menu.preferences_entry.$key -ne $before.preferences_entry.$key -or $s.preferences_entry.$key -ne $before.preferences_entry.$key) {throw 'UIA menu navigation used a fixture or toolbar entry.'}
    }
    $script:uiaMenuOpenings++
    $session.SelectPreferences();$script:uiaPreferences=$session.Windows()[0]
    return $s
}
function Assert-UiaOwner($State, $Baseline) {
    foreach($key in @('loaded','modified','can_undo','can_redo','draft','revision','committed_revision','events','event_times',
        'styles','attachments','script_info','script_info_entries','project_references','source','source_events',
        'owner_fields','body_caret','selection','active','anchor','hotkey_map')) {
        if(!$State.PSObject.Properties[$key] -or !$Baseline.PSObject.Properties[$key]) {throw "Owner observation lacks $key."}
        if(($State.$key | ConvertTo-Json -Depth 60 -Compress) -cne ($Baseline.$key | ConvertTo-Json -Depth 60 -Compress)) {throw "UIA Preferences changed owner $key."}
    }
    if(!$State.grid -or !$Baseline.grid) {throw 'Owner observation lacks grid.'}
    foreach($key in @('ids','document_ids','selected')) {
        if(!$State.grid.PSObject.Properties[$key] -or !$Baseline.grid.PSObject.Properties[$key]) {throw "Owner grid observation lacks $key."}
        if(($State.grid.$key | ConvertTo-Json -Depth 20 -Compress) -cne ($Baseline.grid.$key | ConvertTo-Json -Depth 20 -Compress)) {throw "UIA Preferences changed grid $key."}
    }
}
function Uia-StoreBytes { return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) }
function Assert-UiaOptions($State, $Expected, [string] $Bytes) {
    if(($State.options | ConvertTo-Json -Depth 60 -Compress) -cne ($Expected | ConvertTo-Json -Depth 60 -Compress)) {throw 'UIA action changed options outside the exact expected transaction.'}
    if((Uia-StoreBytes) -cne $Bytes) {throw 'UIA draft or Cancel changed persistent config bytes.'}
}
function Run-UiaWorkflow {
    $s=Wait-State {param($s) $s.commands_ready -and $s.targets.load}
    Click 'load';$s=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName -and $s.targets.fileAccept}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.commands_ready}
    $events=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    Same-Document $s $events
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'UIA Actor Ω';Text 'effect' 'UIA Effect café';Text 'layer' '-';Text 'margin' 'oops'
    $baseline=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:01.37' -and $s.owner_fields.end -ceq '0:00:04.29' -and $s.owner_fields.actor -ceq 'UIA Actor Ω' -and $s.owner_fields.effect -ceq 'UIA Effect café' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops'}
    if($baseline.modified -or $baseline.can_undo -or $baseline.can_redo -or ($baseline.body_caret -join ',') -cne '0,0,0,3' -or ($baseline.selection -join ',') -cne '3,0,3') {throw 'Representative owner draft preparation changed committed document/history or missed its native selection.'}
    $inputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'input.ass')))
    $script:uiaSequence=0;$script:uiaMenuOpenings=0;$script:uiaDesktop=$session.OwnedFixtureDesktopName
    if(!$session.FindMainWindow()) {throw 'Owned fixture window was not found.'}
    $script:uiaOwner=$session.OwnedFixtureWindow()
    $initialBytes=Uia-StoreBytes;$initialOptions=$baseline.options;$applied=$baseline.applied
    $baseline | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-initial-owner.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllBytes((Join-Path $outputPath 'uia-initial-config.json'),[Convert]::FromBase64String($initialBytes))
    $s=Open-UiaPreferences;Assert-UiaOwner $s $baseline
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Find/Replace' -Value '31'
    $s=Wait-State {param($s) $s.fields.findHistory -ceq '31' -and $s.fields.apply_enabled}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $initialOptions $initialBytes
    $null=Invoke-PreferencesUia 'Invoke' 'Cancel'
    $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $initialOptions $initialBytes
    if($s.applied -ne $applied) {throw 'Cancel before Apply performed a transaction.'}
    $result.assertions+='UIAEditAndCancelBeforeApplyPreserveAllObservedOwnerOptionsAndConfigBytes'
    $s=Open-UiaPreferences
    $null=Invoke-PreferencesUia 'AssertValue' -Label 'Find/Replace' -Value '16'
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Find/Replace' -Value '-'
    $null=Invoke-PreferencesUia 'Toggle' 'Localized family names'
    $null=Invoke-PreferencesUia 'Select' 'Interface'
    $s=Wait-State {param($s) $s.layout_ready -and $s.fields.findHistory -ceq '-' -and !$s.fields.localized -and $s.targets.fontSize}
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Font Face' -Value 'Consolas' -Group 'Edit Box'
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Font Size' -Value '0'
    $s=Wait-State {param($s) $s.fields.findHistory -ceq '-' -and $s.fields.fontSize -ceq '0' -and !$s.fields.valid -and !$s.fields.changed -and $s.fields.validation_visible -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
    if(!$s.fields.validation.StartsWith("General: Find / Replace`n",[StringComparison]::Ordinal)) {throw 'Aggregate validation did not identify General Find / Replace as the first invalid field.'}
    $null=Invoke-PreferencesUia 'AssertEnabled' 'Apply' 'False'
    $null=Invoke-PreferencesUia 'AssertEnabled' 'OK' 'False'
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $initialOptions $initialBytes
    $result.assertions+='UIAValueToggleAndPageSelectionStageEditsAndInvalidInputDisablesActualApplyAndOK'
    $s | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-two-page-invalid-range.json') -Encoding utf8NoBOM
    $null=Invoke-PreferencesUia 'Select' 'General'
    $s=Wait-State {param($s) $s.layout_ready -and $s.targets.findHistory -and $s.fields.findHistory -ceq '-' -and $s.fields.fontSize -ceq '0' -and !$s.fields.valid -and !$s.fields.changed}
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Find/Replace' -Value '1x'
    $null=Invoke-PreferencesUia 'Select' 'Interface'
    $s=Wait-State {param($s) $s.layout_ready -and $s.targets.fontSize -and $s.fields.findHistory -ceq '1x' -and $s.fields.fontSize -ceq '0' -and !$s.fields.valid -and !$s.fields.changed}
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Font Size' -Value '20x'
    $null=Invoke-PreferencesUia 'Select' 'General'
    $s=Wait-State {param($s) $s.layout_ready -and $s.targets.findHistory -and $s.fields.findHistory -ceq '1x' -and $s.fields.fontSize -ceq '20x' -and !$s.fields.valid -and !$s.fields.changed -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
    if(!$s.fields.validation.StartsWith("General: Find / Replace`n",[StringComparison]::Ordinal)) {throw 'Page navigation changed the aggregate first invalid field ordering.'}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $initialOptions $initialBytes
    $s | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-two-page-invalid-raw.json') -Encoding utf8NoBOM
    $result.assertions+='UIAPageSwitchesRetainSimultaneousRawInvalidGeneralAndInterfaceDraftsWithoutOwnerOrStoreChanges'
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Find/Replace' -Value '7'
    $s=Wait-State {param($s) $s.fields.findHistory -ceq '7' -and $s.fields.fontSize -ceq '20x' -and !$s.fields.valid -and !$s.fields.changed -and $s.fields.validation_visible -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
    if(!$s.fields.validation.StartsWith("Interface: Font Size`n",[StringComparison]::Ordinal)) {throw 'Correcting General did not advance aggregate validation to Interface Font Size.'}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $initialOptions $initialBytes
    $s | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-only-interface-invalid.json') -Encoding utf8NoBOM
    $result.assertions+='UIACorrectingOnlyOnePageKeepsInvalidAggregateChangedApplyAndOKDisabled'
    $null=Invoke-PreferencesUia 'Select' 'Interface'
    $s=Wait-State {param($s) $s.layout_ready -and $s.targets.fontSize -and $s.fields.findHistory -ceq '7' -and $s.fields.fontSize -ceq '20x'}
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Font Size' -Value '019'
    $s=Wait-State {param($s) $s.fields.fontSize -ceq '019' -and $s.fields.fontFace -ceq 'Consolas' -and $s.fields.valid -and $s.fields.changed -and $s.fields.apply_enabled -and $s.fields.accept_enabled}
    if($s.fields.validation -cne '' -or $s.fields.validation_visible) {throw 'Valid aggregate draft did not clear and hide the field-specific validation text.'}
    $result.assertions+='UIAAggregateValidationIdentifiesFirstInvalidPageAndFieldThenClearsWhenAllDraftsAreValid'
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $initialOptions $initialBytes
    $null=Invoke-PreferencesUia 'Invoke' 'Apply'
    $s=Wait-State {param($s) $s.applied -eq ($applied+1) -and $s.fields.fontSize -ceq '019' -and $s.fields.valid -and !$s.fields.changed -and !$s.fields.apply_enabled -and $s.options.find_history -eq 7 -and $s.options.font_size -eq 19 -and $s.options.font_face -ceq 'Consolas' -and !$s.options.flags[0]}
    $expectedOptions=$initialOptions | ConvertTo-Json -Depth 60 | ConvertFrom-Json
    $expectedOptions.find_history=7;$expectedOptions.font_size=19;$expectedOptions.font_face='Consolas';$expectedOptions.flags[0]=$false
    $expectedConfig=[Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($initialBytes)) | ConvertFrom-Json
    $expectedConfig.Limits.'Find Replace'=7;$expectedConfig.Subtitle.'Edit Box'.'Font Size'=19;$expectedConfig.Subtitle.'Edit Box'.'Font Face'='Consolas';$expectedConfig.Subtitle.Font.'Prefer Localized Family Names'=$false
    $actualConfig=Get-Content -Raw (Join-Path $outputPath 'profile/user/config.json') | ConvertFrom-Json
    if(($actualConfig | ConvertTo-Json -Depth 60 -Compress) -cne ($expectedConfig | ConvertTo-Json -Depth 60 -Compress)) {throw 'UIA Apply changed config outside the four independently expected keys.'}
    $appliedBytes=Uia-StoreBytes
    $s | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-applied-owner.json') -Encoding utf8NoBOM
    $expectedConfig | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-expected-config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllBytes((Join-Path $outputPath 'uia-applied-config.json'),[Convert]::FromBase64String($appliedBytes))
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $expectedOptions $appliedBytes
    $null=Invoke-PreferencesUia 'AssertEnabled' 'Apply' 'False'
    $result.assertions+='UIAApplyCommitsExactlyFourExpectedOptionsAndConfigKeysWithoutChangingOwnerDraftHistoryOrDocument'
    $result.assertions+='UIAApplyUpdatesTypedBaselineWithoutCanonicalizingValidRawFontSizeDraft'
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Font Size' -Value '23'
    $null=Invoke-PreferencesUia 'Select' 'General'
    $s=Wait-State {param($s) $s.layout_ready -and $s.targets.findHistory}
    $null=Invoke-PreferencesUia 'SetValue' -Label 'Find/Replace' -Value '11'
    $null=Invoke-PreferencesUia 'Toggle' 'Localized family names'
    $s=Wait-State {param($s) $s.fields.findHistory -ceq '11' -and $s.fields.fontSize -ceq '23' -and $s.fields.localized -and $s.fields.valid -and $s.fields.changed -and $s.fields.apply_enabled}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $expectedOptions $appliedBytes
    $null=Invoke-PreferencesUia 'Invoke' 'Cancel'
    $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $expectedOptions $appliedBytes
    $s=Open-UiaPreferences
    $null=Invoke-PreferencesUia 'AssertValue' -Label 'Find/Replace' -Value '7'
    $null=Invoke-PreferencesUia 'AssertToggle' 'Localized family names' 'Off'
    $null=Invoke-PreferencesUia 'Select' 'Interface'
    $s=Wait-State {param($s) $s.layout_ready -and $s.targets.fontSize}
    $null=Invoke-PreferencesUia 'AssertValue' -Label 'Font Size' -Value '19'
    $null=Invoke-PreferencesUia 'AssertValue' -Label 'Font Face' -Value 'Consolas' -Group 'Edit Box'
    $s=Wait-State {param($s) $s.fields.valid -and !$s.fields.changed -and !$s.fields.apply_enabled -and $s.applied -eq ($applied+1)}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $expectedOptions $appliedBytes
    $null=Invoke-PreferencesUia 'Invoke' 'Cancel'
    $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Assert-UiaOwner $s $baseline;Assert-UiaOptions $s $expectedOptions $appliedBytes
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'input.ass'))) -cne $inputBytes) {throw 'UIA Preferences changed the source ASS file.'}
    $s | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-final-owner.json') -Encoding utf8NoBOM
    $result.assertions+='UIACancelAfterApplyDiscardsOnlyNewDraftAndReopenRetainsAppliedValuesWithOwnerAndStoreUnchanged'
    if($script:uiaMenuOpenings -ne 3) {throw 'The full workflow did not complete all three actual View/Options UIA openings.'}
    $result.assertions+='UIAViewOptionsMenuOpensAndReopensThreeModalDialogsWithoutFixtureOrToolbarEntryOrOwnerConfigChanges'
    Click 'discardDraft'
    $null=Wait-State {param($s) !$s.draft -and $s.owner_fields.start -ceq '0:00:01.00' -and $s.owner_fields.layer -ceq '0'}
    $resolved=Resolve-Target 'finish';$null=Request 'IO' $resolved.id "!LeftClick:$($resolved.target.center[0]),$($resolved.target.center[1])"
    if($session.WaitForExit(5000) -ne 0 -or !(Get-Content -Raw (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) {throw 'UIA workflow fixture failed normal bounded shutdown.'}
    if((Uia-StoreBytes) -cne $appliedBytes) {throw 'Normal fixture shutdown changed the applied configuration bytes.'}
    $result.assertions+='NormalExitPreservesExactUIAAppliedConfigBytes'
    $firstProcessId=$session.Process.Id
    $archive=Join-Path $outputPath 'uia-first-launch'
    $null=New-Item -ItemType Directory -Path $archive
    foreach($state in Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File) {Move-Item -LiteralPath $state.FullName -Destination (Join-Path $archive $state.Name)}
    foreach($name in @('fixture-result.txt','final.ass')) {Move-Item -LiteralPath (Join-Path $outputPath $name) -Destination (Join-Path $archive $name)}
    $session.Dispose();$script:session=$null
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $session.ExpectedPreferencesTitle='Preferences'
    $restart=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready -and !$s.loaded}
    if($session.Process.Id -eq $firstProcessId -or $restart.applied -ne 0 -or $restart.generation -ne 0 -or $restart.draft -or $restart.modified -or $restart.can_undo -or $restart.can_redo) {throw 'Same-profile restart did not create an independent pristine owner before opening Preferences.'}
    Assert-UiaOptions $restart $expectedOptions $appliedBytes
    $restart | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-restarted-owner.json') -Encoding utf8NoBOM
    $script:uiaDesktop=$session.OwnedFixtureDesktopName
    if(!$session.FindMainWindow()) {throw 'Restarted owned fixture window was not found.'}
    $script:uiaOwner=$session.OwnedFixtureWindow()
    $s=Open-UiaPreferences
    $null=Invoke-PreferencesUia 'Read'
    if($s.fields.findHistory -cne '7' -or $s.fields.fontSize -cne '19' -or $s.fields.fontFace -cne 'Consolas' -or $s.fields.localized -or !$s.fields.valid -or $s.fields.changed -or $s.fields.apply_enabled -or !$s.fields.accept_enabled -or $s.applied -ne 0) {throw 'Restarted real-menu Preferences did not load the exact applied typed baseline as an unchanged valid draft.'}
    Assert-UiaOwner $s $restart;Assert-UiaOptions $s $expectedOptions $appliedBytes
    $s | ConvertTo-Json -Depth 60 | Set-Content (Join-Path $outputPath 'uia-restarted-preferences.json') -Encoding utf8NoBOM
    $null=Invoke-PreferencesUia 'Invoke' 'Cancel'
    $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Assert-UiaOwner $s $restart;Assert-UiaOptions $s $expectedOptions $appliedBytes
    if($s.applied -ne 0 -or $script:uiaMenuOpenings -ne 4) {throw 'Restarted Preferences Cancel performed a transaction or missed the actual menu opening.'}
    $result.assertions+='UIASameProfileRestartAndRealMenuReopenLoadExactlyAppliedOptionsAsANewUnchangedBaseline'
    $resolved=Resolve-Target 'finish';$null=Request 'IO' $resolved.id "!LeftClick:$($resolved.target.center[0]),$($resolved.target.center[1])"
    if($session.WaitForExit(5000) -ne 0 -or !(Get-Content -Raw (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) {throw 'Restarted UIA workflow fixture failed normal bounded shutdown.'}
    if((Uia-StoreBytes) -cne $appliedBytes) {throw 'Second normal fixture shutdown changed the exact applied configuration bytes.'}
    $result.assertions+='TwoNormalFixtureExitsPreserveExactUIAAppliedConfigBytes'
    $result.native_fixture_launches=2;$result.normal_exits=2
    $result.normal_exit=$true;$result.status='passed'
}
