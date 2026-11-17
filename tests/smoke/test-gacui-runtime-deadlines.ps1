#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [string] $Runner = 'tests/smoke/run-gacui-runtime-smoke.ps1',
    [string] $Debugger = (Get-Command cdb.exe -ErrorAction Stop).Source,
    [ValidateSet('Capture', 'WindowlessCapture', 'Workspace', 'NoDebugger', 'SlowDebugger', 'BadDebugger', 'Guards', 'ImageValidation')]
    [string[]] $Cases = @('ImageValidation', 'Capture', 'WindowlessCapture', 'Workspace', 'NoDebugger', 'SlowDebugger', 'BadDebugger', 'Guards')
)
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
$root = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (Test-Path -LiteralPath $root) { throw 'Use a new artifacts directory for each deadline test run.' }
New-Item -ItemType Directory -Path $root | Out-Null
$runnerPath = (Resolve-Path -LiteralPath $Runner).Path
$debuggerPath = (Resolve-Path -LiteralPath $Debugger).Path
$results = [Collections.Generic.List[object]]::new()
[ordered]@{
    base = (git rev-parse HEAD)
    runner_sha256 = (Get-FileHash -LiteralPath $runnerPath).Hash
    desktop_helper_sha256 = (Get-FileHash -LiteralPath 'tools/gui-resize-probe.ps1').Hash
    test_sha256 = (Get-FileHash -LiteralPath $PSCommandPath).Hash
    debugger_version = (Get-Item -LiteralPath $debuggerPath).VersionInfo.FileVersion
    cases = $Cases
    supervisor_timeout_seconds = 20
} | ConvertTo-Json | Set-Content (Join-Path $root 'tested-identity.json') -Encoding utf8NoBOM

