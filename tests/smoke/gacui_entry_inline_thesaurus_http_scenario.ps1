. (Join-Path $PSScriptRoot 'gacui_entry_native_window.ps1')
. (Join-Path $PSScriptRoot 'gacui_config_assertions.ps1')
$script:inlineThesaurusCases=@(
    'EntryInlineThesaurusRepeatedUnicodeMouseReplacementPreservesDraftAndExactHistory',
    'EntryInlineThesaurusKeyboardGroupsLanguagesAndStaleMenusStayDocumentOwned',
    'EntryInlineThesaurusSaveRebindAndNormalRestartRetainCheckpoint',
    'EntryInlineThesaurusMissingDictionaryRestartRecoversWithoutConfigReseed')
$script:inlineThesaurusIntegratedCase='EntryInlineThesaurusCalltipSpellingToolbarComposeInOneSession'

function Assert-InlineThesaurusReport($Report,[string]$Directory,[bool]$Integrated) {
    $expected=@($script:inlineThesaurusCases)
    if($Integrated){$expected=@($expected[0..1])+@($script:inlineThesaurusIntegratedCase)+@($expected[2..3])}
    $scenario=if($Integrated){'real-entry-inline-thesaurus-integration'}else{'real-entry-inline-thesaurus'}
    if($Report.status -cne 'passed' -or $Report.scenario -cne $scenario -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
       $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($expected -join ',') -or
       $Report.failures -isnot [array] -or $Report.failures.Count -or $Report.launches.Count -ne 3 -or
       ($Report.launches.phase -join ',') -cne 'thesaurus,thesaurus-restart,thesaurus-unavailable' -or
       @($Report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -ge 300000){throw 'Thesaurus report lacks exact stages, three normal lifetimes or the original deadline.'}
    foreach($launch in $Report.launches){if($launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'Thesaurus process did not exit normally.'}}
    $closes=@(Get-Content -LiteralPath (Join-Path $Directory 'inline-thesaurus-owned-close.jsonl')|ForEach-Object {ConvertFrom-Json -InputObject $_})
    if($closes.Count -ne 3){throw 'Thesaurus report lacks three actual mapped main-window close receipts.'}
    for($i=0;$i -lt $closes.Count;$i++) {
        $close=$closes[$i];$launch=$Report.launches[$i]
        if($close.phase -cne $launch.phase -or $close.process_id -isnot [long] -or $close.process_id -ne $launch.process_id -or
           $close.sequence -isnot [long] -or $close.sequence -le 0 -or $close.hwnd -isnot [long] -or $close.hwnd -le 0 -or $close.window_id -isnot [string] -or !$close.window_id -or
           $close.close_posted -isnot [bool] -or !$close.close_posted -or $close.normal_exit -isnot [bool] -or !$close.normal_exit -or $close.disposed -isnot [bool] -or !$close.disposed -or
           $close.exit_code -isnot [long] -or $close.exit_code -ne $launch.exit_code -or $close.timeout_ms -isnot [long] -or $close.timeout_ms -le 0 -or $close.timeout_ms -gt 5000 -or
           $close.started_elapsed_ms -isnot [long] -or $close.completed_elapsed_ms -isnot [long] -or $close.completed_elapsed_ms -lt $close.started_elapsed_ms -or $close.completed_elapsed_ms -ge 300000){throw 'Thesaurus close receipt lost its mapped owner, normal-exit association or original deadline.'}
    }
    $proof=Get-Content -LiteralPath (Join-Path $Directory 'inline-thesaurus-lifetimes.json') -Raw|ConvertFrom-Json
    foreach($field in 'source_unchanged','saved_unchanged','normal_persistence_verified','dictionary_move_preserved_config'){
        if($proof.$field -isnot [bool] -or !$proof.$field){throw ('Thesaurus lifetime proof lacks '+$field)}
    }
    if($proof.reseeded -isnot [bool] -or $proof.reseeded -or $proof.raw_config_changes -ne 0 -or $proof.dictionary_moves -ne 1 -or
       $proof.unexpected_config_changes -isnot [array] -or $proof.unexpected_config_changes.Count){throw 'Thesaurus restart changed configuration outside actual language selection or reseeded its profile.'}
    $contract=Get-Content -LiteralPath (Join-Path $Directory 'inline-thesaurus-input-contract.json') -Raw|ConvertFrom-Json
    if($contract.apps_input -cne 'native-window-message' -or $contract.apps_virtual_key -ne 93 -or ($contract.apps_messages -join ',') -cne '256,257' -or
       $contract.physical_keyboard -isnot [bool] -or $contract.physical_keyboard -or $contract.global_input -isnot [bool] -or $contract.global_input){throw 'Thesaurus Apps input contract claims an unapproved input route.'}
    $records=@(Get-Content -LiteralPath (Join-Path $Directory 'inline-thesaurus-native-apps.jsonl')|ForEach-Object {ConvertFrom-Json -InputObject $_})
    $inputs=@($records|Where-Object kind -CEQ 'input');$menus=@($records|Where-Object kind -CEQ 'menu')
    if($records.Count -ne 6 -or $inputs.Count -ne 3 -or $menus.Count -ne 3 -or ($inputs.input_id -join ',') -cne '1,2,3' -or ($inputs.phase -join ',') -cne 'thesaurus,thesaurus,thesaurus-restart'){throw 'Thesaurus Apps input/menu receipts are missing, duplicated or outside their expected lifetimes.'}
    foreach($nativeInput in $inputs) {
        $receipt=$nativeInput.receipt;$linked=@($menus|Where-Object input_id -EQ $nativeInput.input_id);$launch=@($Report.launches|Where-Object phase -CEQ $nativeInput.phase)
        foreach($field in 'Handle','ProcessId','ThreadId','DeadlineTick','StartedTick','FinishedTick','DownMessage','UpMessage','VirtualKey','DownLParam','UpLParam','DownPosted','UpPosted','DownError','UpError','Phase'){
            if($field -cnotin $receipt.PSObject.Properties.Name){throw ('Native Apps receipt omitted '+$field)}
        }
        foreach($field in 'Handle','ProcessId','ThreadId','DeadlineTick','StartedTick','FinishedTick','DownMessage','UpMessage','VirtualKey','DownLParam','UpLParam','DownError','UpError'){
            if($receipt.$field -isnot [long]){throw ('Native Apps receipt lost integer '+$field)}
        }
        if($nativeInput.input_id -isnot [long] -or $nativeInput.input_sequence -isnot [long] -or $nativeInput.body_focused -isnot [bool] -or !$nativeInput.body_focused -or
           $nativeInput.mode -cne 'native-window-message' -or $nativeInput.physical_keyboard -isnot [bool] -or $nativeInput.physical_keyboard -or $nativeInput.global_input -isnot [bool] -or $nativeInput.global_input -or
           $launch.Count -ne 1 -or $nativeInput.process_id -ne $launch[0].process_id -or $receipt.ProcessId -ne $nativeInput.process_id -or $receipt.Handle -ne $nativeInput.hwnd -or $receipt.Handle -le 0 -or $receipt.ThreadId -le 0 -or
           $receipt.DownPosted -isnot [bool] -or !$receipt.DownPosted -or $receipt.UpPosted -isnot [bool] -or !$receipt.UpPosted -or
           $receipt.DownMessage -ne 256 -or $receipt.UpMessage -ne 257 -or $receipt.VirtualKey -ne 93 -or $receipt.DownLParam -ne 1 -or $receipt.UpLParam -ne -1073741823 -or
           $receipt.Phase -cne 'completed' -or $receipt.DownError -ne 0 -or $receipt.UpError -ne 0 -or $receipt.StartedTick -le 0 -or $receipt.FinishedTick -lt $receipt.StartedTick -or $receipt.FinishedTick -ge $receipt.DeadlineTick){throw 'Native Apps message pair lacks successful typed results, ownership or its original deadline.'}
        if($linked.Count -ne 1){throw 'Native Apps input has no unique successful menu association.'}
        $menu=$linked[0]
        if($menu.input_id -isnot [long] -or $menu.input_sequence -isnot [long] -or $menu.menu_sequence -isnot [long] -or $menu.interaction -isnot [long] -or
           $menu.keyboard -isnot [bool] -or !$menu.keyboard -or $menu.process_id -ne $nativeInput.process_id -or $menu.phase -cne $nativeInput.phase -or
           $menu.input_sequence -ne $nativeInput.input_sequence -or $menu.menu_sequence -le $nativeInput.input_sequence -or $menu.interaction -le 0 -or
           $menu.source_id -cne $nativeInput.source_id -or $menu.revision -ne $nativeInput.revision -or $menu.line_id -ne $nativeInput.row_ids[$nativeInput.active_row] -or $menu.source_text -cne $nativeInput.source_text){throw 'Native Apps receipt is not bound to its fresh actual keyboard menu and original source target.'}
    }
}

function Thesaurus-State($Sample) {
    $p=$Sample.state.inline_thesaurus
    if($p.provider_present -isnot [bool] -or !$p.provider_present -or $p.state -cnotin @('Unavailable','Loading','Ready') -or
       $p.document_source_id -cne $Sample.state.inline_spelling.document_source_id -or $p.document_revision -ne $Sample.state.document.revision){throw 'Thesaurus observation has no current typed provider/document state.'}
    return $p
}

function Thesaurus-PreserveOpenMenu($After,$Before,$BeforeNative) {
    Calltip-Preserve $After $Before
    $beforeFields=ConvertFrom-Json ($Before.state.grid.fields|ConvertTo-Json -Depth 12) -AsHashtable
    $afterFields=ConvertFrom-Json ($After.state.grid.fields|ConvertTo-Json -Depth 12) -AsHashtable
    $beforeThesaurus=ConvertFrom-Json ($Before.state.inline_thesaurus|ConvertTo-Json -Depth 20) -AsHashtable
    $afterThesaurus=ConvertFrom-Json ($After.state.inline_thesaurus|ConvertTo-Json -Depth 20) -AsHashtable
    if($After.state.sequence -le $Before.state.sequence -or $After.state.process_id -ne $Before.state.process_id -or $After.state.window_id -cne $Before.state.window_id -or $After.state.hwnd -ne $Before.state.hwnd -or
       (Config-Diff $beforeFields $afterFields).Count -or (Config-Diff $beforeThesaurus $afterThesaurus).Count){throw 'Blocked menu input changed a complete editor field, provider or captured menu target.'}
    $afterNative=Entry-NativeWindow $After (Spelling-MenuWindow $After)
    if($afterNative.hwnd -ne $BeforeNative.hwnd -or $afterNative.window.Owner -ne $BeforeNative.window.Owner){throw 'Blocked menu input replaced the actual popup HWND or native owner.'}
}

function Thesaurus-CurrentProjection($State) {
    $projection=$State.inline_spelling
    return $projection.revision -eq $State.document.revision -and $projection.source_id -ceq $projection.document_source_id -and
        $projection.document_source_id -ceq $State.inline_thesaurus.document_source_id -and $projection.line_id -eq $State.ass.row_ids[$State.document.active_row] -and
        $projection.source_text -ceq $State.grid.fields.body.text -and $projection.viewer_text -ceq $projection.source_text
}

function Thesaurus-Stop {
    Check-Process;$sample=Grid-Observe 'thesaurus-owned-normal-close';$native=Entry-NativeWindow $sample $sample.tree.MainWindow
    if($sample.tree.MainWindow.windowId -cne $sample.state.window_id -or $native.hwnd -ne $sample.state.hwnd -or $native.hwnd -ne $session.MainWindow.ToInt64() -or
       $sample.state.process_id -ne $session.Process.Id -or $native.window.ProcessId -ne $session.Process.Id -or $native.window.Enabled -isnot [bool] -or !$native.window.Enabled){throw 'Normal close lacks the fresh mapped enabled main HWND of this process lifetime.'}
    $close=[ordered]@{phase=$phase;sequence=$sample.state.sequence;process_id=$session.Process.Id;window_id=$sample.state.window_id;hwnd=$native.hwnd;source_id=$sample.state.inline_thesaurus.document_source_id;started_elapsed_ms=$watch.ElapsedMilliseconds;completed_elapsed_ms=$null;close_posted=$false;timeout_ms=$null;exit_code=$null;normal_exit=$false;disposed=$false}
    try {
        $session.CloseOwnedWindow([long]$native.hwnd);$close.close_posted=$true
        $remaining=[Math]::Min(5000,$workerTimeout*1000-$watch.ElapsedMilliseconds);$close.timeout_ms=$remaining
        if($remaining -le 0){throw [TimeoutException]::new('Thesaurus normal close exhausted its original scenario deadline.')}
        $exit=$session.WaitForExit($remaining);$close.exit_code=$exit;$result.launches+=[ordered]@{phase=$phase;process_id=$close.process_id;exit_code=$exit}
        if($exit -ne 0){throw 'Thesaurus lifecycle did not exit normally.'}
        $close.normal_exit=$true;$session.Dispose();$close.disposed=$true;$script:session=$null;$script:base=$null;Check-Process
    } finally {
        $close.completed_elapsed_ms=$watch.ElapsedMilliseconds
        $close|ConvertTo-Json -Depth 8 -Compress|Add-Content (Join-Path $outputPath 'inline-thesaurus-owned-close.jsonl') -Encoding utf8NoBOM
    }
}

function Thesaurus-WaitState([string]$Language,[string]$State) {
    $deadline=[Math]::Min($workerTimeout*1000,$watch.ElapsedMilliseconds+30000)
    do {
        Check-Process;$sample=Grid-Observe ('thesaurus-provider-'+$State);$p=Thesaurus-State $sample
        [ordered]@{sequence=$sample.state.sequence;elapsed_ms=$watch.ElapsedMilliseconds;language=$p.language;state=$p.state;source_id=$p.document_source_id;revision=$p.document_revision;window_id=$sample.state.window_id}|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'inline-thesaurus-provider.jsonl') -Encoding utf8NoBOM
        if($p.language -cne $Language){throw 'Thesaurus job observation belongs to another language.'}
        if($p.state -ceq $State){return $sample}
        if($p.state -cne 'Loading'){throw ('Thesaurus load reached terminal '+$p.state+' instead of '+$State)}
    } while($watch.ElapsedMilliseconds -lt $deadline)
    throw 'Thesaurus load exceeded its separate job deadline within the original scenario budget.'
}

