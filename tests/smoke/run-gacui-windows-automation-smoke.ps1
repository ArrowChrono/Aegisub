#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateSet('http', 'direct')] [string] $Transport = 'http',
    [ValidateSet('color', 'style', 'manager', 'font', 'font-tag-interior', 'resample', 'shift-times', 'font-collector','export','timeline','timeline-links','dummy-video','video-aspect','video-overscan','video-pan','media-recent','scenechange','scenechange-auto','associated-media','audio-open')] [string] $Scenario = 'color',
    [switch] $FontCatalog,
    [switch] $DecisionProbe,
    [switch] $CaptureDialogs,
    [ValidateRange(1024, 65535)] [int] $Port = 8888,
    [string] $SceneChangeVideo,
    [string] $AudioOpenVideo = 'tests/fixtures/media-workflow/multitrack.mkv',
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
if ($FontCatalog -and ($Scenario -cne 'font' -or $Transport -cne 'http' -or $DecisionProbe)) { throw 'FontCatalog requires the complete native HTTP font scenario.' }
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = $(if ($Scenario -eq 'color') { 'gacui-automation-' } else { 'gacui-automation-' + $Scenario + '-' })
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
            '-Transport', $Transport, '-Scenario', $Scenario, '-Port', [string]$Port, '-RunDirectory', $RunDirectory, '-Worker')) {
        $start.ArgumentList.Add($argument)
    }
    if ($Scenario -in @('scenechange','scenechange-auto','associated-media')) {
        if (!$SceneChangeVideo) { throw 'SceneChange requires an existing representative video fixture.' }
        $start.ArgumentList.Add('-SceneChangeVideo')
        $start.ArgumentList.Add((Resolve-Path -LiteralPath $SceneChangeVideo).Path)
    }
    if ($Scenario -eq 'audio-open') {
        $start.ArgumentList.Add('-AudioOpenVideo'); $start.ArgumentList.Add((Resolve-Path -LiteralPath $AudioOpenVideo).Path)
    }
    if ($FontCatalog) { $start.ArgumentList.Add('-FontCatalog') }
    if ($DecisionProbe) { $start.ArgumentList.Add('-DecisionProbe') }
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
    $workerDeadlineMs = $(if ($FontCatalog) { 155000 } elseif ($Scenario -eq 'export') { 175000 } elseif ($Scenario -eq 'scenechange') { 155000 } elseif ($Scenario -in @('scenechange-auto','associated-media')) { 225000 } elseif ($Scenario -eq 'audio-open') { 115000 } else { 85000 })
    try {
        if (!$process.Start()) { throw 'Could not start the automation supervisor worker.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit($workerDeadlineMs)) {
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
            timeout_seconds = $(if ($FontCatalog) { 160 } elseif ($Scenario -eq 'export') { 180 } elseif ($Scenario -eq 'scenechange') { 160 } elseif ($Scenario -in @('scenechange-auto','associated-media')) { 230 } elseif ($Scenario -eq 'audio-open') { 120 } else { 90 }); request_timeout_seconds = 5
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
$desktopCode = $definitions[0].Groups['code'].Value
if ($Scenario -in @('export','scenechange')) {
    $exportNativeClose = @'
    [DllImport("user32.dll", ExactSpelling = true)] static extern int IsWindowEnabled(IntPtr window);
    public void CloseExportCaption(long expectedHandle) { CloseOwnedCaption(expectedHandle, "Export"); }
    public void CloseOwnedCaption(long expectedHandle, string expectedTitle) {
        Exception failure = null;
        var worker = new Thread(() => {
            try {
                if (SetThreadDesktop(desktop) == 0)
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "Owned Export desktop selection failed");
                IntPtr found = IntPtr.Zero;
                int matches = 0;
                EnumWindowProc callback = (window, argument) => {
                    uint processId;
                    uint threadId = GetWindowThreadProcessId(window, out processId);
                    var text = new char[256];
                    if (threadId != 0 && processId == Process.Id && IsWindowVisible(window) != 0
                        && new string(text, 0, GetWindowTextW(window, text, text.Length)) == expectedTitle) {
                        found = window;
                        matches++;
                    }
                    return 1;
                };
                if (EnumDesktopWindows(desktop, callback, IntPtr.Zero) == 0)
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "Owned Export enumeration failed");
                GC.KeepAlive(callback);
                if (matches != 1 || found.ToInt64() != expectedHandle || IsWindowEnabled(found) == 0)
                    throw new InvalidOperationException("Owned native Export HWND/PID/title/desktop membership mismatch");
                if (PostMessageW(found, 0x112, new UIntPtr(0xF060), IntPtr.Zero) == 0)
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "Owned Export SC_CLOSE failed");
            } catch (Exception error) { failure = error; }
        }) { IsBackground = true };
        worker.Start();
        if (!worker.Join(5000)) throw new TimeoutException("Owned Export caption Close exceeded five seconds");
        if (failure != null) throw new InvalidOperationException(failure.Message, failure);
    }
'@
    $entry = '    public bool FindMainWindow() {'
    if ([regex]::Matches($desktopCode, [regex]::Escape($entry)).Count -ne 1) { throw 'Owned desktop helper entry point is ambiguous or missing.' }
    $desktopCode = $desktopCode.Replace($entry, $exportNativeClose + "`n" + $entry)
}
Add-Type -TypeDefinition $desktopCode
if ($Scenario -in @('export','timeline','timeline-links','dummy-video','video-aspect','video-overscan','video-pan','media-recent','scenechange','scenechange-auto','associated-media','audio-open')) {
    Copy-Item -LiteralPath 'tests/fixtures/export/representative.ass' -Destination (Join-Path $outputPath 'export-input.ass')
    if ($Scenario -eq 'audio-open') {
        $audioInput = Join-Path $outputPath 'export-input.ass'
        $audioText = [IO.File]::ReadAllText($audioInput)
        [IO.File]::WriteAllText($audioInput, $audioText.Replace('[Script Info]', "[Script Info]`nYCbCr Matrix: TV.601"), [Text.UTF8Encoding]::new($false))
    }
}
if ($Scenario -in @('timeline','timeline-links','scenechange-auto','associated-media')) {
    $pts=@(0..63 | ForEach-Object { 240*[int][Math]::Floor($_/4)+@(0,30,90,150)[$_%4] })
    @('# timecode format v2')+$pts | Set-Content -LiteralPath (Join-Path $outputPath 'timeline-input.txt') -Encoding utf8NoBOM
    @('# keyframe format v1','fps 0','0','2','7','15','31','63') | Set-Content -LiteralPath (Join-Path $outputPath 'keyframes-input.txt') -Encoding utf8NoBOM
    'not timecodes' | Set-Content -LiteralPath (Join-Path $outputPath 'invalid-timecodes.txt') -Encoding utf8NoBOM
    'not keyframes' | Set-Content -LiteralPath (Join-Path $outputPath 'invalid-keyframes.txt') -Encoding utf8NoBOM
}
if ($Scenario -eq 'timeline-links') {
    New-Item -ItemType Directory -Path (Join-Path $outputPath 'links'),(Join-Path $outputPath 'out/nested') | Out-Null
    $source=[IO.File]::ReadAllText((Join-Path $outputPath 'export-input.ass'),[Text.Encoding]::UTF8)
    $linked=$source.Replace('[Aegisub Project Garbage]',"[Aegisub Project Garbage]`nTimecodes File: ../timeline-input.txt`nKeyframes File: ../keyframes-input.txt")
    [IO.File]::WriteAllText((Join-Path $outputPath 'links/linked.ass'),$linked,[Text.UTF8Encoding]::new($false))
    $video=[IO.Path]::GetRelativePath((Join-Path $outputPath 'links'),(Join-Path $repo 'tests/fixtures/media-seek/vfr-opus.mkv')).Replace('\','/')
    $linkedVideo=$linked.Replace('[Aegisub Project Garbage]',"[Aegisub Project Garbage]`nVideo File: $video")
    [IO.File]::WriteAllText((Join-Path $outputPath 'links/linked-video.ass'),$linkedVideo,[Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $outputPath 'links/empty.ass'),$source,[Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $outputPath 'links/missing.ass'),$linkedVideo.Replace('../timeline-input.txt','../missing.txt'),[Text.UTF8Encoding]::new($false))
}
if ($Scenario -eq 'scenechange-auto') {
    New-Item -ItemType Directory -Path (Join-Path $outputPath 'links') | Out-Null
    $source=[IO.File]::ReadAllText((Join-Path $outputPath 'export-input.ass'),[Text.Encoding]::UTF8)
    $video=[IO.Path]::GetRelativePath((Join-Path $outputPath 'links'),(Resolve-Path -LiteralPath $SceneChangeVideo).Path).Replace('\','/')
    $linked=$source.Replace('[Aegisub Project Garbage]',"[Aegisub Project Garbage]`nVideo File: $video`nKeyframes File: ../keyframes-input.txt")
    [IO.File]::WriteAllText((Join-Path $outputPath 'links/scenechange-linked.ass'),$linked,[Text.UTF8Encoding]::new($false))
}
[IO.File]::WriteAllText((Join-Path $outputPath 'fixture-mode.txt'),$Scenario)
if ($FontCatalog) { [IO.File]::WriteAllText((Join-Path $outputPath 'font-catalog-mode.txt'),'real-platform-held') }
if ($Scenario -in @('scenechange','scenechange-auto','associated-media')) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'scenechange-video.txt'), (Resolve-Path -LiteralPath $SceneChangeVideo).Path)
}
if ($Scenario -eq 'shift-times') {
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/shift_times.ass' -Destination (Join-Path $outputPath 'shift-times-input.ass')
}
if ($Scenario -eq 'font-collector') {
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/font_collector.ass.in' -Destination (Join-Path $outputPath 'collector-input.ass')
    $fonts = Join-Path $outputPath 'font-fixtures'
    New-Item -ItemType Directory -Path $fonts | Out-Null
    foreach ($name in @('regular.ttf','bold.ttf','italic.ttf','bold-italic.ttf')) {
        Copy-Item -LiteralPath (Join-Path 'tests/fixtures/gdi-fonts' $name) -Destination (Join-Path $fonts $name)
    }
}
if ($Scenario -eq 'resample') {
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/resample.ass' -Destination (Join-Path $outputPath 'resample-input.ass')
}
if ($Scenario -eq 'style') {
    $seed = Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/unicode.ass' -Raw -Encoding utf8
    $seed = $seed.Replace(
        'Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1',
        'Style: Default,Arial,48.25,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2.25,0,2,10,10,10,1')
    [IO.File]::WriteAllText((Join-Path $outputPath 'style-input.ass'), $seed, [Text.UTF8Encoding]::new($false))
}
if ($Scenario -eq 'font') {
    $seed = Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/unicode.ass' -Raw -Encoding utf8
    $seed = $seed.Substring(0, $seed.IndexOf('Dialogue:')) + @'
Dialogue: 0,0:00:01.00,0:00:04.00,Default,HTTP Actor,0000,0000,0000,HTTP Effect,甲🌏乙 first
Dialogue: 0,0:00:05.00,0:00:08.00,Default,Second,0000,0000,0000,,丁🌙戊 second
Dialogue: 0,0:00:09.00,0:00:12.00,Default,Untouched,0000,0000,0000,,己🌞庚 third
'@
    [IO.File]::WriteAllText((Join-Path $outputPath 'font-input.ass'), $seed, [Text.UTF8Encoding]::new($false))
}
if ($Scenario -eq 'font-tag-interior') {
    if ($Transport -cne 'http' -or $DecisionProbe) { throw 'Font tag-interior regression requires the complete native HTTP scenario.' }
    $seed = Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/unicode.ass' -Raw -Encoding utf8
    $seed = $seed.Substring(0, $seed.IndexOf('Dialogue:'))
    $seed = $seed.Replace('Title: GacUI Unicode grid fixture', "Title: Font tag-interior regression`nUnknownField: retained interior metadata")
    $seed += @'
Dialogue: 3,0:00:01.00,0:00:04.00,Default,HTTP Actor,0011,0022,0033,HTTP Effect,你😀{\b650\i1}A日本é🌏 tail
Dialogue: 7,0:00:05.00,0:00:08.00,Default,Second,0044,0055,0066,Second Effect,{\b650\i1\u0}COMBINING_PREFIXéB日本é🌏 tail
Comment: 5,0:00:09.00,0:00:12.00,Default,Untouched,0077,0088,0099,Comment Effect,unselected unchanged
'@
    $seed = $seed.Replace('COMBINING_PREFIX', "e$([char]0x0301)")
    [IO.File]::WriteAllText((Join-Path $outputPath 'font-input.ass'), $seed, [Text.UTF8Encoding]::new($false))
}
if ($Scenario -eq 'manager') {
    $seed = Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/unicode.ass' -Raw -Encoding utf8
    if (!$DecisionProbe) {
        $spare = 'Style: HTTP Spare,Arial,28,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1'
        $seed = $seed.Replace('[Events]', "$spare`r`n`r`n[Events]")
    }
    [IO.File]::WriteAllText((Join-Path $outputPath 'manager-input.ass'), $seed, [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $outputPath 'scenario.txt'), $(if ($DecisionProbe) { 'pilot' } else { 'full' }))
}
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "$Transport $Port")
$session = $null
$handler = [Net.Http.HttpClientHandler]::new()
$handler.UseProxy = $false
$client = [Net.Http.HttpClient]::new($handler)
$client.Timeout = [TimeSpan]::FromSeconds(5)
$base = "http://localhost:$Port/Automation/AegisubColourFixture"
$script:requestNumber = 0
$watch = [Diagnostics.Stopwatch]::StartNew()
$scenarioDeadlineSeconds = $(if ($FontCatalog) { 145 } elseif ($Scenario -eq 'export') { 170 } elseif ($Scenario -eq 'scenechange') { 130 } elseif ($Scenario -in @('scenechange-auto','associated-media')) { 200 } elseif ($Scenario -eq 'audio-open') { 105 } else { 75 })
$result = [ordered]@{ status = 'failed'; transport = $Transport; scenario = $Scenario; assertions = @(); normal_exit = $false }

