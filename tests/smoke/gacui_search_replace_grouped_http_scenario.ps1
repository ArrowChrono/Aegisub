function Assert-GroupedRanges($Hit,[string] $Original,[string] $Replacement) {
    $before=($Hit.original_ranges | ForEach-Object { $_ -join ',' }) -join ';'
    $after=($Hit.replacement_ranges | ForEach-Object { $_ -join ',' }) -join ';'
    if($before -cne $Original -or $after -cne $Replacement) { throw "Grouped UTF-8 ranges differ: [$before] / [$after]." }
}
function Save-GroupedReport($State,[string] $Checkpoint) {
    if($CaptureDialogs) {
        $before=$State.captureDone;Click 'armResultsCapture';Key 'resultsList' 'F10'
        $State=Wait-State {param($s) $s.captureDone -eq $before+1}
    }
    $State | ConvertTo-Json -Depth 18 | Set-Content (Join-Path $outputPath ($Checkpoint+'.json')) -Encoding utf8NoBOM
    return $State
}
function Invoke-SearchReplaceGroupedReports {
    $first='{\i1}前😀 x ééé x'
    $second='次 café ééé x'
    $tagged=@($events);$tagged[6]=$events[6].Replace(',aé🌏z',','+$first)
    $prepared=@($tagged);$prepared[7]=$events[7].Replace(',Delta',','+$second)

    # Use the dialog and the fixture clipboard to paste the whole tag and body as one edit.
    Text 'replace' $first
    Key 'replace' 'Ctrl+A';Key 'replace' 'Ctrl+C'
    $null=Wait-State {param($s) $s.clipboard -ceq $first}
    Click 'row6';$s=Wait-State {param($s) $s.active -eq 6}
    $beforePaste=$s.revision
    Click 'body';Key 'body' 'Ctrl+A';Key 'body' 'Ctrl+V'
    $s=Wait-State {param($s) $s.revision -gt $beforePaste}
    Assert-Events $s $tagged
    if($s.revision -ne $beforePaste+1 -or !$s.modified -or !$s.can_undo -or $s.can_redo) {
        throw 'Pasting the tagged body did not make one document edit.'
    }

    Click 'row6';Key 'row6' 'Down';$null=Wait-State {param($s) $s.active -eq 7}
    Text 'body' $second
    $s=Wait-State {param($s) $s.events[7] -ceq $prepared[7]}
    Assert-Events $s $prepared
    Query 'x|ééé' '界' 'textField' $true $true
    Click 'replaceAll';$s=Wait-State {param($s) $s.report_open -and $s.report_applied -and $s.fields.report_count -eq 2}
    $after=@($prepared);$after[6]=$prepared[6].Replace($first,'{\i1}前😀 界 界 界');$after[7]=$prepared[7].Replace($second,'次 café 界 界')
    Assert-Events $s $after
    if(($s.report_hits.row -join ',') -cne '6,7' -or $s.report_status -cne '5 matches were replaced.' -or
       $s.report_hits[0].match -cne 'x | ééé | x' -or $s.report_hits[0].replacement -cne '界 | 界 | 界' -or
       $s.report_hits[0].context -cne $first -or $s.report_hits[0].replaced_line -cne '{\i1}前😀 界 界 界' -or
       $s.report_hits[1].match -cne 'ééé | x' -or $s.report_hits[1].replacement -cne '界 | 界' -or
       $s.report_hits[1].context -cne $second -or $s.report_hits[1].replaced_line -cne '次 café 界 界') { throw 'Unicode grouped report does not retain five ordered fragments, two source rows and two complete final fields.' }
    Assert-GroupedRanges $s.report_hits[0] '13,14;15,21;22,23' '13,16;17,20;21,24'
    Assert-GroupedRanges $s.report_hits[1] '10,16;17,18' '10,13;14,17'
    $s=Save-GroupedReport $s 'grouped-unicode'
    Click 'resultRow_0';Key 'resultsList' 'Shift+Down';$null=Wait-State {param($s) ($s.report_selected -join ',') -ceq '0,1'}
    Click 'resultsCopy';$null=Wait-State {param($s) $s.clipboard -ceq ($first+"`n"+$second)}
    Click 'resultRow_0';Key 'resultsList' 'Enter';$s=Wait-State {param($s) $s.active -eq 6 -and ($s.caret -join ',') -ceq '10,9,10'}
    Text 'body' 'manual edit';$s=Wait-State {param($s) $s.report_hits[0].grey -and !$s.report_hits[1].grey -and !$s.report_stale}
    if($s.report_status -cne '5 matches were replaced.  (one row re-edited)' -or $s.report_hits[0].replaced_line -cne '{\i1}前😀 界 界 界' -or $s.report_hits[1].context -cne $second) { throw 'Targeted re-edit lost grouped historical data, unaffected source or replacement-count/line-count distinction.' }
    Click 'undo';$s=Wait-State {param($s) $s.report_stale};Assert-Events $s $after
    Click 'undo';$s=Wait-State {param($s) !$s.report_stale -and !$s.report_applied};Assert-Events $s $prepared
    if($s.report_status -cne '5 matches found.' -or $s.report_hits[0].match -cne 'x | ééé | x' -or ($s.report_hits[0].jump -join ',') -cne '13,14') { throw 'Full replacement Undo lost grouped match fragments or original first-hit navigation.' }
    Assert-GroupedRanges $s.report_hits[0] '13,14;15,21;22,23' '13,16;17,20;21,24'
    Click 'redo';$s=Wait-State {param($s) $s.report_stale};Assert-Events $s $after
    Click 'undo';$s=Wait-State {param($s) !$s.report_stale};Assert-Events $s $prepared
    Click 'resultsClose';$null=Wait-State {param($s) !$s.report_open}
    Click 'undo';$s=Wait-State {param($s) $s.events[7] -ceq $events[7]};Assert-Events $s $tagged
    Click 'undo';$s=Wait-State {param($s) !$s.can_undo -and !$s.modified};Assert-Events $s $events
    $result.assertions+='GroupedUnicodeReplacementPreservesFiveFragmentsTwoLinesCompleteFieldsRangesCopyFirstJumpAndHistoricalUndoRedo'

    Click 'row6';$null=Wait-State {param($s) $s.active -eq 6}
    Query 'a|z' '' 'textField' $true $true $false $false $true
    Click 'replaceAll';$s=Wait-State {param($s) $s.report_open -and $s.fields.report_count -eq 1 -and $s.report_applied}
    $after=@($events);$after[6]=$events[6].Replace(',aé🌏z',',é🌏');Assert-Events $s $after
    if($s.report_status -cne '2 matches were replaced.' -or $s.report_hits[0].match -cne 'a | z' -or $s.report_hits[0].replaced_line -cne 'é🌏') {throw 'Deletion group lost its total replacement count or complete final field.'}
    Assert-GroupedRanges $s.report_hits[0] '0,1;7,8' '0,0;6,6'
    $s=Save-GroupedReport $s 'grouped-deletions'
    Click 'undo';$s=Wait-State {param($s) !$s.can_undo -and !$s.report_applied -and !$s.report_stale};Assert-Events $s $events
    Query '(?=é)|$' '界' 'textField' $true $true $false $false $true
    Click 'replaceAll';$s=Wait-State {param($s) $s.report_open -and $s.fields.report_count -eq 1 -and $s.report_applied}
    $after=@($events);$after[6]=$events[6].Replace(',aé🌏z',',a界é🌏z界');Assert-Events $s $after
    Assert-GroupedRanges $s.report_hits[0] '1,1;8,8' '1,4;11,14'
    if($s.report_hits[0].replaced_line -cne 'a界é🌏z界' -or $s.report_status -cne '2 matches were replaced.') {throw 'Zero-width group lost insertion or terminal marker boundaries.'}
    $s=Save-GroupedReport $s 'grouped-zero-width'
    Click 'undo';$s=Wait-State {param($s) !$s.can_undo -and !$s.modified -and !$s.report_stale};Assert-Events $s $events
    Query '(?=é)|$' '' 'textField' $true $true $false $false $true
    Click 'replaceAll';$s=Wait-State {param($s) $s.report_open -and $s.fields.report_count -eq 1 -and $s.report_applied -and $s.report_hits[0].replacement -ceq ' | '}
    Assert-Events $s $events
    Assert-GroupedRanges $s.report_hits[0] '1,1;8,8' '1,1;8,8'
    if($s.can_undo -or $s.modified -or $s.report_hits[0].replaced_line -cne 'aé🌏z' -or $s.report_status -cne '2 matches were replaced.') {throw 'No-op zero-width grouped report manufactured document history or lost replacement identity.'}
    $s=Save-GroupedReport $s 'grouped-zero-width-noop'
    Click 'resultsClose';$s=Wait-State {param($s) !$s.report_open}
    $result.assertions+='GroupedSelectedDeletionAndZeroWidthReportsPreserveTerminalMarkersAndNoOpHistory'

    $normalizedSource='e'+[char]0x0301+[char]0x0327
    Text 'body' $normalizedSource
    $prepared=@($events);$prepared[6]=$events[6].Replace(',aé🌏z',','+$normalizedSource)
    Query '.' '' 'textField' $true $false $false $false $true
    Click 'findAll';$s=Wait-State {param($s) $s.report_open -and !$s.report_stale -and $s.fields.report_count -eq 2}
    Assert-Events $s $prepared
    if(($s.report_hits[0].range -join ',') -cne '0,5' -or ($s.report_hits[1].range -join ',') -cne '1,3') {throw 'Normalized source witness no longer exposes the separately owned overlapping mapping.'}
    Query '.' 'X' 'textField' $true $false $false $false $true
    $before=Wait-State {param($s) $s.open -and !$s.message}
    Click 'replaceAll';$s=Wait-State {param($s) $s.message -and $s.message_request_active}
    Assert-Events $s $prepared
    if($s.revision -ne $before.revision -or $s.can_undo -ne $before.can_undo -or $s.can_redo -ne $before.can_redo -or
       $s.modified -ne $before.modified -or !$s.report_open -or $s.report_stale -or $s.fields.report_count -ne 2 -or
       $s.report_hits[0].grey -or $s.report_hits[1].grey -or $s.report_hits[0].context -cne $normalizedSource -or
       $s.message_text -notmatch 'Invalid match order or text in replacement report') {throw 'Aggregation failure was published after a live document/history mutation or replaced the usable predecessor report.'}
    $s | ConvertTo-Json -Depth 18 | Set-Content (Join-Path $outputPath 'grouped-normalized-preflight-error.json') -Encoding utf8NoBOM
    Click 'message_ok';$null=Wait-State {param($s) !$s.message}
    Click 'resultsClose';$null=Wait-State {param($s) !$s.report_open}
    Click 'undo';$s=Wait-State {param($s) !$s.can_undo -and !$s.modified};Assert-Events $s $events
    $result.assertions+='GroupedAggregationPreflightRejectsOverlappingNormalizedReportWithoutPublishingDocumentHistoryOrReplacingFindReport'
    return $s
}
