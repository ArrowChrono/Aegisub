. (Join-Path $PSScriptRoot 'gacui_entry_native_window.ps1')
. (Join-Path $PSScriptRoot 'gacui_config_assertions.ps1')
$script:numericStepCases=@('EntryNumericArrowsAndKeysShareOneRequestForAllFourFields','EntryNumericLiteralBoundariesFallbackAndUnquantizedLiveInput','EntryNumericSelectedOnlyFullMarginTupleHiddenRowsAndNoops','EntryNumericMouseKeyboardEnterDraftProjectionAndExactHistory','EntryNumericPreferencesApplyCancelOkAndLiveStep','EntryNumericMinimumToolbarOriginalResizeAndRebind','EntryNumericSameProfileRestartFullWriterOracleAndNormalClose')
$script:numericIntegrationCase='EntryNumericBlockCalltipSpellingThesaurusMetadataHistoryComposition'
function Assert-NumericStepReport($Report,[string]$Directory,[bool]$Integrated) {
    $expected=@($numericStepCases);if($Integrated){$expected=@($expected[0..4])+@($numericIntegrationCase)+@($expected[5..6])}
    $scenario=if($Integrated){'real-entry-numeric-step-integration'}else{'real-entry-numeric-step'}
    if($Report.status -cne 'passed' -or $Report.scenario -cne $scenario -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
       $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($expected -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count -or
       $Report.launches.Count -ne 2 -or ($Report.launches.phase -join ',') -cne 'numeric-step,numeric-step-restart' -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2 -or
       $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -ge 300000){throw 'Numeric-step report lacks exact cases, bounded duration or two normal same-profile lifetimes.'}
    $closes=@(Get-Content (Join-Path $Directory 'block-move-owned-close.jsonl')|ForEach-Object {ConvertFrom-Json $_})
    if($closes.Count -ne 2){throw 'Numeric-step workflow lacks its two mapped close receipts.'}
    for($i=0;$i -lt 2;$i++) {
        $c=$closes[$i];$l=$Report.launches[$i]
        if($c.phase -cne $l.phase -or $c.process_id -ne $l.process_id -or $c.hwnd -isnot [long] -or $c.hwnd -le 0 -or $c.window_id -isnot [string] -or !$c.window_id -or
           $c.normal_exit -isnot [bool] -or !$c.normal_exit -or $c.disposed -isnot [bool] -or !$c.disposed -or $c.exit_code -isnot [long] -or $c.exit_code -ne 0 -or $l.exit_code -ne 0 -or
           $c.completed_elapsed_ms -ge 300000 -or $c.timeout_ms -le 0 -or $c.timeout_ms -gt 5000){throw 'Numeric-step close lost its actual process/window identity or normal result.'}
    }
    $proof=Get-Content (Join-Path $Directory 'numeric-step-lifetimes.json') -Raw|ConvertFrom-Json
    foreach($name in 'source_unchanged','full_saved_bytes_verified','full_config_verified','full_hotkeys_verified'){if($proof.$name -isnot [bool] -or !$proof.$name){throw ('Numeric-step lifetime lacks '+$name)}}
    if($proof.reseeded -isnot [bool] -or $proof.reseeded -or $proof.extra_native_input -ne 0 -or $proof.native_diagnostics -ne 0 -or $proof.cdb -ne 0){throw 'Numeric-step workflow exceeded its no-reseed/input authorization.'}
    $matrix=Get-Content (Join-Path $Directory 'numeric-boundaries.json') -Raw|ConvertFrom-Json
    if($matrix.Count -ne 10 -or @($matrix.id|Sort-Object -Unique).Count -ne 10 -or @($matrix|Where-Object {$_.passed -isnot [bool] -or !$_.passed}).Count){throw 'Numeric boundary report omitted or failed a literal case.'}
}
function Numeric-Target($Sample,[string]$Field,[string]$Part='editor') {
    $observed=if($Part -ceq 'editor'){$Sample.state.grid.fields.$Field}else{$Sample.state.grid.numeric.$Field.$Part};$b=$observed.bounds
    $kind=if($Part -ceq 'editor'){'SinglelineTextBox'}else{'Button'}
    $targets=@(Entry-Nodes $Sample.tree.MainWindow|Where-Object {$_.node.control -ceq $kind -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2})
    if($targets.Count -ne 1){throw ('Numeric '+$Field+'/'+$Part+' has no unique actual Controls owner.')}
    $target=$targets[0];$native=Entry-NativeWindow $Sample $target.window
    foreach($clip in @($target.window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw ('Numeric '+$Field+'/'+$Part+' is clipped by an actual ancestor.')}}
    if($b.x2 -le $b.x1 -or $b.y2 -le $b.y1 -or [long]$b.x1*$native.dpi -lt 0 -or [long]$b.y1*$native.dpi -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Numeric input allocation escapes the actual native client.'}
    return $target
}
function Numeric-Content($After,$Events,$Before) {
    Grid-Content $After $Events $Before.state.document.active_row @($Before.state.document.selected_rows)
    $expected=ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 30) -AsHashtable;$expected.events=@($Events)
    if((Config-Diff $expected (ConvertFrom-Json ($After.state.ass|ConvertTo-Json -Depth 30) -AsHashtable)).Count -or
       $After.state.inline_thesaurus.document_source_id -cne $Before.state.inline_thesaurus.document_source_id -or $After.state.grid.instance -cne $Before.state.grid.instance -or
       (Config-Diff (ConvertFrom-Json ($Before.state.grid.folding.groups|ConvertTo-Json -Depth 20) -AsHashtable) (ConvertFrom-Json ($After.state.grid.folding.groups|ConvertTo-Json -Depth 20) -AsHashtable)).Count -or ($Before.state.grid.folding.display_to_source -join ',') -cne ($After.state.grid.folding.display_to_source -join ',') -or ($Before.state.grid.folding.source_to_display -join ',') -cne ($After.state.grid.folding.source_to_display -join ',') -or $Before.state.grid.folding.show_column -ne $After.state.grid.folding.show_column){throw 'Numeric request changed complete unrelated ASS metadata, source IDs, fold projection or owner.'}
}
function Numeric-Expected($Events,[int[]]$Rows,[string]$Field,[int]$Value,[int[]]$Margins) {
    $next=@($Events)
    foreach($row in $Rows) {
        if($Field -ceq 'layer'){$parts=$next[$row].Split(',',10);$parts[0]=($parts[0].Split(':')[0])+': '+$Value;$next[$row]=$parts -join ','}
        else {if($Margins.Count -ne 3){throw 'Margin oracle must explicitly specify the complete active triple.'};for($i=0;$i -lt 3;$i++){Grid-EditEvent $next $row (5+$i) ([string]$Margins[$i])}}
    }
    return ,$next
}
function Numeric-Type($Before,[string]$Field,[string]$Text,$Events=$null,[switch]$NoCommit) {
    if($null -eq $Events){$Events=@($Before.state.ass.events);$NoCommit=$true}
    Entry-TypeTarget (Numeric-Target $Before $Field) $Text
    $after=Grid-Wait ('numeric-input-'+$Field) {param($s) $s.grid.fields.$Field.text -ceq $Text -and $s.grid.fields.$Field.focused -and ($s.ass.events -join "`n") -ceq ($Events -join "`n")}
    Numeric-Content $after $Events $Before
    foreach($other in 'start','end','actor','effect','layer','margin_left','margin_right','margin_vertical') {
        if($other -cne $Field -and $after.state.grid.fields.$other.text -cne $Before.state.grid.fields.$other.text){throw ('Live numeric typing replaced another pending field: '+$other)}
    }
    if($after.state.document.draft -ne $Before.state.document.draft){throw 'Live numeric typing committed or discarded pending timing.'}
    $target=Numeric-Target $after $Field;$b=$target.node.bounds
    $documents=@(Entry-Nodes $after.tree.MainWindow|Where-Object {$_.node.elementDocument -and @($_.ancestors|Where-Object {$_.control -ceq 'SinglelineTextBox' -and $_.bounds.x1 -eq $b.x1 -and $_.bounds.y1 -eq $b.y1 -and $_.bounds.x2 -eq $b.x2 -and $_.bounds.y2 -eq $b.y2}).Count -eq 1})
    if($documents.Count -ne 1 -or $documents[0].node.element -cnotmatch '^Document:Selection\(0,(\d+)\)-\(0,(\d+)\)' -or [int]$Matches[1] -ne $Text.Length -or [int]$Matches[2] -ne $Text.Length){throw 'Live numeric input replaced its actual end caret or native document.'}
    if($NoCommit) {
        foreach($key in 'committed_revision','modified','can_undo','can_redo'){if($after.state.document.$key -ne $Before.state.document.$key){throw ('Noncommitting numeric input changed '+$key)}}
    } elseif($after.state.document.committed_revision -le $Before.state.document.committed_revision){throw 'Complete numeric input did not immediately commit its selected-row metadata.'}
    return $after
}
function Numeric-Step($Before,[string]$Field,[string]$Direction,$Events,[switch]$Mouse,[switch]$Noop) {
    if($Mouse){
        if(!$Before.state.grid.numeric.$Field.$Direction.enabled){throw ('Authorized numeric button disabled: '+$Field+'/'+$Direction)}
        Entry-ClickTarget (Numeric-Target $Before $Field $Direction)
    } else {
        Entry-ClickTarget (Numeric-Target $Before $Field)
        $focused=Grid-Wait ('numeric-focus-'+$Field) {param($s) $s.grid.fields.$Field.focused}
        Entry-Key $(if($Direction -ceq 'up'){'Up'}else{'Down'})
    }
    $inputRequest=$sequence
    $parts=$Events[$Before.state.document.active_row].Split(',',10)
    $text=if($Field -ceq 'layer'){$parts[0].Split(':')[1].Trim()}else{$parts[5+@('margin_left','margin_right','margin_vertical').IndexOf($Field)]}
    $after=Grid-Wait ('numeric-step-'+$Field+'-'+$Direction) {param($s) ($s.ass.events -join "`n") -ceq ($Events -join "`n") -and $s.grid.fields.$Field.text -ceq $text}
    Numeric-Content $after $Events $Before
    if($Noop){foreach($key in 'committed_revision','modified','can_undo','can_redo'){if($after.state.document.$key -ne $Before.state.document.$key){throw ('True no-op changed '+$key)}}}
    elseif($after.state.document.committed_revision -le $Before.state.document.committed_revision){throw 'Numeric content update did not publish exactly its expected metadata transaction.'}
    [ordered]@{field=$Field;direction=$Direction;mouse=$Mouse.IsPresent;noop=$Noop.IsPresent;input_request=$inputRequest;last_completed_controls_request=$sequence;barrier_scope='same-main-queue-synchronous-input-before-Controls';before_sequence=$Before.state.sequence;after_sequence=$after.state.sequence;events=$Events;focused_fields=@($after.state.grid.fields.PSObject.Properties|Where-Object {$_.Value.focused}|ForEach-Object Name);buttons=$after.state.grid.numeric.$Field}|ConvertTo-Json -Depth 10 -Compress|Add-Content (Join-Path $outputPath 'numeric-step-requests.jsonl') -Encoding utf8NoBOM
    return $after
}
function Numeric-History($Before,[string]$Key,$Events,[bool]$Dirty,[bool]$CanUndo,[bool]$CanRedo) {
    Entry-Key $Key
    $after=Grid-Wait ('numeric-history-'+$Key) {param($s) $s.document.revision -gt $Before.state.document.revision -and ($s.ass.events -join "`n") -ceq ($Events -join "`n")}
    Numeric-Content $after $Events $Before
    if($after.state.document.modified -ne $Dirty -or $after.state.document.can_undo -ne $CanUndo -or $after.state.document.can_redo -ne $CanRedo -or $after.state.document.draft){throw 'One exact global history command did not restore the expected content/dirty/stack boundary.'}
    return $after
}
function Numeric-FieldGeometry($Sample,[string]$Field) {
    $b=$Sample.state.grid.fields.$Field.bounds
    $kind=if($Field -ceq 'body'){'^DocumentViewer$'}elseif($Field -ceq 'original'){'^MultilineTextBox$'}elseif($Field.StartsWith('format_') -or $Field.StartsWith('time_mode_')){'^(Button|SelectableButton|RadioButton|CheckBox)$'}else{'^SinglelineTextBox$'}
    $targets=@(Entry-Nodes $Sample.tree.MainWindow|Where-Object {$_.node.control -cmatch $kind -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2})
    if($targets.Count -ne 1){throw ('Required '+$Field+' has no unique actual Controls owner.')}
    foreach($clip in @($targets[0].window.bounds)+@($targets[0].ancestors|ForEach-Object bounds)){if(!(Entry-Visible $targets[0].node ([pscustomobject]@{bounds=$clip}))){throw ('Required '+$Field+' is clipped by an actual ancestor.')}}
    if(!(Grid-InMainClient (Grid-MainClient $Sample) $b)){throw ('Required '+$Field+' is outside the mapped native client.')}
    return $targets[0]
}
function Numeric-Splitter($Before) {
    $b=$Before.state.grid.workspace_geometry.main_splitter
    $targets=@(Entry-Nodes $Before.tree.MainWindow|Where-Object {$_.node.layout -ceq 'RowSplitter:1' -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2})
    if($targets.Count -ne 1){throw 'Main editor/grid splitter has no unique observed composition.'}
    $target=$targets[0]
    foreach($clip in @($target.window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw 'Main splitter is clipped by its actual ancestor.'}}
    if(!(Grid-InMainClient (Grid-MainClient $Before) $b)){throw 'Main splitter escapes its mapped native client.'}
    $point=Entry-Point $target;$delta=[int](($Before.state.grid.bounds.y2-$Before.state.grid.bounds.y1)/4);$end=@($point[0],($point[1]+$delta))
    if($delta -le 0){throw 'Grid has no positive bounded splitter-drag extent.'}
    $null=Entry-Request 'IO' $Before.state.window_id ('!MouseMove:'+($point -join ','));$null=Entry-Request 'IO' $Before.state.window_id ('!LeftDown:'+($point -join ','))
    $null=Entry-Request 'IO' $Before.state.window_id ('!MouseMove:'+($end -join ','));$null=Entry-Request 'IO' $Before.state.window_id ('!LeftUp:'+($end -join ','))
    $after=Grid-Wait 'numeric-main-splitter-moved' {param($s) $s.grid.workspace_geometry.main_splitter.y1 -gt $b.y1}
    Grid-PreserveEditor $after $Before
    return $after
}
function Numeric-Layout($Before,[string]$Id) {
    $sample=Grid-Observe $Id;$geometry=Grid-MainClient $sample
    $minimum=$sample.state.grid.workspace_geometry
    if($minimum.preferred_minimum.x2 -ne 1040 -or $minimum.preferred_minimum.y2 -ne 740 -or $minimum.cached_minimum.x2 -gt 1040 -or $minimum.cached_minimum.y2 -gt 740){throw 'Numeric layout increased the existing main-window minimum.'}
    foreach($field in 'layer','margin_left','margin_right','margin_vertical') {
        $n=$sample.state.grid.numeric.$field;$t=$sample.state.grid.fields.$field.bounds
        foreach($part in 'editor','up','down'){$null=Numeric-Target $sample $field $part}
        if($n.up.text -cne '▲' -or $n.down.text -cne '▼' -or $n.up.bounds.x1 -lt $t.x2 -or $n.down.bounds.x1 -lt $t.x2 -or $n.up.bounds.y2 -gt $n.down.bounds.y1){throw 'Spinner arrows overlap the text or each other.'}
        $elements=@(Entry-Nodes $sample.tree.MainWindow|Where-Object {$_.node.elementDocument -and @($_.ancestors|Where-Object {$_.control -ceq 'SinglelineTextBox' -and $_.bounds.x1 -eq $t.x1 -and $_.bounds.y1 -eq $t.y1 -and $_.bounds.x2 -eq $t.x2 -and $_.bounds.y2 -eq $t.y2}).Count -eq 1})
        if($elements.Count -ne 1 -or (Entry-NodeText $elements[0].node) -cne $sample.state.grid.fields.$field.text){throw 'Numeric text is not represented by one actual native document.'}
        $view=$elements[0].node.bounds
        if($n.caret_begin.y2 -le $n.caret_begin.y1 -or $n.caret_end.y2 -le $n.caret_end.y1 -or $n.caret_end.x1 -le $n.caret_begin.x1 -or $n.caret_begin.x1 -lt 0 -or $n.caret_end.x2 -gt $view.x2-$view.x1){throw 'Complete numeric text is unmeasured or horizontally clipped within its actual document allocation.'}
    }
    foreach($field in @('start','end','duration','body')+@(0..2|ForEach-Object {'time_mode_'+$_})+@(0..8|ForEach-Object {'format_'+$_})){$null=Numeric-FieldGeometry $sample $field}
    $native=Entry-NativeWindow $sample $sample.tree.MainWindow
    [ordered]@{id=$Id;sequence=$sample.state.sequence;window_id=$sample.state.window_id;hwnd=$native.hwnd;dpi=$native.dpi;native_client=$native.client;native_outer=$native.window.Bounds;geometry=$minimum;fields=$sample.state.grid.fields;numeric=$sample.state.grid.numeric}|ConvertTo-Json -Depth 15 -Compress|Add-Content (Join-Path $outputPath 'numeric-layout.jsonl') -Encoding utf8NoBOM
    Grid-PreserveEditor $sample $Before
    Entry-CaptureImage $Id $sample.tree
    return $sample
}
function Numeric-ClearSelection($Before) {
    $matchedRows=@(for($i=0;$i -lt $Before.state.ass.events.Count;$i++){if($Before.state.ass.events[$i].Split(',',10)[4] -ceq '人物Ω'){$i}})
    if(($matchedRows -join ',') -cne '0' -or ($Before.state.document.selected_rows -join ',') -cne '0' -or $Before.state.document.active_row -ne 0){throw 'The literal Select Lines subtract fixture does not match exactly its one selected active Dialogue.'}
    Entry-Menu 'Subtitle' 'Select Lines...'
    $sample=Grid-Wait 'numeric-select-dialog' {param($s) $s.tools.select_lines.open}
    $selection=$sample.state.tools.select_lines;$window=Entry-Window $sample.tree 'Select';$native=Entry-NativeWindow $sample $window
    if($selection.window_id -cne $window.windowId -or $selection.hwnd -ne $native.hwnd -or !$native.window.Enabled -or $native.window.Owner -ne $sample.state.hwnd -or $selection.text -cne '人物Ω'){throw 'Select Lines has the wrong actual owner or literal match text.'}
    $fields=@{matches=$true;unmatching=$false;caseSensitive=$true;exact=$true;contains=$false;regex=$false;textField=$false;styleField=$false;actorField=$true;effectField=$false;dialogue=$true;comments=$true;set=$false;add=$false;subtract=$true;intersect=$false}
    if(@($selection.fields.PSObject.Properties).Count -ne $fields.Count){throw 'Select Lines did not expose all real exclusive-choice and checkbox states.'}
    foreach($key in $fields.Keys){if($selection.fields.$key -isnot [bool] -or $selection.fields.$key -ne $fields[$key]){throw ('Actual Select Lines option differs from the independent seed: '+$key)}}
    $accept=$null
    foreach($key in @('text')+@($fields.Keys)+@('accept')) {
        $control=$selection.targets.$key;$b=$control.bounds
        $kind=if($key -ceq 'text'){'^SinglelineTextBox$'}elseif($key -ceq 'accept'){'^Button$'}else{'^(RadioButton|CheckBox)$'}
        $nodes=@(Entry-Nodes $window|Where-Object {$_.node.control -cmatch $kind -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2})
        if($nodes.Count -ne 1 -or !$control.enabled -or !$control.visible){throw ('Select Lines control is missing, disabled or hidden: '+$key)}
        $target=$nodes[0]
        foreach($clip in @($window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw ('Select Lines control is clipped by an actual ancestor: '+$key)}}
        if($b.x2 -le $b.x1 -or $b.y2 -le $b.y1 -or $b.x1 -lt 0 -or $b.y1 -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Select Lines target escapes the actual mapped native client.'}
        if($key -ceq 'accept'){$accept=$target}
    }
    Entry-CaptureImage 'numeric-select-dialog' $sample.tree 'Select'
    Entry-ClickTarget $accept
    $after=Grid-Wait 'numeric-empty-selection' {param($s) !$s.tools.select_lines.open -and $s.document.active_row -eq 0 -and !$s.document.selected_rows.Count}
    Grid-Content $after @($Before.state.ass.events) 0 @()
    if((Config-Diff (ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 30) -AsHashtable) (ConvertFrom-Json ($after.state.ass|ConvertTo-Json -Depth 30) -AsHashtable)).Count){throw 'Selection subtraction changed complete ASS contents or row IDs.'}
    foreach($key in 'committed_revision','modified','can_undo','can_redo'){if($after.state.document.$key -ne $Before.state.document.$key){throw 'Selection subtraction created content dirty or history.'}}
    [ordered]@{route='Subtitle/Select Lines';seed_purpose='Subtract exactly one matched selected Actor without a zero-count native notification';matched_source_rows=$matchedRows;removed_rows=@(0);before_sequence=$Before.state.sequence;dialog_sequence=$sample.state.sequence;after_sequence=$after.state.sequence;window_id=$window.windowId;hwnd=$native.hwnd;actual_dialog=$selection;selected_after=@($after.state.document.selected_rows);active_after=$after.state.document.active_row;extra_native_input=0}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'numeric-empty-selection-route.json') -Encoding utf8NoBOM
    return $after
}
function Numeric-Preference([int]$Draft,[string]$Action,[int]$Accepted,$ExpectedConfig) {
    $before=Grid-Observe 'numeric-before-preferences';$null=Entry-Preferences;Entry-Page 'Interface'
    Entry-Form 'Margin spin step' ([string]$Draft);$null=Entry-FormReadback 'Margin spin step' ([string]$Draft)
    if((Grid-Observe 'numeric-pending-preferences').state.grid.margin_spin_step -ne $before.state.grid.margin_spin_step){throw 'Unaccepted preference draft reached the open editor.'}
    Entry-Click $Action 'Preferences'
    if($Action -ceq 'Apply'){$null=Grid-Wait 'numeric-preferences-accepted' {param($s) $s.grid.margin_spin_step -eq $Accepted};$null=Entry-ClosePreferences}
    else {$null=Entry-Wait {param($t) !@($t.SubWindows|Where-Object title -CEQ 'Preferences').Count}}
    $after=Grid-Wait 'numeric-preferences-returned' {param($s) $s.grid.margin_spin_step -eq $Accepted}
    Numeric-Content $after @($before.state.ass.events) $before
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {Check-Process;$config=Calltip-Config;$changes=Config-Diff $ExpectedConfig $config;if(!$changes.Count){break};$null=Entry-Tree}while($deadline.Elapsed.TotalSeconds -lt 5)
    if($changes.Count){throw 'Accepted Preferences did not persist exactly the complete independent config oracle.'}
    return $after
}
function Entry-Scenario {
    $script:calltipSizes=@{};$script:thesaurusInteraction=0;$seed=Block-Seed;$seed.Subtitle.'Edit Box'.'Margin Spin Step'=1
    $seed.Tool.'Select Lines'=@{Text='人物Ω';Condition=0;Mode=0;Field=2;Action=2;Match=@{Case=$true;Dialogue=$true;Comment=$true}}
    $seed|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $hotkeys=Block-HotkeyRows
    $script:blockOracle=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/block-move-oracle.json'))) -AsHashtable -Depth 30
    $script:thesaurusOracle=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/inline-thesaurus-oracle.json'))) -AsHashtable -Depth 30
    $cases=Get-Content (Join-Path $repo 'tests/smoke/fixtures/gacui/numeric-step-oracle.json') -Raw|ConvertFrom-Json
    $fixture=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/numeric-step.ass.in'));$lines=$fixture -split '\r?\n'
    $events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});$original=@($events)
    $script:gridStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:blockInfo=@(($fixture -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -cmatch '^[^\[;\s][^:]*:'})
    $script:blockStyleFormat=@($lines|Where-Object {$_ -cmatch '^Format: Name'})[0];$script:blockEventFormat=@($lines|Where-Object {$_ -cmatch '^Format: Layer'})[0]
    $script:gridInput=Join-Path $outputPath 'numeric-step-input.ass';[IO.File]::WriteAllText($gridInput,$fixture);$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$gridInput)
    $null=Entry-Start 'numeric-step' -ReadyTitle 'AegisubGac | numeric-step-input.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $initial=Grid-WaitDocumentBinding 'numeric-initial' $gridInput 10;$initial=Thesaurus-WaitState 'en_US' 'Ready'
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0)
    if($initial.state.document.modified -or $initial.state.document.can_undo -or $initial.state.document.can_redo -or $initial.state.document.draft -or $initial.state.grid.folding.groups.Count -ne 1 -or !$initial.state.grid.folding.groups[0].collapsed -or $initial.state.grid.margin_spin_step -ne 1){throw 'Numeric fixture did not open pristine with its expected fold/step.'}
    $at=$initial
    foreach($contract in @(@('layer',6,5),@('margin_left',13,12),@('margin_right',-22,-23),@('margin_vertical',35,34))) {
        $field=$contract[0];$up=[int]$contract[1];$down=[int]$contract[2];$margins=@(12,-23,34)
        if($field -cne 'layer'){$margins[@('margin_left','margin_right','margin_vertical').IndexOf($field)]=$up}
        $expected=Numeric-Expected $events @(0) $field $up $margins
        $at=Numeric-Step $at $field 'up' $expected -Mouse
        $at=Numeric-Step $at $field 'down' $events -Mouse
        $at=Numeric-Step $at $field 'up' $expected
        $at=Numeric-Step $at $field 'down' $events
    }
    $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
    Entry-ClickTarget (Numeric-Target $at 'layer');$before=Grid-Wait 'numeric-modifier-focus' {param($s) $s.grid.fields.layer.focused};Entry-Key 'Shift+Up'
    $at=Grid-Observe 'numeric-shift-does-not-step';Numeric-Content $at $events $before
    foreach($key in 'committed_revision','modified','can_undo','can_redo'){if($at.state.document.$key -ne $before.state.document.$key){throw 'Modified numeric arrow performed a metadata step.'}}
    Entry-Evidence $numericStepCases[0] $at.tree -Image
    $matrix=@()
    foreach($case in $cases) {
        $at=Block-Row $at $case.row;$margins=@($events[$case.row].Split(',',10)[5..7]|ForEach-Object {[int]$_})
        if($case.field -cne 'layer'){$margins[@('margin_left','margin_right','margin_vertical').IndexOf($case.field)]=$case.value}
        $expected=Numeric-Expected $events @($case.row) $case.field $case.value $margins
        $at=Numeric-Step $at $case.field $case.direction $expected -Mouse:([bool]$case.mouse) -Noop:([bool]$case.noop)
        $matrix+=@([ordered]@{id=$case.id;contract=$case;sequence=$at.state.sequence;passed=$true})
        if(!$case.noop){$at=Numeric-History $at 'Ctrl+Z' $events $false $false $true}
    }
    $matrix|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'numeric-boundaries.json') -Encoding utf8NoBOM
    $at=Block-Row $at 0
    foreach($case in @(@('layer','',6),@('layer','bad',6),@('layer','2147483648',214748365),@('margin_left','',13),@('margin_left','bad',13),@('margin_left','2147483648',10000),@('layer',' +42 ',43))) {
        $typed=@($events)
        if($case[1] -ceq '2147483648'){$typed=Numeric-Expected $events @(0) $case[0] $(if($case[0] -ceq 'layer'){214748364}else{10000}) @(10000,-23,34)}
        elseif($case[1] -ceq ' +42 '){$typed=Numeric-Expected $events @(0) 'layer' 42 @()}
        $at=Numeric-Type $at $case[0] $case[1] $typed -NoCommit:($case[1] -cin @('','bad'));$margins=@(12,-23,34);if($case[0] -ceq 'margin_left'){$margins[0]=$case[2]}
        $expected=Numeric-Expected $events @(0) $case[0] $case[2] $margins
        $at=Numeric-Step $at $case[0] 'up' $expected -Mouse -Noop:($case[0] -ceq 'margin_left' -and $case[1] -ceq '2147483648')
        $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
    }
    foreach($case in @(@('margin_left','10001',10000,'down',9999),@('layer','-5',0,'up',1))) {
        $margins=if($case[0] -ceq 'margin_left'){@(10000,-23,34)}else{@()}
        $typed=Numeric-Expected $events @(0) $case[0] $case[2] $margins
        $at=Numeric-Type $at $case[0] $case[1] $typed
        if($at.state.grid.numeric.($case[0]).valid){throw 'Field-range overflow was disguised as valid spinner text.'}
        $margins=if($case[0] -ceq 'margin_left'){@(9999,-23,34)}else{@()}
        $expected=Numeric-Expected $events @(0) $case[0] $case[4] $margins
        $at=Numeric-Step $at $case[0] $case[3] $expected
        $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
    }
    Entry-Evidence $numericStepCases[1] $at.tree
    $at=Block-Row $at 1;Entry-Key 'Shift+Up';$at=Grid-Wait 'numeric-multi' {param($s) $s.document.active_row -eq 0 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    $expected=Numeric-Expected $events @(0,1) 'margin_left' 13 @(13,-23,34);$at=Numeric-Step $at 'margin_left' 'up' $expected -Mouse
    $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
    $null=Entry-Request 'IO' $at.state.window_id '!KeyDown:Ctrl';try{Grid-Focus $at 0}finally{$null=Entry-Request 'IO' $at.state.window_id '!KeyUp:Ctrl'}
    $at=Grid-Wait 'numeric-active-outside' {param($s) $s.document.active_row -eq 0 -and ($s.document.selected_rows -join ',') -ceq '1'}
    $typed=Numeric-Expected $events @(1) 'margin_left' 101 @(101,-23,34);$at=Numeric-Type $at 'margin_left' '101' $typed
    $expected=Numeric-Expected $events @(1) 'margin_right' -22 @(12,-22,34);$at=Numeric-Step $at 'margin_right' 'up' $expected
    $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
    $at=Block-Row $at 0;Entry-Key 'Ctrl+A';$at=Grid-Wait 'numeric-folded-selection' {param($s) $s.document.selected_rows.Count -eq 12}
    $expected=Numeric-Expected $events @(0..11) 'margin_vertical' 35 @(12,-23,35);$at=Numeric-Step $at 'margin_vertical' 'up' $expected -Mouse
    $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
    $at=Block-Row $at 3;Entry-Key 'Shift+Down';$at=Grid-Wait 'numeric-boundary-propagation-selection' {param($s) $s.document.active_row -eq 4 -and ($s.document.selected_rows -join ',') -ceq '3,4'}
    $expected=Numeric-Expected $events @(3,4) 'margin_left' 10000 @(10000,-10000,10000);$at=Numeric-Step $at 'margin_left' 'up' $expected -Mouse
    $at=Numeric-Step $at 'margin_left' 'up' $expected -Mouse -Noop
    $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
    $at=Block-Row $at 0;$null=Entry-Request 'IO' $at.state.window_id '!KeyDown:Ctrl';try{Grid-Focus $at 0}finally{$null=Entry-Request 'IO' $at.state.window_id '!KeyUp:Ctrl'}
    $retained=Grid-Observe 'numeric-ctrl-retains-last-selected';Numeric-Content $retained $events $at
    $at=Numeric-ClearSelection $retained
    $at=Numeric-Type $at 'layer' '8' $events -NoCommit
    $at=Numeric-Step $at 'layer' 'up' $events -Mouse -Noop
    Entry-Evidence $numericStepCases[2] $at.tree
    $at=Block-Row $at 0
    foreach($route in 'mouse','keyboard','enter') {
        foreach($timing in '0:00:03.87','') {
            Entry-TypeTarget (Grid-Field $at 'end') $timing;Entry-TypeTarget (Grid-Field (Grid-Observe 'numeric-pending-actor') 'actor') 'Pending Ω'
            $at=Grid-Wait 'numeric-pending-drafts' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq $timing -and $s.grid.fields.actor.text -ceq 'Pending Ω'}
            $typed=Numeric-Expected $events @(0) 'layer' 7 @();$at=Numeric-Type $at 'layer' '7' $typed;$at=Numeric-Type $at 'margin_right' 'invalid'
            $expected=Numeric-Expected $events @(0) 'layer' $(if($route -ceq 'enter'){7}else{8}) @()
            if($route -ceq 'enter'){Grid-EditEvent $expected 0 4 'Pending Ω';Entry-ClickTarget (Numeric-Target $at 'layer');Entry-Key 'Enter';$before=$at;$at=Grid-Wait 'numeric-enter-drafts' {param($s) ($s.ass.events -join "`n") -ceq ($expected -join "`n")};Numeric-Content $at $expected $before}
            else {$at=Numeric-Step $at 'layer' 'up' $expected -Mouse:($route -ceq 'mouse')}
            if($at.state.document.draft -or $at.state.grid.fields.end.text -cne '0:00:03.00' -or $at.state.grid.fields.margin_right.text -cne '-23' -or $at.state.grid.fields.actor.text -cne $(if($route -ceq 'enter'){'Pending Ω'}else{'人物Ω'})){throw 'Successful metadata route did not reproject its exact established timing/metadata draft contract.'}
            $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
        }
    }
    $at=Block-Row $at 4;Entry-TypeTarget (Grid-Field $at 'end') '0:00:15.87';$at=Grid-Wait 'numeric-noop-timing' {param($s) $s.document.draft};$at=Numeric-Step $at 'layer' 'up' $events -Mouse -Noop
    if(!$at.state.document.draft -or $at.state.grid.fields.end.text -cne '0:00:15.87'){throw 'True metadata no-op discarded an existing timing draft.'}
    Entry-TypeTarget (Grid-Field $at 'end') '0:00:15.00';$at=Grid-Wait 'numeric-noop-timing-reset' {param($s) !$s.document.draft};$at=Block-Row $at 0
    Entry-Evidence $numericStepCases[3] $at.tree
    $accepted=ConvertFrom-Json ($seed|ConvertTo-Json -Depth 100) -AsHashtable;$accepted.Subtitle.'Edit Box'.'Margin Spin Step'=7
    $at=Numeric-Preference 7 'Apply' 7 $accepted
    $expected=Numeric-Expected $events @(0) 'margin_left' 19 @(19,-23,34);$at=Numeric-Step $at 'margin_left' 'up' $expected -Mouse;$events=@($expected)
    $at=Numeric-Preference 11 'Cancel' 7 $accepted
    $expected=Numeric-Expected $events @(0) 'margin_right' -30 @(19,-30,34);$at=Numeric-Step $at 'margin_right' 'down' $expected;$events=@($expected)
    $expected=Numeric-Expected $events @(0) 'margin_vertical' 5 @(19,-30,5);$at=Numeric-Type $at 'margin_vertical' '5' $expected;Entry-Key 'Enter'
    $at=Grid-Wait 'numeric-unquantized-enter' {param($s) ($s.ass.events -join "`n") -ceq ($expected -join "`n")};$events=@($expected)
    $accepted.Subtitle.'Edit Box'.'Margin Spin Step'=10000;$at=Numeric-Preference 10000 'OK' 10000 $accepted
    $typed=Numeric-Expected $events @(0) 'margin_vertical' 9999 @(19,-30,9999);$at=Numeric-Type $at 'margin_vertical' '9999' $typed;$expected=Numeric-Expected $events @(0) 'margin_vertical' 10000 @(19,-30,10000);$at=Numeric-Step $at 'margin_vertical' 'up' $expected -Mouse;$events=@($expected)
    $typed=Numeric-Expected $events @(0) 'margin_vertical' -9999 @(19,-30,-9999);$at=Numeric-Type $at 'margin_vertical' '-9999' $typed;$expected=Numeric-Expected $events @(0) 'margin_vertical' -10000 @(19,-30,-10000);$at=Numeric-Step $at 'margin_vertical' 'down' $expected;$events=@($expected)
    $accepted.Subtitle.'Edit Box'.'Margin Spin Step'=7;$at=Numeric-Preference 7 'OK' 7 $accepted
    Entry-Evidence $numericStepCases[4] $at.tree
    if($NumericStepIntegration) {
        $at=Block-Row $at 0;$at=Block-Caret $at 7;$changed=@($events);Block-SetBody $changed 0 $blockOracle.composition.menu
        $at=Block-Move $at 'Left' $blockOracle.composition.menu 6 6 $changed;$events=@($changed)
        $at=Block-Caret $at 6;$changed=@($events);Block-SetBody $changed 0 $blockOracle.composition.keyboard
        $at=Block-Move $at 'Left' $blockOracle.composition.keyboard 4 4 $changed;$events=@($changed)
        $body=$blockOracle.composition.keyboard;$parameter=$body.IndexOf('120',[StringComparison]::Ordinal);$at=Block-Caret $at ($parameter+1) ($parameter+2)
        $at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos'))
        $null=Entry-Request 'IO' $at.state.window_id '!Type:9';$body=$blockOracle.composition.calltip;Block-SetBody $events 0 $body
        $at=Grid-Wait 'numeric-combined-calltip' {param($s) $s.grid.fields.body.text -ceq $body -and $s.grid.calltip.revision -eq $s.document.revision};$at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos'))
        $menu=Spelling-Open $at 'speling' -Keyboard;if('spelling' -cnotin $menu.state.inline_spelling.menu.suggestions){throw 'Real spelling menu lacks the independent candidate.'}
        Entry-ClickTarget (Spelling-MenuItem $menu 'spelling');$body=$blockOracle.composition.spelling;Block-SetBody $events 0 $body
        $at=Grid-Wait 'numeric-combined-spelling' {param($s) $s.grid.fields.body.text -ceq $body -and !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text};Grid-Content $at $events 0 @(0)
        $menu=Thesaurus-Open $at 'orbit' ($body.IndexOf('orbit')) 'Shift+F10';$body=$blockOracle.composition.thesaurus;Block-SetBody $events 0 $body;$at=Thesaurus-Apply $menu 0 0 $body $events
        $prior=@($events);$typed=Numeric-Expected $events @(0) 'layer' 17 @();$at=Numeric-Type $at 'layer' '17' $typed;Entry-TypeTarget (Grid-Field $at 'effect') 'Composed Ω';Entry-Key 'Enter';$expected=Numeric-Expected $events @(0) 'layer' 17 @();Grid-EditEvent $expected 0 8 'Composed Ω'
        $at=Grid-Wait 'numeric-combined-metadata-enter' {param($s) ($s.ass.events -join "`n") -ceq ($expected -join "`n")};$events=@($expected)
        $at=Numeric-History $at 'Ctrl+Z' $prior $true $true $true;$at=Numeric-History $at 'Ctrl+Y' $events $true $true $false
        Entry-Evidence $numericIntegrationCase $at.tree -Image
    }
    $at=Block-Row $at 4;$at=Numeric-Layout $at 'numeric-normal-boundary-layout'
    $at=Numeric-Splitter $at;$at=Numeric-Layout $at 'numeric-main-splitter-layout'
    $normalRoot=$at.state.grid.workspace_geometry.root;$session.Resize(1040,740)
    $at=Grid-Wait 'numeric-existing-minimum-ready' {param($s) $r=$s.grid.workspace_geometry.root;$r.x2-$r.x1 -eq 1040 -and $r.y2-$r.y1 -eq 740}
    $at=Numeric-Layout $at 'numeric-minimum-boundary-layout'
    foreach($visible in $false,$true){Entry-Key 'Ctrl+F1';$next=Grid-Wait ('numeric-toolbar-'+$visible) {param($s) $s.grid.integrated.toolbar_visible -eq $visible -and $s.grid.integrated.toolbar_option -eq $visible};Grid-PreserveEditor $next $at;$at=Numeric-Layout $next ('numeric-toolbar-layout-'+$visible)}
    Entry-Click 'Show Original';$at=Grid-Observe 'numeric-original-shown';$null=Numeric-FieldGeometry $at 'original';$at=Numeric-Layout $at 'numeric-original-layout';Entry-Click 'Show Original';$at=Grid-Observe 'numeric-original-hidden'
    $session.Resize(1450,1000)
    $at=Grid-Wait 'numeric-normal-size-restored' {param($s) $r=$s.grid.workspace_geometry.root;$r.x2-$r.x1 -eq $normalRoot.x2-$normalRoot.x1 -and $r.y2-$r.y1 -eq $normalRoot.y2-$normalRoot.y1};$at=Block-Row $at 0
    $beforeSave=$at;$savedPath=Join-Path $outputPath 'numeric-step-saved Ω😀.ass';Entry-Picker $savedPath -SaveAs
    $saved=Grid-Wait 'numeric-first-save' {param($s) $s.document.path -ceq $savedPath -and !$s.document.modified -and !$s.document.draft};Grid-Content $saved $events 0 @(0);Block-SaveState $saved $beforeSave 'numeric-first-save';$savedBytes=Block-SavedFile $savedPath $events 'numeric-first-save'
    Entry-Picker $gridInput;$rebound=Grid-WaitDocumentBinding 'numeric-source-rebind' $gridInput 10;Grid-Content $rebound $original 0 @(0)
    if($rebound.state.inline_thesaurus.document_source_id -ceq $saved.state.inline_thesaurus.document_source_id){throw 'Document rebind did not retire the original source identity.'}
    $changed=Numeric-Expected $original @(0) 'layer' 6 @();$rebound=Numeric-Step $rebound 'layer' 'up' $changed -Mouse;$rebound=Numeric-History $rebound 'Ctrl+Z' $original $false $false $true
    Entry-Picker $savedPath;$saved=Grid-WaitDocumentBinding 'numeric-saved-rebind' $savedPath 10;Grid-Content $saved $events 0 @(0)
    Entry-Evidence $numericStepCases[5] $saved.tree -Image
    Block-Stop;Block-HotkeyMap $hotkeys;if((Config-Diff $accepted (Calltip-Config)).Count){throw 'First normal close changed the complete accepted configuration.'}
    $persisted=Calltip-Config;$script:gridIdentity=$null;$script:thesaurusInteraction=0;$arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath)
    $null=Entry-Start 'numeric-step-restart' -ReadyTitle 'AegisubGac | numeric-step-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $reopened=Grid-WaitDocumentBinding 'numeric-restart' $savedPath 10;$reopened=Thesaurus-WaitState 'en_US' 'Ready';Grid-Content $reopened $events 0 @(0)
    $script:gridIdentity=@{instance=$reopened.state.grid.instance;hwnd=$reopened.state.hwnd;window=$reopened.state.window_id}
    if($reopened.state.grid.margin_spin_step -ne 7 -or $reopened.state.document.modified -or $reopened.state.document.can_undo -or $reopened.state.document.can_redo -or (Config-Diff $persisted (Calltip-Config)).Count){throw 'Same-profile restart changed accepted step/config or retained history.'}
    $expected=Numeric-Expected $events @(0) 'margin_left' 26 @(26,-30,-10000);$reopened=Numeric-Step $reopened 'margin_left' 'up' $expected -Mouse;$events=@($expected)
    $expected=Numeric-Expected $events @(0) 'margin_right' -23 @(26,-23,-10000);$reopened=Numeric-Step $reopened 'margin_right' 'up' $expected;$events=@($expected)
    $beforeSave=$reopened;Entry-Key 'Ctrl+S';$saved=Grid-Wait 'numeric-restart-save' {param($s) !$s.document.modified -and $s.document.revision -gt $beforeSave.state.document.revision -and $s.inline_spelling.revision -eq $s.document.revision}
    Grid-Content $saved $events 0 @(0);Block-SaveState $saved $beforeSave 'numeric-restart-save';$savedBytes=Block-SavedFile $savedPath $events 'numeric-restart-save';Block-Stop
    Block-HotkeyMap $hotkeys;if((Config-Diff $persisted (Calltip-Config)).Count){throw 'Second normal close changed complete accepted configuration.'}
    [ordered]@{reseeded=$false;source_unchanged=([Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -ceq $gridInputBytes);full_saved_bytes_verified=$true;full_config_verified=$true;full_hotkeys_verified=$true;extra_native_input=0;native_diagnostics=0;cdb=0;launches=$result.launches}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'numeric-step-lifetimes.json') -Encoding utf8NoBOM
    Entry-Evidence $numericStepCases[6] $saved.tree
}