function Read-SharedText([string] $Path) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
        [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Check-Process {
    if ($watch.Elapsed.TotalSeconds -ge $scenarioDeadlineSeconds) { throw 'Automation worker exceeded its bounded scenario deadline.' }
    if ($session.Process.HasExited) {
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
        if ($Scenario -notin @('manager','resample','shift-times','font-collector','export')) { Start-Sleep -Milliseconds 25 }
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Observed fixture state did not reach the required condition within five seconds.'
}
function Request([string] $Operation, [string] $WindowId = '', [string] $Command = '') {
    Check-Process
    $script:requestNumber++
    $number = $script:requestNumber
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    if ($Transport -eq 'http') {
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
    } else {
        $requestPath = Join-Path $outputPath "request-$number.txt"
        [IO.File]::WriteAllText("$requestPath.tmp", "$Operation`n$WindowId`n$Command", [Text.UTF8Encoding]::new($false))
        [IO.File]::Move("$requestPath.tmp", $requestPath)
        $responsePath = Join-Path $outputPath "response-$number.txt"
        while (!(Test-Path -LiteralPath $responsePath)) {
            Check-Process
            if ($deadline.Elapsed.TotalSeconds -ge 5) { throw 'Direct WindowsAutomationService response exceeded five seconds.' }
            Start-Sleep -Milliseconds 10
        }
        $body = Read-SharedText $responsePath
    }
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
    $title = $(if ($Picker) { 'Automation colour picker' } else { 'Automation colour owner' })
    if ($Scenario -eq 'style') {
        $state = Wait-State { param($s) $s.open -eq $Picker }
        $title = $(if ($Picker) { 'Select Color' } elseif ($state.style_open) { 'Style Editor' } else { 'Automation style owner' })
    }
    if ($Scenario -in @('manager','resample','shift-times','font-collector','export','timeline','timeline-links','dummy-video','video-aspect','video-overscan','video-pan','media-recent','scenechange','scenechange-auto','associated-media','audio-open')) { $title = $tree.MainWindow.title }
    if ($Scenario -in @('font','font-tag-interior')) { $title = $(if ($Picker) { 'Select Font' } else { $tree.MainWindow.title }) }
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
function Click-Target([string] $Name, [bool] $Picker) {
    $state = Wait-State { param($s) $s.open -eq $Picker }
    $target = $state.targets.$Name
    $point = $target.center
    if ($point.Count -ne 2) { throw "Observed fixture geometry missing for $Name." }
    $id = Window-Id $Picker $target.bounds $target.window_title ($target.kind -eq 'composition')
    $null = Request 'IO' $id "!LeftClick:$($point[0]),$($point[1])"
}
function Type-Target([string] $Name, [string] $Text, [bool] $Picker = $true) {
    Click-Target $Name $Picker
    $id = Window-Id $Picker
    $null = Request 'IO' $id '!KeyPress:Ctrl+A'
    $id = Window-Id $Picker
    $null = Request 'IO' $id "!Type:$Text"
}
function Assert-Color($State, [int[]] $Current, [int[]] $Committed) {
    if (($State.current -join ',') -ne ($Current -join ',') -or ($State.committed -join ',') -ne ($Committed -join ',')) {
        throw 'Actual dialog / committed-color observation did not match required RGB and independent alpha.'
    }
}
function Font-Events([string] $Tags = '') {
    $block = $(if ($Tags) { '{' + $Tags + '}' } else { '' })
    return @(
        "Dialogue: 0,0:00:01.00,0:00:04.00,Default,HTTP Actor,0,0,0,HTTP Effect,甲🌏${block}乙 first",
        "Dialogue: 0,0:00:05.00,0:00:08.00,Default,Second,0,0,0,,丁🌙${block}戊 second",
        'Dialogue: 0,0:00:09.00,0:00:12.00,Default,Untouched,0,0,0,,己🌞庚 third')
}
function Font-Assert($State, [string[]] $Events, [bool] $Draft, [bool] $Undo, [bool] $Redo, [bool] $Modified) {
    if (@($State.events).Count -ne 3 -or ($State.events -join "`n") -cne ($Events -join "`n") -or
        $State.draft -ne $Draft -or $State.can_undo -ne $Undo -or $State.can_redo -ne $Redo -or $State.modified -ne $Modified -or
        $State.start -cne $(if ($Draft) { '0:00:01.75' } else { '0:00:01.00' }) -or $State.end -cne '0:00:04.00' -or
        $State.actor -cne 'HTTP Actor' -or $State.effect -cne 'HTTP Effect') {
        throw 'Complete independently expected font events, history or owner timing/metadata state differ.'
    }
}
function Font-WaitEvents([string[]] $Expected) {
    return Wait-State { param($s) ($s.events -join "`n") -ceq ($Expected -join "`n") }
}
function Font-Key([string] $Key) {
    $id = Window-Id $true
    $null = Request 'IO' $id "!KeyPress:$Key"
}
function Font-Capture {
    $before = Wait-State { param($s) $s.open }
    Font-Key 'F10'
    $null = Wait-State { param($s) $s.captureDone -eq ($before.captureDone + 1) }
}
function Font-Family([string] $Name) {
    Type-Target 'face' $Name
    $typed = Wait-State { param($s) $s.face -ceq $Name }
    if (!$typed.family_popup) {
        $target = $typed.targets.family
        $id = Window-Id $true $target.bounds $target.window_title
        $null = Request 'IO' $id '!MouseMove:1,1'
        $tooltipDeadline = [Diagnostics.Stopwatch]::StartNew()
        do {
            $tree = (Request 'Controls') | ConvertFrom-Json
            $tooltips = @($tree.Popups | Where-Object { $_.composition.control -ceq 'Tooltip' })
            if (!$tooltips.Count) { break }
        } while ($tooltipDeadline.Elapsed.TotalSeconds -lt 5)
        if ($tooltips.Count) { throw 'Actual native tooltip did not close after moving out of the family control.' }
        $null = Request 'IO' $id "!LeftClick:$($target.bounds.x2 - 5),$($target.center[1])"
    }
    $null = Wait-State { param($s) $s.face -ceq $Name -and $s.family_popup -and $s.family_choice -ceq $Name }
    Font-Key 'Enter'
    return Wait-State { param($s) $s.face -ceq $Name -and !$s.family_popup -and $s.family_selected -ge 0 }
}
function FontCatalog-Capture([string] $Label) {
    $state = Wait-State { param($s) $null -ne $s.font_catalog }
    $state | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath "font-catalog-$Label.json") -Encoding utf8NoBOM
    $script:fontCatalogResults.boundaries += $Label
    if ($state.open) { Font-Capture }
    return $state
}
function FontCatalog-Unchanged($State, $Baseline) {
    foreach ($name in @('events','selection','body_caret','active_row','selected_rows','revision','can_undo','can_redo','modified','draft','start','end','actor','effect','body')) {
        if (($State.$name | ConvertTo-Json -Depth 20 -Compress) -cne ($Baseline.$name | ConvertTo-Json -Depth 20 -Compress)) {
            throw "Informational catalog publication changed Editor document/history/draft/bookmark field $name."
        }
    }
}
function FontCatalog-Invalid($State) {
    if (!$State.open -or $State.face -cne 'Courier New' -or $State.size -cne '1.234' -or
        !$State.bold -or $State.italic -or $State.underline -or $State.replace -or
        $State.face_caret_begin -ne 0 -or $State.face_caret_end -ne 3 -or
        $State.accept_enabled -or $State.size_up_enabled -or $State.size_down_enabled) {
        throw 'Catalog adoption changed raw invalid draft, face UTF-16 caret, checks or invalid action disabling.'
    }
}
function FontCatalog-Frozen($State, $Popup) {
    if (!$State.family_popup -or $State.family_count -ne $Popup.family_count -or
        ($State.family_labels | ConvertTo-Json -Compress) -cne ($Popup.family_labels | ConvertTo-Json -Compress) -or
        $State.family_selected -ne $Popup.family_selected -or $State.information -cne $Popup.information -or $State.size_status -cne $Popup.size_status) {
        throw 'Ready publication replaced/reordered the actual open family popup or its information/status.'
    }
}
function FontCatalog-Variant {
    $state = Wait-State { param($s) $s.open -and ($s.variant_labels -join ',') -ceq 'Regular,Bold,Italic,Bold Italic' }
    $target=$state.targets.variant; $id=Window-Id $true $target.bounds $target.window_title
    $null=Request 'IO' $id "!LeftClick:$($target.bounds.x2-5),$($target.center[1])"
    Font-Key 'Home'
    Font-Key 'Down'; Font-Key 'Down'; Font-Key 'Down'; Font-Key 'Enter'
    return Wait-State { param($s) $s.variant_selected -eq 3 -and $s.bold -and $s.italic }
}
function Run-FontCatalog {
    $script:fontCatalogResults = [ordered]@{status='running';source='actual Windows platform catalog with timing gate';boundaries=@();groups=@()}
    try {
        $events = Font-Events
        $initial = Wait-State { param($s) !$s.open -and $null -ne $s.font_catalog }
        Font-Assert $initial $events $false $false $false $false
        if (($initial.selection -join ',') -cne '3,3,3' -or ($initial.body_caret -join ',') -cne '3,3') { throw 'Independent Unicode Editor bookmark seed is missing.' }
        Type-Target 'start' '0:00:01.75' $false
        $owner = Wait-State { param($s) $s.draft }
        Font-Assert $owner $events $true $false $false $false
        Click-Target 'open' $false
        $cold = Wait-State { param($s) $s.open -and !$s.font_catalog.ready -and $s.font_catalog.gate_waiting -and $s.font_catalog.build_count -eq 1 -and $s.font_catalog.completed -eq 0 }
        if (!$cold.information.Contains('Catalog match: Font catalog unavailable')) { throw 'Cold Editor picker did not expose unavailable real catalog without waiting.' }
        $generation = $cold.font_catalog.generation
        $window = Window-Id $true
        $script:fontCatalogResults.first_window_id = $window
        FontCatalog-Unchanged $cold $owner
        $null = FontCatalog-Capture 'cold-open'
        Type-Target 'face' 'Courier New'
        $preview = Font-WaitEvents (Font-Events '\fnCourier New')
        Font-Assert $preview (Font-Events '\fnCourier New') $true $false $false $false
        Type-Target 'size' '1.234'; Click-Target 'bold' $true
        Click-Target 'face' $true; Font-Key 'Home'
        Font-Key 'Shift+Right'; Font-Key 'Shift+Right'; Font-Key 'Shift+Right'
        $invalid = Wait-State { param($s) $s.face_caret_begin -eq 0 -and $s.face_caret_end -eq 3 -and $s.bold -and $s.size -ceq '1.234' }
        FontCatalog-Invalid $invalid
        Font-Assert $invalid (Font-Events '\fnCourier New') $true $false $false $false
        if (!$invalid.family_popup) {
            $target=$invalid.targets.family; $id=Window-Id $true
            $null=Request 'IO' $id "!LeftClick:$($target.bounds.x2-5),$($target.center[1])"
        }
        $popup = Wait-State { param($s) $s.family_popup }
        FontCatalog-Invalid $popup
        if ($popup.font_catalog.ready -or $popup.family_count -lt 1) { throw 'Actual fallback family popup is absent before publication.' }
        $popup = FontCatalog-Capture 'popup-before-publication'
        Font-Key 'Ctrl+Shift+F8'
        $published = Wait-State { param($s) $s.font_catalog.ready -and $s.font_catalog.has_arial -and $s.font_catalog.has_courier_new -and !$s.font_catalog.gate_waiting -and $s.font_catalog.completed -eq 1 }
        if ($published.font_catalog.generation -ne $generation -or $published.font_catalog.build_count -ne 1) { throw 'Publication used a different real cache build or generation.' }
        FontCatalog-Frozen $published $popup; FontCatalog-Invalid $published; FontCatalog-Unchanged $published $popup
        $interval=[Diagnostics.Stopwatch]::StartNew()
        do {
            $published=Wait-State { param($s) $s.open }
            FontCatalog-Frozen $published $popup; FontCatalog-Invalid $published; FontCatalog-Unchanged $published $popup
            Start-Sleep -Milliseconds 16
        } while ($interval.ElapsedMilliseconds -lt 250)
        $null=FontCatalog-Capture 'published-popup-frozen'
        Font-Key 'Esc'
        $ready = Wait-State { param($s) $s.open -and !$s.family_popup -and $s.information.Contains('Catalog match: Exact') -and $s.information.Contains('Localized family name: Courier New') }
        if ((Window-Id $true) -cne $window) { throw 'Ready snapshot did not update the same live native picker window.' }
        FontCatalog-Invalid $ready; FontCatalog-Unchanged $ready $popup
        $adoptedLabels=$ready.family_labels | ConvertTo-Json -Compress
        $null=FontCatalog-Capture 'ready-invalid-no-preview'
        $script:fontCatalogResults.groups += 'EditorColdCatalogPublicationIsInformational','EditorOpenPopupDefersReadyCatalog','EditorReadyPreservesInvalidRawCaretAndChecks'
        Type-Target 'size' '31'; $null=Wait-State { param($s) $s.accept_enabled }
        $null=Font-Family 'Courier New'; $null=FontCatalog-Variant
        $preview=Font-WaitEvents (Font-Events '\fnCourier New\fs31\b1\i1')
        Font-Assert $preview (Font-Events '\fnCourier New\fs31\b1\i1') $true $false $false $false
        $null=FontCatalog-Capture 'ready-real-family-variant-preview'
        Click-Target 'cancel' $true
        $cancelled=Wait-State { param($s) !$s.open }
        Font-Assert $cancelled $events $true $false $false $false
        if (($cancelled.selection -join ',') -cne '3,3,3' -or ($cancelled.body_caret -join ',') -cne '3,3') { throw 'Cancel did not restore exact owner Unicode bookmark.' }
        $script:fontCatalogResults.groups += 'EditorReadyRealFamilyVariantPreviewCancelRollback'
        $null=FontCatalog-Capture 'cancelled-owner-restored'
        Click-Target 'open' $false
        $sameSnapshot=Wait-State { param($s) $s.open -and $s.information.Contains('Catalog match: Exact') }
        if ($sameSnapshot.font_catalog.generation -ne $generation -or $sameSnapshot.font_catalog.build_count -ne 1 -or
            $sameSnapshot.font_catalog.completed -ne 1 -or ($sameSnapshot.family_labels | ConvertTo-Json -Compress) -cne $adoptedLabels) {
            throw 'Independently constructed warm picker differs from the adopted full ordered labels of the same ready snapshot.'
        }
        Font-Assert $sameSnapshot $events $true $false $false $false
        $null=FontCatalog-Capture 'same-generation-warm-list'
        Click-Target 'cancel' $true
        $sameClosed=Wait-State { param($s) !$s.open }
        Font-Assert $sameClosed $events $true $false $false $false
        $script:fontCatalogResults.groups += 'EditorAdoptedListMatchesSameSnapshotWarmPicker'
        $id=Window-Id $false; $null=Request 'IO' $id '!KeyPress:Ctrl+Shift+F9'
        $null=Wait-State { param($s) !$s.font_catalog.ready -and $s.font_catalog.generation -eq ($generation+1) }
        Click-Target 'open' $false
        $second=Wait-State { param($s) $s.open -and !$s.font_catalog.ready -and $s.font_catalog.gate_waiting -and $s.font_catalog.build_count -eq 2 }
        Click-Target 'cancel' $true; $null=Wait-State { param($s) !$s.open }
        $id=Window-Id $false; $null=Request 'IO' $id '!KeyPress:Ctrl+Shift+F8'
        $late=Wait-State { param($s) $s.font_catalog.ready -and $s.font_catalog.completed -eq 2 }
        if ($late.open -or $late.font_catalog.generation -ne ($generation+1)) { throw 'Late publication reopened a cancelled picker or published the wrong generation.' }
        Font-Assert $late $events $true $false $false $false
        $null=FontCatalog-Capture 'late-publication-after-close'
        Click-Target 'open' $false
        $warm=Wait-State { param($s) $s.open -and $s.information.Contains('Catalog match: Exact') }
        if ($warm.font_catalog.build_count -ne 2 -or $warm.font_catalog.completed -ne 2 -or ($warm.family_labels | ConvertTo-Json -Compress) -cne $adoptedLabels) { throw 'Reopened warm picker differs from adopted actual ordered family list or rebuilt the catalog.' }
        $null=FontCatalog-Capture 'reopened-ready-same-list'
        $null=Font-Family 'Courier New'; Type-Target 'size' '36'; $null=FontCatalog-Variant
        Click-Target 'underline' $true; Click-Target 'replace' $true
        $tags='\fnCourier New\fs36\b1\i1\u1'; $expected=Font-Events $tags
        $preview=Font-WaitEvents $expected
        Font-Assert $preview $expected $true $false $false $false
        $null=FontCatalog-Capture 'commit-preview'
        Click-Target 'accept' $true; $accepted=Wait-State { param($s) !$s.open -and $s.can_undo }
        Font-Assert $accepted $expected $true $true $false $true
        $bookmark=3+$tags.Length+2
        if (($accepted.selection -join ',') -cne "$bookmark,$bookmark,$bookmark") { throw 'Ready commit lost independently expected ASS/UTF-16 bookmark.' }
        $id=Window-Id $false; $null=Request 'IO' $id '!KeyPress:Ctrl+Shift+D'
        $discarded=Wait-State { param($s) !$s.draft }
        Font-Assert $discarded $expected $false $true $false $true
        if ($discarded.revision -ne $accepted.revision) { throw 'Owner draft discard created document history.' }
        Click-Target 'undo' $false; $undone=Wait-State { param($s) !$s.can_undo -and $s.can_redo }
        Font-Assert $undone $events $false $false $true $false
        if (($undone.selection -join ',') -cne '3,3,3') { throw 'One Undo failed to restore original exact bookmark.' }
        $null=FontCatalog-Capture 'one-undo'
        Click-Target 'redo' $false; $redone=Wait-State { param($s) $s.can_undo -and !$s.can_redo }
        Font-Assert $redone $expected $false $true $false $true
        if (($redone.selection -join ',') -cne "$bookmark,$bookmark,$bookmark") { throw 'Redo failed to restore ready-model exact bookmark.' }
        $null=FontCatalog-Capture 'one-redo'
        Click-Target 'undo' $false; $final=Wait-State { param($s) !$s.can_undo -and $s.can_redo }
        Font-Assert $final $events $false $false $true $false
        $script:fontCatalogResults.groups += 'EditorClosedPickerIgnoresLatePublication','EditorWarmReopenMatchesAdoptedFamilies','EditorReadyCommitUsesOneUndoRedoTransaction'
        $result.assertions += $script:fontCatalogResults.groups
        $script:fontCatalogResults.status='passed'
    } catch {
        $script:fontCatalogResults.status='failed'; $script:fontCatalogResults.error=$_.Exception.ToString(); throw
    } finally {
        $script:fontCatalogResults | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'font-catalog-results.json') -Encoding utf8NoBOM
    }
}
function Font-Scenario {
    $events = Font-Events
    $baseState = Wait-State { param($s) !$s.open }
    Font-Assert $baseState $events $false $false $false $false
    if (($baseState.selection -join ',') -cne '3,3,3' -or $baseState.body -cne '甲🌏乙 first') {
        throw 'Independent font Unicode caret/history seed is missing.'
    }
    Type-Target 'start' '0:00:01.75' $false
    $draft = Wait-State { param($s) $s.draft -and $s.start -ceq '0:00:01.75' }
    Font-Assert $draft $events $true $false $false $false
    Click-Target 'open' $false
    $initial = Wait-State { param($s) $s.open -and $s.info_height -ge 130 -and $s.nativefit }
    if ($initial.info_preferred[1] -ne 130 -or $initial.info_minimum[1] -lt 130 -or $initial.captureDone -ne 0) {
        throw 'First-show information minimum failed before capture.'
    }
    Type-Target 'face' 'Courier New'
    $preview = Wait-State { param($s) $s.open -and $s.face -ceq 'Courier New' -and $s.body -cne '甲🌏乙 first' }
    if (!$preview.draft -or $preview.start -cne $draft.start -or $preview.actor -cne $draft.actor -or $preview.effect -cne $draft.effect) {
        throw 'Production font live preview discarded independently staged owner timing/metadata draft.'
    }
    Font-Assert $preview (Font-Events '\fnCourier New') $true $false $false $false
    if (!$DecisionProbe) {
        Font-Capture
        $selected = Font-Family 'Courier New'
        Font-Assert $selected (Font-Events '\fnCourier New') $true $false $false $false
        Type-Target 'size' '31'
        $null = Wait-State { param($s) $s.size -ceq '31' }
        Click-Target 'up' $true
        $null = Wait-State { param($s) $s.size -ceq '32' }
        Click-Target 'size' $true
        Font-Key 'Down'
        $stepped = Wait-State { param($s) $s.size -ceq '31' }
        $stepped = Font-WaitEvents (Font-Events '\fnCourier New\fs31')
        Font-Assert $stepped (Font-Events '\fnCourier New\fs31') $true $false $false $false
        foreach ($invalidSize in @('broken', '-1', '10001', '31.5')) {
            Type-Target 'size' $invalidSize
            $invalid = Wait-State { param($s) $s.size -ceq $invalidSize -and !$s.size_up_enabled -and !$s.size_down_enabled -and !$s.accept_enabled -and $s.size_status -ceq 'Font size must be an integer from 0 to 10000.' }
            if ($invalidSize -ceq 'broken') { Font-Capture }
            Font-Key 'Up'
            $unchanged = Wait-State { param($s) $s.size -ceq $invalidSize -and !$s.size_up_enabled -and !$s.size_down_enabled -and !$s.accept_enabled -and $s.size_status -ceq 'Font size must be an integer from 0 to 10000.' }
            Font-Assert $unchanged (Font-Events '\fnCourier New\fs31') $true $false $false $false
        }
        Click-Target 'size' $true
        Font-Key 'Ctrl+A'
        Font-Key 'Backspace'
        $empty = Wait-State { param($s) $s.size -ceq '' -and !$s.size_up_enabled -and !$s.size_down_enabled -and !$s.accept_enabled }
        Font-Key 'Down'
        $empty = Wait-State { param($s) $s.size -ceq '' -and !$s.accept_enabled }
        Font-Assert $empty (Font-Events '\fnCourier New\fs31') $true $false $false $false
        foreach ($boundary in @(@('0', $true, $false, 'Down'), @('10000', $false, $true, 'Up'))) {
            Type-Target 'size' $boundary[0]
            $edge = Wait-State { param($s) $s.size -ceq $boundary[0] -and $s.size_up_enabled -eq $boundary[1] -and $s.size_down_enabled -eq $boundary[2] -and $s.accept_enabled }
            Font-Key $boundary[3]
            $edge = Wait-State { param($s) $s.size -ceq $boundary[0] }
        }
        Type-Target 'size' '31'
        $recovered = Font-WaitEvents (Font-Events '\fnCourier New\fs31')
        Font-Assert $recovered (Font-Events '\fnCourier New\fs31') $true $false $false $false
        Font-Capture
        $result.assertions += 'Shared integer spinner retains invalid and empty text, rejects fractional and out-of-range values, bounds native stepping and recovers without history or draft loss'
        Click-Target 'bold' $true
        $null = Wait-State { param($s) $s.bold }
        Click-Target 'italic' $true
        $null = Wait-State { param($s) $s.italic }
        Click-Target 'underline' $true
        $null = Wait-State { param($s) $s.underline }
        Click-Target 'replace' $true
        $toggled = Wait-State { param($s) $s.replace }
        $toggled = Font-WaitEvents (Font-Events '\fnCourier New\fs31\b1\i1\u1')
        Font-Assert $toggled (Font-Events '\fnCourier New\fs31\b1\i1\u1') $true $false $false $false
        $longFace = 'HTTP未知字体_' + ('漢字🌏LongFace_' * 18) + '独立終端_END'
        $unknownInfo = "Selected ASS name: $longFace`nCatalog match: Not found`n"
        Type-Target 'face' $longFace
        $long = Wait-State { param($s) $s.face -ceq $longFace -and $s.horizontal_enabled -and $s.information.Replace("`r", '') -ceq $unknownInfo }
        if ($long.document_width -le $long.viewport_width) {
            throw 'Independent long Unicode information does not occupy the overflowing document viewport.'
        }
        Click-Target 'information' $true
        Font-Key 'Ctrl+Home'
        Font-Key 'End'
        $scrolled = Wait-State { param($s) $s.horizontal_position -gt 0 }
        Font-Capture
        Font-Key 'Home'
        Font-Key 'Shift+End'
        Font-Key 'Ctrl+C'
        $null = Wait-State { param($s) $s.clipboard -ceq "Selected ASS name: $longFace" }
        Click-Target 'copy' $true
        $null = Wait-State { param($s) $s.clipboard.Replace("`r", '') -ceq $unknownInfo }
        Type-Target 'face' 'HTTP Missing'
        $short = Wait-State { param($s) !$s.horizontal_enabled -and $s.face -ceq 'HTTP Missing' }
        if ($short.information.Replace("`r", '') -cne "Selected ASS name: HTTP Missing`nCatalog match: Not found`n") { throw 'Short unknown information text differs.' }
        Type-Target 'face' $longFace
        $null = Wait-State { param($s) $s.horizontal_enabled -and $s.information.Replace("`r", '') -ceq $unknownInfo }
        Type-Target 'face' 'HTTP Missing'
        $shortAgain = Wait-State { param($s) !$s.horizontal_enabled -and $s.face -ceq 'HTTP Missing' }
        Font-Capture
        $result.assertions += 'Real family popup commitment, typed/native size stepping, boolean state and independent Unicode short/long/short suffix, scrolling and private selection/Copy All clipboard'
    }
    Click-Target 'cancel' $true
    $cancelled = Wait-State { param($s) !$s.open }
    Font-Assert $cancelled $events $true $false $false $false
    if (($cancelled.selection -join ',') -cne '3,3,3' -or $cancelled.body -cne '甲🌏乙 first') { throw 'Cancel did not restore complete UTF-16 bookmark/body.' }
    $result.assertions += 'Production PickFont preview and Cancel preserve staged timing and full metadata, complete selected/nonselected events and clean history/bookmark'
    if ($DecisionProbe) {
        $ownerId = Window-Id $false
        $null = Request 'IO' $ownerId '!KeyPress:Ctrl+Shift+D'
        $clean = Wait-State { param($s) !$s.draft }
        Font-Assert $clean $events $false $false $false $false
        if (($clean.selection -join ',') -cne '3,3,3' -or $clean.revision -ne $cancelled.revision) { throw 'Pilot cleanup Discard changed font/caret/history.' }
        return
    }
    Click-Target 'open' $false
    $null = Wait-State { param($s) $s.open -and $s.generation -eq 2 -and $s.info_height -ge 130 -and $s.nativefit }
    $null = Font-Family 'Courier New'
    Type-Target 'size' '36'
    $null = Wait-State { param($s) $s.size -ceq '36' }
    Click-Target 'bold' $true
    $null = Wait-State { param($s) $s.bold }
    Click-Target 'italic' $true
    $null = Wait-State { param($s) $s.italic }
    Click-Target 'underline' $true
    $null = Wait-State { param($s) $s.underline }
    Click-Target 'replace' $true
    $commitPreview = Wait-State { param($s) $s.replace }
    $tags = '\fnCourier New\fs36\b1\i1\u1'
    $expected = Font-Events $tags
    $commitPreview = Font-WaitEvents $expected
    Font-Assert $commitPreview $expected $true $false $false $false
    Font-Capture
    Click-Target 'accept' $true
    $accepted = Wait-State { param($s) !$s.open -and $s.can_undo -and $s.modified }
    Font-Assert $accepted $expected $true $true $false $true
    $bookmark = 3 + $tags.Length + 2
    if (($accepted.selection -join ',') -cne "$bookmark,$bookmark,$bookmark") { throw 'Accepted font transaction lost its independently expected UTF-16 bookmark.' }
    $ownerId = Window-Id $false
        $null = Request 'IO' $ownerId '!KeyPress:Ctrl+Shift+D'
    $discarded = Wait-State { param($s) !$s.draft }
    Font-Assert $discarded $expected $false $true $false $true
    if ($discarded.revision -ne $accepted.revision -or ($discarded.selection -join ',') -cne ($accepted.selection -join ',')) { throw 'Owner timing Discard changed font history or bookmark.' }
    Click-Target 'undo' $false
    $undone = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
    Font-Assert $undone $events $false $false $true $false
    if (($undone.selection -join ',') -cne '3,3,3') { throw 'Single Undo did not restore pristine UTF-16 bookmark.' }
    Click-Target 'redo' $false
    $redone = Wait-State { param($s) $s.can_undo -and !$s.can_redo }
    Font-Assert $redone $expected $false $true $false $true
    if (($redone.selection -join ',') -cne "$bookmark,$bookmark,$bookmark") { throw 'Redo did not restore committed UTF-16 bookmark.' }
    $result.assertions += 'Accept preserves draft and writes one complete real font transaction; owner timing Discard only clears draft, then actual owner Undo/Redo restores complete events and UTF-16 bookmarks'
    Click-Target 'undo' $false
    $exitState = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
    Font-Assert $exitState $events $false $false $true $false
}
function Font-InteriorAssert($State, [string[]] $Events, [string] $Body, [int] $Caret, [bool] $Undo, [bool] $Redo, [bool] $Modified, [int[]] $Ids) {
    $styles = @(
        'Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1',
        'Style: 注釈,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1')
    if (!$State.tag_interior -or @($State.events).Count -ne 3 -or ($State.events -join "`n") -cne ($Events -join "`n") -or
        $State.body -cne $Body -or ($State.selection -join ',') -cne "$Caret,$Caret,$Caret" -or
        ($State.body_selection -join ',') -cne "$Caret,$Caret" -or
        $State.active_row -ne 0 -or ($State.selected_rows -join ',') -cne '0,1' -or ($State.ids -join ',') -cne ($Ids -join ',') -or
        $State.draft -or $State.can_undo -ne $Undo -or $State.can_redo -ne $Redo -or $State.modified -ne $Modified -or
        $State.start -cne '0:00:01.00' -or $State.end -cne '0:00:04.00' -or $State.actor -cne 'HTTP Actor' -or $State.effect -cne 'HTTP Effect' -or
        $State.title -cne 'Font tag-interior regression' -or $State.unknown_field -cne 'retained interior metadata' -or
        $State.script_type -cne 'v4.00+' -or $State.play_res_x -cne '1280' -or $State.play_res_y -cne '720' -or ($State.styles -join "`n") -cne ($styles -join "`n")) {
        throw 'Tag-interior literal complete events/styles/metadata/IDs/selected rows/native UTF-16 caret/history differ.'
    }
}
function Font-InteriorOwnerCapture {
    $before = Wait-State { param($s) !$s.open }
    $id = Window-Id $false
    $null = Request 'IO' $id '!KeyPress:F10'
    $null = Wait-State { param($s) $s.captureDone -eq ($before.captureDone + 1) }
}
function Font-InteriorScenario {
    $combining = "e$([char]0x0301)"
    $originalBody = '你😀{\b650\i1}A日本é🌏 tail'
    $changedBody = '你😀{\b650\i1\fs31}A日本é🌏 tail'
    $original = @(
        'Dialogue: 3,0:00:01.00,0:00:04.00,Default,HTTP Actor,11,22,33,HTTP Effect,你😀{\b650\i1}A日本é🌏 tail',
        "Dialogue: 7,0:00:05.00,0:00:08.00,Default,Second,44,55,66,Second Effect,{\b650\i1\u0}${combining}éB日本é🌏 tail",
        'Comment: 5,0:00:09.00,0:00:12.00,Default,Untouched,77,88,99,Comment Effect,unselected unchanged')
    $changed = @(
        'Dialogue: 3,0:00:01.00,0:00:04.00,Default,HTTP Actor,11,22,33,HTTP Effect,你😀{\b650\i1\fs31}A日本é🌏 tail',
        "Dialogue: 7,0:00:05.00,0:00:08.00,Default,Second,44,55,66,Second Effect,{\b650\i1\u0}${combining}é{\fs31}B日本é🌏 tail",
        'Comment: 5,0:00:09.00,0:00:12.00,Default,Untouched,77,88,99,Comment Effect,unselected unchanged')
    $initial = Wait-State { param($s) !$s.open -and $s.tag_interior }
    $ids = @($initial.ids)
    if ($ids.Count -ne 3 -or @($ids | Select-Object -Unique).Count -ne 3) { throw 'Tag-interior fixture lacks three distinct baseline IDs.' }
    Font-InteriorAssert $initial $original $originalBody 0 $false $false $false $ids
    Click-Target 'body' $false
    $id = Window-Id $false
    $null = Request 'IO' $id '!KeyPress:Home'
    $position = Wait-State { param($s) ($s.selection -join ',') -ceq '0,0,0' }
    for ($step = 0; $step -lt 11 -and $position.selection[0] -lt 11; $step++) {
        $previous = $position.selection[0]
        $null = Request 'IO' $id '!KeyPress:Right'
        $position = Wait-State { param($s) $s.selection[0] -ne $previous }
        if ($position.selection[0] -gt 11) { throw 'Native body navigation skipped the required complete-block interior caret.' }
    }
    Font-InteriorAssert $position $original $originalBody 11 $false $false $false $ids
    $result.assertions += 'Owned native body navigation places UTF-16 caret 11 inside a complete override after CJK/supplementary emoji; other selected row begins with decomposed grapheme and different override prefix'
    $sourceBytes = [IO.File]::ReadAllBytes((Join-Path $outputPath 'font-input.ass'))
    foreach ($commit in @($false, $true)) {
        Click-Target 'open' $false
        $opened = Wait-State { param($s) $s.open -and $s.size -ceq '24' -and $s.italic -and !$s.replace }
        Font-InteriorAssert $opened $original $originalBody 11 $false $false $false $ids
        Type-Target 'size' '31'
        $preview = Wait-State { param($s) $s.open -and $s.size -ceq '31' -and $s.body -cne $originalBody }
        Font-Capture
        Font-InteriorAssert $preview $changed $changedBody 16 $false $false $false $ids
        if (!$commit) {
            Click-Target 'cancel' $true
            $cancelled = Wait-State { param($s) !$s.open }
            Font-InteriorAssert $cancelled $original $originalBody 11 $false $false $false $ids
            Font-InteriorOwnerCapture
            $result.assertions += 'Production font size-31 preview uses independent per-row literal grapheme anchors with clean history; native Cancel restores exact events, IDs, metadata and model/native caret 11'
        } else {
            Click-Target 'accept' $true
            $accepted = Wait-State { param($s) !$s.open -and $s.can_undo }
            Font-InteriorAssert $accepted $changed $changedBody 16 $true $false $true $ids
            Font-InteriorOwnerCapture
            Click-Target 'undo' $false
            $undone = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
            Font-InteriorAssert $undone $original $originalBody 11 $false $true $false $ids
            Click-Target 'redo' $false
            $redone = Wait-State { param($s) $s.can_undo -and !$s.can_redo }
            Font-InteriorAssert $redone $changed $changedBody 16 $true $false $true $ids
            Font-InteriorOwnerCapture
            $result.assertions += 'Native Accept, single Undo and Redo restore complete independent size-31 events, unchanged comment/IDs/styles/metadata/selected rows and exact native/model carets 11/16; actual SDK captures record preview and final owner'
            Click-Target 'undo' $false
            $exitState = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
            Font-InteriorAssert $exitState $original $originalBody 11 $false $true $false $ids
        }
    }
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'font-input.ass'))) -cne [Convert]::ToBase64String($sourceBytes)) {
        throw 'Tag-interior font preview/Cancel/Accept/Undo/Redo implicitly saved the source.'
    }
}
function Style-Key([string] $Command) {
    $id = Window-Id $false
    $null = Request 'IO' $id $Command
}
function Style-Numeric([string] $Name, [string] $Raw) {
    Type-Target $Name $Raw $false
    return Wait-State { param($s) $s.numeric.$Name.raw -ceq $Raw }
}
function Style-Valid([string] $Name, [string] $Raw) {
    $state = Style-Numeric $Name $Raw
    if (!$state.numeric.$Name.valid -or !$state.apply_enabled -or !$state.ok_enabled -or
        $state.draft.$Name -ne [double]$Raw) {
        throw "Style numeric field $Name did not accept its exact legal value."
    }
    return $state
}
function Style-Invalid([string] $Name, [string] $Prefix, [string] $Suffix) {
    $null = Style-Valid $Name $Prefix
    $before = Wait-State { param($s) $s.style_open -and $s.apply_enabled -and $s.preview_ready -and
        $s.numeric.$Name.raw -ceq $Prefix -and $s.draft.$Name -eq [double]$Prefix }
    Style-Key '!KeyPress:End'
    Style-Key ("!Type:" + $Suffix)
    $Raw = $Prefix + $Suffix
    $invalid = Wait-State { param($s) $s.numeric.$Name.raw -ceq $Raw }
    if ($invalid.numeric.$Name.valid -or $invalid.apply_enabled -or $invalid.ok_enabled -or
        $invalid.draft.entry -cne $before.draft.entry -or $invalid.revision -ne $before.revision -or
        $invalid.document.entry -cne $before.document.entry -or
        !$invalid.preview_ready -or !$invalid.preview -or !$before.preview -or
        $invalid.preview.fingerprint -cne $before.preview.fingerprint -or
        $invalid.preview.nonbackground_pixels -ne $before.preview.nonbackground_pixels -or
        $invalid.preview.width -ne $before.preview.width -or $invalid.preview.height -ne $before.preview.height) {
        throw "Invalid raw numeric input $Name=$Raw was rounded, accepted or leaked into draft/document/preview."
    }
    return $invalid
}
function Style-Empty([string] $Name, [string] $Expected, [bool] $Enter) {
    $before = Wait-State { param($s) $s.style_open -and $s.apply_enabled }
    if ($Enter) {
        $blocker = $(if ($Name -eq 'fontsize') { 'outlineWidth' } else { 'fontsize' })
        $blockerRaw = $before.numeric.$blocker.raw
        $null = Style-Invalid $blocker '2.2' '5'
    }
    Click-Target $Name $false
    Style-Key '!KeyPress:Ctrl+A'
    Style-Key '!KeyPress:Backspace'
    $empty = Wait-State { param($s) $s.numeric.$Name.raw -ceq '' }
    if ($empty.numeric.$Name.valid -or $empty.apply_enabled -or $empty.ok_enabled) {
        throw "Exact empty style field $Name was accepted before Enter or blur."
    }
    if ($Enter) {
        Style-Key '!KeyPress:Enter'
        $restored = Wait-State { param($s) $s.native_return_keyups -eq ($empty.native_return_keyups + 1) -and $s.numeric.$Name.raw -ceq $Expected }
        if (!$restored.style_open -or !$restored.numeric.$Name.valid -or $restored.numeric.$blocker.raw -cne '2.25' -or
            $restored.numeric.$blocker.valid -or $restored.apply_enabled -or $restored.ok_enabled -or
            $restored.applies -ne $before.applies -or $restored.revision -ne $before.revision -or
            $restored.document.entry -cne $before.document.entry) {
            throw "Enter did not commit the focused $Name default while the other invalid field blocked the complete form."
        }
        $restored = Style-Valid $blocker $blockerRaw
    } else {
        Click-Target 'bold' $false
        $restored = Wait-State { param($s) $s.numeric.$Name.raw -ceq $Expected }
        Click-Target 'bold' $false
        $null = Wait-State { param($s) $s.draft.bold -eq $empty.draft.bold }
    }
    if (!$restored.numeric.$Name.valid -or !$restored.apply_enabled -or !$restored.ok_enabled -or
        $restored.draft.$Name -ne [double]$Expected -or $restored.applies -ne $before.applies -or
        $restored.revision -ne $before.revision -or $restored.document.entry -cne $before.document.entry) {
        throw "Style $Name exact-empty default failed or its isolated empty-input scenario applied the dialog."
    }
}
function Style-AssertSeedSwatches($State) {
    $expected = @(@(255,255,255), @(255,0,0), @(0,0,0), @(0,0,0))
    if (@($State.swatches).Count -ne 4) { throw 'Actual style seed does not present all four color swatch elements.' }
    for ($slot = 0; $slot -lt 4; $slot++) {
        if (@($State.swatches[$slot]).Count -ne 3 -or ($State.swatches[$slot] -join ',') -cne ($expected[$slot] -join ',')) {
            throw "Actual style swatch $slot does not present its independent literal White/Red/Black/Black seed RGB."
        }
    }
}
function Style-NumericScenario($Baseline, [int] $Revision) {
    Click-Target 'open' $false
    $legacy = Wait-State { param($s) $s.style_open -and $s.generation -eq 1 }
    if ($legacy.numeric.fontsize.raw -cne '48.25' -or $legacy.numeric.outlineWidth.raw -cne '2.25' -or
        $legacy.numeric.fontsize.valid -or $legacy.numeric.outlineWidth.valid -or $legacy.apply_enabled -or $legacy.ok_enabled -or
        $legacy.draft.entry -cne $Baseline.document.entry) {
        throw 'Legacy high-precision ASS numeric text was rounded or permitted to commit on opening.'
    }
    Style-AssertSeedSwatches $legacy
    Click-Target 'apply' $false
    Click-Target 'accept' $false
    Click-Target 'fontsize' $false
    Style-Key '!KeyPress:Up'
    $blocked = Wait-State { param($s) $s.numeric_keyups -eq ($legacy.numeric_keyups + 1) }
    if (!$blocked.style_open -or $blocked.applies -ne 0 -or $blocked.revision -ne $Revision -or
        $blocked.document.entry -cne $Baseline.document.entry -or $blocked.numeric.fontsize.raw -cne '48.25') {
        throw 'Invalid legacy numeric input was stepped or committed by Apply/OK.'
    }
    $null = Style-Numeric 'fontsize' '48.2'
    $fixed = Style-Valid 'outlineWidth' '2.2'
    Style-AssertSeedSwatches $fixed
    $configuration = @(
        @('fontsize',0,10000,1,1,48), @('margin0',-10000,10000,0,1,0),
        @('margin1',-10000,10000,0,1,0), @('margin2',-10000,10000,0,1,0),
        @('outlineWidth',0,1000,1,0.1,0), @('shadowWidth',0,1000,1,0.1,0),
        @('scalex',0,10000,1,0.1,100), @('scaley',0,10000,1,0.1,100),
        @('angle',-360,360,1,0.1,0), @('spacing',0,1000,1,0.1,0))
    $index = 0
    foreach ($row in $configuration) {
        $n = $fixed.numeric.($row[0])
        if ($n.minimum -ne $row[1] -or $n.maximum -ne $row[2] -or $n.decimal_places -ne $row[3] -or
            $n.step -ne $row[4] -or $n.default -ne $row[5] -or $n.empty_default -ne $row[5]) {
            throw "Actual style spinner $($row[0]) configuration differs from its accepted numeric contract."
        }
        $bounds = $fixed.targets.($row[0] + 'Spinner').bounds
        foreach ($targetName in @($row[0], ('numericUp' + $index), ('numericDown' + $index))) {
            $b = $fixed.targets.$targetName.bounds
            if ($b.x1 -lt $bounds.x1 -or $b.y1 -lt $bounds.y1 -or $b.x2 -gt $bounds.x2 -or
                $b.y2 -gt $bounds.y2 -or $b.x2 -le $b.x1 -or $b.y2 -le $b.y1) {
                throw "Style spinner $($row[0]) real editor/arrow bounds are not contained in its rendered control."
            }
        }
        $up = $fixed.targets.('numericUp' + $index).bounds
        $down = $fixed.targets.('numericDown' + $index).bounds
        if ($up.y2 -gt $down.y1) { throw 'Style spinner arrow hit targets overlap.' }
        $index++
    }
    foreach ($pair in @(@('fontsize','48.2'), @('outlineWidth','2.2'), @('shadowWidth','0.0'),
            @('scalex','100.0'), @('scaley','100.0'), @('angle','0.0'), @('spacing','0.0'))) {
        $null = Style-Invalid $pair[0] '2.2' '5'
        $null = Style-Valid $pair[0] $pair[1]
    }
    $null = Style-Invalid 'fontsize' '-0' '.1'
    $zero = Style-Valid 'fontsize' '0.0'
    Click-Target 'numericDown0' $false
    Style-Key '!KeyPress:Down'
    $lower = Wait-State { param($s) $s.numeric_keyups -eq ($zero.numeric_keyups + 1) -and $s.numeric.fontsize.raw -ceq '0.0' }
    if ($lower.draft.fontsize -ne 0) { throw 'Font lower bound stepped below zero.' }
    $null = Style-Valid 'fontsize' '48.2'
    foreach ($pair in @(@('angle','-360.0','numericDown8'), @('angle','360.0','numericUp8'),
            @('margin0','-10000','numericDown1'), @('margin0','10000','numericUp1'))) {
        $atBound = Style-Valid $pair[0] $pair[1]
        Click-Target $pair[2] $false
        Click-Target $pair[0] $false
        Style-Key '!KeyPress:Up'
        $ack = Wait-State { param($s) $s.numeric_keyups -eq ($atBound.numeric_keyups + 1) }
        if ($pair[1] -in @('-360.0','-10000')) {
            $expected = $(if ($pair[0] -eq 'angle') { '-359.9' } else { '-9999' })
        } else { $expected = $pair[1] }
        if ($ack.numeric.($pair[0]).raw -cne $expected) { throw 'Style arrow boundary or one-key step was not exact.' }
    }
    $null = Style-Valid 'angle' '0.0'
    $null = Style-Valid 'margin0' '0'
    foreach ($parts in @(@('-1000','1'), @('1000','1'), @('-2147','483648'), @('2147','483647'),
            @('-2147','483649'), @('2147','483648'), @('1','.0'))) {
        $null = Style-Invalid 'margin1' $parts[0] $parts[1]
        $null = Style-Valid 'margin1' '0'
    }
    foreach ($pair in @(@('fontsize','48.2','49.2',0), @('outlineWidth','2.2','2.3',4), @('scalex','100.0','100.1',6))) {
        $null = Style-Valid $pair[0] $pair[1]
        Click-Target ("numericUp" + $pair[3]) $false
        $null = Wait-State { param($s) $s.numeric.($pair[0]).raw -ceq $pair[2] -and $s.draft.($pair[0]) -eq [double]$pair[2] }
        Click-Target ("numericDown" + $pair[3]) $false
        $null = Wait-State { param($s) $s.numeric.($pair[0]).raw -ceq $pair[1] }
        Click-Target $pair[0] $false
        Style-Key '!KeyDown:Up'
        $down = Wait-State { param($s) $s.numeric.($pair[0]).raw -ceq $pair[2] }
        Style-Key '!KeyUp:Up'
        $up = Wait-State { param($s) $s.numeric_keyups -eq ($down.numeric_keyups + 1) }
        if ($up.numeric.($pair[0]).raw -cne $pair[2]) { throw 'KeyUp stepped a style spinner twice or emitted floating-point tail digits.' }
        Style-Key '!KeyPress:Down'
        $back = Wait-State { param($s) $s.numeric_keyups -eq ($up.numeric_keyups + 1) }
        if ($back.numeric.($pair[0]).raw -cne $pair[1]) { throw 'Native Down did not produce exactly one inverse style step.' }
    }
    foreach ($pair in @(@('fontsize','48.0',$true), @('scalex','100.0',$true), @('scaley','100.0',$false),
            @('outlineWidth','0.0',$false), @('shadowWidth','0.0',$true), @('spacing','0.0',$false),
            @('angle','0.0',$true), @('margin0','0',$false), @('margin1','0',$true), @('margin2','0',$false))) {
        Style-Empty $pair[0] $pair[1] $pair[2]
    }
    $beforeCancel = Wait-State { param($s) $s.apply_enabled }
    if ($beforeCancel.document.entry -cne $Baseline.document.entry -or $beforeCancel.revision -ne $Revision -or
        $beforeCancel.applies -ne 0 -or $beforeCancel.can_undo -or !$beforeCancel.events_unchanged) {
        throw 'Native numeric draft editing mutated the real document or history before Apply.'
    }
    Click-Target 'cancel' $false
    $cancelled = Wait-State { param($s) !$s.style_open -and $s.completions -eq 1 }
    if ($cancelled.document.entry -cne $Baseline.document.entry -or $cancelled.revision -ne $Revision -or
        $cancelled.can_undo -or $cancelled.can_redo -or $cancelled.modified -or !$cancelled.events_unchanged) {
        throw 'Cancel committed unaccepted numeric values or changed complete document/history state.'
    }
    $result.assertions += 'Legacy raw precision blocks Apply/OK until repaired; ten real numeric configurations/geometry and literal White/Red/Black/Black swatch presentation survive invalid and repaired states'
    $result.assertions += 'Seven one-decimal fields reject raw overprecision without draft/document/preview mutation; margins reject fractional/domain/int overflow text'
    $result.assertions += 'Native arrows and unmodified Up/Down make single fixed-format steps with KeyUp acknowledgements and inclusive angle/margin/font boundaries'
    $result.assertions += 'Exact empty numeric input commits field-specific defaults only on Enter/blur; pre-Apply Cancel preserves full baseline/history'
}
function Style-Scenario {
    $baseline = Wait-State { param($s) !$s.style_open -and !$s.open }
    $revision = $baseline.revision
    if ($baseline.can_undo -or $baseline.can_redo -or $baseline.modified -or !$baseline.events_unchanged -or $baseline.styles_count -ne 2) {
        throw 'Actual repository document seed is not a clean multi-style history baseline.'
    }
    $fields = $baseline.document.entry.Substring(7).Split(',')
    if ($fields.Count -ne 23) { throw 'Unexpected complete ASS style entry in actual seed.' }
    $fields[2] = '44.5'; $fields[3] = '&H40332211'; $fields[7] = '-1'; $fields[9] = '-1'
    $fields[11] = '115'; $fields[16] = '3.5'; $fields[18] = '9'; $fields[19] = '-120'
    $expectedEntry = 'Style: ' + ($fields -join ',')
    Style-NumericScenario $baseline $revision
    Click-Target 'open' $false
    $null = Wait-State { param($s) $s.style_open -and $s.generation -eq 2 }
    $null = Style-Numeric 'fontsize' '48.2'
    $null = Style-Valid 'outlineWidth' '2.2'
    $initial = Wait-State { param($s) $s.preview.nonbackground_pixels -gt 100 }
    $initialPreview = $initial.preview.fingerprint
    foreach ($edit in @(@('fontsize','44.5'), @('margin0','-120'), @('outlineWidth','3.5'), @('scalex','115'))) {
        Type-Target $edit[0] $edit[1] $false
        $name = $edit[0]; $expected = [double]$edit[1]
        $null = Wait-State { param($s) $s.draft.$name -eq $expected }
    }
    Click-Target 'bold' $false
    $null = Wait-State { param($s) $s.draft.bold }
    Click-Target 'underline' $false
    $null = Wait-State { param($s) $s.draft.underline }
    Click-Target 'align9' $false
    $edited = Wait-State { param($s) $s.draft.alignment -eq 9 -and $s.preview.nonbackground_pixels -gt 100 }
    if ($edited.revision -ne $revision -or $edited.document.entry -cne $baseline.document.entry -or $edited.can_undo -or
        $edited.preview.fingerprint -ceq $initialPreview) { throw 'Style draft/actual libass preview failed to remain separate from document history.' }
    $result.assertions += 'Multiple numeric, checkbox and alignment inputs change draft and actual preview without document mutation'
    Click-Target 'color0' $false
    $null = Wait-State { param($s) $s.open }
    Type-Target 'ass' '&H332211&'
    $nested = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,0' }
    if ($nested.revision -ne $revision) { throw 'Nested RGB-only ASS preview mutated the document.' }
    Type-Target 'alpha' '&HA0&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,160' }
    Click-Target 'cancel' $true
    $restored = Wait-State { param($s) !$s.open -and $s.style_open -and ($s.draft.primary -join ',') -eq '255,255,255,0' }
    if ($restored.revision -ne $revision -or $restored.document.entry -cne $baseline.document.entry) { throw 'Nested color cancellation failed to restore draft/document.' }
    $result.assertions += 'Nested RGB-only ASS preserves alpha and independent alpha cancellation restores live style draft'
    Click-Target 'color0' $false
    $null = Wait-State { param($s) $s.open }
    Type-Target 'ass' '&H332211&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,0' }
    Type-Target 'alpha' '&H40&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,64' }
    Click-Target 'accept' $true
    $accepted = Wait-State { param($s) !$s.open -and ($s.draft.primary -join ',') -eq '17,34,51,64' }
    if ($accepted.revision -ne $revision -or $accepted.document.entry -cne $baseline.document.entry) { throw 'Nested color acceptance committed the document before Apply.' }
    Click-Target 'apply' $false
    $applied = Wait-State { param($s) $s.applies -eq 1 -and $s.revision -eq ($revision + 1) }
    if (!$applied.style_open -or $applied.document.entry -cne $expectedEntry -or !$applied.events_unchanged -or
        !$applied.can_undo -or $applied.can_redo -or !$applied.modified -or $applied.styles_count -ne 2) {
        throw 'Actual ApplyStyle did not commit the complete expected style as one history entry while keeping the dialog open.'
    }
    $result.assertions += 'Apply commits the complete expected ASS style once via actual SubtitleDocument.ApplyStyle'
    Type-Target 'fontsize' '99' $false
    $null = Wait-State { param($s) $s.draft.fontsize -eq 99 }
    Click-Target 'cancel' $false
    $closed = Wait-State { param($s) !$s.style_open -and $s.completions -eq 2 }
    if ($closed.revision -ne ($revision + 1) -or $closed.document.entry -cne $expectedEntry) { throw 'Style Cancel after Apply committed the later unaccepted draft.' }
    Click-Target 'undo' $false
    $undone = Wait-State { param($s) $s.undoes -eq 1 -and $s.revision -eq ($revision + 2) }
    if ($undone.document.entry -cne $baseline.document.entry -or !$undone.events_unchanged -or $undone.modified -or $undone.can_undo -or !$undone.can_redo) {
        throw 'Actual Undo did not restore full style/events/clean checkpoint and history.'
    }
    Click-Target 'redo' $false
    $redone = Wait-State { param($s) $s.redoes -eq 1 -and $s.revision -eq ($revision + 3) }
    if ($redone.document.entry -cne $expectedEntry -or !$redone.events_unchanged -or !$redone.modified -or !$redone.can_undo -or $redone.can_redo) {
        throw 'Actual Redo did not restore the full committed style/events/history.'
    }
    $result.assertions += 'Cancel preserves applied style; actual Undo and Redo restore full style/events/checkpoint and revisions'
    Click-Target 'open' $false
    $reopened = Wait-State { param($s) $s.style_open -and $s.generation -eq 3 -and $s.preview.nonbackground_pixels -gt 100 }
    if ($reopened.draft.entry -cne $expectedEntry) { throw 'Reopened actual Style dialog did not load the complete committed style.' }
    Click-Target 'cancel' $false
    $final = Wait-State { param($s) !$s.style_open -and $s.completions -eq 3 }
    if ($final.document.entry -cne $expectedEntry -or $final.revision -ne ($revision + 3)) { throw 'Reopened Cancel changed committed style or history.' }
    $fields[2] = '48'
    $enterExpectedEntry = 'Style: ' + ($fields -join ',')
    Click-Target 'open' $false
    $enterOpened = Wait-State { param($s) $s.style_open -and $s.generation -eq 4 -and $s.preview.nonbackground_pixels -gt 100 }
    if ($enterOpened.draft.entry -cne $expectedEntry) { throw 'Legal Enter scenario did not reopen the complete first applied style.' }
    Click-Target 'fontsize' $false
    Style-Key '!KeyPress:Ctrl+A'
    Style-Key '!KeyPress:Backspace'
    $enterEmpty = Wait-State { param($s) $s.numeric.fontsize.raw -ceq '' }
    if ($enterEmpty.numeric.fontsize.valid -or $enterEmpty.apply_enabled -or $enterEmpty.ok_enabled -or
        $enterEmpty.revision -ne ($revision + 3) -or $enterEmpty.document.entry -cne $expectedEntry) {
        throw 'Clearing font size committed a default before native Enter.'
    }
    Style-Key '!KeyPress:Enter'
    $enterApplied = Wait-State { param($s) !$s.style_open -and $s.applies -eq 2 -and $s.completions -eq 4 -and $s.revision -eq ($revision + 4) -and $s.native_return_keyups -eq ($enterEmpty.native_return_keyups + 1) }
    if ($enterApplied.document.entry -cne $enterExpectedEntry -or !$enterApplied.events_unchanged -or
        !$enterApplied.can_undo -or $enterApplied.can_redo -or !$enterApplied.modified -or $enterApplied.styles_count -ne 2) {
        throw 'Native Enter did not commit literal font default 48 with the complete remaining style and close as one history entry.'
    }
    Click-Target 'undo' $false
    $enterUndone = Wait-State { param($s) $s.undoes -eq 2 -and $s.revision -eq ($revision + 5) }
    if ($enterUndone.document.entry -cne $expectedEntry -or !$enterUndone.events_unchanged -or
        !$enterUndone.modified -or !$enterUndone.can_undo -or !$enterUndone.can_redo -or $enterUndone.styles_count -ne 2) {
        throw 'Undo of native Enter did not exactly restore the full first applied style with its existing history.'
    }
    Click-Target 'redo' $false
    $enterRedone = Wait-State { param($s) $s.redoes -eq 2 -and $s.revision -eq ($revision + 6) }
    if ($enterRedone.document.entry -cne $enterExpectedEntry -or !$enterRedone.events_unchanged -or
        !$enterRedone.modified -or !$enterRedone.can_undo -or $enterRedone.can_redo -or $enterRedone.styles_count -ne 2 -or
        $enterRedone.applies -ne 2 -or $enterRedone.completions -ne 4 -or $enterRedone.generation -ne 4) {
        throw 'Redo of native Enter did not exactly restore the complete literal font-default style and six-revision history.'
    }
    $result.assertions += 'Native Enter commits focused empty font default 48, accepts the otherwise legal full form, closes once and supports exact Undo/Redo'
}
function Manager-DecisionProbe {
    if ($Transport -ne 'http') { throw 'The Manager MessageBox boundary probe requires HTTP, not a direct substitute.' }
    $baseline = Wait-State { param($s) !$s.manager_open }
    $expectedCanRedo = $false
    if ($baseline.baseline_current_fontsize -ne 24 -or $baseline.baseline_storage_fontsize -ne 36) {
        throw 'The actual pilot baseline is not independently fixed at current Default 24 points and storage Default 36 points.'
    }
    if ($baseline.can_redo -ne $expectedCanRedo) { throw 'Freshly loaded Manager pilot document unexpectedly has redo history.' }
    Click-Target 'open' $false
    $opened = Wait-State { param($s) $s.manager_open -and $s.geometry_ready }
    if (!$opened.owner_enabled -or $opened.revision -ne $baseline.revision -or $opened.can_undo -or
        $opened.can_redo -ne $expectedCanRedo -or $opened.modified) {
        throw 'Production Manager opening did not remain modeless with clean document history.'
    }
    Click-Target 'current0' $false
    Click-Target 'currentTransfer' $false
    $question = Wait-State { param($s) $s.message_open -and $s.request_active -and $s.message_created -eq 1 -and $s.geometry_ready }
    if ($question.message_title -cne 'Style name collision' -or $question.message_text -notmatch '"Default"' -or
        $question.revision -ne $baseline.revision -or $question.can_redo -ne $expectedCanRedo -or !$question.events_unchanged) {
        throw 'The actual synchronous SDK MessageBox did not expose the expected Manager collision request.'
    }
    Manager-Capture $question 1
    Click-Target 'message_no' $false
    $returned = Wait-State { param($s) !$s.message_open -and !$s.request_active -and $s.message_returned -eq 1 }
    if (($returned.styles -join "`n") -cne ($baseline.styles -join "`n") -or
        ($returned.storage -join "`n") -cne ($opened.storage -join "`n") -or $returned.can_undo -or
        $returned.can_redo -ne $expectedCanRedo -or $returned.modified -or
        $returned.revision -ne $baseline.revision -or !$returned.events_unchanged) {
        throw 'The real HTTP MessageBox No decision changed document, storage or history.'
    }
    $result.assertions += 'HTTP Controls and native No IO remain serviced inside the synchronous SDK MessageBox modal loop'
    $result.assertions += 'Production Manager collision rejection preserves complete current/storage styles, event IDs and history'
    Click-Target 'close' $false
    $null = Wait-State { param($s) !$s.manager_open }
}

