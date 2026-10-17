#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [switch] $CaptureDialogs,
    [ValidateRange(1024, 65535)] [int] $Port = 8888,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
$Scenario = 'styling-assistant'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-styling-assistant-'
    $RunDirectory = Join-Path $artifactsPath ($prefix + $Transport + '-' + [Guid]::NewGuid().ToString('N'))
    foreach ($name in @('', 'profile', 'profile/AppData/Roaming', 'profile/AppData/Local', 'temp')) {
        New-Item -ItemType Directory -Path (Join-Path $RunDirectory $name) -Force | Out-Null
    }
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = Join-Path $PSHOME 'pwsh.exe'
    $start.WorkingDirectory = $repo
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($argument in @('-NoLogo', '-NoProfile', '-NonInteractive', '-File', $PSCommandPath,
            '-Executable', $executablePath, '-ArtifactsRoot', $artifactsPath,
            '-Port', [string]$Port, '-RunDirectory', $RunDirectory, '-Worker')) {
        $start.ArgumentList.Add($argument)
    }
    if ($CaptureDialogs) { $start.ArgumentList.Add('-CaptureDialogs') }
    foreach ($pair in @(@('APPDATA', 'profile/AppData/Roaming'), @('LOCALAPPDATA', 'profile/AppData/Local'),
            @('USERPROFILE', 'profile'), @('TEMP', 'temp'), @('TMP', 'temp'))) {
        $start.Environment[$pair[0]] = Join-Path $RunDirectory $pair[1]
    }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $timedOut = $false
    $exitCode = -1
    $started = $false
    try {
        if (!$process.Start()) { throw 'Could not start the automation supervisor worker.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit(85000)) {
            $timedOut = $true
            $process.Kill($true)
            if (!$process.WaitForExit(3000)) { throw 'Timed-out automation process tree did not terminate.' }
        }
        $exitCode = $process.ExitCode
        if (!$stdout.Wait(1000) -or !$stderr.Wait(1000)) { throw 'Collecting automation output exceeded its deadline.' }
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'), $stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'), $stderr.Result)
    } finally {
        if ($started -and !$process.HasExited) { $process.Kill($true); $null = $process.WaitForExit(3000) }
        $process.Dispose()
        [ordered]@{
            status = $(if (!$timedOut -and $exitCode -eq 0) { 'passed' } else { 'failed' })
            transport = $Transport; scenario = $Scenario; worker_exit_code = $exitCode; timed_out = $timedOut
            timeout_seconds = 90; request_timeout_seconds = 5
            elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
            isolated_inactive_desktop = $true; global_input = $false; real_clipboard = $false
        } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
    }
    Write-Output ('Automation artifacts: ' + [IO.Path]::GetRelativePath($repo, $RunDirectory))
    if ($timedOut -or $exitCode -ne 0) { throw 'Automation trial failed; inspect fixture-result.txt, result.json and stderr.log.' }
    return
}
$outputPath = [IO.Path]::GetFullPath($RunDirectory, $repo)
if (!$outputPath.StartsWith($artifactsPath.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) { throw 'Worker outputs must stay inside the requested artifacts directory.' }
$source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
$definitions = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if ($definitions.Count -ne 1) { throw 'Existing private-desktop helper could not be located unambiguously.' }
Add-Type -TypeDefinition $definitions[0].Groups['code'].Value
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/styling_assistant.ass.in' -Destination (Join-Path $outputPath 'input.ass')
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "http $Port")
$session = $null
$handler = [Net.Http.HttpClientHandler]::new()
$handler.UseProxy = $false
$client = [Net.Http.HttpClient]::new($handler)
$client.Timeout = [TimeSpan]::FromSeconds(5)
$base = "http://localhost:$Port/Automation/AegisubColourFixture"
$script:requestNumber = 0
$watch = [Diagnostics.Stopwatch]::StartNew()
$result = [ordered]@{ status = 'failed'; transport = $Transport; scenario = $Scenario; assertions = @(); normal_exit = $false }

