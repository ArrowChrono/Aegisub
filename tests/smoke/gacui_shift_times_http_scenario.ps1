function Shift-Key([string] $Command) { Resample-Key 'timeInput' $Command }
function Shift-Time([string] $Text) { Resample-Type 'timeInput' $Text }
function Shift-Recall([string] $Time = '0:00:01.25', [bool] $Backward = $false) {
 $s=Wait-State { param($s) $s.shift_open -and $s.targets.historyFirst }
 $target=$s.targets.historyFirst
 $id=Window-Id $false $target.bounds $target.window_title $true
 $null=Request 'IO' $id "!LeftDbClick:$($target.center[0]),$($target.center[1])"
 return Wait-State { param($s) $s.controls.timeInput.text -ceq $Time -and $s.settings.by_time -and $s.settings.backward -eq $Backward -and $s.settings.mode -eq 1 -and $s.settings.fields -eq 0 }
}
function Shift-HistoryMessage([string] $Text, [int] $Returned) {
    $message = Wait-State { param($s) $s.message_open -and $s.targets.message_ok -and $s.geometry_ready }
    if ($message.message_title -cne 'Shift history' -or $message.message_text -cne $Text -or
        $message.message_returned -ne $Returned -or !$message.message_shift_owned -or
        !$message.shift_open -or $message.shift_enabled -or $message.owner_enabled) {
        throw 'History notification did not retain the exact text, processor owner and modal blocking state.'
    }
    $target = $message.targets.message_ok
    $id = Window-Id $false $target.bounds $target.window_title
    $null = Request 'IO' $id '!KeyPress:F10'
    $captured = Wait-State { param($s) $s.message_capture_error -or $s.message_captures.Count -eq ($Returned + 1) }
    if ($captured.message_capture_error) { throw $captured.message_capture_error }
    return $message
}
function Shift-DismissHistoryMessage([int] $Returned) {
    $message = Wait-State { param($s) $s.message_open -and $s.targets.message_ok }
    $target = $message.targets.message_ok
    $id = Window-Id $false $target.bounds $target.window_title
    $null = Request 'IO' $id "!LeftClick:$($target.center[0]),$($target.center[1])"
    return Wait-State { param($s) !$s.message_open -and $s.message_returned -eq ($Returned + 1) }
}
function Shift-InputScenario {
 Resample-Click 'timeInput'; Shift-Key '!KeyPress:Home'; Shift-Key '!Type:1234567'
 $s=Wait-State { param($s) $s.controls.timeInput.text -ceq '1:23:45.67' -and ($s.time_caret -join ',') -eq '10,10' }
 Shift-Key '!Type:999'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '1:23:45.67' -and ($s.time_caret -join ',') -eq '10,10' }
 Shift-Key '!KeyPress:Backspace'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '1:23:45.67' -and ($s.time_caret -join ',') -eq '9,9' }
 Shift-Key '!KeyPress:Delete'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '1:23:45.67' -and ($s.time_caret -join ',') -eq '9,9' }
 Shift-Key '!KeyPress:Home'; Shift-Key '!KeyPress:Right'; Shift-Key '!Type::'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '1:23:45.67' -and ($s.time_caret -join ',') -eq '2,2' }
 Shift-Key '!KeyPress:Ctrl+A'; Shift-Key '!Type:0'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '0:23:45.67' -and ($s.time_caret -join ',') -eq '1,1' }
 Shift-Key '!KeyPress:F7'; $null=Wait-State { param($s) $s.clipboard_seed -eq 1 }
 Shift-Key '!KeyPress:Ctrl+V'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '0:00:01.25' -and ($s.time_caret -join ',') -eq '0,10' }
 Shift-Key '!KeyPress:F6'; $null=Wait-State { param($s) $s.clipboard_seed -eq 2 }
 Shift-Key '!KeyPress:Ctrl+V'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '0:00:01.25' -and ($s.time_caret -join ',') -eq '0,10' }
 Shift-Key '!KeyPress:Ctrl+X'
 $null=Wait-State { param($s) $s.controls.timeInput.text -ceq '0:00:01.25' -and ($s.time_caret -join ',') -eq '0,10' }
 $result.assertions += 'Shared timing policy: digit overwrite/terminal limit, Backspace navigation, Delete suppression, separator navigation, selection overwrite, owned legal/illegal paste and nondestructive Cut'
}
function Shift-Open {
    Resample-Click 'shift'
    return Wait-State { param($s) $s.shift_open -and $s.geometry_ready -and !$s.owner_enabled }
}
function Shift-Close([string] $Button = 'accept') {
    Resample-Click $Button
    return Wait-State { param($s) !$s.shift_open -and !$s.shift_pending -and $s.owner_enabled }
}
function Shift-Assert($State, [int[][]] $Timing, [bool] $Undo, [bool] $Redo, [bool] $Modified, [int[]] $TextSelection = @(3,1,3), [string[]] $ExpectedErrors = @()) {
    if (($State.ids -join ',') -cne ($script:shiftIds -join ',') -or
        ($State.selected_rows -join ',') -cne '1,3' -or $State.active_row -ne 3 -or
        ($State.text_selection -join ',') -cne ($TextSelection -join ',') -or
        $State.can_undo -ne $Undo -or $State.can_redo -ne $Redo -or $State.modified -ne $Modified) {
        throw 'Shift Times complete identity, selection, text bookmark or history mismatch.'
    }
    $expected = @()
    for ($i = 0; $i -lt 5; $i++) {
        if (($State.timings[$i] -join ',') -cne ($Timing[$i] -join ',')) { throw "Independent native millisecond oracle mismatch in row $i" }
        $start = [TimeSpan]::FromMilliseconds($Timing[$i][0]); $end = [TimeSpan]::FromMilliseconds($Timing[$i][1])
        $a = '{0}:{1:00}:{2:00}.{3:00}' -f [int]$start.TotalHours, $start.Minutes, $start.Seconds, [int]($start.Milliseconds/10)
        $b = '{0}:{1:00}:{2:00}.{3:00}' -f [int]$end.TotalHours, $end.Minutes, $end.Seconds, [int]($end.Milliseconds/10)
        $expected += $script:shiftRows[$i].Replace('{start}', $a).Replace('{end}', $b)
    }
    if (($State.events -join "`n") -cne ($expected -join "`n") -or ($State.errors -join "`n") -cne ($ExpectedErrors -join "`n")) { throw 'Full independent ASS events or unexpected errors differ.' }
}
function Shift-Undo([int[][]] $Timing, [int[]] $TextSelection = @(3,1,3), [string[]] $ExpectedErrors = @()) {
    Resample-Key 'shift' '!KeyPress:Ctrl+Z'
    $state = Wait-State { param($s) !$s.can_undo -and $s.can_redo -and !$s.modified }
    Shift-Assert $state $Timing $false $true $false $TextSelection $ExpectedErrors
    return $state
}
function Shift-Scenario {
    if ($Transport -ne 'http') { throw 'Shift Times representative scenario requires real HTTP.' }
    $script:shiftRows = @(
        'Dialogue: 2,{start},{end},Default,語り手,11,22,33,scroll up,{\u1}你好🌏\N日本語',
        'Comment: 5,{start},{end},Default,Reviewer,0,0,0,review,保留コメント',
        'Dialogue: 0,{start},{end},Default,Drawing,0,0,0,,{\p1}m 0 0 l 10 10{\p0}',
        'Dialogue: 3,{start},{end},Default,Selected,4,5,6,karaoke,{\k20}甲🌙乙',
        'Dialogue: 0,{start},{end},Default,Untouched,7,8,9,,Tail')
    $baseTiming = @(@(1000,4000),@(5000,8000),@(9000,12000),@(13000,16000),@(17000,20000))
    $baseline = Wait-State { param($s) !$s.shift_open -and $s.geometry_ready }
    $script:shiftIds = @($baseline.ids)
    if ($shiftIds.Count -ne 5 -or (@($shiftIds | Select-Object -Unique)).Count -ne 5) { throw 'Fixture has invalid event identities.' }
    Shift-Assert $baseline $baseTiming $false $false $false
    $open = Shift-Open
    if (!$open.settings.by_time -or $open.controls.byFrames.enabled -or $open.controls.frameInput.enabled -or !$open.controls.timeInput.enabled) { throw 'Unloaded timecodes did not disable frame shifting.' }
    Shift-InputScenario
    Resample-Click 'selected'; Resample-Click 'both'; Resample-Click 'forward'
    $cancel = Shift-Close 'cancel'
    Shift-Assert $cancel $baseTiming $false $false $false
    $open = Shift-Open
    if ($open.controls.timeInput.text -cne '0:00:01.25' -or $open.settings.mode -ne 1 -or $open.history_count -ne 0) { throw 'Cancel/reopen lost persisted Shift Times settings or added history.' }
    Resample-Key 'timeInput' '!KeyPress:F10'
    $null = Wait-State { param($s) $s.captures.Count -eq 1 }
    $selectedTiming = @(@(1000,4000),@(6250,9250),@(9000,12000),@(14250,17250),@(17000,20000))
    Shift-Key '!KeyPress:Enter'
    $shifted = Wait-State { param($s) !$s.shift_open -and !$s.shift_pending -and $s.owner_enabled }
    Shift-Assert $shifted $selectedTiming $true $false $true
    $historyPath = Join-Path $outputPath 'profile/user/shift_history.json'
    $history = @(Get-Content -LiteralPath $historyPath -Raw | ConvertFrom-Json)
    if ($history.Count -ne 1 -or $history[0].filename -cne 'shift-times-input.ass' -or
        $history[0].amount -cne '0:00:01.25' -or !$history[0].'is by time' -or $history[0].'is backward' -or
        $history[0].mode -ne 1 -or $history[0].fields -ne 0 -or
        ($history[0].selection.start -join ',') -ne '2,4' -or ($history[0].selection.end -join ',') -ne '2,4') { throw 'Persisted wx-compatible history or disjoint selection ranges mismatch.' }
    $history[0].amount = '00:00:01,254'
    $history | ConvertTo-Json -Depth 8 -AsArray | Set-Content -LiteralPath $historyPath -Encoding utf8NoBOM
    $null = Shift-Undo $baseTiming
    Resample-Key 'shift' '!KeyPress:Ctrl+Y'
    $redo = Wait-State { param($s) $s.can_undo -and !$s.can_redo -and $s.modified }
    Shift-Assert $redo $selectedTiming $true $false $true
    $null = Shift-Undo $baseTiming
    $null = Shift-Open
    Shift-Time '0:00:09.99'; Resample-Click 'backward'; Resample-Click 'all'; Resample-Click 'end'
    $null = Shift-Recall
    if ((@(Get-Content -LiteralPath $historyPath -Raw | ConvertFrom-Json))[0].amount -cne '00:00:01,254') { throw 'Recalling numeric legacy history unexpectedly rewrote the file.' }
    Shift-Key '!KeyPress:Esc'
    $recalled = Wait-State { param($s) !$s.shift_open -and !$s.shift_pending -and $s.owner_enabled }
    Shift-Assert $recalled $baseTiming $false $true $false
    $reopen = Shift-Open
    if ($reopen.controls.timeInput.text -cne '0:00:01.25' -or $reopen.settings.backward -or $reopen.settings.mode -ne 1 -or $reopen.settings.fields -ne 0) { throw 'Escape did not persist recalled canonical settings.' }
    Shift-Time '0:00:02.50'; Resample-Click 'backward'; Resample-Click 'all'; Resample-Click 'end'
    Resample-Key 'timeInput' '!Exit'
    $closed = Wait-State { param($s) !$s.shift_open -and !$s.shift_pending -and $s.owner_enabled }
    Shift-Assert $closed $baseTiming $false $true $false
    $reopen = Shift-Open
    if ($reopen.controls.timeInput.text -cne '0:00:02.50' -or !$reopen.settings.backward -or $reopen.settings.mode -ne 0 -or $reopen.settings.fields -ne 2) { throw 'Native window close did not persist current settings.' }
    $null = Shift-Close 'cancel'
    $result.assertions += 'Real native history first-item double-click parses padded/comma millisecond legacy data once to the actual 1250ms shift and restores canonical amount/direction/range/fields without rewriting the source; Escape and native window close preserve options without document/history mutation'
    $result.assertions += 'Production command, native input, Cancel/reopen settings, non-contiguous selected time shift, complete ASS metadata and Undo/Redo IDs/bookmark/history'
    $null = Shift-Open
    Resample-Type 'timeInput' '0:00:15.00'; Resample-Click 'start'; Resample-Click 'forward'; Resample-Click 'selected'
    $inverted = Shift-Close
    Shift-Assert $inverted @(@(1000,4000),@(20000,8000),@(9000,12000),@(28000,16000),@(17000,20000)) $true $false $true
    $null = Shift-Undo $baseTiming
    $null = Shift-Open
    Resample-Type 'timeInput' '0:00:20.00'; Resample-Click 'backward'; Resample-Click 'end'; Resample-Click 'onward'
    $clamped = Shift-Close
    Shift-Assert $clamped @(@(1000,4000),@(5000,0),@(9000,0),@(13000,0),@(17000,0)) $true $false $true
    $null = Shift-Undo $baseTiming
    $result.assertions += 'Start-only allows wx inverted ranges; backward end-only selection-onward starts at first selected row and clamps negatives through AssTime'
    $null = Shift-Open
    Resample-Type 'timeInput' '0:00:00.00'
    $zeroBefore = Wait-State { param($s) $s.shift_open }
    $zero = Shift-Close
    if ($zero.revision -ne $zeroBefore.revision -or $zero.history_count -ne 3) { throw 'Time-zero changed undo/revision or shift-list history.' }
    Shift-Assert $zero $baseTiming $false $true $false
    $null = Shift-Open
    Resample-Key 'timeInput' '!KeyPress:F8'
    $null = Wait-State { param($s) $s.fps_loaded -and $s.controls.byFrames.enabled }
    Resample-Click 'byFrames'; Resample-Click 'selected'; Resample-Click 'both'; Resample-Click 'forward'
    Resample-Type 'frameInput' '2147483648'
    $null = Wait-State { param($s) !$s.controls.accept.enabled }
    Resample-Type 'frameInput' '-2147483648'; Resample-Click 'backward'
    $null = Wait-State { param($s) !$s.controls.accept.enabled }
    Resample-Type 'frameInput' '-2'
    $frames = Shift-Close
    Shift-Assert $frames @(@(1000,4000),@(5060,8060),@(9000,12000),@(13060,16060),@(17000,20000)) $true $false $true
    $null = Shift-Undo $baseTiming
    $null = Shift-Open
    Resample-Type 'frameInput' '0'; Resample-Click 'start'
    $frameZero = Shift-Close
    Shift-Assert $frameZero @(@(1000,4000),@(4980,8000),@(9000,12000),@(12980,16000),@(17000,20000)) $true $false $true
    if ($frameZero.history_count -ne 5) { throw 'Frame-zero did not append the wx shift-list history entry.' }
    $null = Shift-Undo $baseTiming
    $result.assertions += 'Time-zero differs from frame-zero; signed frames and overflow rejection; native 25fps START/END boundary conversion uses independent 5060/8060 and 4980 expected values'
    $null = Shift-Open
    Resample-Key 'frameInput' '!KeyPress:F5'
    $vfrBefore = Wait-State { param($s) $s.fps_loaded -and $s.fps_vfr -and !$s.settings.by_time }
    Resample-Type 'frameInput' '2'; Resample-Click 'both'; Resample-Click 'forward'; Resample-Click 'selected'
    $vfr = Shift-Close
    Shift-Assert $vfr @(@(1000,4000),@(5130,8170),@(9000,12000),@(13190,16220),@(17000,20000)) $true $false $true
    if ($vfr.revision -ne ($vfrBefore.revision + 1) -or $vfr.history_count -ne 6) { throw 'VFR shift did not commit exactly once with one history entry.' }
    $vfrHistory = @(Get-Content -LiteralPath $historyPath -Raw | ConvertFrom-Json)
    if ($vfrHistory.Count -ne 6 -or $vfrHistory[0].amount -cne '2' -or $vfrHistory[0].'is by time' -or $vfrHistory[0].'is backward' -or
        $vfrHistory[0].mode -ne 1 -or $vfrHistory[0].fields -ne 0) { throw 'VFR frame shift did not persist the actual frame settings.' }
    $null = Shift-Undo $baseTiming
    Resample-Key 'shift' '!KeyPress:Ctrl+Y'
    $vfrRedo = Wait-State { param($s) $s.can_undo -and !$s.can_redo -and $s.modified }
    Shift-Assert $vfrRedo @(@(1000,4000),@(5130,8170),@(9000,12000),@(13190,16220),@(17000,20000)) $true $false $true
    $null = Shift-Undo $baseTiming
    $result.assertions += 'Fixture-local native F5 loads nonuniform timecodes through the real editor callback; selected +2-frame START/END midpoint oracles 5130/8170 and 13190/16220 preserve all untouched fields and survive Undo/Redo'
    $null = Shift-Open
    Resample-Key 'frameInput' '!KeyPress:F8'
    $null = Wait-State { param($s) !$s.fps_loaded -and $s.settings.by_time -and !$s.controls.byFrames.enabled }
    Resample-Key 'timeInput' '!KeyPress:F8'
    $null = Wait-State { param($s) $s.fps_loaded -and !$s.fps_vfr -and $s.controls.byFrames.enabled }
    Resample-Click 'byFrames'; Resample-Click 'selected'; Resample-Click 'both'; Resample-Click 'forward'
    Resample-Type 'frameInput' '10000000'
    $wideBefore = Wait-State { param($s) !$s.settings.by_time -and $s.controls.accept.enabled -and $s.controls.frameInput.text -ceq '10000000' }
    Shift-Assert $wideBefore $baseTiming $false $true $false
    $wideTiming = @(@(1000,4000),@(400004980,400007980),@(9000,12000),@(400012980,400015980),@(17000,20000))
    $wide = Shift-Close
    Shift-Assert $wide $wideTiming $true $false $true
    if ($wide.revision -ne ($wideBefore.revision + 1) -or $wide.history_count -ne 7) { throw 'Representable wide frame shift did not commit exactly once with one history entry.' }
    $wideHistory = @(Get-Content -LiteralPath $historyPath -Raw | ConvertFrom-Json)
    if ($wideHistory.Count -ne 7 -or $wideHistory[0].filename -cne 'shift-times-input.ass' -or $wideHistory[0].amount -cne '10000000' -or
        $wideHistory[0].'is by time' -or $wideHistory[0].'is backward' -or $wideHistory[0].mode -ne 1 -or $wideHistory[0].fields -ne 0 -or
        ($wideHistory[0].selection.start -join ',') -cne '2,4' -or ($wideHistory[0].selection.end -join ',') -cne '2,4') {
        throw 'Representable wide frame shift lost exact frame settings or disjoint selection history.'
    }
    $null = Shift-Undo $baseTiming
    Resample-Key 'shift' '!KeyPress:Ctrl+Y'
    $wideRedo = Wait-State { param($s) $s.can_undo -and !$s.can_redo -and $s.modified }
    Shift-Assert $wideRedo $wideTiming $true $false $true
    $null = Shift-Undo $baseTiming
    $result.assertions += 'Native selected +10000000 frames at 25fps remains representable: independent 40ms midpoint oracles 400004980/400007980 and 400012980/400015980 expose internal conversion overflow despite fitting outer frame/time bounds; complete ASS metadata/history/Undo/Redo remain exact'
    $null = Shift-Open
    Resample-Key 'frameInput' '!KeyPress:F8'
    $lost = Wait-State { param($s) !$s.fps_loaded -and $s.settings.by_time -and !$s.controls.byFrames.enabled }
    if (!$lost.controls.timeInput.enabled -or $lost.controls.frameInput.enabled) { throw 'Loss of timecodes did not force time mode.' }
    Resample-Key 'timeInput' '!KeyPress:F9'
    $empty = Wait-State { param($s) $s.selected_rows.Count -eq 0 -and $s.settings.mode -eq 0 }
    if ($empty.controls.selected.enabled -or $empty.controls.onward.enabled) { throw 'Empty selection did not disable selected/onward modes.' }
    Resample-Key 'timeInput' '!KeyPress:F9'
    $null = Wait-State { param($s) ($s.selected_rows -join ',') -eq '1,3' -and $s.controls.selected.enabled -and $s.controls.onward.enabled }
    Resample-Click 'clear'
    $null = Wait-State { param($s) $s.history_count -eq 0 }
    if (Test-Path -LiteralPath $historyPath) { throw 'Clear did not remove the persisted history file.' }
    $final = Shift-Close 'cancel'
    if ($final.can_undo -or $final.modified -or (($final.timings | ForEach-Object { $_ -join ',' }) -join ';') -cne '1000,4000;5000,8000;9000,12000;13000,16000;17000,20000') { throw 'Final cancellation changed pristine timing/history.' }
    $result.assertions += 'Live timecode loss and selection-empty/restore follow wx policy; Clear removes persistent history; clean owner exits normally'
    $terminalEntry = '[{"filename":"terminal.ass","amount":"596:31:23.647","is by time":true,"is backward":true,"fields":0,"mode":1,"selection":[{"start":2,"end":2},{"start":4,"end":4}]}]'
    Set-Content -LiteralPath $historyPath -Value $terminalEntry -Encoding utf8NoBOM
    $null = Shift-Open
    $terminal = Shift-Recall '596:31:23.647' $true
    if ($terminal.settings.time -ne 2147483647 -or !$terminal.controls.accept.enabled) { throw 'Terminal history lost the actual saturated integer before application.' }
    Resample-Key 'timeInput' '!KeyPress:F10'
    $null = Wait-State { param($s) $s.captures.Count -eq 2 }
    $terminalApplied = Shift-Close
    Shift-Assert $terminalApplied @(@(1000,4000),@(0,0),@(9000,12000),@(0,0),@(17000,20000)) $true $false $true @(0,0,0)
    $terminalHistory = @(Get-Content -LiteralPath $historyPath -Raw | ConvertFrom-Json)
    if ($terminalHistory.Count -ne 2 -or $terminalHistory[0].amount -cne '596:31:23.647') { throw 'Terminal applied shift lost seven milliseconds on history serialization.' }
    $null = Shift-Undo $baseTiming @(0,0,0)
    $terminalReopen = Shift-Open
    if ($terminalReopen.settings.time -ne 2147483647 -or $terminalReopen.controls.timeInput.text -cne '596:31:23.647') { throw 'Terminal preference was reparsed through centisecond control text on reopen.' }
    Resample-Click 'clear'
    $null = Wait-State { param($s) $s.history_count -eq 0 }
    $null = Shift-Close 'cancel'
    $result.assertions += 'Terminal 2147483647ms history restores numerically, applies exact backward selected-row clipping, serializes all seven terminal milliseconds and reopens without text reparse; Undo preserves complete unrelated events'

    $bad = '[{"filename":"valid.ass","amount":"0:00:01.00","is by time":true,"is backward":false,"fields":0,"mode":0,"selection":[]},{"amount":null}]'
    [IO.File]::WriteAllText($historyPath, $bad)
    Resample-Click 'shift'
    $loadText = 'Shift history could not be loaded. It will not be overwritten. Clear history to start a new history file.'
    $loadMessage = Shift-HistoryMessage $loadText 0
    Shift-Assert $loadMessage $baseTiming $false $true $false @(0,0,0)
    if ($loadMessage.history_count -ne 0) { throw 'Malformed second record published a partial history list.' }
    $null = Shift-DismissHistoryMessage 0
    Shift-Time '0:00:01.25'; Resample-Click 'forward'; Resample-Click 'selected'; Resample-Click 'both'
    $protected = Shift-Close
    Shift-Assert $protected $selectedTiming $true $false $true @(0,0,0)
    if ([IO.File]::ReadAllText($historyPath) -cne $bad) { throw 'Valid subtitle processing overwrote unreadable history.' }
    $null = Shift-Undo $baseTiming @(0,0,0)
    Resample-Click 'shift'
    $null = Shift-HistoryMessage $loadText 1
    $null = Shift-DismissHistoryMessage 1
    Resample-Click 'clear'
    $null = Wait-State { param($s) $s.history_count -eq 0 -and !(Test-Path -LiteralPath $historyPath) }
    if (Test-Path -LiteralPath $historyPath) { throw 'Explicit Clear did not remove the malformed history file.' }
    Shift-Time '0:00:01.25'; Resample-Click 'forward'; Resample-Click 'selected'; Resample-Click 'both'
    $recovered = Shift-Close
    Shift-Assert $recovered $selectedTiming $true $false $true @(0,0,0)
    $saved = [IO.File]::ReadAllText($historyPath)
    $savedEntries = @($saved | ConvertFrom-Json)
    if ($savedEntries.Count -ne 1 -or $savedEntries[0].amount -cne '0:00:01.25') { throw 'Explicit Clear did not restore canonical history recording.' }
    $null = Shift-Undo $baseTiming @(0,0,0)
    $lock = [IO.File]::Open($historyPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $null = Shift-Open
        Resample-Click 'accept'
        $writeMessage = Shift-HistoryMessage 'Subtitles were shifted, but shift history could not be saved.' 2
        Shift-Assert $writeMessage $selectedTiming $true $false $true @(0,0,0)
        if ([IO.File]::ReadAllText($historyPath) -cne $saved) { throw 'Failed atomic history replacement changed the old file.' }
        if (@(Get-ChildItem -LiteralPath (Split-Path $historyPath) -Filter 'shift_history_tmp_*.json' -File).Count) { throw 'Failed history finalization left its temporary output behind.' }
        $null = Shift-DismissHistoryMessage 2
        $null = Wait-State { param($s) !$s.shift_open -and !$s.shift_pending -and $s.owner_enabled }
    } finally { $lock.Dispose() }
    if ([IO.File]::ReadAllText($historyPath) -cne $saved) { throw 'Write failure was reported but the original history was not preserved.' }
    $null = Shift-Undo $baseTiming @(0,0,0)
    $null = Shift-Open
    Resample-Click 'clear'
    $null = Wait-State { param($s) $s.history_count -eq 0 }
    $null = Shift-Close 'cancel'
    $result.assertions += 'Actual SDK history load warnings block only the current modal processor; malformed second records publish no partial list, valid processing preserves the unreadable file and explicit Clear restores recording'
    $result.assertions += 'A real readable file lock rejects atomic history replacement; the SDK save-error message appears after exact subtitle commit without rollback, preserves the old history and returns to normal owner/Undo operation'

    $null = Shift-Open
    Shift-Key '!KeyPress:F4'; $null = Wait-State { param($s) $s.clipboard_seed -eq 3 }
    Shift-Key '!KeyPress:Ctrl+V'
    $null = Wait-State { param($s) $s.controls.timeInput.text -ceq '596:31:05.64' }
    Resample-Click 'byTime'; Resample-Click 'forward'; Resample-Click 'all'; Resample-Click 'both'
    $overflowBefore = Wait-State { param($s) $s.settings.time -eq 2147465640 -and $s.controls.accept.enabled -and $s.geometry_ready }
    Shift-Assert $overflowBefore $baseTiming $false $true $false @(0,0,0)
    if ($overflowBefore.history_count -ne 0 -or (Test-Path -LiteralPath $historyPath)) { throw 'Late-row overflow did not begin with clear shift history.' }
    if ([long]2147465640 + 16000 -gt [int]::MaxValue -or [long]2147465640 + 17000 -gt [int]::MaxValue -or
        [long]2147465640 + 20000 -ne 2147485640 -or [long]2147465640 + 20000 -le [int]::MaxValue) { throw 'Independent late-row overflow arithmetic is invalid.' }
    Resample-Click 'accept'
    $errorText = 'Shifted time exceeds the signed integer range'
    $overflow = Wait-State { param($s) $s.message_open -and $s.targets.message_ok -and $s.geometry_ready -and $s.errors.Count -eq 1 }
    Shift-Assert $overflow $baseTiming $false $true $false @(0,0,0) @($errorText)
    if ($overflow.message_title -cne 'Invalid timing' -or $overflow.message_text -cne $errorText -or !$overflow.message_shift_owned -or
        !$overflow.shift_open -or $overflow.shift_enabled -or $overflow.owner_enabled -or $overflow.message_returned -ne 3 -or
        $overflow.revision -ne $overflowBefore.revision -or $overflow.history_count -ne 0 -or (Test-Path -LiteralPath $historyPath) -or
        $overflow.generation -ne $overflowBefore.generation -or $overflow.targets.timeInput -or
        $overflow.controls.timeInput.text -cne '596:31:05.64' -or $overflow.settings.time -ne 2147465640 -or
        !$overflow.settings.by_time -or $overflow.settings.backward -or $overflow.settings.mode -ne 0 -or $overflow.settings.fields -ne 0) {
        throw 'Late-row overflow lost original dialog/input, exact callback, atomic document/history or modal owner state.'
    }
    $target = $overflow.targets.message_ok
    $id = Window-Id $false $target.bounds $target.window_title
    $null = Request 'IO' $id '!KeyPress:F10'
    $captured = Wait-State { param($s) $s.message_capture_error -or $s.message_captures.Count -eq 4 }
    if ($captured.message_capture_error) { throw $captured.message_capture_error }
    $dismissed = Shift-DismissHistoryMessage 3
    if (!$dismissed.shift_open -or !$dismissed.shift_enabled -or $dismissed.owner_enabled -or
        $dismissed.generation -ne $overflowBefore.generation -or $dismissed.controls.timeInput.text -cne '596:31:05.64' -or
        $dismissed.targets.timeInput.window_id -cne $overflowBefore.targets.timeInput.window_id -or $dismissed.revision -ne $overflowBefore.revision) {
        throw 'Dismissing the rejection did not restore the same original native dialog and draft.'
    }
    Resample-Click 'timeInput'
    Shift-Key '!KeyPress:F7'; $null = Wait-State { param($s) $s.clipboard_seed -eq 1 }
    Shift-Key '!KeyPress:Ctrl+V'
    $null = Wait-State { param($s) $s.controls.timeInput.text -ceq '0:00:01.25' }
    $corrected = Shift-Close
    $allTiming = @(@(2250,5250),@(6250,9250),@(10250,13250),@(14250,17250),@(18250,21250))
    Shift-Assert $corrected $allTiming $true $false $true @(0,0,0) @($errorText)
    $correctedHistory = @(Get-Content -LiteralPath $historyPath -Raw | ConvertFrom-Json)
    if ($corrected.revision -ne ($overflowBefore.revision + 1) -or $corrected.history_count -ne 1 -or $correctedHistory.Count -ne 1 -or
        $correctedHistory[0].amount -cne '0:00:01.25' -or !$correctedHistory[0].'is by time' -or $correctedHistory[0].'is backward' -or
        $correctedHistory[0].mode -ne 0 -or $correctedHistory[0].fields -ne 0) { throw 'Correcting the retained overflow dialog did not succeed exactly once.' }
    $null = Shift-Undo $baseTiming @(0,0,0) @($errorText)
    Resample-Key 'shift' '!KeyPress:Ctrl+Y'
    $correctedRedo = Wait-State { param($s) $s.can_undo -and !$s.can_redo -and $s.modified }
    Shift-Assert $correctedRedo $allTiming $true $false $true @(0,0,0) @($errorText)
    $null = Shift-Undo $baseTiming @(0,0,0) @($errorText)
    $result.assertions += 'All-mode forward 2147465640ms fails only at the last end (2147485640ms) after earlier valid calculations; exact callback error leaves complete document/revision/history/Undo/Redo and original native input intact, same-dialog correction commits once and Undo/Redo returns baseline'
    $result.assertions += 'Overflow error BMP is actual SDK-hosted fixture observation routing owned by the retained Shift Times window, not proof of production application error presentation'

}
