. (Join-Path $PSScriptRoot 'gacui_entry_native_window.ps1')
. (Join-Path $PSScriptRoot 'gacui_config_assertions.ps1')
$script:calltipCases=@(
    'EntryCalltipUnicodeCaretAndRealParameterInputUseRenderedHighlight',
    'EntryCalltipPosMoveClipSwitchPreservesTextTimingDraftAndHistory',
    'EntryCalltipPreferencesOffOnAndFocusLossPreserveCompleteEditor',
    'EntryCalltipIncompleteUnknownAndRowSwitchRetireOldPresentation',
    'EntryCalltipExactTextTimingHistoryRejectsPresentationTransactions',
    'EntryCalltipNormalSaveRestartRetainsProfileDocumentAndFreshOwner')
$script:calltipIntegratedCase='EntryCalltipSharedToolbarUndoRedoAndSaveComposeInOneLifecycle'
function Assert-CalltipReport($Report,[string]$Directory,[bool]$Integrated) {
    $expected=@($script:calltipCases)
    if($Integrated){$expected=@($expected[0..4])+@($script:calltipIntegratedCase)+@($expected[5])}
    $scenario=if($Integrated){'real-entry-calltip-integration'}else{'real-entry-calltip'}
    if($Report.status -cne 'passed' -or $Report.scenario -cne $scenario -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
       $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($expected -join ',') -or
       $Report.failures -isnot [array] -or $Report.failures.Count -or $Report.launches.Count -ne 2 -or
       ($Report.launches.phase -join ',') -cne 'calltip,calltip-restart' -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2 -or
       $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -ge 300000){throw 'Calltip report lacks exact cases, bounded duration or two normal same-profile lifetimes.'}
    foreach($launch in $Report.launches){if($launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or $launch.process_id -isnot [long] -or $launch.process_id -le 0){throw 'Calltip normal-exit receipt has invalid typed ownership or result.'}}
    $proof=Get-Content -LiteralPath (Join-Path $Directory 'calltip-lifetimes.json') -Raw|ConvertFrom-Json
    if($proof.reseeded -isnot [bool] -or $proof.reseeded -or $proof.config_changes -isnot [array] -or $proof.config_changes.Count -or
       $proof.source_unchanged -isnot [bool] -or !$proof.source_unchanged -or $proof.saved_unchanged -isnot [bool] -or !$proof.saved_unchanged){throw 'Calltip restart lacks full configuration and source/saved-file invariants.'}
}
function Entry-Preferences {
    Entry-Key 'Ctrl+Shift+P'
    return Entry-WaitPreferences
}
function Calltip-Config {return ConvertFrom-Json -InputObject ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -AsHashtable -Depth 100 -NoEnumerate}
function Calltip-Preserve($After,$Before,[switch]$Caret) {
    $a=$After.state;$b=$Before.state
    $left=ConvertFrom-Json ($a.document|ConvertTo-Json -Depth 12) -AsHashtable
    $right=ConvertFrom-Json ($b.document|ConvertTo-Json -Depth 12) -AsHashtable
    if($Caret){$left.Remove('bookmark');$right.Remove('bookmark');$left.Remove('revision');$right.Remove('revision')}
    if((Config-Diff $left $right).Count -or ($a.ass|ConvertTo-Json -Depth 20 -Compress) -cne ($b.ass|ConvertTo-Json -Depth 20 -Compress) -or
       $a.grid.instance -cne $b.grid.instance -or $a.grid.anchor_row -ne $b.grid.anchor_row){throw 'Calltip presentation changed document/history, selection, ASS content or editor owner.'}
    foreach($field in 'body','start','end','actor','effect','style'){if($a.grid.fields.$field.text -cne $b.grid.fields.$field.text){throw ('Calltip changed an exact editor field: '+$field)}}
}
function Calltip-Caret($Sample,[int]$Offset) {
    $body=$Sample.state.grid.fields.body.text
    if($Offset -lt 0 -or $Offset -gt $body.Length){throw 'Requested calltip caret is outside source UTF-16 text.'}
    Entry-ClickTarget (Grid-Field $Sample 'body')
    $null=Entry-Request 'IO' $Sample.state.window_id '!KeyPress:Ctrl+Home'
    $steps=[Globalization.StringInfo]::ParseCombiningCharacters($body.Substring(0,$Offset)).Length
    for($i=0;$i -lt $steps;$i++){$null=Entry-Request 'IO' $Sample.state.window_id '!KeyPress:Right'}
    $after=Grid-Wait 'calltip-caret' {param($s) $s.grid.fields.body.focused -and $s.document.bookmark.insertion_point -eq $Offset -and $s.document.bookmark.selection_start -eq $Offset -and $s.document.bookmark.selection_end -eq $Offset}
    Visual-Bookmark $after $body $Offset $Offset
    Calltip-Preserve $after $Sample -Caret
    return $after
}
function Calltip-Assert($Sample,[string]$Text,[int]$HighlightStart=0,[int]$HighlightEnd=0,[int]$Tag=0,[switch]$Image) {
    $s=$Sample.state;$tip=$s.grid.calltip
    foreach($field in 'enabled','visible','focused'){if($tip.$field -isnot [bool]){throw ('Calltip observation lacks typed '+$field)}}
    if(!$Text){
        $opened=@(@($Sample.tree.SubWindows)+@($Sample.tree.Popups)|Where-Object windowId -CEQ $tip.window_id)
        $mapped=@($s.tools.native_windows|Where-Object window_id -CEQ $tip.window_id)
        if($tip.visible -or $opened.Count -or @($mapped|Where-Object visible).Count){throw 'An absent provider result or lost focus retained an actual visible calltip window.'}
        return
    }
    $body=$s.grid.fields.body.text;$caret=[int]$s.document.bookmark.insertion_point
    if(!$tip.enabled -or !$tip.visible -or !$tip.focused -or !$s.grid.fields.body.focused -or $tip.text -cne $Text -or $tip.source_text -cne $body -or
       $tip.highlight_start_byte -ne $HighlightStart -or $tip.highlight_end_byte -ne $HighlightEnd -or $tip.highlight_start_utf16 -ne $HighlightStart -or $tip.highlight_end_utf16 -ne $HighlightEnd -or
       $tip.tag_utf16 -ne $Tag -or $tip.caret_utf16 -ne $caret -or $tip.tag_byte -ne [Text.Encoding]::UTF8.GetByteCount($body.Substring(0,$Tag)) -or $tip.caret_byte -ne [Text.Encoding]::UTF8.GetByteCount($body.Substring(0,$caret)) -or
       $tip.tag_caret.row -ne 0 -or $tip.tag_caret.column -ne $Tag -or $tip.caret.row -ne 0 -or $tip.caret.column -ne $caret -or
       $tip.line_id -ne $s.ass.row_ids[$s.document.active_row] -or $tip.revision -ne $s.document.revision -or $tip.source_id -cne $tip.document_source_id){throw 'Calltip literal signature/highlight, source identity or byte/UTF-16/native offsets disagree.'}
    $windows=@(@($Sample.tree.MainWindow)+@($Sample.tree.SubWindows)+@($Sample.tree.Popups)|Where-Object windowId -CEQ $tip.window_id)
    if($windows.Count -ne 1){throw 'Visible calltip lacks a unique actual Controls window.'}
    $window=$windows[0];$native=Entry-NativeWindow $Sample $window
    $main=@($native.inventory|Where-Object {$_.Handle -eq $s.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible})
    if($main.Count -ne 1 -or !$main[0].Enabled -or $native.window.Owner -ne $s.hwnd -or $native.hwnd -eq $s.hwnd -or $tip.focus_hwnd -ne $s.hwnd){throw 'Calltip native popup owner or non-activating focus contract failed.'}
    $sizeKey=$Text+':'+$HighlightStart+':'+$HighlightEnd+':'+$native.dpi
    $nativeSize=@(($native.client.Right-$native.client.Left),($native.client.Bottom-$native.client.Top)) -join ','
    if($script:calltipSizes.ContainsKey($sizeKey) -and $script:calltipSizes[$sizeKey] -cne $nativeSize){throw 'Returning to the same rendered signature retained stale popup dimensions from different content.'}
    $script:calltipSizes[$sizeKey]=$nativeSize
    $labels=@($tip.labels|Where-Object {$_.text.Length}|Sort-Object {$_.bounds.x1})
    $expected=@($Text.Substring(0,$HighlightStart),$Text.Substring($HighlightStart,$HighlightEnd-$HighlightStart),$Text.Substring($HighlightEnd))
    if($labels.Count -ne 3 -or ($labels.text -join '') -cne $Text){throw 'Actual popup labels do not render the literal calltip.'}
    for($i=0;$i -lt 3;$i++) {
        $label=$labels[$i];$b=$label.bounds
        if($label.text -cne $expected[$i] -or $label.bold -isnot [bool] -or $label.bold -ne ($i -eq 1) -or $b.x2-$b.x1 -lt $label.required_width){throw 'Actual popup label text/bold span or natural glyph width differs from current parameter.'}
        $nodes=@(Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq $expected[$i] -and $_.node.element -cmatch '^Label:'})
        if($nodes.Count -ne 1){throw 'Actual Controls lacks a unique calltip segment.'}
        foreach($axis in 'x1','y1','x2','y2'){if($nodes[0].node.bounds.$axis -ne $b.$axis){throw 'Controls and rendered calltip label allocations disagree.'}}
        foreach($clip in @($window.bounds)+@($nodes[0].ancestors|ForEach-Object bounds)){if(!(Entry-Visible $nodes[0].node ([pscustomobject]@{bounds=$clip}))){throw 'Calltip segment is clipped by its actual popup ancestor.'}}
        if([long]$b.x1*$native.dpi -lt [long]$native.client.Left*96 -or [long]$b.y1*$native.dpi -lt [long]$native.client.Top*96 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Calltip segment escapes its actual native popup client.'}
    }
    $anchor=$tip.anchor_bounds;$editorBounds=$s.grid.fields.body.bounds
    if($anchor.x1 -gt $anchor.x2 -or $anchor.y1 -ge $anchor.y2 -or $anchor.x1 -lt 0 -or $anchor.y1 -lt 0 -or
       $anchor.x2 -gt $editorBounds.x2-$editorBounds.x1 -or $anchor.y2 -gt $editorBounds.y2-$editorBounds.y1){throw 'Calltip tag caret anchor escapes its actual editor-local allocation.'}
    foreach($axis in 'x1','y1','x2','y2'){if($anchor.$axis -ne $tip.measured_anchor_bounds.$axis){throw 'Reported popup anchor differs from the independently measured rendered tag caret.'}}
    $target=$tip.native_tag_bounds;$popup=$tip.native_popup_bounds;$screen=$tip.native_screen_bounds
    $popupWidth=$popup.x2-$popup.x1;$popupHeight=$popup.y2-$popup.y1
    if($popupWidth -le 0 -or $popupHeight -le 0 -or $target.x1 -lt $screen.x1 -or $target.y2 -lt $screen.y1 -or
       $target.x1+$popupWidth -ge $screen.x2 -or $target.y2+$popupHeight -ge $screen.y2){throw 'This calltip scenario requires the actual preferred below-left placement to fit the native work area without edge fallback.'}
    if($popup.x1 -ne $target.x1 -or $popup.y1 -ne $target.y2){throw 'Actual popup screen placement is not attached to the independently measured tag caret.'}
    $bodyNodes=@(Grid-NativeBodies $Sample $body)
    if($bodyNodes.Count -ne 1){throw 'Calltip anchor lacks its actual bound native body.'}
    foreach($clip in @($bodyNodes[0].node.bounds)+@($bodyNodes[0].ancestors|ForEach-Object bounds)){
        if($anchor.x1+$editorBounds.x1 -lt $clip.x1 -or $anchor.y1+$editorBounds.y1 -lt $clip.y1 -or $anchor.x2+$editorBounds.x1 -gt $clip.x2 -or $anchor.y2+$editorBounds.y1 -gt $clip.y2){throw 'Calltip tag caret anchor is clipped by an actual body ancestor.'}
    }
    [ordered]@{sequence=$s.sequence;controls_sequence=$sequence;process_id=$s.process_id;window_id=$window.windowId;hwnd=$native.hwnd;owner=$native.window.Owner;native_client=$native.client;dpi=$native.dpi;native_inventory=$native.inventory;tip=$tip;document=$s.document}|ConvertTo-Json -Depth 20 -Compress|Add-Content (Join-Path $outputPath 'calltip-rendered.jsonl') -Encoding utf8NoBOM
    if($Image){Entry-CaptureImage ('calltip-popup-'+$s.sequence) $Sample.tree -NativeWindow $window;Entry-CaptureImage ('calltip-editor-'+$s.sequence) $Sample.tree}
}
function Calltip-Wait($Before,[string]$Text,[int]$Start,[int]$End,[int]$Tag,[switch]$Image) {
    $sample=Grid-Wait 'calltip-presentation' {param($s) $s.grid.calltip.visible -and $s.grid.calltip.text -ceq $Text -and $s.grid.calltip.caret_utf16 -eq $s.document.bookmark.insertion_point}
    Calltip-Preserve $sample $Before
    Calltip-Assert $sample $Text $Start $End $Tag -Image:$Image
    return $sample
}
function Calltip-Option($Before,[bool]$Enabled) {
    $null=Entry-Preferences;Entry-Page 'Interface'
    $field=Entry-Field 'Enable call tips' -Kind 'CheckBox'
    Entry-ClickTarget $field;Entry-Click 'Apply' 'Preferences'
    $null=Entry-ClosePreferences
    $after=Grid-Wait ('calltip-option-'+$Enabled) {param($s) $s.grid.calltip.enabled -eq $Enabled -and !$s.grid.preferences.open}
    Calltip-Preserve $after $Before
    $config=Calltip-Config
    if($config.App.'Call Tips' -isnot [bool] -or $config.App.'Call Tips' -ne $Enabled){throw 'Existing Preferences Apply did not persist the existing App/Call Tips option.'}
    return $after
}
function Calltip-History($Before,[string]$Id,[string]$Key,$Events,[int]$Caret,[bool]$Dirty,[bool]$Undo,[bool]$Redo) {
    Entry-Key $Key
    $sample=Grid-Wait $Id {param($s) $s.document.revision -gt $Before.state.document.revision -and $s.grid.fields.body.text -ceq $Events[0].Split(',',10)[9] -and $s.document.bookmark.insertion_point -eq $Caret}
    Grid-Content $sample $Events 0 @(0)
    $expected=ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 30) -AsHashtable
    $expected.events=@($Events)
    $actual=ConvertFrom-Json ($sample.state.ass|ConvertTo-Json -Depth 30) -AsHashtable
    if((Config-Diff $expected $actual).Count){throw 'Exact calltip history replay changed complete ASS metadata, IDs, styles or event content.'}
    foreach($field in 'modified','can_undo','can_redo','draft'){if($sample.state.document.$field -isnot [bool]){throw 'History checkpoint has an untyped state flag.'}}
    if($sample.state.document.modified -ne $Dirty -or $sample.state.document.can_undo -ne $Undo -or $sample.state.document.can_redo -ne $Redo -or
       $sample.state.document.draft -or $sample.state.grid.anchor_row -ne 0 -or $sample.state.document.path -cne $Before.state.document.path){throw 'Calltip presentation introduced an extra history transaction or lost its exact saved checkpoint.'}
    Visual-Bookmark $sample $Events[0].Split(',',10)[9] $Caret $Caret
    return $sample
}
function Calltip-Stop {
    Check-Process;$window=Entry-Window (Entry-Tree);$session.CloseEntryWindow($window.windowId)
    $remaining=[Math]::Min(5000,$workerTimeout*1000-$watch.ElapsedMilliseconds)
    if($remaining -le 0){throw [TimeoutException]::new('Calltip normal close exhausted its original scenario deadline.')}
    $exit=$session.WaitForExit($remaining);$result.launches+=[ordered]@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0){throw 'Calltip lifecycle did not exit normally.'}
    $session.Dispose();$script:session=$null;$script:base=$null;Check-Process
}
function Calltip-Seed {
    $build=[IO.DirectoryInfo]::new([IO.Path]::GetDirectoryName($executablePath));$platform=$null
    while($build -and !$platform){$candidate=Join-Path $build.FullName 'src/libresrc/default_config_platform.json';if(Test-Path -LiteralPath $candidate){$platform=$candidate}else{$build=$build.Parent}}
    if(!$platform){throw 'Calltip scenario requires the actual build platform defaults.'}
    $config=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $repo 'src/libresrc/default_config.json'))) -AsHashtable -Depth 100
    Merge-Config $config (ConvertFrom-Json ([IO.File]::ReadAllText($platform)) -AsHashtable -Depth 100);Format-DefaultSeedColors $config
    $version=[regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'build/git_version.h')),'(?m)^#define BUILD_GIT_VERSION_NUMBER ([0-9]+)\s*$')
    if($version.Count -ne 1){throw 'Calltip seed requires the compiled version identity.'}
    $config.Version.'Last Version'=[long]$version[0].Groups[1].Value
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.'GacUI Grid Colors Initialized'=$true;$config.App.'Call Tips'=$true;$config.App.'Show Toolbar'=$true
    $config.App.Maximized=$false;$config.App.'Save UI State'=$false;$config.App.Auto.Save=$false;$config.App.Auto.Backup=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.'Load Linked Files'=1
    $config.Path.Last.Subtitles=$outputPath;$config.Discord.Enabled=$false;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config.App.'Hotkey Migrations'=@('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','visual_tool_shear','duplicate -> split'|ForEach-Object {@{string=$_}})
    $config|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $hotkeys=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $repo 'src/libresrc/default_hotkey.json'))) -AsHashtable -Depth 100
    $hotkeys.GacUI=@{'gacui/edit/apply'=@('Ctrl-Enter');'edit/redo'=@('Ctrl-Shift-Z')}
    $bindings=@{'app/options'='Ctrl-Shift-P';'subtitle/save'='Ctrl-S';'edit/undo'='Ctrl-Z';'edit/redo'='Ctrl-Y';'gacui/edit/apply'='Ctrl-F9';'app/toggle/toolbar'='Ctrl-F1'}
    foreach($context in $hotkeys.Values){foreach($command in @($context.Keys)){$context[$command]=@($context[$command]|Where-Object {$_ -cnotin $bindings.Values})}}
    foreach($command in $bindings.Keys){$hotkeys.Default[$command]=@($bindings[$command])}
    $owners=@(foreach($context in $hotkeys.Keys){foreach($command in $hotkeys[$context].Keys){foreach($chord in $hotkeys[$context][$command]){if($chord -cin $bindings.Values){[ordered]@{context=$context;command=$command;chord=$chord}}}}})
    if($owners.Count -ne $bindings.Count -or @($owners|Where-Object {$_.context -cne 'Default' -or $bindings[$_.command] -cne $_.chord}).Count){throw 'Full hotkey seed contains ambiguous calltip scenario command bindings.'}
    $hotkeys|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    [ordered]@{bindings=$owners;all_contexts=@($hotkeys.Keys|Sort-Object);migration_tokens=$config.App.'Hotkey Migrations';io_modifier_separator='+';altgr_used=$false;global_input=$false;clipboard_used=$false}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'calltip-input-contract.json') -Encoding utf8NoBOM
}
function Entry-Scenario {
    $script:calltipSizes=@{}
    Calltip-Seed
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $header=(@($template -split '\r?\n'|Where-Object {$_ -cnotmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -cmatch '^Style:'});$script:gridInfo=@('ScriptType: v4.00+','Title: Entry visual and dictionaries Ω','PlayResX: 320','PlayResY: 180')
    $body='前文😀{\pos(120,240)\move(1,2,3,4,5,6)\clip(10,20,300,400)}后文🧪'
    $events=@(('Dialogue: 0,0:00:01.00,0:00:03.00,Default,人物Ω,0,0,0,calltip,'+$body),
              'Dialogue: 1,0:00:04.00,0:00:06.00,Default,語り手,12,23,34,incomplete,中文😀{\pos(120,',
              'Comment: 2,0:00:07.00,0:00:09.00,Note,Other,0,0,0,unknown,前😀{\zzzz(1,2)}后🧪')
    $script:gridInput=Join-Path $outputPath 'calltip-input.ass';[IO.File]::WriteAllText($gridInput,$header+"`n"+($events -join "`n"));$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$gridInput)
    $null=Entry-Start 'calltip' -ReadyTitle 'AegisubGac | calltip-input.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $initial=Grid-WaitDocumentBinding 'calltip-initial' $gridInput 3
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0)
    $originalEvents=@($events)
    $posTag=$body.IndexOf('pos');$posCaret=$body.IndexOf('120')+2
    $at=Calltip-Caret $initial $posCaret;$at=Calltip-Wait $at '\pos(X,Y)' 5 6 $posTag -Image
    $null=Entry-Request 'IO' $at.state.window_id '!Type:5'
    $body=$body.Insert($posCaret,'5');Grid-EditEvent $events 0 9 $body
    $edited=Grid-Wait 'calltip-real-input' {param($s) $s.grid.fields.body.text -ceq $body -and $s.document.modified -and $s.document.can_undo}
    Visual-Bookmark $edited $body ($posCaret+1) ($posCaret+1);Grid-Content $edited $events 0 @(0)
    $edited=Calltip-Wait $edited '\pos(X,Y)' 5 6 $posTag -Image;Entry-Evidence $calltipCases[0] $edited.tree
    $textEvents=@($events)
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:03.87'
    $draft=Grid-Wait 'calltip-timing-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.87'}
    Calltip-Assert $draft ''
    $at=Calltip-Caret $draft ($body.IndexOf('240')+1);$at=Calltip-Wait $at '\pos(X,Y)' 7 8 $posTag
    $at=Calltip-Caret $at ($body.IndexOf('5,6')+1);$at=Calltip-Wait $at '\move(X1,Y1,X2,Y2,Start Time,End Time)' 18 28 ($body.IndexOf('move')) -Image
    $at=Calltip-Caret $at ($body.IndexOf('240')+1);$at=Calltip-Wait $at '\pos(X,Y)' 7 8 $posTag -Image
    $at=Calltip-Caret $at ($body.IndexOf('300')+1);$at=Calltip-Wait $at '\clip(X1,Y1,X2,Y2)' 12 14 ($body.IndexOf('clip')) -Image
    if(!$at.state.document.draft){throw 'Parameter navigation lost the independently pending timing draft.'}
    Entry-Evidence $calltipCases[1] $at.tree
    $beforeOption=Calltip-Config;$off=Calltip-Option $at $false;Calltip-Assert $off ''
    $off=Calltip-Caret $off ($body.IndexOf('240')+1);Calltip-Assert $off ''
    $on=Calltip-Option $off $true;$afterOption=Calltip-Config
    if((Config-Diff $beforeOption $afterOption).Count){throw 'Off/on Preferences cycle changed full configuration beyond the restored option.'}
    $at=Calltip-Caret $on ($body.IndexOf('240')+1);$at=Calltip-Wait $at '\pos(X,Y)' 7 8 $posTag
    Entry-ClickTarget (Grid-Field $at 'actor');$lost=Grid-Wait 'calltip-focus-loss' {param($s) $s.grid.fields.actor.focused -and !$s.grid.calltip.visible};Calltip-Preserve $lost $at;Calltip-Assert $lost ''
    $at=Calltip-Caret $lost ($body.IndexOf('240')+1);$at=Calltip-Wait $at '\pos(X,Y)' 7 8 $posTag
    Entry-Evidence $calltipCases[2] $at.tree -Image
    if($CalltipIntegration){
        foreach($visible in $false,$true){Entry-Key 'Ctrl+F1';$toggled=Grid-Wait ('calltip-toolbar-'+$visible) {param($s) $s.grid.integrated.toolbar_visible -eq $visible -and $s.grid.integrated.toolbar_option -eq $visible};Calltip-Preserve $toggled $at;$at=Calltip-Wait $toggled '\pos(X,Y)' 7 8 $posTag}
    }
    $timingCaret=[int]$at.state.document.bookmark.insertion_point
    Entry-Key 'Ctrl+F9';$applied=Grid-Wait 'calltip-explicit-timing-apply' {param($s) !$s.document.draft};Grid-EditEvent $events 0 2 '0:00:03.87';Grid-Content $applied $events 0 @(0)
    $outside=Calltip-Caret $applied $body.Length;Calltip-Assert $outside ''
    Grid-Focus $outside 1;$row=Grid-Wait 'calltip-incomplete-row' {param($s) $s.document.active_row -eq 1};Calltip-Assert $row '';Grid-Content $row $events 1 @(1)
    $rowBody=$events[1].Split(',',10)[9];$row=Calltip-Caret $row $rowBody.Length;$row=Calltip-Wait $row '\pos(X,Y)' 7 8 ($rowBody.IndexOf('pos')) -Image
    Grid-Focus $row 2;$unknown=Grid-Wait 'calltip-unknown-row' {param($s) $s.document.active_row -eq 2};Calltip-Assert $unknown '';Grid-Content $unknown $events 2 @(2)
    $unknown=Calltip-Caret $unknown ($events[2].Split(',',10)[9].IndexOf('1,2')+1);Calltip-Assert $unknown ''
    Grid-Focus $unknown 0;$back=Grid-Wait 'calltip-return-row' {param($s) $s.document.active_row -eq 0};Calltip-Assert $back '';Grid-Content $back $events 0 @(0)
    $back=Calltip-Caret $back ($body.IndexOf('240')+1);$back=Calltip-Wait $back '\pos(X,Y)' 7 8 $posTag
    Entry-Evidence $calltipCases[3] $back.tree -Image
    $finalCaret=[int]$back.state.document.bookmark.insertion_point
    Entry-ClickTarget (Grid-Field $back 'actor');$historyBefore=Grid-Observe 'calltip-history-before';Calltip-Preserve $historyBefore $back
    $undoTiming=Calltip-History $historyBefore 'calltip-undo-timing' 'Ctrl+Z' $textEvents $timingCaret $true $true $true
    $undoText=Calltip-History $undoTiming 'calltip-undo-original-text' 'Ctrl+Z' $originalEvents $posCaret $false $false $true
    $redoText=Calltip-History $undoText 'calltip-redo-original-text' 'Ctrl+Y' $textEvents $timingCaret $true $true $true
    $redoTiming=Calltip-History $redoText 'calltip-redo-timing' 'Ctrl+Y' $events $finalCaret $true $true $false
    $back=Calltip-Caret $redoTiming $finalCaret;$back=Calltip-Wait $back '\pos(X,Y)' 7 8 $posTag -Image
    Entry-Evidence $calltipCases[4] $back.tree
    if($CalltipIntegration){
        $prior=@($events);$at=Calltip-Caret $back $body.Length;$null=Entry-Request 'IO' $at.state.window_id '!Type: 合流😀'
        $nextBody=$body+' 合流😀';Grid-EditEvent $events 0 9 $nextBody
        $changed=Grid-Wait 'calltip-integrated-edit' {param($s) $s.grid.fields.body.text -ceq $nextBody};Grid-Content $changed $events 0 @(0)
        Entry-ClickTarget (Grid-Field $changed 'actor');Entry-Key 'Ctrl+Z';$undo=Grid-Wait 'calltip-integrated-undo' {param($s) $s.grid.fields.body.text -ceq $body};Grid-Content $undo $prior 0 @(0)
        if(!$undo.state.document.can_redo){throw 'Integrated global Undo did not retain its exact Redo transaction.'}
        Entry-Key 'Ctrl+Y';$redo=Grid-Wait 'calltip-integrated-redo' {param($s) $s.grid.fields.body.text -ceq $nextBody};Grid-Content $redo $events 0 @(0);$body=$nextBody
        $back=Calltip-Caret $redo ($body.IndexOf('240')+1);$back=Calltip-Wait $back '\pos(X,Y)' 7 8 $posTag -Image
        Entry-Evidence $calltipIntegratedCase $back.tree
    }
    $savedPath=Join-Path $outputPath 'calltip-saved Ω😀.ass';Entry-Picker $savedPath -SaveAs
    $saved=Grid-Wait 'calltip-save' {param($s) !$s.document.modified -and !$s.document.draft -and $s.document.path -ceq $savedPath};Grid-Content $saved $events 0 @(0)
    $savedBytes=Grid-File $savedPath $events 'calltip-saved';Calltip-Stop
    $persisted=Calltip-Config;$script:gridIdentity=$null
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath)
    $null=Entry-Start 'calltip-restart' -ReadyTitle 'AegisubGac | calltip-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $reopened=Grid-WaitDocumentBinding 'calltip-reopened' $savedPath 3;Grid-Content $reopened $events 0 @(0)
    if($reopened.state.document.modified -or $reopened.state.document.can_undo -or $reopened.state.document.can_redo -or $reopened.state.document.draft -or !$reopened.state.grid.calltip.enabled){throw 'Same-profile restart lost persisted option or restored stale draft/history.'}
    $reopened=Calltip-Caret $reopened ($body.IndexOf('240')+1);$reopened=Calltip-Wait $reopened '\pos(X,Y)' 7 8 $posTag -Image
    Calltip-Stop;$changes=Config-Diff $persisted (Calltip-Config)
    $sourceUnchanged=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -ceq $gridInputBytes;$savedUnchanged=(Grid-File $savedPath $events 'calltip-reopened-final') -ceq $savedBytes
    [ordered]@{reseeded=$false;config_changes=$changes;source_unchanged=$sourceUnchanged;saved_unchanged=$savedUnchanged;launches=$result.launches}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'calltip-lifetimes.json') -Encoding utf8NoBOM
    if($changes.Count -or !$sourceUnchanged -or !$savedUnchanged){throw 'Normal restart changed full persisted configuration, original source or saved ASS.'}
    Entry-Evidence $calltipCases[5] $reopened.tree;Check-Process
}
