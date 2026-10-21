$script:tagMenuSequence=0
function Tag-State($Sample,[int]$Mode) {
    Folding-RequireField $Sample.state.grid 'override_mode' ([long])
    Folding-RequireField $Sample.state.grid 'override_replacement' ([string])
    if($Sample.state.grid.override_mode -ne $Mode -or $Sample.state.grid.override_replacement -cne '◇😀') {throw 'Tag display mode or independent multichar replacement differs.'}
    $names=@('grid/tags/show','grid/tags/simplify','grid/tags/hide')
    for($i=0;$i -lt 3;$i++) {
        $state=$Sample.state.grid.fold_commands.($names[$i])
        foreach($field in 'exists','enabled','checked','native_selected') {Folding-RequireField $state $field ([bool])}
        if(!$state.exists -or !$state.enabled -or $state.checked -ne ($i -eq $Mode) -or $state.native_selected -ne ($i -eq $Mode)) {throw ('Tag command lost availability or exclusive model/native radio state: '+$names[$i])}
    }
}
function Tag-Texts($Sample,[int]$Mode) {
    Tag-State $Sample $Mode
    $expected=switch($Mode) {
        0 {@('{\i1}A Ω😀{\i0}{\b1} tail','Plain café العربية','{\b1}{\i1}隣接😀','Prefix {\unfinished')}
        1 {@('◇😀A Ω😀◇😀◇😀 tail','Plain café العربية','◇😀◇😀隣接😀','Prefix ◇😀')}
        2 {@('A Ω😀 tail','Plain café العربية','隣接😀','Prefix ')}
    }
    $indices=@(0,1,2,6)
    for($i=0;$i -lt $indices.Count;$i++) {
        $rows=@($Sample.state.grid.rows|Where-Object index -EQ $indices[$i])
        if($rows.Count -ne 1) {throw 'The representative tag row is not uniquely realized.'}
        $labels=@($rows[0].labels|Sort-Object {$_.bounds.x1})
        if($labels.Count -ne 8 -or $labels[7].text -cne $expected[$i]) {throw ('Actual native Text cell differs from the independent mode literal at source row '+$indices[$i])}
    }
}
function Tag-Preserve($After,$Before) {
    Structural-NoMutation $After $Before
    foreach($field in 'body','start','end','actor','style') {
        if($After.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text) {throw ('Display command rewrote pending editor input: '+$field)}
    }
    foreach($field in 'view_x','view_y','first_visible_row','anchor_row') {
        if($After.state.grid.$field -ne $Before.state.grid.$field) {throw ('Display command changed grid viewport or range anchor: '+$field)}
    }
    if(($After.state.grid.selection_navigation|Select-Object can_back,can_forward,anchor|ConvertTo-Json -Depth 6 -Compress) -cne
       ($Before.state.grid.selection_navigation|Select-Object can_back,can_forward,anchor|ConvertTo-Json -Depth 6 -Compress)) {throw 'Display command changed independent selection navigation.'}
}
function Tag-Document($Sample,$Events,$Groups,[int[]]$Ids,[int]$Active,[int[]]$Selected,[int]$Anchor,[bool]$Dirty) {
    Folding-Content $Sample $Events $Groups @(0,3) $Ids
    $s=$Sample.state
    if($s.document.active_row -ne $Active -or ($s.document.selected_rows -join ',') -cne ($Selected -join ',') -or
        $s.grid.anchor_row -ne $Anchor -or $s.document.modified -ne $Dirty -or $s.document.draft -or
        $s.grid.total_source_rows -ne 64 -or $s.grid.total_rows -ne 62) {throw 'Combined tag workflow changed document ownership, expected checkpoint or folded source extent.'}
    if(($s.grid.folding.display_to_source -join ',') -cne ((Folding-Visible 64 $Groups) -join ',')) {throw 'Tag workflow lost the complete folded source projection.'}
    if(($s.grid.folding.groups|Select-Object id,start,end,collapsed|ConvertTo-Json -Depth 6 -Compress) -cne
       ($Groups|Select-Object id,start,end,collapsed|ConvertTo-Json -Depth 6 -Compress)) {throw 'Tag workflow changed persistent fold groups.'}
}
function Tag-Menu([string]$Command) {
    $script:tagMenuSequence++;$id='tag-menu-'+$tagMenuSequence
    $caption=switch($Command) {'grid/tags/show' {'Show Tags'} 'grid/tags/simplify' {'Simplify Tags'} 'grid/tags/hide' {'Hide Tags'} default {throw 'Unknown tag display menu route.'}}
    Entry-ClickTarget (Folding-MenuTarget 'View' ($id+'-bar') -MenuBar)
    $null=Grid-Wait ($id+'-ready') {
        param($s)
        $s.grid.selection_navigation.menu_native=$s.grid.tag_menu_native
        Selection-MenuReady $s (Entry-Tree) $caption $Command $id
    }
    Entry-ClickTarget (Folding-MenuTarget $caption ($id+'-leaf'))
    if($Command -cnotin $result.commands) {$result.commands+=$Command}
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=1;'Hide Overrides Char'='◇😀';'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $keys=@{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y');'grid/tag/cycle_hiding'=@('Ctrl-Shift-F11');'grid/tags/show'=@('Ctrl-Shift-F10');'grid/tags/hide'=@('Ctrl-Shift-F9');'grid/tags/simplify'=@('Ctrl-Shift-F8')}}
    $keys|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in'))
    $lines=$raw -split '\r?\n';$eventLines=@(for($i=0;$i -lt $lines.Count;$i++) {if($lines[$i] -cmatch '^(Dialogue|Comment):') {$i}})
    if($eventLines.Count -ne 64) {throw 'Tag composition must retain the complete sixty-four-row source fixture.'}
    $bodies=@('{=0}{\i1}A Ω😀{\i0}{\b1} tail','Plain café العربية','{\b1}{\i1}隣接😀','Prefix {\unfinished');$indices=@(0,1,2,6)
    for($i=0;$i -lt $indices.Count;$i++) {$parts=$lines[$eventLines[$indices[$i]]].Split(',',10);$parts[9]=$bodies[$i];$lines[$eventLines[$indices[$i]]]=$parts -join ','}
    $raw=$lines -join "`r`n";$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $path=Join-Path $outputPath 'tag display 日本語 Ω.ass';[IO.File]::WriteAllText($path,$raw)
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false))
    $null=Folding-Disk $path $events $groups @(0,3) 'tag-input'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;task_native_attempt_budget=3;source_rows=64;replacement='◇😀';modes=@('show','simplify','hide');source_rows_checked=@(0,1,2,6)}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'tag-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'tag-first';$session.Resize(1920,1000)
    $empty=Grid-Wait 'tag-no-document'
    $script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Tag-State $empty 1
    Tag-Menu 'grid/tags/hide';$emptyHidden=Grid-Wait 'tag-no-document-hide' {param($s) $s.grid.override_mode -eq 2};Tag-State $emptyHidden 2;Tag-Preserve $emptyHidden $empty
    Tag-Menu 'grid/tags/show';$emptyShown=Grid-Wait 'tag-no-document-show' {param($s) $s.grid.override_mode -eq 0};Tag-State $emptyShown 0;Tag-Preserve $emptyShown $empty
    Tag-Menu 'grid/tags/simplify';$emptySimplified=Grid-Wait 'tag-no-document-simplify' {param($s) $s.grid.override_mode -eq 1};Tag-State $emptySimplified 1;Tag-Preserve $emptySimplified $empty
    Entry-Evidence 'EntryTagDirectModesWithoutDocumentHaveExclusiveNativeRadioState' $emptySimplified.tree -Image
    Entry-Picker $path
    $initial=Folding-Wait 'tag-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $ids=@($initial.state.ass.row_ids)
    Tag-Document $initial $events $groups $ids 0 @(0) 0 $false;Tag-Texts $initial 1
    Entry-Evidence 'EntryTagCompleteMultilingualFoldedSourceUsesLiteralSimplification' $initial.tree -Image
    $selected=Structural-Select $initial @(1,2)
    Entry-ClickTarget (Grid-Field $selected 'body');Entry-Key 'End';Entry-Key 'Shift+Left'
    $caret=Grid-Wait 'tag-body-caret' {param($s) $s.document.bookmark.selection_end-$s.document.bookmark.selection_start -eq 2}
    foreach($step in @(@('grid/tags/hide',2),@('grid/tags/hide',2),@('grid/tags/show',0),@('grid/tags/simplify',1))) {
        Tag-Menu $step[0];$mode=[int]$step[1];$after=Grid-Wait ('tag-direct-'+$tagMenuSequence) {param($s) $s.grid.override_mode -eq $mode};Tag-Texts $after $mode;Tag-Preserve $after $caret
    }
    Entry-ClickTarget (Grid-Field $after 'body');Entry-Key 'End';Entry-Key 'Shift+Left'
    $focused=Grid-Wait 'tag-body-key-focus' {param($s) $s.document.bookmark.selection_end-$s.document.bookmark.selection_start -eq 2};Tag-Preserve $focused $caret
    Entry-Key 'Ctrl+Shift+F11';$cycled=Grid-Wait 'tag-cycle-to-hide' {param($s) $s.grid.override_mode -eq 2};Tag-Texts $cycled 2;Tag-Preserve $cycled $caret
    $result.commands+='grid/tag/cycle_hiding'
    Entry-Key 'Ctrl+Shift+F10';$shown=Grid-Wait 'tag-direct-key-from-body' {param($s) $s.grid.override_mode -eq 0};Tag-Texts $shown 0;Tag-Preserve $shown $caret
    Entry-Evidence 'EntryTagDirectRepeatCycleAndBodyHotkeyPreserveSelectionCaretAndHistory' $shown.tree -Image
    Entry-TypeTarget (Grid-Field $shown 'end') '0:00:00.50'
    $invalid=Grid-Wait 'tag-invalid-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:00.50'}
    $culture=[Globalization.CultureInfo]::InvariantCulture
    if([TimeSpan]::Parse($invalid.state.grid.fields.end.text,$culture) -ge [TimeSpan]::Parse($invalid.state.grid.fields.start.text,$culture) -or
        $invalid.state.grid.fold_commands.'grid/swap'.enabled -or $invalid.state.document.committed_revision -ne $shown.state.document.committed_revision -or
        ($invalid.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($shown.state.ass|ConvertTo-Json -Depth 12 -Compress)) {throw 'Invalid timing partition was not end-before-start, did not reach existing guards, or changed committed source.'}
    foreach($step in @(@('grid/tags/simplify',1),@('grid/tags/hide',2),@('grid/tags/show',0))) {
        Tag-Menu $step[0];$mode=[int]$step[1];$after=Grid-Wait ('tag-invalid-draft-'+$tagMenuSequence) {param($s) $s.grid.override_mode -eq $mode};Tag-Texts $after $mode;Tag-Preserve $after $invalid
    }
    Entry-Key 'Ctrl+Shift+F11';$after=Grid-Wait 'tag-invalid-draft-cycle' {param($s) $s.grid.override_mode -eq 1};Tag-Texts $after 1;Tag-Preserve $after $invalid
    Entry-TypeTarget (Grid-Field $after 'end') '0:00:07.50'
    $draft=Grid-Wait 'tag-valid-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    if([TimeSpan]::Parse($draft.state.grid.fields.end.text,$culture) -le [TimeSpan]::Parse($draft.state.grid.fields.start.text,$culture)) {throw 'Restored timing draft did not cross into the ordered valid partition.'}
    foreach($step in @(@('grid/tags/simplify',1),@('grid/tags/hide',2),@('grid/tags/show',0))) {
        Tag-Menu $step[0];$mode=[int]$step[1];$after=Grid-Wait ('tag-draft-'+$tagMenuSequence) {param($s) $s.grid.override_mode -eq $mode};Tag-Texts $after $mode;Tag-Preserve $after $draft
    }
    Entry-Key 'Ctrl+Shift+F11';$after=Grid-Wait 'tag-draft-cycle' {param($s) $s.grid.override_mode -eq 1};Tag-Texts $after 1;Tag-Preserve $after $draft
    Entry-Evidence 'EntryTagTimingDraftRemainsOwnedAcrossAllDirectModesAndCycle' $after.tree -Image
    Entry-ClickTarget (Grid-Field $after 'end');Entry-Key 'Enter'
    $finalEvents=@($events)
    foreach($row in 1,2) {Grid-EditEvent $finalEvents $row 1 '0:00:01.50';Grid-EditEvent $finalEvents $row 2 '0:00:07.50'}
    $committed=Folding-Wait 'tag-explicit-timing-commit' {param($s) !$s.document.draft -and $s.document.modified}
    Tag-Document $committed $finalEvents $groups $ids 2 @(1,2) 2 $true
    Entry-Key 'Ctrl+Z';$undone=Folding-Wait 'tag-undo' {param($s) !$s.document.modified};Tag-Document $undone $events $groups $ids 2 @(1,2) 2 $false
    Tag-Menu 'grid/tags/hide';$hidden=Grid-Wait 'tag-with-redo' {param($s) $s.grid.override_mode -eq 2};Tag-Texts $hidden 2;Tag-Preserve $hidden $undone
    Entry-Key 'Ctrl+Y';$redone=Folding-Wait 'tag-redo' {param($s) $s.document.modified};Tag-Document $redone $finalEvents $groups $ids 2 @(1,2) 2 $true
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'tag-saved' {param($s) !$s.document.modified};Tag-Document $saved $finalEvents $groups $ids 2 @(1,2) 2 $false
    $null=Folding-Disk $path $finalEvents $groups @(0,3) 'tag-saved';Tag-Texts $saved 2
    Entry-Evidence 'EntryTagDisplayPreservesRedoAndComposesWithExplicitTimingUndoRedoSave' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw|ConvertFrom-Json
    if($disk.Subtitle.Grid.'Hide Overrides' -ne 2 -or $disk.Subtitle.Grid.'Hide Overrides Char' -cne '◇😀') {throw 'Normal close did not persist exact mode and replacement in the shared profile.'}
    $null=Entry-Start 'tag-second';$session.Resize(1920,1000)
    $restartEmpty=Grid-Wait 'tag-restart-no-document'
    $script:gridIdentity=@{instance=$restartEmpty.state.grid.instance;hwnd=$restartEmpty.state.hwnd;window=$restartEmpty.state.window_id}
    Tag-State $restartEmpty 2
    Entry-Picker $path
    $reopened=Folding-Wait 'tag-reopened' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    Tag-Document $reopened $finalEvents $groups @($reopened.state.ass.row_ids) 0 @(0) 0 $false;Tag-Texts $reopened 2
    if($reopened.state.document.can_undo -or $reopened.state.document.can_redo) {throw 'Fresh tag process restored old content history.'}
    Entry-Key 'Ctrl+Shift+F11';$continued=Grid-Wait 'tag-restart-cycle' {param($s) $s.grid.override_mode -eq 0};Tag-Texts $continued 0;Tag-Preserve $continued $reopened
    Tag-Menu 'grid/tags/simplify';$continued=Grid-Wait 'tag-restart-direct' {param($s) $s.grid.override_mode -eq 1};Tag-Texts $continued 1;Tag-Preserve $continued $reopened
    Entry-Evidence 'EntryTagSameProfileRestartRetainsModeAndReplacementAndContinuesComposition' $continued.tree -Image
    Entry-Stop
}
