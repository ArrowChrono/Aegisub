param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$ReferenceExecutable,
    [Parameter(Mandatory)][string]$ArtifactsRoot,
    [ValidateSet('Baseline','Full')][string]$Mode = 'Full',
    [ValidateRange(1,180)][int]$TimeoutSeconds = 180
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$root = (Get-Location).Path
$exe = (Resolve-Path -LiteralPath $Executable).Path
$reference = (Resolve-Path -LiteralPath $ReferenceExecutable).Path
$artifacts = [IO.Path]::GetFullPath($ArtifactsRoot, $root)
if (Test-Path -LiteralPath $artifacts) { throw 'Use a fresh artifact directory; prior results are never overwritten.' }
[IO.Directory]::CreateDirectory($artifacts) | Out-Null
$clock = [Diagnostics.Stopwatch]::StartNew()
$utf8 = [Text.UTF8Encoding]::new($false, $true)
$results = [Collections.Generic.List[object]]::new()
$report = [ordered]@{ mode=$Mode; status='running'; timeout_seconds=$TimeoutSeconds; process_timeout_seconds=15; window_observation='EnumWindows sampled every 10 ms while the process is running'; backend_path_equivalence=@(); cases=@(); failure=$null; elapsed_ms=0 }
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class FontCliWindows {
    public delegate bool EnumProc(IntPtr hwnd, IntPtr param);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback, IntPtr param);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    public static long[] ForProcess(int pid) {
        var windows = new List<long>();
        EnumWindows((hwnd, _) => { uint owner; GetWindowThreadProcessId(hwnd, out owner); if (owner == pid) windows.Add(hwnd.ToInt64()); return true; }, IntPtr.Zero);
        return windows.ToArray();
    }
}
'@
function Require([bool]$Condition, [string]$Message) { if (!$Condition) { throw $Message } }
function Read-DefaultProfiles {
    $snapshot = [ordered]@{}
    foreach ($folder in 'ApplicationData','LocalApplicationData') {
        $directory = Join-Path ([Environment]::GetFolderPath($folder)) 'Aegisub'
        $snapshot[$folder] = [ordered]@{ exists=(Test-Path -LiteralPath $directory); root_files=@(); key_files=@() }
        if ($snapshot[$folder].exists) {
            $snapshot[$folder].root_files = @(Get-ChildItem -LiteralPath $directory -File -Force | Sort-Object Name | ForEach-Object {
                [ordered]@{ name=$_.Name; length=$_.Length; last_write_ticks=$_.LastWriteTimeUtc.Ticks }
            })
            $snapshot[$folder].key_files = @(foreach ($name in 'config.json','hotkey.json','mru.json','user/config.json','user/hotkey.json','user/mru.json') {
                $path = Join-Path $directory $name
                if (Test-Path -LiteralPath $path -PathType Leaf) { [ordered]@{ name=$name; sha256=(Get-FileHash -LiteralPath $path).Hash } }
            })
        }
    }
    return ($snapshot | ConvertTo-Json -Depth 8 -Compress)
}
function Run-Cli([string]$Id, [string]$Binary, [string[]]$Arguments) {
    $remaining = [int][Math]::Floor($TimeoutSeconds * 1000 - $clock.Elapsed.TotalMilliseconds)
    if ($remaining -le 0) { throw 'The immutable scenario deadline expired.' }
    $budget = [Math]::Min(15000, $remaining)
    $profile = Join-Path $artifacts ('profile-' + $Id)
    [IO.Directory]::CreateDirectory($profile) | Out-Null
    $psi = [Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $Binary
    $psi.WorkingDirectory = $root
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = $utf8
    $psi.StandardErrorEncoding = $utf8
    foreach ($value in $Arguments) { $psi.ArgumentList.Add($value) }
    foreach ($name in 'APPDATA','LOCALAPPDATA','HOME','USERPROFILE') { $psi.Environment[$name] = $profile }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $psi
    $stdoutBytes = [IO.MemoryStream]::new()
    $stderrBytes = [IO.MemoryStream]::new()
    $receipt = [ordered]@{ id=$Id; arguments=$Arguments; pid=0; exit_code=$null; timed_out=$false; output_drained=$false; window_handles=@(); profile_entries=@(); failure=$null; cleanup_failure=$null; elapsed_ms=0; stdout_file="$Id.stdout.txt"; stderr_file="$Id.stderr.txt" }
    $started = $clock.ElapsedMilliseconds
    $seen = [Collections.Generic.HashSet[long]]::new()
    try {
        if (!$process.Start()) { throw 'Process did not start.' }
        $receipt.pid = $process.Id
        $stdout = $process.StandardOutput.BaseStream.CopyToAsync($stdoutBytes)
        $stderr = $process.StandardError.BaseStream.CopyToAsync($stderrBytes)
        while (!$process.WaitForExit(10)) {
            foreach ($handle in [FontCliWindows]::ForProcess($process.Id)) { $null = $seen.Add($handle) }
            if ($clock.ElapsedMilliseconds - $started -ge $budget -or $clock.Elapsed.TotalSeconds -ge $TimeoutSeconds) {
                $receipt.timed_out = $true
                $process.Kill($true)
                if (!$process.WaitForExit(5000)) { throw 'Timed-out process did not terminate in the cleanup bound.' }
                break
            }
        }
        $receipt.exit_code = $process.ExitCode
        if (![Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout,$stderr),5000)) { throw 'Redirected output did not drain in the cleanup bound.' }
        $output = $stdoutBytes.ToArray()
        $errorOutput = $stderrBytes.ToArray()
        [IO.File]::WriteAllBytes((Join-Path $artifacts $receipt.stdout_file), $output)
        [IO.File]::WriteAllBytes((Join-Path $artifacts $receipt.stderr_file), $errorOutput)
        $receipt.output_drained = $true
        $receipt.window_handles = @($seen | ForEach-Object { $_ })
        $receipt.profile_entries = @(Get-ChildItem -LiteralPath $profile -Recurse -Force | ForEach-Object { [IO.Path]::GetRelativePath($profile,$_.FullName) })
        Require (!$receipt.timed_out) "$Id exceeded its fixed process/scenario deadline."
        if ($Mode -eq 'Full') { Require ($receipt.window_handles.Count -eq 0) "$Id created a native top-level window." }
        Require ($receipt.profile_entries.Count -eq 0) "$Id wrote an isolated user profile."
        Require ($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds) "$Id exceeded the immutable scenario deadline."
        return [pscustomobject]@{ receipt=$receipt; stdout=$utf8.GetString($output); stderr=$utf8.GetString($errorOutput); stdout_base64=[Convert]::ToBase64String($output); stderr_base64=[Convert]::ToBase64String($errorOutput) }
    }
    catch { $receipt.failure = $_.Exception.Message; throw }
    finally {
        try {
            if ($receipt.pid -ne 0 -and !$process.HasExited) {
                $process.Kill($true)
                if (!$process.WaitForExit(5000)) { throw 'Owned process cleanup exceeded five seconds.' }
            }
        }
        catch { $receipt.cleanup_failure = $_.Exception.Message; throw }
        finally {
            $receipt.elapsed_ms = $clock.ElapsedMilliseconds - $started
            $results.Add([pscustomobject]$receipt)
            $process.Dispose()
            $stdoutBytes.Dispose()
            $stderrBytes.Dispose()
        }
    }
}
function Assert-StdoutEquivalent([string]$Id, [string]$ReferenceText, [string]$ActualText) {
    if ($ReferenceText -ceq $ActualText) { return }
    $referenceJson = $ReferenceText | ConvertFrom-Json -Depth 100
    $actualJson = $ActualText | ConvertFrom-Json -Depth 100
    Require ($referenceJson.schema_version -eq 2 -and $actualJson.schema_version -eq 2 -and $referenceJson.files.Count -eq $actualJson.files.Count) "$Id differs outside the permitted backend diagnostic schema."
    $replacements = 0
    for ($i=0; $i -lt $referenceJson.files.Count; $i++) {
        $left = $referenceJson.files[$i].events
        $right = $actualJson.files[$i].events
        Require ($left.Count -eq $right.Count) "$Id backend event count differs."
        for ($j=0; $j -lt $left.Count; $j++) {
            if ($left[$j].type -ne 0 -or $left[$j].type_name -cne 'font_backend_info') { continue }
            Require ($right[$j].type -eq 0 -and $right[$j].type_name -ceq 'font_backend_info') "$Id backend event identity differs."
            if ($left[$j].message -ceq $right[$j].message -and $left[$j].text -ceq $right[$j].text) { continue }
            $pattern = '^system DirectWrite \((?<path>.+), (?<version>[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+)\)$'
            $a = [regex]::Match($left[$j].message,$pattern)
            $b = [regex]::Match($right[$j].message,$pattern)
            Require ($a.Success -and $b.Success) "$Id changed the backend diagnostic prefix/format."
            $aPath = $a.Groups['path'].Value; $bPath = $b.Groups['path'].Value
            Require ($a.Groups['version'].Value -ceq $b.Groups['version'].Value -and
                [IO.Path]::GetDirectoryName($aPath) -ceq [IO.Path]::GetDirectoryName($bPath) -and
                [IO.Path]::GetFileName($aPath) -ieq 'dwrite.dll' -and [IO.Path]::GetFileName($bPath) -ieq 'dwrite.dll') "$Id differs beyond the approved DirectWrite basename spelling."
            $hash = (Get-FileHash -LiteralPath $aPath).Hash
            Require ($hash -ceq (Get-FileHash -LiteralPath $bPath).Hash) "$Id backend paths do not identify the same module bytes."
            Require ($left[$j].text -ceq ('Font provider: '+$left[$j].message) -and $right[$j].text -ceq ('Font provider: '+$right[$j].message)) "$Id backend text has an unexpected prefix or payload."
            foreach ($field in 'message','text') {
                $expectedScalar = ConvertTo-Json -InputObject $left[$j].$field -Compress
                $actualScalar = ConvertTo-Json -InputObject $right[$j].$field -Compress
                Require ([regex]::Matches($ReferenceText,[regex]::Escape($expectedScalar)).Count -eq 1 -and [regex]::Matches($ActualText,[regex]::Escape($actualScalar)).Count -eq 1) "$Id backend scalar is not uniquely attributable to the approved event field."
                $ActualText = $ActualText.Replace($actualScalar,$expectedScalar)
                $replacements++
            }
            $report.backend_path_equivalence += [ordered]@{ case=$Id; file_index=$i; event_index=$j; reference_path=$aPath; actual_path=$bPath; version=$a.Groups['version'].Value; sha256=$hash }
        }
    }
    Require ($replacements -gt 0 -and $ReferenceText -ceq $ActualText) "$Id stdout differs outside the approved backend module basename."
}
function Compare-Cli([string]$Id, [string[]]$Arguments, [int]$ExitCode) {
    $wx = Run-Cli ($Id + '-wx') $reference $Arguments
    $gac = Run-Cli ($Id + '-gac') $exe $Arguments
    Require ($wx.receipt.exit_code -eq $ExitCode) "$Id reference exit code differed from the independent expectation."
    Require ($gac.receipt.exit_code -eq $ExitCode) "$Id Gac exit code differed from the independent expectation."
    if ($wx.stdout_base64 -cne $gac.stdout_base64) { Assert-StdoutEquivalent $Id $wx.stdout $gac.stdout }
    Require ($wx.stderr_base64 -ceq $gac.stderr_base64) "$Id stderr bytes differed between hosts."
    return $gac
}
$defaultProfiles = Read-DefaultProfiles
try {
    if ($Mode -eq 'Baseline') {
        $wx = Run-Cli 'font-help-wx' $reference @('fontcollector','--help')
        $gac = Run-Cli 'font-help-gac' $exe @('fontcollector','--help')
        Require ($wx.receipt.exit_code -eq 0 -and $wx.stdout.Contains('inventory')) 'Reference fontcollector help did not establish the existing CLI contract.'
        Require ($gac.receipt.exit_code -eq 2 -and $gac.stderr.Contains('Unknown command-line argument')) 'Expected Gac missing-dispatch baseline was not observed.'
        $report.status = 'expected_missing_dispatch'
    }
    else {
        $inputs = Join-Path $artifacts 'inputs'
        $nested = Join-Path $inputs 'nested'
        [IO.Directory]::CreateDirectory($nested) | Out-Null
        $header = @'
[Script Info]
ScriptType: v4.00+
WrapStyle: 0

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,DefinitelyMissingGacCliFont,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
'@
        $one = [IO.Path]::GetRelativePath($root,(Join-Path $inputs '日本語 字幕.ass'))
        $two = [IO.Path]::GetRelativePath($root,(Join-Path $nested '第二.ass'))
        $directory = [IO.Path]::GetRelativePath($root,$inputs)
        [IO.File]::WriteAllText((Join-Path $root $one),$header + "`nDialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,Hello 世界`nDialogue: 1,0:00:01.00,0:00:02.00,Default,,0,0,0,,Duplicate interval`n",$utf8)
        [IO.File]::WriteAllText((Join-Path $root $two),$header + "`nDialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,Second interval`n",$utf8)
        $originalOne = [IO.File]::ReadAllBytes((Join-Path $root $one))
        $help = Compare-Cli 'font-help' @('fontcollector','--help') 0
        foreach ($command in 'check','collect','validate','list','normalize','inventory') { Require ($help.stdout.Contains($command)) "Help omitted $command." }
        $null = Compare-Cli 'inventory-help' @('fontcollector','inventory','--help') 0
        $check = Compare-Cli 'multi-check' @('fontcollector','check',$one,$two,'--json') 0
        $json = $check.stdout | ConvertFrom-Json -Depth 100
        Require ($json.schema_version -eq 2 -and $json.files.Count -eq 2 -and $json.result -eq 0) 'Multi-file check schema/count/result differs.'
        Require ($json.files[0].font_usage[0].ass_font.facename -ceq 'DefinitelyMissingGacCliFont') 'Missing font request was not preserved.'
        $list = Compare-Cli 'unicode-list' @('fontcollector','list',$one,'--json') 0
        $json = $list.stdout | ConvertFrom-Json -Depth 100
        Require ($json.files[0].font_usage[0].codepoints.values -contains 19990) 'Unicode input lost the expected U+4E16 codepoint.'
        $inventory = Compare-Cli 'recursive-inventory' @('fontcollector','inventory',$directory,'--recursive','--low-frequency-threshold','3','--json') 0
        $json = $inventory.stdout | ConvertFrom-Json -Depth 100
        Require ($json.format -ceq 'font_usage_inventory' -and $json.schema_version -eq 1 -and $json.complete -eq $true -and $json.files.Count -eq 2 -and $json.fonts.Count -eq 1) 'Inventory schema/completeness/source aggregation differs.'
        Require ($json.fonts[0].usage_count -eq 2 -and $json.fonts[0].is_low_usage -eq $true -and $json.fonts[0].missing_font -eq $true) 'Inventory did not deduplicate repeated event intervals or preserve missing-font classification.'
        $normalize = Compare-Cli 'readonly-normalize' @('fontcollector','normalize',$one,'--target','english','--json') 0
        $json = $normalize.stdout | ConvertFrom-Json -Depth 100
        Require ($json.command -ceq 'normalize' -and $json.target -ceq 'english') 'Normalization plan command/target differs.'
        Require ([Convert]::ToBase64String($originalOne) -ceq [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $root $one)))) 'Read-only normalization changed the source.'
        $validate = Compare-Cli 'strict-validation' @('fontcollector','validate',$one,'--json') 20
        $json = $validate.stdout | ConvertFrom-Json -Depth 100
        Require ($json.result -eq 20 -and $json.summary.missing_font_count -eq 1) 'Strict validation failure lost its structured cause.'
        $missing = [IO.Path]::GetRelativePath($root,(Join-Path $inputs 'absent.ass'))
        $failure = Compare-Cli 'partial-input-failure' @('fontcollector','check',$missing,$one,'--json') 6
        $json = $failure.stdout | ConvertFrom-Json -Depth 100
        Require ($json.files.Count -eq 2 -and $json.files[0].result -eq 6 -and $json.files[1].result -eq 0) 'Partial failure discarded the successful input or failed item.'
        $null = Compare-Cli 'unknown-option' @('fontcollector','check',$one,'--not-an-option') 64
        $null = Compare-Cli 'negative-threshold' @('fontcollector','inventory',$one,'--low-frequency-threshold','-1') 64
        $null = Compare-Cli 'missing-subcommand' @('fontcollector') 64
        $null = Compare-Cli 'profile-option-rejected' @('fontcollector','check',$one,'--profile-dir','unexpected-profile') 64
        $collectInput = [IO.Path]::GetRelativePath($root,(Join-Path $artifacts 'collect.ass'))
        [IO.File]::WriteAllText((Join-Path $root $collectInput),$header.Replace('DefinitelyMissingGacCliFont','Arial') + "`nDialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,ASCII text`n",$utf8)
        $destinations = @{}
        $copies = @{}
        foreach ($hostName in 'wx','gac') {
            $destination = [IO.Path]::GetRelativePath($root,(Join-Path $artifacts ('collected-' + $hostName)))
            $destinations[$hostName] = $destination
            $binary = if ($hostName -ceq 'wx') { $reference } else { $exe }
            $copies[$hostName] = Run-Cli ('collect-' + $hostName) $binary @('fontcollector','collect',$collectInput,'--to',$destination,'--json')
            Require ($copies[$hostName].receipt.exit_code -eq 0) "$hostName collect failed."
            $copied = @(Get-ChildItem -LiteralPath $destination -File)
            Require ($copied.Count -eq 1 -and $copied[0].Name -ieq 'arial.ttf') "$hostName collect did not produce the expected Arial font."
        }
        Require ($copies.wx.stderr -ceq $copies.gac.stderr) 'Collection stderr differs.'
        $wxJson = $copies.wx.stdout.Replace($destinations.wx.Replace('\','\\'),'COLLECTION_DESTINATION').Replace($destinations.wx,'COLLECTION_DESTINATION')
        $gacJson = $copies.gac.stdout.Replace($destinations.gac.Replace('\','\\'),'COLLECTION_DESTINATION').Replace($destinations.gac,'COLLECTION_DESTINATION')
        Assert-StdoutEquivalent 'collect' $wxJson $gacJson
        Require ((Get-FileHash -LiteralPath (Join-Path $destinations.wx 'arial.ttf')).Hash -ceq (Get-FileHash -LiteralPath (Join-Path $destinations.gac 'arial.ttf')).Hash) 'Collected font bytes differ between hosts.'
        $expected = foreach ($name in 'font-help','inventory-help','multi-check','unicode-list','recursive-inventory','readonly-normalize','strict-validation','partial-input-failure','unknown-option','negative-threshold','missing-subcommand','profile-option-rejected','collect') { $name+'-wx'; $name+'-gac' }
        Require (($results.id -join ',') -ceq ($expected -join ',')) 'The exact CLI process matrix was not completed.'
        $report.status = 'passed'
    }
    Require ((Read-DefaultProfiles) -ceq $defaultProfiles) 'Default user profile files were created or modified.'
    $report.default_profile_unchanged = $true
}
catch {
    $report.status = 'failed'
    $report.failure = $_.Exception.Message
    throw
}
finally {
    $report.cases = $results.ToArray()
    $report.elapsed_ms = $clock.ElapsedMilliseconds
    [IO.File]::WriteAllText((Join-Path $artifacts 'report.json'),($report | ConvertTo-Json -Depth 16),$utf8)
}