function Assert-DeadlineTest([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}
function Invoke-DeadlineTestProcess([string]$File, [string[]]$Arguments, [string]$Directory, [int]$LimitMilliseconds) {
    $start = [Diagnostics.ProcessStartInfo]::new($File)
    $start.WorkingDirectory = $Directory
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($argument in $Arguments) { $start.ArgumentList.Add($argument) }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    $deadline = [Environment]::TickCount64 + $LimitMilliseconds
    $started = $false
    try {
        if (!$process.Start()) { throw 'Could not start the deadline test subprocess.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        $remaining = [int][Math]::Max(0, $deadline - [Environment]::TickCount64)
        if (!$process.WaitForExit($remaining)) { throw 'The deadline test subprocess exceeded its finite harness limit.' }
        $remaining = [int][Math]::Max(0, $deadline - [Environment]::TickCount64)
        if (![Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout, $stderr), $remaining)) {
            throw 'The deadline test subprocess output did not drain.'
        }
        return [pscustomobject]@{exit_code=$process.ExitCode; stdout=$stdout.Result; stderr=$stderr.Result}
    } finally {
        if ($started -and !$process.HasExited) { $process.Kill($true); $null = $process.WaitForExit(1000) }
        $process.Dispose()
    }
}
# A framework-only fixture avoids building/launching any application GUI. The
# unsignalled event gives CDB a stable real blocked stack, not a mocked collector.
$fixtureSource = Join-Path $root 'blocked-target.cs'
$fixture = Join-Path $root 'blocked-target.exe'
$windowlessFixture = Join-Path $root 'blocked-target-windowless.exe'
@'
using System;
using System.IO;
using System.Threading;
using System.Runtime.InteropServices;
static class BlockedTarget {
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr CreateWindowExW(uint exStyle, string className, string title, uint style,
        int x, int y, int width, int height, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr parameter);
    static void Main(string[] args) {
        if (args.Length == 0) {
#if !WINDOWLESS
            // Keep a hidden native top-level window for the windowed cases.
            if (CreateWindowExW(0, "STATIC", "Owned blocked deadline fixture", 0, 0, 0, 1, 1,
                IntPtr.Zero, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero) == IntPtr.Zero)
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
#endif
            File.WriteAllText("blocked-target-ready.txt", "waiting");
        }
        // Bound the fixture lifetime even if its owner is interrupted.
        using (var gate = new ManualResetEvent(false)) gate.WaitOne(30000);
    }
}
'@ | Set-Content -LiteralPath $fixtureSource -Encoding utf8NoBOM
$compiler = Join-Path $env:WINDIR 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
$targets = @(
    if (@($Cases | Where-Object { $_ -notin @('ImageValidation', 'WindowlessCapture') }).Count -gt 0) { $fixture }
    if ($Cases -contains 'WindowlessCapture') { $windowlessFixture }
)
foreach ($target in $targets) {
    $compilerArguments = @('/nologo', '/optimize+', '/platform:x64', ('/out:' + $target))
    if ($target -eq $windowlessFixture) { $compilerArguments += @('/target:winexe', '/define:WINDOWLESS') }
    $compiled = Invoke-DeadlineTestProcess $compiler ($compilerArguments + $fixtureSource) $repo 10000
    if ($compiled.exit_code -ne 0) { throw ('Compiling the blocked fixture failed: ' + $compiled.stdout + $compiled.stderr) }
}
$badDebugger = Join-Path $root 'not-a-debugger.exe'
[IO.File]::WriteAllText($badDebugger, 'This is deliberately not a PE executable.')
$originalDebugger = $env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER
try {
    foreach ($case in $Cases) {
        $caseRoot = Join-Path $root $case
        New-Item -ItemType Directory -Path $caseRoot | Out-Null
        $result = [ordered]@{case=$case; status='failed'; error=$null}
        $results.Add($result)
        try {
            if ($case -eq 'ImageValidation') {
                $tokens = $null; $parseErrors = $null
                $ast = [Management.Automation.Language.Parser]::ParseFile($runnerPath, [ref]$tokens, [ref]$parseErrors)
                Assert-DeadlineTest ($parseErrors.Count -eq 0) 'The runner did not parse.'
                $definition = @($ast.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -ceq 'Assert-RuntimeDebuggerImage'}, $true))
                Assert-DeadlineTest ($definition.Count -eq 1) 'The debugger image guard is ambiguous.'
                . ([scriptblock]::Create($definition[0].Extent.Text))
                Assert-RuntimeDebuggerImage $debuggerPath
                $began = [Environment]::TickCount64
                $rejected = $false
                try { Assert-RuntimeDebuggerImage $badDebugger } catch { $rejected = $true }
                Assert-DeadlineTest ($rejected -and [Environment]::TickCount64 - $began -lt 2000) 'A malformed debugger image was not rejected before entering the OS loader.'
                $exclusive = [IO.File]::Open($badDebugger, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
                $exclusive.Dispose()
                $detected = $false
                try {
                    & {
                        function Assert-RuntimeDebuggerImage([string]$Path) { }
                        $rejected = $false
                        try { Assert-RuntimeDebuggerImage $badDebugger } catch { $rejected = $true }
                        Assert-DeadlineTest $rejected 'Counterfactual accepted the malformed debugger image.'
                    }
                } catch {
                    if (!$_.Exception.Message.Contains('Counterfactual accepted')) { throw }
                    $detected = $true
                }
                Assert-DeadlineTest $detected 'The image validation test did not detect a buildable no-op guard.'
                Assert-RuntimeDebuggerImage $debuggerPath
                $result.no_op_guard_detected = $detected
            } elseif ($case -eq 'Guards') {
                $tokens = $null; $parseErrors = $null
                $ast = [Management.Automation.Language.Parser]::ParseFile($runnerPath, [ref]$tokens, [ref]$parseErrors)
                Assert-DeadlineTest ($parseErrors.Count -eq 0) 'The runner did not parse.'
                foreach ($name in @('New-RuntimeDeadlineBudget', 'Get-RuntimeRemainingMilliseconds', 'Assert-RuntimeDebuggerImage', 'Save-RuntimeFailureEvidence', 'Stop-RuntimeSession')) {
                    $definition = @($ast.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -ceq $name}, $true))
                    Assert-DeadlineTest ($definition.Count -eq 1) ('Expected exactly one runner function: ' + $name)
                    . ([scriptblock]::Create($definition[0].Extent.Text))
                }
                $native = @($ast.FindAll({param($node) $node -is [Management.Automation.Language.CommandAst] -and $node.GetCommandName() -ceq 'Add-Type' -and $node.Extent.Text.Contains('public static class RuntimeFailureNative')}, $true))
                Assert-DeadlineTest ($native.Count -eq 1) 'The runner native identity helper is ambiguous.'
                . ([scriptblock]::Create($native[0].Extent.Text))
                $source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
                $definition = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
                Assert-DeadlineTest ($definition.Count -eq 1) 'The private-desktop owner is ambiguous.'
                Add-Type -TypeDefinition $definition[0].Groups['code'].Value
                $budget = New-RuntimeDeadlineBudget 100000 $true
                Assert-DeadlineTest ($budget.scenario_deadline_tick -eq 85000 -and $budget.collection_deadline_tick -eq 93000 -and $budget.worker_deadline_tick -eq 98000 -and $budget.supervisor_deadline_tick -eq 100000) 'The capture and cleanup reservations do not share the original absolute deadline.'
                $withoutDebugger = New-RuntimeDeadlineBudget 100000 $false
                Assert-DeadlineTest ($withoutDebugger.scenario_deadline_tick -eq 93000 -and $withoutDebugger.worker_deadline_tick -eq 98000) 'Disabling the debugger reset or enlarged the supervisor deadline.'
                Assert-DeadlineTest ((Get-RuntimeRemainingMilliseconds ([Environment]::TickCount64 - 1)) -eq 0) 'An exhausted wait must not become an infinite wait.'
                $enumError = 0
                try { $null = [RuntimeFailureNative]::Windows([IntPtr](-1), $PID) } catch {
                    if ($_.Exception.InnerException -isnot [ComponentModel.Win32Exception]) { throw }
                    $enumError = $_.Exception.InnerException.NativeErrorCode
                }
                Assert-DeadlineTest ($enumError -ne 0) 'An invalid desktop handle did not surface a nonzero Win32 error.'
                $result.invalid_desktop_error = $enumError
                $session = [ResizeProbeDesktop]::new($fixture, [string[]]@(), $caseRoot)
                $receipt = [ordered]@{pid=$session.Process.Id; path=[RuntimeFailureNative]::ImagePath($session.Process); start_utc=$session.Process.StartTime.ToUniversalTime().ToString('O')}
                $guardBudget = New-RuntimeDeadlineBudget ([Environment]::TickCount64 + 20000) $true
                $env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER = $debuggerPath
                try {
                    foreach ($field in @('pid', 'path', 'start_utc', 'deadline')) {
                        $outputPath = Join-Path $caseRoot $field
                        New-Item -ItemType Directory -Path $outputPath | Out-Null
                        $changed = [ordered]@{pid=$receipt.pid; path=$receipt.path; start_utc=$receipt.start_utc}
                        $plan = $guardBudget
                        switch ($field) {
                            'pid' { $changed.pid = -1 }
                            'path' { $changed.path = $badDebugger }
                            'start_utc' { $changed.start_utc = 'not-the-owned-start-time' }
                            'deadline' { $plan = New-RuntimeDeadlineBudget ([Environment]::TickCount64 + 6000) $true }
                        }
                        Save-RuntimeFailureEvidence $session $changed $plan
                        $record = Get-Content (Join-Path $outputPath 'failure-debugger.json') -Raw | ConvertFrom-Json -DateKind String
                        $expected = if ($field -eq 'deadline') { 'deadline_exhausted' } else { 'capture_failed' }
                        Assert-DeadlineTest ($record.status -ceq $expected -and !$record.collector_pid -and !$record.dump_present) ('The collector did not reject invalid ownership/budget: ' + $field)
                        Assert-DeadlineTest (!$session.Process.HasExited -and ![RuntimeFailureNative]::IsBeingDebugged($session.Process)) 'A rejected capture changed the owned target.'
                    }
                } finally {
                    $outputPath = $caseRoot
                    Stop-RuntimeSession $session $receipt $guardBudget.worker_deadline_tick
                }
                $cleanup = Get-Content (Join-Path $caseRoot 'runtime-cleanup.json') -Raw | ConvertFrom-Json
                Assert-DeadlineTest ($cleanup.status -ceq 'completed' -and $cleanup.exit_confirmed -and $cleanup.finished_tick -le $guardBudget.worker_deadline_tick) 'The owned guard target was not cleaned up inside its original deadline.'
            } else {
                $env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER = switch ($case) {
                    'NoDebugger' { $null }
                    'SlowDebugger' { $fixture }
                    'BadDebugger' { $badDebugger }
                    default { $debuggerPath }
                }
                $suite = if ($case -eq 'Workspace') { 'workspace' } else { 'runtime' }
                $target = if ($case -eq 'WindowlessCapture') { $windowlessFixture } else { $fixture }
                $run = Invoke-DeadlineTestProcess (Join-Path $PSHOME 'pwsh.exe') @('-NoLogo', '-NoProfile', '-NonInteractive', '-File', $runnerPath, '-Executable', $target, '-ArtifactsRoot', $caseRoot, '-Suite', $suite, '-TimeoutSeconds', '20') $repo 25000
                $run.stdout | Set-Content (Join-Path $caseRoot 'harness-stdout.log') -Encoding utf8NoBOM
                $run.stderr | Set-Content (Join-Path $caseRoot 'harness-stderr.log') -Encoding utf8NoBOM
                $directories = @(Get-ChildItem -LiteralPath $caseRoot -Directory)
                Assert-DeadlineTest ($directories.Count -eq 1) 'The supervisor did not create exactly one run directory.'
                $directory = $directories[0].FullName
                $result.run_directory = [IO.Path]::GetRelativePath($repo, $directory)
                $supervisor = Get-Content (Join-Path $directory 'supervisor.json') -Raw | ConvertFrom-Json
                $failure = Get-Content (Join-Path $directory 'stderr.log') -Raw
                Assert-DeadlineTest ($run.exit_code -ne 0 -and $supervisor.status -ceq 'failed' -and $supervisor.worker_exit_code -ne 0 -and !$supervisor.timed_out) 'The expected scenario failure was replaced by a supervisor timeout/success.'
                $primary = if ($case -eq 'Workspace') { 'The runtime process exceeded its total deadline.' } else { 'The isolated process did not finish before its deadline' }
                Assert-DeadlineTest ($failure.Contains($primary)) 'Collector/cleanup failure replaced the primary scenario timeout.'
                Assert-DeadlineTest (Test-Path (Join-Path $directory 'blocked-target-ready.txt')) 'The test did not reach its actual blocked process.'
                if ($case -ne 'NoDebugger') {
                    $capture = Get-Content (Join-Path $directory 'failure-debugger.json') -Raw | ConvertFrom-Json -DateKind String
                    Assert-DeadlineTest ($capture.finished_tick -le $capture.deadline_tick) 'Failure collection overran its reserved deadline, consuming target cleanup time.'
                    if ($case -in @('Capture', 'WindowlessCapture', 'Workspace')) {
                        Assert-DeadlineTest ($capture.status -ceq 'completed' -and $capture.collector_exit_code -eq 0 -and $capture.collector_exited -and $capture.output_complete -and $capture.dump_present -and $capture.dump_complete -and $capture.detached) ("A blocked owned process did not produce a complete detached capture ($($capture.status)). $($capture.error)")
                        if ($case -eq 'WindowlessCapture') {
                            $receipt = Get-Content (Join-Path $directory 'owned-process.json') -Raw | ConvertFrom-Json -DateKind String
                            Assert-DeadlineTest ($capture.pid -eq $receipt.pid -and $capture.path -ceq $receipt.path -and $capture.start_utc -ceq $receipt.start_utc) 'The windowless capture did not match the owned process receipt.'
                            Assert-DeadlineTest ($capture.windows -is [array] -and $capture.windows.Count -eq 0 -and $capture.thread_ids.Count -gt 0) 'The windowless capture did not record an empty window list and live thread IDs.'
                        }
                        $stack = Get-Content (Join-Path $directory 'failure-cdb.log') -Raw
                        Assert-DeadlineTest ($stack -match 'WaitFor|NtWait|WaitOne') 'The complete stack log does not contain the deliberate event wait.'
                        $header = [IO.File]::OpenRead((Join-Path $directory 'failure.dmp'))
                        try {
                            $bytes = [byte[]]::new(32)
                            $read = $header.Read($bytes, 0, $bytes.Length)
                            Assert-DeadlineTest ($read -eq 32 -and [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -ceq 'MDMP' -and [BitConverter]::ToUInt32($bytes, 8) -gt 0) 'The dump does not contain a valid minidump header/streams.'
                        } finally { $header.Dispose() }
                        if ($case -in @('Capture', 'WindowlessCapture')) {
                            $analysis = Invoke-DeadlineTestProcess $debuggerPath @('-y', $root, '-z', (Join-Path $directory 'failure.dmp'), '-c', '.effmach; ~* kb 0n64; q') $directory 10000
                            ($analysis.stdout + $analysis.stderr) | Set-Content (Join-Path $directory 'dump-readback.log') -Encoding utf8NoBOM
                            Assert-DeadlineTest ($analysis.exit_code -eq 0 -and $analysis.stdout -match 'WaitFor|NtWait|WaitOne') 'CDB could not read the blocked stack back from the dump.'
                        }
                    } elseif ($case -eq 'SlowDebugger') {
                        Assert-DeadlineTest ($capture.status -ceq 'timed_out' -and $capture.forced_collector_termination -and $capture.collector_exited -and !$capture.dump_present) 'A stalled collector did not stop inside its reserved interval.'
                    } else {
                        Assert-DeadlineTest ($capture.status -ceq 'capture_failed' -and $capture.error -and !$capture.dump_present) 'A debugger startup error was not recorded separately.'
                    }
                }
                $budget = Get-Content (Join-Path $directory 'runtime-budget.json') -Raw | ConvertFrom-Json
                $cleanup = Get-Content (Join-Path $directory 'runtime-cleanup.json') -Raw | ConvertFrom-Json -DateKind String
                Assert-DeadlineTest ($supervisor.timeout_seconds -eq 20 -and $supervisor.elapsed_ms -lt 20000 -and $cleanup.finished_tick -le $budget.supervisor_deadline_tick -and $cleanup.exit_confirmed -and $cleanup.status -ceq 'completed') 'Cleanup exceeded the unchanged supervisor budget or failed to confirm target exit.'
                Assert-DeadlineTest ($cleanup.target_debugger_attached -eq $false) 'The debugger remained attached at the cleanup boundary.'
                if ($case -ne 'NoDebugger') {
                    Assert-DeadlineTest ($capture.finished_tick -le $cleanup.started_tick) 'Target cleanup raced failure collection.'
                }
                $result.supervisor_elapsed_ms = $supervisor.elapsed_ms
            }
            $result.status = 'passed'
            Write-Output ('PASS RuntimeDeadline' + $case)
        } catch {
            $result.error = $_.Exception.Message
            throw
        }
    }
} finally {
    $env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER = $originalDebugger
    $results | ConvertTo-Json -Depth 5 -AsArray | Set-Content (Join-Path $root 'results.json') -Encoding utf8NoBOM
}