function Read-SharedText([string] $Path) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
        [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Check-Process {
    if ($watch.Elapsed.TotalSeconds -ge 75) { throw 'Automation worker exceeded its bounded scenario deadline.' }
    if ($session.Process.HasExited) {
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$session.WaitForExit(1); observed_process_id=$session.Process.Id} | ConvertTo-Json))
        $failure = Join-Path $outputPath 'fixture-result.txt'
        if (Test-Path -LiteralPath $failure) { throw (Read-SharedText $failure) }
        throw 'Automation fixture exited before completing the scenario.'
    }
}
function Wait-State([scriptblock] $Predicate) {
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $published = Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File |
            Sort-Object Name -Descending | Select-Object -First 1
        if ($published) {
            $state = (Read-SharedText $published.FullName) | ConvertFrom-Json
            if (& $Predicate $state) { return $state }
        }
        Start-Sleep -Milliseconds 16
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Observed fixture state did not reach the required condition within five seconds.'
}
function Request([string] $Operation, [string] $WindowId = '', [string] $Command = '') {
    Check-Process
    $script:requestNumber++
    $number = $script:requestNumber
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    if ($Operation -eq 'Controls') { $response = $client.GetAsync("$base/Controls").GetAwaiter().GetResult() }
    else {
        $suffix = $(if ($WindowId) { "/$WindowId" } else { '' })
        $content = [Net.Http.ByteArrayContent]::new([Text.Encoding]::UTF8.GetBytes($Command))
        $content.Headers.TryAddWithoutValidation('Content-Type', 'application/json; charset=utf8') | Out-Null
        try { $response = $client.PostAsync("$base/IO$suffix", $content).GetAwaiter().GetResult() }
        finally { $content.Dispose() }
    }
    try {
        if (!$response.IsSuccessStatusCode) { throw "Automation HTTP returned $([int]$response.StatusCode)." }
        $bytes = $response.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult()
        $body = [Text.Encoding]::UTF8.GetString($bytes)
    } finally { $response.Dispose() }
    [IO.File]::WriteAllText((Join-Path $outputPath "request-$number-response.txt"), $body)
    [ordered]@{ sequence = $number; transport = $Transport; operation = $Operation; window_id = $WindowId;
        command = $Command; elapsed_ms = $deadline.Elapsed.TotalMilliseconds; response_file = "request-$number-response.txt" } |
        ConvertTo-Json -Compress | Add-Content -LiteralPath (Join-Path $outputPath 'requests.jsonl') -Encoding utf8NoBOM
    if ($Operation -eq 'IO' -and $body -cne 'Queued') { throw "Native automation IO rejected the command: $body" }
    return $body
}
function Window-Id([bool] $Picker, $ExpectedBounds = $null, $WindowTitle = $null, [bool] $CompositionOnly = $false) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $title = 'Automation styling-assistant owner'
    if ($null -ne $WindowTitle) { $title = $WindowTitle }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { $_.title -ceq $title })
    if ($matches.Count -ne 1 -or !$matches[0].windowId -or !$matches[0].composition) { throw 'Actual tree did not uniquely expose the requested native window.' }
    if ($ExpectedBounds) {
        $pending = [Collections.Generic.Stack[object]]::new()
        $pending.Push($matches[0].composition)
        $found = $false
        while ($pending.Count) {
            $node = $pending.Pop()
            $b = $node.bounds
            if (($node.control -or $CompositionOnly) -and $b.x1 -eq $ExpectedBounds.x1 -and $b.y1 -eq $ExpectedBounds.y1 -and
                $b.x2 -eq $ExpectedBounds.x2 -and $b.y2 -eq $ExpectedBounds.y2) { $found = $true; break }
            foreach ($child in $node.children) { $pending.Push($child) }
        }
        if (!$found) { throw 'Actual control-tree bounds did not contain the observed target control geometry.' }
    }
    return [string]$matches[0].windowId
}
function Click([string] $Name) {
    $state = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $target = $state.targets.$Name
    $id = Window-Id $state.open $target.bounds $target.window_title
    $null = Request 'IO' $id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function Key([string] $Name, [string] $Key) {
    $s = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $id = Window-Id $s.open $s.targets.$Name.bounds $s.targets.$Name.window_title
    $null = Request 'IO' $id "!KeyPress:$Key"
}
function Text([string] $Name, [string] $Value) {
    Click $Name
    Key $Name 'Ctrl+A'
    $s = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $id = Window-Id $s.open $s.targets.$Name.bounds $s.targets.$Name.window_title
    if ($Value.Length) { $null = Request 'IO' $id "!Type:$Value" } else { $null = Request 'IO' $id '!KeyPress:Backspace' }
}

$wave = [IO.File]::Create((Join-Path $outputPath 'audio.wav'))
$writer = [IO.BinaryWriter]::new($wave)
try {
 $samples=48000*30; $bytes=$samples*2
 $writer.Write([Text.Encoding]::ASCII.GetBytes('RIFF')); $writer.Write([int]($bytes+36)); $writer.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
 $writer.Write([int]16); $writer.Write([int16]1); $writer.Write([int16]1); $writer.Write([int]48000); $writer.Write([int]96000); $writer.Write([int16]2); $writer.Write([int16]16)
 $writer.Write([Text.Encoding]::ASCII.GetBytes('data')); $writer.Write([int]$bytes); $writer.Write([byte[]]::new($bytes))
} finally { $writer.Dispose() }
$video=[IO.File]::Create((Join-Path $outputPath 'video.y4m'))
try {
 $header=[Text.Encoding]::ASCII.GetBytes("YUV4MPEG2 W64 H36 F24:1 Ip A1:1 C420jpeg`n");$video.Write($header)
 $marker=[Text.Encoding]::ASCII.GetBytes("FRAME`n");$frame=[byte[]]::new(3456)
 for($i=0;$i -lt 720;$i++) { $video.Write($marker);$video.Write($frame) }
} finally { $video.Dispose() }
$literalRows=@(
 'Dialogue: 2,0:00:01.00,0:00:04.00,Default,語り手,11,22,33,scroll up,{\u1}你好🌏\N日本語',
 'Comment: 5,0:00:05.00,0:00:08.00,Default,Reviewer,0,0,0,review,保留コメント',
 'Dialogue: 0,0:00:09.00,0:00:12.00,Default,Drawing,0,0,0,,{\p1}m 0 0 l 10 10{\p0}',
 'Dialogue: 3,0:00:13.00,0:00:16.00,Default,Selected,4,5,6,karaoke,{\k20}甲🌙乙',
 'Dialogue: 0,0:00:17.00,0:00:20.00,Default,Untouched,7,8,9,,Tail')
function Assert-Events($State,[string[]] $Styles) {
 $expected=for($i=0;$i -lt 5;$i++) { $literalRows[$i].Replace(',Default,',','+$Styles[$i]+',') }
 if(($State.events -join "`n") -cne ($expected -join "`n")) { throw 'Independent complete ASS event oracle differs: styling changed an unexpected field or row.' }
 if($State.audio_error -or $State.video_error) { throw 'Production media adapter reported failure.' }
}
try {
 $session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
 $baseState=Wait-State { param($s) !$s.open -and $s.geometry_ready }
 Assert-Events $baseState @('Default','Default','Default','Default','Default')
 if(($baseState.selected -join ',') -cne '0,2,3' -or $baseState.active -ne 3 -or $baseState.modified) { throw 'Noncontiguous baseline differs.' }
 Click 'open'; $s=Wait-State { param($s) $s.open -and $s.geometry_ready }
 $script:normalStyleBackground=$s.style_background -join ','; $script:normalStyleForeground=$s.style_foreground -join ','; $script:normalStyleCaret=$s.style_caret_color -join ','
 if(!$s.owner_enabled -or $s.audio_enabled -or $s.video_enabled) { throw 'Modeless or unloaded-media contract differs.' }
 Click 'open'; $null=Wait-State {param($s) $s.open -and $s.generation -eq 1 }
 if($null -eq $s.style_caret_color) {throw 'Actual textbox documentElement caret cache is not observable; renderer/visual validation is required.'}
 Text 'styleName' 'Accent';$s=Wait-State {param($s) $s.style -ceq 'Accent' }
 Assert-Events $s @('Default','Default','Default','Default','Default')
 $beforeRevision=$s.revision;$releases=$s.key_releases;Key 'styleName' 'Shift+A'
 $s=Wait-State {param($s) $s.key_releases -gt $releases -and $s.revision -gt $beforeRevision -and $s.events[3] -cmatch ',Accent,' -and $s.style -ceq 'Accent' }
 Assert-Events $s @('Default','Default','Default','Accent','Default')
 if($s.active -ne 3 -or ($s.selected -join ',') -cne '0,2,3' -or !$s.can_undo -or !$s.modified) {throw 'Shift-A did not preview only the active line while preserving selection.'}
 $id=Window-Id $true $s.targets.styleName.bounds $s.targets.styleName.window_title
 $null=Request 'IO' $id '!Type:x';$s=Wait-State {param($s) $s.style -cmatch 'x' }
 Assert-Events $s @('Default','Default','Default','Accent','Default')
 Key 'styleName' 'Ctrl+Z';$s=Wait-State {param($s) !$s.can_undo -and $s.can_redo -and !$s.modified -and $s.style -ceq 'Accentx' }
 Assert-Events $s @('Default','Default','Default','Default','Default')
 if($s.active -ne 3 -or ($s.selected -join ',') -cne '0,2,3') {throw 'Undo of Shift-A preview did not restore the baseline selection.'}

 Text 'styleName' 'ac'; $s=Wait-State {param($s) $s.style -ceq 'Accent' }
 if(($s.style_selection -join ',') -cne '2,6') {throw 'Prefix completion did not select the exact UTF-16 suffix.'}
 $releases=$s.key_releases;Key 'styleName' 'Backspace'
 $s=Wait-State {param($s) $s.key_releases -gt $releases -and $s.style -ceq 'Accent' -and ($s.style_selection -join ',') -ceq '1,6' }
 $releases=$s.key_releases;Key 'styleName' 'Backspace'
 $s=Wait-State {param($s) $s.key_releases -gt $releases -and $s.style -ceq '' -and ($s.style_selection -join ',') -ceq '0,0' }
 Assert-Events $s @('Default','Default','Default','Default','Default')
 Text 'styleName' 'ac';$s=Wait-State {param($s) $s.style -ceq 'Accent' }

 Assert-Events $s @('Default','Default','Default','Default','Default')
 Key 'styleName' 'F8'; $s=Wait-State {param($s) $s.events[3] -cmatch ',Accent,' }
 Assert-Events $s @('Default','Default','Default','Accent','Default')
 if($s.active -ne 3 -or ($s.selected -join ',') -cne '0,2,3') { throw 'Preview changed selection or active row.' }
 $id=Window-Id $true $s.targets.styleName.bounds $s.targets.styleName.window_title
 $null=Request 'IO' $id '!Type:x'
 $s=Wait-State {param($s) $s.style -cmatch 'x' }
 Assert-Events $s @('Default','Default','Default','Accent','Default')
 Text 'styleName' 'Accent';$null=Wait-State {param($s) $s.style -ceq 'Accent' }
 Key 'styleName' 'Ctrl+Z';$s=Wait-State {param($s) !$s.can_undo -and $s.can_redo }
 Assert-Events $s @('Default','Default','Default','Default','Default')
 Key 'styleName' 'Ctrl+Y';$s=Wait-State {param($s) $s.can_undo -and !$s.can_redo }
 Assert-Events $s @('Default','Default','Default','Accent','Default')
 Text 'styleName' 'zzzz';$s=Wait-State {param($s) ($s.style_background -join ',') -ceq '255,108,108' -and ($s.style_foreground -join ',') -ceq '0,0,0' -and ($s.style_caret_color -join ',') -ceq '0,0,0' }
 Key 'styleName' 'F10';$null=Wait-State {param($s) $s.captureDone -eq 1 }
 $revision=$s.revision;$releases=$s.key_releases;Key 'styleName' 'Enter';$s=Wait-State {param($s) $s.key_releases -gt $releases -and $s.active -eq 3 -and $s.revision -eq $revision }
 Assert-Events $s @('Default','Default','Default','Accent','Default')
 $id=Window-Id $true $s.targets.styleName.bounds $s.targets.styleName.window_title
 $null=Request 'IO' $id '!Type:y';$null=Wait-State {param($s) $s.style -cmatch 'y' -and $s.active -eq 3 -and $s.revision -eq $revision }

 Text 'styleName' 'As';$null=Wait-State {param($s) $s.style -ceq 'Aside' -and ($s.style_background -join ',') -ceq $script:normalStyleBackground -and ($s.style_foreground -join ',') -ceq $script:normalStyleForeground -and ($s.style_caret_color -join ',') -ceq $script:normalStyleCaret }
 foreach($draft in @('zz','未知','z')) {
  Text 'styleName' $draft;$s=Wait-State {param($s) ($s.style_background -join ',') -ceq '255,108,108' -and ($s.style_foreground -join ',') -ceq '0,0,0' -and ($s.style_caret_color -join ',') -ceq '0,0,0' }
  $releases=$s.key_releases;Key 'styleName' 'F8';$s=Wait-State {param($s) $s.key_releases -gt $releases -and $s.active -eq 3 -and $s.revision -eq $revision }
  Assert-Events $s @('Default','Default','Default','Accent','Default')
  Text 'styleName' 'As';$s=Wait-State {param($s) $s.style -ceq 'Aside' -and ($s.style_background -join ',') -ceq $script:normalStyleBackground -and ($s.style_foreground -join ',') -ceq $script:normalStyleForeground -and ($s.style_caret_color -join ',') -ceq $script:normalStyleCaret }
 }

 Key 'styleName' 'F10';$null=Wait-State {param($s) $s.captureDone -eq 2 }
 Key 'styleName' 'Enter';$s=Wait-State {param($s) $s.active -eq 4 }
 Assert-Events $s @('Default','Default','Default','Aside','Default')
 Key 'styleName' 'PageUp';$s=Wait-State {param($s) $s.active -eq 3 -and $s.style -ceq 'Aside' }
 $id=Window-Id $true $s.targets.styleName.bounds $s.targets.styleName.window_title
 $null=Request 'IO' $id '!Type:x';$null=Wait-State {param($s) $s.style -cmatch 'x' }
 Text 'styleName' 'Aside';$null=Wait-State {param($s) $s.style -ceq 'Aside' }

 $s=Wait-State {param($s) $s.targets.style1 }
 $id=Window-Id $true $s.targets.style1.bounds $s.targets.style1.window_title $true
 $null=Request 'IO' $id "!LeftClick:$($s.targets.style1.center[0]),$($s.targets.style1.center[1])"
 $s=Wait-State {param($s) $s.events[3] -cmatch ',Accent,' }
 Assert-Events $s @('Default','Default','Default','Accent','Default')
 $id=Window-Id $true $s.targets.style2.bounds $s.targets.style2.window_title $true
 $null=Request 'IO' $id "!LeftDbClick:$($s.targets.style2.center[0]),$($s.targets.style2.center[1])"
 $s=Wait-State {param($s) $s.active -eq 4 }
 Assert-Events $s @('Default','Default','Default','Aside','Default')
 Key 'styleName' 'PageUp';$s=Wait-State {param($s) $s.active -eq 3 }
 Click 'currentLine';Key 'currentLine' 'Ctrl+A'
 $id=Window-Id $true $s.targets.currentLine.bounds $s.targets.currentLine.window_title
 $null=Request 'IO' $id '!Type:must not replace current line'
 $s=Wait-State {param($s) $s.current -ceq '{\k20}甲🌙乙' }
 Assert-Events $s @('Default','Default','Default','Aside','Default')
 Key 'styleName' 'F10';$null=Wait-State {param($s) $s.captureDone -eq 3 }
 foreach($kind in @('video','audio')) {
  Click ($kind+'Load');$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName -and $s.targets.fileOpen }
  Text 'fileName' $(if($kind -eq 'video'){'video.y4m'}else{'audio.wav'})
  Click 'fileOpen';$null=Wait-State {param($s) !$s.file_open -and $(if($kind -eq 'video'){$s.video_loaded}else{$s.audio_loaded}) }
  if($kind -eq 'video') {
   $s=Wait-State {param($s) $s.resolution_choice.open -and $s.geometry_ready -and $s.targets.resolutionChoiceList -and $s.targets.resolutionChoiceAccept }
   $s | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath 'video-layout-resolution-prompt.json') -Encoding utf8NoBOM
   if($s.owner_enabled -or $s.resolution_choice.title -cne 'LayoutRes not set' -or ($s.resolution_choice.items -join "`n") -cne "Set to video resolution`nNot now" -or $s.resolution_choice.selected -ne 0 -or !$s.resolution_choice.accept_enabled) {throw 'Real video LayoutRes prompt choices, default selection or modal owner disabling differ.'}
   if($s.script_info.LayoutResX.present -or $s.script_info.LayoutResY.present -or !$s.script_info.PlayResX.present -or !$s.script_info.PlayResY.present -or $s.script_info.PlayResX.value -cne '1280' -or $s.script_info.PlayResY.value -cne '720') {throw 'Video prompt unexpectedly changed the script resolution headers.'}
   Click 'resolutionChoiceList';Key 'resolutionChoiceList' 'End'
   $s=Wait-State {param($s) $s.resolution_choice.open -and $s.resolution_choice.selected -eq 1 -and $s.resolution_choice.accept_enabled }
   $captures=$s.captureDone
   Key 'resolutionChoiceList' 'F10';$s=Wait-State {param($s) $s.captureDone -eq ($captures+1) }
   $s | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath 'video-layout-resolution-not-now-selected.json') -Encoding utf8NoBOM
   Click 'resolutionChoiceAccept'
   $s=Wait-State {param($s) !$s.resolution_choice.open -and $s.owner_enabled -and $s.video_loaded }
   if($s.script_info.LayoutResX.present -or $s.script_info.LayoutResY.present -or !$s.script_info.PlayResX.present -or !$s.script_info.PlayResY.present -or $s.script_info.PlayResX.value -cne '1280' -or $s.script_info.PlayResY.value -cne '720') {throw 'Choosing Not now must retain missing LayoutRes and the original PlayRes headers.'}
   $s | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath 'video-layout-resolution-not-now-completed.json') -Encoding utf8NoBOM
  }
 }
 $s=Wait-State {param($s) $s.audio_loaded -and $s.video_loaded }
 if($s.video_provider -cne 'YUV4MPEG' -or $s.audio_provider -cne 'PCM') {throw 'Production real provider selection differs.'}
 Click 'open';$s=Wait-State {param($s) $s.audio_enabled -and $s.video_enabled -and $s.video_frame -eq 312 }
 Click 'playAudio';$null=Wait-State {param($s) $s.audio_playing -and $s.audio_playback -gt 0 }
 Click 'playVideo';$null=Wait-State {param($s) $s.playback_phase -ne 0 }
 Click 'stop';Click 'seekZero';$null=Wait-State {param($s) $s.video_frame -eq 0 }
 $s=Wait-State {param($s) $s.targets.ownerRow1 }
 $id=Window-Id $false $s.targets.ownerRow1.bounds $s.targets.ownerRow1.window_title $true
 $null=Request 'IO' $id "!LeftClick:$($s.targets.ownerRow1.center[0]),$($s.targets.ownerRow1.center[1])"
 $s=Wait-State {param($s) $s.active -eq 1 -and $s.video_frame -eq 0 }
 Click 'open';$s=Wait-State {param($s) $s.video_frame -eq 120 }
 Click 'autoSeek';Key 'styleName' 'PageDown';$s=Wait-State {param($s) $s.active -eq 2 -and $s.video_frame -eq 120 }
 Click 'autoSeek';Key 'styleName' 'PageDown';$s=Wait-State {param($s) $s.active -eq 3 -and $s.video_frame -eq 312 }
 Text 'styleName' 'Ac';$null=Wait-State {param($s) $s.style -ceq 'Accent' }
 $ownerBody='{\k20}修正🌙乙\Nowner draft'
 Text 'ownerBody' $ownerBody
 $s=Wait-State {param($s) $s.owner_body -ceq $ownerBody -and $s.current -ceq $ownerBody -and $s.style -ceq 'Accent' }
 Text 'ownerStart' '0:00:13.50';Text 'ownerEnd' '0:00:16.25'
 Key 'styleName' 'PageDown';$s=Wait-State {param($s) $s.active -eq 4 -and $s.grid_active -eq 4 -and $s.owner_body -ceq 'Tail' -and $s.owner_start -ceq '0:00:17.00' -and $s.owner_end -ceq '0:00:20.00' }
 $expected=@($literalRows);$expected[3]=$expected[3].Replace(',Default,',',Aside,');$expected[3]=$expected[3].Replace('0:00:13.00,0:00:16.00,Aside','0:00:13.50,0:00:16.25,Aside').Replace('{\k20}甲🌙乙',$ownerBody)
 if(($s.events -join "`n") -cne ($expected -join "`n")) {throw 'Owner draft navigation changed the wrong body/timing/metadata row.'}
 Key 'styleName' 'PageUp';$s=Wait-State {param($s) $s.active -eq 3 -and $s.grid_active -eq 3 -and $s.owner_body -ceq $ownerBody -and $s.owner_start -ceq '0:00:13.50' -and $s.owner_end -ceq '0:00:16.25' }
 Text 'styleName' 'Ac';Text 'ownerStart' '0:00:19.00'
 $s=Wait-State {param($s) !$s.style_enabled -and !$s.styles_enabled -and !$s.audio_enabled -and !$s.video_enabled -and $s.owner_start -ceq '0:00:19.00' -and $s.style -ceq 'Accent' }
 $revision=$s.revision;$events=$s.events -join "`n";$videoFrame=$s.video_frame;$playback=$s.audio_playback
 foreach($key in @('PageDown','PageUp','Enter','F8','End','Home')) {
  $releases=$s.key_releases;Key 'styleName' $key
  $s=Wait-State {param($s) $s.key_releases -gt $releases }
  if($s.active -ne 3 -or $s.grid_active -ne 3 -or $s.revision -ne $revision -or ($s.events -join "`n") -cne $events -or $s.owner_body -cne $ownerBody -or $s.owner_start -cne '0:00:19.00' -or $s.video_frame -ne $videoFrame -or $s.audio_playback -ne $playback) {throw 'Invalid owner timing escaped the Styling runtime/visible action gate.'}
 }
 Text 'ownerStart' '0:00:13.75'
 $s=Wait-State {param($s) $s.style_enabled -and $s.styles_enabled -and $s.style -ceq 'Accent' }
 Key 'styleName' 'Enter';$s=Wait-State {param($s) $s.active -eq 4 -and $s.grid_active -eq 4 -and $s.owner_body -ceq 'Tail' -and $s.owner_start -ceq '0:00:17.00' -and $s.owner_end -ceq '0:00:20.00' }
 $expected[3]=$expected[3].Replace('0:00:13.50,0:00:16.25,Aside','0:00:13.75,0:00:16.25,Accent')
 if(($s.events -join "`n") -cne ($expected -join "`n") -or $s.grid_text -notcontains 'Accent' -or $s.grid_revision -ne $s.revision) {throw 'Accept lost the requested style during timing prepare or failed actual grid projection.'}
 Key 'styleName' 'Ctrl+Z';$s=Wait-State {param($s) $s.active -eq 3 -and $s.grid_active -eq 3 -and $s.owner_body -ceq $ownerBody -and $s.owner_start -ceq '0:00:13.75' -and $s.owner_end -ceq '0:00:16.25' -and $s.owner_style -ceq 'Aside' }
 $expected[3]=$expected[3].Replace(',Accent,',',Aside,')
 if(($s.events -join "`n") -cne ($expected -join "`n")) {throw 'Undo did not restore preview authority and actual owner projection.'}
 Key 'styleName' 'PageDown';$s=Wait-State {param($s) $s.active -eq 4 -and $s.owner_body -ceq 'Tail' -and $s.grid_active -eq 4 }
 if(($s.events -join "`n") -cne ($expected -join "`n")) {throw 'Owner stale draft overwrote the next row after Undo/navigation.'}
 Key 'styleName' 'Esc';$null=Wait-State {param($s) !$s.open }
 $beforeReload=Wait-State {param($s) !$s.open -and $s.owner_enabled }
 Click 'reload';$s=Wait-State {param($s) $s.message_open -and $s.message_request_active -and $s.geometry_ready -and $s.targets.messageNo }
 $s | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath 'reload-associated-files-question.json') -Encoding utf8NoBOM
 if($s.owner_enabled -or $s.message_title -cne '(Un)Load files?' -or $s.message_text -cne "Do you want to load/unload the associated files?`n`nUnload audio`nUnload video" -or $s.message_created -ne ($beforeReload.message_created+1) -or $s.message_returned -ne $beforeReload.message_returned) {throw 'Reload did not present the real associated media unload question with modal owner disabling.'}
 $captures=$s.captureDone
 Key 'messageNo' 'F10';$null=Wait-State {param($s) $s.captureDone -eq ($captures+1) }
 Click 'messageNo';$s=Wait-State {param($s) !$s.message_open -and !$s.message_request_active -and $s.owner_enabled -and !$s.modified -and !$s.can_undo }
 if(!$s.audio_loaded -or !$s.video_loaded -or !$s.message_result_no -or $s.message_created -ne ($beforeReload.message_created+1) -or $s.message_returned -ne ($beforeReload.message_returned+1)) {throw 'Declining associated media unloading must restore the owner and preserve loaded audio and video.'}
 $s | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath 'reload-associated-files-no-completed.json') -Encoding utf8NoBOM
 Assert-Events $s @('Default','Default','Default','Default','Default')
 Click 'open';$s=Wait-State {param($s) $s.open -and $s.generation -eq 2 -and $s.style -ceq 'Default' }
 Key 'styleName' 'Esc';$null=Wait-State {param($s) !$s.open }
 Click 'finish';$exit=$session.WaitForExit(5000)
 if($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
 $saved=@(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
 if(($saved -join "`n") -cne ($literalRows -join "`n")) { throw 'Final ASS differs from independent complete literal oracle.' }
 $result.assertions=@('Modeless singleton and unloaded controls','Active-only metadata transaction with discontiguous selection, Unicode/tags/comments/drawing preservation','Case-insensitive prefix; actual pink/black invalid input and restored baseline background/foreground/caret; no-match refusal; preview/commit/advance and native-key printable suppression including Shift-A, nonsticky F8/PageUp/Return, suffix Backspace and three valid-invalid cycles','Undo/Redo, readonly current-line input and reload/reopen','Production workspace media factories, audio player, video seek and transport wiring','Native owner body/timing draft preservation; invalid timing visible/runtime gates; Next/Previous/Accept actual owner/grid projection and Undo authority','Native capture and complete independent saved ASS oracle')
 $result.assertions += 'VideoLayoutResPromptNativeNotNowRestoresOwnerAndPreservesHeaders'
 $result.assertions += 'ReloadAssociatedFilesNativeNoPreservesMediaAndCleanDocument'
 $result.status='passed';$result.normal_exit=$true
} catch { $result.error=$_.Exception.ToString();throw }
finally {
 $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds
 $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
 $client.Dispose();if($session){$session.Dispose()}
}