function Manager-Capture($State, [int] $Number) {
    if (!$CaptureDialogs) { return }
    $t = $State.targets.message_no
    $id = Window-Id $false $t.bounds $t.window_title
    $null = Request 'IO' $id '!KeyPress:F10'
    $captured = Wait-State { param($s) $s.capture_error -or $s.captures -ccontains "message-$Number.bmp" }
    if ($captured.capture_error) { throw "Explicit HTTP F10 capture failed: $($captured.capture_error)" }
    $file = Join-Path $outputPath "message-$Number.bmp"
    if (!(Test-Path -LiteralPath $file) -or (Get-Item -LiteralPath $file).Length -le 54) { throw 'F10 callback did not write its real owned-window BMP.' }
    $result.assertions += "Dedicated HTTP F10 captured actual SDK message $Number before the next mutation"
}
function Manager-Key([string] $Target, [string] $Command) {
    $state = Wait-State { param($s) $s.targets.$Target }
    $t = $state.targets.$Target
    $id = Window-Id $false $t.bounds $t.window_title ($t.kind -eq 'composition')
    $null = Request 'IO' $id $Command
}
function Manager-Type([string] $Target, [string] $Text) {
    Click-Target $Target $false
    Manager-Key $Target '!KeyPress:Ctrl+A'
    Manager-Key $Target "!Type:$Text"
}
function Manager-Assert($State, [string[]] $Styles, [string[]] $Default, [string[]] $Review,
        [long] $Revision, [bool] $Undo, [bool] $Redo, [bool] $Modified, [string[]] $Events) {
    if (($State.styles -join "`n") -cne ($Styles -join "`n") -or
        ($State.default_storage -join "`n") -cne ($Default -join "`n") -or
        ($State.review_storage -join "`n") -cne ($Review -join "`n") -or
        ($State.events -join "`n") -cne ($Events -join "`n") -or !$State.events_unchanged -or
        $State.revision -ne $Revision -or $State.can_undo -ne $Undo -or $State.can_redo -ne $Redo -or $State.modified -ne $Modified) {
        throw 'Complete independent Manager document/catalog/event/history oracle mismatch.'
    }
    if ($State.manager_open -and !$State.prompt_open -and !$State.style_open -and !$State.message_open) {
        $names = @($Styles | ForEach-Object { $_.Substring(7).Split(',')[0] })
        if (($State.current_items -join "`n") -cne ($names -join "`n") -or !$State.owner_enabled -or $State.blocking) {
            throw 'Modeless Manager list did not refresh to the complete expected style order.'
        }
    }
}
function Manager-Catalog([string] $Name) {
    Click-Target 'catalog' $false
    Manager-Key 'catalog' '!KeyPress:Home'
    if ($Name -ceq 'HTTP Review') { Manager-Key 'catalog' '!KeyPress:Down' }
    Manager-Key 'catalog' '!KeyPress:Enter'
    return Wait-State { param($s) $s.catalog -ceq $Name -and $s.geometry_ready }
}
function Manager-Scenario {
    if ($Transport -ne 'http') { throw 'Representative Manager acceptance requires real HTTP.' }
    $suffix = ',&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1'
    $d24 = 'Style: Default,Arial,24' + $suffix
    $d36 = 'Style: Default,Arial,36' + $suffix
    $note = 'Style: 注釈,Arial,20' + $suffix
    $s28 = 'Style: HTTP Spare,Arial,28' + $suffix
    $s42 = 'Style: HTTP Spare,Arial,42' + $suffix
    $initial = @($d24,$note,$s28); $stored = @($d36,$s42); $review = @($d24,$s28)
    $transferred = @($d24,$note,$s42); $top = @($s42,$d24,$note)
    $baseline = Wait-State { param($s) !$s.manager_open -and $s.geometry_ready }
    $rev = $baseline.revision; $events = @($baseline.events)
    if ($events.Count -ne 6 -or ($baseline.catalogs -join ',') -cne 'Default') { throw 'Independent Unicode fixture/catalog prerequisites failed.' }
    Manager-Assert $baseline $initial $stored @() $rev $false $false $false $events
    Click-Target 'open' $false
    $opened = Wait-State { param($s) $s.manager_open -and $s.generations -eq 1 -and $s.geometry_ready }
    Manager-Assert $opened $initial $stored @() $rev $false $false $false $events
    Click-Target 'open' $false
    $same = Wait-State { param($s) $s.opens -eq 2 -and $s.singleton }
    Manager-Assert $same $initial $stored @() $rev $false $false $false $events
    Click-Target 'catalogNew' $false
    $prompt = Wait-State { param($s) $s.prompt_open -and $s.geometry_ready }
    if (!$prompt.blocking -or $prompt.owner_enabled -or $prompt.manager_enabled) { throw 'New catalog prompt did not block Manager and owner.' }
    Manager-Type 'prompt_entry' 'HTTP Cancelled'
    $null = Wait-State { param($s) $s.prompt_text -ceq 'HTTP Cancelled' }
    Click-Target 'prompt_cancel' $false
    $cancelled = Wait-State { param($s) !$s.prompt_open -and $s.manager_enabled }
    Manager-Assert $cancelled $initial $stored @() $rev $false $false $false $events
    if (($cancelled.catalogs -join ',') -cne 'Default') { throw 'Cancelled catalog was persisted.' }
    Click-Target 'catalogNew' $false
    $null = Wait-State { param($s) $s.prompt_open -and $s.geometry_ready }
    Manager-Type 'prompt_entry' 'HTTP Review'
    $null = Wait-State { param($s) $s.prompt_text -ceq 'HTTP Review' }
    Click-Target 'prompt_accept' $false
    $new = Wait-State { param($s) !$s.prompt_open -and $s.catalog -ceq 'HTTP Review' -and $s.manager_enabled }
    Manager-Assert $new $initial $stored @() $rev $false $false $false $events
    if (($new.catalogs -join ',') -cne 'Default,HTTP Review') { throw 'Accepted catalog names mismatch.' }
    $null = Manager-Catalog 'Default'; $null = Manager-Catalog 'HTTP Review'
    Click-Target 'current0' $false
    $null = Wait-State { param($s) ($s.current_selected -join ',') -eq '0' }
    Manager-Key 'current0' '!KeyDown:Ctrl'
    Click-Target 'current2' $false
    Manager-Key 'current2' '!KeyUp:Ctrl'
    $null = Wait-State { param($s) ($s.current_selected -join ',') -eq '0,2' }
    Click-Target 'currentTransfer' $false
    $copied = Wait-State { param($s) $s.review_storage.Count -eq 2 }
    Manager-Assert $copied $initial $stored $review $rev $false $false $false $events
    $result.assertions += 'Catalog Cancel/create/switch and noncontiguous current transfer preserve complete document/events/clean history'
    $null = Manager-Catalog 'Default'
    Click-Target 'storage0' $false
    Manager-Key 'storage0' '!KeyDown:Ctrl'
    Click-Target 'storage1' $false
    Manager-Key 'storage1' '!KeyUp:Ctrl'
    $null = Wait-State { param($s) ($s.storage_selected -join ',') -eq '0,1' }
    Click-Target 'storageTransfer' $false
    $q1 = Wait-State { param($s) $s.message_open -and $s.message_created -eq 1 -and $s.geometry_ready }
    if (!$q1.request_active -or $q1.message_title -cne 'Style name collision' -or $q1.message_text -notmatch '"Default"') { throw 'Default collision was not the real SDK question.' }
    Manager-Assert $q1 $initial $stored $review $rev $false $false $false $events
    Manager-Capture $q1 1
    Click-Target 'message_no' $false
    $q2 = Wait-State { param($s) $s.message_open -and $s.message_created -eq 2 -and $s.message_returned -eq 1 -and $s.geometry_ready }
    if (!$q2.request_active -or $q2.message_text -notmatch '"HTTP Spare"') { throw 'Spare collision was not the second actual SDK question.' }
    Manager-Assert $q2 $initial $stored $review $rev $false $false $false $events
    Manager-Capture $q2 2
    Click-Target 'message_yes' $false
    $done = Wait-State { param($s) !$s.message_open -and !$s.request_active -and $s.message_returned -eq 2 -and $s.revision -eq ($rev+1) }
    Manager-Assert $done $transferred $stored $review ($rev+1) $true $false $true $events
    Click-Target 'undo' $false
    $undone = Wait-State { param($s) $s.revision -eq ($rev+2) -and ($s.current_items -join ',') -ceq 'Default,注釈,HTTP Spare' }
    Manager-Assert $undone $initial $stored $review ($rev+2) $false $true $false $events
    Click-Target 'redo' $false
    $redone = Wait-State { param($s) $s.revision -eq ($rev+3) }
    Manager-Assert $redone $transferred $stored $review ($rev+3) $true $false $true $events
    $result.assertions += 'Two real SDK collisions No/Yes yield one document transaction proved by owner HTTP Undo to baseline and Redo'
    Click-Target 'current2' $false
    $null = Wait-State { param($s) ($s.current_selected -join ',') -eq '2' }
    Click-Target 'currentTop' $false
    $moved = Wait-State { param($s) $s.revision -eq ($rev+4) -and ($s.current_items -join ',') -ceq 'HTTP Spare,Default,注釈' }
    Manager-Assert $moved $top $stored $review ($rev+4) $true $false $true $events
    Click-Target 'undo' $false
    $back = Wait-State { param($s) $s.revision -eq ($rev+5) -and ($s.current_items -join ',') -ceq 'Default,注釈,HTTP Spare' }
    Manager-Assert $back $transferred $stored $review ($rev+5) $true $true $true $events
    Click-Target 'redo' $false
    $again = Wait-State { param($s) $s.revision -eq ($rev+6) -and ($s.current_items -join ',') -ceq 'HTTP Spare,Default,注釈' }
    Manager-Assert $again $top $stored $review ($rev+6) $true $false $true $events
    Click-Target 'current0' $false
    $null = Wait-State { param($s) ($s.current_selected -join ',') -eq '0' }
    Click-Target 'currentEdit' $false
    $edit = Wait-State { param($s) $s.style_open -and $s.geometry_ready }
    if (!$edit.blocking -or $edit.owner_enabled -or $edit.manager_enabled -or $edit.draft_fontsize -ne 42) { throw 'Nested current editor is not blocking with independent Spare42 seed.' }
    Manager-Type 'fontsize' '99'
    $draft = Wait-State { param($s) $s.draft_fontsize -eq 99 }
    Manager-Assert $draft $top $stored $review ($rev+6) $true $false $true $events
    Click-Target 'style_cancel' $false
    $restored = Wait-State { param($s) !$s.style_open -and $s.manager_enabled }
    Manager-Assert $restored $top $stored $review ($rev+6) $true $false $true $events
    $result.assertions += 'Top and owner Undo/Redo refresh modeless Manager; blocking nested Edit99 Cancel preserves complete data/history'
    $null = Manager-Catalog 'HTTP Review'
    Click-Target 'close' $false
    $closed = Wait-State { param($s) !$s.manager_open -and $s.manager_absent }
    Manager-Assert $closed $top $stored $review ($rev+6) $true $false $true $events
    Click-Target 'open' $false
    $reopened = Wait-State { param($s) $s.manager_open -and $s.generations -eq 2 -and $s.opens -eq 3 -and $s.geometry_ready }
    Manager-Assert $reopened $top $stored $review ($rev+6) $true $false $true $events
    if ($reopened.catalog -cne 'HTTP Review' -or ($reopened.catalogs -join ',') -cne 'Default,HTTP Review') { throw 'Production reopen lost selected catalog or persisted catalogs.' }
    Click-Target 'close' $false
    $null = Wait-State { param($s) !$s.manager_open -and $s.manager_absent }
    $script:managerExitState = Wait-State { param($s) !$s.manager_open -and $s.manager_absent }
    $result.assertions += 'Production OpenStyleManager singleton and genuine close/reopen preserve catalogs/current/storage'
}

