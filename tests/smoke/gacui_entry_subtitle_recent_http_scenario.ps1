$script:recentMenuSequence=0
function Recent-Store($Sample,[string[]]$Paths,[switch]$Disk) {
    Folding-RequireField $Sample.state.grid 'subtitle_recent' ([array])
    $entries=@($Sample.state.grid.subtitle_recent)
    if(($entries.path -join "`n") -cne ($Paths -join "`n")) {throw 'Subtitle MRU order, path identity or deduplication differs from the independent oracle.'}
    for($i=0;$i -lt $entries.Count;$i++) {
        foreach($field in 'exists','enabled') {Folding-RequireField $entries[$i] $field ([bool])}
        if(!$entries[$i].exists -or !$entries[$i].enabled -or $entries[$i].command -cne ('recent/subtitle/'+$i)) {throw 'Subtitle MRU lacks its exact enabled indexed route.'}
    }
    if($Disk) {
        $mru=Get-Content (Join-Path $outputPath 'profile/user/mru.json') -Raw|ConvertFrom-Json
        Folding-RequireField $mru 'Subtitle' ([array])
        if(($mru.Subtitle -join "`n") -cne ($Paths -join "`n")) {throw 'Persisted Subtitle MRU differs from live accepted order.'}
    }
}
function Recent-WaitAdopt([string]$Id,[string]$Path,[string[]]$Paths,[long]$AfterRevision=-1,[switch]$Clean) {
    return Grid-Wait $Id {
        param($s)
        if($s.document.path -cne $Path -or $s.document.loading -or $s.document.committed_revision -le $AfterRevision -or
            ($Clean -and ($s.document.modified -or $s.document.draft))) {return $false}
        Folding-RequireField $s.grid 'subtitle_recent' ([array])
        $entries=@($s.grid.subtitle_recent)
        if(($entries.path -join "`n") -cne ($Paths -join "`n")) {return $false}
        for($i=0;$i -lt $entries.Count;$i++) {
            foreach($field in 'exists','enabled') {Folding-RequireField $entries[$i] $field ([bool])}
            if(!$entries[$i].exists -or !$entries[$i].enabled -or $entries[$i].command -cne ('recent/subtitle/'+$i)) {return $false}
        }
        return $true
    }
}
function Recent-NoPicker {
    $windows=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible})
    if($windows.Count) {throw 'Picker-free recent input unexpectedly left a native picker or message prompt.'}
}
function Recent-Preserve($After,$Before) {
    Structural-NoMutation $After $Before
    foreach($field in 'body','start','end','actor','style') {
        if($After.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text) {throw ('Aborted subtitle replacement changed pending field '+$field)}
    }
    foreach($field in 'view_x','view_y','first_visible_row','anchor_row') {
        if($After.state.grid.$field -ne $Before.state.grid.$field) {throw 'Aborted replacement changed the grid allocation or range anchor.'}
    }
    if(($After.state.grid.selection_navigation|Select-Object can_back,can_forward,anchor|ConvertTo-Json -Depth 6 -Compress) -cne
       ($Before.state.grid.selection_navigation|Select-Object can_back,can_forward,anchor|ConvertTo-Json -Depth 6 -Compress)) {throw 'Aborted replacement changed independent navigation history or pin.'}
}
function Recent-NativeReady($State,$Tree,[string]$Caption,[string]$Field,[string]$Id) {
    $State.grid.selection_navigation.menu_native=$State.grid.$Field
    return Selection-MenuReady $State $Tree $Caption 'recent/subtitle/menu' $Id
}
function Recent-Popup([string[]]$Paths,[int]$Choose=-1) {
    $script:recentMenuSequence++;$id='subtitle-recent-menu-'+$recentMenuSequence
    Entry-ClickTarget (Folding-MenuTarget 'File' ($id+'-bar') -MenuBar)
    $null=Grid-Wait ($id+'-parent-ready') {param($s) Recent-NativeReady $s (Entry-Tree) 'Recent' 'subtitle_recent_parent_native' $id}
    $away=Folding-MenuTarget 'Open Subtitles...' ($id+'-transit')
    Entry-ClickTarget $away -Hover
    Entry-ClickTarget (Folding-MenuTarget 'Recent' ($id+'-parent')) -Hover
    $caption=if($Paths.Count){'1 '+[IO.Path]::GetFileName($Paths[0])}else{'Empty'}
    $sample=Grid-Wait ($id+'-submenu-ready') {param($s) Recent-NativeReady $s (Entry-Tree) $caption 'subtitle_recent_menu_native' $id}
    Recent-Store $sample $Paths
    $items=@($sample.state.grid.subtitle_recent_items|Sort-Object {$_.bounds.y1})
    if(!$Paths.Count) {
        if($items.Count -ne 1 -or $items[0].text -cne 'Empty' -or $items[0].enabled -isnot [bool] -or $items[0].enabled) {throw 'Empty subtitle Recent is not exactly one actual disabled native menu leaf.'}
    } else {
        $expected=@(for($i=0;$i -lt $Paths.Count;$i++){[string]($i+1)+' '+[IO.Path]::GetFileName($Paths[$i])})
        if(($items.text -join "`n") -cne ($expected -join "`n") -or @($items|Where-Object {$_.enabled -isnot [bool] -or !$_.enabled}).Count) {throw 'Actual subtitle Recent captions/order or enabled state differ from independent numbered basenames.'}
    }
    if($Choose -ge 0) {
        if($Choose -ge $Paths.Count) {throw 'Recent scenario selected an absent item.'}
        $caption=[string]($Choose+1)+' '+[IO.Path]::GetFileName($Paths[$Choose])
        $null=Grid-Wait ($id+'-leaf-ready') {param($s) Recent-NativeReady $s (Entry-Tree) $caption 'subtitle_recent_menu_native' $id}
        Entry-ClickTarget (Folding-MenuTarget $caption ($id+'-leaf'))
        $command='recent/subtitle/'+$Choose
        if($command -cnotin $result.commands) {$result.commands+=$command}
    } else {Entry-Key 'Esc';Entry-Key 'Esc'}
    return $sample
}
function Recent-Decision($Before,[int]$Choice,[string]$Id,[switch]$NextPrompt) {
    $message="Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    $null=Entry-NativePrompt -BeforeState $Before.state -Title 'Unsaved subtitle changes' -ExpectedMessage $message -Artifact $Id -Choices @(6,7,2) -Choice $Choice -FollowedByPrompt:$NextPrompt
}
function Recent-Error($Before,[string]$Id,[string]$Path='') {
    $proof=Entry-NativePrompt -BeforeState $Before.state -Title 'AegisubGac' -Artifact $Id
    if($Path -and $proof.message.IndexOf($Path,[StringComparison]::OrdinalIgnoreCase) -lt 0) {throw 'Missing-file error did not identify the attempted path.'}
}
function Recent-FinishSaveChooser([string]$Path,[string]$Id,[switch]$Cancel) {
    $deadline=[Diagnostics.Stopwatch]::StartNew();$shell=$null
    do {
        Check-Process
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $dialogs=@($tops|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled})
        if($dialogs.Count -eq 1) {
            $owners=@($tops|Where-Object {$_.Handle -eq $dialogs[0].Owner -and $_.Handle -eq $script:gridIdentity.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and !$_.Enabled})
            $children=@([AttachmentShellInput]::Children($dialogs[0].Handle))
            $edits=@($children|Where-Object {$_.Class -ceq 'Edit' -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
            $buttons=@($children|Where-Object {$_.Class -ceq 'Button' -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled -and $_.Id -eq $(if($Cancel){2}else{1})})
            if($owners.Count -eq 1 -and $edits.Count -eq 1 -and $buttons.Count -eq 1) {$shell=@{dialog=$dialogs[0];owner=$owners[0];edit=$edits[0];button=$buttons[0]};break}
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(!$shell){throw 'Save-then-Recent did not expose one owned native filename chooser.'}
    [AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle,$Path)
    $actual=[AttachmentShellInput]::ReadPath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle)
    if($actual -cne $Path){throw 'Save-then-Recent filename did not survive native readback.'}
    [ordered]@{process_id=$session.Process.Id;main_hwnd=$script:gridIdentity.hwnd;dialog=$shell.dialog;owner=$shell.owner;edit=$shell.edit;button=$shell.button;path=$Path;actual=$actual;cancel=$Cancel.IsPresent}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath ($Id+'-save-chooser.json')) -Encoding utf8NoBOM
    [AttachmentShellInput]::PostClick($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.button.Handle,$shell.button.Id)
    do {Check-Process;$tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle));if(!@($tops|Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.Visible}).Count){return};Start-Sleep -Milliseconds 40}while($deadline.Elapsed.TotalSeconds -lt 10)
    throw 'Save-then-Recent native chooser did not complete within its bounded operation deadline.'
}
function Recent-Fixture([string]$Path,[string]$Label) {
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in'))
    $raw=$raw.Replace('Structural editing 日本語 Ω','Recent '+$Label+' 日本語 Ω').Replace('First café 😀','First '+$Label+' café 😀')
    $lines=$raw -split '\r?\n';$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64){throw 'Subtitle Recent requires the complete sixty-four-row fixture.'}
    $null=New-Item -ItemType Directory -Force ([IO.Path]::GetDirectoryName($Path));[IO.File]::WriteAllText($Path,$raw)
    return [pscustomobject]@{path=$Path;events=$events;groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false));styles=@($lines|Where-Object {$_ -cmatch '^Style:'});info=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'});attachments=@("filename: structural-payload.bin`r`n!!!!`r`n");first='First '+$Label+' café 😀'}
}
function Recent-Content($Sample,$Fixture,[switch]$Clean) {
    $script:foldingStyles=$Fixture.styles;$script:foldingInfo=$Fixture.info;$script:foldingAttachments=$Fixture.attachments
    Folding-Content $Sample $Fixture.events $Fixture.groups @(0,3)
    if($Sample.state.document.path -cne $Fixture.path -or $Sample.state.grid.total_source_rows -ne 64 -or $Sample.state.grid.total_rows -ne 62 -or
       ($Sample.state.grid.folding.display_to_source -join ',') -cne ((Folding-Visible 64 $Fixture.groups) -join ',')){throw 'Recent input adopted an incorrect path or incomplete folded document.'}
    if($Clean -and ($Sample.state.document.modified -or $Sample.state.document.draft -or $Sample.state.document.can_undo -or $Sample.state.document.can_redo -or
        $Sample.state.document.active_row -ne 0 -or ($Sample.state.document.selected_rows -join ',') -cne '0' -or $Sample.state.grid.anchor_row -ne 0 -or
        $Sample.state.grid.selection_navigation.can_back -or $Sample.state.grid.selection_navigation.can_forward -or $null -ne $Sample.state.grid.selection_navigation.anchor)){throw 'Accepted replacement did not reset draft/history/selection/navigation through normal adoption.'}
}
function Recent-InvalidRoutes($Sample) {
    foreach($name in 'recent/subtitle/99','recent/subtitle/invalid','recent/subtitle/1tail','recent/subtitle/-1','recent/subtitle/184467440737095516160') {
        $s=$Sample.state.grid.subtitle_recent_commands.$name
        foreach($field in 'exists','enabled'){Folding-RequireField $s $field ([bool])}
        if($s.exists -or $s.enabled){throw ('Invalid dynamic subtitle MRU route was advertised: '+$name)}
    }
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Limits=@{MRU=10};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Hide Overrides Char'='◇😀';'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $keys=@{Default=@{'subtitle/new'=@('Ctrl-N');'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y');'recent/subtitle/0'=@('Ctrl-Shift-F7');'recent/subtitle/1'=@('Ctrl-Shift-F4');'recent/subtitle/invalid'=@('Ctrl-Shift-F6');'recent/subtitle/99'=@('Ctrl-Shift-F5');'grid/tags/simplify'=@('Ctrl-Shift-F8')}}
    $keys|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $a=Recent-Fixture (Join-Path $outputPath 'left 日本語/same Ω.ass') 'A'
    $b=Recent-Fixture (Join-Path $outputPath 'right café/same Ω.ass') 'B'
    $d=Recent-Fixture (Join-Path $outputPath 'deleted candidate.ass') 'D'
    $c=Join-Path $outputPath 'malformed candidate.srt'
    [IO.File]::WriteAllText($c,"1`r`n00:00:01,000 --> 00:00:03,000`r`nSRT café Ω`r`n`r`n2`r`n00:00:04,000 --> 00:00:06,000`r`nSRT 日本語 😀`r`n`r`n3`r`n00:00:07,000 --> 00:00:09,000`r`nSRT العربية`r`n")
    $saved=Join-Path $outputPath 'saved before replacement 日本語.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;task_attempt_budget=3;source_rows=64;duplicate_basename='same Ω.ass';paths=@($a.path,$b.path,$c,$d.path);save_before_replacement=$saved}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'subtitle-recent-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'recent-first';$session.Resize(1920,1000)
    $empty=Grid-Wait 'recent-no-document';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Recent-Store $empty @();Recent-InvalidRoutes $empty
    if($empty.state.grid.subtitle_recent_commands.'recent/subtitle/0'.exists){throw 'Empty Subtitle MRU advertised an indexed target.'}
    $emptyMenu=Recent-Popup @();Entry-Evidence 'EntrySubtitleRecentEmptyWithoutDocumentHasDisabledNativeLeaf' $emptyMenu.tree -Image
    $pickerOrder=@()
    foreach($fixture in @($a,$b)) {
        Entry-Picker $fixture.path
        $pickerOrder=@($fixture.path)+$pickerOrder
        $opened=Recent-WaitAdopt 'recent-picker-ass' $fixture.path $pickerOrder -Clean;Recent-Content $opened $fixture -Clean
    }
    $result.commands+='subtitle/open'
    Entry-Picker $c
    $srt=Recent-WaitAdopt 'recent-picker-srt' $c @($c,$b.path,$a.path) -Clean
    if((@($srt.state.ass.events|ForEach-Object {$_.Split(',',10)[9]}) -join "`n") -cne (@('SRT café Ω','SRT 日本語 😀','SRT العربية') -join "`n")){throw 'Ordinary SRT picker source did not adopt its complete independent text inventory.'}
    Entry-Picker $d.path
    $order=@($d.path,$c,$b.path,$a.path)
    $opened=Recent-WaitAdopt 'recent-picker-last' $d.path $order -Clean;Recent-Content $opened $d -Clean
    Recent-Store $opened $order -Disk;$menu=Recent-Popup $order
    Entry-Evidence 'EntrySubtitleRecentOrdinaryOpenPopulatesCompletePersistentNumberedMenu' $menu.tree -Image
    $null=Recent-Popup $order 3;$order=@($a.path,$d.path,$c,$b.path)
    $opened=Recent-WaitAdopt 'recent-duplicate-a' $a.path $order -Clean;Recent-Content $opened $a -Clean;Recent-NoPicker;Recent-Store $opened $order -Disk
    $null=Recent-Popup $order 3;$order=@($b.path,$a.path,$d.path,$c)
    $opened=Recent-WaitAdopt 'recent-duplicate-b' $b.path $order -Clean;Recent-Content $opened $b -Clean;Recent-NoPicker;Recent-Store $opened $order -Disk
    $repeatRevision=$opened.state.document.committed_revision
    $null=Recent-Popup $order 0;$opened=Recent-WaitAdopt 'recent-repeat-b' $b.path $order -AfterRevision $repeatRevision -Clean;Recent-Content $opened $b -Clean;Recent-Store $opened $order -Disk
    Entry-Evidence 'EntrySubtitleRecentDuplicateBasenamesResolveFullPathsAndPromoteWithoutDuplicates' $opened.tree -Image
    $selected=Structural-Select $opened @(1,2);Selection-Menu 'grid/selection/anchor'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'recent-pin') 'body') 'Owned recent draft café 😀'
    $dirty=Grid-Wait 'recent-committed-dirty' {param($s) $s.document.modified -and $s.document.can_undo}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50'
    $dirty=Grid-Wait 'recent-timing-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    Recent-InvalidRoutes $dirty
    foreach($key in 'Ctrl+Shift+F6','Ctrl+Shift+F5') {
        Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key $key
        $untouched=Grid-Wait 'recent-invalid-indexed-key';Recent-Preserve $untouched $dirty;Recent-Store $untouched $order -Disk;Recent-NoPicker
    }
    $null=Recent-Popup $order 1;Recent-Decision $dirty 2 'recent-dirty-cancel'
    $retained=Recent-WaitAdopt 'recent-after-dirty-cancel' $b.path $order;Recent-Preserve $retained $dirty;Recent-Store $retained $order -Disk;Recent-NoPicker
    Entry-Evidence 'EntrySubtitleRecentDirtyCancelAndInvalidIndexedKeysRetainCompleteOwnerState' $retained.tree -Image
    $result.commands+='subtitle/new'
    Entry-Key 'Ctrl+N';Recent-Decision $retained 7 'recent-new-discard'
    $new=Grid-Wait 'recent-new' {param($s) !$s.document.path -and $s.grid.total_source_rows -eq 1}
    Entry-TypeTarget (Grid-Field $new 'body') 'Saved pending owner Ω😀'
    $new=Grid-Wait 'recent-new-dirty' {param($s) $s.document.modified -and $s.document.can_undo}
    Entry-TypeTarget (Grid-Field $new 'end') '0:00:06.50';$new=Grid-Wait 'recent-new-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:06.50'}
    Entry-Key 'Ctrl+Shift+F4';Recent-Decision $new 6 'recent-save-picker-cancel-decision' -NextPrompt
    Recent-FinishSaveChooser $saved 'recent-save-picker-cancel' -Cancel
    $refused=Recent-WaitAdopt 'recent-save-picker-cancelled' '' $order;Recent-Preserve $refused $new;Recent-Store $refused $order -Disk
    Entry-Key 'Ctrl+Shift+F4';Recent-Decision $refused 6 'recent-save-picker-accept-decision' -NextPrompt
    Recent-FinishSaveChooser $saved 'recent-save-picker-accept'
    $order=@($a.path,$saved,$b.path,$d.path,$c)
    $opened=Recent-WaitAdopt 'recent-after-saveas-capture' $a.path $order -Clean;Recent-Content $opened $a -Clean;Recent-Store $opened $order -Disk;Recent-NoPicker
    $savedRows=@(Get-Content $saved|Where-Object {$_ -cmatch '^(Dialogue|Comment):'})
    if($savedRows.Count -ne 1 -or $savedRows[0].Split(',',10)[9] -cne 'Saved pending owner Ω😀' -or $savedRows[0].Split(',',10)[2] -cne '0:00:06.50'){throw 'Save-before-replacement did not persist the owned pending body/timing before adopting the captured recent target.'}
    Entry-Evidence 'EntrySubtitleRecentSaveAsReordersMruButKeepsCapturedReplacementTarget' $opened.tree -Image
    $selected=Structural-Select $opened @(1,2);Selection-Menu 'grid/selection/anchor'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'recent-failure-pin') 'body') 'Retained on missing input Ω😀'
    $retained=Grid-Wait 'recent-failure-dirty' {param($s) $s.document.modified}
    Entry-TypeTarget (Grid-Field $retained 'end') '0:00:07.50';$retained=Grid-Wait 'recent-failure-draft' {param($s) $s.document.draft}
    Remove-Item -LiteralPath $d.path
    $null=Recent-Popup $order 3;Recent-Decision $retained 7 'recent-missing-discard-decision' -NextPrompt;Recent-Error $retained 'recent-missing-error' $d.path
    $order=@($a.path,$saved,$b.path,$c)
    $failed=Recent-WaitAdopt 'recent-missing-retained' $a.path $order;Recent-Preserve $failed $retained;Recent-Store $failed $order -Disk;Recent-NoPicker
    Entry-Evidence 'EntrySubtitleRecentMissingCandidatePrunesOnlyAttemptedPathAndRetainsDraft' $failed.tree -Image
    [IO.File]::WriteAllText($c,"1`r`nnot a timestamp`r`nMalformed subtitle candidate`r`n")
    $null=Recent-Popup $order 3;Recent-Decision $failed 7 'recent-malformed-discard-decision' -NextPrompt;Recent-Error $failed 'recent-malformed-error'
    $malformed=Recent-WaitAdopt 'recent-malformed-retained' $a.path $order;Recent-Preserve $malformed $failed;Recent-Store $malformed $order -Disk;Recent-NoPicker
    Entry-Evidence 'EntrySubtitleRecentParseFailureKeepsCandidateAndCompletePreviousOwner' $malformed.tree -Image
    $reopenRevision=$malformed.state.document.committed_revision
    Entry-Key 'Ctrl+Shift+F7';Recent-Decision $malformed 7 'recent-final-discard'
    $clean=Recent-WaitAdopt 'recent-final-reopen' $a.path $order -AfterRevision $reopenRevision -Clean;Recent-Content $clean $a -Clean;Recent-Store $clean $order -Disk
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or $result.uia_client.exit_code -ne 0 -or
        !$result.uia_client.output_drained -or $result.uia_client.requests -ne 9) {throw 'Subtitle Recent prompt client lacks one complete sequential nine-request lifecycle and normal bounded exit.'}
    Entry-Stop;$script:gridIdentity=$null
    $null=Entry-Start 'recent-second';$session.Resize(1920,1000)
    $restart=Recent-WaitAdopt 'recent-restart-no-document' '' $order;$script:gridIdentity=@{instance=$restart.state.grid.instance;hwnd=$restart.state.hwnd;window=$restart.state.window_id};Recent-Store $restart $order -Disk
    $null=Recent-Popup $order
    Entry-Key 'Ctrl+Shift+F7';$reopened=Recent-WaitAdopt 'recent-restart-indexed-key' $a.path $order -Clean;Recent-Content $reopened $a -Clean;Recent-NoPicker
    $result.commands+='grid/tags/simplify'
    Entry-Key 'Ctrl+Shift+F8';$simplified=Grid-Wait 'recent-restart-tags' {param($s) $s.grid.override_mode -eq 1};Recent-Preserve $simplified $reopened
    $row=@($simplified.state.grid.rows|Where-Object index -eq 0);$labels=@($row[0].labels|Sort-Object {$_.bounds.x1})
    if($row.Count -ne 1 -or $labels.Count -ne 8 -or $labels[7].text -cne ('◇😀'+$a.first)){throw 'Recent replacement and GRID-03 did not compose at the actual native text label.'}
    Entry-TypeTarget (Grid-Field $simplified 'end') '0:00:04.75';$draft=Grid-Wait 'recent-restart-edit-draft' {param($s) $s.document.draft}
    Entry-ClickTarget (Grid-Field $draft 'end');Entry-Key 'Enter';$edited=Grid-Wait 'recent-restart-edited' {param($s) $s.document.modified -and !$s.document.draft}
    $events=@($a.events);Grid-EditEvent $events 0 2 '0:00:04.75';$a.events=$events
    $result.commands+='subtitle/save'
    Entry-Key 'Ctrl+S';$final=Recent-WaitAdopt 'recent-restart-saved' $a.path $order -Clean;Recent-Content $final $a;Recent-Store $final $order -Disk
    $script:foldingStyles=$a.styles;$script:foldingInfo=$a.info;$script:foldingAttachments=$a.attachments;$null=Folding-Disk $a.path $a.events $a.groups @(0,3) 'recent-final-saved'
    Entry-Evidence 'EntrySubtitleRecentSameProfileRestartIndexedHotkeyTagsAndSaveCompose' $final.tree -Image
    Entry-Stop
}
