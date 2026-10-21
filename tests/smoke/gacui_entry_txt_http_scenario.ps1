function Txt-Event([string]$Actor,[string]$Body,[switch]$Comment) {
    return $(if($Comment){'Comment'}else{'Dialogue'})+': 0,0:00:00.00,0:00:00.00,Default,'+$Actor+',0,0,0,,'+$Body
}
function Txt-Fixture {
    $path=Join-Path $outputPath 'plain 日本語 Ω.txt'
    $lines=@('Alice= café Ω😀','continued 日本語','!! retained comment','','  literal=leading space','Bob= العربية','!!','continued Русский','Carol: 한국어','# alternate comment','Thai= ไทย',"`tindented עברית")
    [IO.File]::WriteAllText($path,($lines -join "`r`n"),[Text.UTF8Encoding]::new($false))
    $primary=@((Txt-Event 'Alice' 'café Ω😀'),(Txt-Event 'Alice' 'continued 日本語'),(Txt-Event '' 'retained comment' -Comment),(Txt-Event '' '' -Comment),
        (Txt-Event 'Alice' 'literal=leading space'),(Txt-Event 'Bob' 'العربية'),(Txt-Event '' '' -Comment),(Txt-Event 'Bob' 'continued Русский'),
        (Txt-Event 'Bob' 'Carol: 한국어'),(Txt-Event 'Bob' '# alternate comment'),(Txt-Event 'Thai' 'ไทย'),(Txt-Event 'Thai' 'indented עברית'))
    $alternate=@((Txt-Event '' 'Alice= café Ω😀'),(Txt-Event '' 'continued 日本語'),(Txt-Event '' '!! retained comment'),
        (Txt-Event '' 'literal=leading space'),(Txt-Event '' 'Bob= العربية'),(Txt-Event '' '!!'),(Txt-Event '' 'continued Русский'),
        (Txt-Event 'Carol' '한국어'),(Txt-Event '' 'alternate comment' -Comment),(Txt-Event 'Carol' 'Thai= ไทย'),(Txt-Event 'Carol' 'indented עברית'))
    return [pscustomobject]@{path=$path;primary=$primary;alternate=$alternate;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path))}
}
function Txt-Source($Fixture) {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Fixture.path)) -cne $Fixture.bytes){throw 'TXT import/conversion modified the original source bytes.'}
}
function Txt-Config([string]$Actor,[string]$Comment,[bool]$Blank) {
    $options=(Entry-Config).Tool.Import.Text
    Folding-RequireField $options 'Actor Separator' ([string]);Folding-RequireField $options 'Comment Starter' ([string]);Folding-RequireField $options 'Include Blank' ([bool])
    if($options.'Actor Separator' -cne $Actor -or $options.'Comment Starter' -cne $Comment -or $options.'Include Blank' -ne $Blank){throw 'Only accepted TXT import settings may persist in the shared profile.'}
}
function Txt-Dialog([string]$Actor,[string]$Comment,[string]$Id) {
    $tree=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -ceq 'Text import options').Count -eq 1}
    $window=Entry-Window $tree 'Text import options';$main=Entry-Window $tree
    $mainHandle=$session.ValidateEntryWindow($main.windowId)
    $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
    $dialogs=@($native|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Text import options' -and $_.Enabled -and $_.Owner -eq $mainHandle})
    $owners=@($native|Where-Object {$_.Handle -eq $mainHandle -and !$_.Enabled})
    if($dialogs.Count -ne 1 -or $owners.Count -ne 1){throw 'TXT options must be the enabled actual owned Gac modal over the disabled same main window.'}
    $dialogHandle=$session.ValidateOwnedWindow($dialogs[0].Handle)
    $actorTarget=Entry-FormReadback 'Actor separator:' $Actor -Title 'Text import options'
    $commentTarget=Entry-FormReadback 'Comment starter:' $Comment -Title 'Text import options'
    $check=Entry-Caption $window 'Include blank lines';$buttons=@($check.ancestors|Where-Object control -ceq 'CheckBox')
    if($buttons.Count -ne 1){throw 'TXT include-blank label is not in one actual CheckBox.'}
    $targets=@(
        @{name='actorSeparator';target=$actorTarget},@{name='commentStarter';target=$commentTarget},@{name='includeBlank';target=$check},
        @{name='accept';target=(Entry-Caption $window 'OK')},@{name='cancel';target=(Entry-Caption $window 'Cancel')})
    $nativeClient=$session.OwnedClientBounds($dialogHandle);$dpi=$session.OwnedWindowDpi($dialogHandle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$nativeClient.Right*96/$dpi);y2=[long][Math]::Truncate([long]$nativeClient.Bottom*96/$dpi)}
    $checks=@()
    foreach($entry in $targets) {
        $target=$entry.target
        if($target -isnot [pscustomobject] -or $null -eq $target.node -or $null -eq $target.node.bounds -or $null -eq $target.window -or !$target.window.windowId) {
            throw ('TXT modal target '+$entry.name+' lacks its actual Controls node, bounds or owned window identity.')
        }
        $clips=@(@{source='Controls window';bounds=$window.bounds},@{source='native client';bounds=$nativeBounds})
        for($i=0;$i -lt $target.ancestors.Count;$i++) {
            $ancestor=$target.ancestors[$i]
            $clips+=@{source=('ancestor '+$i+' '+$ancestor.control);bounds=$ancestor.bounds}
        }
        foreach($clip in $clips) {
            $checks+=@{target=$entry.name;target_bounds=$target.node.bounds;clip=$clip.source;clip_bounds=$clip.bounds;contained=(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip.bounds}))}
        }
    }
    $tree=Entry-Tree
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-dialog.json')) -Encoding utf8NoBOM
    [ordered]@{process_id=$session.Process.Id;controls_sequence=$sequence;window_id=$window.windowId;main_window_id=$main.windowId;dialog=$dialogs[0];owner=$owners[0];native_client_physical=$nativeClient;dpi=$dpi;native_client_logical=$nativeBounds;controls_bounds=$window.bounds;checks=$checks}|
        ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-geometry.json')) -Encoding utf8NoBOM
    Entry-CaptureImage ($Id+'-modal') $tree -Title 'Text import options'
    $failed=@($checks|Where-Object {!$_.contained})
    if($failed.Count) {
        $first=$failed[0]
        throw ('TXT modal target '+$first.target+' '+($first.target_bounds|ConvertTo-Json -Compress)+' is clipped by '+$first.clip+' '+($first.clip_bounds|ConvertTo-Json -Compress)+'.')
    }
    return [pscustomobject]@{tree=$tree;window=$window;actor=$actorTarget;comment=$commentTarget;blank=$check}
}
function Txt-Settings($Dialog,[string]$Actor,[string]$Comment,[switch]$ToggleBlank) {
    Entry-TypeTarget $Dialog.actor $Actor;Entry-TypeTarget $Dialog.comment $Comment
    if($ToggleBlank){Entry-ClickTarget $Dialog.blank}
    $null=Entry-FormReadback 'Actor separator:' $Actor -Title 'Text import options';$null=Entry-FormReadback 'Comment starter:' $Comment -Title 'Text import options'
}
function Txt-Content($Sample,[string]$Path,[string[]]$Events,[switch]$Adopted) {
    Ttxt-Ass $Sample.state.ass $Events
    $mode=if([IO.Path]::GetExtension($Path) -ieq '.txt'){1}else{0}
    if($Sample.state.document.path -cne $Path -or $Sample.state.grid.time_mode -ne $mode -or $Sample.state.grid.total_source_rows -ne $Events.Count -or
        $Sample.state.grid.total_rows -ne $Events.Count -or $Sample.state.grid.folding.groups.Count -ne 0 -or $Sample.state.ass.row_ids.Count -ne $Events.Count -or
        @($Sample.state.ass.row_ids|Sort-Object -Unique).Count -ne $Events.Count -or !(Grid-EditorBinding $Sample).ready){throw 'TXT source/conversion path, Exact mode, full row identities or actual editor binding differs.'}
    if($mode -eq 1 -and ($Sample.state.grid.fields.start.text -cne '0:00:00.000' -or $Sample.state.grid.fields.end.text -cne '0:00:00.000')){throw 'Untimed TXT must expose exact zero millisecond fields.'}
    if($Adopted -and ($Sample.state.document.modified -or $Sample.state.document.draft -or $Sample.state.document.can_undo -or $Sample.state.document.can_redo -or
        $Sample.state.document.active_row -ne 0 -or ($Sample.state.document.selected_rows -join ',') -cne '0' -or $Sample.state.grid.anchor_row -ne 0 -or
        $Sample.state.grid.selection_navigation.can_back -or $Sample.state.grid.selection_navigation.can_forward -or $null -ne $Sample.state.grid.selection_navigation.anchor)){throw 'TXT adoption retained old owner editing state.'}
}
function Txt-Startup([string]$Phase,$Fixture,[string[]]$Order) {
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$Fixture.path)
    $result.startup_inputs+=@{phase=$Phase;arguments=$arguments;expected_modals=2;operand=$Fixture.path}
    $native=Entry-Start $Phase -Arguments $arguments -ExpectTextImport
    $tree=Entry-Tree;$main=Entry-Window $tree
    if($session.ValidateEntryWindow($main.windowId) -ne $native.owner.Handle -or $session.MainWindow.ToInt64() -ne $native.owner.Handle){throw 'Startup TXT Controls did not bind the verified main window before resizing.'}
    $script:gridIdentity=$null
    $dialog=Txt-Dialog ':' '#' ($Phase+'-initial')
    $empty=Grid-Observe ($Phase+'-pending-empty')
    if($empty.state.process_id -ne $native.process_id -or $empty.state.hwnd -ne $native.owner.Handle -or $empty.state.document.path -cne '' -or
        $empty.state.ass.events.Count -ne 0 -or $empty.state.ass.row_ids.Count -ne 0 -or $empty.state.grid.total_source_rows -ne 0 -or
        $empty.state.document.modified -or $empty.state.document.draft -or $empty.state.document.can_undo -or $empty.state.document.can_redo){throw 'Startup TXT options adopted content before acceptance or changed its No document owner.'}
    $script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Folding-RequireField $empty.state.grid 'subtitle_recent' ([array])
    $entries=@($empty.state.grid.subtitle_recent)
    if($entries.Count -ne $Order.Count -or ($entries.path -join "`n") -cne ($Order -join "`n")){throw 'Pending startup TXT options changed the complete MRU order or paths.'}
    for($i=0;$i -lt $entries.Count;$i++) {
        foreach($field in 'exists','enabled'){Folding-RequireField $entries[$i] $field ([bool])}
        if(!$entries[$i].exists -or $entries[$i].enabled -or $entries[$i].command -cne ('recent/subtitle/'+$i)){throw 'Pending startup TXT options must retain exact existing indexed MRU routes, all disabled by the owned modal.'}
    }
    $mru=Get-Content (Join-Path $outputPath 'profile/user/mru.json') -Raw|ConvertFrom-Json
    Folding-RequireField $mru 'Subtitle' ([array])
    if($mru.Subtitle.Count -ne $Order.Count -or ($mru.Subtitle -join "`n") -cne ($Order -join "`n")){throw 'Pending startup TXT options changed the complete persisted MRU.'}
    return $dialog
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.startup_inputs=@();$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Limits=@{MRU=10};Audio=@{Auto=@{Commit=$false}};Subtitle=@{'Default Resolution'=@{Auto=$false;Width=640;Height=480};Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};Tool=@{Import=@{Text=@{'Actor Separator'='|';'Comment Starter'='//';'Include Blank'=$true}}};'Subtitle Format'=@{TXT=@{'Default Style Catalog'=''}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $fixture=Txt-Fixture;$baseFixture=Recent-Fixture (Join-Path $outputPath 'TXT previous owner.ass') 'TXT previous';$saved=Join-Path $outputPath 'TXT converted.ass';$startupSaved=Join-Path $outputPath 'TXT startup saved.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;original_task_attempt_budget=3;additional_authorized_attempts=3;task_attempt_budget=6;initial_settings=@{actor_separator='|';comment_starter='//';include_blank=$true};persisted_settings=@{actor_separator=':';comment_starter='#';include_blank=$false};primary_events=$fixture.primary;alternate_events=$fixture.alternate;actor_separator_scope='single-byte; inherited multi-character erase defect excluded';save_destination='ASS'}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'txt-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'txt-first';$session.Resize(1920,1000)
    $empty=Grid-Wait 'txt-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Entry-Picker $baseFixture.path;$result.commands+='subtitle/open';$order=@($baseFixture.path);$initial=Recent-WaitAdopt 'txt-owner' $baseFixture.path $order -Clean;Recent-Content $initial $baseFixture -Clean
    $null=Structural-Select $initial @(1,2);Selection-Menu 'grid/selection/anchor'
    $body='TXT retained owner café Ω😀';Entry-TypeTarget (Grid-Field (Grid-Wait 'txt-owner-pinned') 'body') $body;$dirty=Grid-Wait 'txt-owner-edited' {param($s) $s.document.modified}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'txt-owner-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Grid-Wait 'txt-owner-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    Entry-Picker $fixture.path;Recent-Decision $pending 7 'txt-open-cancel-discard' -NextPrompt
    $configBefore=Visual-ConfigBytes
    $dialog=Txt-Dialog '|' '//' 'txt-open-cancel';Txt-Settings $dialog '=' '!!' -ToggleBlank;Txt-Config '|' '//' $true
    Entry-Click 'Cancel' 'Text import options';$kept=Recent-WaitAdopt 'txt-open-cancel-retained' $baseFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $body 0 5;Recent-Store $kept $order -Disk;Txt-Config '|' '//' $true
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled TXT options changed the complete profile configuration snapshot.'}
    Entry-Evidence 'EntryTxtOptionsCancelRetainsFullDirtyOwnerAndUnacceptedConfiguration' $kept.tree -Image
    Entry-Picker $fixture.path;Recent-Decision $kept 7 'txt-open-accept-discard' -NextPrompt;$dialog=Txt-Dialog '|' '//' 'txt-open-accept';Txt-Settings $dialog '=' '!!';Entry-Click 'OK' 'Text import options'
    $order=@($fixture.path,$baseFixture.path);$imported=Recent-WaitAdopt 'txt-open-adopted' $fixture.path $order -Clean;Txt-Content $imported $fixture.path $fixture.primary -Adopted;Recent-Store $imported $order -Disk;Txt-Source $fixture
    Entry-Evidence 'EntryTxtAcceptedActorCarryCommentsBlankUnicodeAndExactOracle' $imported.tree -Image
    Entry-TypeTarget (Grid-Field $imported 'body') 'Converted TXT café Ω😀';$pending=Grid-Wait 'txt-conversion-edited' {param($s) $s.document.modified}
    $result.commands+='subtitle/save';Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'txt-save-cancel' -Cancel
    $kept=Recent-WaitAdopt 'txt-save-retained' $fixture.path $order;Recent-Preserve $kept $pending;Recent-Store $kept $order -Disk;Txt-Source $fixture
    if(Test-Path -LiteralPath $saved){throw 'Cancelled TXT conversion created the ASS destination.'}
    Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'txt-save-accept';$order=@($saved,$fixture.path,$baseFixture.path)
    $converted=Recent-WaitAdopt 'txt-converted' $saved $order -Clean;$convertedEvents=@($fixture.primary);$convertedEvents[0]=Txt-Event 'Alice' 'Converted TXT café Ω😀'
    Txt-Content $converted $saved $convertedEvents;Ttxt-Disk $saved $convertedEvents 'txt-converted';Recent-Store $converted $order -Disk;Txt-Source $fixture
    Entry-Evidence 'EntryTxtSaveRequiresCancellableAssConversionAndFullDiskOracle' $converted.tree -Image
    $configBefore=Visual-ConfigBytes
    $null=Recent-Popup $order 1;$dialog=Txt-Dialog '=' '!!' 'txt-recent-cancel';Txt-Settings $dialog ':' '#' -ToggleBlank;Entry-Click 'Cancel' 'Text import options'
    $kept=Recent-WaitAdopt 'txt-recent-retained' $saved $order;Recent-Preserve $kept $converted;Recent-Store $kept $order -Disk;Txt-Config '|' '//' $true
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled Recent TXT options changed the complete profile configuration snapshot.'}
    Entry-Evidence 'EntryTxtActualRecentRepromptsAndCancelPreservesOwnerAndSettings' $kept.tree -Image
    $null=Recent-Popup $order 1;$dialog=Txt-Dialog '=' '!!' 'txt-recent-accept';Txt-Settings $dialog ':' '#' -ToggleBlank;Entry-Click 'OK' 'Text import options'
    $order=@($fixture.path,$saved,$baseFixture.path);$alternate=Recent-WaitAdopt 'txt-recent-alternate' $fixture.path $order -Clean;Txt-Content $alternate $fixture.path $fixture.alternate -Adopted;Recent-Store $alternate $order -Disk;Txt-Source $fixture
    Entry-Evidence 'EntryTxtRecentAcceptedSettingsChangeIndependentParseAndPersist' $alternate.tree -Image
    Entry-Stop;Txt-Config ':' '#' $false;$script:gridIdentity=$null
    $configBefore=Visual-ConfigBytes
    $dialog=Txt-Startup 'txt-startup-cancel' $fixture $order;Txt-Settings $dialog '=' '!!' -ToggleBlank;Entry-Click 'Cancel' 'Text import options'
    $empty=Recent-WaitAdopt 'txt-startup-cancelled' '' $order -Clean
    if($empty.state.ass.events.Count -or $empty.state.ass.row_ids.Count -or $empty.state.grid.total_source_rows){throw 'Startup TXT cancellation left imported content.'}
    Txt-Config ':' '#' $false;Recent-Store $empty $order -Disk
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled startup TXT options changed the complete profile configuration snapshot.'}
    $session.Resize(1920,1000)
    Entry-Picker $saved;$order=@($saved,$fixture.path,$baseFixture.path);$recovered=Recent-WaitAdopt 'txt-startup-recovered' $saved $order -Clean;Txt-Content $recovered $saved $convertedEvents -Adopted;Recent-Store $recovered $order -Disk
    Entry-Evidence 'EntryTxtRestartStartupCancelRetainsEmptyOwnerMruAndRecoversAss' $recovered.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $dialog=Txt-Startup 'txt-startup-accept' $fixture $order;Entry-Click 'OK' 'Text import options'
    $order=@($fixture.path,$saved,$baseFixture.path);$startup=Recent-WaitAdopt 'txt-startup-adopted' $fixture.path $order -Clean;Txt-Content $startup $fixture.path $fixture.alternate -Adopted;Txt-Config ':' '#' $false;Recent-Store $startup $order -Disk;$session.Resize(1920,1000)
    $null=Entry-Wait {param($tree) $bounds=$tree.MainWindow.bounds;($bounds.x2-$bounds.x1) -eq 1920 -and ($bounds.y2-$bounds.y1) -eq 1000}
    $startup=Grid-Wait 'txt-startup-resized';$bounds=$startup.tree.MainWindow.bounds
    if(($bounds.x2-$bounds.x1) -ne 1920 -or ($bounds.y2-$bounds.y1) -ne 1000){throw 'Startup TXT resized observation does not describe the exact native allocation used for evidence and input.'}
    Txt-Content $startup $fixture.path $fixture.alternate -Adopted;Recent-Store $startup $order -Disk
    Entry-Evidence 'EntryTxtRestartStartupAcceptUsesPersistedSettingsAndCompleteOracle' $startup.tree -Image
    Entry-TypeTarget (Grid-Field $startup 'body') 'Startup TXT saved Ω😀';$null=Grid-Wait 'txt-startup-edited' {param($s) $s.document.modified}
    Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $startupSaved 'txt-startup-save';$order=@($startupSaved,$fixture.path,$saved,$baseFixture.path)
    $final=Recent-WaitAdopt 'txt-startup-final' $startupSaved $order -Clean;$finalEvents=@($fixture.alternate);$finalEvents[0]=Txt-Event '' 'Startup TXT saved Ω😀'
    Txt-Content $final $startupSaved $finalEvents;Ttxt-Disk $startupSaved $finalEvents 'txt-startup-final';Recent-Store $final $order -Disk;Txt-Source $fixture;Txt-Config ':' '#' $false
    Entry-Evidence 'EntryTxtStartupEditConversionSaveAndThreeNormalProcessesCompose' $final.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 2){throw 'TXT requires one complete normal two-request native prompt client across the scene.'}
    Entry-Stop
}