function Thesaurus-Word($Sample,[string]$Word,[int]$Start) {
    $body=$Sample.state.grid.fields.body.text
    if($Start -lt 0 -or $Start+$Word.Length -gt $body.Length -or $body.Substring($Start,$Word.Length) -cne $Word){throw 'Independent word target does not match the complete expected body.'}
    $words=@($Sample.state.inline_spelling.words|Where-Object {$_.word -ceq $Word -and $_.start_utf16 -eq $Start})
    $byte=[Text.Encoding]::UTF8.GetByteCount($body.Substring(0,$Start));$length=[Text.Encoding]::UTF8.GetByteCount($Word)
    if($words.Count -ne 1 -or $words[0].end_utf16 -ne $Start+$Word.Length -or $words[0].start_byte -ne $byte -or $words[0].length_byte -ne $length){throw 'Observed token disagrees with the independent occurrence and UTF-8/UTF-16 range.'}
    return $words[0]
}

function Thesaurus-UniqueStart($Sample,[string]$Word) {
    $body=$Sample.state.grid.fields.body.text;$start=$body.IndexOf($Word,[StringComparison]::Ordinal)
    if($start -lt 0 -or $body.IndexOf($Word,$start+$Word.Length,[StringComparison]::Ordinal) -ge 0){throw ('Expected a unique non-repeated fixture token: '+$Word)}
    return $start
}

