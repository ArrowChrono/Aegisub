param([string]$ArtifactsRoot='build-dir/artifacts/workflow-mailbox')
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$repo=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$root=if([IO.Path]::IsPathRooted($ArtifactsRoot)){$ArtifactsRoot}else{Join-Path $repo $ArtifactsRoot}
$outputPath=Join-Path $root ('workflow-mailbox-'+[Guid]::NewGuid().ToString('N'))
$directory=Join-Path $outputPath 'profile/artifacts';$null=New-Item -ItemType Directory -Path $directory -Force
$watch=[Diagnostics.Stopwatch]::StartNew()
$caseNames=@('WorkflowResultReaderAllowsPublishedResultDuringRenameDeleteWindow','WorkflowResultReaderClosesNativeStreamsBeforeOwnedResultHandoff')
$report=[ordered]@{scenario='workflow-mailbox-contract';passed=$false;assertions=@();failures=@();error='';win32_error=$null;deadline_ms=10000;no_gui=$true;project_build=$false}
$result=@{launches=@()};$script:gridSequence=0;$script:gridIdentity=@{instance='mailbox-grid';hwnd=731;window='17'};$script:publicationHandle=$null
$session=[pscustomobject]@{Process=[pscustomobject]@{Id=[Environment]::ProcessId}}
$session|Add-Member -MemberType ScriptMethod -Name ValidateEntryWindow -Value {param([string]$WindowId) if($WindowId -cne '17'){throw 'Protocol fixture window changed.'};return 731}
foreach($source in @(
    @{path='tests/smoke/gacui_entry_persistence_http_scenario.ps1';names=@('Entry-Window','Entry-SubmitWorkflowObservation','Entry-ReadWorkflowObservation')},
    @{path='tests/smoke/gacui_entry_grid_workflow_http_scenario.ps1';names=@('Grid-Observe')}
)) {
    $errors=$null;$ast=[Management.Automation.Language.Parser]::ParseFile((Join-Path $repo $source.path),[ref]$null,[ref]$errors)
    if(@($errors).Count) {throw 'Mailbox source helpers failed AST parsing.'}
    foreach($name in $source.names) {
        $functions=@($ast.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -ceq $name},$true))
        if($functions.Count -eq 0 -and $name -ceq 'Entry-ReadWorkflowObservation') {continue}
        if($functions.Count -ne 1) {throw ('Mailbox source helper was not unique: '+$name)}
        Invoke-Expression $functions[0].Extent.Text
    }
}
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;
public static class WorkflowMailboxRenameProbe {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern SafeFileHandle CreateFileW(string path, uint access, uint share, IntPtr security, uint creation, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool SetFileInformationByHandle(SafeFileHandle handle, int informationClass, IntPtr information, uint size);
    public static SafeFileHandle OpenDeleteHandle(string path) {
        SafeFileHandle handle = CreateFileW(path, 0x00010000, 0x00000007, IntPtr.Zero, 3, 0x00000080, IntPtr.Zero);
        if (handle.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error(), "Could not retain the publication DELETE handle.");
        return handle;
    }
    public static SafeFileHandle Publish(string source, string destination) {
        int nameOffset = IntPtr.Size == 8 ? 20 : 12;
        int rootOffset = IntPtr.Size == 8 ? 8 : 4;
        SafeFileHandle handle = OpenDeleteHandle(source);
        byte[] name = Encoding.Unicode.GetBytes(destination + '\0');
        IntPtr buffer = IntPtr.Zero;
        try {
            buffer = Marshal.AllocHGlobal(nameOffset + name.Length);
            Marshal.WriteInt32(buffer, 0, 1);
            Marshal.WriteIntPtr(buffer, rootOffset, IntPtr.Zero);
            Marshal.WriteInt32(buffer, nameOffset - 4, name.Length - 2);
            Marshal.Copy(name, 0, IntPtr.Add(buffer, nameOffset), name.Length);
            if (!SetFileInformationByHandle(handle, 3, buffer, (uint)(nameOffset + name.Length))) throw new Win32Exception(Marshal.GetLastWin32Error(), "Could not rename the complete protocol result.");
            return handle;
        } catch { handle.Dispose(); throw; }
        finally { if (buffer != IntPtr.Zero) Marshal.FreeHGlobal(buffer); }
    }
}
'@
function Check-Process {if($watch.ElapsedMilliseconds -gt 10000){throw 'Deterministic mailbox regression exceeded its ten-second total deadline.'}}
function Require([bool]$Condition,[string]$Message) {Check-Process;if(!$Condition){throw $Message}}
function Close-Publication {if($script:publicationHandle){$script:publicationHandle.Dispose();$script:publicationHandle=$null}}
function Entry-Tree {
    $request=Join-Path $directory 'workflow.request'
    if(Test-Path -LiteralPath $request) {
        Require ($null -eq $script:publicationHandle) 'A second publisher began before its retained rename handle was released.'
        $text=[IO.File]::ReadAllText($request);$parts=$text.Split(' ')
        Require ($parts.Count -eq 3 -and $parts[1] -ceq '17' -and $parts[2] -ceq 'grid') 'Actual submitter changed the owned request syntax.'
        $sequence=[long]$parts[0];[IO.File]::Delete($request)
        $payload=[ordered]@{sequence=$sequence;window_id='17';process_id=[Environment]::ProcessId;hwnd=731;success=$true;error='';grid=@{instance='mailbox-grid'};ass=@{row_ids=@(11,13,19);events=@('café 東京 😀 Ω','{\i1}Русский','مرحبا')};document=@{active_row=1;selected_rows=@(0,1)}}
        $temporary=Join-Path $directory 'workflow.result.tmp';[IO.File]::WriteAllText($temporary,($payload|ConvertTo-Json -Depth 8 -Compress),[Text.UTF8Encoding]::new($false))
        $script:publicationHandle=[WorkflowMailboxRenameProbe]::Publish($temporary,(Join-Path $directory 'workflow.result'))
    }
    return [pscustomobject]@{WindowManagement='MultiWindow';MainWindow=[pscustomobject]@{windowId='17';composition=[pscustomobject]@{fixture=$true}}}
}
function Require-Complete($Sample,[long]$Sequence) {
    $s=$Sample.state
    Require ($s.sequence -eq $Sequence -and $s.window_id -ceq '17' -and $s.process_id -eq [Environment]::ProcessId -and $s.hwnd -eq 731 -and $s.success -and !$s.error) 'Complete result lost exact sequence/process/window identity.'
    Require (($s.ass.row_ids -join ',') -ceq '11,13,19' -and ($s.ass.events -join '|') -ceq 'café 東京 😀 Ω|{\i1}Русский|مرحبا' -and $s.document.active_row -eq 1 -and ($s.document.selected_rows -join ',') -ceq '0,1') 'Complete result lost multilingual JSON or collection/selection content.'
}
function Require-ExclusiveOpen([string]$Path) {
    $probe=[IO.FileStream]::new($Path,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::None)
    $probe.Dispose()
}
$currentCase=$caseNames[0]
try {
    $first=Grid-Observe 'retained-rename-delete';Require-Complete $first 1
    $response=Join-Path $directory 'workflow.result'
    Require ($null -ne $script:publicationHandle -and !$script:publicationHandle.IsClosed -and [IO.File]::Exists($response)) 'Result was not read inside the real retained-DELETE rename window.'
    $report.assertions+= $currentCase
    $currentCase=$caseNames[1]
    Close-Publication;Require-ExclusiveOpen $response
    $script:publicationHandle=[WorkflowMailboxRenameProbe]::OpenDeleteHandle($response)
    Entry-SubmitWorkflowObservation 2 '17' -Grid
    Require (![IO.File]::Exists($response) -and [IO.File]::ReadAllText((Join-Path $directory 'workflow.request')) -ceq '2 17 grid') 'Actual handoff did not retire its exact previous owned result and publish the next request.'
    Close-Publication;$tree=Entry-Tree
    $second=[pscustomobject]@{state=((Entry-ReadWorkflowObservation $response)|ConvertFrom-Json);tree=$tree};Require-Complete $second 2
    Close-Publication;Require-ExclusiveOpen $response
    $handoffs=@([IO.File]::ReadAllLines((Join-Path $outputPath 'workflow-handoffs.jsonl'))|ForEach-Object {$_|ConvertFrom-Json})
    Require ($handoffs.Count -eq 2 -and $handoffs[1].request_sequence -eq 2 -and $handoffs[1].retired_sequence -eq 1 -and $handoffs[1].retired_process_id -eq [Environment]::ProcessId -and !$handoffs[1].retired_owner_exited -and !@($handoffs|Where-Object result_exists_before_request).Count) 'Actual handoff changed its sequence/process/result-absence ownership guards.'
    $report.assertions+= $currentCase
    Require (($report.assertions -join '|') -ceq ($caseNames -join '|')) 'Mailbox regression did not execute its exact ordered case inventory.'
    $report.passed=$true
} catch {
    $report.error=$_.Exception.Message;$report.failures+= $currentCase
    $failure=$_.Exception.GetBaseException();$report.win32_error=$failure.HResult -band 0xffff
    [IO.File]::WriteAllText((Join-Path $outputPath 'failure-stack.txt'),$_.ScriptStackTrace)
    throw
} finally {
    Close-Publication;$report.elapsed_ms=$watch.ElapsedMilliseconds
    $report|ConvertTo-Json -Depth 8|Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    Write-Host ('Mailbox regression artifacts: '+$outputPath)
}
$report|ConvertTo-Json -Depth 8
