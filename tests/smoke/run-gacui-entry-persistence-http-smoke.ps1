#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Executable,[Parameter(Mandatory)][string]$ArtifactsRoot,[ValidateRange(1024,65535)][int]$Port=8932,[switch]$Worker,[string]$RunDirectory,[switch]$GeneralMru,[switch]$GeneralUndo,[switch]$GeneralSaveUi)
$ErrorActionPreference='Stop'
$repo=(Get-Location).Path
if(!(Test-Path -LiteralPath 'CMakeLists.txt')) {throw 'Run from the repository root.'}
$executablePath=(Resolve-Path -LiteralPath $Executable).Path
$artifactsPath=[IO.Path]::GetFullPath($ArtifactsRoot,$repo)
$workerTimeout=$(if($GeneralSaveUi){190}elseif($GeneralMru -or $GeneralUndo){110}else{300});$supervisorTimeout=$(if($GeneralSaveUi){200}elseif($GeneralMru -or $GeneralUndo){120}else{310})
if([int]$GeneralMru.IsPresent+[int]$GeneralUndo.IsPresent+[int]$GeneralSaveUi.IsPresent -gt 1) {throw 'Select one bounded General scenario.'}
if(!$Worker) {
    $RunDirectory=Join-Path $artifactsPath ('gacui-entry-persistence-'+[Guid]::NewGuid().ToString('N')+'-profile Ω space')
    foreach($part in @('','profile/user','profile/local','profile/artifacts','os-profile','os-profile/Documents','os-profile/Desktop','os-profile/AppData/Roaming','os-profile/AppData/Local','temp')) {$null=New-Item -ItemType Directory -Path (Join-Path $RunDirectory $part) -Force}
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=Join-Path $PSHOME 'pwsh.exe';$start.WorkingDirectory=$repo
    $start.UseShellExecute=$false;$start.CreateNoWindow=$true;$start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    foreach($arg in @('-NoLogo','-NoProfile','-NonInteractive','-File',$PSCommandPath,'-Executable',$executablePath,'-ArtifactsRoot',$artifactsPath,'-Port',[string]$Port,'-RunDirectory',$RunDirectory,'-Worker')) {$start.ArgumentList.Add($arg)}
    if($GeneralMru) {$start.ArgumentList.Add('-GeneralMru')}
    if($GeneralUndo) {$start.ArgumentList.Add('-GeneralUndo')}
    if($GeneralSaveUi) {$start.ArgumentList.Add('-GeneralSaveUi')}
    foreach($name in @('TEMP','TMP')) {$start.Environment[$name]=Join-Path $RunDirectory 'temp'}
    $start.Environment['USERPROFILE']=Join-Path $RunDirectory 'os-profile'
    $start.Environment['APPDATA']=Join-Path $RunDirectory 'os-profile/AppData/Roaming'
    $start.Environment['LOCALAPPDATA']=Join-Path $RunDirectory 'os-profile/AppData/Local'
    $process=[Diagnostics.Process]::new();$process.StartInfo=$start
    $watch=[Diagnostics.Stopwatch]::StartNew();$exit=-1;$timedOut=$false;$started=$false
    try {
        if(!$process.Start()) {throw 'Entry persistence worker did not start.'};$started=$true
        $stdout=$process.StandardOutput.ReadToEndAsync();$stderr=$process.StandardError.ReadToEndAsync()
        if(!$process.WaitForExit($supervisorTimeout*1000)) {$timedOut=$true;$process.Kill($true);if(!$process.WaitForExit(3000)) {throw 'Worker tree exceeded termination deadline.'}}
        $exit=$process.ExitCode
        if(!$stdout.Wait(1000) -or !$stderr.Wait(1000)) {throw 'Worker log collection exceeded deadline.'}
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'),$stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'),$stderr.Result)
    } finally {
        if($started -and !$process.HasExited) {$process.Kill($true);$null=$process.WaitForExit(3000)}
        $process.Dispose()
        [ordered]@{status=$(if(!$timedOut -and $exit -eq 0){'passed'}else{'failed'});worker_exit_code=$exit;timed_out=$timedOut;timeout_seconds=$supervisorTimeout;request_timeout_seconds=3;elapsed_ms=$watch.ElapsedMilliseconds;isolated_inactive_desktop=$true;global_input=$false;real_clipboard=$false} | ConvertTo-Json | Set-Content (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
    }
    Write-Output ('Entry persistence artifacts: '+[IO.Path]::GetRelativePath($repo,$RunDirectory))
    if($timedOut -or $exit -ne 0) {throw 'Real entry persistence E2E failed; inspect retained result.json and logs.'}
    $report=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
    if($report.status -cne 'passed' -or !$report.normal_exit -or $report.launches.Count -ne 2 -or @($report.launches | Where-Object {$_.exit_code -ne 0}).Count) {throw 'The report lacks two completed real entry launches.'}
    return
}
$outputPath=[IO.Path]::GetFullPath($RunDirectory,$repo)
if(!$outputPath.StartsWith($artifactsPath.TrimEnd('\')+'\',[StringComparison]::OrdinalIgnoreCase)) {throw 'Worker artifacts escaped their requested root.'}
$definitions=[regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'tools/gui-resize-probe.ps1')),"(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if($definitions.Count -ne 1) {throw 'Private desktop helper definition is ambiguous.'}
$code=$definitions[0].Groups['code'].Value
$guard=@'
    public long ValidateOwnedWindow(long handleValue) {
        IntPtr handle=new IntPtr(handleValue);
        uint processId;
        uint threadId=GetWindowThreadProcessId(handle,out processId);
        if(threadId==0 || processId!=Process.Id) throw new InvalidOperationException("Window is not owned by the entry process");
        bool found=false;
        EnumWindowProc callback=(window,arg)=>{if(window==handle) found=true; return 1;};
        if(EnumDesktopWindows(desktop,callback,IntPtr.Zero)==0) throw new Win32Exception(Marshal.GetLastWin32Error());
        GC.KeepAlive(callback);
        uint finalPid;
        if(!found || IsWindowVisible(handle)==0 || GetWindowThreadProcessId(handle,out finalPid)!=threadId || finalPid!=processId) throw new InvalidOperationException("Owned window visibility, desktop or identity changed");
        return handleValue;
    }
    public long ValidateEntryWindow(string opaqueWindowId) {
        if(!ulong.TryParse(opaqueWindowId,out var opaqueId) || opaqueId==0) throw new InvalidOperationException("Invalid opaque native control-tree ID");
        if(MainWindow==IntPtr.Zero && !FindMainWindow()) throw new InvalidOperationException("Owned entry window was not found");
        return ValidateOwnedWindow(MainWindow.ToInt64());
    }
    public double PingOwnedWindow(long handleValue) {
        var window=new IntPtr(ValidateOwnedWindow(handleValue));
        var elapsed=Stopwatch.StartNew();
        UIntPtr result;
        if(SendMessageTimeoutW(window,0,UIntPtr.Zero,IntPtr.Zero,0x22,2000,out result)==IntPtr.Zero)
            throw new TimeoutException("Owned entry window did not respond within two seconds");
        return elapsed.Elapsed.TotalMilliseconds;
    }
    public void CloseOwnedWindow(long handleValue) {
        long handle=ValidateOwnedWindow(handleValue);
        if(PostMessageW(new IntPtr(handle),0x10,UIntPtr.Zero,IntPtr.Zero)==0) throw new Win32Exception(Marshal.GetLastWin32Error());
    }
    public void CloseEntryWindow(string opaqueWindowId) { CloseOwnedWindow(ValidateEntryWindow(opaqueWindowId)); }
    [DllImport("user32.dll", ExactSpelling=true, SetLastError=true)]
    static extern uint GetDpiForWindow(IntPtr window);
    public uint OwnedWindowDpi(long handleValue) {
        uint dpi=GetDpiForWindow(new IntPtr(ValidateOwnedWindow(handleValue)));
        if(dpi==0) throw new InvalidOperationException("Owned window DPI is unavailable");
        return dpi;
    }
    public static int CaptureColorLowerBound(string path) {
        var data=File.ReadAllBytes(path);
        if(data.Length<54 || data[0]!=66 || data[1]!=77 || BitConverter.ToInt16(data,28)!=32 || BitConverter.ToInt32(data,30)!=0) throw new InvalidOperationException("Capture is not an uncompressed 32-bit native BMP");
        int offset=BitConverter.ToInt32(data,10),width=BitConverter.ToInt32(data,18),height=BitConverter.ToInt32(data,22);
        long bytes=(long)width*Math.Abs((long)height)*4;
        if(width<=0 || height==0 || offset<54 || bytes>128*1024*1024 || offset+bytes!=data.Length) throw new InvalidOperationException("Capture byte extent is invalid");
        var colors=new HashSet<int>();
        for(long i=offset;i<offset+bytes;i+=4) { colors.Add(data[(int)i]|data[(int)i+1]<<8|data[(int)i+2]<<16);if(colors.Count>=8) return colors.Count; }
        return colors.Count;
    }
'@
$code=$code.Replace('    public void SelectDetachedVideo() {',$guard+"`n    public void SelectDetachedVideo() {")
Add-Type -TypeDefinition $code
$shellDefinitions=[regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/run-gacui-attachment-manager-shell-smoke.ps1')),"(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
$shellCode=@($shellDefinitions | Where-Object {$_.Groups['code'].Value.Contains('public static class AttachmentShellInput')})
if($shellCode.Count -ne 1) {throw 'Owned shell helper definition is ambiguous.'}
$shellSource=$shellCode[0].Groups['code'].Value
$enumeration='        if (!EnumDesktopWindows(desktop,f,IntPtr.Zero)) throw new InvalidOperationException("Owned desktop enumeration failed");'
if(!$shellSource.Contains($enumeration)) {throw 'Owned desktop enumeration helper contract changed.'}
$shellSource=$shellSource.Replace('    public static Window[] TopWindows(IntPtr desktop) {','    [DllImport("kernel32.dll", EntryPoint="SetLastError", ExactSpelling=true)] static extern void ClearNativeError(uint code);'+[Environment]::NewLine+'    public static Window[] TopWindows(IntPtr desktop) {')
$checkedEnumeration=@"
        ClearNativeError(0);
        bool enumerated=EnumDesktopWindows(desktop,f,IntPtr.Zero);
        int error=Marshal.GetLastWin32Error();
        if (!enumerated && (error!=0 || list.Count!=0))
            throw new InvalidOperationException("Owned desktop enumeration failed: "+error);
"@
$shellSource=$shellSource.Replace($enumeration,$checkedEnumeration.TrimEnd())
$startupObserver=@'
    public sealed class StartupModal {
        public long hwnd, owner, seen_ms, closed_ms;
        public uint process_id;
        public bool seen_closed;
        public long? closing_owner_reset_ms, closing_owner_reset_to;
    }
    public sealed class StartupState {
        public long elapsed_ms;
        public Window[] windows;
    }
    public sealed class StartupReadiness {
        public uint process_id;
        public int readiness_timeout_seconds=5;
        public long readiness_elapsed_ms;
        public Window owner;
        public List<StartupModal> modals=new List<StartupModal>();
        public List<StartupState> native_states=new List<StartupState>();
        public string error;
    }
    public static StartupReadiness WaitForStartup(IntPtr desktop, System.Diagnostics.Process process, long totalRemainingMs) {
        var result=new StartupReadiness {process_id=(uint)process.Id};
        var watch=System.Diagnostics.Stopwatch.StartNew();
        string previous="";
        try {
            while(watch.ElapsedMilliseconds<5000 && watch.ElapsedMilliseconds<totalRemainingMs) {
                if(process.HasExited) throw new InvalidOperationException("Portable entry exited during startup");
                var tops=new List<Window>();
                EnumProc callback=(h,p)=>{
                    uint pid; GetWindowThreadProcessId(h,out pid);
                    if(pid!=result.process_id || !IsWindowVisible(h)) return true;
                    var cls=new StringBuilder(256); GetClassNameW(h,cls,cls.Capacity);
                    if(cls.ToString()=="VczhWindow" || cls.ToString()=="#32770") {
                        var window=Read(h);
                        if(window.ProcessId!=result.process_id) throw new InvalidOperationException("Startup window process identity changed during observation");
                        if(window.Visible) tops.Add(window);
                    }
                    return true;
                };
                ClearNativeError(0);
                bool enumerated=EnumDesktopWindows(desktop,callback,IntPtr.Zero);
                int nativeError=Marshal.GetLastWin32Error();
                GC.KeepAlive(callback);
                if(!enumerated && (nativeError!=0 || tops.Count!=0)) throw new InvalidOperationException("Owned startup enumeration failed: "+nativeError);
                var mains=tops.FindAll(w=>w.Class=="VczhWindow" && w.Visible && w.Text.StartsWith("AegisubGac",StringComparison.Ordinal));
                if(mains.Count>1) throw new InvalidOperationException("Owned main window is not unique");
                string current=String.Join(";",tops.ConvertAll(w=>w.Handle+":"+w.Owner+":"+w.Text+":"+w.Enabled));
                if(current!=previous) {result.native_states.Add(new StartupState {elapsed_ms=watch.ElapsedMilliseconds,windows=tops.ToArray()});previous=current;}
                if(mains.Count==1) {
                    var main=mains[0];
                    foreach(var modal in tops.FindAll(w=>w.Class=="VczhWindow" && w.Visible && w.Text=="Automation")) {
                        var seen=result.modals.Find(m=>m.hwnd==modal.Handle);
                        if(modal.Owner!=main.Handle) {
                            if(seen==null) throw new InvalidOperationException("Unverified Automation modal owner is not the actual owned main window");
                            if(modal.Owner!=0) {
                                var resetOwner=Read(new IntPtr(modal.Owner));
                                if(resetOwner.ProcessId!=result.process_id || resetOwner.Class!="GodWindow") throw new InvalidOperationException("Verified startup modal owner reset is neither null nor the owned native GodWindow");
                            }
                            if(!seen.closing_owner_reset_ms.HasValue) {seen.closing_owner_reset_ms=watch.ElapsedMilliseconds;seen.closing_owner_reset_to=modal.Owner;}
                        } else if(seen==null) result.modals.Add(new StartupModal {hwnd=modal.Handle,owner=modal.Owner,process_id=modal.ProcessId,seen_ms=watch.ElapsedMilliseconds});
                    }
                    foreach(var seen in result.modals) {
                        if(!seen.seen_closed && !tops.Exists(w=>w.Handle==seen.hwnd && w.Visible)) {seen.seen_closed=true;seen.closed_ms=watch.ElapsedMilliseconds;}
                    }
                    if(result.modals.Count>2) throw new InvalidOperationException("More than two distinct Automation startup modal windows observed");
                    if(result.modals.Count==2 && result.modals.TrueForAll(m=>m.seen_closed) && main.Enabled && main.Text=="AegisubGac | No document" && tops.Count==1) {result.owner=main;break;}
                }
                System.Threading.Thread.Sleep(1);
            }
            if(result.owner==null) throw new InvalidOperationException("Two distinct owned Automation startup modals did not finish within original five-second readiness");
        } catch(Exception error) {result.error=error.Message;}
        result.readiness_elapsed_ms=watch.ElapsedMilliseconds;
        return result;
    }
'@
$shellSource=$shellSource.Replace('    public static Window[] Children(long dialog) {',$startupObserver+"`n    public static Window[] Children(long dialog) {")
Add-Type -TypeDefinition $shellSource
$handler=[Net.Http.HttpClientHandler]::new();$handler.UseProxy=$false
$client=[Net.Http.HttpClient]::new($handler);$client.Timeout=[TimeSpan]::FromSeconds(3)
$base=$null
$watch=[Diagnostics.Stopwatch]::StartNew();$session=$null;$sequence=0;$captureSequence=0;$phase='bootstrap'
$result=[ordered]@{status='failed';scenario='real-entry-persistence';assertions=@();launches=@();failures=@();normal_exit=$false;default_profile_runtime_tested=$false}
. (Join-Path $repo 'tests/smoke/gacui_entry_persistence_http_scenario.ps1')
if($GeneralMru) {
    . (Join-Path $repo 'tests/smoke/gacui_general_mru_http_scenario.ps1')
    $result.scenario='real-entry-general-mru'
}
if($GeneralUndo) {
    . (Join-Path $repo 'tests/smoke/gacui_general_undo_http_scenario.ps1')
    $result.scenario='real-entry-general-undo'
}
if($GeneralSaveUi) {
    . (Join-Path $repo 'tests/smoke/gacui_general_save_ui_http_scenario.ps1')
    $result.scenario='real-entry-general-save-ui'
}
try {Entry-Scenario;$result.normal_exit=$true;$result.status='passed'}
catch {
    $failureException=$_.Exception
    $result.error=$failureException.Message
    try {Entry-FailureArtifacts $failureException} catch {$result.failure_artifact_error=$_.Exception.Message}
    throw
}
finally {
    if($session) {$session.Dispose()}
    $client.Dispose();$handler.Dispose()
    $result.elapsed_ms=$watch.ElapsedMilliseconds
    $result | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
}
