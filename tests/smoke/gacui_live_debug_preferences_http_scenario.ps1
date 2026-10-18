# Real entry only: no fixture endpoint, injected options, or direct command dispatch.
# Tokens exist in memory and the isolated live profile only. Controls/IO evidence
# is redacted before its first write; the runner scrubs the profile after shutdown.
$script:debugSecrets=@()
$script:debugRedactedControls=0
$script:debugDapSequence=0
function Debug-Redact([string]$Text) {
    foreach($secret in $script:debugSecrets) {if($secret) {$Text=$Text.Replace($secret,'[REDACTED]')}}
    return $Text
}
function Debug-SafeTreeJson([string]$Json) {
    $tree=$Json | ConvertFrom-Json
    foreach($window in $tree.SubWindows) {
        if($window.title -ceq 'Preferences') {
            # PasswordChar masks pixels, not upstream Controls documents. Omit
            # the complete Preferences composition, including partially typed
            # credentials, instead of guessing which descendants contain text.
            $window.composition=[pscustomobject]@{redacted='password-bearing Preferences composition omitted before first write'}
            $script:debugRedactedControls++
        }
    }
    return Debug-Redact ($tree | ConvertTo-Json -Depth 100)
}
function Entry-Request([string]$Operation,[string]$WindowId='',[string]$Command='') {
    Check-Process
    if(!$session -or $base -cne "http://localhost:$Port/Automation/AegisubGac-$($session.Process.Id)") {throw 'HTTP route does not belong to the current entry process.'}
    $script:sequence++
    # Do not retain any IO command payload, including password typing.
    [ordered]@{sequence=$sequence;phase=$phase;process_id=$session.Process.Id;operation=$Operation;window_id=$WindowId;payload_retained=$false;request_timeout_seconds=3} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'request-starts.jsonl') -Encoding utf8NoBOM
    if($WindowId) {$null=$session.ValidateEntryWindow($WindowId)}
    $response=$null
    try {
        if($Operation -ceq 'Controls') {$response=$client.GetAsync("$base/Controls").GetAwaiter().GetResult()}
        else {
            $content=[Net.Http.ByteArrayContent]::new([Text.Encoding]::UTF8.GetBytes($Command))
            $null=$content.Headers.TryAddWithoutValidation('Content-Type','application/json; charset=utf8')
            try {$response=$client.PostAsync("$base/IO/$WindowId",$content).GetAwaiter().GetResult()} finally {$content.Dispose()}
        }
        if(!$response.IsSuccessStatusCode) {throw ('Native HTTP returned status '+[int]$response.StatusCode)}
        $body=[Text.UTF8Encoding]::new($false,$true).GetString($response.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult())
        $safe=$(if($Operation -ceq 'Controls'){Debug-SafeTreeJson $body}else{Debug-Redact $body})
        $file="request-$('{0:d5}' -f $sequence)-$Operation.json"
        [IO.File]::WriteAllText((Join-Path $outputPath $file),$safe,[Text.UTF8Encoding]::new($false))
        [ordered]@{sequence=$sequence;phase=$phase;process_id=$session.Process.Id;operation=$Operation;window_id=$WindowId;response_file=$file;credential_redaction_before_write=$true} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'requests.jsonl') -Encoding utf8NoBOM
        if($Operation -ceq 'IO' -and $body -cne 'Queued') {throw 'Native IO did not acknowledge the queued input.'}
        return $body
    } finally {if($response) {$response.Dispose()}}
}
function Entry-Evidence([string]$Id,$Tree,[switch]$Image) {
    if($Id -cnotmatch '^Entry[A-Za-z0-9]+$' -or $Id -in $result.assertions) {throw 'Evidence IDs must be safe and unique.'}
    if($Image -and @($Tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count) {throw 'Main-window evidence capture requires closed password-bearing Preferences.'}
    [IO.File]::WriteAllText((Join-Path $outputPath ($Id+'.json')),(Debug-SafeTreeJson ($Tree | ConvertTo-Json -Depth 100)),[Text.UTF8Encoding]::new($false))
    if($Image) {Entry-CaptureImage $Id $Tree}
    $result.assertions+=$Id
}
function Entry-Preferences {
    Entry-Key 'Alt+O'
    return Entry-Wait {param($tree) @($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1 -and @(Entry-Nodes (Entry-Window $tree 'Preferences') | Where-Object {(Entry-NodeText $_.node) -ceq 'OK'}).Count -eq 1}
}
function Debug-Start([string]$Phase) {
    $null=Entry-Start $Phase
    return Entry-Wait {
        param($tree)
        $main=Entry-Window $tree;$handle=$session.ValidateEntryWindow($main.windowId)
        return !@($tree.SubWindows).Count -and @([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $handle -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled}).Count -eq 1
    }
}
function Debug-ConfigBytes {return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))}
function Debug-Options([int]$ExpectedPort,[string]$ExpectedToken) {
    $debug=(Entry-Config).Automation.Debug
    if($null -eq $debug.PSObject.Properties['Listen Port'] -or $debug.'Listen Port' -ne $ExpectedPort -or $debug.'Require Token' -cne $true -or $debug.Token -cne $ExpectedToken) {throw 'Persisted Live Debug options differ from expected port/authentication/token.'}
}
function Debug-OutsideOptions {
    $config=Entry-Config
    $config.Automation.PSObject.Properties.Remove('Debug')
    return $config | ConvertTo-Json -Depth 80 -Compress
}
function Debug-ForeignFence {
    $config=Entry-Config
    $checks=@(
        @{key='Player/Audio/OSS/Device';owner=$config.Player.Audio.OSS;leaf='Device';expected='live-debug-unported-device'},
        @{key='Automation/Lua Workspace/Editor/Font Size';owner=$config.Automation.'Lua Workspace'.Editor;leaf='Font Size';expected=17},
        @{key='Automation/Lua Workspace/Enable LuaLS';owner=$config.Automation.'Lua Workspace';leaf='Enable LuaLS';expected=$false}
    )
    $differences=@(foreach($check in $checks) {
        $property=$(if($null -ne $check.owner){$check.owner.PSObject.Properties[$check.leaf]}else{$null})
        $exists=$null -ne $property
        $actual=$(if($exists){$property.Value}else{$null})
        $actualJson=ConvertTo-Json -InputObject $actual -Compress
        $expectedJson=ConvertTo-Json -InputObject $check.expected -Compress
        if(!$exists -or $actualJson -cne $expectedJson) {"$($check.key): exists=$exists; expected=$expectedJson; actual=$actualJson"}
    })
    if($differences.Count) {throw ('Preferences changed independent read-only foreign option(s): '+($differences -join '; '))}
}
function Debug-Form([int]$ListenPort,[string]$Token) {
    Entry-Form 'Listen port (0 = auto)' ([string]$ListenPort)
    Entry-Form 'Attach token (blank = auto-generate)' $Token
}
function Debug-TokenReadback([string]$Expected,[string]$Stage) {
    $field=Entry-Field 'Attach token (blank = auto-generate)'
    # A 48-character password scrolls its Document beyond the 150-pixel editor
    # viewport. Ownership, not complete bounds containment, identifies its one
    # real document (GuiDocumentCommonInterface::InstallDocumentViewer).
    $documents=@(Entry-Nodes $field.window | Where-Object {
        $_.node.elementDocument -and @($_.ancestors | Where-Object {[object]::ReferenceEquals($_,$field.node)}).Count
    })
    $observations=@(foreach($document in $documents) {
        try {$value=Entry-NodeText $document.node} catch {throw 'Native attach-token document could not be parsed; contents intentionally omitted.'}
        [ordered]@{length=$value.Length;equals_expected=$value -ceq $Expected;ends_Z=$value.EndsWith('Z',[StringComparison]::Ordinal);bounds=$document.node.bounds}
    })
    [ordered]@{stage=$Stage;request_sequence=$sequence;candidate_count=$documents.Count;control_type=$field.node.control;bounds=$field.node.bounds;candidates=$observations} | ConvertTo-Json -Depth 6 -Compress | Add-Content (Join-Path $outputPath 'token-readback-observations.jsonl') -Encoding utf8NoBOM
    if($documents.Count -ne 1 -or !$observations[0].equals_expected) {throw 'Native attach-token editor differs from the expected staged credential; values intentionally omitted.'}
    return $field
}
function Debug-InvalidPort([string]$Expected) {
    $null=Entry-FormReadback 'Listen port (0 = auto)' $Expected
    return Entry-Wait {
        param($tree)
        $window=Entry-Window $tree 'Preferences'
        return @(Entry-Nodes $window | Where-Object {
            (Entry-NodeText $_.node) -ceq ("Automation: Listen port (0 = auto)`n"+'Enter valid integers for toolbar icon size, font size, history, audio timing and playback lengths, character counters, markers, script resolution, cache memory and Live Debug port (0..65535); select a video action and zoom.') -and
            (Entry-Visible $_.node $window)
        }).Count -eq 1
    }
}
function Debug-Apply([int]$ListenPort,[string]$Token) {
    Debug-Form $ListenPort $Token
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($tree) $c=(Entry-Config).Automation.Debug;$c.'Listen Port' -eq $ListenPort -and $c.'Require Token' -ceq $true -and $c.Token -ceq $Token}
    Debug-Options $ListenPort $Token
    Debug-ForeignFence
}
function Debug-Menu([string]$Caption='') {
    Entry-Click 'Automation'
    # Captions precede popup layout in Controls: newly opened rows initially
    # have degenerate (3,3)-(3,3) bounds and cannot be actual click targets.
    $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup | Where-Object {
        (($Caption -and (Entry-NodeText $_.node) -ceq $Caption) -or (!$Caption -and (Entry-NodeText $_.node) -cmatch '^Live Debug: ')) -and
        (Entry-Visible $_.node $popup) -and (Entry-WithinScrollViews $_)
    }}).Count -eq 1}
    $row=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup | Where-Object {
        (($Caption -and (Entry-NodeText $_.node) -ceq $Caption) -or (!$Caption -and (Entry-NodeText $_.node) -cmatch '^Live Debug: ')) -and
        (Entry-Visible $_.node $popup) -and (Entry-WithinScrollViews $_)
    }})[0]
    return $row
}
function Debug-Endpoint([int]$ExpectedPort=0) {
    $row=Debug-Menu;$caption=Entry-NodeText $row.node
    Entry-Key 'ESC'
    if($caption -cnotmatch '^Live Debug: Enabled \(127\.0\.0\.1:(\d+)\)$') {throw 'Native Automation menu did not expose an enabled loopback endpoint.'}
    $actual=[int]$Matches[1]
    if($actual -le 0 -or $actual -gt 65535 -or ($ExpectedPort -and $actual -ne $ExpectedPort)) {throw 'Native Live Debug endpoint port differs from expected configuration.'}
    return $actual
}
function Debug-Disabled {
    $row=Debug-Menu;$caption=Entry-NodeText $row.node;Entry-Key 'ESC'
    if($caption -cne 'Live Debug: Disabled') {throw 'Native Live Debug menu did not remain disabled.'}
}
function Debug-Enable {
    if((Entry-Config).Automation.Debug.'Require Token' -cne $true) {throw 'Actual listener runs must always require attach authentication.'}
    $row=Debug-Menu
    if((Entry-NodeText $row.node) -cne 'Live Debug: Disabled') {throw 'Enable requires the actual disabled native menu row.'}
    Entry-ClickTarget $row
}
function Debug-Disable([int]$ListenPort) {
    $row=Debug-Menu
    if((Entry-NodeText $row.node) -cne "Live Debug: Enabled (127.0.0.1:$ListenPort)") {throw 'Disable requires the actual current native endpoint.'}
    Entry-ClickTarget $row;Debug-Disabled;Debug-Closed $ListenPort
}
function Debug-Reserve {
    $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
    $listener.Server.ExclusiveAddressUse=$true;$listener.Start(1)
    return $listener
}
function Debug-ListenerCount([int]$ListenPort) {
    # Query the OS listener table, not an attempted TCP connection. A pending
    # ConnectAsync is not evidence that a port is closed on Windows.
    try {$listeners=[Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners()}
    catch {throw ('OS TCP listener-table query failed for 127.0.0.1:'+$ListenPort)}
    return @($listeners | Where-Object {$_.Port -eq $ListenPort -and $_.Address.Equals([Net.IPAddress]::Loopback)}).Count
}
function Debug-ListenerEvidence([int]$ListenPort,[int]$Samples,[long]$ElapsedMs,[int]$ObservedCount) {
    [ordered]@{endpoint="127.0.0.1:$ListenPort";port=$ListenPort;sample_count=$Samples;elapsed_ms=$ElapsedMs;observed_endpoint_count=$ObservedCount} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'listener-observations.jsonl') -Encoding utf8NoBOM
}
function Debug-Connect([int]$ListenPort) {
    # The same OS oracle must observe actual running endpoints positively,
    # preventing an empty/incorrectly filtered table from proving all closes.
    $listenerWatch=[Diagnostics.Stopwatch]::StartNew()
    $listenerCount=Debug-ListenerCount $ListenPort
    Debug-ListenerEvidence $ListenPort 1 $listenerWatch.ElapsedMilliseconds $listenerCount
    if($listenerWatch.ElapsedMilliseconds -ge 1500 -or $listenerCount -le 0) {throw 'OS listener table did not confirm the exact running loopback DAP endpoint within 1500 ms.'}
    $tcp=[Net.Sockets.TcpClient]::new();$tcp.NoDelay=$true
    try {
        $task=$tcp.ConnectAsync([Net.IPAddress]::Loopback,$ListenPort)
        if(!$task.Wait(1500)) {throw 'Loopback DAP connection exceeded 1500 ms.'}
        # PowerShell sees the runtime Task<VoidTaskResult> awaiter, whose
        # GetResult() can emit a boxed VoidTaskResult into this function's
        # pipeline. Only the DAP connection object may be returned.
        $null=$task.GetAwaiter().GetResult()
        $stream=$tcp.GetStream();$stream.ReadTimeout=2000;$stream.WriteTimeout=2000
        return [pscustomobject]@{tcp=$tcp;stream=$stream;seq=0;pending=[Collections.Generic.List[object]]::new()}
    } catch {$tcp.Dispose();throw 'Loopback DAP connection failed within its finite deadline.'}
}
function Debug-Closed([int]$ListenPort) {
    $deadline=[Diagnostics.Stopwatch]::StartNew();$samples=0;$listenerCount=0
    do {
        Check-Process
        $listenerCount=Debug-ListenerCount $ListenPort;$samples++
        if($deadline.ElapsedMilliseconds -ge 1500) {break}
        if($listenerCount -eq 0) {Debug-ListenerEvidence $ListenPort $samples $deadline.ElapsedMilliseconds $listenerCount;return}
        Start-Sleep -Milliseconds 25
    } while($deadline.ElapsedMilliseconds -lt 1500)
    Debug-ListenerEvidence $ListenPort $samples $deadline.ElapsedMilliseconds $listenerCount
    throw 'OS listener table did not confirm the exact loopback DAP endpoint absent within 1500 ms.'
}
function Debug-Send($Dap,[string]$Command,$Arguments=@{}) {
    if($Dap -isnot [pscustomobject] -or $null -eq $Dap.PSObject.Properties['seq'] -or $Dap.seq -isnot [int] -or $Dap.stream -isnot [Net.Sockets.NetworkStream]) {
        $type=$(if($null -eq $Dap){'<null>'}else{$Dap.GetType().FullName})
        $keys=$(if($null -eq $Dap){'<none>'}else{@($Dap.PSObject.Properties.Name) -join ','})
        throw ('Invalid DAP connection shape: type='+$type+'; property_names='+$keys)
    }
    $Dap.seq++
    $body=[Text.Encoding]::UTF8.GetBytes((@{seq=$Dap.seq;type='request';command=$Command;arguments=$Arguments} | ConvertTo-Json -Depth 10 -Compress))
    $header=[Text.Encoding]::ASCII.GetBytes("Content-Length: $($body.Length)`r`n`r`n")
    $Dap.stream.Write($header);$Dap.stream.Write($body);$Dap.stream.Flush()
    return $Dap.seq
}
function Debug-Read($Dap) {
    $deadline=[Diagnostics.Stopwatch]::StartNew();$header=[Text.StringBuilder]::new()
    while(!$header.ToString().EndsWith("`r`n`r`n")) {
        if($header.Length -ge 8192 -or $deadline.ElapsedMilliseconds -ge 3000) {throw 'DAP header exceeded its finite byte/time bound.'}
        $b=$Dap.stream.ReadByte();if($b -lt 0) {throw 'DAP peer closed before a complete frame.'};$null=$header.Append([char]$b)
    }
    if($header.ToString() -cnotmatch '^Content-Length: ([0-9]+)\r\n\r\n$') {throw 'DAP response had an invalid Content-Length frame.'}
    $length=[int]$Matches[1];if($length -le 0 -or $length -gt 1048576) {throw 'DAP response exceeded its finite payload limit.'}
    $bytes=[byte[]]::new($length);$read=0
    while($read -lt $length) {
        if($deadline.ElapsedMilliseconds -ge 3000) {throw 'DAP frame exceeded its three-second total read bound.'}
        $count=$Dap.stream.Read($bytes,$read,$length-$read);if(!$count) {throw 'DAP peer closed within response body.'};$read+=$count
    }
    $message=[Text.UTF8Encoding]::new($false,$true).GetString($bytes) | ConvertFrom-Json
    # Deliberately retain only protocol metadata, never DAP payloads or arguments.
    [ordered]@{phase=$phase;type=$message.type;command=$message.command;event=$message.event;request_seq=$message.request_seq;success=$message.success;payload_retained=$false} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'dap-metadata.jsonl') -Encoding utf8NoBOM
    return $message
}
function Debug-WaitMessage($Dap,[scriptblock]$Predicate) {
    for($i=0;$i -lt $Dap.pending.Count;$i++) {if(& $Predicate $Dap.pending[$i]) {$message=$Dap.pending[$i];$Dap.pending.RemoveAt($i);return $message}}
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    for($messages=0;$messages -lt 64 -and $deadline.ElapsedMilliseconds -lt 5000;$messages++) {
        Check-Process;$message=Debug-Read $Dap
        if(& $Predicate $message) {return $message}
        $Dap.pending.Add($message)
    }
    throw 'Expected DAP message did not arrive within finite frame/time bounds.'
}
function Debug-Response($Dap,[string]$Command,$Arguments=@{},[bool]$Success=$true) {
    $request=Debug-Send $Dap $Command $Arguments
    $reply=Debug-WaitMessage $Dap {param($m) $m.type -ceq 'response' -and $m.request_seq -eq $request -and $m.command -ceq $Command}
    if($null -eq $reply.PSObject.Properties['success'] -or $reply.success -cne $Success) {throw ('DAP '+$Command+' response success differs from the independent expectation.')}
    return $reply
}
function Debug-Authenticate([int]$ListenPort,[string]$Token,[bool]$Success=$true,[switch]$Keep,[switch]$StopOnEntry) {
    $dap=Debug-Connect $ListenPort;$retained=$false
    try {
        $null=Debug-Response $dap 'initialize' @{adapterID='aegisub';linesStartAt1=$true;columnsStartAt1=$true}
        $reply=Debug-Response $dap 'attach' @{token=$Token;stopOnEntry=[bool]$StopOnEntry} $Success
        if(!$Success -and $reply.message -cne 'attach requires a valid debug token') {throw 'Wrong-token attach did not report the actual authentication rejection.'}
        if($Success) {$null=Debug-WaitMessage $dap {param($m) $m.type -ceq 'event' -and $m.event -ceq 'initialized'}}
        if($Keep) {$retained=$true;return $dap}
        $null=Debug-Response $dap 'disconnect'
    } finally {if(!$retained) {$dap.tcp.Dispose()}}
}
function Debug-BusyFailure {
    $deadline=[Diagnostics.Stopwatch]::StartNew();$shell=$null;$firstObservation=$true;$lastObservation=$null
    do {
        Check-Process
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $mains=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Text -like 'AegisubGac |*' -and $_.Visible -and !$_.Enabled})
        if($mains.Count -eq 1) {
            $dialogs=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Text -ceq 'AegisubGac' -and $_.Owner -eq $mains[0].Handle -and $_.Visible -and $_.Enabled})
            if($dialogs.Count -eq 1) {
                $children=@([AttachmentShellInput]::Children($dialogs[0].Handle))
                $message=@($children | Where-Object {$_.Class -ceq 'Static' -and $_.Text -ceq 'Failed to enable automation debug mode. Check the configured debug port and token settings.'})
                # DisplayOK maps to native MB_OK, but the MessageBox return code
                # is not a child HWND ID contract. A sole confirmation button
                # may use IDCANCEL (2) to support Escape, while IDOK is 1.
                # Require the entire one-visible-button structure first, then
                # validate its actual identity; do not merely filter IDs 1/2.
                $visibleButtons=@($children | Where-Object {$_.Class -ceq 'Button' -and $_.Visible})
                $button=$null
                if($visibleButtons.Count -eq 1) {
                    $candidate=$visibleButtons[0]
                    if($candidate.Enabled -and $candidate.Parent -eq $dialogs[0].Handle -and $candidate.ProcessId -eq $session.Process.Id -and $candidate.Id -in @(1,2) -and ![string]::IsNullOrWhiteSpace($candidate.Text)) {$button=$candidate}
                }
                $lastObservation=Debug-Redact ([ordered]@{elapsed_ms=$deadline.ElapsedMilliseconds;dialog=$dialogs[0];owner=$mains[0];children=$children;exact_message_matches=$message.Count;visible_button_count=$visibleButtons.Count;confirmation_button_matches=[int]($null -ne $button);actual_child_id=$(if($visibleButtons.Count -eq 1){$visibleButtons[0].Id}else{$null});api_return_code_observed=$false} | ConvertTo-Json -Depth 8)
                if($firstObservation) {[IO.File]::WriteAllText((Join-Path $outputPath 'busy-port-native-observation-first.json'),$lastObservation,[Text.UTF8Encoding]::new($false));$firstObservation=$false}
                if($message.Count -eq 1 -and $null -ne $button) {$shell=@{dialog=$dialogs[0];owner=$mains[0];button=$button;message=$message[0];actual_child_id=$button.Id;api_return_code_observed=$false};break}
            }
        }
        Start-Sleep -Milliseconds 30
    } while($deadline.ElapsedMilliseconds -lt 5000)
    if($null -ne $lastObservation) {[IO.File]::WriteAllText((Join-Path $outputPath 'busy-port-native-observation-last.json'),$lastObservation,[Text.UTF8Encoding]::new($false))}
    if(!$shell) {throw 'Busy-port toggle did not expose its exact owned native error within five seconds.'}
    $shell | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'busy-port-owned-native-error.json') -Encoding utf8NoBOM
    [AttachmentShellInput]::Click($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.button.Handle,$shell.button.Id)
    $null=Entry-Wait {
        param($t)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $restored=@($tops | Where-Object {$_.Handle -eq $shell.owner.Handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible -and $_.Enabled})
        return !@($t.SubWindows).Count -and $restored.Count -eq 1 -and !@($tops | Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.Visible}).Count
    }
    Debug-Disabled
}
function Debug-DocumentFence {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($script:debugSource)) -cne $script:debugSourceBytes) {throw 'Live Debug Preferences changed complete original ASS bytes.'}
    $tree=Entry-Tree;$main=Entry-Window $tree;$handle=$session.ValidateEntryWindow($main.windowId)
    if($main.title -cne 'AegisubGac | baseline.ass' -or @($tree.SubWindows).Count -or @([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $handle -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled}).Count -ne 1) {throw 'Preferences did not restore the same enabled document owner without dirty state.'}
    foreach($body in @('Alpha','beta Alpha','é 🌏','Delta')) {if(!@(Entry-Nodes $main | Where-Object {(Entry-NodeText $_.node) -ceq $body}).Count) {throw 'Live Debug Preferences lost a source event from the actual grid.'}}
    Entry-Key 'Ctrl+S';$null=Entry-Tree
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($script:debugBaseline)) -cne $script:debugBaselineBytes) {throw 'Preferences changed complete serialized events/styles/extradata/attachments/project references.'}
    Debug-ForeignFence
    return $tree
}
function Debug-Macro([int]$ListenPort,[string]$Token) {
    $dap=Debug-Authenticate $ListenPort $Token -Keep -StopOnEntry
    try {
        $null=Debug-Response $dap 'configurationDone'
        Entry-ClickTarget (Debug-Menu 'Live Debug fixture')
        $stopped=Debug-WaitMessage $dap {param($m) $m.type -ceq 'event' -and $m.event -ceq 'stopped'}
        if($stopped.body.reason -cne 'entry' -or $stopped.body.threadId -le 0) {throw 'Real Lua macro did not stop at authenticated DAP entry.'}
        $stack=Debug-Response $dap 'stackTrace' @{threadId=$stopped.body.threadId}
        if(!@($stack.body.stackFrames | Where-Object {$_.source.path -like '*live-debug.lua' -and $_.line -gt 0}).Count) {throw 'Real Lua DAP stack did not identify the autoload source and source line.'}
        $null=Debug-Response $dap 'continue' @{threadId=$stopped.body.threadId}
        # One attach supports multiple invocations. A macro ends its thread,
        # while terminated belongs to disabling the live-debug service itself.
        $null=Debug-WaitMessage $dap {param($m) $m.type -ceq 'event' -and $m.event -ceq 'thread' -and $m.body.reason -ceq 'exited' -and $m.body.threadId -eq $stopped.body.threadId}
        $tree=Entry-Body 'Alpha [debugged]'
        Entry-Evidence 'EntryLiveDebugAuthenticatedLuaStopsResumesAndPublishesRealEdit' $tree
        $null=Debug-Response $dap 'disconnect'
    } finally {$dap.tcp.Dispose()}
    Entry-Key 'Ctrl+Z';$null=Entry-Body 'Alpha';$null=Debug-DocumentFence
}
function Debug-Cleanup {
    # Caller invokes this only after disposing the active child, including failure.
    Clear-LiveDebugProfileToken $outputPath
    $leaks=@()
    foreach($file in Get-ChildItem -LiteralPath $outputPath -Recurse -File) {
        $bytes=[IO.File]::ReadAllBytes($file.FullName)
        $text=[Text.Encoding]::UTF8.GetString($bytes)
        foreach($secret in $script:debugSecrets) {if($secret -and $text.Contains($secret)) {$leaks+=[IO.Path]::GetRelativePath($outputPath,$file.FullName);break}}
    }
    $result.credential_safety=[ordered]@{controls_redacted_before_write=$script:debugRedactedControls;io_payloads_retained=$false;dap_payloads_retained=$false;profile_token_scrubbed_after_process_disposal=$true;retained_raw_secret_file_count=$leaks.Count}
    if($leaks.Count) {
        # Never leave the offending evidence behind, even though this is a failure.
        foreach($relative in $leaks) {$path=Join-Path $outputPath $relative;[IO.File]::WriteAllText($path,(Debug-Redact ([IO.File]::ReadAllText($path))),[Text.UTF8Encoding]::new($false))}
        throw 'Raw credential safety scan failed; offending retained text has been redacted.'
    }
}
function Entry-Scenario {
    $tokenA=[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(24))
    $tokenB=[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(24))
    $wrong=[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(24))
    $script:debugSecrets=@($tokenA,$tokenB,$wrong)
    $autoload=Join-Path $outputPath 'autoload';$null=New-Item -ItemType Directory -Path $autoload
    @'
script_name = "Live Debug E2E"
script_description = "Native menu and authenticated DAP fixture"
aegisub.register_macro("Live Debug fixture", "Publish one reversible debug edit", function(subs, selected)
  for i = 1, #subs do
    local line = subs[i]
    if line.class == "dialogue" and not line.comment then
      line.text = line.text .. " [debugged]"
      subs[i] = line
      aegisub.set_undo_point("Live Debug fixture")
      return selected
    end
  end
  error("No actual dialogue in debug fixture")
end)
'@ | Set-Content (Join-Path $autoload 'live-debug.lua') -Encoding utf8NoBOM
    $config=@{App=@{Language='en_US';'First Start'=$false;'Save UI State'=$true;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Automation=@{Debug=@{'Listen Port'=0;'Require Token'=$true;Token=$tokenA};'Lua Workspace'=@{'Enable LuaLS'=$false;Editor=@{'Font Size'=17}}};Path=@{Last=@{Subtitles=$outputPath};Automation=@{Autoload=$autoload}};Player=@{Audio=@{OSS=@{Device='live-debug-unported-device'}}}}
    $config | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"]}}')
    $script:debugSource=Join-Path $outputPath 'document.ass';$script:debugBaseline=Join-Path $outputPath 'baseline.ass'
    $source=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/attachment-manager.ass.in'))
    $source=$source.Replace('1,2,3,fx-a,Alpha','1,2,3,fx-a,{=0}Alpha')
    $source+="`n[Aegisub Project Garbage]`nExport Filters: live-debug-export`nExport Encoding: UTF-8`nLast Style Storage: LiveDebugStyles`nSecondary Subtitles File: secondary.ass`n`n[Aegisub Extradata]`nData: 0,debug.key,eopaque unicode Ω`n`n[Fonts]`nfontname: LiveDebug.bin`n!!!!`n"
    [IO.File]::WriteAllText($debugSource,$source,[Text.UTF8Encoding]::new($false));$script:debugSourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($debugSource))
    $null=Debug-Start 'first';Entry-Picker $debugSource;$null=Entry-Body 'Alpha'
    Entry-Picker $debugBaseline -SaveAs;$null=Entry-Body 'Alpha' -FileName 'baseline.ass'
    $null=Entry-Wait {param($t) Test-Path -LiteralPath $debugBaseline}
    $script:debugBaselineBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($debugBaseline))
    $baselineText=[IO.File]::ReadAllText($debugBaseline)
    if(@($baselineText -split '\r?\n' | Where-Object {$_ -match '^Style:'}).Count -ne 3 -or @($baselineText -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'}).Count -ne 8 -or $baselineText -cnotmatch '(?m)^Data: 0,debug\.key,' -or $baselineText -cnotmatch '(?m)^fontname: LiveDebug\.bin\r?$' -or $baselineText -cnotmatch '(?m)^Export Filters: live-debug-export\r?$') {throw 'Real entry baseline did not retain independent complex ASS styles/events/used extradata/attachment/project-reference sentinels.'}
    $null=Entry-Preferences;Entry-Page 'Automation'
    Debug-Options 0 $tokenA
    $null=Entry-FormReadback 'Listen port (0 = auto)' '0'
    # Normalize initial defaults once so exact outside-option comparisons have a stable store.
    Entry-Click 'OK' 'Preferences';$null=Entry-Wait {param($t) !@($t.SubWindows).Count}
    $outside=Debug-OutsideOptions
    $null=Entry-Preferences;Entry-Page 'Automation'
    $before=Debug-ConfigBytes
    foreach($invalid in @('-1','65536','bad','2147483648')) {
        Entry-Form 'Listen port (0 = auto)' $invalid
        $null=Debug-InvalidPort $invalid
        Entry-Click 'Apply' 'Preferences';$null=Debug-InvalidPort $invalid
        if((Debug-ConfigBytes) -cne $before) {throw 'Invalid port input changed complete committed option bytes.'}
    }
    Debug-Apply 65535 $tokenA;Debug-Apply 0 $tokenA
    $null=Entry-ClosePreferences
    if((Debug-OutsideOptions) -cne $outside) {throw 'Live Debug Apply changed an option outside its exact three keys.'}
    Entry-Evidence 'EntryLiveDebugPortBoundariesAndInvalidPartitionsPreserveForeignOptions' (Debug-DocumentFence)
    Debug-Enable;$portA=Debug-Endpoint
    Debug-Authenticate $portA $wrong $false;Debug-Authenticate $portA $tokenA
    Entry-Evidence 'EntryLiveDebugAutoPortAcceptsCorrectTokenAndRejectsWrongToken' (Entry-Tree) -Image
    $reservation=Debug-Reserve;$portB=$reservation.LocalEndpoint.Port;$reservation.Stop()
    $null=Entry-Preferences;Entry-Page 'Automation';Debug-Apply $portB $tokenB;$null=Entry-ClosePreferences
    $null=Debug-Endpoint $portA;Debug-Authenticate $portA $tokenB $false;Debug-Authenticate $portA $tokenA;Debug-Closed $portB
    Entry-Evidence 'EntryLiveDebugApplyDoesNotRestartOrRetokenActiveListener' (Debug-DocumentFence)
    Debug-Disable $portA;Debug-Enable;$null=Debug-Endpoint $portB
    Debug-Authenticate $portB $tokenA $false;Debug-Authenticate $portB $tokenB
    Entry-Evidence 'EntryLiveDebugDisableReenableAdoptsNewPortAndToken' (Entry-Tree)
    $null=Entry-Preferences;Entry-Page 'Automation';$before=Debug-ConfigBytes
    Debug-Form 0 $wrong
    $null=Debug-TokenReadback $wrong 'enabled-positive' # Enabled typing really edited the field.
    Entry-ClickTarget (Entry-Field 'Require attach token' -Kind 'CheckBox')
    $field=Debug-TokenReadback $wrong 'disabled-before-probe'
    Entry-ClickTarget $field
    # No Ctrl+A/modifiers: when disabled, focus remains on the checkbox and a
    # plain letter cannot mutate another editor. If still enabled, it changes
    # the credential and fails the exact readback below.
    $null=Entry-Request 'IO' $field.window.windowId '!Type:Z'
    $null=Debug-TokenReadback $wrong 'disabled-after-probe'
    $null=Entry-FormReadback 'Listen port (0 = auto)' '0'
    $null=Entry-ClosePreferences
    if((Debug-ConfigBytes) -cne $before) {throw 'Cancel with pending require-token=false changed complete options.'}
    Debug-Options $portB $tokenB;$null=Debug-Endpoint $portB;Debug-Authenticate $portB $wrong $false;Debug-Authenticate $portB $tokenB
    Entry-Evidence 'EntryLiveDebugCancelDiscardsPendingPortTokenAndDisabledAuthentication' (Debug-DocumentFence)
    Debug-Macro $portB $tokenB
    Debug-Disable $portB
    $busy=Debug-Reserve
    try {
        $busyPort=$busy.LocalEndpoint.Port
        $null=Entry-Preferences;Entry-Page 'Automation';Debug-Apply $busyPort $tokenB;$null=Entry-ClosePreferences
        $busyEndpoint=$busy.LocalEndpoint;$busyBound=$busy.Server.IsBound;$busyExclusive=$busy.Server.ExclusiveAddressUse;$busyCount=Debug-ListenerCount $busyPort
        [ordered]@{endpoint=[string]$busyEndpoint;port=$busyPort;bound=$busyBound;exclusive_address_use=$busyExclusive;observed_endpoint_count=$busyCount} | ConvertTo-Json -Compress | Set-Content (Join-Path $outputPath 'busy-port-reservation.json') -Encoding utf8NoBOM
        if(!$busyBound -or !$busyExclusive -or !$busyEndpoint.Address.Equals([Net.IPAddress]::Loopback) -or $busyEndpoint.Port -ne $busyPort -or $busyCount -ne 1) {throw 'Busy-port oracle lacks its exact exclusively bound loopback listener before enabling.'}
        Debug-Enable;Debug-BusyFailure
        if(!$busy.Server.IsBound -or $busy.LocalEndpoint.Port -ne $busyPort) {throw 'Busy-port oracle lost its exclusive bound listener.'}
        Entry-Evidence 'EntryLiveDebugBusyPortReportsOwnedBoundedFailureWithoutEnabling' (Debug-DocumentFence)
    } finally {$busy.Stop()}
    $reservation=Debug-Reserve;$persistPort=$reservation.LocalEndpoint.Port;$reservation.Stop()
    $null=Entry-Preferences;Entry-Page 'Automation';Debug-Form $persistPort $tokenA;Entry-Click 'OK' 'Preferences'
    $null=Entry-Wait {param($t) !@($t.SubWindows).Count};Debug-Options $persistPort $tokenA
    if((Debug-OutsideOptions) -cne $outside) {throw 'Live Debug OK changed unrelated options.'}
    Debug-Enable;$null=Debug-Endpoint $persistPort;Debug-Authenticate $persistPort $tokenB $false;Debug-Authenticate $persistPort $tokenA
    Entry-Evidence 'EntryLiveDebugOkPersistsAuthenticatedConfiguration' (Debug-DocumentFence)
    Entry-Stop;Debug-Closed $persistPort
    $null=Debug-Start 'second';Debug-Options $persistPort $tokenA;Debug-Disabled
    $null=Entry-Preferences;Entry-Page 'Automation';$null=Entry-FormReadback 'Listen port (0 = auto)' ([string]$persistPort);$null=Entry-ClosePreferences
    Entry-Picker $debugBaseline;$null=Entry-Body 'Alpha' -FileName 'baseline.ass'
    Debug-Enable;$null=Debug-Endpoint $persistPort;Debug-Authenticate $persistPort $tokenB $false;Debug-Authenticate $persistPort $tokenA
    Entry-Evidence 'EntryLiveDebugFreshProcessReadsOkPortTokenAndRetainsAuthentication' (Debug-DocumentFence) -Image
    $null=Entry-Preferences;Entry-Page 'Automation';$before=Debug-ConfigBytes;Entry-Form 'Listen port (0 = auto)' '0'
    Entry-RestoreDefaults 'No';$null=Entry-FormReadback 'Listen port (0 = auto)' '0'
    if((Debug-ConfigBytes) -cne $before) {throw 'Declined Restore changed committed config.'}
    Entry-RestoreDefaults 'Yes';Entry-Page 'Automation';Debug-Options 0 '';Debug-ForeignFence
    $null=Entry-FormReadback 'Listen port (0 = auto)' '0'
    $null=Entry-FormReadback 'Attach token (blank = auto-generate)' ''
    # The actual restored Preferences drawing is safe to capture: the token is
    # verified blank, while any Controls request still omits its composition.
    Entry-CaptureImage 'EntryLiveDebugRestoredSecurePreferences' (Entry-Tree) 'Preferences'
    $null=Entry-ClosePreferences
    # Restore, like Apply, updates options rather than the already-running service.
    $null=Debug-Endpoint $persistPort;Debug-Authenticate $persistPort $tokenB $false;Debug-Authenticate $persistPort $tokenA
    Entry-Evidence 'EntryLiveDebugRestoreNoPreservesAndYesPersistsSecureDefaultsWithoutRestart' (Debug-DocumentFence)
    Entry-Stop;Debug-Closed $persistPort
    $result.runtime_coverage=[ordered]@{real_entry_launches=2;lua_macro_debug_execution=$true;authenticated_listeners_only=$true;dap_transport='actual loopback TCP Content-Length framing';normal_exit_listener_closure=$true;default_blank_token_listener_started=$false}
}
