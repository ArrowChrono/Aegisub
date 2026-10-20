function Observation-PinnedRead($Stream) {
    $Stream.Position=0
    $reader=[IO.StreamReader]::new($Stream,[Text.UTF8Encoding]::new($false,$true),$true,1024,$true)
    try {return $reader.ReadToEnd()} finally {$reader.Dispose()}
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=1}};Discord=@{Enabled=$false};Subtitle=@{Grid=@{'Font Face'='Tahoma';'Font Size'=11;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],"gacui/edit/apply":["Alt-A"]}}')
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -match '^Style:'});$script:gridInfo=@('ScriptType: v4.00+','Title: Entry visual and dictionaries Ω','PlayResX: 320','PlayResY: 180')
    $events=@(for($i=0;$i -lt 120;$i++) {'Dialogue: 0,0:00:01.00,0:00:03.00,Default,人物Ω,0,0,0,,{\i1}Observation '+$i.ToString('D3')+' café 😀'})
    $script:gridInput=Join-Path $outputPath 'observation-input.ass';[IO.File]::WriteAllText($gridInput,$header+"`n"+($events -join "`n"));$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $null=Entry-Start 'observation';$session.Resize(1920,1000);Entry-Picker $gridInput
    $initial=Grid-Wait 'observation-initial' {param($s) $s.grid.total_rows -eq 120 -and $s.grid.visible_rows -gt 0}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0);$body=$events[0].Split(',',10)[9]
    $preferences=Entry-Preferences
    Entry-ClickTarget (Entry-Caption (Entry-Window $preferences 'Preferences') 'OK')
    $null=Entry-Wait {param($tree) !@($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count}
    $clean=Grid-Observe 'preferences-first-ok';Grid-PreserveEditor $clean $initial;Grid-Content $clean $events 0 @(0)
    if($clean.state.document.modified -or $clean.state.document.can_undo) {throw 'First Preferences OK changed clean document history.'}
    Entry-Evidence 'EntryObservationFirstPreferencesReadyAcceptsImmediateOk' $clean.tree
    Entry-ClickTarget (Grid-Field $initial 'body');Entry-Key 'Ctrl+End';$null=Entry-Request 'IO' $initial.state.window_id '!Type: Ж😀'
    Grid-EditEvent $events 0 9 ($body+' Ж😀');$edited=Grid-Wait 'observation-dirty' {param($s) $s.document.modified}
    Visual-Bookmark $edited ($body+' Ж😀') ($body.Length+4) ($body.Length+4)
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:02.87';$draft=Grid-Wait 'observation-draft' {param($s) $s.document.draft};Grid-Content $draft $events 0 @(0)
    if(!$draft.state.document.can_undo -or $draft.state.grid.fields.end.text -cne '0:00:02.87') {throw 'Observer workflow lacks real dirty history and pending timing.'}
    $preferences=Entry-Preferences;Entry-ClickTarget (Entry-Caption (Entry-Window $preferences 'Preferences') 'OK')
    $null=Entry-Wait {param($tree) !@($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count}
    $afterOk=Grid-Observe 'preferences-dirty-ok';Grid-PreserveEditor $afterOk $draft;Grid-Content $afterOk $events 0 @(0)
    Visual-Bookmark $afterOk ($body+' Ж😀') ($body.Length+4) ($body.Length+4)
    Entry-Evidence 'EntryObservationReopenedPreferencesOkPreservesDirtyDraftHistory' $afterOk.tree -Image
    $draft=$afterOk
    Entry-Evidence 'EntryObservationDirtyDocumentAndOldSnapshot' $draft.tree -Image
    $resultPath=Join-Path $outputPath 'profile/artifacts/workflow.result'
    $archive=Join-Path $outputPath 'retired-observation.json';[IO.File]::WriteAllText($archive,(Entry-ReadWorkflowObservation $resultPath),[Text.UTF8Encoding]::new($false));$pinned=[IO.File]::OpenRead($archive)
    try {
        $old=Observation-PinnedRead $pinned;$oldState=$old|ConvertFrom-Json
        if($oldState.sequence -ne $draft.state.sequence) {throw 'Pinned reader did not open the expected old observation.'}
        $preferences=Entry-Preferences;Entry-CaptureImage 'preferences-ready' $preferences 'Preferences'
        Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '15';Entry-Click 'Apply' 'Preferences';$null=Entry-ClosePreferences
        $font=Grid-Wait 'observation-font-applied' {param($s) $s.grid.font_size -eq 20}
        Grid-PreserveEditor $font $draft;Grid-Content $font $events 0 @(0)
        if($font.state.sequence -le $oldState.sequence -or $font.state.grid.text_measurements -le $draft.state.grid.text_measurements) {throw 'Native font change did not produce a fresh observation.'}
        Entry-Evidence 'EntryObservationFontApplyCancelUsesFreshHandoff' $font.tree -Image
        $handoffs=@([IO.File]::ReadAllLines((Join-Path $outputPath 'workflow-handoffs.jsonl'))|ForEach-Object {$_|ConvertFrom-Json})
        $retirement=@($handoffs|Where-Object {$_.retired_sequence -eq $oldState.sequence -and $_.request_sequence -eq $oldState.sequence+1})
        if($retirement.Count -ne 1 -or @($handoffs|Where-Object result_exists_before_request).Count -or (Observation-PinnedRead $pinned) -cne $old -or ((Entry-ReadWorkflowObservation $resultPath)|ConvertFrom-Json).sequence -ne $font.state.sequence) {throw 'Request handoff retained an old live result or mixed it with a fresh publication.'}
        [ordered]@{old_sequence=$oldState.sequence;new_sequence=$font.state.sequence;retirement=$retirement[0];archived_snapshot_unchanged=$true;new_path_has_fresh_sequence=$true}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'retired-snapshot.json') -Encoding utf8NoBOM
        Entry-Evidence 'EntryObservationRetiredSnapshotAndFreshMailboxStayDistinct' $font.tree
    } finally {$pinned.Dispose()}
    $appliedBytes=Visual-ConfigBytes;$null=Entry-Preferences;Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '19';$null=Entry-ClosePreferences
    $cancel=Grid-Observe 'observation-cancel-only';Grid-PreserveEditor $cancel $font
    if($cancel.state.grid.font_size -ne 20 -or (Visual-ConfigBytes) -cne $appliedBytes) {throw 'Cancel-only changed applied font or profile bytes.'}
    Entry-Evidence 'EntryObservationCancelOnlyPreservesDraftAndProfile' $cancel.tree -Image
    Entry-Key 'Alt+A';$timed=Grid-Wait 'observation-timing-applied' {param($s) !$s.document.draft};Grid-EditEvent $events 0 2 '0:00:02.87';Grid-Content $timed $events 0 @(0)
    $savedPath=Join-Path $outputPath 'observation-saved Ω😀.ass';Entry-Picker $savedPath -SaveAs;$saved=Grid-Wait 'observation-saved' {param($s) !$s.document.modified -and $s.document.path -ceq $savedPath};$disk=Grid-File $savedPath $events 'observation-saved'
    $oldBody=$events[0].Split(',',10)[9];Entry-ClickTarget (Grid-Field $saved 'body');Entry-Key 'Ctrl+End';$null=Entry-Request 'IO' $saved.state.window_id '!Type: Ω😀'
    $continued=@($events);Grid-EditEvent $continued 0 9 ($oldBody+' Ω😀');$after=Grid-Wait 'observation-continued-edit' {param($s) $s.document.modified};Grid-Content $after $continued 0 @(0);Visual-Bookmark $after ($oldBody+' Ω😀') ($oldBody.Length+4) ($oldBody.Length+4)
    $null=Grid-History 'observation-continued-undo' 'Ctrl+Z' $events 0 @(0) $false;$null=Grid-History 'observation-continued-redo' 'Ctrl+Y' $continued 0 @(0) $true
    if((Grid-File $savedPath $events 'observation-before-save') -cne $disk) {throw 'Continued history changed disk before Save.'}
    Entry-Key 'Ctrl+S';$final=Grid-Wait 'observation-final-save' {param($s) !$s.document.modified};Grid-Content $final $continued 0 @(0);$finalDisk=Grid-File $savedPath $continued 'observation-final-save'
    Entry-Evidence 'EntryObservationContinuedEditUndoRedoSave' $final.tree -Image;Entry-Stop
    if((Grid-File $savedPath $continued 'observation-normal-exit') -cne $finalDisk) {throw 'Normal exit changed saved ASS.'}
    Entry-Evidence 'EntryObservationNormalExitAndSourcePreservation' $final.tree
}
