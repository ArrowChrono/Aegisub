. (Join-Path $PSScriptRoot 'gacui_entry_native_window.ps1')
. (Join-Path $PSScriptRoot 'gacui_config_assertions.ps1')
$script:blockMoveCases=@('EntryBlockMoveMenuUnicodeSelectionAndLiteralBoundaryMatrix','EntryBlockMoveSelectedActiveHiddenRowsAndDiscreteDraftHistory','EntryBlockMovePreferencesApplyCancelOkAndFocusBoundaries','EntryBlockMoveLongWrapResizeRebindAndSave','EntryBlockMoveSameProfileRestartUsesAcceptedBindingAndNormalClose')
$script:blockMoveIntegrationCase='EntryBlockMoveCalltipSpellingThesaurusToolbarDraftHistoryComposition'

function Assert-BlockMoveReport($Report,[string]$Directory,[bool]$Integrated) {
    $expected=@($blockMoveCases);if($Integrated){$expected=@('EntryBlockMoveRepresentativeMenuUnicodeSequence')+@($expected[1..2])+@($blockMoveIntegrationCase)+@($expected[3..4])}
    $scenario=if($Integrated){'real-entry-block-move-integration'}else{'real-entry-block-move'}
    if($Report.status -cne 'passed' -or $Report.scenario -cne $scenario -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
       $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($expected -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count -or
       $Report.launches.Count -ne 2 -or ($Report.launches.phase -join ',') -cne 'block-move,block-move-restart' -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2 -or
       $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -ge 300000){throw 'Block move report lacks its complete exact matrix, two lifetimes or original total deadline.'}
    $closes=@(Get-Content (Join-Path $Directory 'block-move-owned-close.jsonl')|ForEach-Object {ConvertFrom-Json $_})
    if($closes.Count -ne 2){throw 'Block move report lacks two actual mapped close receipts.'}
    for($i=0;$i -lt 2;$i++) {
        $c=$closes[$i];$l=$Report.launches[$i]
        if($c.phase -cne $l.phase -or $c.process_id -ne $l.process_id -or $c.hwnd -isnot [long] -or $c.hwnd -le 0 -or $c.window_id -isnot [string] -or !$c.window_id -or
           $c.normal_exit -isnot [bool] -or !$c.normal_exit -or $c.disposed -isnot [bool] -or !$c.disposed -or $c.exit_code -isnot [long] -or $c.exit_code -ne 0 -or $l.exit_code -ne 0 -or
           $c.completed_elapsed_ms -ge 300000 -or $c.timeout_ms -le 0 -or $c.timeout_ms -gt 5000){throw 'Block move close did not preserve actual process/window identity and normal exit.'}
    }
    $oracle=Get-Content (Join-Path $Directory 'block-move-lifetimes.json') -Raw|ConvertFrom-Json
    foreach($name in 'source_unchanged','full_saved_bytes_verified','full_config_verified','full_hotkeys_verified') {if($oracle.$name -isnot [bool] -or !$oracle.$name){throw ('Block move lifetime proof lacks '+$name)}}
    if($oracle.reseeded -isnot [bool] -or $oracle.reseeded -or $oracle.extra_native_input -ne 0 -or $oracle.native_diagnostics -ne 0 -or $oracle.cdb -ne 0){throw 'Block move lifetime exceeded its no-reseed/input contract.'}
    $matrix=Get-Content (Join-Path $Directory 'block-move-matrix.json') -Raw|ConvertFrom-Json
    if($matrix.Count -ne $(if($Integrated){2}else{20}) -or @($matrix|Where-Object {$_.passed -isnot [bool] -or !$_.passed}).Count){throw 'Block move literal matrix has a missing or failed case.'}
}
function Block-Bookmark($Sample,[int]$Anchor,[int]$Caret) {
    $body=$Sample.state.grid.fields.body.text;$native=Visual-Body $Sample.tree $body
    if($native.node.element -cnotmatch '^Document:Selection\(0,(\d+)\)-\(0,(\d+)\)'){throw 'Body has no actual native selection descriptor.'}
    $begin=[int]$Matches[1];$end=[int]$Matches[2];$b=$Sample.state.document.bookmark
    if($begin -ne $Anchor -or $end -ne $Caret -or $b.selection_start -ne [Math]::Min($Anchor,$Caret) -or $b.selection_end -ne [Math]::Max($Anchor,$Caret) -or $b.insertion_point -ne $Caret){throw ('Native direction and UTF-16 bookmark differ: '+$Anchor+','+$Caret)}
}
function Block-Caret($Sample,[int]$Anchor,[int]$Caret=$Anchor) {
    $body=$Sample.state.grid.fields.body.text
    if($Anchor -lt 0 -or $Caret -lt 0 -or $Anchor -gt $body.Length -or $Caret -gt $body.Length){throw 'Literal caret is outside body.'}
    Entry-ClickTarget (Grid-Field $Sample 'body')
    $fromEnd=$Anchor -gt $body.Length/2
    $null=Entry-Request 'IO' $Sample.state.window_id ('!KeyPress:'+$(if($fromEnd){'Ctrl+End'}else{'Ctrl+Home'}))
    $segment=if($fromEnd){$body.Substring($Anchor)}else{$body.Substring(0,$Anchor)}
    $steps=[Globalization.StringInfo]::ParseCombiningCharacters($segment).Length
    for($i=0;$i -lt $steps;$i++){$null=Entry-Request 'IO' $Sample.state.window_id ('!KeyPress:'+$(if($fromEnd){'Left'}else{'Right'}))}
    if($Anchor -ne $Caret){
        $segment=$body.Substring([Math]::Min($Anchor,$Caret),[Math]::Abs($Caret-$Anchor));$steps=[Globalization.StringInfo]::ParseCombiningCharacters($segment).Length
        for($i=0;$i -lt $steps;$i++){$null=Entry-Request 'IO' $Sample.state.window_id ('!KeyPress:'+$(if($Caret -gt $Anchor){'Shift+Right'}else{'Shift+Left'}))}
    }
    $after=Grid-Wait 'block-caret' {param($s) $s.grid.fields.body.focused -and $s.document.bookmark.insertion_point -eq $Caret -and $s.document.bookmark.selection_start -eq [Math]::Min($Anchor,$Caret) -and $s.document.bookmark.selection_end -eq [Math]::Max($Anchor,$Caret)}
    Block-Bookmark $after $Anchor $Caret;Calltip-Preserve $after $Sample -Caret
    return $after
}
function Block-Row($Sample,[int]$Row) {
    Grid-Focus $Sample $Row
    return Grid-Wait ('block-row-'+$Row) {param($s) $s.document.active_row -eq $Row -and ($s.document.selected_rows -join ',') -ceq [string]$Row -and $s.grid.fields.body.text -ceq ($s.ass.events[$Row].Split(',',10)[9] -creplace '^\{(?:=\d+)+\}','')}
}
function Block-Content($Sample,$Events,$Before,[switch]$Draft) {
    $active=$Before.state.document.active_row;$selected=@($Before.state.document.selected_rows)
    Grid-Content $Sample $Events $active $selected
    $expected=ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 30) -AsHashtable;$expected.events=@($Events)
    if((Config-Diff $expected (ConvertFrom-Json ($Sample.state.ass|ConvertTo-Json -Depth 30) -AsHashtable)).Count -or
       $Sample.state.inline_thesaurus.document_source_id -cne $Before.state.inline_thesaurus.document_source_id -or $Sample.state.grid.instance -cne $Before.state.grid.instance -or
       (Config-Diff (ConvertFrom-Json ($Before.state.grid.folding.groups|ConvertTo-Json -Depth 20) -AsHashtable) (ConvertFrom-Json ($Sample.state.grid.folding.groups|ConvertTo-Json -Depth 20) -AsHashtable)).Count -or ($Before.state.grid.folding.display_to_source -join ',') -cne ($Sample.state.grid.folding.display_to_source -join ',') -or ($Before.state.grid.folding.source_to_display -join ',') -cne ($Sample.state.grid.folding.source_to_display -join ',') -or $Before.state.grid.folding.show_column -ne $Sample.state.grid.folding.show_column){throw 'Block operation changed unrelated complete ASS fields, source identity, folds or ownership.'}
    foreach($field in 'start','end','actor','effect','style','layer','margin_left','margin_right','margin_vertical'){if($Sample.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text){throw ('Block movement changed pending or committed '+$field)}}
    if($Sample.state.document.draft -ne $Before.state.document.draft){throw 'Block movement committed or discarded a pending draft.'}
    $null=Spelling-State $Sample
}
function Block-OpenEditMenu {
    $sample=Grid-Observe 'block-edit-menubar-target'
    $targets=@(Entry-Nodes $sample.tree.MainWindow|Where-Object {(Entry-NodeText $_.node) -ceq 'Edit' -and $_.node.element -cmatch '^Label:' -and @($_.ancestors|Where-Object control -CEQ 'MenuBar').Count -eq 1 -and @($_.ancestors|Where-Object control -CEQ 'MenuBarButton').Count -eq 1})
    if($targets.Count -ne 1){throw 'Edit label has no unique actual main MenuBarButton owner.'}
    $target=$targets[0];$native=Entry-NativeWindow $sample $target.window;$b=$target.node.bounds
    foreach($clip in @($target.window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw 'Main Edit menu target is clipped by an actual ancestor.'}}
    if([long]$b.x1*$native.dpi -lt 0 -or [long]$b.y1*$native.dpi -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Main Edit menu target escapes the mapped native client.'}
    Entry-ClickTarget $target
    return Grid-Observe 'block-real-edit-menu'
}
function Block-Move($Before,[string]$Direction,[string]$Expected,[int]$Anchor,[int]$Caret,$Events,[switch]$Key,[switch]$Noop) {
    if($Key){Entry-Key $(if($Direction -ceq 'Left'){'Ctrl+Shift+F8'}else{'Ctrl+Shift+F9'})}
    else {
        $menu=Block-OpenEditMenu
        $id='gacui/edit/block/'+$Direction.ToLowerInvariant();$state=$menu.state.grid.block_commands.$id
        if(!$state.exists -or !$state.enabled -or !$state.item_enabled -or !$state.item_visible_enabled){throw 'Actual Edit block command is missing or disabled.'}
        $target=Spelling-MenuItem $menu ('Move ASS Block '+$Direction) -AnyPopup
        Block-Bookmark $menu $Before.state.grid.block_selection.anchor $Before.state.grid.block_selection.caret
        Entry-ClickTarget $target
    }
    $after=Grid-Wait ('block-move-'+$Direction) {param($s) $s.grid.fields.body.text -ceq $Expected -and $s.document.bookmark.insertion_point -eq $Caret -and $s.document.bookmark.selection_start -eq [Math]::Min($Anchor,$Caret) -and $s.document.bookmark.selection_end -eq [Math]::Max($Anchor,$Caret) -and $s.inline_spelling.revision -eq $s.document.revision}
    Block-Content $after $Events $Before;Block-Bookmark $after $Anchor $Caret
    if($Noop){foreach($field in 'modified','can_undo','can_redo','committed_revision'){if($after.state.document.$field -ne $Before.state.document.$field){throw ('Same-byte/unhandled move changed content history '+$field)}}}
    elseif($after.state.document.committed_revision -le $Before.state.document.committed_revision -or !$after.state.document.can_undo){throw 'Changed block move did not publish its content transaction.'}
    return $after
}
function Block-History($Before,[string]$Key,$Events,[int]$Anchor,[int]$Caret,[bool]$Dirty,[bool]$Undo,[bool]$Redo) {
    Entry-Key $Key;$active=$Before.state.document.active_row;$expected=$Events[$active].Split(',',10)[9] -creplace '^\{(?:=\d+)+\}',''
    $after=Grid-Wait ('block-history-'+$Key) {param($s) $s.document.revision -gt $Before.state.document.revision -and $s.grid.fields.body.text -ceq $expected -and $s.inline_spelling.revision -eq $s.document.revision}
    Block-Content $after $Events $Before;Block-Bookmark $after $Anchor $Caret
    if($after.state.document.modified -ne $Dirty -or $after.state.document.can_undo -ne $Undo -or $after.state.document.can_redo -ne $Redo){throw 'Exactly one global history command did not restore the expected transaction boundary.'}
    return $after
}
function Block-HotkeyRows {
    $map=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json'))) -AsHashtable -Depth 100
    return @(@(foreach($context in $map.Keys){foreach($command in $map[$context].Keys){foreach($chord in $map[$context][$command]){if($chord -isnot [string]){throw 'Hotkey map contains unexpected non-string binding.'};@($context,$command,$chord)|ConvertTo-Json -Compress}}})|Sort-Object -CaseSensitive)
}
function Block-HotkeyMap($Expected) {if((Block-HotkeyRows) -join "`n" -cne ($Expected -join "`n")){throw 'Complete persisted hotkey map differs from the independent accepted map.'}}
function Block-HotkeyField([ValidateSet('Command','Hotkey')][string]$Caption) {
    $sample=Grid-Observe ('block-hotkey-field-'+$Caption);$window=Entry-Window $sample.tree 'Preferences';$nodes=@(Entry-Nodes $window)
    $labels=@($nodes|Where-Object {(Entry-NodeText $_.node) -ceq $Caption -and $_.node.element -cmatch '^Label:' -and @($_.ancestors|Where-Object control -CEQ 'Label').Count -eq 1 -and !@($_.ancestors|Where-Object control -CEQ 'ListView').Count})
    if($labels.Count -ne 1){throw 'Hotkeys form caption has no unique actual Label owner outside its result ListView.'}
    $label=$labels[0];$b=$label.node.bounds
    $fields=@($nodes|Where-Object {$_.node.control -ceq 'SinglelineTextBox' -and $_.node.bounds.x1 -ge $b.x2 -and $_.node.bounds.y1 -le ($b.y1+$b.y2)/2 -and $_.node.bounds.y2 -ge ($b.y1+$b.y2)/2})
    if($fields.Count -ne 1){throw 'Hotkeys form label has no unique actual same-row text input.'}
    $field=$fields[0];$native=Entry-NativeWindow $sample $window
    foreach($target in @($label,$field)){
        foreach($clip in @($window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw 'Hotkeys form label/input is clipped by its actual ancestor.'}}
        $rect=$target.node.bounds
        if([long]$rect.x1*$native.dpi -lt 0 -or [long]$rect.y1*$native.dpi -lt 0 -or [long]$rect.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$rect.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Hotkeys input escapes its mapped modal native client.'}
    }
    return $field
}
function Block-HotkeyReadback([string]$Caption,[string]$Expected) {
    $field=Block-HotkeyField $Caption
    $matches=@(Entry-Nodes $field.window|Where-Object {($_.node.elementDocument -or $null -ne $_.node.elementText) -and (Entry-NodeText $_.node) -ceq $Expected -and $_.node.bounds.x1 -ge $field.node.bounds.x1 -and $_.node.bounds.x2 -le $field.node.bounds.x2 -and $_.node.bounds.y1 -ge $field.node.bounds.y1 -and $_.node.bounds.y2 -le $field.node.bounds.y2})
    if($matches.Count -ne 1){throw 'Actual Hotkeys input does not contain its exact expected value.'}
    return $field
}
function Block-SetBinding([string]$Command,[string]$Chord,[switch]$Existing) {
    Entry-Page 'Hotkeys';$window=Entry-Window (Entry-Tree) 'Preferences'
    $search=@(Entry-Nodes $window|Where-Object {$_.node.control -match 'TextBox'}|Sort-Object {$_.node.bounds.y1})[0];Entry-TypeTarget $search $Command
    $tree=Entry-Wait {param($t) $w=Entry-Window $t 'Preferences';@(Entry-Nodes $w|Where-Object {(Entry-NodeText $_.node) -ceq $(if($Existing){$Command}else{'Default'}) -and @($_.ancestors|Where-Object control -CEQ 'ListView').Count}).Count -eq 1}
    $window=Entry-Window $tree 'Preferences';$row=@(Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq $(if($Existing){$Command}else{'Default'}) -and @($_.ancestors|Where-Object control -CEQ 'ListView').Count})[0]
    if(!(Entry-WithinScrollViews $row)){throw 'Hotkey source row is clipped.'};Entry-ClickTarget $row
    Entry-Click $(if($Existing){'Edit'}else{'New'}) 'Preferences';Entry-TypeTarget (Block-HotkeyField 'Command') $Command
    $capture=Block-HotkeyField 'Hotkey';Entry-ClickTarget $capture;$null=Entry-Request 'IO' $capture.window.windowId ('!KeyPress:'+$Chord)
    $null=Block-HotkeyReadback 'Hotkey' ($Chord -replace '\+','-');$null=Block-HotkeyReadback 'Command' $Command
    $s=Grid-Observe 'block-hotkey-pending'
    $labels=@(Entry-Nodes (Entry-Window $s.tree 'Preferences')|ForEach-Object {Entry-NodeText $_.node})
    $description=if($Command.EndsWith('/left')){'Move the ASS override, comment or escape block at the body caret one step left'}else{'Move the ASS override, comment or escape block at the body caret one step right'}
    if($description -cnotin $labels){throw 'Hotkeys catalog does not show a localized block command name/description.'}
    return $s
}
function Block-Stop {
    Check-Process;$sample=Grid-Observe 'block-owned-normal-close';$native=Entry-NativeWindow $sample $sample.tree.MainWindow
    if($sample.tree.MainWindow.windowId -cne $sample.state.window_id -or $native.hwnd -ne $sample.state.hwnd -or $native.hwnd -ne $session.MainWindow.ToInt64() -or $native.window.ProcessId -ne $session.Process.Id -or !$native.window.Enabled){throw 'Normal close lacks this lifetime enabled mapped main HWND.'}
    $close=[ordered]@{phase=$phase;sequence=$sample.state.sequence;process_id=$session.Process.Id;window_id=$sample.state.window_id;hwnd=$native.hwnd;started_elapsed_ms=$watch.ElapsedMilliseconds;completed_elapsed_ms=$null;timeout_ms=$null;exit_code=$null;normal_exit=$false;disposed=$false}
    try {
        $session.CloseOwnedWindow([long]$native.hwnd);$remaining=[Math]::Min(5000,$workerTimeout*1000-$watch.ElapsedMilliseconds);$close.timeout_ms=$remaining
        if($remaining -le 0){throw [TimeoutException]::new('Block move close exceeded original deadline.')}
        $exit=$session.WaitForExit($remaining);$close.exit_code=$exit;$result.launches+=[ordered]@{phase=$phase;process_id=$close.process_id;exit_code=$exit}
        if($exit -ne 0){throw 'Block move process failed normal exit.'}
        $close.normal_exit=$true;$session.Dispose();$close.disposed=$true;$script:session=$null;$script:base=$null;Check-Process
    } finally {$close.completed_elapsed_ms=$watch.ElapsedMilliseconds;$close|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'block-move-owned-close.jsonl') -Encoding utf8NoBOM}
}
function Block-Seed {
    $config=Spelling-Seed
    $config.Tool.Thesaurus.Language='en_US';$config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.'Time Edit'.'Insert Mode'=$false
    $config.Video.'Default Zoom'=7;$config.Video.Dummy.Last.Width=320;$config.Video.Dummy.Last.Height=180;$config.Video.Dummy.Last.Length=300;$config.Video.Dummy.FPS=25.0;$config.Video.'Subtitle Sync'=$false
    $config.Path.Dictionary='?user/block-move-dictionaries'
    $directory=Join-Path $outputPath 'profile/user/block-move-dictionaries'
    Copy-Item (Join-Path $repo 'tests/smoke/fixtures/gacui/inline-thesaurus-dictionaries') $directory -Recurse
    foreach($name in 'en_US.aff','en_US.dic','en_GB.aff','en_GB.dic'){Copy-Item (Join-Path $repo ('tests/smoke/fixtures/gacui/inline-spelling-dictionaries/'+$name)) (Join-Path $directory $name)}
    $config|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $rows=Block-HotkeyRows
    foreach($row in $rows){$parts=ConvertFrom-Json $row;if($parts[1] -cin @('gacui/edit/block/left','gacui/edit/block/right') -or $parts[2] -cin @('Ctrl-Shift-F8','Ctrl-Shift-F9','Ctrl-Shift-F10')){throw 'Fixture defaults unexpectedly bind the new commands or conflict with the intended UI choices.'}}
    [ordered]@{context_menu='Shift+F10';native_apps=$false;extra_native_input=0;native_diagnostics=0;cdb=0;global_input=$false;physical_keyboard=$false;real_clipboard=$false;worker_seconds=300;supervisor_seconds=310;ctest_seconds=325;new_default_bindings=0;initial_hotkeys=$rows}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'block-move-input-contract.json') -Encoding utf8NoBOM
    return $config
}
function Block-SetBody($Events,[int]$Row,[string]$Body) {
    $parts=$Events[$Row].Split(',',10);$prefix='';if($parts[9] -cmatch '^(\{(?:=\d+)+\})'){$prefix=$Matches[1]};$parts[9]=$prefix+$Body;$Events[$Row]=$parts -join ','
}
function Block-SaveState($After,$Before,[string]$Id) {
    $expected=ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 30) -AsHashtable
    $expected.project_properties.active_row=$Before.state.document.active_row
    $expected.project_properties.scroll_position=$Before.state.grid.first_visible_row
    if($Before.state.video.loaded -or $Before.state.video.opening -or $expected.project_properties.video_file -or $expected.project_properties.audio_file -or $expected.project_properties.timecodes_file -or $expected.project_properties.keyframes_file){throw 'Save oracle requires explicit media close and no associated source references.'}
    $actual=ConvertFrom-Json ($After.state.ass|ConvertTo-Json -Depth 30) -AsHashtable
    $differences=Config-Diff $expected $actual
    [ordered]@{id=$Id;before_sequence=$Before.state.sequence;after_sequence=$After.state.sequence;write_ui_state=$false;expected_ass=$expected;actual_ass=$actual;unexpected_changes=$differences}|ConvertTo-Json -Depth 35|Set-Content (Join-Path $outputPath ($Id+'-state.json')) -Encoding utf8NoBOM
    if($differences.Count -or $After.state.inline_thesaurus.document_source_id -cne $Before.state.inline_thesaurus.document_source_id -or
       $After.state.document.revision -le $Before.state.document.revision -or $After.state.document.modified -or $After.state.document.draft -or
       $After.state.document.committed_revision -ne $Before.state.document.committed_revision -or $After.state.document.can_undo -ne $Before.state.document.can_undo -or $After.state.document.can_redo -ne $Before.state.document.can_redo -or
       ($After.state.document.bookmark|ConvertTo-Json -Compress) -cne ($Before.state.document.bookmark|ConvertTo-Json -Compress) -or ($After.state.document.selected_rows -join ',') -cne ($Before.state.document.selected_rows -join ',')){throw 'Save changed complete source, IDs, metadata, properties, bookmark or content history outside its explicit UI-state/checkpoint contract.'}
}
function Block-SavedFile([string]$Path,$Events,[string]$Id) {
    $lines=@('[Script Info]')+@($script:blockInfo)+@('','[Aegisub Project Garbage]','','[V4+ Styles]',$script:blockStyleFormat)+@($script:gridStyles)+@('','[Graphics]','filename: block-move-payload.bin','!!!!','','','[Events]',$script:blockEventFormat)+@($Events)+@('','[Aegisub Extradata]','Data: 0,block-move/unrelated,eretained payload','Data: 1,_aegi_folddata,e0;1;101','Data: 2,_aegi_folddata,e1;1;101')
    $expected=[Text.UTF8Encoding]::new($false).GetBytes(([string][char]0xfeff)+($lines -join "`r`n")+"`r`n")
    $actual=[IO.File]::ReadAllBytes($Path)
    [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'-expected.ass')),$expected)
    [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'-actual.ass')),$actual)
    if([Convert]::ToBase64String($expected) -cne [Convert]::ToBase64String($actual)){throw 'Full normalized ASS bytes differ from the independent header/order/event/attachment/extradata oracle.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -cne $script:gridInputBytes){throw 'Save changed the original fixture.'}
    return [Convert]::ToBase64String($actual)
}
function Block-VideoDisplayFocus($Before) {
    $sample=Grid-Observe 'block-video-display-target';$video=$sample.state.video;$b=$video.display_bounds
    if($video.visual_mode -ne 0 -or !$video.current_frame_drawn -or $video.frame_pending -or !$video.host.display_host_matches -or $video.host.window_id -cne $sample.state.window_id -or $video.host.process_id -ne $session.Process.Id){throw 'Video focus target is not the current ready crosshair display in this main host.'}
    $targets=@(Entry-Nodes $sample.tree.MainWindow|Where-Object {$_.node.control -ceq 'CustomControl' -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2 -and @($_.ancestors|Where-Object control -CEQ 'ScrollView').Count})
    if($targets.Count -ne 1){throw 'Video display has no unique actual Controls owner at its published allocation.'}
    $target=$targets[0];$native=Entry-NativeWindow $sample $target.window
    if($native.hwnd -ne $video.host.hwnd -or $native.window.ProcessId -ne $video.host.process_id){throw 'Video display target belongs to a different native owner.'}
    if([long]$b.x1*$native.dpi -lt 0 -or [long]$b.y1*$native.dpi -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Video display allocation escapes its actual native client.'}
    foreach($clip in @($target.window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw 'Video display target is clipped by an actual ancestor.'}}
    $point=Visual-Point $video 160 90
    $null=Entry-Request 'IO' $target.window.windowId ('!LeftClick:'+$point[0]+','+$point[1])
    $after=Grid-Wait 'block-real-video-display-focus' {param($s) $s.video.display_focused -and !$s.video.seek_focused -and $s.video.keyboard_context -ceq 'Video'}
    Calltip-Preserve $after $Before -Caret
    if(($after.state.document.bookmark|ConvertTo-Json -Compress) -cne ($Before.state.document.bookmark|ConvertTo-Json -Compress) -or $after.state.video.source_generation -ne $Before.state.video.source_generation -or $after.state.video.frame_revision -ne $Before.state.video.frame_revision){throw 'Real display-focus click changed body selection, subtitle content or media source/frame.'}
    return $after
}
function Block-Dummy {
    Entry-Menu 'Video' 'Use Dummy Video...'
    $null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -CEQ 'Dummy video options').Count -eq 1}
    Entry-Click 'OK' 'Dummy video options'
    $null=Entry-Wait {param($t) !@($t.SubWindows|Where-Object title -CEQ 'Dummy video options').Count}
    $null=Grid-Wait 'block-dummy-loaded' {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn}
    Entry-Menu 'Video' 'Show Video Details'
    $tree=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -CEQ 'Video Details').Count -eq 1};$window=Entry-Window $tree 'Video Details'
    foreach($expected in '320x180 (16:9)','25.000 fps','300 frames (0:00:11.960)','Dummy Video Provider'){
        if(@(Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq $expected}).Count -ne 1){throw 'Actual dummy details differ from explicit resolution/FPS/frame/provider literals.'}
    }
    Entry-Click 'OK' 'Video Details'
}
function Block-FocusBlocked($Before,[string]$Key,[string]$Id) {
    Entry-Key $Key;$after=Grid-Observe $Id;Calltip-Preserve $after $Before -Caret
    if(($after.state.document.bookmark|ConvertTo-Json -Compress) -cne ($Before.state.document.bookmark|ConvertTo-Json -Compress)){throw 'Blocked command changed the retained body bookmark.'}
    foreach($name in 'start','end','actor','effect','body','layer','margin_left','margin_right','margin_vertical','original'){if($after.state.grid.fields.$name.text -cne $Before.state.grid.fields.$name.text){throw 'Foreign focus accepted the block shortcut.'}}
    return $after
}
function Entry-Scenario {
    $script:calltipSizes=@{};$script:thesaurusInteraction=0;$seed=Block-Seed;$seedRows=Block-HotkeyRows
    $script:blockOracle=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/block-move-oracle.json'))) -AsHashtable -Depth 30
    $script:thesaurusOracle=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/inline-thesaurus-oracle.json'))) -AsHashtable -Depth 30
    $fixture=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/block-move.ass.in'));$lines=$fixture -split '\r?\n'
    $events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});$original=@($events)
    $script:gridStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:blockInfo=@(($fixture -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -cmatch '^[^\[;\s][^:]*:'})
    $script:blockStyleFormat=@($lines|Where-Object {$_ -cmatch '^Format: Name'})[0];$script:blockEventFormat=@($lines|Where-Object {$_ -cmatch '^Format: Layer'})[0]
    $script:gridInput=Join-Path $outputPath 'block-move-input.ass';[IO.File]::WriteAllText($gridInput,$fixture);$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$gridInput)
    $null=Entry-Start 'block-move' -ReadyTitle 'AegisubGac | block-move-input.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $initial=Grid-WaitDocumentBinding 'block-initial' $gridInput 10;$initial=Thesaurus-WaitState 'en_US' 'Ready'
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0)
    if($initial.state.document.modified -or $initial.state.document.can_undo -or $initial.state.document.can_redo -or $initial.state.document.draft -or $initial.state.grid.folding.groups.Count -ne 1 -or !$initial.state.grid.folding.groups[0].collapsed -or ($initial.state.grid.folding.display_to_source -join ',') -cne '0,1,2,3,4,5,6,7,8,9'){throw 'Fixture did not load pristine with exact hidden fold ownership.'}
    $at=$initial;$matrix=@();$firstBefore=$null;$firstAfter=$null
    foreach($case in $(if($BlockMoveIntegration){$blockOracle.cases[0..1]}else{$blockOracle.cases})) {
        if($case.continued){$before=$at;Block-Bookmark $before $case.anchor $case.caret}
        else {$at=Block-Row $at $case.row;$before=Block-Caret $at $case.anchor $case.caret}
        $prior=@($events);$changed=@($events);Block-SetBody $changed $case.row $case.expected
        if($case.noop){$changed=@($events)}
        $at=Block-Move $before $case.direction $case.expected $case.after_anchor $case.after_caret $changed -Noop:([bool]$case.noop);$events=@($changed)
        $matrix+=@([ordered]@{id=$case.id;input_sequence=$before.state.sequence;output_sequence=$at.state.sequence;before_body=$before.state.grid.fields.body.text;expected_body=$case.expected;anchor=$case.anchor;caret=$case.caret;after_anchor=$case.after_anchor;after_caret=$case.after_caret;noop=[bool]$case.noop;passed=$true})
        $matrix|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'block-move-matrix.json') -Encoding utf8NoBOM
        if($case.id -ceq 'OverrideAcrossAscii'){$firstBefore=$before;$firstAfter=$at;continue}
        if(!$case.noop){
            $at=Block-History $at 'Ctrl+Z' $prior $case.anchor $case.caret ([bool]$case.continued) ([bool]$case.continued) $true;$events=@($prior)
            if($case.continued){$at=Block-History $at 'Ctrl+Z' $original 7 7 $false $false $true;$events=@($original)}
        }
    }
    Entry-Evidence $(if($BlockMoveIntegration){'EntryBlockMoveRepresentativeMenuUnicodeSequence'}else{$blockMoveCases[0]}) $at.tree -Image

    $at=Block-Row $at 1;Entry-Key 'Shift+Up';$multi=Grid-Wait 'block-selected-plus-active' {param($s) $s.document.active_row -eq 0 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    $multi=Block-Caret $multi 7;$expected=@($events);foreach($row in 0,1){Block-SetBody $expected $row $blockOracle.composition.menu}
    $moved=Block-Move $multi 'Left' $blockOracle.composition.menu 6 6 $expected
    $at=Block-History $moved 'Ctrl+Z' $events 7 7 $false $false $true
    $null=Entry-Request 'IO' $at.state.window_id '!KeyDown:Ctrl';try {Grid-Focus $at 0} finally {$null=Entry-Request 'IO' $at.state.window_id '!KeyUp:Ctrl'}
    $outside=Grid-Wait 'block-active-outside-selection' {param($s) $s.document.active_row -eq 0 -and ($s.document.selected_rows -join ',') -ceq '1'};$outside=Block-Caret $outside 7
    $moved=Block-Move $outside 'Left' $blockOracle.composition.menu 6 6 $expected;$at=Block-History $moved 'Ctrl+Z' $events 7 7 $false $false $true
    $at=Block-Row $at 0;Entry-Key 'Ctrl+A';$all=Grid-Wait 'block-hidden-selected' {param($s) $s.document.active_row -eq 0 -and $s.document.selected_rows.Count -eq 12};$all=Block-Caret $all 7
    $allEvents=@($events);for($row=0;$row -lt $events.Count;$row++){Block-SetBody $allEvents $row $blockOracle.composition.menu}
    $moved=Block-Move $all 'Left' $blockOracle.composition.menu 6 6 $allEvents;$at=Block-History $moved 'Ctrl+Z' $events 7 7 $false $false $true
    $at=Block-Row $at 7;Entry-Key 'Ctrl+Up';$noop=Grid-Wait 'block-noop-other-active' {param($s) $s.document.active_row -eq 6 -and ($s.document.selected_rows -join ',') -ceq '7'}
    $noop=Block-Caret $noop 3;$at=Block-Move $noop 'Left' $original[6].Split(',',10)[9] 3 3 $events -Noop
    $at=Block-Row $at 6;Entry-Key 'Ctrl+Down';$same=Grid-Wait 'block-same-byte-other-selected' {param($s) $s.document.active_row -eq 7 -and ($s.document.selected_rows -join ',') -ceq '6'}
    $same=Block-Caret $same 2;$at=Block-Move $same 'Right' '{\i1}{\i1}' 7 7 $events -Noop

    $at=Block-Row $at 0;$at=Block-Caret $at 7
    Entry-TypeTarget (Grid-Field $at 'end') '0:00:03.87';Entry-TypeTarget (Grid-Field (Grid-Observe 'block-actor-target') 'actor') 'Pending Ω'
    $draft=Grid-Wait 'block-legal-drafts' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.87' -and $s.grid.fields.actor.text -ceq 'Pending Ω'}
    Entry-TypeTarget (Grid-Field $draft 'layer') 'invalid'
    $draft=Grid-Wait 'block-invalid-metadata-draft' {param($s) $s.document.draft -and $s.grid.fields.layer.text -ceq 'invalid'}
    $draft=Block-Caret $draft 7;$draftEvents=@($events);Block-SetBody $draftEvents 0 $blockOracle.composition.menu
    $draft=Block-Move $draft 'Left' $blockOracle.composition.menu 6 6 $draftEvents
    Entry-ClickTarget (Grid-Field $draft 'end');Entry-Key 'Ctrl+A';Entry-Key 'Backspace';$invalid=Grid-Wait 'block-invalid-timing-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq ''}
    $back=Block-Move $invalid 'Right' $original[0].Split(',',10)[9] 7 7 $events
    Entry-TypeTarget (Grid-Field $back 'end') '0:00:03.00';Entry-TypeTarget (Grid-Field (Grid-Observe 'block-reset-actor') 'actor') '人物Ω';Entry-TypeTarget (Grid-Field (Grid-Observe 'block-reset-layer') 'layer') '0'
    $at=Grid-Wait 'block-drafts-restored' {param($s) !$s.document.draft};$at=Block-Caret $at 7
    $at=Block-History $at 'Ctrl+Z' $draftEvents 6 6 $true $true $true;$at=Block-History $at 'Ctrl+Z' $events 7 7 $false $false $true
    $at=Block-Caret $at 0;$null=Entry-Request 'IO' $at.state.window_id '!Type:x';$typed=Grid-Wait 'block-ordinary-before' {param($s) $s.grid.fields.body.text -ceq ('x'+$original[0].Split(',',10)[9])}
    $typedEvents=@($events);Block-SetBody $typedEvents 0 ('x'+$original[0].Split(',',10)[9]);$typed=Block-Caret $typed 8
    $moveEvents=@($typedEvents);Block-SetBody $moveEvents 0 ('x'+$blockOracle.composition.menu);$moved=Block-Move $typed 'Left' ('x'+$blockOracle.composition.menu) 7 7 $moveEvents
    $moved=Block-Caret $moved 0;$null=Entry-Request 'IO' $moved.state.window_id '!Type:y';$last=Grid-Wait 'block-ordinary-after' {param($s) $s.grid.fields.body.text -ceq ('yx'+$blockOracle.composition.menu)}
    $lastEvents=@($moveEvents);Block-SetBody $lastEvents 0 ('yx'+$blockOracle.composition.menu)
    $u1=Block-History $last 'Ctrl+Z' $moveEvents 0 0 $true $true $true;$u2=Block-History $u1 'Ctrl+Z' $typedEvents 8 8 $true $true $true;$u3=Block-History $u2 'Ctrl+Z' $events 0 0 $false $false $true
    $r1=Block-History $u3 'Ctrl+Y' $typedEvents 8 8 $true $true $true;$r2=Block-History $r1 'Ctrl+Y' $moveEvents 0 0 $true $true $true;$at=Block-History $r2 'Ctrl+Y' $lastEvents 1 1 $true $true $false
    $at=Block-History $at 'Ctrl+Z' $moveEvents 0 0 $true $true $true;$at=Block-History $at 'Ctrl+Z' $typedEvents 8 8 $true $true $true;$at=Block-History $at 'Ctrl+Z' $events 0 0 $false $false $true
    Entry-Evidence $blockMoveCases[1] $at.tree

    $at=Block-Caret $at 7;$prefsBefore=$at;$null=Entry-Preferences;$null=Block-SetBinding 'gacui/edit/block/left' 'Ctrl+Shift+F8';Block-HotkeyMap $seedRows
    Entry-Click 'Apply' 'Preferences';$null=Grid-Wait 'block-left-binding-accepted' {param($s) $s.grid.preferences.open -and !$s.grid.preferences.apply_enabled};$leftRows=@($seedRows)+@(@('Default','gacui/edit/block/left','Ctrl-Shift-F8')|ConvertTo-Json -Compress);$leftRows=@($leftRows|Sort-Object -CaseSensitive);Block-HotkeyMap $leftRows
    $null=Entry-ClosePreferences;$at=Grid-Wait 'block-preferences-apply' {param($s) !$s.grid.preferences.open};Calltip-Preserve $at $prefsBefore -Caret
    $at=Block-Caret $at 7;$changed=@($events);Block-SetBody $changed 0 $blockOracle.composition.menu;$at=Block-Move $at 'Left' $blockOracle.composition.menu 6 6 $changed -Key;$at=Block-History $at 'Ctrl+Z' $events 7 7 $false $false $true
    $null=Entry-Preferences;$null=Block-SetBinding 'gacui/edit/block/right' 'Ctrl+Shift+F9';Block-HotkeyMap $leftRows;$null=Entry-ClosePreferences;Block-HotkeyMap $leftRows
    $at=Block-Caret (Grid-Wait 'block-hotkey-cancel' {param($s) !$s.grid.preferences.open}) 7;$at=Block-FocusBlocked $at 'Ctrl+Shift+F9' 'block-cancelled-binding-unused'
    $null=Entry-Preferences;$null=Block-SetBinding 'gacui/edit/block/right' 'Ctrl+Shift+F9';Entry-Click 'OK' 'Preferences';$at=Grid-Wait 'block-right-binding-accepted' {param($s) !$s.grid.preferences.open}
    $acceptedRows=@($leftRows)+@(@('Default','gacui/edit/block/right','Ctrl-Shift-F9')|ConvertTo-Json -Compress);$acceptedRows=@($acceptedRows|Sort-Object -CaseSensitive);Block-HotkeyMap $acceptedRows
    $at=Grid-Wait 'block-hotkeys-ok' {param($s) !$s.grid.preferences.open};$at=Block-Caret $at 7
    foreach($field in 'actor','end'){Entry-ClickTarget (Grid-Field $at $field);$before=Grid-Wait ('block-focus-'+$field) {param($s) $s.grid.fields.$field.focused};$at=Block-FocusBlocked $before 'Ctrl+Shift+F8' ('block-blocked-'+$field)}
    Entry-Click 'Show Original'
    $at=Grid-Wait 'block-original-visible' {param($s) $s.grid.fields.original.bounds.y2 -gt $s.grid.fields.original.bounds.y1}
    $originalField=$at.state.grid.fields.original.bounds
    $originalControls=@(Entry-Nodes $at.tree.MainWindow|Where-Object {$_.node.control -match 'TextBox' -and $_.node.bounds.x1 -eq $originalField.x1 -and $_.node.bounds.y1 -eq $originalField.y1 -and $_.node.bounds.x2 -eq $originalField.x2 -and $_.node.bounds.y2 -eq $originalField.y2})
    if($originalControls.Count -ne 1){throw 'Shown original editor has no unique actual Controls owner.'}
    foreach($clip in @($originalControls[0].window.bounds)+@($originalControls[0].ancestors|ForEach-Object bounds)){if(!(Entry-Visible $originalControls[0].node ([pscustomobject]@{bounds=$clip}))){throw 'Original editor is clipped by its actual ancestor.'}}
    Entry-ClickTarget (Grid-Field $at 'original');$before=Grid-Wait 'block-original-focus' {param($s) $s.grid.fields.original.focused};$at=Block-FocusBlocked $before 'Ctrl+Shift+F8' 'block-original-blocked'
    Entry-Click 'Show Original';$at=Grid-Observe 'block-original-hidden'
    Grid-Focus $at 0;$before=Grid-Observe 'block-grid-focus';$at=Block-FocusBlocked $before 'Ctrl+Shift+F8' 'block-blocked-grid'
    $at=Block-Caret $at 7;$at=Block-FocusBlocked $at 'Shift+F8' 'block-wrong-modifier'
    $null=Entry-Preferences;$before=Grid-Observe 'block-modal';$at=Block-FocusBlocked $before 'Ctrl+Shift+F8' 'block-modal-blocked';$null=Entry-ClosePreferences
    $at=Block-Caret (Grid-Observe 'block-after-modal') 7;$before=Block-OpenEditMenu;$at=Block-FocusBlocked $before 'Ctrl+Shift+F8' 'block-edit-popup-blocked';Entry-Key 'Esc'
    $at=Block-Caret (Grid-Observe 'block-after-edit-popup') 7;Entry-Key 'Alt+H';$before=Grid-Observe 'block-alt-menu'
    $contents=Spelling-MenuItem $before 'Contents' -AnyPopup;$changelog=Spelling-MenuItem $before 'Changelog' -AnyPopup
    if($contents.window.windowId -cne $changelog.window.windowId){throw 'Alt-H did not open one actual Help popup.'}
    $helpNative=Entry-NativeWindow $before $contents.window
    $at=Block-FocusBlocked $before 'Right' 'block-alt-host-protects-help'
    $retained=Spelling-MenuItem $at 'Contents' -AnyPopup;$retainedNative=Entry-NativeWindow $at $retained.window
    if($retained.window.windowId -cne $contents.window.windowId -or $retainedNative.hwnd -ne $helpNative.hwnd -or $retainedNative.window.Owner -ne $helpNative.window.Owner){throw 'Stock Alt host direction handling replaced or closed its Help popup.'}
    Entry-Key 'Esc';Entry-Key 'Esc'
    $at=Grid-Observe 'block-alt-host-exited'
    if(@($at.tree.Popups|Where-Object windowId -CEQ $contents.window.windowId).Count){throw 'Escape did not retire the actual Alt Help popup.'}
    $at=Block-Caret (Grid-Observe 'block-media-before') 7;$beforeMedia=$at;Block-Dummy
    $video=Grid-Wait 'block-dummy-ready' {param($s) $s.video.loaded -and !$s.video.opening -and !$s.video.frame_pending -and $s.video.current_frame_drawn -and $s.video.requested_frame -eq 0 -and $s.video.drawn_frame_number -eq 0}
    Calltip-Preserve $video $beforeMedia -Caret
    Grid-Focus $video 0;$video=Grid-Observe 'block-alt-grid-focus'
    foreach($step in @(@('Alt+Right',10),@('Alt+Left',0))){
        $before=$video;Entry-Key $step[0];$frame=$step[1]
        $video=Grid-Wait ('block-grid-'+$step[0]) {param($s) $s.video.requested_frame -eq $frame -and $s.video.displayed_frame -eq $frame -and $s.video.drawn_frame_number -eq $frame -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.upload_revision -eq $s.video.drawn_revision}
        Calltip-Preserve $video $before -Caret
        if($video.state.video.source_generation -ne $before.state.video.source_generation){throw 'Existing Grid Alt navigation replaced its video source.'}
    }
    Grid-Focus $video 0;$video=Grid-Observe 'block-grid-before-seek-focus';Entry-Key 'Ctrl+Space';$video=Grid-Wait 'block-video-seek-focus' {param($s) $s.video.seek_focused}
    if($video.state.video.display_focused -or $video.state.video.keyboard_context -cne ''){throw 'Seek focus incorrectly claims the separate Video display hotkey context.'}
    $before=$video;Entry-Key 'Alt+Right';$video=Grid-Observe 'block-seek-alt-default-context'
    Calltip-Preserve $video $before -Caret
    foreach($field in 'requested_frame','displayed_frame','drawn_frame_number','frame_revision','source_generation','frame_pending','current_frame_drawn'){
        if($video.state.video.$field -ne $before.state.video.$field){throw 'Unbound seek-context Alt key unexpectedly changed the video frame or source.'}
    }
    if(!$video.state.video.seek_focused -or $video.state.video.display_focused -or $video.state.video.keyboard_context -cne '' -or ($video.state.document.bookmark|ConvertTo-Json -Compress) -cne ($before.state.document.bookmark|ConvertTo-Json -Compress)){throw 'Seek-context negative input changed its focus or body bookmark.'}
    $video=Block-VideoDisplayFocus $video
    foreach($step in @(@('Alt+Right',10),@('Alt+Left',0))){
        $before=$video;Entry-Key $step[0];$frame=$step[1]
        $video=Grid-Wait ('block-video-'+$step[0]) {param($s) $s.video.requested_frame -eq $frame -and $s.video.displayed_frame -eq $frame -and $s.video.drawn_frame_number -eq $frame -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.upload_revision -eq $s.video.drawn_revision}
        Calltip-Preserve $video $before -Caret
        if($video.state.video.source_generation -ne $before.state.video.source_generation){throw 'Existing Video Alt navigation replaced its video source.'}
    }
    Entry-Menu 'Video' 'Close Video';$at=Grid-Wait 'block-video-closed' {param($s) !$s.video.loaded -and !$s.video.opening}
    Calltip-Preserve $at $beforeMedia -Caret
    Block-HotkeyMap $acceptedRows;if((Config-Diff $seed (Calltip-Config)).Count){throw 'Hotkeys-only Preferences changed complete option configuration.'}
    Entry-Evidence $blockMoveCases[2] $at.tree
    $at=Block-Caret (Grid-Observe 'block-composition-start') 7;$changed=@($events);Block-SetBody $changed 0 $blockOracle.composition.menu
    $at=Block-Move $at 'Left' $blockOracle.composition.menu 6 6 $changed;$events=@($changed)
    $changed=@($events);Block-SetBody $changed 0 $blockOracle.composition.keyboard;$at=Block-Move $at 'Left' $blockOracle.composition.keyboard 4 4 $changed -Key;$events=@($changed)
    if($BlockMoveIntegration){
        $body=$blockOracle.composition.keyboard;$parameter=$body.IndexOf('120',[StringComparison]::Ordinal)
        $at=Block-Caret $at ($parameter+1) ($parameter+2);$at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos')) -Image
        $null=Entry-Request 'IO' $at.state.window_id '!Type:9';$body=$blockOracle.composition.calltip;Block-SetBody $events 0 $body
        $at=Grid-Wait 'block-combined-calltip-edit' {param($s) $s.grid.fields.body.text -ceq $body -and $s.grid.calltip.source_text -ceq $body -and $s.grid.calltip.revision -eq $s.document.revision};$at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos'))
        $menu=Spelling-Open $at 'speling' -Keyboard
        if('spelling' -cnotin $menu.state.inline_spelling.menu.suggestions){throw 'Combined real Hunspell lacks its literal candidate.'}
        Entry-ClickTarget (Spelling-MenuItem $menu 'spelling');$body=$blockOracle.composition.spelling;Block-SetBody $events 0 $body
        $at=Grid-Wait 'block-combined-spelling' {param($s) $s.grid.fields.body.text -ceq $body -and !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text};Grid-Content $at $events 0 @(0);$null=Spelling-State $at
        $menu=Thesaurus-Open $at 'orbit' ($body.IndexOf('orbit')) 'Shift+F10'
        $blocked=Block-FocusBlocked $menu 'Ctrl+Shift+F8' 'block-word-popup-protection'
        if((Config-Diff (ConvertFrom-Json ($menu.state.inline_thesaurus.menu|ConvertTo-Json -Depth 20) -AsHashtable) (ConvertFrom-Json ($blocked.state.inline_thesaurus.menu|ConvertTo-Json -Depth 20) -AsHashtable)).Count){throw 'Blocked word-popup shortcut changed its captured target.'}
        $prior=@($events);$mark=$menu.state.document.bookmark;$body=$blockOracle.composition.thesaurus;Block-SetBody $events 0 $body
        $at=Thesaurus-Apply $blocked 0 0 $body $events
        foreach($visible in $false,$true){Entry-Key 'Ctrl+F1';$next=Grid-Wait ('block-combined-toolbar-'+$visible) {param($s) $s.grid.integrated.toolbar_visible -eq $visible -and $s.grid.integrated.toolbar_option -eq $visible};Calltip-Preserve $next $at;$at=$next}
        $wordStart=$body.IndexOf('course (formal)');$at=Block-History $at 'Ctrl+Z' $prior $mark.insertion_point $mark.insertion_point $true $true $true
        $at=Block-History $at 'Ctrl+Y' $events $wordStart ($wordStart+15) $true $true $false
        Entry-TypeTarget (Grid-Field $at 'end') '0:00:03.87';$draft=Grid-Wait 'block-combined-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.87'}
        $draft=Block-Caret $draft 4;$prior=@($events);$temporary=@($events);Block-SetBody $temporary 0 $blockOracle.composition.restart
        $draft=Block-Move $draft 'Right' $blockOracle.composition.restart 6 6 $temporary -Key
        $draft=Block-Move $draft 'Left' $body 4 4 $events -Key
        Entry-TypeTarget (Grid-Field $draft 'end') '0:00:03.00';$at=Grid-Wait 'block-combined-draft-reset' {param($s) !$s.document.draft}
        Entry-Evidence $blockMoveIntegrationCase $at.tree -Image
    }
    $activeBody=$events[0].Split(',',10)[9];$at=Block-Row $at 8;$long=$at.state.grid.fields.body.text;$at=Block-Caret $at ($long.Length-4)
    $session.Resize(1100,900);$at=Grid-Wait 'block-long-resize' {param($s) $s.grid.fields.body.text -ceq $long};Block-Bookmark $at ($long.Length-4) ($long.Length-4)
    $longExpected=$long.Replace('中😀{\i1}Z','中{\i1}😀Z');$longEvents=@($events);Block-SetBody $longEvents 8 $longExpected
    $moved=Block-Move $at 'Left' $longExpected ($long.Length-6) ($long.Length-6) $longEvents -Key
    $caret=$moved.state.inline_spelling.caret_bounds
    foreach($clip in $moved.state.inline_spelling.ancestors){if($caret.x1 -lt $clip.x1 -or $caret.x2 -gt $clip.x2 -or $caret.y1 -lt $clip.y1 -or $caret.y2 -gt $clip.y2 -or $caret.y2 -le $caret.y1){throw 'Moved long-line caret is not visible through all actual ancestors.'}}
    $geometry=Grid-MainClient $moved;if([long]$caret.x2*$geometry.dpi -gt [long]$geometry.client.Right*96 -or [long]$caret.y2*$geometry.dpi -gt [long]$geometry.client.Bottom*96){throw 'Long-line caret is outside actual native client.'}
    $at=Block-History $moved 'Ctrl+Z' $events ($long.Length-4) ($long.Length-4) $true $true $true;$session.Resize(1450,1000);$at=Block-Row (Grid-Observe 'block-restored-size') 0
    $beforeSave=$at;$savedPath=Join-Path $outputPath 'block-move-saved Ω😀.ass';Entry-Picker $savedPath -SaveAs
    $saved=Grid-Wait 'block-first-save' {param($s) $s.document.path -ceq $savedPath -and !$s.document.modified -and !$s.document.draft};Grid-Content $saved $events 0 @(0)
    Block-SaveState $saved $beforeSave 'block-first-save'
    $savedBytes=Block-SavedFile $savedPath $events 'block-first-save'
    $menu=Thesaurus-Open $saved 'café' ($activeBody.IndexOf('café')) 'Shift+F10';Grid-Focus $menu 1
    $retired=Grid-Wait 'block-row-retires-target' {param($s) $s.document.active_row -eq 1 -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text};Grid-Content $retired $events 1 @(1)
    $retired=Block-Row $retired 0;$menu=Thesaurus-Open $retired 'café' ($activeBody.IndexOf('café')) 'Shift+F10'
    Entry-Click 'File';$retired=Grid-Wait 'block-file-retires-target' {param($s) !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text};Entry-Key 'Esc'
    Entry-Picker $gridInput;$rebound=Grid-WaitDocumentBinding 'block-source-rebind' $gridInput 10
    if($rebound.state.inline_thesaurus.document_source_id -ceq $menu.state.inline_thesaurus.document_source_id -or $rebound.state.inline_thesaurus.menu.source_text){throw 'Rebind retained old target source identity.'}
    Grid-Content $rebound $original 0 @(0);$null=Spelling-State $rebound
    Entry-Picker $savedPath;$saved=Grid-WaitDocumentBinding 'block-saved-rebind' $savedPath 10;Grid-Content $saved $events 0 @(0)
    Entry-Evidence $blockMoveCases[3] $saved.tree -Image
    Block-Stop;Block-HotkeyMap $acceptedRows;$persisted=Calltip-Config
    if((Config-Diff $seed $persisted).Count){throw 'Normal lifetime changed complete config beyond accepted hotkeys.'}
    $script:gridIdentity=$null;$script:thesaurusInteraction=0;$arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath)
    $null=Entry-Start 'block-move-restart' -ReadyTitle 'AegisubGac | block-move-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $reopened=Grid-WaitDocumentBinding 'block-restart' $savedPath 10;$reopened=Thesaurus-WaitState 'en_US' 'Ready';Grid-Content $reopened $events 0 @(0)
    $script:gridIdentity=@{instance=$reopened.state.grid.instance;hwnd=$reopened.state.hwnd;window=$reopened.state.window_id};Block-HotkeyMap $acceptedRows
    if($reopened.state.document.modified -or $reopened.state.document.can_undo -or $reopened.state.document.can_redo -or $reopened.state.document.draft -or (Config-Diff $persisted (Calltip-Config)).Count){throw 'Same-profile restart changed config or retained stale document history.'}
    $reopened=Block-Caret $reopened 4;$restartBody=if($BlockMoveIntegration){$blockOracle.composition.restart}else{$blockOracle.composition.menu};Block-SetBody $events 0 $restartBody
    $reopened=Block-Move $reopened 'Right' $restartBody 6 6 $events -Key;$beforeSave=$reopened;Entry-Key 'Ctrl+S'
    $saved=Grid-Wait 'block-restart-save' {param($s) !$s.document.modified -and $s.document.revision -gt $beforeSave.state.document.revision -and $s.inline_spelling.revision -eq $s.document.revision};Grid-Content $saved $events 0 @(0)
    Block-SaveState $saved $beforeSave 'block-restart-save'
    $savedBytes=Block-SavedFile $savedPath $events 'block-restart-save';$menu=Thesaurus-Open $saved 'café' ($restartBody.IndexOf('café')) 'Shift+F10';Block-Stop
    Block-HotkeyMap $acceptedRows;if((Config-Diff $persisted (Calltip-Config)).Count){throw 'Second normal close changed complete persistent options.'}
    [ordered]@{reseeded=$false;source_unchanged=([Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -ceq $gridInputBytes);full_saved_bytes_verified=$true;full_config_verified=$true;full_hotkeys_verified=$true;extra_native_input=0;native_diagnostics=0;cdb=0;launches=$result.launches}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'block-move-lifetimes.json') -Encoding utf8NoBOM
    Entry-Evidence $blockMoveCases[4] $saved.tree
}
