if ($TranslationPreferences) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'translation-preferences-mode.txt'),'real translation Preferences runtime workflow')
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' -Destination (Join-Path $outputPath 'input.ass')
    $inputText=[IO.File]::ReadAllText((Join-Path $outputPath 'input.ass')).Replace('Beta 🌙','Beta 🌙\N第二行')
    [IO.File]::WriteAllText((Join-Path $outputPath 'input.ass'),$inputText)
    $translationHotkeyConfig=Get-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Raw | ConvertFrom-Json -AsHashtable
    $translationHotkeyConfig['Translation Assistant']=@{'tool/translation_assistant/next'=@('PageDown');'tool/translation_assistant/prev'=@('PageUp');'tool/translation_assistant/insert_original'=@('Insert');'tool/translation_assistant/commit'=@('Enter');'tool/translation_assistant/preview'=@('F8')}
    $translationHotkeyConfig | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
}
function TranslationPreferences-Hotkeys {
    $translationHotkeyConfig=Get-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Raw | ConvertFrom-Json -AsHashtable
    $localMap=$translationHotkeyConfig['Translation Assistant']
    foreach($pair in @(@('tool/translation_assistant/next','PageDown'),@('tool/translation_assistant/prev','PageUp'),@('tool/translation_assistant/insert_original','Insert'))) {
        if($null -eq $localMap -or !$localMap.ContainsKey($pair[0]) -or (@($localMap[$pair[0]]) -join ',') -cne $pair[1]) {throw 'Actual persisted translation navigation hotkeys differ from independent bundled default literals.'}
    }
}
function TranslationPreferences-Case([string] $Id,$State) {
    if($Id -cnotmatch '^TranslationPreferences[A-Za-z0-9]+$' -or $Id -cin $script:translationPreferenceCases) {throw 'Translation preference case IDs must be unique and report safe.'}
    $script:translationPreferenceCases += $Id
    Preferences-Evidence $Id $State
}
function TranslationPreferences-Owner($State) {
    return [ordered]@{snapshot=(Backup-Snapshot $State);committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times} | ConvertTo-Json -Depth 40 -Compress
}
function TranslationPreferences-Unchanged($State,[string] $Baseline) {
    if((TranslationPreferences-Owner $State) -cne $Baseline) {throw 'Translation Preferences changed complete owner source/events/styles/attachments/history/revisions/selection/IDs/drafts/caret.'}
}
function TranslationPreferences-Page {
    $null=Open-Preferences
    Click 'page:interface'
    return Ensure-Target 'translationSkipWhitespace'
}
function TranslationPreferences-Options($State,[bool] $Expected) {
    if($null -eq $State.options.translation_skip_whitespace -or $State.options.translation_skip_whitespace -ne $Expected) {throw 'Live Translation Assistant skip option differs from literal.'}
    $tree=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    foreach($segment in $script:translationOptionKey -split '/') {if(!$tree.ContainsKey($segment)) {throw 'Persisted translation option is missing.'};$tree=$tree[$segment]}
    if($tree -isnot [bool] -or $tree -ne $Expected) {throw 'Persisted Translation Assistant skip option differs from literal.'}
}
function TranslationPreferences-Core($State) {
    return [ordered]@{source=$State.source;events=$State.events;content_events=$State.source_events[0];text_selection_events=$State.source_events[3];styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times;ids=$State.grid.document_ids;committed_revision=$State.committed_revision;modified=$State.modified;can_undo=$State.can_undo;can_redo=$State.can_redo} | ConvertTo-Json -Depth 40 -Compress
}
function TranslationPreferences-Cursor([int] $Row,[int] $Block,[string] $Original,[string] $Draft='',[int] $RevisionDelta=0) {
    $s=Wait-State {param($s) $s.translation_fields.open -and $s.active -eq $Row -and $s.translation_fields.block -eq $Block -and $s.translation_fields.draft -ceq $Draft}
    $expectedRevision=$script:translationNavigationRevision+$RevisionDelta
    if($s.revision -ne $expectedRevision) {throw ('Translation navigation revision differs: expected '+$expectedRevision+', actual '+$s.revision+'.')}
    if($s.translation_fields.original -cne $Original -or $s.translation_fields.line_number -cne ('Current line: '+($Row+1)+'/4') -or $s.owner_enabled -or
        (TranslationPreferences-Core $s) -cne $script:translationCore -or ($s.grid.selected -join ',') -cne [string]$Row) {throw 'Actual translation cursor/text/line label/modal owner, complete immutable document/history or selection differs.'}
    $expectedSelectionEvents=@(($script:translationNavigationEvents[0]+$RevisionDelta),($script:translationNavigationEvents[1]+$RevisionDelta))
    if($s.source_events[1] -ne $expectedSelectionEvents[0] -or $s.source_events[2] -ne $expectedSelectionEvents[1]) {throw 'Navigation must emit exactly one active and selected notification per visited row.'}
    $script:translationNavigationEvents=$expectedSelectionEvents
    $script:translationNavigationRevision=$expectedRevision
    return $s
}
function TranslationPreferences-Capture([string] $Id) {
    $before=Wait-State {param($s) $s.translation_fields.open -and $s.geometry_ready -and $null -ne $s.targets.translation}
    $snapshot=TranslationPreferences-Core $before
    $fields=$before.translation_fields | ConvertTo-Json -Depth 10 -Compress
    $title=[string]$before.targets.translation.window_title
    $captureDone=$before.captureDone;$triggers=$before.capture_native.triggers;$keyUps=$before.capture_native.key_ups
    Key 'translation' 'F10'
    $s=Wait-State {param($s) $s.captureDone -eq ($captureDone+1) -and $s.capture_native.triggers -eq ($triggers+1) -and $s.capture_native.key_ups -gt $keyUps -and $s.capture_native.title -ceq $title -and $s.capture_native.source -ceq 'direct2d-final-composition'}
    if($s.revision -ne $before.revision -or ($s.source_events -join ',') -cne ($before.source_events -join ',') -or (TranslationPreferences-Core $s) -cne $snapshot -or ($s.translation_fields | ConvertTo-Json -Depth 10 -Compress) -cne $fields) {throw 'Actual assistant capture changed complete document/history or active block/original/draft/instance.'}
    $image='preferences-'+$s.captureDone+'.bmp'
    $pixels=[IO.File]::ReadAllBytes((Join-Path $outputPath $image))
    if($pixels.Length -lt 54 -or $pixels[0] -ne 66 -or $pixels[1] -ne 77) {throw 'Translation assistant final renderer capture did not create a BMP artifact.'}
    $width=[BitConverter]::ToInt32($pixels,18);$height=[Math]::Abs([BitConverter]::ToInt32($pixels,22))
    if($width -ne $s.capture_native.width -or $height -ne $s.capture_native.height -or $width -le 0 -or $height -le 0 -or [BitConverter]::ToUInt16($pixels,28) -ne 32 -or $pixels.Length -ne (54+[int64]$width*$height*4)) {throw 'Translation assistant capture dimensions/format/bytes differ from the actual renderer texture.'}
    $colors=[Collections.Generic.HashSet[uint32]]::new()
    for($i=54;$i -lt $pixels.Length -and $colors.Count -lt 2;$i+=4) {$null=$colors.Add([BitConverter]::ToUInt32($pixels,$i))}
    if($colors.Count -lt 2) {throw 'Translation assistant capture has no usable surface content.'}
    $result.screenshots += [ordered]@{case=$Id;image=$image;state=(Preferences-EvidenceFile $Id);width=$width;height=$height;source=$s.capture_native.source;window_title=$title}
    return $s
}
function TranslationPreferences-Open {
    Click 'grid';Key 'grid' 'Home'
    $homeState=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0'}
    $script:translationNavigationRevision=$homeState.revision
    $script:translationNavigationEvents=@($homeState.source_events[1],$homeState.source_events[2])
    Click 'subtitleMenu'
    $null=Wait-State {param($s) $null -ne $s.targets.translationMenu}
    Click 'translationMenu'
    return TranslationPreferences-Cursor 0 1 $script:translationOriginal
}
function TranslationPreferences-Close {
    Click 'translationCancel'
    return Wait-State {param($s) !$s.translation_fields.open -and $s.owner_enabled}
}
function Run-TranslationPreferences {
    $script:translationPreferenceCases=@()
    $result.screenshots=@()
    TranslationPreferences-Hotkeys
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 4}
    $body='{\i1}Alpha{note}   {\i0}Beta 🌙\N第二行{\p1}m 0 0 l 10 10{\p0}Gamma Ω'
    Text 'body' $body
    $s=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq $body}
    Text 'start' '0:00:01.37';Text 'actor' 'Pending Ω';Text 'effect' 'Pending é';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and ($s.body_caret -join ',') -ceq '0,0,0,2'}
    $baseline=TranslationPreferences-Owner $s
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $s=TranslationPreferences-Page
    $script:translationOptionKey=@($s.previews | Where-Object name -ceq 'translationSkipWhitespace')[0].key
    $script:translationOptionPath='/'+(($script:translationOptionKey -split '/' | ForEach-Object {$_.Replace('~','~0')}) -join '/')
    TranslationPreferences-Options $s $true;TranslationPreferences-Unchanged $s $baseline
    if(!$s.fields.translation_skip_whitespace -or !@($s.previews | Where-Object name -ceq 'translationSkipWhitespace')[0].enabled) {throw 'Native translation checkbox did not load true.'}
    $s=Capture-Layout $s
    TranslationPreferences-Case 'TranslationPreferencesNativeCheckboxAndComplexOwner' $s
    Click 'translationSkipWhitespace';$s=Wait-State {param($s) !$s.fields.translation_skip_whitespace -and $s.fields.apply_enabled}
    TranslationPreferences-Options $s $true;TranslationPreferences-Unchanged $s $baseline
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    TranslationPreferences-Unchanged $s $baseline
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed complete persisted configuration.'}
    TranslationPreferences-Case 'TranslationPreferencesCancelPreservesCompleteConfigAndDraft' $s
    $s=TranslationPreferences-Page
    if(!$s.fields.translation_skip_whitespace) {throw 'Reopen retained cancelled checkbox draft.'}
    Click 'translationSkipWhitespace';Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.options.translation_skip_whitespace}
    TranslationPreferences-Options $s $false;TranslationPreferences-Unchanged $s $baseline
    $changes=Preferences-ConfigDiff $store ([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')))
    if($changes.Count -ne 1 -or $changes[0].path -cne $script:translationOptionPath -or $changes[0].before_value -ne $true -or $changes[0].after_value -ne $false) {throw 'Apply must change exactly the one translation option.'}
    TranslationPreferences-Case 'TranslationPreferencesApplyExactOneKeyPreservesOwner' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    $expectedEvents=@(Get-Content 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $expectedEvents[0]='Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,{\i1}Alpha{note}   {\i0}Beta 🌙\N第二行{\p1}m 0 0 l 10 10{\p0}Gamma Ω'
    if(($s.events -join "`n") -cne ($expectedEvents -join "`n") -or !$s.modified -or !$s.can_undo -or $s.can_redo) {throw 'Discard did not preserve independent complete committed mixed-text ASS and undo history.'}
    $script:translationCore=TranslationPreferences-Core $s
    ${script:translationOriginal}=$body
    $s=TranslationPreferences-Open
    Key 'translation' 'PageDown';$s=TranslationPreferences-Cursor 0 3 $script:translationOriginal
    Key 'translation' 'Insert';$s=TranslationPreferences-Cursor 0 3 $script:translationOriginal '   '
    $s=TranslationPreferences-Capture 'TranslationPreferencesApplyFalseExposesActualWhitespacePlainBlock'
    TranslationPreferences-Case 'TranslationPreferencesApplyFalseExposesActualWhitespacePlainBlock' $s
    Key 'translation' 'PageDown';$s=TranslationPreferences-Cursor 0 5 $script:translationOriginal
    if($s.translation_fields.draft -cne '') {throw 'Next did not discard uncommitted whitespace draft.'}
    TranslationPreferences-Case 'TranslationPreferencesFalseNavigationRetiresDraftWithoutCommit' $s
    Key 'translation' 'PageUp';$s=TranslationPreferences-Cursor 0 3 $script:translationOriginal
    TranslationPreferences-Case 'TranslationPreferencesFalsePreviousReturnsWhitespace' $s
    Key 'translation' 'PageDown';$null=TranslationPreferences-Cursor 0 5 $script:translationOriginal
    Key 'translation' 'PageDown';$s=TranslationPreferences-Cursor 0 9 $script:translationOriginal
    TranslationPreferences-Case 'TranslationPreferencesFalseStillSkipsOverrideAndDrawing' $s
    $s=TranslationPreferences-Close
    $baseline=TranslationPreferences-Owner $s;$s=TranslationPreferences-Page
    Click 'translationSkipWhitespace';Click 'accept';$s=Wait-State {param($s) !$s.open -and $s.options.translation_skip_whitespace}
    TranslationPreferences-Options $s $true;TranslationPreferences-Unchanged $s $baseline
    TranslationPreferences-Case 'TranslationPreferencesOKPersistsTruePreservesExistingOwner' $s
    $s=TranslationPreferences-Open
    Text 'translation' 'Uncommitted Ω😀'
    $null=TranslationPreferences-Cursor 0 1 $script:translationOriginal 'Uncommitted Ω😀'
    Key 'translation' 'PageDown';$s=TranslationPreferences-Cursor 0 5 $script:translationOriginal
    $s=TranslationPreferences-Capture 'TranslationPreferencesTrueNextSkipsWhitespaceAndRetiresDraft'
    TranslationPreferences-Case 'TranslationPreferencesTrueNextSkipsWhitespaceAndRetiresDraft' $s
    Key 'translation' 'PageUp';$s=TranslationPreferences-Cursor 0 1 $script:translationOriginal
    TranslationPreferences-Case 'TranslationPreferencesTruePreviousSkipsWhitespace' $s
    Key 'translation' 'PageDown';$null=TranslationPreferences-Cursor 0 5 $script:translationOriginal
    Key 'translation' 'PageDown';$null=TranslationPreferences-Cursor 0 9 $script:translationOriginal
    Key 'translation' 'PageDown';$s=TranslationPreferences-Cursor 2 1 '{\b1}Final' -RevisionDelta 2
    TranslationPreferences-Case 'TranslationPreferencesTrueCrossesNonTranslatableCommentRow' $s
    $s=TranslationPreferences-Close
    $baseline=TranslationPreferences-Owner $s;$s=TranslationPreferences-Page
    Click 'translationSkipWhitespace';Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.options.translation_skip_whitespace}
    TranslationPreferences-Options $s $false;TranslationPreferences-Unchanged $s $baseline
    $generation=$s.generation
    Click 'translationSkipWhitespace';Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}
    if(!$s.fields.translation_skip_whitespace -or $s.generation -ne $generation -or !$s.fields.apply_enabled) {throw 'Restore No discarded pending translation checkbox or reopened Preferences.'}
    TranslationPreferences-Options $s $false;TranslationPreferences-Unchanged $s $baseline
    TranslationPreferences-Case 'TranslationPreferencesRestoreNoPreservesPendingCheckbox' $s
    $restoreBefore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'translation-restore-before-config.json'),$restoreBefore)
    $scope=Without-LiveOptions $restoreBefore
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and $s.fields.translation_skip_whitespace}
    TranslationPreferences-Options $s $true;TranslationPreferences-Unchanged $s $baseline
    TranslationPreferences-Hotkeys
    $restoreAfter=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'translation-restore-after-config.json'),$restoreAfter)
    [IO.File]::WriteAllText((Join-Path $outputPath 'translation-restore-before-scope.json'),$scope)
    [IO.File]::WriteAllText((Join-Path $outputPath 'translation-restore-after-scope.json'),(Without-LiveOptions $restoreAfter))
    if((Without-LiveOptions $restoreAfter) -cne $scope) {throw 'Restore changed unrelated configuration.'}
    TranslationPreferences-Case 'TranslationPreferencesRestoreYesPersistsLiteralDefaultAndScope' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    TranslationPreferences-Options $s $true
    $s=TranslationPreferences-Open
    Key 'translation' 'PageDown';$s=TranslationPreferences-Cursor 0 5 $script:translationOriginal
    TranslationPreferences-Case 'TranslationPreferencesRestoreThenCancelUsesDefaultInRealAssistant' $s
    $s=TranslationPreferences-Close
    if($s.source_events[1] -ne $script:translationNavigationEvents[0] -or $s.source_events[2] -ne $script:translationNavigationEvents[1] -or $s.revision -ne $script:translationNavigationRevision -or (TranslationPreferences-Core $s) -cne $script:translationCore) {throw 'Final complete document/history changed during navigation.'}
    TranslationPreferences-Case 'TranslationPreferencesFinalCompleteDocumentAndHistory' $s
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Translation Preferences fixture did not complete normal exit.'}
    $final=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $expected=($script:translationCore | ConvertFrom-Json).events
    if(($final -join "`n") -cne ($expected -join "`n")) {throw 'Saved complete final ASS differs from committed translation navigation oracle.'}
    if($script:translationPreferenceCases.Count -ne 15 -or @($script:translationPreferenceCases | Sort-Object -Unique).Count -ne 15 -or $result.assertions.Count -ne 15) {throw 'Translation Preferences report omitted or duplicated a planned case.'}
    $result.case_ids=$script:translationPreferenceCases;$result.case_count=15;$result.expected_case_count=15
    $result.status='passed';$result.normal_exit=$true
}
