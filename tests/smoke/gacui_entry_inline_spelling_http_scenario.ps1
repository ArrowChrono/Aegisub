. (Join-Path $PSScriptRoot 'gacui_entry_native_window.ps1')
. (Join-Path $PSScriptRoot 'gacui_config_assertions.ps1')
$script:inlineSpellingCases=@(
    'EntryInlineSpellingRenderedUnicodeMouseReplacementPreservesDraftAndExactHistory',
    'EntryInlineSpellingRealInputKeyboardMenuLanguagesAndRetirementUseOneDocument',
    'EntryInlineSpellingSaveRestartHiddenMarksAndFreshDictionarySession')
$script:inlineSpellingIntegratedCase='EntryInlineSpellingCalltipSmartInputToolbarAndStandaloneLanguageCompose'

function Assert-InlineSpellingReport($Report,[string]$Directory,[bool]$Integrated) {
    $expected=@($script:inlineSpellingCases)
    if($Integrated){$expected=@($expected[0..1])+@($script:inlineSpellingIntegratedCase)+@($expected[2])}
    $scenario=if($Integrated){'real-entry-inline-spelling-integration'}else{'real-entry-inline-spelling'}
    if($Report.status -cne 'passed' -or $Report.scenario -cne $scenario -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
       $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($expected -join ',') -or
       $Report.failures -isnot [array] -or $Report.failures.Count -or $Report.launches.Count -ne 3 -or
       ($Report.launches.phase -join ',') -cne 'inline-spelling,inline-spelling-restart,inline-spelling-unavailable' -or
       @($Report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -ge 300000){throw 'Inline spelling report lacks exact stages, three fresh normal lifetimes or its original deadline.'}
    foreach($launch in $Report.launches){if($launch.exit_code -isnot [long] -or $launch.exit_code -ne 0 -or $launch.process_id -isnot [long] -or $launch.process_id -le 0){throw 'Inline spelling lifecycle receipt lacks typed normal exit and process identity.'}}
    $proof=Get-Content -LiteralPath (Join-Path $Directory 'inline-spelling-lifetimes.json') -Raw|ConvertFrom-Json
    if($proof.reseeded -isnot [bool] -or $proof.reseeded -or $proof.source_unchanged -isnot [bool] -or !$proof.source_unchanged -or
       $proof.saved_unchanged -isnot [bool] -or !$proof.saved_unchanged -or $proof.normal_persistence_verified -isnot [bool] -or !$proof.normal_persistence_verified -or
       $proof.explicit_stopped_deltas.Count -ne 2 -or $proof.unexpected_config_changes -isnot [array] -or $proof.unexpected_config_changes.Count){throw 'Inline spelling restart lacks exact source, persistence and explicit stopped-process option deltas.'}
}
function Spelling-State($Sample) {
    $s=$Sample.state;$p=$s.inline_spelling
    foreach($field in 'provider_present','enabled','available','syntax_enabled'){if($p.$field -isnot [bool]){throw ('Spelling observation lacks typed '+$field)}}
    if($p.viewer_text -cne $s.grid.fields.body.text -or $p.source_text -cne $p.viewer_text -or
       $p.source_id -cne $p.document_source_id -or $p.line_id -ne $s.ass.row_ids[$s.document.active_row] -or $p.revision -ne $s.document.revision){throw 'Current spelling projection is stale or diverges from the document/viewer source.'}
    return $p
}
function Spelling-Color([string]$Value) {
    if($Value -cmatch '^rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)$'){return @([int]$Matches[1],[int]$Matches[2],[int]$Matches[3],255)}
    throw 'Spelling fixture syntax color is not a complete RGB value.'
}
function Spelling-Marks($Sample,[string[]]$Wrong,[switch]$Hidden,[switch]$Image) {
    $p=Spelling-State $Sample;$body=$p.source_text
    $expected=@($p.words|Where-Object {$_.word -cin $Wrong})
    foreach($wrongWord in $Wrong){if($wrongWord -cnotin $p.words.word){throw ('Expected misspelling is absent from the independently tokenized body: '+$wrongWord)}}
    $excluded=@([regex]::Matches($body,'\{\\p1\}.*?\{\\p0\}|\{[^}]*\}|\\[Nnh]'))
    foreach($word in $p.words){
        $start=[int]$word.start_utf16;$end=[int]$word.end_utf16
        if($start -lt 0 -or $end -le $start -or $end -gt $body.Length -or $body.Substring($start,$end-$start) -cne $word.word -or
           $word.start_byte -ne [Text.Encoding]::UTF8.GetByteCount($body.Substring(0,$start)) -or $word.length_byte -ne [Text.Encoding]::UTF8.GetByteCount($word.word)){throw 'Independent native word range disagrees across byte and UTF-16 units.'}
        foreach($range in $excluded){if($start -lt $range.Index+$range.Length -and $end -gt $range.Index){throw 'An override, drawing or ASS escape was exposed as a natural-language word.'}}
        $underline=!$Hidden -and $word.word -cin $Wrong
        if($word.style.underline -isnot [bool] -or $word.style.underline -ne $underline -or
           ($word.style.color -join ',') -cne ($script:spellPalette[0] -join ',')){throw ('Actual rendered word underline/foreground differs: '+$word.word)}
    }
    $wanted=@(if(!$Hidden){$expected})
    if($p.misspellings.Count -ne $wanted.Count){throw 'Spelling projection marked a tag, drawing, escape, known word or omitted an incorrect word.'}
    for($i=0;$i -lt $wanted.Count;$i++){
        $a=$p.misspellings[$i];$b=$wanted[$i]
        foreach($field in 'start_byte','length_byte','start_utf16','end_utf16'){if($a.$field -ne $b.$field){throw 'Published spelling range differs from the independent rendered-word oracle.'}}
        if($a.start_caret.row -ne 0 -or $a.end_caret.row -ne 0 -or $a.start_caret.column -ne $b.start_utf16 -or $a.end_caret.column -ne $b.end_utf16){throw 'Spelling native caret range differs from its UTF-16 bookmark.'}
    }
    foreach($span in $p.syntax){
        $color=$script:spellPalette[$(if($p.syntax_enabled){[int]$span.type}else{0})]
        if(($span.style.color -join ',') -cne ($color -join ',')){throw 'Spelling replaced a syntax foreground with the special style number or another color.'}
        if($span.type -ne 0 -and $span.style.underline -ne $false){throw 'An override, drawing or ASS escape acquired spelling decoration.'}
    }
    $null=Visual-Body $Sample.tree $body
    [ordered]@{sequence=$Sample.state.sequence;process_id=$Sample.state.process_id;window_id=$Sample.state.window_id;hwnd=$Sample.state.hwnd;native=(Grid-MainClient $Sample);spelling=$p;document=$Sample.state.document}|ConvertTo-Json -Depth 22 -Compress|Add-Content (Join-Path $outputPath 'inline-spelling-rendered.jsonl') -Encoding utf8NoBOM
    if($Image){Entry-CaptureImage ('inline-spelling-'+$Sample.state.sequence) $Sample.tree}
}
function Spelling-Word($Sample,[string]$Word) {
    $matches=@($Sample.state.inline_spelling.words|Where-Object word -CEQ $Word)
    if($matches.Count -ne 1){throw ('Input word is not unique in the current body: '+$Word)}
    return $matches[0]
}
function Spelling-MenuWindow($Sample) {
    $id=$Sample.state.inline_spelling.menu.window_id
    $windows=@(@($Sample.tree.SubWindows)+@($Sample.tree.Popups)|Where-Object windowId -CEQ $id)
    if($windows.Count -ne 1){throw 'Spelling menu has no unique actual Controls popup.'}
    $native=Entry-NativeWindow $Sample $windows[0]
    if($native.window.Owner -ne $Sample.state.hwnd -or $native.hwnd -eq $Sample.state.hwnd){throw 'Spelling popup has the wrong native owner.'}
    return $windows[0]
}
function Spelling-MenuItem($Sample,[string]$Caption,[switch]$AnyPopup) {
    $windows=if($AnyPopup){@($Sample.tree.Popups)}else{@(Spelling-MenuWindow $Sample)}
    $targets=@(foreach($window in $windows){Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq $Caption -and $_.node.element -cmatch '^Label:'}})
    if($targets.Count -ne 1){throw ('Spelling menu label is not unique: '+$Caption)}
    $target=$targets[0];$native=Entry-NativeWindow $Sample $target.window;$b=$target.node.bounds
    foreach($clip in @($target.window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw 'Spelling menu item is clipped by an actual ancestor.'}}
    if([long]$b.x1*$native.dpi -lt 0 -or [long]$b.y1*$native.dpi -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Spelling menu item escapes its actual native client.'}
    return $target
}
function Spelling-Open($Sample,[string]$Word,[switch]$Keyboard) {
    if($Keyboard){$Sample=Calltip-Caret $Sample ([int](Spelling-Word $Sample $Word).start_utf16+1);Entry-Key 'Shift+F10'}
    else {
        $wordInfo=Spelling-Word $Sample $Word;$a=$wordInfo.start_bounds;$b=$wordInfo.end_bounds
        if($a.y1 -ne $b.y1 -or $a.y2 -ne $b.y2 -or $b.x1 -le $a.x1){throw 'Mouse spelling fixture requires one fully rendered unwrapped word.'}
        $rect=[pscustomobject]@{x1=$a.x1;y1=$a.y1;x2=$b.x1;y2=$a.y2}
        foreach($clip in $Sample.state.inline_spelling.ancestors){if(!(Entry-Visible ([pscustomobject]@{bounds=$rect}) ([pscustomobject]@{bounds=$clip}))){throw 'Mouse spelling word is clipped by its actual body ancestor.'}}
        $target=Grid-Target $Sample $rect;$point=Entry-Point $target
        $null=Entry-Request 'IO' $target.window.windowId ('!RightClick:'+$point[0]+','+$point[1])
    }
    $after=Grid-Wait 'inline-spelling-menu' {param($s) $s.inline_spelling.menu.visible}
    $p=Spelling-State $after;$menu=$p.menu;$wordInfo=Spelling-Word $after $Word
    if($menu.keyboard -isnot [bool] -or $menu.keyboard -ne $Keyboard.IsPresent -or $menu.word -cne $Word -or $menu.source_text -cne $p.source_text -or
       $menu.source_id -cne $p.source_id -or $menu.revision -ne $after.state.document.revision -or $menu.line_id -ne $p.line_id -or $menu.language -cne $p.language -or
       $menu.start_byte -ne $wordInfo.start_byte -or $menu.length_byte -ne $wordInfo.length_byte -or $menu.start_utf16 -ne $wordInfo.start_utf16 -or $menu.end_utf16 -ne $wordInfo.end_utf16 -or
       $menu.hit_caret.row -ne 0 -or $menu.hit_caret.column -lt $wordInfo.start_utf16 -or $menu.hit_caret.column -ge $wordInfo.end_utf16){throw 'Opened suggestion menu belongs to the wrong source, language, word or actual hit/caret.'}
    Calltip-Preserve $after $Sample -Caret
    $window=Spelling-MenuWindow $after
    [ordered]@{sequence=$after.state.sequence;menu=$menu;document=$after.state.document;native=(Entry-NativeWindow $after $window)}|ConvertTo-Json -Depth 18 -Compress|Add-Content (Join-Path $outputPath 'inline-spelling-menus.jsonl') -Encoding utf8NoBOM
    Entry-CaptureImage ('inline-spelling-menu-'+$after.state.sequence) $after.tree -NativeWindow $window
    return $after
}
function Spelling-Cancel($Sample) {
    Entry-Key 'Esc'
    $closed=Grid-Wait 'inline-spelling-cancel' {param($s) !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text}
    Calltip-Preserve $closed $Sample -Caret
    return $closed
}
function Spelling-Language($Sample,[string]$Code) {
    $configBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
    $menu=Spelling-Open $Sample 'qzxqzx' -Keyboard
    Entry-ClickTarget (Spelling-MenuItem $menu 'Spell checker language') -Hover
    $caption=if($Code){$Code}else{'Disable'}
    $null=Entry-Wait {param($tree) @(foreach($p in $tree.Popups){Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -ceq $caption}}).Count -eq 1}
    $popup=Grid-Observe 'inline-spelling-language-popup'
    $root=Spelling-MenuWindow $popup
    $rootNative=Entry-NativeWindow $popup $root
    $choice=Spelling-MenuItem $popup $caption -AnyPopup
    $submenu=Entry-NativeWindow $popup $choice.window
    if($submenu.window.Owner -ne $rootNative.hwnd -or !$submenu.window.Enabled){throw 'Language choice does not belong to the current owned submenu.'}
    $before=Spelling-State $popup
    $bookmark=$popup.state.document.bookmark
    Calltip-Preserve $popup $menu
    Visual-Bookmark $popup $before.source_text $bookmark.selection_start $bookmark.selection_end
    $receipt=[ordered]@{
        phase=$phase;process_id=$popup.state.process_id;main_hwnd=$popup.state.hwnd
        menu_window_id=$root.windowId;menu_hwnd=$rootNative.hwnd
        submenu_window_id=$choice.window.windowId;submenu_hwnd=$submenu.hwnd;submenu_owner=$submenu.window.Owner
        observed_language=$before.language;requested_language=$Code
        before_sequence=$popup.state.sequence;click_sequence=$sequence+1;after_sequence=$null
    }
    try {
        Entry-ClickTarget $choice
        $after=Grid-Wait ('inline-spelling-language-'+$caption) {param($s) !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text -and $s.inline_spelling.language -ceq $Code}
        $current=Spelling-State $after
        Calltip-Preserve $after $popup
        Visual-Bookmark $after $before.source_text $bookmark.selection_start $bookmark.selection_end
        if($current.source_id -cne $before.source_id -or $current.line_id -ne $before.line_id -or
           $current.enabled -ne [bool]$Code -or $current.available -ne [bool]$Code){throw 'Language selection changed the source or failed to switch the checker.'}
        $popupIds=@($root.windowId,$choice.window.windowId)
        if(@(@($after.tree.Popups)+@($after.tree.SubWindows) | Where-Object {$_.windowId -cin $popupIds}).Count -or
           @($after.state.tools.native_windows | Where-Object {$_.window_id -cin $popupIds -and $_.visible}).Count){throw 'Language selection left a visible owned menu or submenu.'}
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $configBytes){throw 'Inline language selection flushed shared configuration before its normal persistence boundary.'}
        $receipt.after_sequence=$after.state.sequence
        return $after
    } finally {
        $receipt|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'inline-spelling-languages.jsonl') -Encoding utf8NoBOM
    }
}
function Spelling-History($Before,[string]$Id,[string]$Key,$Events,[int]$Start,[int]$End,[bool]$Dirty,[bool]$Undo,[bool]$Redo,[int]$Active=0,[int[]]$Selected=@(0)) {
    Entry-Key $Key
    $after=Grid-Wait $Id {param($s) $s.document.revision -gt $Before.state.document.revision -and $s.grid.fields.body.text -ceq $Events[$Active].Split(',',10)[9]}
    Grid-Content $after $Events $Active $Selected
    $expected=ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 24) -AsHashtable;$expected.events=@($Events)
    if((Config-Diff $expected (ConvertFrom-Json ($after.state.ass|ConvertTo-Json -Depth 24) -AsHashtable)).Count -or
       $after.state.document.modified -ne $Dirty -or $after.state.document.can_undo -ne $Undo -or $after.state.document.can_redo -ne $Redo -or $after.state.document.draft){throw 'A single history action did not restore the exact complete ASS checkpoint.'}
    Visual-Bookmark $after $Events[$Active].Split(',',10)[9] $Start $End
    return $after
}
function Spelling-Seed {
    Calltip-Seed
    $config=Calltip-Config
    $config.Tool.'Spell Checker'.Language='en_US';$config.Subtitle.Highlight.Syntax=$true
    $config.Path.Dictionary='?user/inline-dictionaries'
    $config|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    foreach($mapping in @(@('inline-spelling-dictionaries','inline-dictionaries'),@('inline-spelling-dictionaries-next','inline-dictionaries-next'))){
        Copy-Item -LiteralPath (Join-Path $repo ('tests/smoke/fixtures/gacui/'+$mapping[0])) -Destination (Join-Path $outputPath ('profile/user/'+$mapping[1])) -Recurse
    }
    $path=Join-Path $outputPath 'profile/user/hotkey.json';$hotkeys=ConvertFrom-Json ([IO.File]::ReadAllText($path)) -AsHashtable -Depth 100
    foreach($context in $hotkeys.Values){foreach($command in @($context.Keys)){$context[$command]=@($context[$command]|Where-Object {$_ -cne 'Ctrl-F8'})}}
    $hotkeys.Default['subtitle/spellcheck']=@('Ctrl-F8')
    $owners=@(foreach($context in $hotkeys.Keys){foreach($command in $hotkeys[$context].Keys){foreach($chord in $hotkeys[$context][$command]){if($chord -ceq 'Ctrl-F8'){[ordered]@{context=$context;command=$command;chord=$chord}}}}})
    if($owners.Count -ne 1 -or $owners[0].context -cne 'Default' -or $owners[0].command -cne 'subtitle/spellcheck'){throw 'Complete hotkey seed has conflicting standalone spell-check input.'}
    $hotkeys|ConvertTo-Json -Depth 100|Set-Content $path -Encoding utf8NoBOM
    [ordered]@{additional_binding=$owners;full_seed='calltip-input-contract.json';context_menu_keys=@('Shift+F10');mouse='RightClick';altgr=$false;global_input=$false}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'inline-spelling-input-contract.json') -Encoding utf8NoBOM
    $names=@('Normal','Comment','Drawing Command','Drawing X','Drawing Y','Drawing X','Drawing Y','Brackets','Slashes','Tags','Error','Parameters','Line Break','Karaoke Template','Karaoke Variable')
    $script:spellPalette=@{};for($i=0;$i -lt $names.Count;$i++){$script:spellPalette[$i]=@(Spelling-Color $config.Colour.Subtitle.Syntax[$names[$i]])}
    return $config
}
function Spelling-StoppedDelta([string]$Name,[scriptblock]$Change,[string[]]$ExpectedPaths) {
    if($session){throw 'Fixture option delta requires a fully closed owned process.'}
    $before=Calltip-Config;$after=ConvertFrom-Json ($before|ConvertTo-Json -Depth 100) -AsHashtable -Depth 100
    & $Change $after
    $changes=Config-Diff $before $after
    if(($changes.path -join ',') -cne (($ExpectedPaths|Sort-Object -CaseSensitive) -join ',')){throw 'Stopped-process spelling fixture changed a different option set from its explicit contract.'}
    $after|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $readback=Calltip-Config
    if((Config-Diff $after $readback).Count){throw 'Stopped-process fixture option delta did not round-trip exactly.'}
    $script:spellingDeltas+=@([ordered]@{name=$Name;changes=$changes;while_process_stopped=$true})
    return $readback
}
function Spelling-Standalone($Sample) {
    $configBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
    Entry-Key 'Ctrl+F8'
    $opened=Grid-Wait 'inline-spelling-standalone' {param($s) $s.inline_spelling.standalone.open}
    $dialog=$opened.state.inline_spelling.standalone;$window=Entry-Window $opened.tree 'Spell Checker'
    $null=Entry-NativeWindow $opened $window
    Entry-ClickTarget ([pscustomobject]@{node=[pscustomobject]@{bounds=$dialog.fields.language.bounds};window=$window})
    $null=Entry-Wait {param($t) @(foreach($p in $t.Popups){Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -ceq 'English (United Kingdom)'}}).Count -eq 1}
    $popup=Grid-Observe 'inline-spelling-standalone-language'
    Entry-ClickTarget (Spelling-MenuItem $popup 'English (United Kingdom)' -AnyPopup)
    $changed=Grid-Wait 'inline-spelling-standalone-writeback' {param($s) $s.inline_spelling.language -ceq 'en_GB' -and $s.inline_spelling.standalone.open}
    if($changed.state.document.draft){throw 'Standalone spell-check unexpectedly manufactured a pending draft.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $configBytes){throw 'Standalone shared language writeback flushed configuration before normal exit.'}
    Entry-Click 'Cancel' 'Spell Checker'
    return Grid-Wait 'inline-spelling-standalone-close' {param($s) !$s.inline_spelling.standalone.open}
}
function Entry-Scenario {
    $script:calltipSizes=@{};$script:spellingDeltas=@();$seed=Spelling-Seed
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $header=(@($template -split '\r?\n'|Where-Object {$_ -cnotmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -cmatch '^Style:'});$script:gridInfo=@('ScriptType: v4.00+','Title: Entry visual and dictionaries Ω','PlayResX: 320','PlayResY: 180')
    $body='中😀speling🧪文 good {\fnspeling\pos(120,240)}correct\N{\p1}m 0 0 l 10 10{\p0} café typo wrng qzxqzx'
    $rowBody='中😀speling🧪文 good qzxqzx';$longBody=('good '*140)+'spelling café'
    $events=@(('Dialogue: 0,0:00:01.00,0:00:03.00,Default,人物Ω,12,23,34,inline,'+$body),('Dialogue: 1,0:00:04.00,0:00:06.00,Default,Other,0,0,0,keyboard,'+$rowBody),('Dialogue: 2,0:00:07.00,0:00:09.00,Default,Long,0,0,0,response,'+$longBody))
    $script:gridInput=Join-Path $outputPath 'inline-spelling-input.ass';[IO.File]::WriteAllText($gridInput,$header+"`n"+($events -join "`n"));$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$gridInput)
    $null=Entry-Start 'inline-spelling' -ReadyTitle 'AegisubGac | inline-spelling-input.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $initial=Grid-WaitDocumentBinding 'inline-spelling-initial' $gridInput 3
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0);Spelling-Marks $initial @('speling','typo','wrng','qzxqzx') -Image
    if(!$initial.state.inline_spelling.provider_present -or !$initial.state.inline_spelling.available -or !$initial.state.inline_spelling.enabled -or $initial.state.document.modified -or $initial.state.document.can_undo){throw 'Real Hunspell fixture was unavailable or initial decoration created history.'}
    $originalEvents=@($events)
    Entry-TypeTarget (Grid-Field $initial 'end') '0:00:03.87'
    $draft=Grid-Wait 'inline-spelling-timing-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.87'}
    $cancelled=Spelling-Open $draft 'speling' -Keyboard;$draft=Spelling-Cancel $cancelled
    $focusMenu=Spelling-Open $draft 'speling' -Keyboard;Entry-ClickTarget (Grid-Field $focusMenu 'actor')
    $draft=Grid-Wait 'inline-spelling-focus-cancel' {param($s) $s.grid.fields.actor.focused -and !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text};Calltip-Preserve $draft $focusMenu -Caret
    $menu=Spelling-Open $draft 'speling';$beforeBookmark=$menu.state.document.bookmark
    if('spelling' -cnotin $menu.state.inline_spelling.menu.suggestions){throw 'Real Hunspell did not offer the fixed spelling correction.'}
    Entry-ClickTarget (Spelling-MenuItem $menu 'spelling')
    $start=$body.IndexOf('speling');$body=$body.Remove($start,7).Insert($start,'spelling');Grid-EditEvent $events 0 9 $body
    $replaced=Grid-Wait 'inline-spelling-mouse-replaced' {param($s) $s.grid.fields.body.text -ceq $body -and !$s.inline_spelling.menu.visible}
    Grid-Content $replaced $events 0 @(0);Visual-Bookmark $replaced $body $start ($start+8)
    if(!$replaced.state.document.draft -or $replaced.state.grid.fields.end.text -cne '0:00:03.87' -or $replaced.state.document.committed_revision -le $menu.state.document.committed_revision){throw 'Suggestion did not create its one text transaction while preserving the timing draft.'}
    $textEvents=@($events);Spelling-Marks $replaced @('typo','wrng','qzxqzx') -Image
    Entry-Key 'Ctrl+F9';$timed=Grid-Wait 'inline-spelling-explicit-timing' {param($s) !$s.document.draft};Grid-EditEvent $events 0 2 '0:00:03.87';Grid-Content $timed $events 0 @(0)
    Entry-ClickTarget (Grid-Field $timed 'actor')
    $undoTiming=Spelling-History $timed 'inline-spelling-undo-timing' 'Ctrl+Z' $textEvents $start ($start+8) $true $true $true
    $undoText=Spelling-History $undoTiming 'inline-spelling-undo-text' 'Ctrl+Z' $originalEvents $beforeBookmark.selection_start $beforeBookmark.selection_end $false $false $true
    $redoText=Spelling-History $undoText 'inline-spelling-redo-text' 'Ctrl+Y' $textEvents $start ($start+8) $true $true $true
    $at=Spelling-History $redoText 'inline-spelling-redo-timing' 'Ctrl+Y' $events $start ($start+8) $true $true $false
    Entry-Evidence $inlineSpellingCases[0] $at.tree

    Grid-Focus $at 1;$row=Grid-Wait 'inline-spelling-keyboard-row' {param($s) $s.document.active_row -eq 1}
    $menu=Spelling-Open $row 'speling' -Keyboard;Entry-ClickTarget (Spelling-MenuItem $menu 'spelling')
    $rowStart=$rowBody.IndexOf('speling');$rowBody=$rowBody.Remove($rowStart,7).Insert($rowStart,'spelling');Grid-EditEvent $events 1 9 $rowBody
    $row=Grid-Wait 'inline-spelling-keyboard-replaced' {param($s) $s.grid.fields.body.text -ceq $rowBody -and !$s.inline_spelling.menu.visible};Grid-Content $row $events 1 @(1);Visual-Bookmark $row $rowBody $rowStart ($rowStart+8)
    $noSuggestions=Spelling-Open $row 'qzxqzx' -Keyboard
    if($noSuggestions.state.inline_spelling.menu.suggestions.Count){throw 'No-suggestion fixture unexpectedly has correction suggestions.'}
    $null=Spelling-MenuItem $noSuggestions 'No correction suggestions';$row=Spelling-Cancel $noSuggestions
    Grid-Focus $row 2;$long=Grid-Wait 'inline-spelling-long-row' {param($s) $s.document.active_row -eq 2};$long=Calltip-Caret $long 0
    $inputStart=$watch.ElapsedMilliseconds;$null=Entry-Request 'IO' $long.state.window_id '!Type:x'
    $typed=Grid-Wait 'inline-spelling-long-real-input' {param($s) $s.grid.fields.body.text -ceq ('x'+$longBody)}
    $inputEnd=$watch.ElapsedMilliseconds;Grid-EditEvent $events 2 9 ('x'+$longBody);Grid-Content $typed $events 2 @(2);Spelling-Marks $typed @('xgood')
    $null=Entry-Request 'IO' $typed.state.window_id '!KeyPress:Backspace'
    $removed=Grid-Wait 'inline-spelling-long-real-delete' {param($s) $s.grid.fields.body.text -ceq $longBody};Grid-EditEvent $events 2 9 $longBody;Grid-Content $removed $events 2 @(2);Spelling-Marks $removed @()
    [ordered]@{characters=$longBody.Length;insert_started_ms=$inputStart;insert_observed_ms=$inputEnd;insert_to_fresh_observation_ms=$inputEnd-$inputStart;delete_observed_ms=$watch.ElapsedMilliseconds;source=$typed.state.inline_spelling.source_id;revision=$typed.state.document.revision;window_id=$typed.state.window_id;http_response_is_not_completion=$true}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'inline-spelling-response.json') -Encoding utf8NoBOM
    Grid-Focus $removed 0;$at=Grid-Wait 'inline-spelling-language-row' {param($s) $s.document.active_row -eq 0}
    $disabled=Spelling-Language $at '';Spelling-Marks $disabled @() -Hidden
    if($disabled.state.inline_spelling.enabled -or $disabled.state.inline_spelling.available){throw 'Empty language did not disable the real checker.'}
    $at=Spelling-Language $disabled 'en_US';Spelling-Marks $at @('typo','wrng','qzxqzx')
    $british=Spelling-Language $at 'en_GB';Spelling-Marks $british @('wrng','qzxqzx')
    $at=Spelling-Language $british 'en_US';Spelling-Marks $at @('typo','wrng','qzxqzx')
    $stale=Spelling-Open $at 'typo' -Keyboard;Grid-Focus $stale 1
    $retired=Grid-Wait 'inline-spelling-row-retires-menu' {param($s) $s.document.active_row -eq 1 -and !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text};Grid-Content $retired $events 1 @(1)
    Grid-Focus $retired 0;$at=Grid-Wait 'inline-spelling-return-row' {param($s) $s.document.active_row -eq 0};Grid-Content $at $events 0 @(0)
    Entry-Evidence $inlineSpellingCases[1] $at.tree -Image

    if($InlineSpellingIntegration){
        $at=Calltip-Caret $at ($body.IndexOf('120')+1);$at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos')) -Image
        foreach($visible in $false,$true){Entry-Key 'Ctrl+F1';$toggle=Grid-Wait ('inline-spelling-toolbar-'+$visible) {param($s) $s.grid.integrated.toolbar_visible -eq $visible -and $s.grid.integrated.toolbar_option -eq $visible};Calltip-Preserve $toggle $at;$at=Calltip-Wait $toggle '\pos(X,Y)' 5 6 ($body.IndexOf('pos'));Spelling-Marks $at @('typo','wrng','qzxqzx')}
        $at=Calltip-Caret $at $body.Length;$null=Entry-Request 'IO' $at.state.window_id '!Type:{'
        $paired=Grid-Wait 'inline-spelling-smart-pair' {param($s) $s.grid.fields.body.text -ceq ($body+'{}')};Visual-Bookmark $paired ($body+'{}') ($body.Length+1) ($body.Length+1)
        $null=Entry-Request 'IO' $paired.state.window_id '!KeyPress:Backspace';$at=Grid-Wait 'inline-spelling-smart-pair-delete' {param($s) $s.grid.fields.body.text -ceq $body};Grid-Content $at $events 0 @(0)
        $at=Spelling-Standalone $at;Grid-Content $at $events 0 @(0);Spelling-Marks $at @('wrng','qzxqzx') -Image
        $at=Spelling-Language $at 'en_US';Spelling-Marks $at @('typo','wrng','qzxqzx')
        Entry-Evidence $inlineSpellingIntegratedCase $at.tree
    }
    $savedPath=Join-Path $outputPath 'inline-spelling-saved Ω😀.ass';Entry-Picker $savedPath -SaveAs
    $saved=Grid-Wait 'inline-spelling-save' {param($s) !$s.document.modified -and !$s.document.draft -and $s.document.path -ceq $savedPath};Grid-Content $saved $events 0 @(0)
    $savedBytes=Grid-File $savedPath $events 'inline-spelling-saved'
    $otherPath=Join-Path $outputPath 'inline-spelling-other.ass';$otherEvents=@($events);$otherEvents[0]=$otherEvents[0].Replace($body,'good qzxqzx');[IO.File]::WriteAllText($otherPath,$header+"`n"+($otherEvents -join "`n"))
    $old=Spelling-Open $saved 'typo' -Keyboard;Entry-Click 'File'
    $dismissed=Grid-Wait 'inline-spelling-file-menu-dismissal' {param($s) !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text};Calltip-Preserve $dismissed $old -Caret
    Entry-Key 'Esc';$null=Entry-Wait {param($tree) !$tree.Popups.Count}
    Entry-Picker $otherPath
    $other=Grid-WaitDocumentBinding 'inline-spelling-rebound' $otherPath 3;Grid-Content $other $otherEvents 0 @(0)
    if($other.state.inline_spelling.menu.visible -or $other.state.inline_spelling.menu.source_text -or $other.state.inline_spelling.source_id -ceq $old.state.inline_spelling.source_id){throw 'Rebinding after actual File-menu dismissal retained the old snapshot/source identity.'}
    Entry-Picker $savedPath;$saved=Grid-WaitDocumentBinding 'inline-spelling-return-saved' $savedPath 3;Grid-Content $saved $events 0 @(0)
    $null=Entry-Preferences;Entry-Page 'Interface';Entry-Form 'Dictionaries path' '?user/inline-dictionaries-next';Entry-Click 'Apply' 'Preferences';$null=Entry-ClosePreferences
    $pathChanged=Grid-Wait 'inline-spelling-path-old-session' {param($s) !$s.grid.preferences.open}
    if($pathChanged.state.inline_spelling.checker_id -cne $saved.state.inline_spelling.checker_id){throw 'Dictionary path incorrectly recreated the existing inline checker session.'}
    Calltip-Preserve $pathChanged $saved -Caret;Spelling-Marks $pathChanged @('typo','wrng','qzxqzx') -Image
    Calltip-Stop;$persisted=Calltip-Config
    $firstExpected=ConvertFrom-Json ($seed|ConvertTo-Json -Depth 100) -AsHashtable -Depth 100;$firstExpected.Path.Dictionary='?user/inline-dictionaries-next'
    $firstChanges=Config-Diff $firstExpected $persisted
    [ordered]@{seed=$seed;expected=$firstExpected;actual=$persisted;unexpected_changes=$firstChanges;allowed_ui_delta='/Path/Dictionary'}|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'inline-spelling-first-persistence.json') -Encoding utf8NoBOM
    if($firstChanges.Count){throw 'First normal close changed complete seeded configuration beyond its explicit dictionary-path UI change.'}
    $expectedConfig=Spelling-StoppedDelta 'syntax-disabled' {param($config) $config.Subtitle.Highlight.Syntax=$false} @('/Subtitle/Highlight/Syntax')
    $script:gridIdentity=$null;$arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath)
    $null=Entry-Start 'inline-spelling-restart' -ReadyTitle 'AegisubGac | inline-spelling-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $reopened=Grid-WaitDocumentBinding 'inline-spelling-reopened' $savedPath 3;Grid-Content $reopened $events 0 @(0)
    if($reopened.state.document.modified -or $reopened.state.document.can_undo -or $reopened.state.document.can_redo -or $reopened.state.document.draft -or !$reopened.state.inline_spelling.available -or $reopened.state.inline_spelling.syntax_enabled){throw 'Restart restored stale history or lost the explicit syntax setting and loaded checker.'}
    Spelling-Marks $reopened @('typo','qzxqzx') -Hidden -Image
    $menu=Spelling-Open $reopened 'qzxqzx' -Keyboard;$reopened=Spelling-Cancel $menu
    $reopened=Calltip-Caret $reopened ($start+5);$null=Entry-Request 'IO' $reopened.state.window_id '!KeyPress:Backspace'
    $offBody=$body.Remove($start+4,1)
    $offEdited=Grid-Wait 'inline-spelling-hidden-real-edit' {param($s) $s.grid.fields.body.text -ceq $offBody}
    Spelling-Marks $offEdited @('speling','typo','qzxqzx') -Hidden -Image
    $menu=Spelling-Open $offEdited 'speling' -Keyboard
    if('spelling' -cnotin $menu.state.inline_spelling.menu.suggestions){throw 'Syntax-disabled context menu lost real correction suggestions.'}
    Entry-ClickTarget (Spelling-MenuItem $menu 'spelling')
    $reopened=Grid-Wait 'inline-spelling-hidden-replacement' {param($s) $s.grid.fields.body.text -ceq $body -and !$s.inline_spelling.menu.visible}
    Grid-Content $reopened $events 0 @(0);Spelling-Marks $reopened @('typo','qzxqzx') -Hidden
    Entry-Key 'Ctrl+S';$reopened=Grid-Wait 'inline-spelling-hidden-save' {param($s) !$s.document.modified}
    if((Grid-File $savedPath $events 'inline-spelling-hidden-saved') -cne $savedBytes){throw 'Hidden-mark replacement did not restore exactly the normally saved ASS bytes.'}
    $configBefore=Calltip-Config;if((Config-Diff $expectedConfig $configBefore).Count){throw 'Same-profile restart changed complete persisted options.'}
    Calltip-Stop
    if((Config-Diff $expectedConfig (Calltip-Config)).Count){throw 'Second normal close changed unrelated persisted configuration.'}
    $expectedConfig=Spelling-StoppedDelta 'unavailable-language-and-visible-syntax' {param($config) $config.Tool.'Spell Checker'.Language='zz_ZZ';$config.Subtitle.Highlight.Syntax=$true} @('/Subtitle/Highlight/Syntax','/Tool/Spell Checker/Language')
    $script:gridIdentity=$null
    $null=Entry-Start 'inline-spelling-unavailable' -ReadyTitle 'AegisubGac | inline-spelling-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $unavailable=Grid-WaitDocumentBinding 'inline-spelling-unavailable' $savedPath 3;Grid-Content $unavailable $events 0 @(0)
    if(!$unavailable.state.inline_spelling.provider_present -or !$unavailable.state.inline_spelling.enabled -or $unavailable.state.inline_spelling.available){throw 'Unknown dictionary language was falsely reported as a ready checker.'}
    $menu=Spelling-Open $unavailable 'qzxqzx' -Keyboard;$null=Spelling-MenuItem $menu 'The selected spellchecker dictionary is unavailable.';$unavailable=Spelling-Cancel $menu
    $fresh=Spelling-Language $unavailable 'en_US'
    if(!$fresh.state.inline_spelling.available){throw 'Selecting the available dictionary did not activate the fresh checker session.'}
    Spelling-Marks $fresh @('typo','qzxqzx') -Image;Grid-Content $fresh $events 0 @(0)
    if($fresh.state.document.modified -or $fresh.state.document.can_undo -or $fresh.state.document.can_redo -or $fresh.state.document.draft){throw 'Fresh checker/language operations created document state.'}
    $fresh=Spelling-Open $fresh 'qzxqzx' -Keyboard
    Calltip-Stop;$expectedConfig.Tool.'Spell Checker'.Language='en_US'
    $unexpected=Config-Diff $expectedConfig (Calltip-Config)
    $sourceUnchanged=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -ceq $gridInputBytes;$savedUnchanged=(Grid-File $savedPath $events 'inline-spelling-reopened-final') -ceq $savedBytes
    [ordered]@{reseeded=$false;normal_persistence_verified=$true;explicit_stopped_deltas=$spellingDeltas;unexpected_config_changes=$unexpected;source_unchanged=$sourceUnchanged;saved_unchanged=$savedUnchanged;launches=$result.launches}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'inline-spelling-lifetimes.json') -Encoding utf8NoBOM
    if($unexpected.Count -or !$sourceUnchanged -or !$savedUnchanged){throw 'Final spelling lifecycle changed unrelated configuration or original/saved ASS.'}
    Entry-Evidence $inlineSpellingCases[2] $fresh.tree;Check-Process
}