function Thesaurus-Item($Sample,[string]$Name,[switch]$Disabled) {
    $control=$Sample.state.inline_thesaurus.controls.$Name
    if(!$control -or $control.present -isnot [bool] -or !$control.present -or $control.enabled -isnot [bool] -or
       $control.visually_enabled -isnot [bool] -or $control.enabled -eq $Disabled.IsPresent -or $control.visually_enabled -eq $Disabled.IsPresent){throw ('Thesaurus named menu control has wrong actual enabled state: '+$Name)}
    $windows=@(@($Sample.tree.SubWindows)+@($Sample.tree.Popups)|Where-Object windowId -CEQ $control.window_id)
    if($windows.Count -ne 1){throw 'Thesaurus item has no unique actual Controls popup.'}
    $targets=@(Entry-Nodes $windows[0]|Where-Object {(Entry-NodeText $_.node) -ceq $control.text -and $_.node.element -cmatch '^Label:'})
    if($targets.Count -ne 1){throw 'Thesaurus label is not unique inside its observed native menu.'}
    $target=$targets[0];$native=Entry-NativeWindow $Sample $target.window;$b=$target.node.bounds
    foreach($clip in @($target.window.bounds)+@($target.ancestors|ForEach-Object bounds)){if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw 'Thesaurus menu label is clipped by an actual ancestor.'}}
    if([long]$b.x1*$native.dpi -lt 0 -or [long]$b.y1*$native.dpi -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Thesaurus menu label escapes its actual native client.'}
    $owners=@($Sample.state.hwnd)+@(foreach($popup in $Sample.tree.Popups){(Entry-NativeWindow $Sample $popup).hwnd})
    if($native.window.Owner -notin $owners -or $native.window.Owner -eq $native.hwnd){throw 'Thesaurus popup is outside the current owned focus family.'}
    return $target
}

function Thesaurus-Open($Sample,[string]$Word,[int]$Start,[ValidateSet('Mouse','Apps','Shift+F10')][string]$Mode='Shift+F10') {
    $wordInfo=Thesaurus-Word $Sample $Word $Start;$appsId=$null
    if($Mode -ceq 'Mouse') {
        $a=$wordInfo.start_bounds;$b=$wordInfo.end_bounds
        if($a.y1 -ne $b.y1 -or $a.y2 -ne $b.y2 -or $b.x1 -le $a.x1){throw 'Mouse thesaurus fixture requires a fully rendered unwrapped token.'}
        $rect=[pscustomobject]@{x1=$a.x1;y1=$a.y1;x2=$b.x1;y2=$a.y2}
        foreach($clip in $Sample.state.inline_spelling.ancestors){if(!(Entry-Visible ([pscustomobject]@{bounds=$rect}) ([pscustomobject]@{bounds=$clip}))){throw 'Thesaurus mouse target is clipped by its mounted body ancestor.'}}
        $target=Grid-Target $Sample $rect;$point=Entry-Point $target
        $null=Entry-Request 'IO' $target.window.windowId ('!RightClick:'+$point[0]+','+$point[1])
    } else {
        $Sample=Calltip-Caret $Sample ($Start+1)
        if($Mode -ceq 'Apps'){
            Check-Process;$state=Thesaurus-State $Sample;$native=Entry-NativeWindow $Sample $Sample.tree.MainWindow
            if($Sample.tree.MainWindow.windowId -cne $Sample.state.window_id -or $native.hwnd -ne $Sample.state.hwnd -or $Sample.state.process_id -ne $session.Process.Id -or $native.window.ProcessId -ne $session.Process.Id -or
               $native.window.Enabled -isnot [bool] -or !$native.window.Enabled -or $Sample.state.grid.fields.body.focused -isnot [bool] -or !$Sample.state.grid.fields.body.focused -or
               $Sample.state.document.bookmark.insertion_point -ne $Start+1 -or $Sample.state.document.bookmark.selection_start -ne $Start+1 -or $Sample.state.document.bookmark.selection_end -ne $Start+1){throw 'Native Apps input lacks the fresh mapped enabled main HWND and exact focused body caret.'}
            $deadline=[Math]::Min([long]$SupervisorDeadlineTick,[Environment]::TickCount64+$workerTimeout*1000-$watch.ElapsedMilliseconds)
            $appsId=++$script:thesaurusAppsSequence;$receipt=[ResizeProbeDesktop+EntryAppsReceipt]::new()
            try {$session.PostEntryApps([long]$native.hwnd,[long]$deadline,$receipt)} finally {
                [ordered]@{kind='input';input_id=[long]$appsId;phase=$phase;mode='native-window-message';physical_keyboard=$false;global_input=$false;process_id=$session.Process.Id;hwnd=$native.hwnd;window_id=$Sample.state.window_id;input_sequence=$Sample.state.sequence;source_id=$state.document_source_id;revision=$Sample.state.document.revision;active_row=$Sample.state.document.active_row;selected_rows=$Sample.state.document.selected_rows;row_ids=$Sample.state.ass.row_ids;bookmark=$Sample.state.document.bookmark;source_text=$Sample.state.grid.fields.body.text;body_focused=$Sample.state.grid.fields.body.focused;apps_key_name=$state.apps_key_name;apps_key_roundtrip=$state.apps_key_roundtrip;receipt=$receipt}|ConvertTo-Json -Depth 24 -Compress|Add-Content (Join-Path $outputPath 'inline-thesaurus-native-apps.jsonl') -Encoding utf8NoBOM
            }
            if($receipt.DownPosted -isnot [bool] -or !$receipt.DownPosted -or $receipt.UpPosted -isnot [bool] -or !$receipt.UpPosted){throw 'Native Apps input did not post its one authorized keydown/keyup pair.'}
        } else {Entry-Key $Mode}
    }
    $after=Grid-Wait ('thesaurus-menu-'+$Mode) {param($s) $s.inline_thesaurus.menu.visible};$p=Thesaurus-State $after;$m=$p.menu
    if($m.keyboard -isnot [bool] -or $m.keyboard -ne ($Mode -cne 'Mouse') -or $m.word -cne $Word -or $m.start_utf16 -ne $Start -or $m.end_utf16 -ne $Start+$Word.Length -or
       $m.start_byte -ne $wordInfo.start_byte -or $m.length_byte -ne $wordInfo.length_byte -or $m.source_text -cne $after.state.grid.fields.body.text -or
       $m.source_id -cne $p.document_source_id -or $m.revision -ne $after.state.document.revision -or $m.line_id -ne $after.state.ass.row_ids[$after.state.document.active_row] -or
       $m.language -cne $p.language -or $m.state -cne $p.state -or $m.interaction -le $script:thesaurusInteraction -or
       $m.hit_caret.row -ne 0 -or $m.hit_caret.column -lt $Start -or $m.hit_caret.column -ge $Start+$Word.Length){throw 'Thesaurus menu captured a stale language, source, revision, occurrence or actual input target.'}
    $script:thesaurusInteraction=$m.interaction;Calltip-Preserve $after $Sample -Caret
    $window=Spelling-MenuWindow $after
    if($null -ne $appsId){[ordered]@{kind='menu';input_id=[long]$appsId;phase=$phase;process_id=$session.Process.Id;input_sequence=$Sample.state.sequence;menu_sequence=$after.state.sequence;keyboard=$m.keyboard;interaction=$m.interaction;source_id=$m.source_id;revision=$m.revision;line_id=$m.line_id;source_text=$m.source_text;start_utf16=$m.start_utf16;end_utf16=$m.end_utf16;window_id=$m.window_id}|ConvertTo-Json -Depth 12 -Compress|Add-Content (Join-Path $outputPath 'inline-thesaurus-native-apps.jsonl') -Encoding utf8NoBOM}
    [ordered]@{sequence=$after.state.sequence;mode=$Mode;apps_key_name=$p.apps_key_name;apps_key_roundtrip=$p.apps_key_roundtrip;menu=$m;native=(Entry-NativeWindow $after $window);document=$after.state.document}|ConvertTo-Json -Depth 22 -Compress|Add-Content (Join-Path $outputPath 'inline-thesaurus-menus.jsonl') -Encoding utf8NoBOM
    Entry-CaptureImage ('inline-thesaurus-menu-'+$after.state.sequence) $after.tree -NativeWindow $window
    return $after
}