. (Join-Path $repo 'tests/smoke/gacui_resample_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_shift_times_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_font_collector_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_export_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_timeline_files_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_timeline_links_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_dummy_video_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_video_aspect_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_video_overscan_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_video_pan_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_media_recent_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_scenechange_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_scenechange_auto_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_associated_media_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_open_http_scenario.ps1')

try {
    if ($Scenario -eq 'associated-media') { AssociatedMedia-Fixtures }
    if ($Scenario -eq 'media-recent') { MediaRecent-Fixtures }
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    if ($Scenario -eq 'font') { if ($FontCatalog) { Run-FontCatalog } else { Font-Scenario } }
    elseif ($Scenario -eq 'font-tag-interior') { Font-InteriorScenario }
    elseif ($Scenario -eq 'manager') {
        if ($DecisionProbe) { Manager-DecisionProbe } else { Manager-Scenario }
    }
    elseif ($Scenario -eq 'resample') { Resample-Scenario }
    elseif ($Scenario -eq 'shift-times') { Shift-Scenario }
    elseif ($Scenario -eq 'font-collector') { Collector-Scenario }
    elseif ($Scenario -eq 'export') { Export-Scenario }
    elseif ($Scenario -eq 'timeline') { Timeline-Scenario }
    elseif ($Scenario -eq 'timeline-links') { TimelineLinks-Scenario }
    elseif ($Scenario -eq 'dummy-video') { DummyVideo-Scenario }
    elseif ($Scenario -eq 'video-aspect') { VideoAspect-Scenario }
    elseif ($Scenario -eq 'video-overscan') { VideoOverscan-Scenario }
    elseif ($Scenario -eq 'video-pan') { VideoPan-Scenario }
    elseif ($Scenario -eq 'media-recent') { MediaRecent-Scenario }
    elseif ($Scenario -eq 'scenechange') { SceneChange-Scenario }
    elseif ($Scenario -eq 'scenechange-auto') { SceneChangeAuto-Scenario }
    elseif ($Scenario -eq 'associated-media') { AssociatedMedia-Scenario }
    elseif ($Scenario -eq 'audio-open') { AudioOpen-Scenario }
    elseif ($Scenario -eq 'style') { Style-Scenario }
    else {
    $null = Wait-State { param($s) !$s.open }
    Click-Target 'open' $false
    $null = Wait-State { param($s) $s.open -and $s.generation -eq 1 }
    Type-Target 'red' '42'
    $null = Wait-State { param($s) $s.current[0] -eq 42 }
    Type-Target 'green' '131'
    $null = Wait-State { param($s) $s.current[1] -eq 131 }
    Type-Target 'blue' '219'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '42,131,219,128' }
    Assert-Color $state @(42,131,219,128) @(1,2,3,128)
    $result.assertions += 'RGB input changes dialog color without committing or changing alpha'
    Type-Target 'ass' '&H332211&'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,128' }
    Assert-Color $state @(17,34,51,128) @(1,2,3,128)
    Type-Target 'alpha' '&H40&'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,64' }
    Assert-Color $state @(17,34,51,64) @(1,2,3,128)
    Click-Target 'cancel' $true
    $state = Wait-State { param($s) !$s.open -and $s.callbacks -eq 1 }
    Assert-Color $state @(1,2,3,128) @(1,2,3,128)
    if ($state.cancels -ne 1 -or $state.accepts -ne 0) { throw 'Cancel changed the committed-color update count.' }
    $result.assertions += 'Cancel completes once without committing the edited color'
    Click-Target 'open' $false
    $null = Wait-State { param($s) $s.open -and $s.generation -eq 2 }
    Type-Target 'ass' '&HC3B2A1&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '161,178,195,128' }
    Type-Target 'alpha' '&HFF&'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '161,178,195,255' }
    Assert-Color $state @(161,178,195,255) @(1,2,3,128)
    Click-Target 'accept' $true
    $state = Wait-State { param($s) !$s.open -and $s.callbacks -eq 2 }
    Assert-Color $state @(161,178,195,255) @(161,178,195,255)
    if ($state.cancels -ne 1 -or $state.accepts -ne 1) { throw 'Accept did not commit exactly once.' }
    $result.assertions += 'ASS BGR and independent alpha accept through one completed callback and committed-color update'
    }
    if ($Scenario -ne 'export') {
        $id = Window-Id $false
        $null = Request 'IO' $id '!Exit'
    }
    if ($Scenario -in @('timeline','media-recent','scenechange','scenechange-auto','audio-open')) {
        $question=Export-WaitState { param($s) $s.message_open -and $s.targets.message_no }
        if($question.message_title -cne 'Unsaved subtitle changes' -or !$question.message_text.Contains('pending audio timing')) { throw 'Pending timing draft did not use the existing owner Save/Discard/Cancel question.' }
        Export-Click 'message_no'
    }
    if ($Scenario -eq 'manager' -and !$DecisionProbe) {
        $question = Wait-State { param($s) $s.message_open -and $s.request_active -and $s.message_created -eq 3 -and $s.message_returned -eq 2 -and $s.geometry_ready }
        $before = $script:managerExitState
        if ($question.message_title -cne 'Unsaved subtitle changes' -or
            $question.message_text -cne "Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing." -or $question.manager_open) {
            throw 'Dirty production owner Exit did not expose the real Save/Discard question.'
        }
        Manager-Assert $question @($before.styles) @($before.default_storage) @($before.review_storage) `
            $before.revision $before.can_undo $before.can_redo $before.modified @($before.events)
        Manager-Capture $question 3
        Click-Target 'message_no' $false
    }
    if ($Scenario -eq 'resample') { Resample-DiscardExit }
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or !(Test-Path -LiteralPath (Join-Path $outputPath 'fixture-result.txt')) -or
        (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not complete normal bounded shutdown.' }
    if ($Scenario -eq 'manager' -and !$DecisionProbe) {
        $result.assertions += 'Dirty production owner Exit uses actual SDK Save/Discard No; actual exit0 and passed fixture verify complete preserved final history'
    }
    $result.normal_exit = $true
    if ($Scenario -eq 'export' -and ((Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch 'owner_ebu_teardown=true' -or
        (Test-Path -LiteralPath (Join-Path $outputPath 'ebu-owner-shutdown.stl')))) { throw 'EBU owner shutdown did not tear down the live modal child without producing output.' }
    $result.status = 'passed'
} catch {
    $result.error = $_.Exception.ToString()
    if ($result.error -match 'prerequisite_missing') { $result.status = 'prerequisite_missing' }
    throw
} finally {
    $result.elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
