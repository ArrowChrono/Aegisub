function Open-DictionaryPreferences {
    Click 'preferences'
    $null = Wait-State { param($s) $s.preferences_open }
    Click 'preferencesPages'
    Key 'preferencesPages' 'Home'
    for ($index = 0; $index -lt 6; $index++) { Key 'preferencesPages' 'Down' }
    return Wait-State { param($s) $s.preferences_open -and $s.preferences_page -eq 6 -and $s.geometry_ready }
}
function Assert-DictionaryDocumentUnchanged($State) {
    Same-Events $State.events $events
    if ($State.revision -ne $initial.revision -or $State.modified -or $State.can_undo -or $State.can_redo -or $State.draft) {
        throw 'Dictionary preference/session traversal changed document revision, dirty state, undo/redo or owner draft.'
    }
    if ($State.message -or $State.owner_enabled -eq $State.preferences_open) {
        throw 'Preferences modality or owner activation differs from the visible dialog state.'
    }
}
function Assert-DictionarySessionUnchanged($State, $First, [string] $WindowId) {
    Assert-DictionaryDocumentUnchanged $State
    foreach ($name in @('generation', 'active', 'anchor', 'start', 'end', 'body', 'actor', 'effect')) {
        if ($State.$name -cne $First.$name) { throw "Dictionary preferences changed live session/owner field: $name" }
    }
    if (($State.selected -join ',') -cne ($First.selected -join ',') -or
        ($State.caret -join ',') -cne ($First.caret -join ',') -or
        $State.fields.original -cne 'wrng' -or $State.fields.replacement -cne 'unapplied replacement' -or
        $State.fields.language_code -cne 'en_US' -or
        (Window-Id $null $First.targets.replacement.window_title) -cne $WindowId) {
        throw 'Dictionary preferences changed native session identity, selection, bookmark, language or pending replacement.'
    }
}
function Read-DictionaryConfigBytes {
    return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
}
function Assert-DictionaryConfigBytes([string] $Expected, [string] $Phase) {
    if ((Read-DictionaryConfigBytes) -cne $Expected) { throw "Dictionary configuration changed during $Phase." }
}
function Test-DictionaryPreferences {
    Click 'open'
    $first = Word 'wrng' 0
    if (($first.caret -join ',') -cne '17,13,17' -or $first.fields.language_code -cne 'en_US') {
        throw 'Initial directory did not produce the independent wrng/UTF-16 oracle.'
    }
    Text 'replacement' 'unapplied replacement'
    $first = Wait-State { param($s) $s.fields.replacement -ceq 'unapplied replacement' }
    $oldWindow = (Resolve-Target 'replacement').id
    $baselineBytes = Read-DictionaryConfigBytes
    $baselineConfig = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    [IO.File]::WriteAllText((Join-Path $outputPath 'dictionary-baseline-config.json'), $baselineConfig)
    $nextPath = '?user/dictionaries next/字典'
    $s = Open-DictionaryPreferences
    if (!$s.dictionary_enabled -or $s.dictionary_draft -cne $first.dictionary_path -or $s.preferences_apply_enabled) {
        throw 'Dictionary path must be editable, load the persisted path and begin unchanged.'
    }
    Text 'dictionaryPath' $nextPath
    $s = Wait-State { param($s) $s.dictionary_draft -ceq $nextPath -and $s.preferences_apply_enabled }
    if ($s.dictionary_path -cne $first.dictionary_path) { throw 'Editing the dictionary draft saved before Apply.' }
    Assert-DictionaryConfigBytes $baselineBytes 'unapplied UI draft'
    Assert-DictionarySessionUnchanged $s $first $oldWindow
    Click 'preferences_cancel'
    $s = Wait-State { param($s) !$s.preferences_open }
    if ($s.dictionary_path -cne $first.dictionary_path) { throw 'Cancel saved the dictionary draft.' }
    Assert-DictionaryConfigBytes $baselineBytes 'Cancel'
    Assert-DictionarySessionUnchanged $s $first $oldWindow
    $s = Open-DictionaryPreferences
    if ($s.dictionary_draft -cne $first.dictionary_path) { throw 'Cancelled dictionary draft reappeared on reopen.' }
    Text 'dictionaryPath' $nextPath
    $null = Wait-State { param($s) $s.dictionary_draft -ceq $nextPath -and $s.preferences_apply_enabled }
    Click 'preferences_apply'
    $s = Wait-State { param($s) $s.dictionary_path -ceq $nextPath -and !$s.preferences_apply_enabled }
    $expectedConfig = $baselineConfig | ConvertFrom-Json
    $expectedConfig.Path.Dictionary = $nextPath
    $appliedConfig = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    if (($appliedConfig | ConvertFrom-Json | ConvertTo-Json -Depth 100 -Compress) -cne
        ($expectedConfig | ConvertTo-Json -Depth 100 -Compress)) {
        throw 'Apply did not immediately persist the raw dictionary path or changed configuration outside Path/Dictionary.'
    }
    [IO.File]::WriteAllText((Join-Path $outputPath 'dictionary-applied-config.json'), $appliedConfig)
    $appliedBytes = Read-DictionaryConfigBytes
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'dictionary-applied.json') -Encoding utf8NoBOM
    if ($s.generation -ne $first.generation -or $s.fields.original -cne 'wrng' -or
        $s.fields.replacement -cne 'unapplied replacement' -or ($s.caret -join ',') -cne ($first.caret -join ',')) {
        throw 'Apply rebuilt/reset the already-open spell checker or lost its pending replacement/position.'
    }
    Assert-DictionarySessionUnchanged $s $first $oldWindow
    if ($CaptureDialogs) { Key 'dictionaryPath' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq 1 } }
    Text 'dictionaryPath' '?user/discarded dictionary/字典'
    $s = Wait-State { param($s) $s.dictionary_draft -ceq '?user/discarded dictionary/字典' -and $s.preferences_apply_enabled }
    if ($s.dictionary_path -cne $nextPath) { throw 'A subsequent draft replaced the newly applied baseline.' }
    Assert-DictionaryConfigBytes $appliedBytes 'a subsequent draft after Apply'
    Assert-DictionarySessionUnchanged $s $first $oldWindow
    Click 'preferences_cancel'
    $s = Wait-State { param($s) !$s.preferences_open }
    if ($s.dictionary_path -cne $nextPath) { throw 'Cancel reverted or overwrote the newly applied baseline.' }
    Assert-DictionaryConfigBytes $appliedBytes 'Cancel after Apply and a subsequent edit'
    Assert-DictionarySessionUnchanged $s $first $oldWindow
    if ((Resolve-Target 'replacement').id -cne $oldWindow) { throw 'Apply replaced the existing native spell-checker window.' }
    Click 'ignore'
    $s = Word 'typo' 0
    Click 'ignore'
    $s = Word 'wrng' 0
    if (($s.caret -join ',') -cne '28,24,28' -or $s.generation -ne $first.generation) {
        throw 'The live dictionary reloaded silently: old session must still reject the second wrng at its exact bookmark.'
    }
    Assert-DictionaryDocumentUnchanged $s
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'dictionary-old-session.json') -Encoding utf8NoBOM
    Click 'cancel'
    $null = Wait-State { param($s) !$s.open }
    Click 'reload'
    Click 'open'
    $s = Word 'typo' 0
    if ($s.generation -ne ($first.generation + 1) -or ($s.caret -join ',') -cne '23,19,23' -or $s.fields.language_code -cne 'en_US') {
        throw 'New same-language session did not load the new dictionary and skip its known wrng word.'
    }
    Same-Events $s.events $events
    if ($s.modified -or $s.can_undo -or $s.can_redo -or $s.draft) { throw 'New dictionary session changed pristine document/history.' }
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'dictionary-new-session.json') -Encoding utf8NoBOM
    if ($CaptureDialogs) { Key 'replacement' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq 2 } }
    Click 'cancel'
    $null = Wait-State { param($s) !$s.open }
    $s = Open-DictionaryPreferences
    if ($s.dictionary_draft -cne $nextPath -or $s.preferences_apply_enabled) { throw 'Applied path did not persist across Preferences sessions.' }
    Click 'preferences_cancel'
    $null = Wait-State { param($s) !$s.preferences_open }
    Assert-DictionaryConfigBytes $appliedBytes 'reopening and cancelling applied preferences'
    Click 'finish'
    if ($session.WaitForExit(5000) -ne 0) { throw 'Initial fixture process failed before restart verification.' }
    if (!(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed', [StringComparison]::Ordinal)) {
        throw 'Initial fixture did not complete normally before restart verification.'
    }
    $previousProcessId = $session.Process.Id
    $session.Dispose()
    $script:session = $null
    $previousOutput = Join-Path $outputPath 'before-restart'
    New-Item -ItemType Directory -Path $previousOutput | Out-Null
    foreach ($file in @(Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File) +
        @(Get-Item -LiteralPath (Join-Path $outputPath 'fixture-result.txt'), (Join-Path $outputPath 'state.json'))) {
        Move-Item -LiteralPath $file.FullName -Destination $previousOutput
    }
    [IO.File]::WriteAllText((Join-Path $outputPath 'dictionary-restart.txt'), 'Load persisted dictionary without fixture seeding.')
    $script:session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $restarted = Wait-State { param($s) !$s.open -and !$s.preferences_open -and $s.geometry_ready }
    if ($session.Process.Id -eq $previousProcessId -or $restarted.dictionary_path -cne $nextPath) {
        throw 'Fresh native fixture process did not load the applied dictionary path from disk.'
    }
    Assert-DictionaryConfigBytes $appliedBytes 'fresh process initialization'
    Same-Events $restarted.events $events
    Click 'open'
    $s = Word 'typo' 0
    if ($s.generation -ne 1 -or ($s.caret -join ',') -cne '23,19,23' -or $s.fields.language_code -cne 'en_US') {
        throw 'Restarted native process did not use the applied directory for its first same-language session.'
    }
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'dictionary-restarted-session.json') -Encoding utf8NoBOM
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open }
    Same-Events $s.events $events
    if (!$s.owner_enabled -or $s.modified -or $s.can_undo -or $s.can_redo -or $s.draft) { throw 'Restarted dictionary session changed document/history or owner activation.' }
    $result.assertions += 'DictionaryPreferencesCancel: draft and Cancel leave persisted directory, session, document and history unchanged'
    $result.assertions += 'DictionaryPreferencesApplyPreservesSession: Apply persists relative-token path but preserves native window identity, pending replacement and exact UTF-16 bookmark; subsequent old-session traversal still rejects wrng'
    $result.assertions += 'DictionaryPreferencesNewSessionLoadsDirectory: next same-language session recognizes wrng using content-distinct Hunspell dictionary and reaches typo at independent UTF-16 bookmark; reopening Preferences retains path'
    $result.assertions += 'DictionaryPreferencesApplyThenCancel: Apply changes only Path/Dictionary on disk immediately; a subsequent Unicode/spaced draft and Cancel preserve the newly applied bytes, native session and owner state'
    $result.assertions += 'DictionaryPreferencesRestartPersistence: a fresh native process loads the applied raw token path from disk and its first same-language Hunspell session recognizes wrng and reaches typo at the independent UTF-16 bookmark'
}