function Thesaurus-Cancel($Sample) {
    Entry-Key 'Esc';$closed=Grid-Wait 'thesaurus-cancel' {param($s) !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text}
    Calltip-Preserve $closed $Sample -Caret
    return $closed
}

function Thesaurus-Expand($Sample,[string]$Name) {
    Entry-ClickTarget (Thesaurus-Item $Sample $Name) -Hover
    $opened=Grid-Wait ('thesaurus-submenu-'+$Name) {param($s) $s.inline_thesaurus.controls.$Name.submenu_open}
    Calltip-Preserve $opened $Sample
    return $opened
}

function Thesaurus-Groups($Sample) {
    $m=$Sample.state.inline_thesaurus.menu;$expected=@($script:thesaurusOracle.groups[$m.language][$m.word])
    $actual=ConvertFrom-Json (ConvertTo-Json -InputObject @($m.groups) -Depth 12) -AsHashtable -NoEnumerate
    if((Config-Diff $expected $actual).Count){throw 'Real MyThes groups, definitions, order or complete suggestion text differ from the literal oracle.'}
    $expanded=Thesaurus-Expand $Sample 'bodyThesaurusSuggestions'
    for($i=0;$i -lt $expected.Count;$i++) {
        $name='bodyThesaurusGroup'+$i;$control=$expanded.state.inline_thesaurus.controls.$name
        if($control.text -cne $expected[$i].definition -or $control.has_submenu -ne ($expected[$i].suggestions.Count -gt 0)){throw 'A real thesaurus group has an invented label or incorrect submenu ownership.'}
        $null=Thesaurus-Item $expanded $name -Disabled:($expected[$i].suggestions.Count -eq 0)
    }
    return $expanded
}

function Thesaurus-Content($Sample,$Events,$Before,[int]$Active=0,[int[]]$Selected=@(0)) {
    Grid-Content $Sample $Events $Active $Selected
    $expected=ConvertFrom-Json ($Before.state.ass|ConvertTo-Json -Depth 24) -AsHashtable;$expected.events=@($Events)
    if((Config-Diff $expected (ConvertFrom-Json ($Sample.state.ass|ConvertTo-Json -Depth 24) -AsHashtable)).Count){throw 'Thesaurus edit changed unrelated complete ASS metadata, IDs, styles or attachments.'}
    if($Sample.state.inline_thesaurus.document_source_id -cne $Before.state.inline_thesaurus.document_source_id -or $Sample.state.grid.instance -cne $Before.state.grid.instance){throw 'Thesaurus edit replaced the active document or editor owner.'}
}

function Thesaurus-Apply($Sample,[int]$Group,[int]$Suggestion,[string]$ExpectedBody,$Events,[int]$Active=0,[int[]]$Selected=@(0)) {
    $m=$Sample.state.inline_thesaurus.menu;$replacement=$script:thesaurusOracle.groups[$m.language][$m.word][$Group].suggestions[$Suggestion]
    if($m.source_text.Remove($m.start_utf16,$m.end_utf16-$m.start_utf16).Insert($m.start_utf16,$replacement) -cne $ExpectedBody){throw 'Literal complete replacement oracle does not change exactly the intended token.'}
    $expanded=Thesaurus-Groups $Sample;$expanded=Thesaurus-Expand $expanded ('bodyThesaurusGroup'+$Group)
    $name='bodyThesaurusSuggestion'+$Group+'_'+$Suggestion
    if($expanded.state.inline_thesaurus.controls.$name.text -cne $replacement){throw 'Rendered suggestion changed original dictionary data.'}
    Entry-CaptureImage ('inline-thesaurus-candidate-'+$expanded.state.sequence) $expanded.tree -NativeWindow (Thesaurus-Item $expanded $name).window
    Entry-ClickTarget (Thesaurus-Item $expanded $name)
    $after=Grid-Wait 'thesaurus-replacement' {param($s) $s.grid.fields.body.text -ceq $ExpectedBody -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text}
    Thesaurus-Content $after $Events $Sample $Active $Selected
    Visual-Bookmark $after $ExpectedBody $m.start_utf16 ($m.start_utf16+$replacement.Length)
    foreach($field in 'start','end','actor','effect','style'){if($after.state.grid.fields.$field.text -cne $Sample.state.grid.fields.$field.text){throw ('Thesaurus replacement changed a pending editor field: '+$field)}}
    if($after.state.document.draft -ne $Sample.state.document.draft -or $after.state.document.committed_revision -le $Sample.state.document.committed_revision){throw 'Thesaurus replacement lost the timing draft or did not create a text transaction.'}
    return $after
}

function Thesaurus-Status($Sample,[string]$Caption) {
    if($Sample.state.inline_thesaurus.menu.groups.Count -or $Sample.state.inline_thesaurus.controls.bodyThesaurusStatus.text -cne $Caption){throw 'Thesaurus empty/unavailable/disabled state has the wrong status or invented suggestions.'}
    $null=Thesaurus-Item $Sample 'bodyThesaurusStatus' -Disabled
}

