. (Join-Path $PSScriptRoot 'gacui_entry_native_window.ps1')
. (Join-Path $PSScriptRoot 'gacui_config_assertions.ps1')
$script:languageCases=@(
    'EntryLanguageAvailableCatalogsAndConfiguredSelectionUseExistingModal',
    'EntryLanguageCancelPreservesCompleteDraftDocumentHistoryAndConfigBytes',
    'EntryLanguageAcceptDefersGettextSdkAndNumericLocaleUntilRestart',
    'EntryLanguageChineseRestartUsesSameProfileAndPersistsOnlyLanguage',
    'EntryLanguageEnglishRestartAndThreeNormalExitsPreserveFullConfiguration')
function Assert-LanguageReport($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-language-selection' -or $Report.status -cne 'passed' -or
       $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or $Report.assertions -isnot [array] -or
       ($Report.assertions -join "`n") -cne ($script:languageCases -join "`n") -or
       $Report.failures -isnot [array] -or $Report.failures.Count -or $Report.launches.Count -ne 3 -or
       ($Report.launches.phase -join ',') -cne 'language-english,language-chinese,language-english-restored' -or
       @($Report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -ge 300000) {throw 'Language report lacks exact cases and three distinct same-profile normal lifetimes.'}
    foreach($launch in $Report.launches) {if($launch.process_id -isnot [long] -or $launch.process_id -le 0 -or $launch.exit_code -isnot [long] -or $launch.exit_code -ne 0){throw 'Language launch lacks a typed successful normal-exit receipt.'}}
    foreach($phase in 'language-english','language-chinese','language-english-restored') {
        $comparison=Get-Content -LiteralPath (Join-Path $Directory ($phase+'-config-comparison.json')) -Raw|ConvertFrom-Json
        if($comparison.semantic_changes -isnot [array] -or $comparison.semantic_changes.Count -or $comparison.serializer_changes -isnot [array]){throw 'Language persisted configuration comparison is missing or has unexpected semantic differences.'}
    }
}
function Language-Config {return ConvertFrom-Json -InputObject ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))) -AsHashtable -Depth 100 -NoEnumerate}
function Language-ConfigBytes {return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))}
function Language-Compare([string]$Phase,[string]$Expected) {
    $script:languageExpected.App.Language=$Expected
    $actual=Language-Config
    $raw=Config-Diff $script:languageExpected $actual
    $normalized=ConvertFrom-Json -InputObject (ConvertTo-Json -InputObject $actual -Depth 100) -AsHashtable -Depth 100
    Format-DefaultSeedColors $normalized
    $semantic=Config-Diff $script:languageExpected $normalized
    [ordered]@{expected_language=$Expected;raw_changes=$raw;semantic_changes=$semantic;serializer_changes=@($raw|Where-Object {$semantic.path -cnotcontains $_.path})}|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Phase+'-config-comparison.json')) -Encoding utf8NoBOM
    Copy-Item -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Destination (Join-Path $outputPath ($Phase+'-config.json'))
    if($semantic.Count){throw 'Language selection changed complete typed configuration beyond App/Language.'}
}
function Language-Locale($Sample,[string]$Configured,[string]$Active) {
    $expectedSdk=if($Active -ceq 'zh_CN'){'zh-CN'}else{'en-US'}
    $expectedCancel=if($Active -ceq 'zh_CN'){'取消'}else{'Cancel'}
    $state=$Sample.state.language
    if(!$state -or $state.configured -cne $Configured -or $state.sdk_locale -cne $expectedSdk -or $state.gettext_cancel -cne $expectedCancel -or $state.numeric_locale -cne 'C') {throw 'Configured language, actual gettext, SDK locale or numeric locale differs from its independent literal oracle.'}
}
function Language-Preserve($After,$Before) {
    Grid-PreserveEditor $After $Before
    foreach($field in 'body','start','end','actor','effect') {
        if($After.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text){throw ('Language dialog changed exact uncommitted field '+$field)}
    }
    if($After.state.grid.instance -cne $Before.state.grid.instance -or ($After.state.ass.row_ids -join ',') -cne ($Before.state.ass.row_ids -join ',')){throw 'Language selection rebuilt the document or editor owner.'}
}
function Language-Deadline {
    if($watch.ElapsedMilliseconds -ge $workerTimeout*1000){throw [TimeoutException]::new('Language workflow exceeded its original whole-run deadline.')}
}
function Language-Stop {
    Language-Deadline
    $window=Entry-Window (Entry-Tree);$session.CloseEntryWindow($window.windowId)
    Language-Deadline
    $remaining=[Math]::Min(5000,$workerTimeout*1000-$watch.ElapsedMilliseconds)
    if($remaining -le 0){throw [TimeoutException]::new('Language exit has no remaining whole-run budget.')}
    $exit=$session.WaitForExit($remaining)
    $result.launches+=[ordered]@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0){throw 'Language lifecycle did not exit normally.'}
    $session.Dispose();$script:session=$null;$script:base=$null
    Language-Deadline
}
function Language-Owner($Sample,$Native,[switch]$Modal) {
    $main=@($Native.inventory|Where-Object {$_.Handle -eq $Sample.state.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible})
    if($main.Count -ne 1 -or $main[0].Enabled -eq $Modal.IsPresent -or !$Native.window.Enabled){throw 'Language native owner has the wrong modal enabled state.'}
    if($Modal){if($Native.window.Owner -ne $main[0].Handle -or $Native.window.Class -cne 'VczhWindow'){throw 'Language modal does not belong to its actual native main owner.'};return}
    $current=$Native.window;$visited=@{}
    while($current.Handle -ne $main[0].Handle) {
        if($visited.ContainsKey([string]$current.Handle) -or $visited.Count -ge $Native.inventory.Count){throw 'Language popup owner chain contains a cycle.'}
        $visited[[string]$current.Handle]=$true
        $parents=@($Native.inventory|Where-Object {$_.Handle -eq $current.Owner -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
        if($parents.Count -ne 1){throw 'Language popup does not reach its visible enabled native main owner.'}
        $current=$parents[0]
    }
}
function Language-Target($Sample,[string]$Title,[string]$Caption,$Window=$null,[switch]$Action,[switch]$List,[switch]$Pending,[long]$ControlsSequence=$sequence,$Native=$null) {
    $tree=$Sample.tree;$window=if($Window){$Window}else{Entry-Window $tree $Title}
    $hits=@(Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq $Caption})
    if($hits.Count -gt 1){throw 'Language target caption is duplicated in its actual window.'}
    if(!$hits.Count){if($Pending){return $null};throw 'Language target caption is missing from its actual window.'}
    $hit=$hits[0];$targets=@($hit.node);$owner=$null
    if($Action -or $List) {
        $controls=if($List){@('TextList')}else{@('Button','MenuItemButton','MenuBarButton')}
        $owners=@($hit.ancestors|Where-Object {$_.control -cin $controls})
        if($owners.Count -ne 1){throw 'Language target has no unique actual control owner.'}
        $owner=$owners[0];$targets+=$owner
    }
    if(!$Native){$Native=Entry-NativeWindow $Sample $window}
    if($Native.mapping.window_id -cne $window.windowId -or !$Native.window.Enabled){throw 'Language target lost its actual enabled native window.'}
    $handle=$Native.hwnd;$client=$Native.client;$dpi=$Native.dpi
    if($dpi -le 0 -or $client.Left -ne 0 -or $client.Top -ne 0){throw 'Language action has invalid native client coordinates or DPI.'}
    if($client.Right -le 0 -or $client.Bottom -le 0){if($Pending){return $null};throw 'Language action has no positive native client.'}
    foreach($target in $targets) {
        $ancestors=@($hit.ancestors)
        if($owner -and [object]::ReferenceEquals($target,$owner)) {
            $ancestors=@();foreach($parent in $hit.ancestors){if([object]::ReferenceEquals($parent,$target)){break};$ancestors+=$parent}
        }
        foreach($clip in @($window)+$ancestors){if(!(Entry-Visible $target $clip)){if($Pending){return $null};throw 'Language action is clipped by its actual window or an ancestor.'}}
        $b=$target.bounds
        if($b.x1 -lt 0 -or $b.y1 -lt 0 -or [long]$b.x2*$dpi -gt [long]$client.Right*96 -or [long]$b.y2*$dpi -gt [long]$client.Bottom*96){if($Pending){return $null};throw 'Language action is outside the same actual native client.'}
    }
    [ordered]@{caption=$Caption;window_id=$window.windowId;hwnd=$handle;process_id=$session.Process.Id;controls_sequence=$ControlsSequence;observation_sequence=$Sample.state.sequence;native_mapping=$Native.mapping;dpi=$dpi;native_client=$client;targets=@($targets|ForEach-Object bounds);ancestors=@($hit.ancestors|ForEach-Object bounds)}|ConvertTo-Json -Depth 8 -Compress|Add-Content (Join-Path $outputPath 'language-targets.jsonl') -Encoding utf8NoBOM
    return $hit
}
function Language-Ready([string]$SelectedCode='') {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    $notice=if($script:languageActive -ceq 'zh_CN'){'请选择语言。更改将在下次启动 Aegisub 时生效。'}else{'Please choose a language. The change will take effect the next time you start Aegisub.'}
    $accept=if($script:languageActive -ceq 'zh_CN'){'确定'}else{'OK'}
    $cancel=if($script:languageActive -ceq 'zh_CN'){'取消'}else{'Cancel'}
    do {
        Check-Process
        $sample=Grid-Observe 'language-dialog-readiness';$controlsSequence=$sequence
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        $tree=$sample.tree;$dialog=$sample.state.language.dialog
        if($dialog.open -isnot [bool] -or $sample.state.language.command_enabled -isnot [bool]){throw 'Language observer lost its typed modal state.'}
        $windows=@($tree.SubWindows|Where-Object title -CEQ $script:languageTitle)
        if($windows.Count -gt 1){throw 'Language modal title is duplicated.'}
        if(!$windows.Count -or !$dialog.open) {
            if($script:languageIdentity){throw 'The bound language modal disappeared without input.'}
            Start-Sleep -Milliseconds 40;continue
        }
        $window=Entry-Window $tree $script:languageTitle;$native=Entry-NativeWindow $sample $window;$handle=$native.hwnd
        Language-Owner $sample $native -Modal
        if($dialog.window_id -cne $window.windowId -or $sample.state.language.command_enabled){throw 'Language command is not guarded by the same actual owned modal.'}
        if(!$script:languageIdentity){$script:languageIdentity=@{window=$window.windowId;hwnd=$handle;process=$session.Process.Id}}
        if($window.windowId -cne $script:languageIdentity.window -or $handle -ne $script:languageIdentity.hwnd -or $session.Process.Id -ne $script:languageIdentity.process){throw 'Language readiness replaced its original native window identity.'}
        if(($dialog.choices -join ',') -cne ($script:languageCatalogs -join ',') -or $dialog.selected -lt 0 -or $dialog.selected -ge $dialog.choices.Count){throw 'Language list differs from actual available catalogs or has no valid selection.'}
        $expected=if($SelectedCode){$SelectedCode}else{$sample.state.language.configured}
        $selected=$dialog.choices[$dialog.selected] -ceq $expected
        if(!$SelectedCode -and !$selected){throw 'Language dialog did not preselect its configured catalog.'}
        $noticeTarget=Language-Target $sample $script:languageTitle $notice -Pending -ControlsSequence $controlsSequence -Native $native
        $choiceTarget=Language-Target $sample $script:languageTitle $expected -List -Pending -ControlsSequence $controlsSequence -Native $native
        $acceptTarget=Language-Target $sample $script:languageTitle $accept -Action -Pending -ControlsSequence $controlsSequence -Native $native
        $cancelTarget=Language-Target $sample $script:languageTitle $cancel -Action -Pending -ControlsSequence $controlsSequence -Native $native
        $ready=$selected -and $null -ne $noticeTarget -and $null -ne $choiceTarget -and $null -ne $acceptTarget -and $null -ne $cancelTarget
        [ordered]@{controls_sequence=$controlsSequence;observation_sequence=$sample.state.sequence;window_id=$window.windowId;hwnd=$handle;process_id=$session.Process.Id;elapsed_ms=$deadline.ElapsedMilliseconds;notice_ready=($null -ne $noticeTarget);list_ready=($null -ne $choiceTarget);accept_ready=($null -ne $acceptTarget);cancel_ready=($null -ne $cancelTarget);selection_ready=$selected;ready=$ready}|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'language-readiness.jsonl') -Encoding utf8NoBOM
        Language-Deadline
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        if($ready){return $sample}
        Start-Sleep -Milliseconds 40
    } while($deadline.ElapsedMilliseconds -lt 5000)
    throw [TimeoutException]::new('Language dialog did not finish its original five-second geometry readiness deadline.')
}
function Language-Open([string]$Active,[switch]$Menu) {
    $script:languageTitle=if($Active -ceq 'zh_CN'){'语言'}else{'Language'}
    $script:languageActive=$Active;$script:languageIdentity=$null
    if($Menu) {
        $sample=Grid-Observe 'language-view-menu';$window=Entry-Window $sample.tree;$native=Entry-NativeWindow $sample $window;Language-Owner $sample $native
        Entry-ClickTarget (Language-Target $sample '' 'View' -Action -Native $native)
        $menuDeadline=[Diagnostics.Stopwatch]::StartNew();$menuIdentity=$null;$menuTarget=$null
        do {
            Check-Process;$sample=Grid-Observe 'language-menu-readiness';$tree=$sample.tree;$controlsSequence=$sequence
            $hits=@(foreach($popup in $tree.Popups){Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -ceq 'Language'}})
            if($hits.Count -gt 1){throw 'Language menu caption is duplicated across actual popups.'}
            if($hits.Count) {
                $popup=$hits[0].window;$native=Entry-NativeWindow $sample $popup;$handle=$native.hwnd;Language-Owner $sample $native
                if(!$menuIdentity){$menuIdentity=@{window=$popup.windowId;hwnd=$handle;process=$session.Process.Id}}
                if($popup.windowId -cne $menuIdentity.window -or $handle -ne $menuIdentity.hwnd -or $session.Process.Id -ne $menuIdentity.process){throw 'Language menu replaced its native popup identity while waiting for allocation.'}
                $menuTarget=Language-Target $sample '' 'Language' $popup -Action -Pending -ControlsSequence $controlsSequence -Native $native
            } elseif($menuIdentity){throw 'Language menu disappeared without input.'}
            Language-Deadline
            if($menuDeadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('Language menu did not finish its original five-second geometry readiness deadline.')}
            if($menuTarget){break}
            Start-Sleep -Milliseconds 40
        } while($menuDeadline.ElapsedMilliseconds -lt 5000)
        if(!$menuTarget){throw [TimeoutException]::new('Language menu did not finish its original five-second geometry readiness deadline.')}
        Entry-ClickTarget $menuTarget
    } else {Entry-Key 'Ctrl+Shift+L'}
    return Language-Ready
}
function Language-Select($Sample,[string]$Code) {
    $choices=@($Sample.state.language.dialog.choices);$index=[Array]::IndexOf($choices,$Code)
    if($index -lt 0 -or $choices.Count -gt 200){throw 'Language test requires its exact catalog within a bounded list.'}
    $fromEnd=$choices.Count-1-$index
    if($index -le $fromEnd){Entry-Key 'Home' $script:languageTitle;$steps=$index;$key='Down'}else{Entry-Key 'End' $script:languageTitle;$steps=$fromEnd;$key='Up'}
    for($i=0;$i -lt $steps;$i++){Entry-Key $key $script:languageTitle}
    return Language-Ready $Code
}
function Language-Answer([string]$Active,[bool]$Accept) {
    $caption=if($Active -ceq 'zh_CN'){if($Accept){'确定'}else{'取消'}}else{if($Accept){'OK'}else{'Cancel'}}
    $sample=Grid-Observe 'language-dialog-answer';$window=Entry-Window $sample.tree $script:languageTitle;$native=Entry-NativeWindow $sample $window
    Language-Owner $sample $native -Modal
    if($window.windowId -cne $script:languageIdentity.window -or $native.hwnd -ne $script:languageIdentity.hwnd -or $session.Process.Id -ne $script:languageIdentity.process){throw 'Language answer lost its bound modal identity.'}
    Entry-ClickTarget (Language-Target $sample $script:languageTitle $caption -Action -Native $native)
    $null=Entry-Wait {param($t) !@($t.SubWindows|Where-Object title -CEQ $script:languageTitle).Count}
    return Grid-Wait 'language-dialog-returned' {param($s) !$s.language.dialog.open -and $s.language.command_enabled}
}
function Language-InitializeCatalogs {
    $script:languageCatalogs=@(@('en_US')+@(Get-ChildItem -LiteralPath (Join-Path ([IO.Path]::GetDirectoryName($executablePath)) 'locale') -Directory|Where-Object {$_.Name -cmatch '^[A-Za-z0-9_@]+$' -and (Test-Path -LiteralPath (Join-Path $_.FullName 'LC_MESSAGES/aegisub.mo') -PathType Leaf)}|ForEach-Object Name)|Sort-Object -CaseSensitive -Unique)
    [Array]::Sort($script:languageCatalogs,[StringComparer]::Ordinal)
    if($script:languageCatalogs -cnotcontains 'zh_CN'){throw 'Language acceptance requires the staged Chinese catalog.'}
}
function Entry-Scenario {
    $build=[IO.DirectoryInfo]::new([IO.Path]::GetDirectoryName($executablePath));$platform=$null
    while($build -and !$platform){$candidate=Join-Path $build.FullName 'src/libresrc/default_config_platform.json';if(Test-Path -LiteralPath $candidate){$platform=$candidate}else{$build=$build.Parent}}
    if(!$platform){throw 'Language scenario needs the actual build platform defaults.'}
    $script:languageExpected=ConvertFrom-Json -InputObject ([IO.File]::ReadAllText((Join-Path $repo 'src/libresrc/default_config.json'))) -AsHashtable -Depth 100
    Merge-Config $script:languageExpected (ConvertFrom-Json -InputObject ([IO.File]::ReadAllText($platform)) -AsHashtable -Depth 100)
    Format-DefaultSeedColors $script:languageExpected
    $revision=[regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'build/git_version.h')),'(?m)^#define BUILD_GIT_VERSION_NUMBER ([0-9]+)\s*$')
    if($revision.Count -ne 1){throw 'Language seed requires the compiled version identity.'}
    $script:languageExpected.Version.'Last Version'=[long]$revision[0].Groups[1].Value
    $script:languageExpected.App.Language='en_US';$script:languageExpected.App.'First Start'=$false;$script:languageExpected.App.'GacUI Grid Colors Initialized'=$true
    $script:languageExpected.App.Auto.Save=$false;$script:languageExpected.App.Auto.Backup=$false;$script:languageExpected.App.Auto.'Save on Every Change'=$false
    $script:languageExpected.Discord.Enabled=$false
    $script:languageExpected.Colour.Subtitle.Background='rgb(23, 29, 37)'
    $script:languageExpected.App.'Hotkey Migrations'=@('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','visual_tool_shear','duplicate -> split'|ForEach-Object {@{string=$_}})
    ConvertTo-Json -InputObject $script:languageExpected -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/language":["Ctrl-Shift-L"],"edit/undo":["Ctrl-Z"],"gacui/edit/discard":["Alt-D"]}}')
    Language-InitializeCatalogs
    $document=Join-Path $outputPath 'language-selection.ass'
    Copy-Item -LiteralPath (Join-Path $repo 'tests/smoke/fixtures/gacui/preferences.ass.in') -Destination $document
    $sourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($document))
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$document)
    $null=Entry-Start 'language-english' -ReadyTitle 'AegisubGac | language-selection.ass' -Arguments $arguments -ExpectedAutomationModals 3
    $session.Resize(1450,1000)
    $initial=Grid-WaitDocumentBinding 'language-initial' $document 3;Language-Locale $initial 'en_US' 'en_US'
    $body=$initial.state.grid.fields.body.text
    Entry-ClickTarget (Grid-Field $initial 'body');Entry-Key 'Ctrl+End';$null=Entry-Request 'IO' $initial.state.window_id '!Type: language Ω😀'
    $edited=Grid-Wait 'language-edited' {param($s) $s.document.modified -and $s.document.can_undo}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:04.87'
    $draft=Grid-Wait 'language-draft' {param($s) $s.document.draft}
    $bytes=Language-ConfigBytes
    $dialog=Language-Open 'en_US' -Menu;Language-Preserve $dialog $draft
    $null=Language-Select $dialog 'zh_CN'
    Entry-CaptureImage 'language-dialog-english' (Entry-Tree) $script:languageTitle
    Entry-Evidence $script:languageCases[0] (Entry-Tree)
    $cancelled=Language-Answer 'en_US' $false;Language-Preserve $cancelled $draft;Language-Locale $cancelled 'en_US' 'en_US'
    if((Language-ConfigBytes) -cne $bytes){throw 'Language Cancel changed persisted configuration bytes.'}
    Entry-Evidence $script:languageCases[1] $cancelled.tree
    $dialog=Language-Open 'en_US';$null=Language-Select $dialog 'zh_CN'
    $accepted=Language-Answer 'en_US' $true;Language-Preserve $accepted $draft;Language-Locale $accepted 'zh_CN' 'en_US'
    if((Language-ConfigBytes) -cne $bytes){throw 'Language confirmation unexpectedly flushed configuration before normal exit.'}
    Entry-Evidence $script:languageCases[2] $accepted.tree
    Entry-Key 'Alt+D';$cleanTiming=Grid-Wait 'language-discard-timing' {param($s) !$s.document.draft}
    Entry-ClickTarget (Grid-Field $cleanTiming 'body');Entry-Key 'Ctrl+Z'
    $clean=Grid-Wait 'language-undo-body' {param($s) !$s.document.modified -and !$s.document.draft}
    if($clean.state.grid.fields.body.text -cne $body){throw 'Explicit post-test Undo did not restore source body.'}
    Language-Stop;Language-Compare 'language-english' 'zh_CN'
    $null=Entry-Start 'language-chinese' -AutomationTitle '自动化' -ReadyTitle 'AegisubGac | language-selection.ass' -Arguments $arguments -ExpectedAutomationModals 3
    $initial=Grid-WaitDocumentBinding 'language-chinese-initial' $document 3;Language-Locale $initial 'zh_CN' 'zh_CN'
    $bytes=Language-ConfigBytes;$dialog=Language-Open 'zh_CN';$null=Language-Select $dialog 'en_US'
    $accepted=Language-Answer 'zh_CN' $true;Language-Preserve $accepted $initial;Language-Locale $accepted 'en_US' 'zh_CN'
    if((Language-ConfigBytes) -cne $bytes){throw 'Chinese selection unexpectedly flushed configuration before normal exit.'}
    Entry-Evidence $script:languageCases[3] $accepted.tree -Image
    Language-Stop;Language-Compare 'language-chinese' 'en_US'
    $null=Entry-Start 'language-english-restored' -ReadyTitle 'AegisubGac | language-selection.ass' -Arguments $arguments -ExpectedAutomationModals 3
    $final=Grid-WaitDocumentBinding 'language-english-restored' $document 3;Language-Locale $final 'en_US' 'en_US'
    if(($final.state.ass.events -join "`n") -cne ($initial.state.ass.events -join "`n") -or ($final.state.ass.styles -join "`n") -cne ($initial.state.ass.styles -join "`n")){throw 'Same-profile language restart changed the complete subtitle content.'}
    Language-Stop;Language-Compare 'language-english-restored' 'en_US'
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($document)) -cne $sourceBytes){throw 'Language selection or restart rewrote the source subtitle.'}
    Entry-Evidence $script:languageCases[4] $final.tree
    Language-Deadline
}
