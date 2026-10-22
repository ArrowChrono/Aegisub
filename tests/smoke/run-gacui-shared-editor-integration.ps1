#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Executable,
    [string]$ArtifactsRoot,
    [switch]$ValidateOnly,
    [switch]$CompileOnly,
    [switch]$Worker,
    [string]$RunDirectory,
    [string]$SessionToken
)

$ErrorActionPreference='Stop'
$repo=(Get-Location).Path
$fixedRoot='build-dir/artifacts/shared-editor/integration'
$experiment='GacuiSharedEditorIntegration'
$scope='CommittedSharedEditorIntegration'
$names=@(
    'IntegratedAssViewerSyntaxDraftAndSelectionNavigation',
    'WorkspaceMountedEditorsShareOneNativeHost',
    'WorkspaceFocusedEditorRoutesUndoRedo',
    'WorkspaceUnboundKeyFallsBackToFocusedLua',
    'AssSingleParagraphReplacementNormalizesPhysicalLineBreaks',
    'WorkspaceEnterShiftEnterAndTabPolicy',
    'ActiveEditorGenericHistoryAndSelectionIsolateBothOwners',
    'ExplicitSubtitleCommandsRemainGlobalWithLuaActive',
    'ActiveEditorCommandQueriesAndEditMenuRespectCapabilities',
    'AssSoftWrapPreservesOwnerAndOffsets',
    'WorkspaceOpenRebindKeepsBothEditorHistories',
    'WorkspaceCloseReleasesInputCallbacks'
)

function Get-IntegrationInventory {
    return @{
        experiment=$experiment;scope=$scope;artifact_root=$fixedRoot
        required_cases=$names;expected_marker_count=$names.Count
        maximum_host_launches=1;scenario_ms=180000;supervisor_ms=200000;automatic_retry=$false
        canonical_opt_in='AEGISUB_GACUI_ACTIVE_EDITOR_COMMANDS_ONLY'
        capture='NotRun_Forbidden';real_ime='NotRun_Excluded';uia='NotRun_Excluded'
        clipboard='NotRun_SharedSystemClipboardExcluded'
        autosave_recovery='NotRun_NotMigrated';recovery_combination='NotRun_NotCovered'
        full_phase0_gate_passed=$false;full_editor_gate_passed=$false
    }
}
if($ValidateOnly){Get-IntegrationInventory;exit 0}
if(!(Test-Path -LiteralPath 'CMakeLists.txt')){throw 'Run from repository root'}

