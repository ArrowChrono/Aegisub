$script:recombineTimingMenuSequence=0
function RecombineTiming-Commands($Sample,[bool]$Recombine,[bool]$Continuous,[bool]$Lead) {
    $expected=@{'edit/line/recombine'=$Recombine;'time/continuous/start'=$Continuous;'time/continuous/end'=$Continuous;'time/lead/both'=$Lead}
    foreach($name in $expected.Keys) {
        $actual=$Sample.state.grid.fold_commands.$name
        foreach($field in 'exists','enabled') {Folding-RequireField $actual $field ([bool])}
        if(!$actual.exists -or $actual.enabled -ne $expected[$name]) {throw ('Combined command availability differs from its selection/draft oracle: '+$name)}
    }
}
function RecombineTiming-Menu([string]$Command) {
    $script:recombineTimingMenuSequence++;$id='recombine-timing-menu-'+$recombineTimingMenuSequence
    $before=Grid-Observe ($id+'-before');$state=$before.state.grid.fold_commands.$Command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('Combined command is unavailable before native menu input: '+$Command)}
    $caption=$script:recombineTimingCaptions
    $bar=if($Command -ceq 'edit/line/recombine'){$caption.subtitle}else{$caption.timing}
    Entry-ClickTarget (Folding-MenuTarget $bar ($id+'-bar') -MenuBar)
    if($Command -clike 'time/continuous/*') {
        $transit=Folding-MenuTarget $caption.'time/lead/both' ($id+'-transit')
        $transitProof=[IO.File]::ReadAllText((Join-Path $outputPath ($id+'-transit-target.json')))|ConvertFrom-Json
        Entry-ClickTarget $transit -Hover
        $afterTransit=Grid-Observe ($id+'-after-transit');Structural-NoMutation $afterTransit $before
        $parent=Folding-MenuTarget $caption.continuous ($id+'-parent')
        $parentProof=[IO.File]::ReadAllText((Join-Path $outputPath ($id+'-parent-target.json')))|ConvertFrom-Json
        if($parent.window.windowId -cne $transit.window.windowId -or $parentProof.window_id -cne $transitProof.window_id -or
            $parentProof.hwnd -ne $transitProof.hwnd -or $parentProof.process_id -ne $transitProof.process_id -or
            $parentProof.dpi -ne $transitProof.dpi -or !(Folding-SameBounds $parentProof.popup_bounds $transitProof.popup_bounds)) {throw 'Named continuous-time pointer transit changed its actual popup identity, DPI or complete Controls allocation.'}
        foreach($edge in 'Left','Top','Right','Bottom') {
            if($parentProof.native_client.$edge -ne $transitProof.native_client.$edge) {throw 'Named continuous-time pointer transit changed its actual native client extent.'}
        }
        [ordered]@{id=$id;window_id=$parentProof.window_id;hwnd=$parentProof.hwnd;process_id=$parentProof.process_id;dpi=$parentProof.dpi;native_client=$parentProof.native_client;transit_caption=$caption.'time/lead/both';parent_caption=$caption.continuous;before_sequence=$before.state.sequence;after_transit_sequence=$afterTransit.state.sequence;document_unchanged=$true;source_unchanged=$true;selection_draft_and_history_unchanged=$true;gesture='named same-popup leaf hover followed by Continuous parent hover';physical_os_hover_acceptance=$false}|ConvertTo-Json -Depth 5 -Compress|Add-Content (Join-Path $outputPath 'recombine-timing-menu-transits.jsonl') -Encoding utf8NoBOM
        Entry-ClickTarget $parent -Hover
        $leaves=@($caption.'time/continuous/start',$caption.'time/continuous/end')
        $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $leaves}}).Count -eq 2}
        $items=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $leaves}})|Sort-Object {$_.node.bounds.y1}
        if((@($items|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne ($leaves -join ',')) {throw 'Real continuous-time submenu lost its complete ordered Start/End inventory.'}
    }
    Entry-ClickTarget (Folding-MenuTarget $caption.$Command ($id+'-item'))
    if($Command -cnotin $result.commands) {$result.commands+=$Command}
}
function RecombineTiming-OpenSilence($Before,[string]$Id) {
    $audio=$Before.state.audio
    foreach($field in 'loaded','opening') {Folding-RequireField $audio $field ([bool])}
    Folding-RequireField $audio 'source_generation' ([long])
    if($audio.loaded -or $audio.opening) {throw 'Combined workflow must explicitly open its real audio source after the document is bound.'}
    $caption=$script:recombineTimingCaptions
    Entry-ClickTarget (Folding-MenuTarget $caption.audio ($Id+'-bar') -MenuBar)
    Entry-ClickTarget (Folding-MenuTarget $caption.silence ($Id+'-item'))
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $sample=Grid-Observe ($Id+'-opening');$current=$sample.state.audio
        foreach($field in 'loaded','opening') {Folding-RequireField $current $field ([bool])}
        Folding-RequireField $current 'source_generation' ([long])
        if($current.loaded -and !$current.opening -and $current.source_generation -gt $audio.source_generation) {
            if($current.path -cne 'dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000') {throw 'The accepted audio source differs from the real native Blank Audio command.'}
            if(($sample.state.document|ConvertTo-Json -Depth 8 -Compress) -cne ($Before.state.document|ConvertTo-Json -Depth 8 -Compress) -or
                ($sample.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($Before.state.ass|ConvertTo-Json -Depth 12 -Compress)) {throw 'Opening real blank audio changed document source, history, draft, selection or identity.'}
            [ordered]@{id=$Id;sequence=$sample.state.sequence;process_id=$sample.state.process_id;window_id=$sample.state.window_id;before_generation=$audio.source_generation;accepted_audio=$current;job_deadline_seconds=45;scenario_deadline_seconds=$workerTimeout}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath ($Id+'-audio-ready.json')) -Encoding utf8NoBOM
            if('audio/open/blank' -cnotin $result.commands) {$result.commands+='audio/open/blank'}
            return Folding-Wait ($Id+'-editor-ready')
        }
    } while($deadline.Elapsed.TotalSeconds -lt 45)
    throw 'Native Blank Audio did not accept its own fresh source generation within the fixed 45-second job deadline and original scenario deadline.'
}
function RecombineTiming-Check([string]$Id,$Sample,$Events,$Groups,[int[]]$Foreign,[int]$Active,[int[]]$Selected,[int]$Anchor,[int[]]$Ids,[bool]$Dirty) {
    $null=Structural-Check $Sample $Events $Groups $Foreign $Active $Selected $Anchor $Ids $Dirty
    [ordered]@{id=$Id;events=@($Events);groups=@($Groups);foreign_rows=@($Foreign);active=$Active;selected=@($Selected);anchor=$Anchor;row_ids=@($Ids);modified=$Dirty;draft=$false}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath ($Id+'-oracle.json')) -Encoding utf8NoBOM
    return $Sample
}
function RecombineTiming-History([string]$Id,[string]$Key,$Events,$Groups,[int[]]$Foreign,[int]$Active,[int[]]$Selected,[int[]]$Ids,[bool]$Dirty) {
    $sample=Structural-History $Id $Key $Events $Groups $Foreign $Active $Selected $Ids $Dirty
    return RecombineTiming-Check $Id $sample $Events $Groups $Foreign $Active $Selected $Active $Ids $Dirty
}
function RecombineTiming-Draft([string]$Id,$Sample,$Before,$Events,$Groups,[int[]]$Foreign,[int]$Active,[int[]]$Selected,[int[]]$Ids,[string]$Start,[string]$End) {
    $null=Folding-Check $Sample $Events $Groups $Foreign $Active $Selected $Active $true $Ids
    $culture=[Globalization.CultureInfo]::InvariantCulture
    if(!$Sample.state.document.draft -or $Sample.state.document.committed_revision -ne $Before.state.document.committed_revision -or
        $Sample.state.document.modified -ne $Before.state.document.modified -or $Sample.state.document.can_undo -ne $Before.state.document.can_undo -or
        $Sample.state.document.can_redo -ne $Before.state.document.can_redo -or
        [TimeSpan]::Parse($Sample.state.grid.fields.start.text,$culture) -ne [TimeSpan]::Parse($Start,$culture) -or
        [TimeSpan]::Parse($Sample.state.grid.fields.end.text,$culture) -ne [TimeSpan]::Parse($End,$culture)) {throw ('Staged native timing changed committed source/history or failed its independent range oracle: '+$Id)}
}
function Entry-Scenario {
    $result.commands=@()
    $script:recombineTimingCaptions=@{subtitle='Subtitle';timing='Timing';audio='Audio';silence='Open 2h30 Blank Audio';continuous='Make Times Continuous';'edit/line/recombine'='Recombine Lines';'time/continuous/start'='Change Start';'time/continuous/end'='Change End';'time/lead/both'='Add lead in and out'}
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false};Lead=@{IN=120;OUT=230}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in'))
    $lines=$raw -split '\r?\n';$source=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'})
    if($source.Count -ne 64) {throw 'Combined fixture must retain its explicit 64-row source inventory.'}
    $events=@($source|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    Grid-EditEvent $events 0 1 '0:00:00.05';Grid-EditEvent $events 0 2 '0:00:01.25'
    Grid-EditEvent $events 1 9 'こんにちは café🌏'
    Grid-EditEvent $events 2 1 '0:00:01.00';Grid-EditEvent $events 2 2 '0:00:01.50';Grid-EditEvent $events 2 9 ''
    Grid-EditEvent $events 3 1 '0:00:02.00';Grid-EditEvent $events 3 2 '0:00:03.00';Grid-EditEvent $events 3 9 'café 😀'
    Grid-EditEvent $events 4 1 '0:00:03.00';Grid-EditEvent $events 4 2 '0:00:04.00';Grid-EditEvent $events 4 9 'café 😀\N東京 Ω'
    Grid-EditEvent $events 5 1 '0:00:04.00';Grid-EditEvent $events 5 2 '0:00:05.00';Grid-EditEvent $events 5 9 '東京 Ω'
    Grid-EditEvent $events 6 1 '0:00:06.00';Grid-EditEvent $events 6 2 '0:00:07.00';Grid-EditEvent $events 6 9 'متابعة Ελληνικά'
    Grid-EditEvent $events 7 9 'café🌏'
    foreach($row in 8,9) {Grid-EditEvent $events $row 9 '重复 Русский'}
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'})
    $script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $marked=@($events)
    foreach($pair in @(@(0,'{=0}'),@(3,'{=0=1}'),@(5,'{=2}'),@(11,'{=3}'),@(13,'{=4}'))) {$p=$marked[$pair[0]].Split(',',10);$p[9]=$pair[1]+$p[9];$marked[$pair[0]]=$p -join ','}
    $eventIndex=0;$generated=@(foreach($line in $lines) {if($line -cmatch '^(Dialogue|Comment):') {$marked[$eventIndex];$eventIndex++} else {$line}})
    $path=Join-Path $outputPath 'recombined-timing Ω.ass';[IO.File]::WriteAllText($path,($generated -join "`n"))
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false));$original=@($events)
    [ordered]@{events=@($original);styles=@($foldingStyles);info=@($foldingInfo);attachments=@($foldingAttachments);groups=@($groups);foreign_rows=@(0,3);lead_in_ms=120;lead_out_ms=230;audio_auto_commit=$false}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'recombine-timing-original-oracle.json') -Encoding utf8NoBOM
    $inputHash=Folding-Disk $path $original $groups @(0,3) 'recombine-timing-input'
    $null=Entry-Start 'recombine-timing-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'recombine-timing-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=RecombineTiming-Check 'recombine-timing-initial' $initial $original $groups @(0,3) 0 @(0) 0 $ids $false
    if($initial.state.document.can_undo -or $initial.state.document.can_redo -or $initial.state.grid.visible_rows -ge $initial.state.grid.total_rows -or @($ids|Sort-Object -Unique).Count -ne 64) {throw 'Combined workflow requires a clean, uniquely identified multilingual source extending beyond its folded native viewport.'}
    Entry-Evidence 'EntryRecombineTimingInitialMultilingualFoldedCompleteSource' $initial.tree -Image

    RecombineTiming-Commands $initial $false $true $false
    $initial=RecombineTiming-OpenSilence $initial 'recombine-timing-first-audio'
    RecombineTiming-Commands $initial $false $true $true
    $noncontiguous=Structural-Select $initial @(0,2);RecombineTiming-Commands $noncontiguous $true $false $true
    Entry-TypeTarget (Grid-Field $noncontiguous 'end') '0:00:00.50'
    $invalid=Grid-Wait 'recombine-timing-invalid-draft' {param($s) $s.document.draft}
    RecombineTiming-Commands $invalid $false $false $false
    $null=Folding-Check $invalid $original $groups @(0,3) 2 @(0,2) 2 $true $ids
    if($invalid.state.document.committed_revision -ne $noncontiguous.state.document.committed_revision -or $invalid.state.document.modified -or $invalid.state.document.can_undo) {throw 'Invalid timing input changed the complete source before a combined command.'}
    Entry-TypeTarget (Grid-Field $invalid 'end') '0:00:01.50'
    $valid=Folding-Wait 'recombine-timing-invalid-restored' {param($s) !$s.document.draft}
    $null=RecombineTiming-Check 'recombine-timing-invalid-restored' $valid $original $groups @(0,3) 2 @(0,2) 2 $ids $false
    Entry-Evidence 'EntryRecombineTimingSelectionArityAndInvalidDraftGuards' $valid.tree

    $textRow=Structural-Select $valid @(6);Entry-ClickTarget (Grid-Field $textRow 'body');Entry-Key 'Ctrl+End'
    $body=$original[6].Split(',',10)[9];$suffix=' Ж😀';$textEvents=@($original);Grid-EditEvent $textEvents 6 9 ($body+$suffix)
    $null=Entry-Request 'IO' $textRow.state.window_id ('!Type:'+$suffix)
    $text=Folding-Wait 'recombine-timing-text' {param($s) $s.document.modified}
    $null=RecombineTiming-Check 'recombine-timing-text' $text $textEvents $groups @(0,3) 6 @(6) 6 $ids $true
    Visual-Bookmark $text ($body+$suffix) ($body.Length+$suffix.Length) ($body.Length+$suffix.Length)
    $null=RecombineTiming-History 'recombine-timing-text-undo' 'Ctrl+Z' $original $groups @(0,3) 6 @(6) $ids $false
    $text=RecombineTiming-History 'recombine-timing-text-redo' 'Ctrl+Y' $textEvents $groups @(0,3) 6 @(6) $ids $true
    Entry-Evidence 'EntryRecombineTimingNativeUnicodeTextBookmarkUndoRedo' $text.tree -Image

    $range=Structural-Select $text @(2,6) -Range
    $null=RecombineTiming-Check 'recombine-timing-hidden-selection' $range $textEvents $groups @(0,3) 6 @(2..6) 2 $ids $true
    $combined=@($textEvents[0..1])+@($textEvents[3])+@($textEvents[5..63]);Grid-EditEvent $combined 2 2 '0:00:04.00';Grid-EditEvent $combined 3 1 '0:00:03.00'
    $combinedIds=@($ids[0..1])+@($ids[3])+@($ids[5..63]);$combinedGroups=@((Folding-Group '101' 2 3 $true),(Folding-Group '202' 9 11 $false))
    RecombineTiming-Menu 'edit/line/recombine'
    $recombined=Folding-Wait 'recombine-timing-hidden-result' {param($s) $s.grid.total_source_rows -eq 62}
    $null=RecombineTiming-Check 'recombine-timing-hidden-result' $recombined $combined $combinedGroups @(0,2) 4 @(2,3,4) 4 $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-hidden-undo' 'Ctrl+Z' $textEvents $groups @(0,3) 6 @(2..6) $ids $true
    $recombined=RecombineTiming-History 'recombine-timing-hidden-redo' 'Ctrl+Y' $combined $combinedGroups @(0,2) 4 @(2,3,4) $combinedIds $true
    Entry-Evidence 'EntryRecombineTimingHiddenSourceRecombinePreservesIdsMetadataFolds' $recombined.tree -Image

    $range=Structural-Select $recombined @(2,4) -Range
    $starts=@($combined);Grid-EditEvent $starts 3 1 '0:00:04.00';Grid-EditEvent $starts 4 1 '0:00:05.00'
    RecombineTiming-Menu 'time/continuous/start'
    $start=Folding-Wait 'recombine-timing-continuous-start' {param($s) $s.document.committed_revision -gt $range.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-continuous-start' $start $starts $combinedGroups @(0,2) 4 @(2..4) 2 $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-start-undo' 'Ctrl+Z' $combined $combinedGroups @(0,2) 4 @(2..4) $combinedIds $true
    $start=RecombineTiming-History 'recombine-timing-start-redo' 'Ctrl+Y' $starts $combinedGroups @(0,2) 4 @(2..4) $combinedIds $true
    Entry-Evidence 'EntryRecombineTimingContinuousStartIncludesHiddenRowsAndHistory' $start.tree

    $clampSelection=Structural-Select $start @(4,0);RecombineTiming-Commands $clampSelection $true $false $true
    RecombineTiming-Menu 'time/lead/both';$clampDraft=Grid-Wait 'recombine-timing-clamp-draft' {param($s) $s.document.draft}
    RecombineTiming-Draft 'clamp' $clampDraft $clampSelection $starts $combinedGroups @(0,2) 0 @(0,4) $combinedIds '0:00:00.00' '0:00:01.48'
    Entry-ClickTarget (Grid-Field $clampDraft 'end');Entry-Key 'Enter';$clampedEvents=@($starts);Grid-EditEvent $clampedEvents 0 1 '0:00:00.00';Grid-EditEvent $clampedEvents 0 2 '0:00:01.48'
    $clamped=Folding-Wait 'recombine-timing-clamp-committed' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $clampSelection.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-clamp-committed' $clamped $clampedEvents $combinedGroups @(0,2) 0 @(0,4) 0 $combinedIds $true
    $leadSelection=Structural-Select $clamped @(2,4);RecombineTiming-Menu 'time/lead/both'
    $leadDraft=Grid-Wait 'recombine-timing-lead-draft' {param($s) $s.document.draft}
    RecombineTiming-Draft 'normal-lead' $leadDraft $leadSelection $clampedEvents $combinedGroups @(0,2) 4 @(2,4) $combinedIds '0:00:04.88' '0:00:07.23'
    Entry-ClickTarget (Grid-Field $leadDraft 'end');Entry-Key 'Enter';$leads=@($clampedEvents);Grid-EditEvent $leads 4 1 '0:00:04.88';Grid-EditEvent $leads 4 2 '0:00:07.23'
    $lead=Folding-Wait 'recombine-timing-lead-committed' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $leadSelection.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-lead-committed' $lead $leads $combinedGroups @(0,2) 4 @(2,4) 4 $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-lead-undo' 'Ctrl+Z' $clampedEvents $combinedGroups @(0,2) 4 @(2,4) $combinedIds $true
    $lead=RecombineTiming-History 'recombine-timing-lead-redo' 'Ctrl+Y' $leads $combinedGroups @(0,2) 4 @(2,4) $combinedIds $true
    Entry-Evidence 'EntryRecombineTimingLeadBothNoncontiguousClampAndHistory' $lead.tree -Image

    $range=Structural-Select $lead @(2,4) -Range;$ends=@($leads);Grid-EditEvent $ends 3 2 '0:00:04.88'
    RecombineTiming-Menu 'time/continuous/end'
    $end=Folding-Wait 'recombine-timing-continuous-end' {param($s) $s.document.committed_revision -gt $range.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-continuous-end' $end $ends $combinedGroups @(0,2) 4 @(2..4) 2 $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-end-undo' 'Ctrl+Z' $leads $combinedGroups @(0,2) 4 @(2..4) $combinedIds $true
    $end=RecombineTiming-History 'recombine-timing-end-redo' 'Ctrl+Y' $ends $combinedGroups @(0,2) 4 @(2..4) $combinedIds $true
    Entry-Evidence 'EntryRecombineTimingContinuousEndIncludesHiddenRowsAndHistory' $end.tree -Image

    $single=Structural-Select $end @(2);Entry-TypeTarget (Grid-Field $single 'end') '0:00:04.40'
    $draft=Grid-Wait 'recombine-timing-explicit-draft' {param($s) $s.document.draft}
    RecombineTiming-Draft 'explicit-end' $draft $single $ends $combinedGroups @(0,2) 2 @(2) $combinedIds '0:00:02.00' '0:00:04.40'
    Entry-Key 'Enter';$timed=@($ends);Grid-EditEvent $timed 2 2 '0:00:04.40'
    $committed=Folding-Wait 'recombine-timing-explicit-commit' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $single.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-explicit-commit' $committed $timed $combinedGroups @(0,2) 2 @(2) 2 $combinedIds $true
    RecombineTiming-Menu 'time/continuous/end'
    $singletonEnd=Folding-Wait 'recombine-timing-singleton-hidden-neighbor' {param($s) $s.document.committed_revision -gt $committed.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-singleton-hidden-neighbor' $singletonEnd $ends $combinedGroups @(0,2) 2 @(2) 2 $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-singleton-command-undo' 'Ctrl+Z' $timed $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-explicit-draft-undo' 'Ctrl+Z' $ends $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-explicit-draft-redo' 'Ctrl+Y' $timed $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    $singletonEnd=RecombineTiming-History 'recombine-timing-singleton-command-redo' 'Ctrl+Y' $ends $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    Entry-Evidence 'EntryRecombineTimingExplicitDraftCommitHasSeparateCommandUndoBoundary' $singletonEnd.tree

    Entry-TypeTarget (Grid-Field $singletonEnd 'end') '0:00:04.40'
    $pending=Grid-Wait 'recombine-timing-command-pending-draft' {param($s) $s.document.draft}
    RecombineTiming-Draft 'command-pending-end' $pending $singletonEnd $ends $combinedGroups @(0,2) 2 @(2) $combinedIds '0:00:02.00' '0:00:04.40'
    RecombineTiming-Menu 'time/continuous/end'
    $pendingResult=Folding-Wait 'recombine-timing-command-applied-pending-draft' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $pending.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-command-applied-pending-draft' $pendingResult $ends $combinedGroups @(0,2) 2 @(2) 2 $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-command-pending-operation-undo' 'Ctrl+Z' $timed $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-command-pending-commit-undo' 'Ctrl+Z' $ends $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    $null=RecombineTiming-History 'recombine-timing-command-pending-commit-redo' 'Ctrl+Y' $timed $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    $singletonEnd=RecombineTiming-History 'recombine-timing-command-pending-operation-redo' 'Ctrl+Y' $ends $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    Entry-Evidence 'EntryRecombineTimingPendingDraftCommandCommitsInTwoUndoBoundaries' $singletonEnd.tree

    $bookmarkSelection=Structural-Select $singletonEnd @(5,1);$bookmarkBody=$ends[1].Split(',',10)[9]
    Entry-ClickTarget (Grid-Field $bookmarkSelection 'body');Entry-Key 'Ctrl+Home';Entry-Key 'Right';Entry-Key 'Shift+Right';Entry-Key 'Shift+Right'
    $bookmarkBefore=Folding-Wait 'recombine-timing-changed-survivor-bookmark' {param($s) $s.document.bookmark.selection_start -eq 1 -and $s.document.bookmark.selection_end -eq 3 -and $s.document.bookmark.insertion_point -eq 3}
    $null=RecombineTiming-Check 'recombine-timing-changed-survivor-bookmark' $bookmarkBefore $ends $combinedGroups @(0,2) 1 @(1,5) 1 $combinedIds $true
    Visual-Bookmark $bookmarkBefore $bookmarkBody 1 3
    $shortened=@($ends);Grid-EditEvent $shortened 1 9 'こんにちは';Grid-EditEvent $shortened 5 1 '0:00:02.10'
    RecombineTiming-Menu 'edit/line/recombine'
    $short=Folding-Wait 'recombine-timing-changed-survivor' {param($s) $s.document.committed_revision -gt $bookmarkBefore.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-changed-survivor' $short $shortened $combinedGroups @(0,2) 1 @(1,5) 1 $combinedIds $true
    Visual-Bookmark $short 'こんにちは' 0 0
    $bookmarkUndo=RecombineTiming-History 'recombine-timing-changed-survivor-undo' 'Ctrl+Z' $ends $combinedGroups @(0,2) 1 @(1,5) $combinedIds $true
    Visual-Bookmark $bookmarkUndo $bookmarkBody 1 3
    $short=RecombineTiming-History 'recombine-timing-changed-survivor-redo' 'Ctrl+Y' $shortened $combinedGroups @(0,2) 1 @(1,5) $combinedIds $true
    Visual-Bookmark $short 'こんにちは' 0 0
    Entry-Evidence 'EntryRecombineTimingSurvivingChangedBodyResetsBookmarkAndUndoRestoresIt' $short.tree -Image
    $singletonEnd=RecombineTiming-History 'recombine-timing-changed-survivor-restored' 'Ctrl+Z' $ends $combinedGroups @(0,2) 1 @(1,5) $combinedIds $true
    Visual-Bookmark $singletonEnd $bookmarkBody 1 3

    $noop=Structural-Select $singletonEnd @(0,4);RecombineTiming-Menu 'edit/line/recombine'
    $noopResult=Folding-Wait 'recombine-timing-unrelated-noop';Structural-NoMutation $noopResult $noop
    $first=Structural-Select $noopResult @(0);RecombineTiming-Menu 'time/continuous/start'
    $noopResult=Folding-Wait 'recombine-timing-first-start-noop';Structural-NoMutation $noopResult $first
    Entry-Evidence 'EntryRecombineTimingNoopCreatesNoContentHistory' $noopResult.tree

    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Combined commands wrote source before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'recombine-timing-save' {param($s) !$s.document.modified}
    $null=RecombineTiming-Check 'recombine-timing-save' $saved $ends $combinedGroups @(0,2) 0 @(0) 0 $combinedIds $false
    $savedHash=Folding-Disk $path $ends $combinedGroups @(0,2) 'recombine-timing-save'
    $null=RecombineTiming-History 'recombine-timing-saved-command-undo' 'Ctrl+Z' $timed $combinedGroups @(0,2) 2 @(2) $combinedIds $true
    $saved=RecombineTiming-History 'recombine-timing-saved-command-redo' 'Ctrl+Y' $ends $combinedGroups @(0,2) 0 @(0) $combinedIds $false
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Undo/Redo changed the persisted combined checkpoint.'}
    Entry-Evidence 'EntryRecombineTimingNormalSavePreservesCompleteAssCheckpoint' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null

    $profilePath=Join-Path $outputPath 'profile/user/config.json';$persistedConfig=[IO.File]::ReadAllText($profilePath)|ConvertFrom-Json
    $persistedConfig.App.Language='zh_CN';$persistedConfig|ConvertTo-Json -Depth 24|Set-Content $profilePath -Encoding utf8NoBOM
    $script:recombineTimingCaptions=@{subtitle='字幕';timing='时间';audio='音频';silence='打开150分钟(2h30min)的空白音频';continuous='使时间连续';'edit/line/recombine'='重组行';'time/continuous/start'='更改开始时间';'time/continuous/end'='更改结束时间';'time/lead/both'='添加开始提前及结束延后'}
    $script:foldingColumnTitles=@('直线','层级','开始时间','结束时间','字/秒','样式','说话人','文本')
    $null=Entry-Start 'recombine-timing-second' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1000);Entry-Picker $path
    $reopen=Folding-Wait 'recombine-timing-reopened' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 62}
    $script:gridIdentity=@{instance=$reopen.state.grid.instance;hwnd=$reopen.state.hwnd;window=$reopen.state.window_id};$reopenIds=@($reopen.state.ass.row_ids)
    $null=RecombineTiming-Check 'recombine-timing-reopened' $reopen $ends $combinedGroups @(0,2) 0 @(0) 0 $reopenIds $false
    if($reopen.state.document.can_undo -or $reopen.state.document.can_redo -or @($reopenIds|Sort-Object -Unique).Count -ne 62 -or (Folding-Disk $path $ends $combinedGroups @(0,2) 'recombine-timing-reopened-disk') -cne $savedHash) {throw 'Chinese fresh process did not reopen the exact complete saved source with clean history and unique new-process row identities.'}
    Entry-Evidence 'EntryRecombineTimingChineseFreshProcessReopensSavedSourceCleanHistory' $reopen.tree -Image
    RecombineTiming-Commands $reopen $false $true $false
    $reopen=RecombineTiming-OpenSilence $reopen 'recombine-timing-second-audio'
    RecombineTiming-Commands $reopen $false $true $true

    $chinesePair=Structural-Select $reopen @(6,7);RecombineTiming-Menu 'edit/line/recombine'
    $chineseEvents=@($ends[0..5])+@($ends[7..61]);Grid-EditEvent $chineseEvents 6 1 '0:00:15.10'
    $chineseIds=@($reopenIds[0..5])+@($reopenIds[7..61]);$chineseGroups=@((Folding-Group '101' 2 3 $true),(Folding-Group '202' 8 10 $false))
    $chineseCombined=Folding-Wait 'recombine-timing-chinese-recombine' {param($s) $s.grid.total_source_rows -eq 61}
    $null=RecombineTiming-Check 'recombine-timing-chinese-recombine' $chineseCombined $chineseEvents $chineseGroups @(0,2) 6 @(6) 6 $chineseIds $true
    RecombineTiming-Menu 'time/continuous/start';$chineseStarts=@($chineseEvents);Grid-EditEvent $chineseStarts 6 1 '0:00:14.95'
    $chineseStart=Folding-Wait 'recombine-timing-chinese-start' {param($s) $s.document.committed_revision -gt $chineseCombined.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-chinese-start' $chineseStart $chineseStarts $chineseGroups @(0,2) 6 @(6) 6 $chineseIds $true
    RecombineTiming-Menu 'time/lead/both';$chineseDraft=Grid-Wait 'recombine-timing-chinese-lead-draft' {param($s) $s.document.draft}
    RecombineTiming-Draft 'chinese-lead' $chineseDraft $chineseStart $chineseStarts $chineseGroups @(0,2) 6 @(6) $chineseIds '0:00:14.83' '0:00:17.53'
    Entry-ClickTarget (Grid-Field $chineseDraft 'end');Entry-Key 'Enter';$chineseFinal=@($chineseStarts);Grid-EditEvent $chineseFinal 6 1 '0:00:14.83';Grid-EditEvent $chineseFinal 6 2 '0:00:17.53'
    $chineseLead=Folding-Wait 'recombine-timing-chinese-lead' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $chineseStart.state.document.committed_revision}
    $null=RecombineTiming-Check 'recombine-timing-chinese-lead' $chineseLead $chineseFinal $chineseGroups @(0,2) 6 @(6) 6 $chineseIds $true
    $null=RecombineTiming-History 'recombine-timing-chinese-lead-undo' 'Ctrl+Z' $chineseStarts $chineseGroups @(0,2) 6 @(6) $chineseIds $true
    $null=RecombineTiming-History 'recombine-timing-chinese-start-undo' 'Ctrl+Z' $chineseEvents $chineseGroups @(0,2) 6 @(6) $chineseIds $true
    $null=RecombineTiming-History 'recombine-timing-chinese-recombine-undo' 'Ctrl+Z' $ends $combinedGroups @(0,2) 7 @(6,7) $reopenIds $false
    $null=RecombineTiming-History 'recombine-timing-chinese-recombine-redo' 'Ctrl+Y' $chineseEvents $chineseGroups @(0,2) 6 @(6) $chineseIds $true
    $null=RecombineTiming-History 'recombine-timing-chinese-start-redo' 'Ctrl+Y' $chineseStarts $chineseGroups @(0,2) 6 @(6) $chineseIds $true
    $chineseLead=RecombineTiming-History 'recombine-timing-chinese-lead-redo' 'Ctrl+Y' $chineseFinal $chineseGroups @(0,2) 6 @(6) $chineseIds $true
    Entry-Evidence 'EntryRecombineTimingChineseMenusContinueRecombineAndTiming' $chineseLead.tree -Image

    Entry-ClickTarget (Grid-Field $chineseLead 'body');Entry-Key 'Ctrl+End';$old=$chineseFinal[6].Split(',',10)[9];$continued=@($chineseFinal);$continuedSuffix=' ไทย😀'
    $null=Entry-Request 'IO' $chineseLead.state.window_id ('!Type:'+$continuedSuffix);Grid-EditEvent $continued 6 9 ($old+$continuedSuffix)
    $edited=Folding-Wait 'recombine-timing-reopened-text' {param($s) $s.grid.fields.body.text -ceq ($old+$continuedSuffix)}
    $null=RecombineTiming-Check 'recombine-timing-reopened-text' $edited $continued $chineseGroups @(0,2) 6 @(6) 6 $chineseIds $true
    Visual-Bookmark $edited ($old+$continuedSuffix) ($old.Length+$continuedSuffix.Length) ($old.Length+$continuedSuffix.Length)
    $null=RecombineTiming-History 'recombine-timing-reopened-text-undo' 'Ctrl+Z' $chineseFinal $chineseGroups @(0,2) 6 @(6) $chineseIds $true
    $redo=RecombineTiming-History 'recombine-timing-reopened-text-redo' 'Ctrl+Y' $continued $chineseGroups @(0,2) 6 @(6) $chineseIds $true
    Entry-Key 'Ctrl+S';$final=Folding-Wait 'recombine-timing-final-save' {param($s) !$s.document.modified}
    $null=RecombineTiming-Check 'recombine-timing-final-save' $final $continued $chineseGroups @(0,2) 6 @(6) 6 $chineseIds $false
    $null=Folding-Disk $path $continued $chineseGroups @(0,2) 'recombine-timing-final-save'
    Entry-Evidence 'EntryRecombineTimingReopenedUnicodeUndoRedoSaveAndBothNormalExits' $final.tree -Image
    Entry-Stop
}
