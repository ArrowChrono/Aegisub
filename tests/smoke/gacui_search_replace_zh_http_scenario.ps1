function Assert-ChineseSearchStatus($State,[string] $Expected,[string] $Checkpoint) {
    $State | ConvertTo-Json -Depth 18 | Set-Content (Join-Path $outputPath ($Checkpoint+'.json')) -Encoding utf8NoBOM
    if($State.report_status -cne $Expected) { throw "Chinese search status differs at ${Checkpoint}: expected [$Expected], actual [$($State.report_status)]." }
}
function Invoke-SearchReplaceChineseStatus {
    Query 'Delta' '' 'textField' $false $true
    Click 'findAll';$s=Wait-State {param($s) $s.report_open -and $s.fields.report_count -eq 1 -and !$s.report_stale}
    Assert-Events $s $events
    if($s.report_hits[0].row -ne 7 -or $s.report_hits[0].context -cne 'Delta') {throw 'Chinese singleton report does not identify the literal Delta row.'}
    $s | ConvertTo-Json -Depth 18 | Set-Content (Join-Path $outputPath 'zh-find-single-before-capture.json') -Encoding utf8NoBOM
    if($CaptureDialogs) {
        $before=$s.captureDone;Click 'armResultsCapture';Key 'resultsList' 'F10'
        $s=Wait-State {param($s) $s.captureDone -eq $before+1}
    }
    Assert-ChineseSearchStatus $s '1 个匹配项。' 'zh-find-single'
    Click 'resultsClose';$null=Wait-State {param($s) !$s.report_open}

    Query '^(Delta|aé🌏z)$' '' 'textField' $true $true
    Click 'findAll';$s=Wait-State {param($s) $s.report_open -and $s.fields.report_count -eq 2 -and !$s.report_stale}
    Assert-Events $s $events
    if(($s.report_hits.row -join ',') -cne '6,7') {throw 'Chinese plural report differs from the independent two-row corpus.'}
    Assert-ChineseSearchStatus $s '2 个匹配项。' 'zh-find-multiple'
    Click 'resultRow_1';Key 'resultsList' 'Enter';$null=Wait-State {param($s) $s.active -eq 7}
    Text 'body' 'no hit';$s=Wait-State {param($s) $s.report_hits[1].grey -and !$s.report_hits[0].grey -and !$s.report_stale}
    $changed=@($events);$changed[7]=$events[7].Replace(',Delta',',no hit');Assert-Events $s $changed
    Assert-ChineseSearchStatus $s '1 个匹配项。  （1 行已不再匹配）' 'zh-find-one-orphan'
    Click 'row6';$null=Wait-State {param($s) $s.active -eq 6}
    Text 'body' 'no hit';$s=Wait-State {param($s) $s.report_hits[0].grey -and $s.report_hits[1].grey -and !$s.report_stale}
    $changed[6]=$events[6].Replace(',aé🌏z',',no hit');Assert-Events $s $changed
    Assert-ChineseSearchStatus $s '0 个匹配项。  （2 行已不再匹配）' 'zh-find-two-orphans'
    Click 'undo';$null=Wait-State {param($s) !$s.report_hits[0].grey -and $s.can_undo}
    Click 'undo';$s=Wait-State {param($s) !$s.can_undo -and !$s.modified -and !$s.report_hits[1].grey};Assert-Events $s $events
    Assert-ChineseSearchStatus $s '2 个匹配项。' 'zh-find-undo'
    Click 'resultsClose';$null=Wait-State {param($s) !$s.report_open}
    $result.assertions+='ChineseSearchFindSingletonPluralAndOrphanSuffixUseFormattedCounts'

    Query 'Delta' 'Echo' 'textField' $false $true
    Click 'replaceAll';$s=Wait-State {param($s) $s.report_open -and $s.report_applied -and $s.fields.report_count -eq 1}
    $changed=@($events);$changed[7]=$events[7].Replace(',Delta',',Echo');Assert-Events $s $changed
    Assert-ChineseSearchStatus $s '1 个匹配项已替换。' 'zh-replace-single'
    Click 'resultRow_0';Key 'resultsList' 'Enter';$null=Wait-State {param($s) $s.active -eq 7}
    Text 'body' 'manual edit';$s=Wait-State {param($s) $s.report_hits[0].grey -and !$s.report_stale}
    $changed[7]=$events[7].Replace(',Delta',',manual edit');Assert-Events $s $changed
    Assert-ChineseSearchStatus $s '1 个匹配项已替换。  （1 行被再次编辑）' 'zh-replace-single-reedited'
    Click 'undo';$null=Wait-State {param($s) $s.report_stale}
    Click 'undo';$s=Wait-State {param($s) !$s.can_undo -and !$s.modified -and !$s.report_stale};Assert-Events $s $events
    Click 'resultsClose';$null=Wait-State {param($s) !$s.report_open}

    Query '^(Delta|aé🌏z)$' 'changed' 'textField' $true $true
    Click 'replaceAll';$s=Wait-State {param($s) $s.report_open -and $s.report_applied -and $s.fields.report_count -eq 2}
    $changed=@($events);$changed[6]=$events[6].Replace(',aé🌏z',',changed');$changed[7]=$events[7].Replace(',Delta',',changed');Assert-Events $s $changed
    Assert-ChineseSearchStatus $s '2 个匹配项已替换。' 'zh-replace-multiple'
    Click 'row6';$null=Wait-State {param($s) $s.active -eq 6}
    Text 'body' 'manual first';$s=Wait-State {param($s) $s.report_hits[0].grey -and !$s.report_hits[1].grey -and !$s.report_stale}
    $changed[6]=$events[6].Replace(',aé🌏z',',manual first');Assert-Events $s $changed
    Assert-ChineseSearchStatus $s '2 个匹配项已替换。  （1 行被再次编辑）' 'zh-replace-one-reedited'
    Click 'resultRow_1';Key 'resultsList' 'Enter';$null=Wait-State {param($s) $s.active -eq 7}
    Text 'body' 'manual second';$s=Wait-State {param($s) $s.report_hits[0].grey -and $s.report_hits[1].grey -and !$s.report_stale}
    $changed[7]=$events[7].Replace(',Delta',',manual second');Assert-Events $s $changed
    Assert-ChineseSearchStatus $s '2 个匹配项已替换。  （2 行被再次编辑）' 'zh-replace-two-reedited'
    Click 'undo';$null=Wait-State {param($s) $s.report_stale}
    Click 'undo';$null=Wait-State {param($s) $s.can_undo -and $s.report_stale}
    Click 'undo';$s=Wait-State {param($s) !$s.can_undo -and !$s.modified -and !$s.report_stale};Assert-Events $s $events
    Click 'resultsClose';$s=Wait-State {param($s) !$s.report_open}
    $result.assertions+='ChineseSearchReplacementSingletonPluralAndReeditedSuffixUseFormattedCounts'
    return $s
}
