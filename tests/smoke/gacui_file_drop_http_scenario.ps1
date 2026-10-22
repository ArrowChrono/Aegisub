$script:fileDropCases=@(
    'EntryFileDropSingleStartupRetainsCompleteRichAssBaseline',
    'EntryFileDropBatchCancelPrecedesDirtyAndRetainsOrderedDuplicatePaths',
    'EntryFileDropSelectedDirtyCancelAndBusyDropRetainCompleteOwner',
    'EntryFileDropSingleAndSelectedBatchAdoptOnlyChosenCompleteAss',
    'EntryFileDropDefaultZeroAndUnfilteredInvalidChoicesUseOrdinaryErrors',
    'EntryFileDropTxtCancelBusyAndAcceptShareOwnedImportSettings',
    'EntryFileDropMicrodvdCancelAndAcceptUseExactFrameBoundaries',
    'EntryFileDropConversionSaveRecentAndSourceBackupsCompose',
    'EntryFileDropSameProfileRestartAndTwoNormalExitsRetainSavedContent'
)
function Assert-FileDropReport($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-file-drop' -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
        $Report.assertions -isnot [array] -or ($Report.assertions -join "`n") -cne ($fileDropCases -join "`n") -or
        $Report.failures -isnot [array] -or $Report.failures.Count -or $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -gt 600000){throw 'File drop exact cases, typed normal exit, failures or total deadline differ.'}
    if($Report.launches -isnot [array] -or $Report.launches.Count -ne 2 -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2){throw 'File drop requires two distinct normal process lifetimes.'}
    for($i=0;$i -lt 2;$i++) {
        $launch=$Report.launches[$i]
        if($launch.phase -cne @('file-drop-first','file-drop-restart')[$i] -or $launch.process_id -isnot [long] -or $launch.process_id -le 0 -or
            $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'File drop phase, PID or normal exit code differs.'}
        $spawn=Get-Content (Join-Path $Directory ('spawn-'+$launch.phase+'.json')) -Raw|ConvertFrom-Json
        $native=Get-Content (Join-Path $Directory ('startup-'+$launch.phase+'-native.json')) -Raw|ConvertFrom-Json
        if($spawn.process_id -ne $launch.process_id -or $native.process_id -ne $launch.process_id -or $spawn.arguments.Count -ne 5 -or
            $spawn.arguments[-1] -cne $Report.startup_inputs[$i].operand -or $native.owner.ProcessId -ne $launch.process_id -or
            !$native.owner.Visible -or !$native.owner.Enabled -or $native.owner.Handle -le 0 -or $native.modals.Count -ne 3){throw 'File drop positional startup was not bound to the actual complete owned native lifetime.'}
    }
    $ids=@('batch-cancel','batch-dirty-cancel','picker-busy','single-ass','batch-ass','default-zero','missing-choice','unsupported-choice','txt-cancel','txt-busy','txt-accept','fps-cancel','fps-accept')
    if($Report.drop_inputs -isnot [array] -or ($Report.drop_inputs.id -join ',') -cne ($ids -join ',')){throw 'File drop native input inventory differs.'}
    foreach($drop in $Report.drop_inputs) {
        foreach($flag in 'posted','ownership_transferred','accept_files','unicode','double_nul'){if($drop.$flag -isnot [bool] -or !$drop.$flag){throw ('File drop receipt requires typed true '+$flag)}}
        if($drop.process_id -isnot [long] -or $drop.process_id -ne $Report.launches[0].process_id -or $drop.hwnd -isnot [long] -or $drop.hwnd -le 0 -or
            $drop.message -isnot [long] -or $drop.message -ne 0x233 -or $drop.paths -isnot [array] -or !$drop.paths.Count -or
            $drop.before_controls -isnot [long] -or $drop.after_controls -isnot [long] -or $drop.after_controls -le $drop.before_controls -or
            !(Test-Path -LiteralPath (Join-Path $Directory ($drop.id+'-drop-receipt.json')))){throw 'Native drop receipt lacks owned identities, paths, fresh Controls or source artifact.'}
    }
    $pickerIds=@('batch-cancel','batch-dirty-cancel','batch-ass','default-zero','missing-choice','unsupported-choice')
    if($Report.drop_pickers -isnot [array] -or ($Report.drop_pickers.id -join ',') -cne ($pickerIds -join ',')){throw 'File drop exact batch picker inventory differs.'}
    for($i=0;$i -lt $Report.drop_pickers.Count;$i++) {
        $picker=$Report.drop_pickers[$i];$matchingInputs=@($Report.drop_inputs|Where-Object id -ceq $picker.id)
        $expectedLabels=Drop-ExpectedLabels $picker.id
        if($picker.process_id -ne $Report.launches[0].process_id -or $picker.title -cne 'Open subtitle file' -or
            $picker.message -cne 'Select one subtitle file to open. Other files will not be opened.' -or
            $picker.geometry_ready -isnot [bool] -or !$picker.geometry_ready -or $picker.loading -isnot [bool] -or $picker.loading -or
            $picker.paths.Count -ne 4 -or $picker.paths[0] -cne $picker.paths[3] -or $matchingInputs.Count -ne 1 -or
            ($picker.paths -join "`n") -cne ($matchingInputs[0].paths -join "`n") -or $picker.action -cne @('cancel','select','select','default','select','select')[$i] -or
            ($picker.rows.text -join "`n") -cne ($expectedLabels -join "`n") -or
            $picker.actual_target_verified -isnot [bool] -or !$picker.actual_target_verified){throw 'File drop picker lost exact title/message, duplicate order, native input path identity or choice evidence.'}
        if($i -eq 0){if($null -ne $picker.requested_index){throw 'Cancelled drop picker must not record an accepted index.'}}
        elseif($picker.requested_index -isnot [long] -or $picker.requested_index -ne @(0,2,2,0,1,1)[$i]){throw 'File drop picker requested index differs from its exact independent sequence.'}
    }
    if($Report.source_receipts.Count -ne 5 -or @($Report.source_receipts|Where-Object {$_.bytes_preserved -isnot [bool] -or !$_.bytes_preserved}).Count){throw 'File drop source preservation differs.'}
    Assert-FileDropBackupEvidence $Report.backup_evidence
    $uia=$Report.uia_client
    foreach($field in 'normal_exit','aborted','timed_out','output_drained'){if($uia.$field -isnot [bool]){throw 'File drop UIA completion must be typed.'}}
    if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -isnot [long] -or $uia.exit_code -ne 0 -or
        $uia.requests -isnot [long] -or $uia.requests -ne 4){throw 'File drop requires exactly four normal dirty/error-prompt UIA requests.'}
    if($Report.text_settings_persisted -isnot [bool] -or !$Report.text_settings_persisted){throw 'File drop accepted TXT settings did not persist across normal exit and restart.'}
}
function Assert-FileDropBackupEvidence($Evidence) {
    if($Evidence -isnot [array] -or ($Evidence.id -join ',') -cne 'chosen-ass,owner-ass,txt,microdvd'){throw 'File drop requires its exact four ordered ordinary backup policy checks.'}
    for($i=0;$i -lt $Evidence.Count;$i++) {
        $entry=$Evidence[$i];$expected=$i -lt 2
        foreach($field in 'expected_created','created','source_preserved'){if($entry.$field -isnot [bool]){throw ('Backup policy receipt lacks typed '+$field)}}
        if($entry.expected_created -ne $expected -or $entry.created -ne $expected -or !$entry.source_preserved){throw 'Backup result differs from the source writer eligibility policy or changed its source.'}
        if($expected) {
            if($entry.bytes_match -isnot [bool] -or !$entry.bytes_match){throw 'Eligible ASS backup lacks exact original-byte evidence.'}
        } elseif($null -eq $entry.PSObject.Properties['bytes_match'] -or $null -ne $entry.bytes_match -or
            $entry.before_created -isnot [bool] -or $entry.before_created){throw 'Ineligible TXT/MicroDVD backup requires before/after absence and explicit null byte comparison.'}
    }
}
function Drop-NativeHelper {
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
public static class FileDropNativeInput {
    [DllImport("kernel32.dll",SetLastError=true)] static extern IntPtr GlobalAlloc(uint flags,UIntPtr bytes);
    [DllImport("kernel32.dll",SetLastError=true)] static extern IntPtr GlobalLock(IntPtr memory);
    [DllImport("kernel32.dll",SetLastError=true)] static extern bool GlobalUnlock(IntPtr memory);
    [DllImport("kernel32.dll",SetLastError=true)] static extern IntPtr GlobalFree(IntPtr memory);
    [DllImport("user32.dll",SetLastError=true)] static extern bool PostMessageW(IntPtr window,uint message,IntPtr wParam,IntPtr lParam);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out uint process);
    [DllImport("user32.dll",EntryPoint="GetWindowLongW")] static extern int GetWindowLong(IntPtr window,int index);
    public sealed class Receipt {
        public long process_id,hwnd,message=0x233,extended_style,path_count;
        public bool posted,ownership_transferred,accept_files,unicode=true,double_nul=true;
    }
    public static Receipt Post(uint process,long window,string[] paths) {
        uint actual;
        var hwnd=new IntPtr(window);
        if(GetWindowThreadProcessId(hwnd,out actual)==0 || actual!=process) throw new InvalidOperationException("Drop HWND is not owned by the selected process");
        int style=GetWindowLong(hwnd,-20);
        if((style&0x10)==0) throw new InvalidOperationException("Actual workspace lacks WS_EX_ACCEPTFILES");
        if(paths==null || paths.Length==0) throw new ArgumentException("Drop requires owned paths");
        foreach(var path in paths) if(String.IsNullOrEmpty(path) || path.IndexOf('\0')>=0 || !System.IO.Path.IsPathFullyQualified(path)) throw new ArgumentException("Drop path must be an absolute lexical path without NUL");
        byte[] names=Encoding.Unicode.GetBytes(String.Join("\0",paths)+"\0\0");
        var memory=GlobalAlloc(0x42,new UIntPtr(checked((uint)(20+names.Length))));
        if(memory==IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        bool transferred=false;
        try {
            var pointer=GlobalLock(memory);
            if(pointer==IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
            try {
                Marshal.WriteInt32(pointer,0,20);
                Marshal.WriteInt32(pointer,4,0);Marshal.WriteInt32(pointer,8,0);
                Marshal.WriteInt32(pointer,12,0);Marshal.WriteInt32(pointer,16,1);
                Marshal.Copy(names,0,IntPtr.Add(pointer,20),names.Length);
            } finally {GlobalUnlock(memory);}
            if(!PostMessageW(hwnd,0x233,memory,IntPtr.Zero)) throw new Win32Exception(Marshal.GetLastWin32Error());
            transferred=true;
            return new Receipt {process_id=process,hwnd=window,extended_style=style,path_count=paths.Length,posted=true,ownership_transferred=true,accept_files=true};
        } finally {
            if(!transferred && GlobalFree(memory)!=IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error());
        }
    }
}
'@
}
function Drop-Post([string]$Id,[string[]]$Paths) {
    Check-Process
    $before=Entry-Tree;$main=Entry-Window $before;$handle=$session.ValidateEntryWindow($main.windowId);$beforeSequence=[long]$sequence
    $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.Handle -eq $handle -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Class -ceq 'VczhWindow'})
    if($native.Count -ne 1){throw 'Native drop target is not the same visible isolated-desktop workspace.'}
    $receipt=[FileDropNativeInput]::Post([uint32]$session.Process.Id,$handle,$Paths)
    $record=[ordered]@{id=$Id;process_id=$receipt.process_id;hwnd=$receipt.hwnd;message=$receipt.message;extended_style=$receipt.extended_style;
        posted=$receipt.posted;ownership_transferred=$receipt.ownership_transferred;accept_files=$receipt.accept_files;unicode=$receipt.unicode;double_nul=$receipt.double_nul;
        paths=@($Paths);before_controls=$beforeSequence;after_controls=$null;window_id=$main.windowId;before_native=$native[0]}
    $record|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-drop-receipt.json')) -Encoding utf8NoBOM
    $before|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-drop-before-controls.json')) -Encoding utf8NoBOM
    $result.drop_inputs+=$record
}
function Drop-CompleteReceipts($Tree) {
    foreach($record in @($result.drop_inputs|Where-Object {$null -eq $_.after_controls})) {
        if($Tree.MainWindow.windowId -cne $record.window_id -or $session.ValidateEntryWindow($Tree.MainWindow.windowId) -ne $record.hwnd){throw 'Eventual drop Controls changed the actual workspace identity.'}
        $record.after_controls=[long]$sequence
        $record|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($record.id+'-drop-receipt.json')) -Encoding utf8NoBOM
        $Tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($record.id+'-drop-after-controls.json')) -Encoding utf8NoBOM
    }
}
function Drop-Case([int]$Index,$Tree,[switch]$Image) {
    Drop-CompleteReceipts $Tree
    Entry-Evidence $fileDropCases[$Index] $Tree -Image:$Image
}
function Drop-ExpectedLabels([string]$Id) {
    if($Id -cnotin @('batch-cancel','batch-dirty-cancel','batch-ass','default-zero','missing-choice','unsupported-choice')){throw 'Drop label oracle requires one exact batch identity.'}
    if($Id -ceq 'missing-choice'){return @('chosen.ass','missing.ass','owner.ass','chosen.ass')}
    return @('chosen.ass','unsupported.zzz','owner.ass','chosen.ass')
}
function Drop-View($Window,$NativeBounds,[string[]]$Labels) {
    $items=@(Entry-Nodes $Window|Where-Object {$_.node.elementText -and @($_.ancestors|Where-Object control -match 'TextList').Count}|Sort-Object {$_.node.bounds.y1})
    if($items.Count -ne $Labels.Count -or (@($items|ForEach-Object {Entry-NodeText $_.node}) -join "`n") -cne ($Labels -join "`n")){return $null}
    $targets=@();$listOwner=$null;$bottom=$null
    foreach($item in $items) {
        $lists=@($item.ancestors|Where-Object control -match 'TextList');$background=@($item.ancestors|Where-Object control -ceq 'ListItemBackground')
        if($lists.Count -ne 1 -or $background.Count -ne 1){return $null}
        if($listOwner -and ![object]::ReferenceEquals($listOwner,$lists[0])){return $null};$listOwner=$lists[0]
        $index=[Array]::IndexOf($item.ancestors,$background[0]);if($index -lt 2){return $null}
        $allocation=$background[0].bounds
        if($null -ne $bottom -and $allocation.y1 -ne $bottom){return $null};$bottom=$allocation.y2
        $clip=[pscustomobject]@{x1=$Window.bounds.x1;y1=$Window.bounds.y1;x2=$Window.bounds.x2;y2=$Window.bounds.y2}
        foreach($bounds in @($NativeBounds)+@($item.ancestors[0..($index-2)]|ForEach-Object bounds)) {
            if(!$bounds -or $bounds.x2 -le $bounds.x1 -or $bounds.y2 -le $bounds.y1){return $null}
            $clip.x1=[Math]::Max($clip.x1,$bounds.x1);$clip.y1=[Math]::Max($clip.y1,$bounds.y1)
            $clip.x2=[Math]::Min($clip.x2,$bounds.x2);$clip.y2=[Math]::Min($clip.y2,$bounds.y2)
        }
        if($allocation.y2 -le $allocation.y1 -or $allocation.y1 -lt $clip.y1 -or $allocation.y2 -gt $clip.y2){return $null}
        foreach($bounds in @($allocation,$Window.bounds,$NativeBounds)+@($item.ancestors|ForEach-Object bounds)) {
            if(!(Entry-Visible $item.node ([pscustomobject]@{bounds=$bounds}))){return $null}
        }
        $input=[pscustomobject]@{x1=[Math]::Max($allocation.x1,$clip.x1);y1=$allocation.y1;x2=[Math]::Min($allocation.x2,$clip.x2);y2=$allocation.y2}
        if($input.x2 -le $input.x1){return $null}
        $targets+=[pscustomobject]@{node=[pscustomobject]@{bounds=$input};window=$Window;ancestors=@($item.ancestors[0..($index-2)]);text=(Entry-NodeText $item.node);allocation=$allocation;viewport=$clip;text_bounds=$item.node.bounds}
    }
    foreach($caption in @('Select one subtitle file to open. Other files will not be opened.','OK','Cancel')) {
        $target=Entry-Caption $Window $caption
        foreach($bounds in @($Window.bounds,$NativeBounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$bounds}))){return $null}}
    }
    return [pscustomobject]@{targets=$targets}
}
function Drop-Picker([string]$Id,[string[]]$Paths,$Before,[string[]]$Order) {
    $labels=Drop-ExpectedLabels $Id
    if($labels.Count -ne $Paths.Count){throw 'Drop compact-label oracle lost its full input-path cardinality.'}
    $tree=Entry-Wait {
        param($t)
        $windows=@($t.SubWindows|Where-Object title -ceq 'Open subtitle file')
        if($windows.Count -gt 1){throw 'Drop exposed multiple batch pickers.'};if(!$windows.Count -or !$windows[0].composition){return $false}
        $ownerHandle=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $dialogs=@($tops|Where-Object {$_.Text -ceq 'Open subtitle file' -and $_.Class -ceq 'VczhWindow' -and $_.Owner -eq $ownerHandle -and $_.Enabled})
        $owners=@($tops|Where-Object {$_.Handle -eq $ownerHandle -and !$_.Enabled})
        if($dialogs.Count -ne 1 -or $owners.Count -ne 1){throw 'Drop picker is not the actual owned enabled modal over its disabled workspace.'}
        $dialogHandle=$session.ValidateOwnedWindow($dialogs[0].Handle);$clientBounds=$session.OwnedClientBounds($dialogHandle);$dpi=$session.OwnedWindowDpi($dialogHandle)
        $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
        return $null -ne (Drop-View $windows[0] $nativeBounds $labels)
    }
    $window=Entry-Window $tree 'Open subtitle file';$ownerHandle=$session.ValidateEntryWindow($tree.MainWindow.windowId)
    $dialogs=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Text -ceq 'Open subtitle file' -and $_.Owner -eq $ownerHandle -and $_.Visible -and $_.Enabled})
    if($dialogs.Count -ne 1){throw 'Ready drop picker changed its native identity.'}
    $clientBounds=$session.OwnedClientBounds($dialogs[0].Handle);$dpi=$session.OwnedWindowDpi($dialogs[0].Handle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$clientBounds.Right*96/$dpi);y2=[long][Math]::Truncate([long]$clientBounds.Bottom*96/$dpi)}
    $view=Drop-View $window $nativeBounds $labels;if(!$view){throw 'Drop picker compact labels or layout regressed before input publication.'}
    $pending=Grid-Observe ($Id+'-picker-pending');Drop-PreservePending $pending $Before
    if($pending.state.document.loading -or ($pending.state.grid.subtitle_recent.path -join "`n") -cne ($Order -join "`n")){throw 'Batch selection must precede worker, dirty decision and MRU mutation.'}
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-picker-controls.json')) -Encoding utf8NoBOM
    $record=@{id=$Id;process_id=$session.Process.Id;window_id=$window.windowId;hwnd=[long]$dialogs[0].Handle;owner=[long]$ownerHandle;title='Open subtitle file';message='Select one subtitle file to open. Other files will not be opened.';
        paths=@($Paths);geometry_ready=$true;loading=[bool]$pending.state.document.loading;rows=@($view.targets|Select-Object text,allocation,viewport,text_bounds);native_client=$nativeBounds;
        action='pending';requested_index=$null;actual_target_verified=$false}
    $record|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-picker-geometry.json')) -Encoding utf8NoBOM
    $result.drop_pickers+=$record;Drop-CompleteReceipts $tree;Entry-CaptureImage ($Id+'-picker') $tree -Title 'Open subtitle file'
    return [pscustomobject]@{id=$Id;window=$window;targets=$view.targets;pending=$pending;receipt=$record}
}
function Drop-Choose($Dialog,[int]$Index=-1,[switch]$Cancel) {
    $Dialog.receipt.action=if($Cancel){'cancel'}elseif($Index -ge 0){'select'}else{'default'}
    $Dialog.receipt.requested_index=if($Cancel){$null}elseif($Index -ge 0){[long]$Index}else{[long]0}
    if($Index -ge $Dialog.targets.Count){throw 'Drop choice index is absent.'}
    if(!$Cancel -and $Index -ge 0){Entry-ClickTarget $Dialog.targets[$Index]}
    $Dialog.receipt.actual_target_verified=$true
    $Dialog.receipt|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Dialog.id+'-picker-geometry.json')) -Encoding utf8NoBOM
    Entry-Click $(if($Cancel){'Cancel'}else{'OK'}) 'Open subtitle file'
}
function Drop-PreservePending($After,$Before) {
    if(($After.state.document|Select-Object * -ExcludeProperty loading|ConvertTo-Json -Depth 8 -Compress) -cne
        ($Before.state.document|Select-Object * -ExcludeProperty loading|ConvertTo-Json -Depth 8 -Compress) -or
        ($After.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($Before.state.ass|ConvertTo-Json -Depth 12 -Compress)) {throw 'Pending drop changed complete source, owner identity, draft, selection, bookmark or history.'}
    foreach($field in 'body','start','end','actor','style'){if($After.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text){throw 'Pending drop changed an actual editor field.'}}
}
function Drop-BackupBefore([string]$Path,[string]$Bytes) {
    $backup=Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($Path)+'.ORIGINAL'+[IO.Path]::GetExtension($Path))
    if(Test-Path -LiteralPath $backup){throw 'Ineligible source already has an unexpected ORIGINAL backup before intake.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Path)) -cne $Bytes){throw 'Source bytes changed before its backup-policy baseline.'}
    return [pscustomobject]@{path=$Path;backup=$backup;created=$false;source_bytes=$Bytes}
}
function Drop-Backup([string]$Id,[string]$Path,[string]$Bytes,[switch]$NoCopy,$Before=$null) {
    $backup=Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($Path)+'.ORIGINAL'+[IO.Path]::GetExtension($Path))
    $created=Test-Path -LiteralPath $backup
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Path)) -cne $Bytes){throw 'Backup policy changed the original source bytes.'}
    if($NoCopy) {
        if(!$Before -or $Before.path -cne $Path -or $Before.backup -cne $backup -or $Before.created -isnot [bool] -or $Before.created -or
            $Before.source_bytes -cne $Bytes -or $created){throw 'Ineligible dropped source must preserve its bytes without an ORIGINAL copy before or after intake.'}
    } elseif(!$created -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($backup)) -cne $Bytes){throw 'Eligible dropped source did not preserve exact original bytes in its backup.'}
    $result.backup_evidence+=[pscustomobject]@{id=$Id;source=[IO.Path]::GetFileName($Path);backup=[IO.Path]::GetFileName($backup);
        expected_created=(!$NoCopy);created=[bool]$created;before_created=$(if($NoCopy){$Before.created}else{$null});source_preserved=$true;bytes_match=$(if($NoCopy){$null}else{$true})}
}
function Drop-Retained([string]$Id,$Before,[string[]]$Order) {
    $kept=Recent-WaitAdopt $Id $Before.state.document.path $Order;Recent-Preserve $kept $Before;Recent-Store $kept $Order -Disk;Recent-NoPicker
    if(@((Entry-Tree).SubWindows|Where-Object {$_.title -cin @('Open subtitle file','Text import options','FPS')}).Count){throw 'Cancelled or failed drop retained an intake modal.'}
    Drop-CompleteReceipts $kept.tree
    return $kept
}
function Drop-WaitReady([string]$Id,[string]$Path,[string[]]$Order,[string]$Body,[int]$Mode) {
    $null=Recent-WaitAdopt ($Id+'-owner') $Path $Order -Clean
    return Grid-Wait $Id {
        param($s)
        if($s.document.path -cne $Path -or $s.document.modified -or $s.document.draft -or $s.document.can_undo -or $s.document.can_redo -or
            $s.document.active_row -ne 0 -or ($s.document.selected_rows -join ',') -cne '0' -or $s.grid.time_mode -ne $Mode -or
            $s.grid.fields.body.text -cne $Body -or ($s.grid.subtitle_recent.path -join "`n") -cne ($Order -join "`n")){return $false}
        foreach($field in 'body','start','end','actor','style'){if(!$s.grid.fields.$field.enabled){return $false}}
        $nativeBodies=@(Entry-Nodes (Entry-Window (Entry-Tree))|Where-Object {$_.node.elementDocument -and
            @($_.ancestors|Where-Object control -ceq 'MultilineTextBox').Count -and (Entry-NodeText $_.node) -ceq $Body})
        return $nativeBodies.Count -eq 1
    }
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.drop_inputs=@();$result.drop_pickers=@();$result.startup_inputs=@();$result.source_receipts=@();$result.backup_evidence=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    Drop-NativeHelper
    $configuration=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $configuration.App.Language='en_US';$configuration.App.'First Start'=$false;$configuration.App.Auto.Save=$false;$configuration.App.Auto.'Save on Every Change'=$false;$configuration.App.Auto.Backup=$true;$configuration.App.Auto.'Load Linked Files'=0
    $configuration.Discord.Enabled=$false;$configuration.Limits.MRU=10;$configuration.Audio.Auto.Commit=$false;$configuration.Subtitle.'Default Resolution'.Auto=$false;$configuration.Subtitle.'Default Resolution'.Width=640;$configuration.Subtitle.'Default Resolution'.Height=480
    $configuration.Subtitle.Grid.'Show Folding Column'=$true;$configuration.Subtitle.Grid.'Hide Overrides'=0;$configuration.Subtitle.Grid.'Focus Allow'=$true;$configuration.Subtitle.'Edit Box'.'Display Height'=180
    $configuration.'Subtitle Format'.MicroDVD=@{'Default Style Catalog'=''};$configuration.Tool.Import.Text.'Actor Separator'=':';$configuration.Tool.Import.Text.'Comment Starter'='#';$configuration.Tool.Import.Text.'Include Blank'=$false
    $configuration|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'subtitle/save/as'=@('Ctrl-Shift-S')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $ownerFixture=Recent-Fixture (Join-Path $outputPath 'owner.ass') 'drop owner';$otherFixture=Recent-Fixture (Join-Path $outputPath 'chosen.ass') 'drop chosen'
    $textFixture=Txt-Fixture;$microFixture=Micro-Fixture;$unsupported=Join-Path $outputPath 'unsupported.zzz';[IO.File]::WriteAllText($unsupported,'not a supported subtitle format')
    $missing=Join-Path $outputPath 'missing.ass';$savedPath=Join-Path $outputPath 'drop-converted.ass'
    $sources=@(foreach($path in @($ownerFixture.path,$otherFixture.path,$textFixture.path,$microFixture.path,$unsupported)){[pscustomobject]@{path=$path;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path))}})
    $batch=@($otherFixture.path,$unsupported,$ownerFixture.path,$otherFixture.path)
    [ordered]@{scenario_deadline_seconds=600;supervisor_deadline_seconds=610;ctest_deadline_seconds=625;maximum_run_attempts=1;task_attempt_budget=3;
        transport='PostMessage WM_DROPFILES with transferred GMEM_MOVEABLE Unicode DROPFILES';batch=$batch;default_index=0;txt=$textFixture.primary;microdvd=$microFixture.pal;microdvd_raw=$microFixture.pal_raw;
        backup_policy=@(@{id='chosen-ass';expected_created=$true},@{id='owner-ass';expected_created=$true},@{id='txt';expected_created=$false},@{id='microdvd';expected_created=$false})}|
        ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'file-drop-literal-oracle.json') -Encoding utf8NoBOM
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$ownerFixture.path)
    $result.startup_inputs+=@{phase='file-drop-first';operand=$ownerFixture.path}
    $null=Entry-Start 'file-drop-first' -Arguments $arguments -ReadyTitle ('AegisubGac | '+[IO.Path]::GetFileName($ownerFixture.path)) -ExpectedAutomationModals 3
    $session.Resize(1920,1000);$null=Entry-Wait {param($t) $b=$t.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $order=@($ownerFixture.path);$initial=Drop-WaitReady 'drop-initial' $ownerFixture.path $order ($ownerFixture.events[0].Split(',',10)[9]) 0;$script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};Recent-Content $initial $ownerFixture -Clean
    Drop-Case 0 $initial.tree -Image
    $null=Structural-Select $initial @(1,2);Selection-Menu 'grid/selection/anchor';Entry-TypeTarget (Grid-Field (Grid-Wait 'drop-pinned') 'body') 'drop retained café Ω😀'
    $dirty=Grid-Wait 'drop-dirty' {param($s) $s.document.modified};Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50'
    $pending=Grid-Wait 'drop-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'};$configBefore=Visual-ConfigBytes
    Drop-Post 'batch-cancel' $batch;$dialog=Drop-Picker 'batch-cancel' $batch $pending $order;Drop-Choose $dialog -Cancel;$kept=Drop-Retained 'drop-cancel-retained' $pending $order
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Batch picker cancel changed persisted configuration.'}
    Drop-Case 1 $kept.tree -Image
    Drop-Post 'batch-dirty-cancel' $batch;$dialog=Drop-Picker 'batch-dirty-cancel' $batch $pending $order
    Drop-Post 'picker-busy' @($otherFixture.path)
    $busy=Grid-Observe 'drop-picker-busy';Drop-PreservePending $busy $pending
    if(@((Entry-Tree).SubWindows|Where-Object title -ceq 'Open subtitle file').Count -ne 1 -or $busy.state.document.loading){throw 'Busy drop replaced or duplicated the owned batch picker.'}
    Drop-Choose $dialog 2;Recent-Decision $pending 2 'drop-dirty-cancel';$kept=Drop-Retained 'drop-dirty-cancel-retained' $pending $order
    Drop-Case 2 $kept.tree -Image
    Drop-Post 'single-ass' @($otherFixture.path);Recent-Decision $pending 7 'drop-single-discard';$order=@($otherFixture.path)+$order
    $single=Drop-WaitReady 'drop-single-adopted' $otherFixture.path $order ($otherFixture.events[0].Split(',',10)[9]) 0;Recent-Content $single $otherFixture -Clean
    Drop-Post 'batch-ass' $batch;$dialog=Drop-Picker 'batch-ass' $batch $single $order;Drop-Choose $dialog 2;$order=@($ownerFixture.path,$otherFixture.path)
    $adopted=Drop-WaitReady 'drop-batch-adopted' $ownerFixture.path $order ($ownerFixture.events[0].Split(',',10)[9]) 0;Recent-Content $adopted $ownerFixture -Clean
    Drop-Backup 'chosen-ass' $otherFixture.path $sources[1].bytes;Drop-Backup 'owner-ass' $ownerFixture.path $sources[0].bytes
    Drop-Case 3 $adopted.tree -Image
    Drop-Post 'default-zero' $batch;$dialog=Drop-Picker 'default-zero' $batch $adopted $order;Drop-Choose $dialog
    $order=@($otherFixture.path,$ownerFixture.path);$adopted=Drop-WaitReady 'drop-default-adopted' $otherFixture.path $order ($otherFixture.events[0].Split(',',10)[9]) 0;Recent-Content $adopted $otherFixture -Clean
    $missingBatch=@($otherFixture.path,$missing,$ownerFixture.path,$otherFixture.path)
    Drop-Post 'missing-choice' $missingBatch;$dialog=Drop-Picker 'missing-choice' $missingBatch $adopted $order;Drop-Choose $dialog 1;Recent-Error $adopted 'drop-missing-error' $missing;$kept=Drop-Retained 'drop-missing-retained' $adopted $order
    Drop-Post 'unsupported-choice' $batch;$dialog=Drop-Picker 'unsupported-choice' $batch $kept $order;Drop-Choose $dialog 1;Recent-Error $kept 'drop-unsupported-error';$kept=Drop-Retained 'drop-unsupported-retained' $adopted $order
    Drop-Case 4 $kept.tree -Image
    $txtBackupBefore=Drop-BackupBefore $textFixture.path $textFixture.bytes
    Drop-Post 'txt-cancel' @($textFixture.path);$options=Txt-Dialog ':' '#' 'drop-txt-cancel';$txtPending=Grid-Observe 'drop-txt-options-pending';Drop-PreservePending $txtPending $kept
    if($txtPending.state.document.loading){throw 'TXT frontend started a worker before accepting import options.'}
    Drop-Post 'txt-busy' @($otherFixture.path);$busy=Grid-Observe 'drop-txt-busy';Drop-PreservePending $busy $kept
    if(@((Entry-Tree).SubWindows|Where-Object title -ceq 'Text import options').Count -ne 1){throw 'Busy drop displaced the current TXT options owner.'}
    Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'Cancel' 'Text import options';$kept=Drop-Retained 'drop-txt-cancel-retained' $kept $order
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled TXT drop persisted unaccepted settings.'}
    Drop-Post 'txt-accept' @($textFixture.path);$options=Txt-Dialog ':' '#' 'drop-txt-accept';Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'OK' 'Text import options';$order=@($textFixture.path)+$order
    $txt=Drop-WaitReady 'drop-txt-adopted' $textFixture.path $order ($textFixture.primary[0].Split(',',10)[9]) 1;Txt-Content $txt $textFixture.path $textFixture.primary -Adopted;Drop-Backup 'txt' $textFixture.path $textFixture.bytes -NoCopy -Before $txtBackupBefore
    Drop-Case 5 $txt.tree -Image
    $microBackupBefore=Drop-BackupBefore $microFixture.path $microFixture.source_bytes
    Drop-Post 'fps-cancel' @($microFixture.path);$fps=Micro-FpsDialog 'drop-fps-cancel';Drop-PreservePending $fps.pending $txt;Entry-Click 'Cancel' 'FPS';$kept=Drop-Retained 'drop-fps-cancel-retained' $txt $order
    Drop-Post 'fps-accept' @($microFixture.path);$fps=Micro-FpsDialog 'drop-fps-accept';Micro-Choose $fps 3;$order=@($microFixture.path)+$order
    $micro=Drop-WaitReady 'drop-fps-adopted' $microFixture.path $order ($microFixture.pal[0].Split(',',10)[9]) 1;Micro-Content $micro $microFixture.path $microFixture.pal -Adopted;$micro=Micro-RawTimes $micro $microFixture.pal_raw 'drop-pal';Drop-Backup 'microdvd' $microFixture.path $microFixture.source_bytes -NoCopy -Before $microBackupBefore
    Drop-Case 6 $micro.tree -Image
    Entry-Picker $savedPath -SaveAs -Cancel;$kept=Drop-Retained 'drop-save-cancel-retained' $micro $order
    if(Test-Path -LiteralPath $savedPath){throw 'Cancelled drop conversion created a destination.'}
    Entry-Picker $savedPath -SaveAs;$order=@($savedPath)+$order;$saved=Drop-WaitReady 'drop-saved' $savedPath $order ($microFixture.pal[0].Split(',',10)[9]) 0;Micro-Content $saved $savedPath $microFixture.pal;Ttxt-Disk $savedPath $microFixture.pal 'drop-saved'
    $null=Recent-Popup $order 1;$fps=Micro-FpsDialog 'drop-recent-fps';Micro-Choose $fps 3;$order=@($microFixture.path)+@($order|Where-Object {$_ -cne $microFixture.path})
    $recent=Drop-WaitReady 'drop-recent-adopted' $microFixture.path $order ($microFixture.pal[0].Split(',',10)[9]) 1;Micro-Content $recent $microFixture.path $microFixture.pal -Adopted
    Drop-Case 7 $recent.tree -Image
    Entry-Stop;$script:gridIdentity=$null;Txt-Config '=' '!!' $true
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath);$result.startup_inputs+=@{phase='file-drop-restart';operand=$savedPath}
    $null=Entry-Start 'file-drop-restart' -Arguments $arguments -ReadyTitle ('AegisubGac | '+[IO.Path]::GetFileName($savedPath)) -ExpectedAutomationModals 3
    $order=@($savedPath)+@($order|Where-Object {$_ -cne $savedPath});$restarted=Drop-WaitReady 'drop-restarted' $savedPath $order ($microFixture.pal[0].Split(',',10)[9]) 0;$script:gridIdentity=@{instance=$restarted.state.grid.instance;hwnd=$restarted.state.hwnd;window=$restarted.state.window_id}
    Micro-Content $restarted $savedPath $microFixture.pal -Adopted;Ttxt-Disk $savedPath $microFixture.pal 'drop-restarted';Recent-Store $restarted $order -Disk
    foreach($source in $sources) {
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($source.path)) -cne $source.bytes){throw 'Drop workflow modified an original source.'}
        $result.source_receipts+=@{relative_path=[IO.Path]::GetRelativePath($outputPath,$source.path);bytes_preserved=$true}
    }
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 4){throw 'Drop workflow requires its exact four-request normal dirty/error UIA client.'}
    Entry-Stop;Txt-Config '=' '!!' $true;$result.text_settings_persisted=$true
    Drop-Case 8 $restarted.tree
}
