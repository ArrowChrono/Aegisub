function Mru-Wait([string[]]$Names) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    $last=$null
    do {
        Check-Process
        $mru=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/mru.json')) | ConvertFrom-Json
        if($null -eq $mru.PSObject.Properties['Timecodes']) {throw 'Actual MRU store lacks its Timecodes field.'}
        $actual=@($mru.Timecodes | ForEach-Object {[IO.Path]::GetFileName([string]$_)})
        $order=$actual -join ','
        if($order -cne $last) {
            [ordered]@{phase=$phase;elapsed_ms=$deadline.ElapsedMilliseconds;expected=@($Names);actual=$actual} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'mru-adoption.jsonl') -Encoding utf8NoBOM
            $last=$order
        }
        if($order -ceq ($Names -join ',')) {return}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw ('Accepted native operation did not persist exact MRU order within five seconds: '+$order)
}
function Entry-Preferences {
    Entry-Key 'Alt+O'
    return Entry-Wait {param($tree) @($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
}
function Mru-Text([string]$Expected) {
    $field=Entry-Field 'Files'
    $texts=@(Entry-Nodes $field.window | Where-Object {$_.node.elementDocument -and $_.node.bounds.x1 -ge $field.node.bounds.x1 -and $_.node.bounds.x2 -le $field.node.bounds.x2 -and $_.node.bounds.y1 -ge $field.node.bounds.y1 -and $_.node.bounds.y2 -le $field.node.bounds.y2})
    if(@($texts | Where-Object {(Entry-NodeText $_.node) -ceq $Expected}).Count -ne 1) {throw 'MRU spinner native text differs from its independent expected value.'}
}
function Mru-Apply([int]$Limit) {
    Entry-Form 'Files' ([string]$Limit)
    Mru-Text ([string]$Limit)
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($tree) (Entry-Config).Limits.MRU -eq $Limit}
}
function Mru-ConfigBytes {return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))}
function Mru-DocumentFence {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'document.ass'))) -cne $script:mruSourceBytes) {throw 'Preferences or Timecodes operations changed the complete source ASS bytes.'}
    $tree=Entry-Tree;$window=Entry-Window $tree
    foreach($body in @('MRU document first Ω','MRU document second','MRU document third')) {
        if(@(Entry-Nodes $window | Where-Object {(Entry-NodeText $_.node) -ceq $body}).Count -lt 1) {throw 'Actual subtitle grid lost an original source event.'}
    }
    return $tree
}
function Mru-Restore([ValidateSet('Yes','No')][string]$Answer) {
    $tree=Entry-Tree;$window=Entry-Window $tree 'Preferences'
    $mainHandle=$session.ValidateEntryWindow($window.windowId)
    $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
    $owners=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Preferences' -and $_.Visible -and $_.Enabled -and $_.Owner -eq $mainHandle})
    if($owners.Count -ne 1) {throw 'Restore requires one actual enabled Preferences window owned by the current main window.'}
    $owner=$owners[0];$id=$(if($Answer -ceq 'Yes'){6}else{7})
    Entry-Click 'Restore Defaults' 'Preferences'
    $deadline=[Diagnostics.Stopwatch]::StartNew();$shell=$null
    do {
        Check-Process
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $dialogs=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Text -ceq 'Restore defaults?' -and $_.Visible -and $_.Enabled -and $_.Owner -eq $owner.Handle})
        $parents=@($tops | Where-Object {$_.Handle -eq $owner.Handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Preferences' -and $_.Visible -and !$_.Enabled -and $_.Owner -eq $mainHandle})
        if($dialogs.Count -eq 1 -and $parents.Count -eq 1) {
            $buttons=@([AttachmentShellInput]::Children($dialogs[0].Handle) | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'Button' -and $_.Visible -and $_.Enabled -and $_.Id -eq $id})
            if($buttons.Count -eq 1) {$shell=@{dialog=$dialogs[0];owner=$parents[0];button=$buttons[0]};break}
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(!$shell) {throw 'Exact owned native Restore confirmation and standard answer button did not appear within five seconds.'}
    [ordered]@{answer=$Answer;button_id=$id;process_id=$session.Process.Id;main_hwnd=$mainHandle;native=$shell;inventory=$tops;readiness_elapsed_ms=$deadline.ElapsedMilliseconds} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ('mru-restore-'+$Answer+'.json')) -Encoding utf8NoBOM
    [AttachmentShellInput]::Click($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.button.Handle,$id)
    $deadline.Restart()
    do {
        Check-Process
        if(!@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.Visible}).Count) {break}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.Visible}).Count) {throw 'Owned native Restore confirmation did not close within five seconds.'}
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1 -and @($t.SubWindows).Count -eq 1}
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false}};Discord=@{Enabled=$false};Limits=@{MRU=3};Path=@{Last=@{Subtitles=$outputPath;Timecodes=$outputPath}};Player=@{Audio=@{OSS=@{Device='mru-unported-sentinel'}}};Video=@{Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    $config | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"video/jump":["Ctrl-G"]}}')
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/preferences.ass.in'))
    $header=($template -split '\r?\n' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join [Environment]::NewLine
    $events=@('Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,MRU document first Ω','Dialogue: 0,0:00:10.00,0:00:12.00,Default,,0,0,0,,MRU document second','Dialogue: 0,0:00:20.00,0:00:22.00,Default,,0,0,0,,MRU document third')
    [IO.File]::WriteAllText((Join-Path $outputPath 'document.ass'),$header+[Environment]::NewLine+($events -join [Environment]::NewLine))
    $script:mruSourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'document.ass')))
    foreach($source in @(@('alpha',70),@('beta',90),@('gamma',110),@('delta',130))) {
        (@('# timecode format v2')+@(for($frame=0;$frame -lt 300;$frame++) {$frame*$source[1]})) | Set-Content (Join-Path $outputPath ($source[0]+'.txt')) -Encoding utf8NoBOM
    }
    $null=Entry-Start 'first'
    Entry-Picker (Join-Path $outputPath 'document.ass');$null=Entry-Body 'MRU document first Ω';Entry-Dummy
    $null=Entry-Preferences;Entry-Page 'General';Mru-Text '3';Mru-Apply 16
    $bytes=Mru-ConfigBytes
    foreach($invalid in @('-1','17','bad','2147483648')) {
        Entry-Form 'Files' $invalid;Mru-Text $invalid;Entry-Click 'Apply' 'Preferences'
        $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
        if((Mru-ConfigBytes) -cne $bytes) {throw 'Invalid MRU input changed persisted complete option bytes.'}
    }
    Entry-CaptureImage 'EntryMruInvalidOverflow' (Entry-Tree) 'Preferences'
    Entry-Evidence 'EntryMruRejectsNegativeAboveMaximumTextAndOverflow' (Entry-Tree)
    $beforeMruOnly=Entry-Config;$beforeMruOnly.Limits.PSObject.Properties.Remove('MRU');$beforeMruOnly=$beforeMruOnly | ConvertTo-Json -Depth 40 -Compress
    Mru-Apply 3
    $afterMruOnly=Entry-Config;$afterMruOnly.Limits.PSObject.Properties.Remove('MRU')
    if(($afterMruOnly | ConvertTo-Json -Depth 40 -Compress) -cne $beforeMruOnly) {throw 'MRU Apply changed persisted options outside exactly Limits/MRU.'}
    $null=Entry-ClosePreferences
    foreach($name in @('alpha','beta','gamma')) {Entry-Picker (Join-Path $outputPath ($name+'.txt')) -Timecodes}
    Mru-Wait @('gamma.txt','beta.txt','alpha.txt');$null=Entry-Recent @('gamma.txt','beta.txt','alpha.txt') -ReenterRecent
    $tree=Entry-TimecodeConsumer 1100;Entry-Evidence 'EntryMruThreeActualLoadsPreserveExactRecentOrderAndMapping' $tree -Image
    $null=Entry-Preferences;Entry-Page 'General';Mru-Apply 2;$null=Entry-ClosePreferences
    Mru-Wait @('gamma.txt','beta.txt','alpha.txt');$null=Entry-Recent @('gamma.txt','beta.txt','alpha.txt') -ReenterRecent
    Entry-Evidence 'EntryMruApplyRetainsExistingHistoryUntilNativeNewInsertion' (Entry-Tree)
    Entry-Picker (Join-Path $outputPath 'delta.txt') -Timecodes;Mru-Wait @('delta.txt','gamma.txt')
    $null=Entry-Recent @('delta.txt','gamma.txt') 'gamma.txt' -ReenterRecent;Mru-Wait @('gamma.txt','delta.txt')
    $tree=Entry-TimecodeConsumer 1100;Entry-Evidence 'EntryMruNewInsertionPrunesAndRecentRotatesWithoutDuplicates' $tree -Image
    $null=Entry-Preferences;Entry-Page 'General';$bytes=Mru-ConfigBytes
    Entry-Form 'Files' '1';$null=Entry-ClosePreferences
    if((Mru-ConfigBytes) -cne $bytes) {throw 'Cancel changed complete committed config bytes.'}
    Mru-Wait @('gamma.txt','delta.txt');Entry-Evidence 'EntryMruCancelPreservesCommittedCapacityAndCompleteConfig' (Mru-DocumentFence)
    $null=Entry-Preferences;Entry-Page 'General';Mru-Apply 0;$null=Entry-ClosePreferences
    Mru-Wait @('gamma.txt','delta.txt')
    Entry-Picker (Join-Path $outputPath 'alpha.txt') -Timecodes;Mru-Wait @()
    $tree=Entry-TimecodeConsumer 700;Entry-Evidence 'EntryMruZeroClearsHistoryOnNewAcceptedLoadWithoutDisablingTimecodes' $tree -Image
    $null=Entry-Preferences;Entry-Page 'General';$bytes=Mru-ConfigBytes;Entry-Form 'Files' '7'
    Mru-Restore 'No';Mru-Text '7'
    if((Mru-ConfigBytes) -cne $bytes) {throw 'Declined Restore changed complete persisted config.'}
    Mru-Restore 'Yes';Entry-Page 'General';Mru-Text '16'
    if((Entry-Config).Limits.MRU -ne 16 -or (Entry-Config).Player.Audio.OSS.Device -cne 'mru-unported-sentinel') {throw 'Immediate Restore did not reset MRU default while preserving an unported sentinel.'}
    Entry-CaptureImage 'EntryMruRestoredDefault' (Entry-Tree) 'Preferences'
    $null=Entry-ClosePreferences
    Entry-Evidence 'EntryMruRestoreNoRetainsPendingAndYesImmediatelyPersistsSixteen' (Mru-DocumentFence)
    $null=Entry-Preferences;Entry-Page 'General';Mru-Apply 2;$null=Entry-ClosePreferences
    foreach($name in @('beta','gamma')) {Entry-Picker (Join-Path $outputPath ($name+'.txt')) -Timecodes}
    Mru-Wait @('gamma.txt','beta.txt');$null=Entry-Recent @('gamma.txt','beta.txt') -ReenterRecent
    $null=Mru-DocumentFence;Entry-Stop
    $null=Entry-Start 'second';$null=Entry-Preferences;Entry-Page 'General';Mru-Text '2';$null=Entry-ClosePreferences
    if((Entry-Config).Limits.MRU -ne 2) {throw 'Fresh real process did not retain committed MRU limit.'}
    Entry-Picker (Join-Path $outputPath 'document.ass');$null=Entry-Body 'MRU document first Ω';Entry-Dummy
    Mru-Wait @('gamma.txt','beta.txt');$null=Entry-Recent @('gamma.txt','beta.txt') 'beta.txt' -ReenterRecent
    Mru-Wait @('beta.txt','gamma.txt');$tree=Entry-TimecodeConsumer 900
    $null=Mru-DocumentFence;Entry-Evidence 'EntryMruFreshProcessReadsLimitAndConsumesPersistedRecentMapping' $tree -Image
    Entry-Stop
    if(!(Test-Path -LiteralPath (Join-Path $outputPath 'profile/user/config.json'))) {throw 'Caller-owned isolated profile disappeared after normal closes.'}
}