function Thesaurus-Language($Sample,[string]$Code) {
    $bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
    $spelling=$Sample.state.inline_spelling.language
    $menu=Thesaurus-Open $Sample 'qzxqzx' (Thesaurus-UniqueStart $Sample 'qzxqzx')
    $expanded=Thesaurus-Expand $menu 'bodyThesaurusLanguage'
    $index=[Array]::IndexOf(@($menu.state.inline_thesaurus.menu.languages),$Code)
    $name=if(!$Code){'bodyThesaurusDisable'}elseif($index -ge 0){'bodyThesaurusLanguage'+$index}else{throw 'Requested thesaurus fixture language is not an actual menu choice.'}
    Entry-ClickTarget (Thesaurus-Item $expanded $name)
    $closed=Grid-Wait 'thesaurus-language-retired' {param($s) !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text -and $s.inline_thesaurus.language -ceq $Code}
    $after=Thesaurus-WaitState $Code $(if($Code){'Ready'}else{'Unavailable'})
    Calltip-Preserve $after $menu -Caret
    if($after.state.inline_spelling.language -cne $spelling -or [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $bytes){throw 'Thesaurus language selection changed spelling language or prematurely flushed the shared profile.'}
    return $after
}

function Thesaurus-Seed {
    Calltip-Seed;$config=Calltip-Config
    $config.Tool.Thesaurus.Language='en_US';$config.Tool.'Spell Checker'.Language='en_US';$config.Subtitle.Highlight.Syntax=$true
    $config.Path.Dictionary='?user/inline-thesaurus-dictionaries'
    $config|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $dictionary=Join-Path $outputPath 'profile/user/inline-thesaurus-dictionaries'
    Copy-Item -LiteralPath (Join-Path $repo 'tests/smoke/fixtures/gacui/inline-thesaurus-dictionaries') -Destination $dictionary -Recurse
    foreach($name in 'en_US.aff','en_US.dic','en_GB.aff','en_GB.dic'){Copy-Item -LiteralPath (Join-Path $repo ('tests/smoke/fixtures/gacui/inline-spelling-dictionaries/'+$name)) -Destination (Join-Path $dictionary $name)}
    [ordered]@{context_menu_keys=@('Apps','Shift+F10');apps_input='native-window-message';apps_virtual_key=93;apps_messages=@(256,257);physical_keyboard=$false;mouse='RightClick';fixture='tests/smoke/fixtures/gacui/inline-thesaurus.ass.in';oracle='tests/smoke/fixtures/gacui/inline-thesaurus-oracle.json';dictionary='tests/smoke/fixtures/gacui/inline-thesaurus-dictionaries';global_input=$false;real_clipboard=$false;job_timeout_seconds=30;worker_timeout_seconds=300}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'inline-thesaurus-input-contract.json') -Encoding utf8NoBOM
    return $config
}

