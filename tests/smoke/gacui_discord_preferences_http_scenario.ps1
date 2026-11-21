function Initialize-DiscordFixture {
    $script:discordEndpoint='\\.\pipe\aegisub-discord-e2e-'+[Guid]::NewGuid().ToString('N')
    if($script:discordEndpoint -cnotmatch '^\\\\\.\\pipe\\aegisub-discord-e2e-[0-9a-f]{32}$') {throw 'Unsafe Discord endpoint.'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'discord-endpoint.txt'),$script:discordEndpoint)
    $script:discordCommandId=0
    $script:discordPeerGeneration=0
    $script:discordPeerProcess=$null
    if(!$Discord) {
        $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
        if(!$config.ContainsKey('Discord')) {
            $config.Discord=@{'Enabled'=$false;'Application ID'='1546931732245123245';'Application Name'='Aegisub';'Large Image Key'='aegisub'}
            $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
        }
        return
    }
    if(!(Test-Path -LiteralPath $DiscordPeer -PathType Leaf)) {throw 'Discord requires a built private IPC peer executable.'}
    $runLeaf=[IO.Path]::GetFileName($outputPath.TrimEnd([IO.Path]::DirectorySeparatorChar))
    $script:discordPeerDirectory=Join-Path ([IO.Directory]::GetParent($outputPath).FullName) ('discord-ipc/'+$runLeaf)
    $script:discordPeerRelativeDirectory=[IO.Path]::GetRelativePath($outputPath,$script:discordPeerDirectory).Replace('\','/')
    New-Item -ItemType Directory -Force $script:discordPeerDirectory | Out-Null
    [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'),'native preferences shortcut and capture')
    $hotkeySeed=if($DiscordLifecycle) {'{"Default":{"app/options":["Alt-O"],"edit/undo":["Ctrl-Z"],"subtitle/save/as":["Ctrl-Shift-S"]}}'} else {'{"Default":{"app/options":["Alt-O"]}}'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),$hotkeySeed)
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $config.Discord=@{'Enabled'=$true;'Application ID'='123456789012345678';'Application Name'='E2E Ω😀';'Large Image Key'='private_asset'}
    if(!$config.ContainsKey('App')) {$config.App=@{}}
    if(!$config.App.ContainsKey('Auto')) {$config.App.Auto=@{}}
    $config.App.Auto.Save=$false
    $config.App.Auto.'Save on Every Change'=$false
    $config.App.Auto.'Reload External Changes'=$true
    Copy-Item -LiteralPath (Join-Path $outputPath 'input.ass') -Destination (Join-Path $outputPath 'reconnect-Ω😀.ass')
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $script:discordPeerDirectory 'discord-commands.jsonl'),'')
}
function Discord-Evidence([string] $Id,$State) {
    $State | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    $result.assertions += $Id
}
function Discord-Capture([string] $EvidenceId,$State) {
    $before=$State.captureDone
    $State=Capture-Layout $State
    if($State.captureDone -ne ($before+1) -or $State.capture_native.source -cne 'direct2d-final-composition') {throw 'Discord page capture did not observe one actual native final composition.'}
    $source='preferences-'+$State.captureDone+'.bmp'
    $png=$EvidenceId+'.png'
    $pngPath=Join-Path $outputPath $png
    Use-PreferencesCaptureBitmap (Join-Path $outputPath $source) {
        param($bitmap)
        if($bitmap.Width -le 0 -or $bitmap.Height -le 0 -or $bitmap.Width -ne $State.capture_native.width -or $bitmap.Height -ne $State.capture_native.height) {throw 'Discord source capture dimensions differ from actual native texture.'}
        $pngStream=[IO.File]::Create($pngPath)
        try {
            $bitmap.Save($pngStream,[Drawing.Imaging.ImageFormat]::Png)
        } finally {
            $pngStream.Dispose()
        }
        if(!$result.Contains('screenshots')) {$result['screenshots']=@()}
        $result.screenshots += [ordered]@{case=$EvidenceId;image=$png;source_image=$source;state=$EvidenceId+'.json';width=$bitmap.Width;height=$bitmap.Height;source=$State.capture_native.source}
    }
    $bytes=[IO.File]::ReadAllBytes($pngPath)
    if($bytes.Length -lt 33 -or ([Convert]::ToHexString($bytes[0..7])) -cne '89504E470D0A1A0A') {throw 'Discord screenshot is not an actual generated PNG artifact.'}
    Discord-Evidence $EvidenceId $State
    return $State
}
function Discord-PeerState {
    if($script:discordPeerProcess.HasExited) {throw ('Private peer exited: '+$script:discordPeerProcess.ExitCode)}
    $path=Join-Path $script:discordPeerDirectory $script:discordPeerSnapshot
    if(!(Test-Path -LiteralPath $path)) {return $null}
    $stream=[IO.File]::Open($path,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader=[IO.StreamReader]::new($stream,[Text.Encoding]::UTF8)
    try {return $reader.ReadToEnd() | ConvertFrom-Json} finally {$reader.Dispose()}
}
function Discord-WaitPeer([scriptblock] $Predicate) {
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while($timer.Elapsed.TotalSeconds -lt 8) {
        if(!$script:discordFixtureClosed) {Check-Process}
        $p=Discord-PeerState
        if($null -ne $p -and (& $Predicate $p)) {return $p}
        Start-Sleep -Milliseconds 30
    }
    throw 'Private peer observation exceeded 8 seconds: 5-second Client retry plus 3-second protocol/observation margin.'
}
function Discord-StartPeer {
    if($script:discordPeerProcess) {throw 'Cannot start a second peer while its previous process is owned.'}
    ++$script:discordPeerGeneration
    $script:discordPeerSnapshot='discord-peer-'+$script:discordPeerGeneration+'.json'
    $script:discordCommandId=0
    [IO.File]::WriteAllText((Join-Path $script:discordPeerDirectory 'discord-commands.jsonl'),'')
    $start=[Diagnostics.ProcessStartInfo]::new((Resolve-Path -LiteralPath $DiscordPeer).Path)
    $start.WorkingDirectory=$script:discordPeerDirectory;$start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardError=$true;$start.RedirectStandardOutput=$true
    foreach($arg in @($script:discordEndpoint,'discord-commands.jsonl','discord-ipc.jsonl',$script:discordPeerSnapshot)) {$start.ArgumentList.Add($arg)}
    $script:discordPeerProcess=[Diagnostics.Process]::Start($start)
    $script:discordPeerError=$script:discordPeerProcess.StandardError.ReadToEndAsync()
    $script:discordPeerOutput=$script:discordPeerProcess.StandardOutput.ReadToEndAsync()
}
function Discord-Command([string] $Op) {
    ++$script:discordCommandId
    @{id=$script:discordCommandId;op=$Op} | ConvertTo-Json -Compress | Add-Content (Join-Path $script:discordPeerDirectory 'discord-commands.jsonl') -Encoding utf8NoBOM
    if($Op -ne 'shutdown') {return Discord-WaitPeer {param($p) $p.command_id -eq $script:discordCommandId}}
}
function Stop-DiscordPeer {
    if(!$script:discordPeerProcess) {return}
    try {
        if(!$script:discordPeerProcess.HasExited) {$null=Discord-Command 'shutdown';if(!$script:discordPeerProcess.WaitForExit(1500)) {$script:discordPeerProcess.Kill();$script:discordPeerProcess.WaitForExit(1500) | Out-Null}}
        ('Peer generation '+$script:discordPeerGeneration)+[Environment]::NewLine+$script:discordPeerError.GetAwaiter().GetResult() | Add-Content (Join-Path $script:discordPeerDirectory 'discord-peer-stderr.txt')
        $script:discordPeerOutput.GetAwaiter().GetResult() | Set-Content (Join-Path $script:discordPeerDirectory 'discord-peer-stdout.txt')
    } finally {$script:discordPeerProcess.Dispose();$script:discordPeerProcess=$null}
}
function Discord-Page {
    $null=Open-Preferences
    return Select-Preview 'discord' 2 'Discord'
}
function Discord-Set([bool] $Enabled,[string] $Id,[string] $Name,[string] $Asset) {
    $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    if($s.fields.discordEnabled -ne $Enabled) {Click 'discordEnabled'}
    Text 'discordApplicationId' $Id;Text 'discordApplicationName' $Name;Text 'discordLargeImageKey' $Asset
    return Wait-State {param($s) $s.fields.discordEnabled -eq $Enabled -and $s.fields.discordApplicationId -ceq $Id -and $s.fields.discordApplicationName -ceq $Name -and $s.fields.discordLargeImageKey -ceq $Asset}
}
function Discord-Without([string] $Raw) {
    $tree=$Raw | ConvertFrom-Json -AsHashtable
    foreach($key in @('Enabled','Application ID','Application Name','Large Image Key')) {$null=$tree.Discord.Remove($key)}
    return $tree | ConvertTo-Json -Depth 100 -Compress
}
function Discord-Config([bool] $Enabled,[string] $Id,[string] $Name,[string] $Asset,[string] $Scope) {
    $raw=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $tree=$raw | ConvertFrom-Json
    if($tree.Discord.Enabled -ne $Enabled -or $tree.Discord.'Application ID' -cne $Id -or $tree.Discord.'Application Name' -cne $Name -or $tree.Discord.'Large Image Key' -cne $Asset -or (Discord-Without $raw) -cne $Scope) {
        [IO.File]::WriteAllText((Join-Path $outputPath 'DiscordConfigScopeFailureAfter.json'),$raw)
        Preferences-ConfigDiff $script:discordConfigBeforeRaw $raw | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'DiscordConfigScopeFailureDiff.json') -Encoding utf8NoBOM
        throw 'Exact four Discord keys or unrelated configuration differ.'
    }
}
function Discord-Document($s) {
    return [ordered]@{events=$s.events;ids=$s.grid.document_ids;selected=$s.grid.selected;revision=$s.revision;committed=$s.committed_revision;modified=$s.modified;undo=$s.can_undo;redo=$s.can_redo;active=$s.active;anchor=$s.anchor;fields=$s.owner_fields;draft=$s.draft;source=$s.source} | ConvertTo-Json -Depth 30 -Compress
}
function Discord-Activity([string] $Details,[string] $Name,[string] $Asset,[long] $Start=0,[switch] $NewSession,[Parameter(Mandatory)][string] $EvidenceId) {
    $p=Discord-WaitPeer {param($p) $p.connected -and $p.last_connection -eq $p.connections -and $p.last -and $p.last.args.activity -and $p.last.args.activity.details -ceq $Details -and $p.last.args.activity.name -ceq $Name -and $(if($Asset) {$p.last.args.activity.assets.large_image -ceq $Asset} else {!$p.last.args.activity.PSObject.Properties['assets']})}
    $s=Wait-State {param($s) $s.options.discord.status -ceq 'Connected'}
    $a=$p.last.args.activity
    if($p.last.cmd -cne 'SET_ACTIVITY' -or $p.last.args.pid -ne $s.fixture_pid -or !$p.last.nonce -or $a.state -cnotmatch '^Aegisub running for [0-9]+h [0-9]+m$' -or !$a.timestamps.start -or $a.timestamps.PSObject.Properties['end']) {throw 'Real IPC command/PID/nonce/uptime/timer contract differs.'}
    if($Start -gt 0 -and $(if($NewSession) {$a.timestamps.start -le $Start} else {$a.timestamps.start -ne $Start})) {throw 'Subtitle session timer reset/preservation differs.'}
    $allowed=@('name','details','state','timestamps','assets','type')
    foreach($property in $a.PSObject.Properties.Name) {if($property -notin $allowed) {throw ('Private payload exposed unexpected property '+$property)}}
    if($a.details.Contains('/') -or $a.details.Contains('\') -or $a.details.Contains('Actor') -or $a.details.Contains('SECRET')) {throw 'IPC disclosed path, actor or subtitle content.'}
    Discord-Evidence ('DiscordActivity-'+$EvidenceId) $p
    return [long]$a.timestamps.start
}
function Discord-Open([string] $Name) {
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath($Name,$outputPath));Click 'fileAccept'
    return Wait-State {param($s) !$s.file_open -and !$s.loading -and $s.loaded -and $s.source -ceq $Name}
}
function Discord-Trace {
    $packets=@([IO.File]::ReadAllLines((Join-Path $script:discordPeerDirectory 'discord-ipc.jsonl')) | ForEach-Object {$_ | ConvertFrom-Json})
    $handshakes=@($packets | Where-Object {$_.direction -ceq 'receive' -and $_.opcode -eq 0})
    $expectedIds=@('123456789012345678')
    if(!$DiscordLifecycle) {$expectedIds+=@('123456789012345678','123456789012345678','123456789012345679')}
    if($DiscordLifecycle) {$expectedIds+=@('123456789012345678')}
    if($handshakes.Count -ne $expectedIds.Count) {throw 'Exact real handshake connection count differs.'}
    for($i=0;$i -lt $handshakes.Count;$i++) {
        if($handshakes[$i].payload.v -ne 1 -or $handshakes[$i].payload.client_id -cne $expectedIds[$i]) {throw 'Real handshake protocol version or normalized Application ID differs.'}
    }
    $pending=@{}
    $seen=@{}
    $unreachableClears=@()
    foreach($packet in $packets) {
        if($packet.PSObject.Properties['event']) {
            if($packet.event -cne 'terminal-clear-ack-unreachable' -or $packet.windows_error -notin @(109,232,233) -or !$packet.PSObject.Properties['activity'] -or $null -ne $packet.activity) {throw 'Unapproved protocol exception event.'}
            $key=[string]$packet.connection+':'+[string]$packet.nonce
            if(!$pending.ContainsKey($key)) {throw 'Terminal close error did not match an outstanding connection+nonce.'}
            $request=$pending[$key]
            if(!$request.payload.args.PSObject.Properties['activity'] -or $null -ne $request.payload.args.activity -or $packet.timestamp_ms -lt $request.timestamp_ms) {throw 'Terminal ACK exception did not correspond to a previously received null activity.'}
            $pending.Remove($key)
            $unreachableClears+=$packet
            continue
        }
        $utf8=[Text.Encoding]::UTF8.GetBytes([string]$packet.raw_payload)
        if($utf8.Length -ne $packet.length) {throw 'Preserved raw payload UTF8 byte length differs from the real header.'}
        $rawObject=[string]$packet.raw_payload | ConvertFrom-Json
        if((ConvertTo-Json -InputObject $rawObject -Depth 30 -Compress) -cne (ConvertTo-Json -InputObject $packet.payload -Depth 30 -Compress)) {throw 'Compact payload projection differs from preserved original JSON bytes.'}
        if($packet.length -gt 65536 -or $packet.header.Count -ne 8 -or [BitConverter]::ToUInt32([byte[]]$packet.header,0) -ne $packet.opcode -or [BitConverter]::ToUInt32([byte[]]$packet.header,4) -ne $packet.length -or $packet.timestamp_ms -le 0) {throw 'Real protocol header/size/timestamp evidence differs.'}
        if($packet.direction -ceq 'receive' -and $packet.opcode -eq 1) {
            $key=[string]$packet.connection+':'+[string]$packet.payload.nonce
            if($packet.payload.cmd -cne 'SET_ACTIVITY' -or !$packet.payload.nonce -or $seen.ContainsKey($key)) {throw 'Missing or repeated SET_ACTIVITY nonce within a connection.'}
            $seen[$key]=$true
            $pending[$key]=$packet
        }
        if($packet.direction -ceq 'send' -and $packet.opcode -eq 1 -and $packet.payload.cmd -ceq 'SET_ACTIVITY') {
            $key=[string]$packet.connection+':'+[string]$packet.payload.nonce
            if(!$pending.ContainsKey($key)) {throw 'ACK did not echo an outstanding real connection+nonce.'}
            $pending.Remove($key)
        }
    }
    if($pending.Count -ne 0) {throw 'Unacknowledged real SET_ACTIVITY packets.'}
    Discord-Evidence 'DiscordProtocolHeadersHandshakeIdsNonceAckAndPrivatePayloadTrace' ([ordered]@{packets=$packets.Count;application_ids=$expectedIds;trace=($script:discordPeerRelativeDirectory+'/discord-ipc.jsonl');maximum_payload=65536;snapshot=($script:discordPeerRelativeDirectory+'/'+$script:discordPeerSnapshot);terminal_clear_ack_close_events=$unreachableClears})
}
function Discord-Finish {
    $closing=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    $closingPeer=Discord-PeerState
    $closeHandle=$session.CloseDiscordOwner([string]$closing.targets.body.window_title)
    [ordered]@{event='NativeCloseQueued';source='owned-desktop-WM_SYSCOMMAND-SC_CLOSE';ownership_proof='held-private-SafeDesktop-DesktopName-and-repeated-EnumDesktopWindows-membership-PID-title-HWND-thread';fixture_pid=$closing.fixture_pid;window_title=$closing.targets.body.window_title;window_handle=$closeHandle} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'discord-native-close.jsonl') -Encoding utf8NoBOM
    if($closing.modified -or $closing.draft) {$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'}
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Native workspace close did not complete normally.'}
    $script:discordFixtureClosed=$true
    $closeEvents=@([IO.File]::ReadAllLines((Join-Path $outputPath 'discord-owner-window-closed.jsonl')) | ForEach-Object {$_ | ConvertFrom-Json})
    if($closeEvents.Count -ne 1 -or $closeEvents[0].event -cne 'WindowClosed' -or $closeEvents[0].fixture_pid -ne $closing.fixture_pid) {throw 'Native close did not record exactly one actual owner WindowClosed event.'}
    if($closing.options.discord.enabled) {
        $closedPeer=Discord-WaitPeer {param($p) $p.clears -gt $closingPeer.clears -and !$p.last.args.activity}
        Discord-Evidence 'DiscordEnabledNativeClosePublishesNewNullActivity' $closedPeer
    } else {
        $closedPeer=Discord-PeerState
        if($closedPeer.activities -ne $closingPeer.activities -or $closedPeer.last.args.activity) {throw 'Disabled native close published or restored an activity.'}
        Discord-Evidence 'DiscordDisabledNativeClosePreservesClearedActivityAndNormalExit' $closedPeer
    }
    $null=Discord-Command 'shutdown'
    if(!$script:discordPeerProcess.WaitForExit(2000) -or $script:discordPeerProcess.ExitCode -ne 0) {throw 'Private peer failed bounded normal shutdown.'}
    Discord-Trace
    $result.status='passed';$result.normal_exit=$true
}
function Run-Discord {
    foreach($unrelated in @('advanced-provider-mode.txt','audio-playback-mode.txt','audio-playback-observations.jsonl')) {
        if(Test-Path -LiteralPath (Join-Path $outputPath $unrelated)) {throw 'Discord scenario contains an unrelated continuous provider/audio observer mode.'}
    }
    $s=Wait-State {param($s) !$s.loaded -and $s.geometry_ready}
    if(!$s.discord_available -or $s.options.discord.status -cne 'Waiting for a subtitle session') {throw 'Enabled supported no-document session must not connect.'}
    Discord-StartPeer
    Start-Sleep -Milliseconds 6200
    $p=Discord-PeerState
    $s=Wait-State {param($s) !$s.loaded -and $s.options.discord.status -ceq 'Waiting for a subtitle session'}
    if($p.handshakes -ne 0 -or $p.connections -ne 0 -or $p.activities -ne 0 -or $p.connected) {throw 'No-document peer observed a connection, handshake or activity during a full natural retry window.'}
    Discord-Evidence 'DiscordNoDocumentDoesNotConnect' $p
    Stop-DiscordPeer
    $s=Discord-Open 'input.ass'
    $s=Wait-State {param($s) $s.options.discord.status -ceq 'Waiting for Discord'}
    Discord-Evidence 'DiscordMissingPeerWaitsWithoutRealDiscordFallback' $s
    Discord-StartPeer
    $start=Discord-Activity 'input.ass' 'E2E Ω😀' 'private_asset' -EvidenceId 'Initial'
    $null=Discord-Command 'ping';$p=Discord-WaitPeer {param($p) $p.pongs -eq 1};Discord-Evidence 'DiscordRealPingPong' $p
    if($DiscordLifecycle) {Run-DiscordLifecycle $start;return}
    Text 'body' 'SECRET private Unicode draft Ω😀';Text 'actor' 'SECRET Actor';Text 'start' '0:00:02.50'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.actor -ceq 'SECRET Actor'}
    $draft=Discord-Document $s
    $script:discordConfigBeforeRaw=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'DiscordConfigFullScopeBefore.json'),$script:discordConfigBeforeRaw)
    $scope=Discord-Without $script:discordConfigBeforeRaw
    $s=Discord-Page
    $s=Discord-Capture 'DiscordPageConnected' $s
    $invalidCases=[ordered]@{Empty='';Zero='0';PositiveSign='+123';NegativeSign='-123';LeadingWhitespace=' 123';TrailingWhitespace='123 ';Nondecimal='1a';Overflow='18446744073709551616'}
    foreach($invalidCase in $invalidCases.GetEnumerator()) {
        $invalid=[string]$invalidCase.Value
        $s=Discord-Set $true $invalid 'pending Ω😀' 'pending_asset'
        $s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.fields.accept_enabled -and $s.fields.validation_visible -and $s.fields.validation.Contains('Discord Application ID')}
        Discord-Config $true '123456789012345678' 'E2E Ω😀' 'private_asset' $scope
        if((Discord-Document $s) -cne $draft) {throw 'Invalid pending Discord settings changed complex owner draft.'}
        Discord-Evidence ('DiscordInvalid-'+$invalidCase.Key) $s
        if($invalidCase.Key -ceq 'Overflow') {$s=Discord-Capture 'DiscordPageInvalidOverflow' $s}
    }
    $s=Discord-Set $false '' 'disabled Ω😀' ''
    $s=Wait-State {param($s) !$s.fields.validation_visible -and $s.fields.apply_enabled -and $s.fields.accept_enabled}
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.discord.application_id -ceq ''}
    Discord-Config $false '' 'disabled Ω😀' '' $scope
    $null=Discord-WaitPeer {param($p) $p.clears -gt 0}
    $s=Discord-Set $false 'raw +invalid' 'disabled raw Ω😀' 'raw asset'
    $s=Wait-State {param($s) !$s.fields.validation_visible -and $s.fields.apply_enabled -and $s.fields.accept_enabled}
    Click 'accept';$s=Wait-State {param($s) !$s.open}
    Discord-Config $false 'raw +invalid' 'disabled raw Ω😀' 'raw asset' $scope
    Key 'body' 'Alt+O';$s=Wait-State {param($s) $s.open -and $s.layout_ready};$null=Select-Preview 'discord' 2 'Discord'
    $s=Discord-Set $true '000123456789012345678' 'Connected 新 Ω😀' 'unicode_asset'
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    Discord-Config $true '000123456789012345678' 'Connected 新 Ω😀' 'unicode_asset' $scope
    $null=Discord-Activity 'input.ass' 'Connected 新 Ω😀' 'unicode_asset' $start -EvidenceId 'ResumeLeadingZeros'
    $s=Discord-Set $true '123456789012345679' 'pending preserved Ω😀' ''
    $connections=(Discord-PeerState).connections
    $null=Discord-Command 'disconnect'
    $null=Discord-WaitPeer {param($p) $p.connections -gt $connections}
    $s=Wait-State {param($s) $s.fields.discordStatus -ceq 'Connected'}
    if($s.fields.discordApplicationName -cne 'pending preserved Ω😀' -or $s.fields.discordApplicationId -cne '123456789012345679' -or !$s.fields.apply_enabled -or (Discord-Document $s) -cne $draft) {throw 'Live status refresh overwrote pending settings or owner draft.'}
    Click 'cancel';$s=Wait-State {param($s) !$s.open};Discord-Config $true '000123456789012345678' 'Connected 新 Ω😀' 'unicode_asset' $scope
    $null=Discord-Page;$s=Discord-Set $true '123456789012345679' 'Second client Ω😀' ''
    $clear=(Discord-PeerState).clears;$connections=(Discord-PeerState).connections
    Click 'accept';$s=Wait-State {param($s) !$s.open}
    $null=Discord-WaitPeer {param($p) $p.clears -gt $clear -and $p.connections -gt $connections}
    $null=Discord-Activity 'input.ass' 'Second client Ω😀' '' $start -EvidenceId 'ApplicationIdSwitch'
    Discord-Config $true '123456789012345679' 'Second client Ω😀' '' $scope
    $s=Discord-Page;$s=Discord-Set $false 'uncommitted' 'Restore pending' 'pending'
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.fields.discordApplicationName -ceq 'Restore pending'}
    Discord-Config $true '123456789012345679' 'Second client Ω😀' '' $scope
    $restoreClears=(Discord-PeerState).clears
    $restoreScope=Without-LiveOptions ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -EditorPalette
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and !$s.fields.apply_enabled -and !$s.fields.discordEnabled}
    $restoredPeer=Discord-WaitPeer {param($p) $p.clears -gt $restoreClears -and !$p.last.args.activity}
    $s=Wait-State {param($s) $s.options.discord.status -ceq 'Disconnected'}
    Discord-Evidence 'DiscordRestorePublishesNewClearAndDisconnectedStatus' $restoredPeer
    $raw=Disk-Defaults
    $restoredScope=Without-LiveOptions $raw -EditorPalette
    if($restoredScope -cne $restoreScope) {
        Preferences-ConfigDiff $restoreScope $restoredScope | ConvertTo-Json -Depth 40 |
            Set-Content -LiteralPath (Join-Path $outputPath 'DiscordRestoreConfigScopeFailureDiff.json') -Encoding utf8NoBOM
        throw 'Restore changed configuration outside the editable Preferences scope.'
    }
    if((Discord-Document $s) -cne $draft) {throw 'Restore changed the document or pending editor draft.'}
    $s=Discord-Capture 'DiscordPageRestoredDefaults' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open};$s=Discord-Page
    if($s.fields.discordApplicationId -cne '1546931732245123245' -or $s.fields.discordApplicationName -cne 'Aegisub' -or $s.fields.discordLargeImageKey -cne 'aegisub') {throw 'Immediate Restore defaults did not survive Cancel/reopen.'}
    Discord-Evidence 'DiscordExactTransactionsRestoreDraftStatusAndHotkey' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}
    Discord-Finish
}
function Run-DiscordLifecycle([long] $Start) {
    $beforeEdit=Wait-State {param($s) $s.loaded -and $s.source -ceq 'input.ass' -and !$s.modified -and !$s.can_undo -and !$s.can_redo}
    $undoBindings=@($beforeEdit.hotkey_map | Where-Object {$_[0] -ceq 'Default' -and $_[1] -ceq 'edit/undo' -and $_[2] -ceq 'Ctrl-Z'})
    if($undoBindings.Count -ne 1) {throw 'Lifecycle requires its exact active native edit/undo Ctrl-Z binding.'}
    $saveAsBindings=@($beforeEdit.hotkey_map | Where-Object {$_[0] -ceq 'Default' -and $_[1] -ceq 'subtitle/save/as' -and $_[2] -ceq 'Ctrl-Shift-S'})
    if($saveAsBindings.Count -ne 1) {throw 'Lifecycle requires its exact active native subtitle/save/as Ctrl-Shift-S binding.'}
    $beforeEditEvents=$beforeEdit.events -join [char]10
    Start-Sleep -Milliseconds 1100
    Text 'body' 'SECRET committed edit Ω😀'
    $s=Wait-State {param($s) $s.modified -and $s.can_undo -and !$s.draft}
    Start-Sleep -Milliseconds 2200
    $null=Discord-Activity 'input.ass' 'E2E Ω😀' 'private_asset' $Start -EvidenceId 'Edit'
    Key 'body' 'Ctrl+Z';$s=Wait-State {param($s) !$s.modified -and $s.can_redo -and ($s.events -join [char]10) -ceq $beforeEditEvents}
    Start-Sleep -Milliseconds 2200
    $null=Discord-Activity 'input.ass' 'E2E Ω😀' 'private_asset' $Start -EvidenceId 'Undo'
    $saveAsOwner=Resolve-Target 'body'
    $null=Request 'IO' $saveAsOwner.id '!KeyDown:Ctrl+Shift+S'
    $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    $saveAsPicker=Resolve-Target 'fileName'
    $null=Request 'IO' $saveAsPicker.id '!KeyUp:Ctrl+Shift+S'
    Text 'fileName' 'saved-Ω😀.ass';Click 'fileAccept';$s=Wait-State {param($s) !$s.file_open -and $s.source -ceq 'saved-Ω😀.ass' -and !$s.modified}
    $null=Discord-Activity 'saved-Ω😀.ass' 'E2E Ω😀' 'private_asset' $Start -EvidenceId 'SaveAs'
    $raw=[IO.File]::ReadAllText((Join-Path $outputPath 'saved-Ω😀.ass')).Replace('A b, 😀—z!','SECRET external reload Ω😀')
    External-Write 'saved-Ω😀.ass' $raw
    $null=External-Prompt 'reload';Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and !$s.loading -and !$s.modified -and ($s.events -join [char]10).Contains('SECRET external reload Ω😀')}
    Start-Sleep -Milliseconds 2200
    $null=Discord-Activity 'saved-Ω😀.ass' 'E2E Ω😀' 'private_asset' $Start -EvidenceId 'ExternalReload'
    Start-Sleep -Milliseconds 1100
    Click 'newDocument';$s=Wait-State {param($s) $s.loaded -and !$s.source -and !$s.modified}
    $newStart=Discord-Activity 'Untitled subtitles' 'E2E Ω😀' 'private_asset' $Start -NewSession -EvidenceId 'New'
    Start-Sleep -Milliseconds 1100
    $s=Discord-Open 'input.ass';$opened=Discord-Activity 'input.ass' 'E2E Ω😀' 'private_asset' $newStart -NewSession -EvidenceId 'Open'
    Start-Sleep -Milliseconds 1100
    $connections=(Discord-PeerState).connections
    $null=Discord-Command 'disconnect'
    $s=Discord-Open 'reconnect-Ω😀.ass'
    $duringDisconnect=Discord-PeerState
    if($duringDisconnect.connections -ne $connections -or $duringDisconnect.connected) {throw 'Latest-document change was not completed inside the natural disconnected retry window.'}
    Discord-Evidence 'DiscordNativeOpenNewDocumentWhileDisconnectedBeforeRetry' $s
    $null=Discord-WaitPeer {param($p) $p.connections -gt $connections}
    $null=Discord-Activity 'reconnect-Ω😀.ass' 'E2E Ω😀' 'private_asset' $opened -NewSession -EvidenceId 'Reconnect'
    Discord-Evidence 'DiscordNativeNewOpenSaveAsReloadEditUndoReconnectLifecycle' $s
    Discord-Finish
}
