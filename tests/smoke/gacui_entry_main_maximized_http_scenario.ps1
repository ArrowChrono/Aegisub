. (Join-Path $repo 'tests/smoke/gacui_preferences_uia_http_scenario.ps1')
Add-Type -TypeDefinition @"
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class MainMaximizedNative {
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X,Y; }
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left,Top,Right,Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Placement { public int Length,Flags,Show; public Point Min,Max; public Rect Normal; }
    [StructLayout(LayoutKind.Sequential)] public struct Monitor { public int Size; public Rect Bounds,Work; public int Flags; }
    public sealed class State { public bool Maximized,Minimized; public Placement Placement; public Rect Bounds,Work; }
    [DllImport("user32.dll",SetLastError=true)] static extern bool GetWindowPlacement(IntPtr window,ref Placement placement);
    [DllImport("user32.dll",SetLastError=true)] static extern bool GetWindowRect(IntPtr window,out Rect bounds);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr window);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr window,uint flags);
    [DllImport("user32.dll",SetLastError=true)] static extern bool GetMonitorInfoW(IntPtr monitor,ref Monitor info);
    [DllImport("user32.dll",SetLastError=true)] static extern bool PostMessageW(IntPtr window,uint message,UIntPtr w,IntPtr l);
    [DllImport("user32.dll",SetLastError=true)] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    public static State Read(long handle) {
        var previous=SetThreadDpiAwarenessContext(new IntPtr(-4));
        if(previous==IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        try {
        var window=new IntPtr(handle);var placement=new Placement {Length=Marshal.SizeOf<Placement>()};
        var monitor=new Monitor {Size=Marshal.SizeOf<Monitor>()};Rect bounds;
        if(!GetWindowPlacement(window,ref placement)||!GetWindowRect(window,out bounds)||!GetMonitorInfoW(MonitorFromWindow(window,2),ref monitor)) throw new Win32Exception(Marshal.GetLastWin32Error());
        return new State {Maximized=IsZoomed(window),Minimized=IsIconic(window),Placement=placement,Bounds=bounds,Work=monitor.Work};
        } finally {
            if(SetThreadDpiAwarenessContext(previous)==IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        }
    }
    public static void Change(long handle,int command) {
        if(command!=0xF030 && command!=0xF120 && command!=0xF020) throw new ArgumentOutOfRangeException(nameof(command));
        if(!PostMessageW(new IntPtr(handle),0x112,new UIntPtr((uint)command),IntPtr.Zero)) throw new Win32Exception(Marshal.GetLastWin32Error());
    }
}
"@
function MainMaximized-Read([string]$Id) {
    Check-Process
    $handle=$session.ValidateOwnedWindow($session.MainWindow.ToInt64())
    $ping=$session.PingOwnedWindow($handle)
    $state=[MainMaximizedNative]::Read($handle)
    if($session.ValidateOwnedWindow($handle) -ne $handle){throw 'Main window identity changed during native state observation.'}
    $record=[ordered]@{id=$Id;phase=$phase;process_id=$session.Process.Id;hwnd=$handle;desktop_name=[AttachmentShellInput]::DesktopName($session.OwnedDesktopHandle);ping_ms=$ping;state=$state}
    $record|ConvertTo-Json -Depth 8 -Compress|Add-Content (Join-Path $outputPath 'main-maximized-native.jsonl') -Encoding utf8NoBOM
    return $record
}
function MainMaximized-Wait([string]$Id,[bool]$Maximized,[bool]$Minimized=$false) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $record=MainMaximized-Read $Id
        if($record.state.Minimized -eq $Minimized -and ($Minimized -or $record.state.Maximized -eq $Maximized)) {
            if(!$Minimized){$null=Entry-Window (Entry-Tree)}
            return $record
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw ('Native main-window state did not match '+$Id+' within five seconds.')
}
function MainMaximized-Change([string]$Id,[ValidateSet('Maximize','Restore','Minimize')][string]$State) {
    $handle=$session.ValidateOwnedWindow($session.MainWindow.ToInt64())
    $command=switch($State){Maximize {0xF030};Restore {0xF120};Minimize {0xF020}}
    [MainMaximizedNative]::Change($handle,$command)
    return MainMaximized-Wait $Id ($State -eq 'Maximize') ($State -eq 'Minimize')
}
function MainMaximized-Config([string]$Id,[bool]$Expected) {
    $config=Entry-Config
    if($config.App.Maximized -isnot [bool] -or $config.App.Maximized -ne $Expected){throw ('Persisted App/Maximized differs at '+$Id)}
    $config|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath ($Id+'-config.json')) -Encoding utf8NoBOM
}
function MainMaximized-Stop([bool]$Expected) {
    $handle=$session.ValidateOwnedWindow($session.MainWindow.ToInt64())
    $session.CloseOwnedWindow($handle)
    $exit=$session.WaitForExit([Math]::Min(5000,($workerTimeout*1000-$watch.ElapsedMilliseconds)))
    $result.launches+= [ordered]@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0){throw 'Main-window normal native close did not exit zero.'}
    $session.Dispose();$script:session=$null;$script:base=$null
    MainMaximized-Config ($phase+'-closed') $Expected
}
function MainMaximized-NormalGeometry($Record,$Baseline=$null) {
    $b=$Record.state.Bounds;$w=$Record.state.Work
    if($b.Left -ne $w.Left+[int][Math]::Truncate((($w.Right-$w.Left)-($b.Right-$b.Left))/2) -or
       $b.Top -ne $w.Top+[int][Math]::Truncate((($w.Bottom-$w.Top)-($b.Bottom-$b.Top))/2)){throw 'Normal startup is not exactly centered in its native work area.'}
    $window=Entry-Window (Entry-Tree)
    if($window.bounds.x2-$window.bounds.x1 -ne 1280 -or $window.bounds.y2-$window.bounds.y1 -ne 800){throw 'Normal startup changed the fixed logical client size.'}
    if($Baseline) {
        foreach($field in 'Left','Top','Right','Bottom'){if($b.$field -ne $Baseline.state.Bounds.$field){throw 'A prior session position or resize leaked into normal startup geometry.'}}
    }
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Maximized=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Subtitle=@{Grid=@{'Focus Allow'=$true;'Font Size'=10};'Default Resolution'=@{Auto=$false;Width=640;Height=480};'Edit Box'=@{'Display Height'=180;'Font Size'=10}}}
    $config|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'app/options'=@('Alt-O');'subtitle/insert/after'=@('Ctrl-Shift-I');'edit/undo'=@('Ctrl-Z');'app/maximize'=@('Ctrl-Shift-F8');'app/minimize'=@('Ctrl-Shift-F9')}}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $document=Join-Path $outputPath 'main-maximized.ass'
    Copy-Item -LiteralPath (Join-Path $repo 'tests/smoke/fixtures/gacui/preferences.ass.in') -Destination $document
    $original=[Convert]::ToBase64String([IO.File]::ReadAllBytes($document))
    $null=Entry-Start 'main-normal'
    $baseline=MainMaximized-Wait 'initial-normal' $false
    MainMaximized-NormalGeometry $baseline
    Entry-Evidence 'EntryMainNormalStartupUsesFixedCenteredGeometry' (Entry-Tree)
    Entry-Key 'Ctrl+Shift+F8'
    $null=MainMaximized-Wait 'command-maximize' $true
    MainMaximized-Stop $true
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$document)
    $null=Entry-Start 'main-maximized' -Arguments $arguments -ReadyTitle 'AegisubGac | main-maximized.ass' -ExpectedAutomationModals 3
    $null=MainMaximized-Wait 'restart-maximized' $true
    Entry-Evidence 'EntryMainNativeCloseRestoresMaximizedOnSameProfileRestart' (Entry-Tree)
    Entry-Key 'Ctrl+Shift+F8'
    $restored=MainMaximized-Wait 'command-restore-before-cancel' $false
    $session.Resize(1450,900)
    $null=Entry-Wait {param($t) $t.MainWindow.bounds.x2-$t.MainWindow.bounds.x1 -ne 1280}
    $rowBody='Preserve comment, punctuation & tags'
    $tree=Entry-Body $rowBody -RequireGridRow
    $window=Entry-Window $tree
    $rows=@(Entry-Nodes $window|Where-Object {$_.node.elementText -ceq $rowBody -and @($_.ancestors|Where-Object control -CEQ 'ListView').Count -eq 1})
    if($rows.Count -ne 1){throw 'The second source row must have one actual visible grid label before its grid-only shortcut.'}
    $target=$rows[0];$bounds=$target.node.bounds;$handle=$session.ValidateEntryWindow($window.windowId)
    $nativeClientBounds=$session.OwnedClientBounds($handle);$dpi=$session.OwnedWindowDpi($handle)
    foreach($clip in @($window)+@($target.ancestors)) {
        if(!(Entry-Visible $target.node $clip)){throw 'The grid shortcut target is clipped by its actual window or an ancestor.'}
    }
    if($dpi -le 0 -or $bounds.x1*$dpi -lt $nativeClientBounds.Left*96 -or $bounds.y1*$dpi -lt $nativeClientBounds.Top*96 -or
       $bounds.x2*$dpi -gt $nativeClientBounds.Right*96 -or $bounds.y2*$dpi -gt $nativeClientBounds.Bottom*96){throw 'The grid shortcut target is not fully contained in its actual native client.'}
    $proof=[ordered]@{process_id=$session.Process.Id;window_id=$window.windowId;hwnd=$handle;expected_body=$rowBody;target=$bounds;ancestors=@($target.ancestors|ForEach-Object bounds);dpi=$dpi;native_client=$nativeClientBounds;selection_confirmed=$false;focus_observed=$false}
    $proof|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'grid-shortcut-input-target.json') -Encoding utf8NoBOM
    Entry-ClickTarget $target
    $null=Entry-Wait {
        param($t)
        $main=Entry-Window $t
        $body=@(Entry-Nodes $main|Where-Object {$_.node.elementDocument -and @($_.ancestors|Where-Object control -CEQ 'DocumentViewer').Count -eq 1 -and (Entry-BodyText $_.node) -ceq $rowBody})
        return $body.Count -eq 1
    }
    $proof.selection_confirmed=$true
    $proof|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'grid-shortcut-input-target.json') -Encoding utf8NoBOM
    Entry-Key 'Ctrl+Shift+I'
    $null=Entry-Wait {param($t) $t.MainWindow.title -ceq 'AegisubGac | main-maximized.ass *'}
    $session.CloseOwnedWindow($restored.hwnd)
    $message="Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    $promptFailure=$null;$cleanupFailure=$null
    try {
        $null=Entry-NativePrompt -BeforeState $restored -Title 'Unsaved subtitle changes' -ExpectedMessage $message -Artifact 'main-close-cancel' -Choices @(6,7,2) -Choice 2
        $null=Stop-IsolatedDesktopUia
    } catch {
        $promptFailure=$_
        $result['native_prompt_failure']=@{message=$_.Exception.Message;script_stack=$_.ScriptStackTrace}
    } finally {
        if($script:isolatedUiaClient) {
            try {$null=Stop-IsolatedDesktopUia -Abort} catch {
                $cleanupFailure=$_
                $result['native_prompt_cleanup_failure']=@{message=$_.Exception.Message;script_stack=$_.ScriptStackTrace}
            }
        }
    }
    if($promptFailure){throw $promptFailure}
    if($cleanupFailure){throw $cleanupFailure}
    $null=MainMaximized-Wait 'cancel-retains-normal-owner' $false
    Entry-Key 'Alt+O'
    $null=Entry-WaitPreferences
    Entry-Key 'Ctrl+Shift+F8' 'Preferences'
    Entry-Key 'Ctrl+Shift+F9' 'Preferences'
    $null=MainMaximized-Wait 'modal-keeps-main-restored' $false
    $null=Entry-WaitPreferences
    Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '11';Entry-Click 'Apply' 'Preferences'
    $null=Entry-ClosePreferences
    MainMaximized-Config 'cancel-followed-by-preferences-flush' $true
    if((Entry-Config).Subtitle.Grid.'Font Size' -ne 11){throw 'Preferences Apply did not actually persist its independently changed grid font size.'}
    if((Entry-Config).Subtitle.'Edit Box'.'Font Size' -ne 10){throw 'Changing the grid font size unexpectedly modified the edit-box font size.'}
    if((Entry-Window (Entry-Tree)).title -cne 'AegisubGac | main-maximized.ass *'){throw 'Cancelled close or Preferences lost the dirty document.'}
    Entry-Evidence 'EntryMainCancelledCloseDoesNotCommitStateEvenOnPreferencesFlush' (Entry-Tree)
    Entry-Key 'Ctrl+Z'
    $null=Entry-Wait {param($t) $t.MainWindow.title -ceq 'AegisubGac | main-maximized.ass'}
    MainMaximized-Stop $false
    $null=Entry-Start 'main-restored'
    $normal=MainMaximized-Wait 'restart-restored' $false
    MainMaximized-NormalGeometry $normal $baseline
    Entry-Evidence 'EntryMainRestoredCloseClearsMaximizedWithoutPersistingGeometry' (Entry-Tree)
    $null=MainMaximized-Change 'maximize-before-minimize' Maximize
    Entry-Key 'Ctrl+Shift+F9'
    $null=MainMaximized-Wait 'command-minimize-from-maximized' $false $true
    MainMaximized-Stop $true
    $null=Entry-Start 'main-minimized-maximized'
    $null=MainMaximized-Wait 'restart-from-minimized-maximized' $true
    Entry-Evidence 'EntryMainMinimizedCloseRetainsLastMaximizedState' (Entry-Tree)
    $null=MainMaximized-Change 'restore-before-minimize' Restore
    $null=MainMaximized-Change 'restored-then-minimized' Minimize
    MainMaximized-Stop $false
    $null=Entry-Start 'main-minimized-restored'
    $normal=MainMaximized-Wait 'restart-from-minimized-restored' $false
    MainMaximized-NormalGeometry $normal $baseline
    Entry-Evidence 'EntryMainMinimizedCloseRetainsLastRestoredState' (Entry-Tree)
    MainMaximized-Stop $false
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($document)) -cne $original){throw 'Cancelled native close or geometry changes modified the source subtitle bytes.'}
    $result.assertions+='EntryMainFiveNativeLifetimesPreserveSourceAndExitNormally'
}