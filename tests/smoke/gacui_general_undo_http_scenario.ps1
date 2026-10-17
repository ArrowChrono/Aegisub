function Undo-Start([string]$Phase) {
    $null=Entry-Start $Phase
    return Entry-Wait {
        param($tree)
        if(@($tree.SubWindows | Where-Object {$_.title -ceq 'Automation'}).Count) {return $false}
        $main=Entry-Window $tree;$handle=$session.ValidateEntryWindow($main.windowId)
        $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible -and $_.Enabled})
        if($native.Count -ne 1) {return $false}
        [ordered]@{phase=$Phase;process_id=$session.Process.Id;owner=$native[0];controls_subwindows=@($tree.SubWindows | ForEach-Object title)} | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $outputPath ('undo-startup-ready-'+$Phase+'.json')) -Encoding utf8NoBOM
        return $true
    }
}
function Entry-Preferences {
    Entry-Key 'Alt+O'
    return Entry-Wait {param($tree) @($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
}
function Undo-Text([string]$Expected) {
    $field=Entry-Field 'Undo Levels'
    $texts=@(Entry-Nodes $field.window | Where-Object {$_.node.elementDocument -and $_.node.bounds.x1 -ge $field.node.bounds.x1 -and $_.node.bounds.x2 -le $field.node.bounds.x2 -and $_.node.bounds.y1 -ge $field.node.bounds.y1 -and $_.node.bounds.y2 -le $field.node.bounds.y2})
    if(@($texts | Where-Object {(Entry-NodeText $_.node) -ceq $Expected}).Count -ne 1) {throw 'Undo Levels native spinner text differs from independent expected value.'}
}
function Undo-ConfigBytes {return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))}
function Undo-Apply([int]$Limit) {
    Entry-Form 'Undo Levels' ([string]$Limit);Undo-Text ([string]$Limit)
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($tree) (Entry-Config).Limits.'Undo Levels' -eq $Limit}
}
function Undo-ExpectedEvents([int]$Inserted) {
    $expected=@($script:undoOriginalEvents[0])
    for($i=0;$i -lt $Inserted;$i++) {
        $start=2+3*$i;$end=$start+3
        $expected+=('Dialogue: 0,0:00:'+('{0:00}.00' -f $start)+',0:00:'+('{0:00}.00' -f $end)+',Default,,0,0,0,,')
    }
    $expected+=@($script:undoOriginalEvents[1],$script:undoOriginalEvents[2])
    return $expected
}
function Undo-Checkpoint([int]$Inserted,[string]$Id) {
    Entry-Key 'Ctrl+S'
    $deadline=[Diagnostics.Stopwatch]::StartNew();$expected=@(Undo-ExpectedEvents $Inserted)
    do {
        Check-Process
        $stream=[IO.File]::Open($script:undoDocumentPath,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
        try {
            $reader=[IO.StreamReader]::new($stream,[Text.Encoding]::UTF8,$true,1024,$true)
            try {$raw=$reader.ReadToEnd()} finally {$reader.Dispose()}
        } finally {$stream.Dispose()}
        $rows=@($raw -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
        if(($rows -join "`n") -ceq ($expected -join "`n")) {break}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(($rows -join "`n") -cne ($expected -join "`n")) {throw ('Native Undo/Redo/save did not produce exact expected event sequence for '+$Id)}
    $styles=@($raw -split '\r?\n' | Where-Object {$_ -match '^Style:'})
    if(($styles -join "`n") -cne ($script:undoOriginalStyles -join "`n") -or $raw -notmatch '(?m)^ScriptType: v4\.00\+\r?$' -or $raw -notmatch '(?m)^PlayResX: 1280\r?$' -or $raw -notmatch '(?m)^PlayResY: 720\r?$') {throw 'Undo/Redo/preferences altered source styles or fixed script metadata.'}
    [IO.File]::WriteAllText((Join-Path $outputPath ($Id+'.ass')),$raw)
    [ordered]@{id=$Id;inserted=$Inserted;expected_events=$expected;actual_events=$rows;styles=$styles;source_document=[IO.Path]::GetFileName($script:undoDocumentPath)} | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath ($Id+'-events.json')) -Encoding utf8NoBOM
    return Entry-Body 'Undo document first Ω'
}
function Undo-Insert([int]$Count,[string]$Id) {
    Entry-Menu 'Subtitle' 'Insert (after)'
    return Undo-Checkpoint $Count $Id
}
function Undo-Step([string]$Chord,[int]$Count,[string]$Id) {
    Entry-Key $Chord
    return Undo-Checkpoint $Count $Id
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false}};Discord=@{Enabled=$false};Limits=@{'Undo Levels'=5};Path=@{Last=@{Subtitles=$outputPath}};Timing=@{'Default Duration'=3000};Player=@{Audio=@{OSS=@{Device='undo-unported-sentinel'}}}}
    $config | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]}}')
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/preferences.ass.in'))
    $header=($template -split '\r?\n' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join [Environment]::NewLine
    $script:undoOriginalEvents=@('Dialogue: 0,0:00:01.00,0:00:02.00,Default,Actor,0,0,0,,Undo document first Ω','Comment: 1,0:00:40.00,0:00:42.00,Default,Note,12,23,34,banner,Undo comment café, retained','Dialogue: 2,0:01:00.00,0:01:02.00,Default,Other,5,6,7,fx,{\i1}Undo third\Nline')
    $script:undoOriginalStyles=@($template -split '\r?\n' | Where-Object {$_ -match '^Style:'})
    foreach($file in @('document.ass','fresh.ass')) {[IO.File]::WriteAllText((Join-Path $outputPath $file),$header+[Environment]::NewLine+($script:undoOriginalEvents -join [Environment]::NewLine))}
    $script:undoDocumentPath=Join-Path $outputPath 'document.ass'
    $null=Undo-Start 'first';Entry-Picker $undoDocumentPath;$null=Entry-Body 'Undo document first Ω'
    $null=Entry-Preferences;Entry-Page 'General';Undo-Text '5';Undo-Apply 10000
    $bytes=Undo-ConfigBytes
    foreach($invalid in @('1','10001','bad','2147483648')) {
        Entry-Form 'Undo Levels' $invalid;Undo-Text $invalid;Entry-Click 'Apply' 'Preferences'
        $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
        if((Undo-ConfigBytes) -cne $bytes) {throw 'Invalid Undo Levels changed complete committed config bytes.'}
    }
    Entry-CaptureImage 'EntryUndoInvalidOverflow' (Entry-Tree) 'Preferences'
    Entry-Evidence 'EntryUndoRejectsBelowMinimumAboveMaximumTextAndOverflow' (Entry-Tree)
    $before=Entry-Config;$before.Limits.PSObject.Properties.Remove('Undo Levels');$before=$before | ConvertTo-Json -Depth 40 -Compress
    Undo-Apply 3
    $after=Entry-Config;$after.Limits.PSObject.Properties.Remove('Undo Levels')
    if(($after | ConvertTo-Json -Depth 40 -Compress) -cne $before) {throw 'Undo Levels Apply changed persisted keys outside exactly Limits/Undo Levels.'}
    $null=Entry-ClosePreferences;$null=Undo-Checkpoint 0 'baseline'
    foreach($n in 1..3) {$null=Undo-Insert $n ('limit-three-insert-'+$n)}
    $null=Undo-Step 'Ctrl+Z' 2 'limit-three-undo-one';$null=Undo-Step 'Ctrl+Z' 1 'limit-three-undo-two'
    $tree=Undo-Step 'Ctrl+Z' 1 'limit-three-undo-at-boundary'
    Entry-Evidence 'EntryUndoThreeStatesRetainExactlyTwoNativeUndoActions' $tree -Image
    $null=Undo-Step 'Ctrl+Y' 2 'limit-three-redo-one';$null=Undo-Step 'Ctrl+Y' 3 'limit-three-redo-two'
    $tree=Undo-Step 'Ctrl+Y' 3 'limit-three-redo-at-boundary'
    Entry-Evidence 'EntryUndoRedoRestoresExactStructuralEventsAndStopsAtHead' $tree
    $null=Entry-Preferences;Entry-Page 'General';Undo-Apply 2;$null=Entry-ClosePreferences
    $null=Undo-Step 'Ctrl+Z' 2 'changed-limit-before-record-undo-one'
    $tree=Undo-Step 'Ctrl+Z' 1 'changed-limit-before-record-undo-two'
    Entry-Evidence 'EntryUndoApplyDoesNotEagerlyPruneExistingHistory' $tree
    $null=Undo-Step 'Ctrl+Y' 2 'changed-limit-before-record-redo-one';$null=Undo-Step 'Ctrl+Y' 3 'changed-limit-before-record-redo-two'
    $null=Entry-Preferences;Entry-Page 'General';$bytes=Undo-ConfigBytes;Entry-Form 'Undo Levels' '7';$null=Entry-ClosePreferences
    if((Undo-ConfigBytes) -cne $bytes) {throw 'Cancelled Undo Levels changed complete committed config bytes.'}
    $null=Undo-Insert 4 'limit-two-new-record';$null=Undo-Step 'Ctrl+Z' 3 'limit-two-undo-one'
    $tree=Undo-Step 'Ctrl+Z' 3 'limit-two-undo-at-boundary'
    Entry-Evidence 'EntryUndoNextStructuralRecordPrunesToOneUndoAndCancelPreservesLimit' $tree -Image
    $null=Undo-Step 'Ctrl+Y' 4 'limit-two-redo-one';$null=Undo-Step 'Ctrl+Y' 4 'limit-two-redo-at-boundary'
    $null=Entry-Preferences;Entry-Page 'General';$bytes=Undo-ConfigBytes;Entry-Form 'Undo Levels' '9'
    Entry-RestoreDefaults 'No';Undo-Text '9'
    if((Undo-ConfigBytes) -cne $bytes) {throw 'Declined Restore changed complete config bytes.'}
    Entry-RestoreDefaults 'Yes';Entry-Page 'General';Undo-Text '50'
    if((Entry-Config).Limits.'Undo Levels' -ne 50 -or (Entry-Config).Player.Audio.OSS.Device -cne 'undo-unported-sentinel') {throw 'Restore did not immediately persist default 50 while retaining unported sentinel.'}
    Entry-CaptureImage 'EntryUndoRestoredDefault' (Entry-Tree) 'Preferences'
    $null=Entry-ClosePreferences;$tree=Undo-Checkpoint 4 'restored-default-document'
    Entry-Evidence 'EntryUndoRestoreNoPreservesDraftAndYesImmediatelyPersistsFifty' $tree
    $null=Entry-Preferences;Entry-Page 'General';Undo-Apply 2;$null=Entry-ClosePreferences
    Entry-Stop
    $script:undoDocumentPath=Join-Path $outputPath 'fresh.ass'
    $null=Undo-Start 'second';$null=Entry-Preferences;Entry-Page 'General';Undo-Text '2';$null=Entry-ClosePreferences
    Entry-Picker $undoDocumentPath;$null=Entry-Body 'Undo document first Ω'
    $null=Undo-Step 'Ctrl+Z' 0 'fresh-no-persisted-history'
    foreach($n in 1..3) {$null=Undo-Insert $n ('fresh-insert-'+$n)}
    $null=Undo-Step 'Ctrl+Z' 2 'fresh-undo-one';$null=Undo-Step 'Ctrl+Z' 2 'fresh-undo-at-boundary'
    $tree=Undo-Step 'Ctrl+Y' 3 'fresh-redo-one'
    Entry-Evidence 'EntryUndoFreshProcessReadsLimitAndBoundsItsNewHistory' $tree -Image
    Entry-Stop
}
