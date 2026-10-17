#requires -Version 7.0
[CmdletBinding()]
param(
    [string] $Executable='build-gacui/RelWithDebInfo/AegisubGac.exe',
    [string] $ArtifactsRoot='build-dir/artifacts/gacui-shipping-uia',
    [ValidateSet('en_US','zh_CN',IgnoreCase=$false)]
    [string] $UiLanguage='en_US',
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference='Stop'
$repo=(Get-Location).Path
$expected=if($UiLanguage -ceq 'zh_CN') {
    @{owner='AegisubGac | 无文档';preferences='偏好';view='视图';options='选项...';find_replace='搜索/替换';cancel='取消';automation='自动化';automation_manager='自动化管理器...'}
} else {
    @{owner='AegisubGac | No document';preferences='Preferences';view='View';options='Options...';find_replace='Find/Replace';cancel='Cancel';automation='Automation';automation_manager='Automation Manager...'}
}
if(!(Test-Path -LiteralPath 'CMakeLists.txt')) {throw 'Run from the repository root.'}
$executablePath=(Resolve-Path -LiteralPath $Executable).Path
$buildDirectory=(Get-Item -LiteralPath $executablePath).Directory
while($buildDirectory -and !(Test-Path -LiteralPath (Join-Path $buildDirectory.FullName 'CMakeCache.txt'))) {$buildDirectory=$buildDirectory.Parent}
if(!$buildDirectory) {throw 'Shipping executable requires its owning CMake cache to verify the trial build is disabled.'}
$cachePath=Join-Path $buildDirectory.FullName 'CMakeCache.txt'
$trial=@(Select-String -LiteralPath $cachePath -Pattern '^AEGISUB_GACUI_AUTOMATION_TRIAL:BOOL=OFF$')
if($trial.Count -ne 1) {throw 'Shipping UIA smoke requires AEGISUB_GACUI_AUTOMATION_TRIAL=OFF.'}
$artifactsPath=[IO.Path]::GetFullPath($ArtifactsRoot,$repo)
if(!$Worker) {
    $RunDirectory=Join-Path $artifactsPath ('gacui-shipping-uia-'+[Guid]::NewGuid().ToString('N'))
    foreach($directory in @('','profile/user','profile/AppData/Roaming','profile/AppData/Local','temp')) {
        New-Item -ItemType Directory -Path (Join-Path $RunDirectory $directory) -Force | Out-Null
    }
    $start=[Diagnostics.ProcessStartInfo]::new((Join-Path $PSHOME 'pwsh.exe'))
    $start.WorkingDirectory=$repo;$start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    foreach($arg in @('-NoLogo','-NoProfile','-NonInteractive','-File',$PSCommandPath,'-Executable',$executablePath,
        '-ArtifactsRoot',$artifactsPath,'-UiLanguage',$UiLanguage,'-RunDirectory',$RunDirectory,'-Worker')) {$start.ArgumentList.Add($arg)}
    foreach($pair in @(@('APPDATA','profile/AppData/Roaming'),@('LOCALAPPDATA','profile/AppData/Local'),@('USERPROFILE','profile'),@('TEMP','temp'),@('TMP','temp'))) {
        $start.Environment[$pair[0]]=Join-Path $RunDirectory $pair[1]
    }
    $process=[Diagnostics.Process]::new();$process.StartInfo=$start
    $watch=[Diagnostics.Stopwatch]::StartNew();$started=$false;$timedOut=$false;$exitCode=-1;$completed=$false
    try {
        if(!$process.Start()) {throw 'Shipping UIA worker did not start.'}
        $started=$true
        $stdout=$process.StandardOutput.ReadToEndAsync();$stderr=$process.StandardError.ReadToEndAsync()
        if(!$process.WaitForExit(85000)) {
            $timedOut=$true;$process.Kill($true)
            if(!$process.WaitForExit(3000)) {throw 'Timed-out shipping UIA process tree did not terminate.'}
        }
        $exitCode=$process.ExitCode
        if(!$stdout.Wait(1000) -or !$stderr.Wait(1000)) {throw 'Collecting shipping UIA output exceeded its deadline.'}
        $stdout.Result | Set-Content (Join-Path $RunDirectory 'stdout.log') -Encoding utf8NoBOM
        $stderr.Result | Set-Content (Join-Path $RunDirectory 'stderr.log') -Encoding utf8NoBOM
        if($timedOut -or $exitCode -ne 0) {throw 'Shipping UIA smoke failed; inspect retained result and action artifacts.'}
        $result=Get-Content (Join-Path $RunDirectory 'result.json') -Raw | ConvertFrom-Json
        if($result.ui_language -cne $UiLanguage -or $result.status -cne 'passed' -or !$result.normal_exit -or $result.actions.Count -ne 10 -or !$result.profile_adopted -or !$result.cancel_preserved_config_bytes) {
            throw 'Shipping UIA report lacks required workflow evidence.'
        }
        $completed=$true
    } finally {
        try {
            if($started -and !$process.HasExited) {
                $process.Kill($true)
                if(!$process.WaitForExit(3000)) {throw 'Shipping UIA worker cleanup exceeded its deadline.'}
            }
        } finally {
            $process.Dispose()
            [ordered]@{status=$(if($completed -and !$timedOut -and $exitCode -eq 0){'passed'}else{'failed'});worker_exit_code=$exitCode;
                ui_language=$UiLanguage;timed_out=$timedOut;timeout_seconds=90;elapsed_ms=$watch.Elapsed.TotalMilliseconds;
                isolated_inactive_desktop=$true;global_input=$false;http_automation=$false} |
                ConvertTo-Json | Set-Content (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
            Write-Output ('Shipping UIA artifacts: '+[IO.Path]::GetRelativePath($repo,$RunDirectory))
        }
    }
    return
}
if(!$RunDirectory) {throw 'Worker requires its supervisor-owned run directory.'}
$outputPath=[IO.Path]::GetFullPath($RunDirectory,$repo)
if(!$outputPath.StartsWith($artifactsPath.TrimEnd([IO.Path]::DirectorySeparatorChar)+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) {
    throw 'Worker outputs must remain inside the requested artifacts root.'
}
$source=Get-Content 'tools/gui-resize-probe.ps1' -Raw
$definitions=[regex]::Matches($source,"(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if($definitions.Count -ne 1) {throw 'Existing isolated-desktop helper is not unique.'}
$desktopCode=$definitions[0].Groups['code'].Value
$shippingDesktop=@'
    [DllImport("kernel32.dll", EntryPoint="SetLastError", ExactSpelling=true)]
    static extern void ClearNativeError(uint error);
    [DllImport("user32.dll", ExactSpelling=true)]
    static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32.dll", ExactSpelling=true, CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool GetUserObjectInformationW(IntPtr handle, int index, [Out] char[] value, uint length, out uint needed);
    public string ShippingDesktopName {
        get {
            uint needed;
            bool queried=GetUserObjectInformationW(desktop.DangerousGetHandle(),2,null,0,out needed);
            int error=Marshal.GetLastWin32Error();
            if(queried || error!=122 || needed<2) throw new Win32Exception(error,"Owned desktop name size query failed");
            char[] value=new char[(needed+1)/2];
            if(!GetUserObjectInformationW(desktop.DangerousGetHandle(),2,value,(uint)(value.Length*2),out needed))
                throw new Win32Exception(Marshal.GetLastWin32Error(),"Reading owned desktop name failed");
            int end=Array.IndexOf(value,'\0');
            if(end<=0) throw new InvalidOperationException("Owned desktop name is empty or unterminated");
            return new string(value,0,end);
        }
    }
    public WindowInfo[] ShippingWindows() {
        var windows=new List<WindowInfo>();
        EnumWindowProc callback=(window,argument)=>{
            uint processId;
            GetWindowThreadProcessId(window,out processId);
            if(processId==Process.Id && IsWindowVisible(window)!=0) {
                var title=new char[1024];
                var className=new char[256];
                int length=GetWindowTextW(window,title,title.Length);
                Rect bounds;
                if(GetWindowRect(window,out bounds)==0) throw new Win32Exception(Marshal.GetLastWin32Error(),"Reading owned window bounds failed");
                windows.Add(new WindowInfo{Handle=window.ToInt64(),Text=new string(title,0,length),Class=new string(className,0,GetClassNameW(window,className,className.Length)),Bounds=bounds,Visible=true});
            }
            return 1;
        };
        ClearNativeError(0);
        int enumerated=EnumDesktopWindows(desktop,callback,IntPtr.Zero);
        int error=Marshal.GetLastWin32Error();
        if(enumerated==0 && error!=0) throw new Win32Exception(error,"Enumerating owned shipping windows failed");
        GC.KeepAlive(callback);
        return enumerated==0 ? Array.Empty<WindowInfo>() : windows.ToArray();
    }
    public bool ShippingWindowEnabled(long handle) {
        uint processId;
        if(GetWindowThreadProcessId(new IntPtr(handle),out processId)==0 || processId!=Process.Id)
            throw new InvalidOperationException("Native enabled query does not target the owned process");
        return IsWindowEnabled(new IntPtr(handle));
    }
'@
$anchor='    public void Resize(int width, int height) {'
if([regex]::Matches($desktopCode,[regex]::Escape($anchor)).Count -ne 1) {throw 'Native helper extension point is not unique.'}
$enumerationPattern='(?m)^        if \(EnumDesktopWindows\(desktop, callback, IntPtr.Zero\) == 0\)\r?\n            throw new Win32Exception\(Marshal.GetLastWin32Error\(\), "EnumDesktopWindows failed"\);'
if([regex]::Matches($desktopCode,$enumerationPattern).Count -ne 1) {throw 'Native main-window enumeration contract is not unique.'}
$enumerationReplacement=@'
        ClearNativeError(0);
        int enumerated=EnumDesktopWindows(desktop,callback,IntPtr.Zero);
        int error=Marshal.GetLastWin32Error();
        if(enumerated==0 && error!=0) throw new Win32Exception(error,"EnumDesktopWindows failed");
        if(enumerated==0) found=IntPtr.Zero;
'@
$desktopCode=[regex]::Replace($desktopCode,$enumerationPattern,$enumerationReplacement)
Add-Type -TypeDefinition $desktopCode.Replace($anchor,$shippingDesktop+"`n"+$anchor)
$session=$null;$uiaSequence=0
$watch=[Diagnostics.Stopwatch]::StartNew()
$result=[ordered]@{status='failed';scenario='ShippingNativePreferencesUiaCancel';executable=[IO.Path]::GetRelativePath($repo,$executablePath);
    cmake_cache=[IO.Path]::GetRelativePath($repo,$cachePath);automation_trial=$false;http_automation=$false;profile='profile';ui_language=$UiLanguage;expected_ui=$expected;seed=@{locale=$UiLanguage;check_for_updates=$false;find_replace=19};actions=@();
    normal_exit=$false;profile_adopted=$false;cancel_preserved_config_bytes=$false;error=$null}
function Assert-ShippingAlive {
    if($session.Process.HasExited) {throw "Shipping executable exited unexpectedly: $($session.Process.ExitCode)."}
}
function Invoke-ShippingUia($Window,[string] $Action='Read',[string] $Name='',[string] $Value='',[string] $Label='') {
    Assert-ShippingAlive
    $script:uiaSequence++
    $artifact='uia-{0:D2}-{1}' -f $script:uiaSequence,$Action
    $start=[Diagnostics.ProcessStartInfo]::new('powershell.exe')
    $start.WorkingDirectory=$repo;$start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    foreach($arg in @('-NoProfile','-NonInteractive','-Mta','-File',(Join-Path $repo 'tests/smoke/assert-gacui-isolated-desktop-uia.ps1'),
        '-NativeWindowHandle',[string]$Window.Handle,'-ExpectedProcessId',[string]$session.Process.Id,
        '-DesktopName',$session.ShippingDesktopName,'-ExpectedWindowName',$Window.Text,'-OutputPath',(Join-Path $outputPath "$artifact.json"),'-Action',$Action)) {$start.ArgumentList.Add($arg)}
    foreach($pair in @(@('Name',$Name),@('Value',$Value),@('Label',$Label))) {
        if($pair[1].Length) {$start.ArgumentList.Add('-'+$pair[0]);$start.ArgumentList.Add($pair[1])}
    }
    $client=[Diagnostics.Process]::new();$client.StartInfo=$start;$started=$false
    try {
        if(!$client.Start()) {throw 'Shipping UIA action client did not start.'}
        $started=$true
        $stdout=$client.StandardOutput.ReadToEndAsync();$stderr=$client.StandardError.ReadToEndAsync()
        if(!$client.WaitForExit(10000)) {
            $client.Kill($true)
            if(!$client.WaitForExit(2000)) {throw 'Timed-out shipping UIA client did not terminate.'}
            throw 'Shipping UIA action exceeded ten seconds.'
        }
        if(!$stdout.Wait(1000) -or !$stderr.Wait(1000)) {throw 'Collecting shipping UIA action output exceeded its deadline.'}
        $stdout.Result | Set-Content (Join-Path $outputPath "$artifact.stdout.log") -Encoding utf8NoBOM
        $stderr.Result | Set-Content (Join-Path $outputPath "$artifact.stderr.log") -Encoding utf8NoBOM
        if($client.ExitCode -ne 0) {throw "Shipping UIA action failed; inspect $artifact.json."}
        $report=Get-Content (Join-Path $outputPath "$artifact.json") -Raw | ConvertFrom-Json
        if($report.status -cne 'passed' -or ($Action -cne 'Read' -and !$report.observation.Action.Completed)) {throw 'Shipping UIA report did not confirm its concrete action.'}
        $result.actions+=@{action=$Action;artifact="$artifact.json";window_name=$Window.Text}
        return $report
    } finally {
        try {
            if($started -and !$client.HasExited) {
                $client.Kill($true)
                if(!$client.WaitForExit(2000)) {throw 'Shipping UIA client cleanup exceeded its deadline.'}
            }
        } finally {$client.Dispose()}
    }
}
try {
    $profilePath=Join-Path $outputPath 'profile'
    $configPath=Join-Path $profilePath 'user/config.json'
    @{App=@{Language=$UiLanguage;Auto=@{'Check For Updates'=$false}};Limits=@{'Find Replace'=19}} |
        ConvertTo-Json -Depth 8 | Set-Content $configPath -Encoding utf8NoBOM
    $session=[ResizeProbeDesktop]::new($executablePath,[string[]]@('--profile-dir',$profilePath),$outputPath)
    $ready=[Diagnostics.Stopwatch]::StartNew()
    do {
        Assert-ShippingAlive
        $startup=@($session.ShippingWindows())
        $startup | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'startup-observation.json') -Encoding utf8NoBOM
        if(@($startup | Where-Object {$_.Class -notin @('VczhWindow','UAC_InputIndicatorOverlayWnd','UAC Input Indicator')}).Count) {throw 'Shipping startup exposed an unexpected native runtime window.'}
        $main=@($startup | Where-Object Text -CEQ $expected.owner)
        if($main.Count -gt 1) {throw 'Initialized shipping workspace is not unique.'}
        if($main.Count -eq 1 -and @($startup | Where-Object Class -CEQ 'VczhWindow').Count -eq 1 -and
            $session.ShippingWindowEnabled($main[0].Handle) -and $session.FindMainWindow()) {break}
        if($ready.Elapsed.TotalSeconds -ge 10) {throw 'Initialized shipping owner did not appear within ten seconds.'}
        Start-Sleep -Milliseconds 50
    } while($true)
    $owner=$session.Windows()[0]
    $initialized=Invoke-ShippingUia $owner 'WaitForMenuEnabled' $expected.automation_manager -Label $expected.automation
    if(!$initialized.observation.Action.Before.Enabled -or $initialized.observation.Action.ParentAfter.ExpandCollapseState -cne 'Collapsed') {
        throw 'Shipping startup did not observe the enabled initialization-dependent menu item and collapsed menu.'
    }
    $windows=@($session.ShippingWindows())
    $windows | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'startup-windows.json') -Encoding utf8NoBOM
    if($owner.Text -cne $expected.owner) {throw 'The native window is not the initialized empty shipping workspace.'}
    $applicationWindows=@($windows | Where-Object Class -CEQ 'VczhWindow')
    if($applicationWindows.Count -ne 1 -or $applicationWindows[0].Handle -ne $owner.Handle -or !$session.ShippingWindowEnabled($owner.Handle)) {throw 'Shipping startup exposed an unexpected dialog or disabled owner.'}
    $null=Invoke-ShippingUia $owner
    if(!(Test-Path -LiteralPath $configPath -PathType Leaf)) {throw 'The isolated profile config is missing.'}
    $before=[Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath))
    $null=Invoke-ShippingUia $owner 'ExpandMenu' $expected.view
    $null=Invoke-ShippingUia $owner 'InvokeMenu' $expected.options -Label $expected.view
    $ready.Restart()
    do {
        Assert-ShippingAlive
        $windows=@($session.ShippingWindows())
        $preferences=@($windows | Where-Object Text -CEQ $expected.preferences)
        if($preferences.Count -gt 1) {throw 'Owned Preferences HWND is not unique.'}
        if($preferences.Count -eq 1) {break}
        if($ready.Elapsed.TotalSeconds -ge 5) {throw 'Shipping Preferences did not appear within five seconds.'}
        Start-Sleep -Milliseconds 50
    } while($true)
    $preferences=$preferences[0]
    $modal=Invoke-ShippingUia $preferences
    if(!$modal.observation.WindowPatternAvailable -or !$modal.observation.IsModal -or $session.ShippingWindowEnabled($owner.Handle)) {throw 'Shipping Preferences is not an actual modal dialog with disabled owner.'}
    $null=Invoke-ShippingUia $preferences 'AssertValue' -Value '19' -Label $expected.find_replace
    $null=Invoke-ShippingUia $preferences 'SetValue' -Value '31' -Label $expected.find_replace
    $null=Invoke-ShippingUia $preferences 'AssertValue' -Value '31' -Label $expected.find_replace
    $null=Invoke-ShippingUia $preferences 'Invoke' $expected.cancel
    $ready.Restart()
    do {
        Assert-ShippingAlive
        $windows=@($session.ShippingWindows())
        if(@($windows | Where-Object Text -CEQ $expected.preferences).Count -eq 0 -and $session.ShippingWindowEnabled($owner.Handle)) {break}
        if($ready.Elapsed.TotalSeconds -ge 5) {throw 'Shipping Cancel did not restore the owner within five seconds.'}
        Start-Sleep -Milliseconds 50
    } while($true)
    $windows | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'cancel-windows.json') -Encoding utf8NoBOM
    $applicationWindows=@($windows | Where-Object Class -CEQ 'VczhWindow')
    if($applicationWindows.Count -ne 1 -or $applicationWindows[0].Handle -ne $owner.Handle -or
        @($windows | Where-Object {$_.Class -notin @('VczhWindow','UAC_InputIndicatorOverlayWnd','UAC Input Indicator')}).Count) {throw 'Shipping Cancel left an unexpected runtime dialog.'}
    $null=Invoke-ShippingUia $owner
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $before) {throw 'Shipping Preferences draft or Cancel modified profile config bytes.'}
    $result.cancel_preserved_config_bytes=$true
    $session.Close();$result.normal_exit=$true
    $persisted=Get-Content $configPath -Raw | ConvertFrom-Json
    if($persisted.Limits.'Find Replace' -ne 19 -or $persisted.App.Language -cne $UiLanguage -or
        !$persisted.PSObject.Properties['Version'] -or !$persisted.Version.PSObject.Properties['Last Version']) {
        throw 'Normal runtime shutdown did not adopt the isolated profile and persist runtime-generated settings.'
    }
    $result.profile_adopted=$true
    $result.assertions=@('ShippingInitializationSemanticUiaBarrier','ShippingStartupLanguageExactUiContract','ShippingOwnerNativeRootAndProfileSentinel','ShippingViewOptionsUsesRealUiaMenuPatterns',
        'ShippingFindReplaceNativeUiaEditAndCancelPreservesConfigBytes','ShippingModalOwnerRestoreAndNormalExit')
    $result.status='passed'
} catch {
    $result.error=$_.Exception.ToString()
    throw
} finally {
    try {
        if($session) {$session.Dispose()}
    } catch {
        $result.status='failed';$result.error=$_.Exception.ToString()
        throw
    } finally {
        $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds
        $result | ConvertTo-Json -Depth 12 | Set-Content (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    }
}
