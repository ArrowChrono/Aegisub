function Observation-PinnedRead($Stream) {
    $Stream.Position=0
    $reader=[IO.StreamReader]::new($Stream,[Text.UTF8Encoding]::new($false,$true),$true,1024,$true)
    try {return $reader.ReadToEnd()} finally {$reader.Dispose()}
}
function Observation-RetainedRequest($Before,$Events) {
    $errors=$null;$mailbox=[Management.Automation.Language.Parser]::ParseFile((Join-Path $repo 'tests/smoke/gacui_entry_workflow_mailbox_regression.ps1'),[ref]$null,[ref]$errors)
    $fixture=@($mailbox.FindAll({param($node) $node -is [Management.Automation.Language.CommandAst] -and $node.GetCommandName() -ceq 'Add-Type'},$true))
    if(@($errors).Count -or $fixture.Count -ne 1) {throw 'Retained-DELETE rename fixture must have one valid native probe definition.'}
    Invoke-Expression $fixture[0].Extent.Text
    $source=[Management.Automation.Language.Parser]::ParseFile((Join-Path $repo 'tests/smoke/gacui_entry_persistence_http_scenario.ps1'),[ref]$null,[ref]$errors)
    $submit=@($source.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -ceq 'Entry-SubmitWorkflowObservation'},$true))
    if(@($errors).Count -or $submit.Count -ne 1) {throw 'Retained request requires the unique current mailbox submitter.'}
    $leaf='[IO.File]::Move($temporary,$request)';$text=$submit[0].Extent.Text
    if(([regex]::Matches($text,[regex]::Escape($leaf))).Count -ne 1) {throw 'Native request publication boundary is not unique.'}
    Invoke-Expression $text.Replace($leaf,'$script:observationPublicationHandle=[WorkflowMailboxRenameProbe]::Publish($temporary,$request)')
    $script:observationPublicationHandle=$null
    try {
        $sample=Grid-Observe 'observation-retained-request-delete'
        $handle=$script:observationPublicationHandle
        if(!$handle -or $handle.IsClosed -or $handle.IsInvalid) {throw 'Native observation did not occur while the renamed request retained its DELETE handle.'}
        Grid-PreserveEditor $sample $Before;Grid-Content $sample $Events $Before.state.document.active_row $Before.state.document.selected_rows
        $directory=Join-Path $outputPath 'profile/artifacts'
        if($sample.state.sequence -ne $Before.state.sequence+1 -or (Test-Path -LiteralPath (Join-Path $directory 'workflow.request')) -or
            (Test-Path -LiteralPath (Join-Path $directory 'workflow.request.tmp')) -or !(Test-Path -LiteralPath (Join-Path $directory 'workflow.result'))) {throw 'Retained-DELETE request did not produce exactly one fresh result and consume its owned request.'}
        [ordered]@{process_id=$sample.state.process_id;window_id=$sample.state.window_id;hwnd=$sample.state.hwnd;before_sequence=$Before.state.sequence;fresh_sequence=$sample.state.sequence;publication_delete_handle_retained=$true;request_consumed=$true;controls_response_live=$true;complete_editor_state_unchanged=$true}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'retained-request-delete.json') -Encoding utf8NoBOM
        return $sample
    } finally {
        if($script:observationPublicationHandle) {$script:observationPublicationHandle.Dispose();$script:observationPublicationHandle=$null}
    }
}
function Observation-CancelClose($Before,$Events) {
    if(!$Before.state.document.modified -or !$Before.state.document.draft -or !$Before.state.document.can_undo) {throw 'Canceled close requires committed dirty history and an independent pending timing draft.'}
    $message="Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    $session.CloseEntryWindow($Before.state.window_id)
    try {
        $null=Entry-NativePrompt -BeforeState $Before.state -Title 'Unsaved subtitle changes' -ExpectedMessage $message -Artifact 'observation-close-cancel' -Choices @(6,7,2) -Choice 2
        $null=Stop-IsolatedDesktopUia
    } finally {
        if($script:isolatedUiaClient) {$null=Stop-IsolatedDesktopUia -Abort}
    }
    $sample=Grid-Observe 'observation-after-close-cancel'
    Grid-PreserveEditor $sample $Before;Grid-Content $sample $Events $Before.state.document.active_row $Before.state.document.selected_rows
    if($sample.state.sequence -ne $Before.state.sequence+1) {throw 'Canceled close did not preserve fresh sequential observation on the same native owner.'}
    return $sample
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
    $retained=Observation-RetainedRequest $draft $events
    $ordinary=Grid-Observe 'observation-after-retained-request';Grid-PreserveEditor $ordinary $retained;Grid-Content $ordinary $events 0 @(0)
    if($ordinary.state.sequence -ne $retained.state.sequence+1) {throw 'Ordinary mailbox handoff did not continue immediately after releasing the publication DELETE handle.'}
    Entry-Evidence 'EntryObservationRetainedDeleteRequestPreservesDirtyDraftAndFreshControls' $ordinary.tree -Image
    $draft=Observation-CancelClose $ordinary $events
    Entry-Evidence 'EntryObservationCancelledCloseKeepsHttpAndCompleteEditorState' $draft.tree -Image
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