function Initialize-IntegrationDesktopHelper {
    $source=Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
    $definitions=[regex]::Matches($source,"(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
    if($definitions.Count-ne1){throw 'Tracked owned desktop helper definition must be unique'}
    Add-Type -TypeDefinition $definitions[0].Groups['code'].Value
    Add-Type -TypeDefinition @"
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class SharedEditorDesktopObserver {
    delegate bool EnumWindowProc(IntPtr window, IntPtr argument);
    [DllImport("user32.dll", SetLastError=true)]
    static extern int EnumDesktopWindows(IntPtr desktop, EnumWindowProc callback, IntPtr argument);
    [DllImport("user32.dll", SetLastError=true)]
    static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern int GetWindowTextW(IntPtr window, System.Text.StringBuilder text, int count);
    [DllImport("kernel32.dll", ExactSpelling=true)]
    static extern void SetLastError(uint error);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern int GetUserObjectInformationW(IntPtr handle, int index, IntPtr buffer, uint length, out uint needed);
    public sealed class RuntimeDialog { public long Hwnd; public int Pid; public string Title; }
    public sealed class RuntimeEnumeration {
        public int NativeBool; public bool EnumSucceeded; public int Win32Error;
        public int CallbackCount; public RuntimeDialog[] Dialogs;
    }
    public static RuntimeEnumeration RuntimeDialogs(IntPtr desktop, int ownedPid) {
        var found=new System.Collections.Generic.List<RuntimeDialog>();
        int callbacks=0;
        EnumWindowProc callback=(window,arg)=>{
            ++callbacks;
            uint pid;
            GetWindowThreadProcessId(window,out pid);
            if(pid==(uint)ownedPid) {
                var title=new System.Text.StringBuilder(512);
                GetWindowTextW(window,title,title.Capacity);
                if(string.Equals(title.ToString(),"Microsoft Visual C++ Runtime Library",StringComparison.Ordinal))
                    found.Add(new RuntimeDialog { Hwnd=window.ToInt64(), Pid=ownedPid, Title=title.ToString() });
            }
            return true;
        };
        SetLastError(0);
        int nativeBool=EnumDesktopWindows(desktop,callback,IntPtr.Zero);
        int error=Marshal.GetLastWin32Error();
        GC.KeepAlive(callback);
        return new RuntimeEnumeration {
            NativeBool=nativeBool, EnumSucceeded=nativeBool!=0, Win32Error=error,
            CallbackCount=callbacks, Dialogs=found.ToArray()
        };
    }
    public static string ReadName(IntPtr handle) {
        uint size;
        GetUserObjectInformationW(handle,2,IntPtr.Zero,0,out size);
        if(size<2) throw new Win32Exception(Marshal.GetLastWin32Error(),"Owned desktop name size");
        var buffer=Marshal.AllocHGlobal((int)size);
        try {
            if(GetUserObjectInformationW(handle,2,buffer,size,out size)==0)
                throw new Win32Exception(Marshal.GetLastWin32Error(),"Owned desktop name read");
            return Marshal.PtrToStringUni(buffer);
        } finally { Marshal.FreeHGlobal(buffer); }
    }
}
"@
}
if($CompileOnly){
    Initialize-IntegrationDesktopHelper
    Write-Output 'Tracked desktop helper and owned-PID runtime observer compiled; no objects, desktop, process, UIA or capture created.'
    exit 0
}

function Safe([string]$Value){
    if($null-eq$Value){return $null}
    return [regex]::Replace($Value.Replace($repo,'<repo>'),'(?i)\b[A-Z]:[\\/][^\s"<>]*','<local-path>')
}
function Save([string]$Leaf,$Value){
    $Value|ConvertTo-Json -Depth 20|Set-Content -LiteralPath (Join-Path $RunDirectory $Leaf) -Encoding utf8NoBOM
}
function Required($Map,[string]$Key){
    if($Map-isnot[Collections.IDictionary]-or!$Map.Contains($Key)){throw ('Missing plan field: '+$Key)}
    return $Map[$Key]
}
function Resolve-RepositoryPath([string]$Path){
    if(!$Path-or[IO.Path]::IsPathRooted($Path)){throw 'Plan and artifact paths must be repository-relative'}
    $full=[IO.Path]::GetFullPath($Path,$repo)
    $relative=[IO.Path]::GetRelativePath($repo,$full)
    if($relative-ceq'..'-or$relative.StartsWith('..'+[IO.Path]::DirectorySeparatorChar,[StringComparison]::Ordinal)){throw 'Plan path escapes repository'}
    return $full
}
function Assert-Candidate {
    $candidate=Required $plan 'candidate'
    $records=@()
    foreach($key in @('executable','source','runner')){
        $entry=Required $candidate $key
        $path=Required $entry 'path';$expected=Required $entry 'sha256'
        if($path-isnot[string]-or$expected-isnot[string]-or$expected-cnotmatch'^[0-9A-Fa-f]{64}$'){throw 'Candidate path or SHA256 differs from schema'}
        $full=Resolve-RepositoryPath $path
        if($key-ceq'executable'-and![string]::Equals($full,$exe,[StringComparison]::OrdinalIgnoreCase)){throw 'Explicit executable differs from frozen plan'}
        if($key-ceq'source'-and$path-cne'tests/smoke/gacui_editor_smoke.cpp'){throw 'Frozen integration smoke source differs'}
        if($key-ceq'runner'-and![string]::Equals($full,$PSCommandPath,[StringComparison]::OrdinalIgnoreCase)){throw 'Frozen integration runner differs'}
        $actual=(Get-FileHash -LiteralPath $full -Algorithm SHA256).Hash
        if(![string]::Equals($actual,$expected,[StringComparison]::OrdinalIgnoreCase)){throw ('Frozen candidate fingerprint differs: '+$key)}
        $records+=@{path=$path;sha256=$actual}
    }
    return $records
}
function Collect-IntegrationCases {
    $lines=if(Test-Path -LiteralPath $reportPath){@(Get-Content -LiteralPath $reportPath)}else{@()}
    $actual=@($lines|Where-Object{$_-cmatch'^PASS '}|ForEach-Object{$_.Substring(5)})
    $records=@()
    for($i=0;$i-lt$names.Count;$i++){
        $status=if($i-lt$actual.Count-and[string]::Equals($actual[$i],$names[$i],[StringComparison]::Ordinal)){'passed'}elseif($i-eq$actual.Count-and$lines-ccontains'STATUS failed'){'failed'}else{'not_run'}
        $records+=@{
            name=$names[$i];required=$true;status=$status
            expected='Exact product assertions and ordered canonical opt-in PASS receipt'
            observed_marker_ms=$markerTimes[$names[$i]]
            actual=$(if($i-lt$actual.Count){$actual[$i]}else{$null})
            reason=$(if($status-cne'passed'){'No matching ordered PASS marker; inspect retained editor-result.txt when present'}else{$null})
        }
    }
    return $records
}

if(!$ArtifactsRoot){throw 'Explicit -ArtifactsRoot required'}
$artifactPath=Resolve-RepositoryPath $ArtifactsRoot
if(![string]::Equals($artifactPath,(Resolve-RepositoryPath $fixedRoot),[StringComparison]::OrdinalIgnoreCase)){throw 'Integration budget requires its dedicated artifact root'}
$planPath=Join-Path $artifactPath 'experiment-plan.json'
$plan=Get-Content -LiteralPath $planPath -Raw|ConvertFrom-Json -AsHashtable -Depth 20
$budget=Required $plan 'budget'
if((Required $plan 'experiment')-cne$experiment-or(Required $plan 'scope')-cne$scope-or(Required $budget 'maximum_host_launches')-ne1-or(Required $budget 'scenario_ms')-ne180000-or(Required $budget 'supervisor_ms')-ne200000-or(Required $budget 'automatic_retry')-isnot[bool]-or$budget.automatic_retry){throw 'Predeclared integration plan must specify one launch/180s/200s/no retry'}
$plannedNames=@(Required $plan 'required_cases')
if($plannedNames.Count-ne$names.Count){throw 'Frozen case inventory count differs'}
for($i=0;$i-lt$names.Count;$i++){
    if($plannedNames[$i]-isnot[string]-or![string]::Equals($plannedNames[$i],$names[$i],[StringComparison]::Ordinal)){throw 'Frozen ordered case inventory differs'}
}
if(!$Executable){throw 'Explicit -Executable required'}
$exe=(Resolve-Path -LiteralPath $Executable).Path
$null=Assert-Candidate

if(!$Worker){
    $SessionToken=[Guid]::NewGuid().ToString('N')
    $RunDirectory=Join-Path $artifactPath ('run-'+$SessionToken)
    New-Item -ItemType Directory -Path $RunDirectory|Out-Null
    $start=[Diagnostics.ProcessStartInfo]::new((Join-Path $PSHOME 'pwsh.exe'))
    $start.UseShellExecute=$false;$start.CreateNoWindow=$true;$start.WorkingDirectory=$repo
    $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    foreach($argument in @('-NoProfile','-NonInteractive','-File',$PSCommandPath,'-Worker','-Executable',$exe,'-ArtifactsRoot',$fixedRoot,'-RunDirectory',$RunDirectory,'-SessionToken',$SessionToken)){$start.ArgumentList.Add($argument)}
    $process=[Diagnostics.Process]::new();$process.StartInfo=$start
    $started=$false;$timeout=$false;$exitCode=$null;$failure=$null
    $watch=[Diagnostics.Stopwatch]::StartNew()
    try{
        if(!$process.Start()){throw 'Owned integration worker failed to start'}
        $started=$true;$stdout=$process.StandardOutput.ReadToEndAsync();$stderr=$process.StandardError.ReadToEndAsync()
        if(!$process.WaitForExit(200000)){
            $timeout=$true;$process.Kill($true)
            if(!$process.WaitForExit(3000)){throw 'Owned worker tree termination deadline'}
        }
        $exitCode=$process.ExitCode
        if(!$stdout.Wait(1000)-or!$stderr.Wait(1000)){throw 'Worker log drain deadline'}
        Safe $stdout.Result|Set-Content (Join-Path $RunDirectory 'stdout.log') -Encoding utf8NoBOM
        Safe $stderr.Result|Set-Content (Join-Path $RunDirectory 'stderr.log') -Encoding utf8NoBOM
    }catch{$failure=Safe ($_.Exception.GetType().Name+': '+$_.Exception.Message)}
    finally{
        try{if($started-and!$process.HasExited){$process.Kill($true);if(!$process.WaitForExit(3000)){throw 'Owned worker final termination deadline'}}}catch{if(!$failure){$failure=Safe $_.Exception.Message}}
        $process.Dispose()
        Save 'supervisor.json' @{
            experiment=$experiment;scope=$scope;deadline_ms=200000;elapsed_ms=$watch.Elapsed.TotalMilliseconds
            worker_exit_code=$exitCode;timeout=$timeout;error=$failure;maximum_host_launches=1
            automatic_retry=$false;full_phase0_gate_passed=$false;full_editor_gate_passed=$false
        }
        Write-Output ('Shared-editor integration artifacts: '+[IO.Path]::GetRelativePath($repo,$RunDirectory))
    }
    if($timeout-or$failure-or$exitCode-ne0){exit 1};exit 0
}

if($SessionToken-cnotmatch'^[0-9a-f]{32}$'-or![string]::Equals([IO.Path]::GetFullPath($RunDirectory,$repo),(Join-Path $artifactPath ('run-'+$SessionToken)),[StringComparison]::OrdinalIgnoreCase)){throw 'Worker session directory differs'}
$reportPath=Join-Path $RunDirectory 'editor-result.txt'
$result=[ordered]@{
    experiment=$experiment;scope=$scope;session=$SessionToken;execution_status='failed';all_required_passed=$false
    full_phase0_gate_passed=$false;full_editor_gate_passed=$false;maximum_host_launches=1;automatic_retry=$false
    native_attempt_reserved=$false;native_exit_code=$null;native_exit_observed_before_cleanup=$false
    cleanup_terminated_owned_host=$false;cleanup_exit_code=$null;cleanup_errors=@();cases=@()
    runtime_success_count=0;error=$null;fingerprints=@()
    capture='NotRun_Forbidden';uia='NotRun_Excluded';real_ime='NotRun_Excluded'
    autosave_recovery='NotRun_NotMigrated';recovery_combination='NotRun_NotCovered'
}
$desktop=$null;$owned=$null;$nativeWatch=$null;$markerTimes=@{}
$deadline=[Diagnostics.Stopwatch]::GetTimestamp()+180*[Diagnostics.Stopwatch]::Frequency
try{
    Initialize-IntegrationDesktopHelper
    Save 'configured-inventory.json' (Get-IntegrationInventory)
    $result.fingerprints=@(Assert-Candidate)
    Copy-Item -LiteralPath $planPath -Destination (Join-Path $RunDirectory 'bound-experiment-plan.json')
    Copy-Item -LiteralPath 'src/libresrc/default_config.json' -Destination (Join-Path $RunDirectory 'syntax-default-config.json')
    $lock=[IO.File]::Open((Join-Path $artifactPath 'native-attempt-budget.lock'),[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    try{
        $reservations=@(Get-ChildItem -LiteralPath $artifactPath -Directory -Filter 'run-*'|Where-Object{Test-Path -LiteralPath (Join-Path $_.FullName 'native-attempt.json')})
        if($reservations.Count-ge1){throw 'Shared-editor integration one-launch budget exhausted'}
        $null=Assert-Candidate
        if([Diagnostics.Stopwatch]::GetTimestamp()-ge$deadline){throw 'Scenario expired before host reservation'}
        $reservation=@{experiment=$experiment;scope=$scope;session=$SessionToken;attempt=1;maximum=1;reserved_utc=[DateTime]::UtcNow.ToString('o');state='reserved_before_CreateProcess';scenario_ms=180000;supervisor_ms=200000;automatic_retry=$false}
        $stream=[IO.File]::Open((Join-Path $RunDirectory 'native-attempt.json'),[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::Read)
        $writer=[IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
        try{$writer.WriteLine(($reservation|ConvertTo-Json -Depth 5));$writer.Flush()}finally{$writer.Dispose()}
        $result.native_attempt_reserved=$true
        $modes=@('AEGISUB_GACUI_ASS_HISTORY_SYNTAX_ONLY','AEGISUB_GACUI_WORKSPACE_INPUT_BOUNDARIES_ONLY','AEGISUB_GACUI_ACTIVE_EDITOR_COMMANDS_ONLY')
        $previousEnvironment=@{}
        foreach($key in $modes){$previousEnvironment[$key]=[Environment]::GetEnvironmentVariable($key)}
        try{
            foreach($key in $modes){[Environment]::SetEnvironmentVariable($key,$null)}
            [Environment]::SetEnvironmentVariable('AEGISUB_GACUI_ACTIVE_EDITOR_COMMANDS_ONLY','1')
            $nativeWatch=[Diagnostics.Stopwatch]::StartNew()
            $desktop=[ResizeProbeDesktop]::new($exe,[string[]]@(),$RunDirectory)
            $owned=$desktop.Process
        }finally{foreach($key in $modes){[Environment]::SetEnvironmentVariable($key,$previousEnvironment[$key])}}
    }finally{$lock.Dispose()}
    Save 'owned-process.json' @{
        session=$SessionToken;pid=$owned.Id;owned_desktop=[SharedEditorDesktopObserver]::ReadName($desktop.OwnedDesktopHandle)
        working_directory=[IO.Path]::GetRelativePath($repo,$RunDirectory);input_desktop_switched=$false
        public_io_target='Owned window native handle'
    }
    while(!$owned.HasExited){
        if([Diagnostics.Stopwatch]::GetTimestamp()-ge$deadline){throw 'Non-resettable 180second scenario deadline'}
        $raw=[SharedEditorDesktopObserver]::RuntimeDialogs($desktop.OwnedDesktopHandle,$owned.Id)
        $lines=if(Test-Path -LiteralPath $reportPath){@(Get-Content -LiteralPath $reportPath)}else{@()}
        $begun=@($lines|Where-Object{$_-cmatch'^PASS '}).Count-gt0
        @{elapsed_ms=$nativeWatch.Elapsed.TotalMilliseconds;owned_pid=$owned.Id;stage=$(if($begun){'assertions_started'}else{'before_first_assertion'});enumeration=$raw;observed_as_pass=[bool]$raw.EnumSucceeded}|ConvertTo-Json -Depth 8 -Compress|Add-Content (Join-Path $RunDirectory 'runtime-observer.jsonl') -Encoding utf8NoBOM
        if($raw.Dialogs.Count){Save 'native-runtime-dialogs.json' @{status='detected';enumeration=$raw;scope='Owned PID top-level windows only'};throw 'Owned native C++ runtime dialog detected'}
        if($raw.EnumSucceeded){$result.runtime_success_count++}
        elseif($begun-and!$owned.HasExited){throw ('Owned runtime enumeration unavailable while assertions live: BOOL='+$raw.NativeBool+', Win32Error='+$raw.Win32Error)}
        foreach($line in $lines){if($line-cmatch'^PASS (.+)$'-and!$markerTimes.ContainsKey($Matches[1])){$markerTimes[$Matches[1]]=$nativeWatch.Elapsed.TotalMilliseconds}}
        Start-Sleep -Milliseconds 25
    }
    if([Diagnostics.Stopwatch]::GetTimestamp()-ge$deadline){throw 'Scenario elapsed past 180seconds'}
    $remainingMs=[int][Math]::Floor(($deadline-[Diagnostics.Stopwatch]::GetTimestamp())*1000.0/[Diagnostics.Stopwatch]::Frequency)
    if($remainingMs-le0){throw 'Scenario expired before original process HANDLE signal'}
    $result.native_exit_code=$desktop.WaitForExit($remainingMs)
    $result.native_exit_observed_before_cleanup=$true
    if([Diagnostics.Stopwatch]::GetTimestamp()-ge$deadline){throw 'Scenario elapsed past original process HANDLE wait'}
    if($result.native_exit_code-ne0){throw ('Owned native integration smoke exit '+$result.native_exit_code)}
    if(!(Test-Path -LiteralPath $reportPath)){throw 'Canonical integration report missing'}
    $lines=@(Get-Content -LiteralPath $reportPath)
    $actual=@($lines|Where-Object{$_-cmatch'^PASS '}|ForEach-Object{$_.Substring(5)})
    $result.cases=@(Collect-IntegrationCases)
    if($actual.Count-ne$names.Count-or@($result.cases|Where-Object{$_.status-cne'passed'}).Count-or$lines.Count-ne($names.Count+1)-or$lines[-1]-cne'STATUS passed'){throw 'Canonical report did not complete the exact declared cases'}
    if($result.runtime_success_count-lt1){throw 'No successful live owned runtime enumeration observed'}
    $result.all_required_passed=$true;$result.execution_status='completed'
}catch{
    $result.error=Safe ($_.Exception.GetType().Name+': '+$_.Exception.Message)
    $result.error_stack=Safe $_.ScriptStackTrace
}finally{
    try{
        if($null-ne$owned){
            if($owned.HasExited){
                if(!$result.native_exit_observed_before_cleanup){$result.native_exit_code=$desktop.WaitForExit(3000);$result.native_exit_observed_before_cleanup=$true}
            }else{
                $result.cleanup_terminated_owned_host=$true
                $owned.Kill()
                $result.cleanup_exit_code=$desktop.WaitForExit(3000)
            }
        }
    }catch{$result.cleanup_errors+=Safe $_.Exception.Message}
    try{if($null-ne$desktop){$desktop.Dispose()}}catch{$result.cleanup_errors+=Safe $_.Exception.Message}
    if($nativeWatch){$result.native_elapsed_ms=$nativeWatch.Elapsed.TotalMilliseconds}
    try{$result.cases=@(Collect-IntegrationCases)}catch{$result.cleanup_errors+=Safe ('Case receipt collection: '+$_.Exception.Message)}
    Save 'marker-observation-timings.json' @{scope='Driver polling times; not input or render latency';samples=$markerTimes}
    if($result.cleanup_terminated_owned_host-or$result.cleanup_errors.Count){$result.execution_status='failed';$result.all_required_passed=$false}
    Save 'result.json' $result
}
if($result.execution_status-cne'completed'-or!$result.all_required_passed){exit 1};exit 0