function Entry-Scenario {
    $script:calltipSizes=@{};$script:thesaurusInteraction=0;$script:thesaurusAppsSequence=0;$seed=Thesaurus-Seed
    $script:thesaurusOracle=ConvertFrom-Json ([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/inline-thesaurus-oracle.json'))) -AsHashtable -Depth 30
    $fixture=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/inline-thesaurus.ass.in'))
    $script:gridStyles=@($fixture -split '\r?\n'|Where-Object {$_ -cmatch '^Style:'});$script:gridInfo=@('ScriptType: v4.00+','Title: Inline thesaurus and dictionaries Ω','PlayResX: 320','PlayResY: 180')
    $events=@($thesaurusOracle.events);$originalEvents=@($events);$body=$thesaurusOracle.bodies.original
    $script:gridInput=Join-Path $outputPath 'inline-thesaurus-input.ass';[IO.File]::WriteAllText($gridInput,$fixture);$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$gridInput)
    $null=Entry-Start 'thesaurus' -ReadyTitle 'AegisubGac | inline-thesaurus-input.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $initial=Grid-WaitDocumentBinding 'thesaurus-initial' $gridInput 3;$initial=Thesaurus-WaitState 'en_US' 'Ready'
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0)
    if($initial.state.document.modified -or $initial.state.document.can_undo -or !$initial.state.inline_spelling.available){throw 'Initial real dictionary state created history or lost the shared Hunspell fixture.'}
    foreach($target in $thesaurusOracle.targets.Values){$word=Thesaurus-Word $initial $target.word $target.start_utf16;if($word.start_byte -ne $target.start_byte -or $word.length_byte -ne $target.length_byte -or $word.end_utf16 -ne $target.end_utf16){throw 'Literal repeated-word byte/bookmark oracle differs.'}}
    Entry-TypeTarget (Grid-Field $initial 'end') '0:00:03.87'
    $draft=Grid-Wait 'thesaurus-timing-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.87'}
    $menu=Thesaurus-Open $draft 'orbit' $thesaurusOracle.targets.second_orbit.start_utf16 'Mouse';$beforeBookmark=$menu.state.document.bookmark
    $body=$thesaurusOracle.bodies.parenthetical;Grid-EditEvent $events 0 9 $body
    $replaced=Thesaurus-Apply $menu 0 0 $body $events;$textEvents=@($events)
    Entry-Key 'Ctrl+F9';$timed=Grid-Wait 'thesaurus-explicit-timing' {param($s) !$s.document.draft};Grid-EditEvent $events 0 2 '0:00:03.87';Thesaurus-Content $timed $events $replaced
    Entry-ClickTarget (Grid-Field $timed 'actor')
    $undoTiming=Spelling-History $timed 'thesaurus-undo-timing' 'Ctrl+Z' $textEvents 12 27 $true $true $true
    $undoText=Spelling-History $undoTiming 'thesaurus-undo-text' 'Ctrl+Z' $originalEvents $beforeBookmark.selection_start $beforeBookmark.selection_end $false $false $true
    $redoText=Spelling-History $undoText 'thesaurus-redo-text' 'Ctrl+Y' $textEvents 12 27 $true $true $true
    $at=Spelling-History $redoText 'thesaurus-redo-timing' 'Ctrl+Y' $events 12 27 $true $true $false
    Entry-Evidence $inlineThesaurusCases[0] $at.tree

    Grid-Focus $at 1;Entry-Key 'Shift+Up'
    $multi=Grid-Wait 'thesaurus-multirow-selection' {param($s) $s.document.active_row -eq 0 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
    Grid-Content $multi $events 0 @(0,1)
    $menu=Thesaurus-Open $multi 'orbit' $thesaurusOracle.targets.first_orbit.start_utf16 'Apps';$singleBookmark=$menu.state.document.bookmark
    $singleEvents=@($events);Grid-EditEvent $singleEvents 0 9 $thesaurusOracle.bodies.single_word
    $single=Thesaurus-Apply $menu 1 0 $thesaurusOracle.bodies.single_word $singleEvents -Active 0 -Selected @(0,1)
    $restored=Spelling-History $single 'thesaurus-single-word-multirow-undo' 'Ctrl+Z' $events $singleBookmark.selection_start $singleBookmark.selection_end $true $true $true -Active 0 -Selected @(0,1)
    [ordered]@{before_sequence=$menu.state.sequence;replacement_sequence=$single.state.sequence;undo_sequence=$restored.state.sequence;active_row=0;selected_rows=@(0,1);before_events=@($events);replaced_events=@($singleEvents);other_selected_event=$events[1];replacement='circle';source_id=$single.state.inline_thesaurus.document_source_id;row_ids=$single.state.ass.row_ids}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'inline-thesaurus-multirow-singleword.json') -Encoding utf8NoBOM
    Grid-Focus $restored 0;$at=Grid-Wait 'thesaurus-single-row-after-multirow' {param($s) $s.document.active_row -eq 0 -and ($s.document.selected_rows -join ',') -ceq '0'};Grid-Content $at $events 0 @(0)
    $menu=Thesaurus-Open $at 'orbit' $thesaurusOracle.targets.first_orbit.start_utf16 'Apps'
    $body=$thesaurusOracle.bodies.phrase;Grid-EditEvent $events 0 9 $body;$at=Thesaurus-Apply $menu 0 1 $body $events
    $menu=Thesaurus-Open $at 'café' (Thesaurus-UniqueStart $at 'café') 'Shift+F10'
    $body=$thesaurusOracle.bodies.unicode;Grid-EditEvent $events 0 9 $body;$at=Thesaurus-Apply $menu 0 1 $body $events
    $menu=Thesaurus-Open $at 'qzxqzx' (Thesaurus-UniqueStart $at 'qzxqzx');Thesaurus-Status $menu 'No thesaurus suggestions';$at=Thesaurus-Cancel $menu
    $disabled=Thesaurus-Language $at ''; $menu=Thesaurus-Open $disabled 'café' (Thesaurus-UniqueStart $disabled 'café');Thesaurus-Status $menu 'Thesaurus is disabled';$disabled=Thesaurus-Cancel $menu
    $british=Thesaurus-Language $disabled 'en_GB';$menu=Thesaurus-Open $british 'café' (Thesaurus-UniqueStart $british 'café');$expanded=Thesaurus-Groups $menu;$british=Thesaurus-Cancel $expanded
    $at=Thesaurus-Language $british 'en_US'
    $start=Thesaurus-UniqueStart $at 'qzxqzx';$menu=Thesaurus-Open $at 'qzxqzx' $start
    $menuNative=Entry-NativeWindow $menu (Spelling-MenuWindow $menu)
    $null=Entry-Request 'IO' $menu.state.window_id '!Type:x';$suppressedInputRequest=[long]$script:sequence
    $blocked=Grid-Observe 'thesaurus-open-menu-blocks-body-character'
    Thesaurus-PreserveOpenMenu $blocked $menu $menuNative
    Entry-ClickTarget (Grid-Field $blocked 'body')
    $retired=Grid-Wait 'thesaurus-body-click-retires-menu' {param($s) $s.grid.fields.body.focused -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text}
    Calltip-Preserve $retired $blocked -Caret
    if($retired.state.document.revision -lt $blocked.state.document.revision -or $retired.state.inline_thesaurus.document_source_id -cne $blocked.state.inline_thesaurus.document_source_id -or
       $retired.state.inline_thesaurus.menu.source_id -cne '0' -or $retired.state.inline_thesaurus.menu.word -or $retired.state.inline_thesaurus.menu.interaction -ne 0){throw 'Real body re-entry did not retire the old target while preserving its document/history owner.'}
    $beforeTyping=Calltip-Caret $retired ($start+1);$typingBookmark=$beforeTyping.state.document.bookmark
    if($beforeTyping.state.inline_thesaurus.menu.visible -or $beforeTyping.state.inline_thesaurus.menu.source_text){throw 'Body editing resumed before the old menu intent was retired.'}
    $null=Entry-Request 'IO' $beforeTyping.state.window_id '!Type:x';$acceptedInputRequest=[long]$script:sequence
    $changedBody=$body.Insert($start+1,'x');$changedEvents=@($events);Grid-EditEvent $changedEvents 0 9 $changedBody
    $typed=Grid-Wait 'thesaurus-body-edit-after-menu-retirement' {param($s) $s.grid.fields.body.text -ceq $changedBody -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text}
    Thesaurus-Content $typed $changedEvents $beforeTyping;Visual-Bookmark $typed $changedBody ($start+2) ($start+2)
    foreach($field in 'start','end','actor','effect','style'){if($typed.state.grid.fields.$field.text -cne $beforeTyping.state.grid.fields.$field.text){throw ('Body edit after menu retirement changed an unrelated field: '+$field)}}
    if($typed.state.document.committed_revision -le $beforeTyping.state.document.committed_revision -or $typed.state.document.draft -ne $beforeTyping.state.document.draft -or !$typed.state.document.can_undo -or $typed.state.document.can_redo){throw 'Accepted body input did not create its own text transaction after menu retirement.'}
    $at=Spelling-History $typed 'thesaurus-undo-body-edit-after-menu-retirement' 'Ctrl+Z' $events $typingBookmark.selection_start $typingBookmark.selection_end $true $true $true
    [ordered]@{suppressed_input_request=$suppressedInputRequest;post_character_controls_request=$suppressedInputRequest+1;barrier_scope='same-main-queue-synchronous-character-only';before_menu_sequence=$menu.state.sequence;blocked_character_sequence=$blocked.state.sequence;retirement_trigger='real-body-mouse-down';retired_menu_sequence=$retired.state.sequence;before_typing_sequence=$beforeTyping.state.sequence;accepted_input_request=$acceptedInputRequest;edited_sequence=$typed.state.sequence;undo_sequence=$at.state.sequence;old_menu=$menu.state.inline_thesaurus.menu;menu_hwnd=$menuNative.hwnd;native_owner=$menuNative.window.Owner;before_typing_bookmark=$typingBookmark;text_edit_while_popup_open=$false}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'inline-thesaurus-menu-character-and-body-reentry.json') -Encoding utf8NoBOM
    $menu=Thesaurus-Open $at 'café' (Thesaurus-UniqueStart $at 'café');Grid-Focus $menu 1
    $row=Grid-Wait 'thesaurus-row-retires-menu' {param($s) $s.document.active_row -eq 1 -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text};Grid-Content $row $events 1 @(1)
    Grid-Focus $row 0;$at=Grid-Wait 'thesaurus-return-row' {param($s) $s.document.active_row -eq 0};Grid-Content $at $events 0 @(0)
    $menu=Thesaurus-Open $at 'café' (Thesaurus-UniqueStart $at 'café');Entry-ClickTarget (Grid-Field $menu 'actor')
    $at=Grid-Wait 'thesaurus-focus-retires-menu' {param($s) $s.grid.fields.actor.focused -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text};Calltip-Preserve $at $menu -Caret
    Entry-Evidence $inlineThesaurusCases[1] $at.tree -Image

    if($InlineThesaurusIntegration) {
        $at=Calltip-Caret $at ($body.IndexOf('120')+1);$at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos')) -Image
        foreach($visible in $false,$true){Entry-Key 'Ctrl+F1';$toggle=Grid-Wait ('thesaurus-toolbar-'+$visible) {param($s) $s.grid.integrated.toolbar_visible -eq $visible -and $s.grid.integrated.toolbar_option -eq $visible};Calltip-Preserve $toggle $at;$at=Calltip-Wait $toggle '\pos(X,Y)' 5 6 ($body.IndexOf('pos'))}
        $menu=Spelling-Open $at 'speling' -Keyboard
        if('spelling' -cnotin $menu.state.inline_spelling.menu.suggestions){throw 'Combined session lost the real Hunspell spelling correction.'}
        $bookmark=$menu.state.document.bookmark;$prior=@($events);Entry-ClickTarget (Spelling-MenuItem $menu 'spelling')
        $body=$thesaurusOracle.bodies.integrated;Grid-EditEvent $events 0 9 $body;$spellStart=$body.IndexOf('spelling')
        $spelled=Grid-Wait 'thesaurus-combined-spelling' {param($s) $s.grid.fields.body.text -ceq $body -and !$s.inline_spelling.menu.visible -and !$s.inline_spelling.menu.source_text -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text};Thesaurus-Content $spelled $events $menu;Visual-Bookmark $spelled $body $spellStart ($spellStart+8)
        $undone=Spelling-History $spelled 'thesaurus-combined-undo' 'Ctrl+Z' $prior $bookmark.selection_start $bookmark.selection_end $true $true $true
        $at=Spelling-History $undone 'thesaurus-combined-redo' 'Ctrl+Y' $events $spellStart ($spellStart+8) $true $true $false
        if($at.state.inline_thesaurus.language -cne 'en_US' -or $at.state.inline_spelling.language -cne 'en_US'){throw 'Combined spelling transaction changed independent thesaurus language.'}
        Entry-Evidence $inlineThesaurusIntegratedCase $at.tree -Image
    }

    $savedPath=Join-Path $outputPath 'inline-thesaurus-saved Ω😀.ass';Entry-Picker $savedPath -SaveAs
    $saved=Grid-Wait 'thesaurus-save' {param($s) !$s.document.modified -and !$s.document.draft -and $s.document.path -ceq $savedPath -and (Thesaurus-CurrentProjection $s)};Grid-Content $saved $events 0 @(0)
    $savedBytes=Grid-File $savedPath $events 'inline-thesaurus-first-save'
    $menu=Thesaurus-Open $saved 'café' (Thesaurus-UniqueStart $saved 'café');$menuNative=Entry-NativeWindow $menu (Spelling-MenuWindow $menu)
    Entry-Key 'Ctrl+S';$blockedSaveRequest=[long]$script:sequence
    $blockedSave=Grid-Observe 'thesaurus-open-menu-blocks-save-shortcut';Thesaurus-PreserveOpenMenu $blockedSave $menu $menuNative
    if((Grid-File $savedPath $events 'inline-thesaurus-blocked-save-shortcut') -cne $savedBytes){throw 'Blocked Save shortcut changed the existing exact disk checkpoint.'}
    Entry-Click 'File'
    $fileMenu=Grid-Wait 'thesaurus-file-menu-retires-word-menu' {param($s) !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text}
    Calltip-Preserve $fileMenu $blockedSave -Caret
    if($fileMenu.state.inline_thesaurus.document_source_id -cne $blockedSave.state.inline_thesaurus.document_source_id -or $fileMenu.state.inline_thesaurus.menu.source_id -cne '0' -or
       $fileMenu.state.inline_thesaurus.menu.word -or $fileMenu.state.inline_thesaurus.menu.interaction -ne 0){throw 'File-menu interaction did not retire the previous word target at its owner.'}
    $null=Entry-Wait {param($tree) @(foreach($popup in $tree.Popups){Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -ceq 'Save Subtitles' -and $_.node.element -cmatch '^Label:'}}).Count -eq 1}
    $fileMenu=Grid-Observe 'thesaurus-file-save-target';Calltip-Preserve $fileMenu $blockedSave -Caret
    $saveItem=Spelling-MenuItem $fileMenu 'Save Subtitles' -AnyPopup;$saveNative=Entry-NativeWindow $fileMenu $saveItem.window
    if($saveNative.window.Owner -ne $fileMenu.state.hwnd){throw 'File Save item is not in the current main window owned menu.'}
    Entry-ClickTarget $saveItem;$saveRequest=[long]$script:sequence
    $saved=Grid-Wait 'thesaurus-save-after-file-menu-retirement' {param($s) !$s.document.modified -and !$s.document.draft -and $s.document.path -ceq $savedPath -and
        $s.document.revision -gt $fileMenu.state.document.revision -and !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text -and
        (Thesaurus-CurrentProjection $s)}
    $null=Entry-Wait {param($tree) !@($tree.Popups|Where-Object windowId -CEQ $saveItem.window.windowId).Count}
    $saved=Grid-Observe 'thesaurus-saved-checkpoint-with-retired-menus';$null=Spelling-State $saved;Thesaurus-Content $saved $events $fileMenu
    $beforeSaveDocument=ConvertFrom-Json ($fileMenu.state.document|ConvertTo-Json -Depth 12) -AsHashtable
    $afterSaveDocument=ConvertFrom-Json ($saved.state.document|ConvertTo-Json -Depth 12) -AsHashtable
    $beforeSaveDocument.Remove('revision');$afterSaveDocument.Remove('revision')
    if($saved.state.document.revision -le $fileMenu.state.document.revision -or (Config-Diff $beforeSaveDocument $afterSaveDocument).Count){throw 'Save-only completion changed the exact bookmark/history checkpoint beyond its general revision.'}
    if((Grid-File $savedPath $events 'inline-thesaurus-save-checkpoint') -cne $savedBytes){throw 'Save-only revision changed the exact saved ASS checkpoint.'}
    [ordered]@{blocked_shortcut_request=$blockedSaveRequest;post_key_controls_request=$blockedSaveRequest+1;barrier_scope='same-main-queue-synchronous-key-only';open_menu_sequence=$menu.state.sequence;blocked_shortcut_sequence=$blockedSave.state.sequence;retirement_trigger='real-file-menu-mouse-down';file_menu_sequence=$fileMenu.state.sequence;save_item_request=$saveRequest;save_item_window=$saveItem.window.windowId;save_item_hwnd=$saveNative.hwnd;saved_sequence=$saved.state.sequence;before_save_revision=$fileMenu.state.document.revision;saved_revision=$saved.state.document.revision;projection_revision=$saved.state.inline_spelling.revision;source_id=$saved.state.inline_thesaurus.document_source_id;save_while_word_popup_open=$false}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'inline-thesaurus-menu-key-and-file-save.json') -Encoding utf8NoBOM
    $otherPath=Join-Path $outputPath 'inline-thesaurus-other.ass';$otherEvents=@($events);Grid-EditEvent $otherEvents 0 9 'good qzxqzx'
    $header=(@($fixture -split '\r?\n'|Where-Object {$_ -cnotmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd();[IO.File]::WriteAllText($otherPath,$header+"`n"+($otherEvents -join "`n"))
    $menu=Thesaurus-Open $saved 'café' (Thesaurus-UniqueStart $saved 'café');Entry-Click 'File'
    $dismissed=Grid-Wait 'thesaurus-file-retires-menu' {param($s) !$s.inline_thesaurus.menu.visible -and !$s.inline_thesaurus.menu.source_text};Calltip-Preserve $dismissed $menu -Caret
    Entry-Key 'Esc';$null=Entry-Wait {param($tree) !$tree.Popups.Count};Entry-Picker $otherPath
    $other=Grid-WaitDocumentBinding 'thesaurus-rebound' $otherPath 3;Grid-Content $other $otherEvents 0 @(0)
    if($other.state.inline_thesaurus.document_source_id -ceq $menu.state.inline_thesaurus.document_source_id -or $other.state.inline_thesaurus.menu.source_text){throw 'Document rebind retained the old thesaurus target owner.'}
    Entry-Picker $savedPath;$saved=Grid-WaitDocumentBinding 'thesaurus-return-saved' $savedPath 3;Grid-Content $saved $events 0 @(0)
    $menu=Thesaurus-Open $saved 'qzxqzx' (Thesaurus-UniqueStart $saved 'qzxqzx');Thesaurus-Stop
    $persisted=Calltip-Config;if((Config-Diff $seed $persisted).Count){throw 'First normal close changed complete profile configuration unexpectedly.'}

    $script:gridIdentity=$null;$script:thesaurusInteraction=0;$arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath)
    $null=Entry-Start 'thesaurus-restart' -ReadyTitle 'AegisubGac | inline-thesaurus-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $reopened=Grid-WaitDocumentBinding 'thesaurus-reopened' $savedPath 3;$reopened=Thesaurus-WaitState 'en_US' 'Ready';Grid-Content $reopened $events 0 @(0)
    $script:gridIdentity=@{instance=$reopened.state.grid.instance;hwnd=$reopened.state.hwnd;window=$reopened.state.window_id}
    if($reopened.state.document.modified -or $reopened.state.document.can_undo -or $reopened.state.document.can_redo -or $reopened.state.document.draft -or (Config-Diff $persisted (Calltip-Config)).Count){throw 'Same-profile restart restored stale history or changed persisted options.'}
    $reopened=Thesaurus-Language $reopened 'en_GB';$menu=Thesaurus-Open $reopened 'café' (Thesaurus-UniqueStart $reopened 'café') 'Apps';$beforeBookmark=$menu.state.document.bookmark;$prior=@($events)
    $body=if($InlineThesaurusIntegration){$thesaurusOracle.bodies.integrated_restarted}else{$thesaurusOracle.bodies.restarted};Grid-EditEvent $events 0 9 $body
    $edited=Thesaurus-Apply $menu 0 0 $body $events;$selectionStart=$menu.state.inline_thesaurus.menu.start_utf16
    $undone=Spelling-History $edited 'thesaurus-restart-undo-checkpoint' 'Ctrl+Z' $prior $beforeBookmark.selection_start $beforeBookmark.selection_end $false $false $true
    $reopened=Spelling-History $undone 'thesaurus-restart-redo' 'Ctrl+Y' $events $selectionStart ($selectionStart+11) $true $true $false
    $beforeRestartSave=$reopened;Entry-Key 'Ctrl+S'
    $reopened=Grid-Wait 'thesaurus-restart-save' {param($s) !$s.document.modified -and $s.document.revision -gt $beforeRestartSave.state.document.revision -and (Thesaurus-CurrentProjection $s)};Grid-Content $reopened $events 0 @(0)
    $savedBytes=Grid-File $savedPath $events 'inline-thesaurus-restart-save'
    $menu=Thesaurus-Open $reopened 'qzxqzx' (Thesaurus-UniqueStart $reopened 'qzxqzx');Thesaurus-Stop
    $expected=ConvertFrom-Json ($seed|ConvertTo-Json -Depth 100) -AsHashtable -Depth 100;$expected.Tool.Thesaurus.Language='en_GB';$persisted=Calltip-Config
    if((Config-Diff $expected $persisted).Count){throw 'Normal close did not persist only the independent thesaurus language selection.'}
    Entry-Evidence $inlineThesaurusCases[2] $reopened.tree

    if($session){throw 'Dictionary fixture move requires the second process to have fully stopped.'}
    $configPath=Join-Path $outputPath 'profile/user/config.json';$configBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath))
    $dictionary=[IO.Path]::GetFullPath((Join-Path $outputPath 'profile/user/inline-thesaurus-dictionaries'))
    $source=[IO.Path]::GetFullPath((Join-Path $dictionary 'th_en_GB.dat'));$destination=[IO.Path]::GetFullPath((Join-Path $dictionary 'th_en_GB.dat.unavailable'))
    foreach($path in $source,$destination){if(!$path.StartsWith($dictionary+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Dictionary fixture move escaped its current profile directory.'}}
    if(!(Test-Path -LiteralPath $source -PathType Leaf) -or (Test-Path -LiteralPath $destination)){throw 'Dictionary fixture source or preserved destination is not in the required state.'}
    Move-Item -LiteralPath $source -Destination $destination
    $movePreservedConfig=[Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -ceq $configBytes
    [ordered]@{from='profile/user/inline-thesaurus-dictionaries/th_en_GB.dat';to='profile/user/inline-thesaurus-dictionaries/th_en_GB.dat.unavailable';config_bytes_unchanged=$movePreservedConfig;process_stopped=$true;path_hot_reload=$false}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'inline-thesaurus-dictionary-unavailable.json') -Encoding utf8NoBOM
    if(!$movePreservedConfig){throw 'Missing-dictionary setup changed the persisted profile.'}
    $script:gridIdentity=$null;$script:thesaurusInteraction=0
    $null=Entry-Start 'thesaurus-unavailable' -ReadyTitle 'AegisubGac | inline-thesaurus-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $unavailable=Grid-WaitDocumentBinding 'thesaurus-unavailable' $savedPath 3;$unavailable=Thesaurus-WaitState 'en_GB' 'Unavailable';Grid-Content $unavailable $events 0 @(0)
    $script:gridIdentity=@{instance=$unavailable.state.grid.instance;hwnd=$unavailable.state.hwnd;window=$unavailable.state.window_id}
    $menu=Thesaurus-Open $unavailable 'qzxqzx' (Thesaurus-UniqueStart $unavailable 'qzxqzx');Thesaurus-Status $menu 'The selected thesaurus dictionary is unavailable.';$unavailable=Thesaurus-Cancel $menu
    $fresh=Thesaurus-Language $unavailable 'en_US';Grid-Content $fresh $events 0 @(0)
    if($fresh.state.document.modified -or $fresh.state.document.can_undo -or $fresh.state.document.can_redo -or $fresh.state.document.draft -or $fresh.state.inline_spelling.language -cne 'en_US' -or !$fresh.state.inline_spelling.available){throw 'Recovering thesaurus readiness changed document history or the independent real spelling service.'}
    $menu=Thesaurus-Open $fresh 'qzxqzx' (Thesaurus-UniqueStart $fresh 'qzxqzx');Thesaurus-Stop;$expected.Tool.Thesaurus.Language='en_US'
    $unexpected=Config-Diff $expected (Calltip-Config)
    $sourceUnchanged=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -ceq $gridInputBytes;$savedUnchanged=(Grid-File $savedPath $events 'inline-thesaurus-final') -ceq $savedBytes
    [ordered]@{reseeded=$false;raw_config_changes=0;dictionary_moves=1;dictionary_move_preserved_config=$movePreservedConfig;source_unchanged=$sourceUnchanged;saved_unchanged=$savedUnchanged;normal_persistence_verified=$true;unexpected_config_changes=@($unexpected);launches=$result.launches}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'inline-thesaurus-lifetimes.json') -Encoding utf8NoBOM
    if($unexpected.Count -or !$sourceUnchanged -or !$savedUnchanged){throw 'Final normal lifecycle changed the complete saved ASS, original source or persisted configuration.'}
    Entry-Evidence $inlineThesaurusCases[3] $fresh.tree
}
