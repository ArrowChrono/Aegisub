function Export-WaitState([scriptblock] $ExportPredicate) {
    return Wait-State {
        param($s)
        $failure = Join-Path $outputPath 'fixture-result.txt'
        if (Test-Path -LiteralPath $failure) {
            $text = Read-SharedText $failure
            if ($text -match '^STATUS failed') { throw $text }
        }
        return & $ExportPredicate $s
    }
}
function Export-WindowId($Target) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected actual native multi-window Controls.' }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { [string]$_.windowId -ceq [string]$Target.window_id })
    if ($matches.Count -eq 0) { return $null }
    if ($matches.Count -ne 1 -or !$matches[0].composition -or $matches[0].title -cne $Target.window_title) { throw 'Actual native host ID/title did not uniquely match the observed hosted target.' }
    $pending = [Collections.Generic.Stack[object]]::new()
    $pending.Push($matches[0].composition)
    while ($pending.Count) {
        $node = $pending.Pop(); $b = $node.bounds; $expected = $Target.bounds
        if (($node.control -or $Target.kind -ceq 'composition') -and $b.x1 -eq $expected.x1 -and $b.y1 -eq $expected.y1 -and $b.x2 -eq $expected.x2 -and $b.y2 -eq $expected.y2) { return [string]$matches[0].windowId }
        foreach ($child in $node.children) { $pending.Push($child) }
    }
    return $null
}
function Export-Resolve([string] $Name) {
    $resolved = @{}
    $null = Export-WaitState {
        param($s)
        if (!$s.geometry_ready -or $null -eq $s.targets.$Name) { return $false }
        $target = $s.targets.$Name
        if ($target.center.Count -ne 2) { throw "Actual visible native geometry missing for $Name" }
        $id = Export-WindowId $target
        if (!$id) { return $false }
        $resolved.target = $target; $resolved.id = $id
        return $true
    }
    return $resolved
}
function Export-Click([string] $Name) {
    $resolved = Export-Resolve $Name
    $target = $resolved.target
    $null = Request 'IO' $resolved.id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function Export-NativeCaptionClose {
    $resolved = Export-Resolve 'windowClose'
    $session.CloseExportCaption([long]$resolved.target.native_handle)
    [ordered]@{pid=$session.Process.Id;native_handle=$resolved.target.native_handle;title='Export';message='WM_SYSCOMMAND';command='SC_CLOSE';owned_desktop_membership=$true;global_input=$false} |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'native-caption-close.json') -Encoding utf8
}
function Export-Key([string] $Name, [string] $Command) {
    $resolved = Export-Resolve $Name
    $null = Request 'IO' $resolved.id $Command
}
function Export-Type([string] $Name, [string] $Text) {
    Export-Click $Name
    Export-Key $Name '!KeyPress:Ctrl+A'
    Export-Key $Name "!Type:$Text"
    $null = Export-WaitState { param($s) $(if ($Name -eq 'fileName') { $s.file_name_text } else { $s.controls.$Name.text }) -ceq $Text }
}
function Export-Capture([string] $Target, [string] $Label) {
    $before=Export-WaitState { param($s) $s.geometry_ready -and $s.targets.$Target }
    Export-Key $Target '!KeyPress:F10'
    $captured=Export-WaitState { param($s) $s.capture_error -or $s.captures.Count -ge $before.captures.Count+1 }
    if ($captured.capture_error -or $captured.captures.Count -ne $before.captures.Count+1) { throw 'Native screenshot capture failed or completed more than once.' }
    $path=$captured.captures[-1]
    if (!(Test-Path -LiteralPath (Join-Path $outputPath $path)) -or (Get-Item -LiteralPath (Join-Path $outputPath $path)).Length -eq 0) { throw 'Native screenshot artifact is absent or empty.' }
    $result.visual_artifacts+=@([ordered]@{label=$Label;path=$path;review='pending root visual inspection'})
}
function Export-AssertErrorModal($State, $Before, [string] $ExpectedText, [int] $PriorMessages=0) {
    if ($State.message_title -cne 'Error exporting subtitles' -or $State.message_text -cne $ExpectedText -or
        !$State.message_open -or !$State.message_request_active -or !$State.targets.message_ok -or $State.targets.message_cancel -or
        $State.owner_enabled -or $State.export_window_enabled -or !$State.export_open -or
        $State.message_created -ne $Before.message_created+$PriorMessages+1 -or $State.message_returned -ne $Before.message_returned+$PriorMessages) {
        throw 'Real writer error modal title/text, exact lifecycle counters or modal owner disabling mismatch.'
    }
}
function Export-AssertOwner($State) {
    foreach ($name in @('path','attachments','transient_fonts_address','revision','can_undo','can_redo','modified','info','styles','events','extradata','event_extradata','event_addresses','rows','ids','active_row','anchor_row','selected_rows','text_selection')) {
        if (($State.$name | ConvertTo-Json -Depth 8 -Compress) -cne ($script:exportBaseline.$name | ConvertTo-Json -Depth 8 -Compress)) { throw "Export changed owner $name" }
    }
    if ($State.errors.Count) { throw 'Export owner reported unexpected errors.' }
}
function Export-Open {
    Export-Click 'fileMenu'
    $null=Export-WaitState { param($s) $s.targets.export }
    Export-Click 'export'
    return Export-WaitState { param($s) $s.export_open -and $s.geometry_ready -and !$s.owner_enabled }
}
function Export-Save([string] $Name) {
    $beforeSave=Export-WaitState { param($s) $s.export_open -and !$s.file_open -and !$s.message_open }
    Export-Click 'accept'
    $null=Export-WaitState { param($s) $s.file_open -and $s.targets.fileName -and $s.targets.fileSave }
    Export-Type 'fileName' $Name
    Export-Click 'fileSave'
    $save=Export-WaitState { param($s) !$s.file_open -or ($s.message_open -and $s.geometry_ready -and ($s.targets.message_ok -or $s.targets.message_yes)) }
    if ($save.file_open -and $save.message_open) {
        $expectedDestination=[IO.Path]::GetFullPath($Name,$outputPath)
        $expectedQuestion="Do you want to override the following file(s):`r`n  $expectedDestination"
        if ($save.message_title -cne 'Export subtitles file' -or $save.message_text -cne $expectedQuestion -or
            !$save.targets.message_ok -or !$save.targets.message_cancel -or !$save.message_request_active -or
            $save.owner_enabled -or $save.export_window_enabled -or
            $save.message_created -ne $beforeSave.message_created+1 -or $save.message_returned -ne $beforeSave.message_returned) { throw 'Stock Save overwrite confirmation did not match its exact title/question/filename, OKCancel controls or modal lifecycle.' }
        Export-Click 'message_ok'
        $null=Export-WaitState { param($s) !$s.file_open }
    }
}
function Export-Closed {
    return Export-WaitState { param($s) !$s.export_open -and !$s.export_pending -and $s.owner_enabled }
}
function Export-AssertEvents([string] $Name, [string[]] $Expected) {
    $text=[IO.File]::ReadAllText((Join-Path $outputPath $Name),[Text.Encoding]::UTF8)
    $events=@($text -split '\r?\n' | Where-Object { $_ -cmatch '^(Dialogue|Comment):' })
    if (($events -join "`n") -cne ($Expected -join "`n")) { throw "Independent complete event/tag literal mismatch: $Name" }
}
function Export-SelectUtf16 {
    $before=Export-WaitState { param($s) $s.export_open -and $s.targets.encoding }
    $index=[Array]::IndexOf([string[]]$before.encoding_choices,'Unicode (UTF-16)')
    if ($index -lt 0) { throw 'Actual charset choices lack generic UTF-16.' }
    Export-Click 'encoding'
    $charsetTarget=@{}
    $null=Export-WaitState {
        param($s)
        if (!$s.geometry_ready -or !$s.targets.encodingUtf16) { return $false }
        $expectedTarget=$s.targets.encodingUtf16
        $tree=(Request 'Controls') | ConvertFrom-Json
        $hosts=@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups)
        $matchingHosts=@($hosts | Where-Object { [string]$_.windowId -ceq [string]$expectedTarget.window_id -and $_.title -ceq $expectedTarget.window_title })
        if ($matchingHosts.Count -ne 1) { return $false }
        $rows=[Collections.Generic.List[object]]::new()
        $queue=[Collections.Generic.Stack[object]]::new();$queue.Push($matchingHosts[0].composition)
        while ($queue.Count) {
            $node=$queue.Pop()
            if ($node.control -ceq 'ListItemBackground') { $rows.Add($node) }
            foreach ($child in $node.children) { $queue.Push($child) }
        }
        $wanted=[Collections.Generic.List[object]]::new()
        foreach ($row in $rows) {
            $labels=[Collections.Generic.Stack[object]]::new();$labels.Push($row)
            $hasLabel=$false
            while ($labels.Count) {
                $label=$labels.Pop()
                if ($label.elementText -ceq 'Unicode (UTF-16)') { $hasLabel=$true }
                foreach ($child in $label.children) { $labels.Push($child) }
            }
            if ($hasLabel) { $wanted.Add($row) }
        }
        if ($wanted.Count -ne 1) { return $false }
        $bounds=$wanted[0].bounds;$expected=$expectedTarget.bounds
        if ($bounds.x1 -ne $expected.x1 -or $bounds.y1 -ne $expected.y1 -or $bounds.x2 -ne $expected.x2 -or $bounds.y2 -ne $expected.y2) { return $false }
        foreach ($row in $rows) {
            if ([object]::ReferenceEquals($row,$wanted[0])) { continue }
            $other=$row.bounds
            if ([Math]::Min($bounds.x2,$other.x2)-gt [Math]::Max($bounds.x1,$other.x1) -and [Math]::Min($bounds.y2,$other.y2)-gt [Math]::Max($bounds.y1,$other.y1)) { return $false }
        }
        $latestFile=Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File | Sort-Object Name -Descending | Select-Object -First 1
        $latest=(Read-SharedText $latestFile.FullName) | ConvertFrom-Json
        $fresh=$latest.targets.encodingUtf16
        if (!$fresh -or ($fresh | ConvertTo-Json -Depth 4 -Compress) -cne ($expectedTarget | ConvertTo-Json -Depth 4 -Compress)) { return $false }
        $charsetTarget.id=$expectedTarget.window_id;$charsetTarget.center=$expectedTarget.center
        return $true
    }
    $null=Request 'IO' $charsetTarget.id "!LeftClick:$($charsetTarget.center[0]),$($charsetTarget.center[1])"
    return Export-WaitState { param($s) $s.controls.encoding.selected_index -eq $index -and $s.controls.encoding.text -ceq 'Unicode (UTF-16)' }
}
function Export-PreferenceBoundaries {
    $before=Export-Open
    Export-Click 'none'
    $null=Export-SelectUtf16
    Export-Capture 'encoding' 'Unchecked compact form before ordinary Cancel'
    Export-Click 'cancel'
    $cancelled=Export-Closed; Export-AssertOwner $cancelled
    if ($cancelled.export_filters -cne 'Automation sentinel' -or $cancelled.export_encoding -cne 'Unicode (UTF-8)' -or $cancelled.outcome -cne 'cancelled' -or $cancelled.file_created -ne $before.file_created) { throw 'Ordinary Cancel did not retain filter membership alone without Save/history/charset side effects.' }
    $reopened=Export-Open
    if (($reopened.filters.checked -join ',') -cne 'False,False' -or $reopened.controls.encoding.text -cne 'Unicode (UTF-8)') { throw 'Ordinary Cancel preferences were not restored on fresh open.' }
    Export-Click 'all'
    $null=Export-SelectUtf16
    Export-NativeCaptionClose
    $closed=Export-Closed; Export-AssertOwner $closed
    if ($closed.export_filters -cne 'Transform Framerate|Fix Styles|Automation sentinel' -or $closed.export_encoding -cne 'Unicode (UTF-8)' -or $closed.outcome -ceq 'exported' -or $closed.file_created -ne $before.file_created) { throw 'Native caption Close changed encoding/output/history or lost checked filters.' }
    $reopened=Export-Open
    if (($reopened.filters.checked -join ',') -cne 'True,True' -or $reopened.controls.encoding.text -cne 'Unicode (UTF-8)') { throw 'Native Close preferences were not restored on fresh open.' }
    $null=Export-SelectUtf16
    Export-Click 'accept'
    $null=Export-WaitState { param($s) $s.file_open -and $s.targets.fileCancel }
    Export-Click 'fileCancel'
    $picker=Export-WaitState { param($s) $s.export_open -and !$s.file_open -and $s.outcome -ceq 'save-cancelled' }
    Export-AssertOwner $picker
    if ($picker.export_encoding -cne 'Unicode (UTF-8)' -or $picker.controls.encoding.text -cne 'Unicode (UTF-16)' -or $picker.file_created -ne $before.file_created+1 -or $picker.file_returned -ne $before.file_returned+1) { throw 'Save picker Cancel persisted the changed charset or lost the open dialog draft.' }
    Export-Click 'cancel'
    $closed=Export-Closed; Export-AssertOwner $closed
    if ($closed.export_encoding -cne 'Unicode (UTF-8)' -or $closed.export_filters -cne 'Transform Framerate|Fix Styles|Automation sentinel') { throw 'Cancel after canceled Save changed final charset/filter preferences.' }
    $result.assertions+='Ordinary Cancel and actual native caption Close persist checked filters only; fresh dialogs restore membership and original charset; changed-charset Save picker Cancel keeps draft open without preferences/history mutation'
}
function Export-EbuType([string] $Name, [string] $Text) {
    Export-Click $Name
    Export-Key $Name '!KeyPress:Ctrl+A'
    Export-Key $Name '!KeyPress:Backspace'
    if ($Text.Length) { Export-Key $Name "!Type:$Text" }
    return Export-WaitState { param($s) $s.ebu_controls.$Name.text -ceq $Text }
}
function Export-EbuCancelBoundary {
    $before=Export-Open
    Export-Save 'ebu-cancel.stl'
    $opened=Export-WaitState { param($s) $s.ebu_open -and $s.geometry_ready -and $s.targets.ebuAccept }
    if ($opened.owner_enabled -or $opened.export_window_enabled -or !$opened.ebu_controls.ebuAccept.enabled -or
        $opened.ebu_controls.ebuTimecode.text -cne '00:00:00:00' -or $opened.ebu_controls.ebuLength.text -cne '42') { throw 'EBU modal ownership, seeded offset/length or confirmation state mismatch.' }
    Export-Capture 'ebuTimecode' 'EBU options initial form'
    $null=Export-EbuType 'ebuTimecode' '00:00:x0:00'
    $null=Export-WaitState { param($s) !$s.ebu_controls.ebuAccept.enabled }
    $null=Export-EbuType 'ebuTimecode' '99:99:99:99'
    $null=Export-WaitState { param($s) $s.ebu_controls.ebuAccept.enabled }
    foreach ($invalid in @('9','100','42.5')) {
        $null=Export-EbuType 'ebuLength' $invalid
        $null=Export-WaitState { param($s) !$s.ebu_controls.ebuAccept.enabled }
    }
    $null=Export-EbuType 'ebuLength' ''
    $null=Export-WaitState { param($s) $s.ebu_controls.ebuAccept.enabled }
    $null=Export-EbuType 'ebuLength' '99'
    foreach ($group in @(@('ebuTv',6),@('ebuEncoding',6),@('ebuWrap',4),@('ebuDisplay',3))) {
        $prefix=[string]$group[0];$count=[int]$group[1]
        for ($i=0;$i -lt $count;$i++) {
            Export-Click "$prefix$i"
            $null=Export-WaitState {
                param($s)
                $selected=@(0..($count-1) | Where-Object { $s.ebu_controls."$prefix$_".selected })
                return $selected.Count -eq 1 -and $selected[0] -eq $i
            }
        }
    }
    Export-Click 'ebuInclusive'; Export-Click 'ebuAlignments'
    Export-Capture 'ebuLength' 'EBU changed choices before cancellation'
    Export-Click 'ebuCancel'
    $cancelled=Export-Closed; Export-AssertOwner $cancelled
    if ($cancelled.outcome -cne 'cancelled' -or $cancelled.ebu_open -or
        ($cancelled.ebu_preferences -join ',') -cne ($before.ebu_preferences -join ',') -or
        (Test-Path -LiteralPath (Join-Path $outputPath 'ebu-cancel.stl'))) { throw 'EBU Cancel changed saved settings, produced output or retained a modal owner.' }
    $result.assertions+='EBU native options: all radio choices are exclusive, strict timecode and NumericSpinner validation, modal ownership and cancellation without preference/output/history changes'
}
function Export-EbuAcceptedBoundary {
    $null=Export-Open
    Export-Click 'none'
    Export-Save 'ebu-accepted.stl'
    $null=Export-WaitState { param($s) $s.ebu_open -and $s.targets.ebuLength }
    Export-Click 'ebuTv2'; Export-Click 'ebuEncoding5'
    $null=Export-EbuType 'ebuTimecode' '00:00:10:03'
    $null=Export-EbuType 'ebuLength' '98'
    Export-Click 'ebuIncrease'
    $null=Export-WaitState { param($s) $s.ebu_controls.ebuLength.text -ceq '99' -and !$s.ebu_controls.ebuIncrease.enabled }
    Export-Click 'ebuDecrease'
    $null=Export-WaitState { param($s) $s.ebu_controls.ebuLength.text -ceq '98' }
    $null=Export-EbuType 'ebuLength' '10'
    $null=Export-WaitState { param($s) !$s.ebu_controls.ebuDecrease.enabled }
    Export-Key 'ebuLength' '!KeyPress:Up'
    $null=Export-WaitState { param($s) $s.ebu_controls.ebuLength.text -ceq '11' }
    $null=Export-EbuType 'ebuLength' ''
    Export-Capture 'ebuTimecode' 'EBU accepted nonzero offset and clear-to-default length'
    Export-Click 'ebuAccept'
    $accepted=Export-Closed; Export-AssertOwner $accepted
    if ($accepted.outcome -cne 'exported' -or ($accepted.ebu_preferences -join ',') -cne '2,5,42,1,0,1,1,0,0,10,3') { throw 'EBU confirmation did not persist actual choices and clear-to-42 default.' }
    $bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath 'ebu-accepted.stl'))
    if ($bytes.Length -lt 1152 -or ($bytes.Length-1024)%128 -ne 0) { throw 'EBU output has no complete TTI block.' }
    $header=[ordered]@{dfc=[Text.Encoding]::ASCII.GetString($bytes,3,8);cct=[Text.Encoding]::ASCII.GetString($bytes,12,2);mnc=[Text.Encoding]::ASCII.GetString($bytes,251,2);tcp=[Text.Encoding]::ASCII.GetString($bytes,256,8);tcf=[Text.Encoding]::ASCII.GetString($bytes,264,8)}
    if ($header.dfc -cne 'STL25.01' -or $header.cct -cne 'U8' -or $header.mnc -cne '42' -or $header.tcp -cne '00001003' -or $header.tcf -cne '00001103') { throw 'EBU critical header fields do not reflect confirmed standard, encoding, length or nonzero frame offset.' }
    $blocks=@()
    for($pos=1024;$pos -lt $bytes.Length;$pos+=128) {
        $end=$pos+16;while($end -lt $pos+128 -and $bytes[$end] -ne 0x8f){$end++}
        $lineEnd=[Array]::IndexOf($bytes,[byte]0x8a,$pos+16,$end-$pos-16)
        if($lineEnd -lt 0){$lineEnd=$end}
        $blocks+=@([ordered]@{sn=[int]$bytes[$pos+1]+256*[int]$bytes[$pos+2];tci=($bytes[($pos+5)..($pos+8)] -join ':');tco=($bytes[($pos+9)..($pos+12)] -join ':');text_prefix=[Text.Encoding]::UTF8.GetString($bytes,$pos+16,$lineEnd-$pos-16)})
    }
    $first=@($blocks | Where-Object sn -eq 0);$last=@($blocks | Where-Object sn -eq 4)
    if ($first.Count -ne 1 -or $first[0].tci -cne '0:0:11:3' -or $first[0].tco -cne '0:0:12:2' -or !$first[0].text_prefix.StartsWith('Hello Ω') -or
        $last.Count -ne 1 -or $last[0].tci -cne '0:0:16:3' -or $last[0].tco -cne '0:0:17:2' -or !$last[0].text_prefix.Contains('Final word') -or
        @($blocks | Where-Object { $_.text_prefix.Contains('comment café') }).Count) { throw 'EBU first/final cue timing, Unicode text or comment exclusion mismatch.' }
    [ordered]@{header=$header;selected_cues=@($first[0],$last[0])} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'ebu-critical-fields.json') -Encoding utf8
    $null=Export-Open
    Export-Save 'ebu-too-long.stl'
    $reopened=Export-WaitState { param($s) $s.ebu_open -and $s.targets.ebuAccept }
    if ($reopened.ebu_controls.ebuTimecode.text -cne '00:00:10:03' -or $reopened.ebu_controls.ebuLength.text -cne '42' -or !$reopened.ebu_controls.ebuTv2.selected -or !$reopened.ebu_controls.ebuEncoding5.selected) { throw 'Fresh EBU dialog did not restore confirmed settings.' }
    Export-Click 'ebuWrap2'
    $null=Export-EbuType 'ebuLength' '10'
    Export-Click 'ebuAccept'
    $failed=Export-WaitState { param($s) $s.message_open -and $s.targets.message_ok }
    if ($failed.message_title -cne 'Error exporting subtitles' -or $failed.message_text -cne 'Line over maximum length: Plain 日本語' -or
        ($failed.ebu_preferences -join ',') -cne '2,5,10,2,0,1,1,0,0,10,3' -or (Test-Path -LiteralPath (Join-Path $outputPath 'ebu-too-long.stl'))) { throw 'EBU conversion failure did not retain confirmed options before output or expose the actual writer error.' }
    Export-Capture 'message_ok' 'EBU confirmed settings retained after conversion failure'
    Export-Click 'message_ok'
    $closed=Export-Closed;Export-AssertOwner $closed
    $null=Export-Open;Export-Click 'all';Export-Click 'cancel';$null=Export-Closed
    $result.assertions+='EBU real native confirmation, bounded mouse/keyboard stepping and clear-to42; nonzero frame offset and Unicode critical STL fields; settings restore and persist before actual conversion failure'
}
function Export-Scenario {
    if ($Transport -ne 'http') { throw 'Export representative scenario requires actual HTTP.' }
    $result.visual_artifacts=@()
    $script:exportBaseline=Export-WaitState { param($s) !$s.export_open -and $s.geometry_ready -and $s.targets.fileMenu }
    Export-PreferenceBoundaries
    Export-EbuCancelBoundary
    Export-EbuAcceptedBoundary
    $initial=Export-Open
    if ($initial.controls.input.text -cne '23.976' -or $initial.controls.variable.enabled -or $initial.controls.fromVideo.enabled) { throw 'Production unloaded Workspace defaults mismatch.' }
    if ($script:exportBaseline.path -cne 'export-input.ass' -or $script:exportBaseline.attachments.Count -ne 1 -or !$script:exportBaseline.attachments[0].Contains('owner-only.bin')) { throw 'Real loaded owner path/attachment fixture absent.' }
    if (($initial.filters.name -join '|') -cne 'Transform Framerate|Fix Styles' -or ($initial.filters.checked -join ',') -cne 'True,True') { throw 'Initial built-in registry priority/membership mismatch.' }
    Export-Click 'none'; Export-Click 'all'; Export-Click 'filterFirst'; Export-Click 'down'
    $ordered=Export-WaitState { param($s) ($s.filters.name -join '|') -ceq 'Fix Styles|Transform Framerate' }
    Export-Type 'input' '50'; Export-Type 'output' '25'; Export-Click 'constant'
    Export-Capture 'input' 'CFR filters and framerate form'
    Export-Click 'accept'
    $null=Export-WaitState { param($s) $s.file_open -and $s.targets.fileCancel }
    Export-Click 'fileCancel'
    $cancelledPicker=Export-WaitState { param($s) $s.export_open -and !$s.file_open -and $s.outcome -ceq 'save-cancelled' }
    Export-AssertOwner $cancelledPicker
    if ($cancelledPicker.export_encoding -cne 'Unicode (UTF-8)') { throw 'Canceled picker changed encoding.' }
    Export-Save 'transformed.ass'
    $ass=Export-Closed; Export-AssertOwner $ass
    if ($ass.outcome -cne 'exported' -or $ass.writer_fps -ne 50 -or ($ass.applied_filters -join '|') -cne 'Fix Styles|Transform Framerate' -or $ass.export_filters -cne 'Fix Styles|Transform Framerate|Automation sentinel') { throw 'Actual pipeline order/opaque preferences/outcome mismatch.' }
    $text=[IO.File]::ReadAllText((Join-Path $outputPath 'transformed.ass'),[Text.Encoding]::UTF8)
    $expected=@(
      'Dialogue: 0,0:00:00.49,0:00:01.49,Default,Alice,0,0,0,,{\move(10,20,30,40,50,450)\fad(70,110)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:00.99,0:00:01.99,Accent,Bob,0,0,0,,{\k11}ka{\kt25\kf16}ra',
      'Comment: 0,0:00:01.25,0:00:01.75,Default,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:01.99,0:00:02.49,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:02.49,0:00:02.99,Default,,0,0,0,,',
      'Dialogue: 0,0:00:02.99,0:00:03.49,Accent,Bob,0,0,0,,{\t(30,210,\bord4)}Final\hword')
    $events=@($text -split '\r?\n' | Where-Object { $_ -cmatch '^(Dialogue|Comment):' })
    if (($events -join "`n") -cne ($expected -join "`n") -or $text.Contains('[Aegisub Project Garbage]') -or $text.Contains('[Aegisub Extradata]')) { throw 'Independent complete transformed ASS literal oracle or ExportFile omission contract mismatch.' }
    $result.assertions+='Native filter selection/reorder, input/output CFR transformation, style repair, complete literal tags/events, opaque preferences, ASS ExportFile omission and owner invariants'
    $null=Export-Open
    Export-Type 'input' '50'; Export-Type 'output' '25'; Export-Click 'constant'; Export-Click 'reverse'
    Export-Save 'reverse.ass'
    $reverse=Export-Closed; Export-AssertOwner $reverse
    if ($reverse.outcome -cne 'exported' -or $reverse.writer_fps -ne 25) { throw 'Reverse did not swap actual writer destination FPS.' }
    Export-AssertEvents 'reverse.ass' @(
      'Dialogue: 0,0:00:01.98,0:00:05.98,Default,Alice,0,0,0,,{\move(10,20,30,40,220,1820)\fad(260,420)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:03.98,0:00:07.98,Accent,Bob,0,0,0,,{\k42}ka{\kt102\kf60}ra',
      'Comment: 0,0:00:04.98,0:00:06.98,Default,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:07.98,0:00:09.98,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:09.98,0:00:11.98,Default,,0,0,0,,',
      'Dialogue: 0,0:00:11.98,0:00:13.98,Accent,Bob,0,0,0,,{\t(100,820,\bord4)}Final\hword')
    $null=Export-Open
    Export-Type 'input' '25'; Export-Type 'output' '23.976'; Export-Click 'constant'
    Export-Save 'ntsc.ass'
    $ntsc=Export-Closed; Export-AssertOwner $ntsc
    if ($ntsc.outcome -cne 'exported' -or $ntsc.writer_fps -ne 25) { throw '23.976-to-25 writer destination mismatch.' }
    Export-AssertEvents 'ntsc.ass' @(
      'Dialogue: 0,0:00:00.94,0:00:02.86,Default,Alice,0,0,0,,{\move(10,20,30,40,100,860)\fad(100,220)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:01.90,0:00:03.82,Accent,Bob,0,0,0,,{\k18}ka{\kt46\kf32}ra',
      'Comment: 0,0:00:02.38,0:00:03.34,Default,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:03.82,0:00:04.78,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:04.78,0:00:05.74,Default,,0,0,0,,',
      'Dialogue: 0,0:00:05.74,0:00:06.70,Accent,Bob,0,0,0,,{\t(60,380,\bord4)}Final\hword')
    $null=Export-Open
    Export-Type 'input' '25'; Export-Type 'output' '23.976'; Export-Click 'constant'; Export-Click 'reverse'
    Export-Save 'reverse-ntsc.ass'
    $reverseNtsc=Export-Closed; Export-AssertOwner $reverseNtsc
    if ($reverseNtsc.outcome -cne 'exported' -or [Math]::Abs($reverseNtsc.writer_fps-23.976) -gt 0.0000001 -or ($reverseNtsc.applied_filters -join '|') -cne 'Transform Framerate|Fix Styles') { throw 'Reverse 25-to-23.976 native destination/order mismatch.' }
    Export-AssertEvents 'reverse-ntsc.ass' @(
      'Dialogue: 0,0:00:01.02,0:00:03.11,Default,Alice,0,0,0,,{\move(10,20,30,40,106,940)\fad(148,232)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:02.07,0:00:04.15,Accent,Bob,0,0,0,,{\k22}ka{\kt52\kf33}ra',
      'Comment: 0,0:00:02.61,0:00:03.65,Default,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:04.15,0:00:05.19,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:05.19,0:00:06.24,Default,,0,0,0,,',
      'Dialogue: 0,0:00:06.24,0:00:07.28,Accent,Bob,0,0,0,,{\t(58,433,\bord4)}Final\hword')
    $result.assertions+='Native Reverse 25-to-23.976 complete independent rational-frame ASS event/tag literals and unchanged owner'
    $null=Export-Open
    Export-Type 'input' '25'; Export-Type 'output' '25'; Export-Click 'constant'
    Export-Save 'equal.ass'
    $equal=Export-Closed; Export-AssertOwner $equal
    if ($equal.outcome -cne 'exported' -or $equal.writer_fps -ne 25) { throw 'Equal FPS writer destination mismatch.' }
    Export-AssertEvents 'equal.ass' @(
      'Dialogue: 0,0:00:00.98,0:00:02.98,Default,Alice,0,0,0,,{\move(10,20,30,40,100,900)\fad(140,220)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:01.98,0:00:03.98,Accent,Bob,0,0,0,,{\k22}ka{\kt50\kf32}ra',
      'Comment: 0,0:00:02.50,0:00:03.50,Default,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:03.98,0:00:04.98,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:04.98,0:00:05.98,Default,,0,0,0,,',
      'Dialogue: 0,0:00:05.98,0:00:06.98,Accent,Bob,0,0,0,,{\t(60,420,\bord4)}Final\hword')
    $result.assertions+='Native Reverse and equal-FPS traversal/canonicalization, independent complete multi-block karaoke/timing literals, real owner attachments and filename isolation'
    $reopen=Export-Open
    if (($reopen.filters.name -join '|') -cne 'Transform Framerate|Fix Styles') { throw 'Reopen did not reset priority order.' }
    Export-Click 'none'
    Export-Save 'payload.txt'
    $txt=Export-Closed; Export-AssertOwner $txt
    $oracle=Get-Content -LiteralPath (Join-Path $repo 'tests/fixtures/export/txt-literal-oracle.json') -Raw | ConvertFrom-Json
    $payload=[IO.File]::ReadAllLines((Join-Path $outputPath 'payload.txt'),[Text.Encoding]::UTF8)
    if (!$payload[0].StartsWith($oracle.header_prefix) -or ($payload[1..($payload.Count-1)] -join "`n") -cne ($oracle.expected_payload_lines -join "`n")) { throw 'Independent native TXT writer oracle mismatch.' }
    $result.assertions+='Real TXT writer with independent Unicode/actor/comment/tag-stripping literal oracle'
    $utf16=Export-Open
    $encodingIndex=-1
    for($i=0;$i -lt $utf16.encoding_choices.Count;$i++) { if($utf16.encoding_choices[$i] -match 'UTF-16' -and $utf16.encoding_choices[$i] -notmatch 'BE') { $encodingIndex=$i;break } }
    if($encodingIndex -lt 0) { throw 'Real charset list lacks a UTF-16 output choice.' }
    Export-Click 'encoding'
    Export-Capture 'encodingUtf16' 'Generic UTF-16 native charset dropdown'
    Export-Click 'encodingUtf16'
    $selectedEncoding=Export-WaitState { param($s) $s.controls.encoding.selected_index -eq $encodingIndex -and $s.controls.encoding.text -ceq $utf16.encoding_choices[$encodingIndex] }
    Export-Save 'utf16.txt'
    $encoded=Export-Closed; Export-AssertOwner $encoded
    $bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath 'utf16.txt'))
    if($bytes.Length -lt 2 -or $bytes[0] -ne 254 -or $bytes[1] -ne 255) { throw 'Generic UTF-16 writer lacks literal BE BOM.' }
    $payload=[IO.File]::ReadAllLines((Join-Path $outputPath 'utf16.txt'),[Text.Encoding]::BigEndianUnicode)
    if(($payload[1..($payload.Count-1)] -join "`n") -cne ($oracle.expected_payload_lines -join "`n")) { throw 'UTF-16 decoded writer payload literal mismatch.' }
    $result.assertions+='Real charset dropdown generic UTF-16 output, literal BE BOM and independent complete decoded Unicode payload'
    $null=Export-Open
    Export-Save 'cancelled.sub'
    $null=Export-WaitState { param($s) $s.choice_open -and $s.targets.choiceCancel }
    Export-Click 'choiceCancel'
    $choiceCancel=Export-Closed; Export-AssertOwner $choiceCancel
    if ($choiceCancel.outcome -cne 'cancelled' -or (Test-Path -LiteralPath (Join-Path $outputPath 'cancelled.sub'))) { throw 'Void-return writer FPS cancellation was falsely successful or wrote output.' }
    $null=Export-Open
    Export-Save 'accepted.sub'
    $null=Export-WaitState { param($s) $s.choice_open -and $s.targets.choices -and $s.targets.choiceAccept }
    Export-Click 'choices'
    Export-Key 'choices' '!KeyPress:Home'
    for($i=0;$i -lt 3;$i++) { Export-Key 'choices' '!KeyPress:Down' }
    Export-Click 'choiceAccept'
    $accepted=Export-Closed; Export-AssertOwner $accepted
    if ($accepted.outcome -cne 'exported') { throw 'Actual MicroDVD FPS acceptance did not export.' }
    $micro=[IO.File]::ReadAllLines((Join-Path $outputPath 'accepted.sub'),[Text.Encoding]::Unicode)
    $expectedMicro=@('{1}{1}25.000000','{25}{49}Hello Ω|second','{50}{74}kara|Hello Ω|second','{75}{99}kara','{100}{124}Plain 日本語','{150}{174}Final word')
    if (($micro -join "`n") -cne ($expectedMicro -join "`n")) { throw 'Complete independent MicroDVD overlap/newline/frame literal mismatch.' }
    $result.assertions+='Production unloaded Workspace invokes actual MicroDVD native FPS chooser; Cancel and accepted PAL produce independent complete writer literals'
    $unknownBefore=Export-Open
    Export-Save 'failed.unknown'
    $unknownError=Export-WaitState { param($s) $s.message_open -and $s.targets.message_ok }
    Export-AssertErrorModal $unknownError $unknownBefore 'Subtitle format for extension not found'
    Export-Capture 'message_ok' 'Unknown-format writer error modal'
    Export-Click 'message_ok'
    $failed=Export-Closed; Export-AssertOwner $failed
    if ($failed.message_open -or $failed.message_request_active -or $failed.message_created -ne $unknownBefore.message_created+1 -or $failed.message_returned -ne $unknownBefore.message_returned+1) { throw 'Unknown-format modal did not return and close exactly once.' }
    if ($failed.outcome -cne 'failed' -or (Test-Path -LiteralPath (Join-Path $outputPath 'failed.unknown'))) { throw 'Unknown-format error was not reported as failure.' }
    $lockedTempsBefore=@(Get-ChildItem -LiteralPath $outputPath -File | Where-Object { $_.Name -cmatch '^locked_tmp_[0-9a-f]{8}\.ass$' } | ForEach-Object FullName)
    $lockedPath=Join-Path $outputPath 'locked.ass'
    [IO.File]::WriteAllText($lockedPath,'unwritable sentinel',[Text.Encoding]::UTF8)
    $lock=[IO.File]::Open($lockedPath,[IO.FileMode]::Open,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    try {
        $lockedBefore=Export-Open
        Export-Save 'locked.ass'
        $lockedError=Export-WaitState { param($s) $s.message_open -and $s.targets.message_ok }
        $newLockedTemps=@(Get-ChildItem -LiteralPath $outputPath -File | Where-Object { $_.Name -cmatch '^locked_tmp_[0-9a-f]{8}\.ass$' -and $_.FullName -cnotin $lockedTempsBefore })
        if ($newLockedTemps.Count -ne 1 -or $newLockedTemps[0].Length -eq 0) { throw 'Failed shared rename did not leave exactly one independently observed nonempty temporary ASS.' }
        $sharingViolationText=$script:exportBaseline.sharing_violation_message
        if([string]::IsNullOrWhiteSpace($sharingViolationText)) {throw 'Native sharing-violation message oracle is missing.'}
        [ordered]@{expected_win32_code=32;expected_message=$sharingViolationText;actual_message=$lockedError.message_text} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'locked-error-oracle.json') -Encoding utf8NoBOM
        Export-AssertErrorModal $lockedError $lockedBefore $sharingViolationText 1
        Export-Capture 'message_ok' 'Exclusive-file writer error modal'
        Export-Click 'message_ok'
        $unwritable=Export-Closed; Export-AssertOwner $unwritable
        if ($unwritable.message_open -or $unwritable.message_request_active -or $unwritable.message_created -ne $lockedBefore.message_created+2 -or $unwritable.message_returned -ne $lockedBefore.message_returned+2) { throw 'Overwrite and unwritable modals did not each return and close exactly once.' }
        if ($unwritable.outcome -cne 'failed') { throw 'Real exclusive-file destination failure was falsely successful.' }
    } finally { $lock.Dispose() }
    if ([IO.File]::ReadAllText($lockedPath) -cne 'unwritable sentinel') { throw 'Failed writer changed locked destination bytes.' }
    $result.assertions+='Real unwritable exclusive-file destination, stock error dialog, unchanged sentinel and owner'
    Export-Click 'startDraft'; Export-Key 'startDraft' '!KeyPress:Ctrl+A'; Export-Key 'startDraft' '!Type:0:00:06.00'
    $invalid=Export-WaitState { param($s) $s.draft -and !$s.export_enabled -and $s.start_text -ceq '0:00:06.00' }
    Export-AssertOwner $invalid
    Export-Click 'fileMenu'
    $blocked=Export-WaitState { param($s) $s.targets.export -and !$s.export_enabled }
    Export-Click 'export'
    $blocked=Export-WaitState { param($s) !$s.export_open -and !$s.export_pending -and $s.draft -and !$s.export_enabled }
    Export-AssertOwner $blocked
    if ($blocked.file_created -ne $invalid.file_created) { throw 'Invalid ordered timing draft opened Save.' }
    Export-Key 'startDraft' '!KeyPress:Esc'
    Export-Click 'startDraft'; Export-Key 'startDraft' '!KeyPress:Ctrl+A'; Export-Key 'startDraft' ("!Type:"+$script:exportBaseline.start_text)
    $restoredDraft=Export-WaitState { param($s) !$s.draft -and $s.export_enabled -and $s.start_text -ceq $script:exportBaseline.start_text }
    Export-AssertOwner $restoredDraft
    Export-Click 'startDraft'; Export-Key 'startDraft' '!KeyPress:Ctrl+A'; Export-Key 'startDraft' '!Type:0:00:04.25'
    $draft=Export-WaitState { param($s) $s.draft -and $s.export_enabled -and $s.start_text -ceq '0:00:04.25' }
    Export-AssertOwner $draft
    $null=Export-Open
    Export-Click 'none'
    Export-Save 'draft.ass'
    $committed=Export-Closed
    if ($committed.outcome -cne 'exported' -or $committed.draft -or !$committed.can_undo -or !$committed.modified -or $committed.revision -le $draft.revision) { throw 'Valid pending draft was not committed through real owner history.' }
    $draftEvents=@(
      'Dialogue: 0,0:00:01.00,0:00:03.00,Missing,Alice,0,0,0,,{\move(10,20,30,40,00100,00900)\fad(120,220)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:04.25,0:00:05.00,Accent,Bob,0,0,0,,{\k020}ka{\kt50\kf30}ra',
      'Comment: 0,0:00:02.50,0:00:03.50,Missing,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:04.25,0:00:05.00,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:05.00,0:00:06.00,Default,,0,0,0,,',
      'Dialogue: 0,0:00:06.00,0:00:07.00,Accent,Bob,0,0,0,,{\t(050,0400,\bord4)}Final\hword')
    Export-AssertEvents 'draft.ass' $draftEvents
    if (($committed.events -join "`n") -cne ($draftEvents -join "`n")) { throw 'Export snapshot differs from independently specified committed draft owner.' }
    foreach ($name in @('path','attachments','transient_fonts_address','info','styles','extradata','event_extradata','event_addresses','rows','ids','active_row','anchor_row','selected_rows','text_selection')) {
        if (($committed.$name | ConvertTo-Json -Depth 8 -Compress) -cne ($script:exportBaseline.$name | ConvertTo-Json -Depth 8 -Compress)) { throw "Draft export changed unrelated owner $name" }
    }
    Export-Key 'startDraft' '!KeyPress:Ctrl+Z'
    $undone=Export-WaitState { param($s) !$s.can_undo -and $s.can_redo -and !$s.modified }
    if (($undone.events -join "`n") -cne ($script:exportBaseline.events -join "`n")) { throw 'Undo did not restore the committed timing draft content.' }
    $result.assertions+='Invalid ordered owner timing draft blocks native Export/Save; valid disjoint-selection draft commits before snapshot, complete literal owner/output and real Undo restoration'
    $script:exportBaseline=$undone
    Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/media-seek/vfr-opus.mkv') -Destination (Join-Path $outputPath 'export-vfr.mkv')
    if ((Get-FileHash -LiteralPath (Join-Path $outputPath 'export-vfr.mkv') -Algorithm SHA256).Hash -cne 'C7765D5EB4A433DC66A584B08287A4B5897EB58DC3E55CFE18BE6483E0D8ED01') { throw 'Actual VFR media fixture identity mismatch.' }
    Export-Click 'videoMenu'
    $null=Export-WaitState { param($s) $s.targets.videoOpen }
    Export-Click 'videoOpen'
    $null=Export-WaitState { param($s) $s.file_open -and $s.targets.fileName -and $s.targets.fileOpen }
    Export-Type 'fileName' 'export-vfr.mkv'
    Export-Click 'fileOpen'
    $loaded=Export-WaitState { param($s) !$s.file_open -and $s.video_loaded -and !$s.video_opening -and $s.video_vfr -and $s.video_generation -gt 0 }
    $pts=@(0..63 | ForEach-Object { 200*[Math]::Floor($_/4)+@(0,20,80,120)[$_%4] })
    if ($loaded.video_frames -ne 64 -or !$loaded.video_provider -or ($loaded.video_pts -join ',') -cne ($pts -join ',') -or [Math]::Abs($loaded.video_fps-20.1923076923077) -gt 0.0001) { throw 'Real provider published VFR table/count/average mismatch.' }
    Export-AssertOwner $loaded
    $resolution=Export-WaitState {param($s) $s.choice_open -and $s.targets.choices -and $s.targets.choiceAccept }
    if($resolution.owner_enabled -or $resolution.choice_title -cne 'LayoutRes not set' -or ($resolution.choice_items -join "`n") -cne "Set to video resolution`nNot now" -or $resolution.choice_selected -ne 0) {throw 'Loaded VFR video did not expose the expected modal LayoutRes choice.'}
    Export-Click 'choices';Export-Key 'choices' '!KeyPress:End'
    $null=Export-WaitState {param($s) $s.choice_open -and $s.choice_selected -eq 1 }
    Export-Capture 'choiceAccept' 'Loaded VFR LayoutRes native Not now selection'
    Export-Click 'choiceAccept'
    $matrix=Export-WaitState {param($s) !$s.choice_open -and $s.owner_enabled -and $s.can_undo -and $s.modified }
    $beforeVideo=$script:exportBaseline
    $script:exportBaseline=$beforeVideo.PSObject.Copy()
    $script:exportBaseline.info=@($beforeVideo.info)+@('YCbCr Matrix: TV.601')
    $script:exportBaseline.revision=$beforeVideo.revision+1
    $script:exportBaseline.can_undo=$true;$script:exportBaseline.can_redo=$false;$script:exportBaseline.modified=$true
    Export-AssertOwner $matrix
    $matrix | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath (Join-Path $outputPath 'vfr-video-property-matrix-only.json') -Encoding utf8NoBOM
    Export-Key 'startDraft' '!KeyPress:Ctrl+Z'
    $restored=Export-WaitState {param($s) $s.revision -eq ($beforeVideo.revision+2) -and !$s.can_undo -and !$s.modified }
    $script:exportBaseline=$beforeVideo.PSObject.Copy()
    $script:exportBaseline.revision=$beforeVideo.revision+2
    $script:exportBaseline.event_addresses=$restored.event_addresses
    Export-AssertOwner $restored
    if(!$restored.video_loaded -or !$restored.video_vfr) {throw 'Undoing the video matrix metadata transaction unloaded the actual VFR source.'}
    $restored | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath (Join-Path $outputPath 'vfr-video-property-undo-restores-owner.json') -Encoding utf8NoBOM
    $result.assertions+='LoadedVfrLayoutResNativeNotNowAndMatrixUndoPreserveExportOwner'
    $null=Export-Open
    Export-Click 'all'
    $vfr=Export-WaitState { param($s) $s.targets.input -and $s.targets.fromVideo -and ($s.filters.checked -join ",") -ceq "True,True" }
    if ($vfr.controls.input.text -cne '20.192' -or !$vfr.controls.variable.enabled -or !$vfr.controls.variable.selected -or $vfr.controls.constant.selected -or !$vfr.controls.fromVideo.enabled) { throw 'Real loaded VFR Export initial routing mismatch.' }
    Export-Type 'input' '7'
    Export-Click 'fromVideo'
    $fromVideo=Export-WaitState { param($s) $s.controls.input.text -ceq '20.1923' }
    Export-AssertOwner $fromVideo
    Export-Type 'input' '25'
    Export-Save 'vfr-transformed.ass'
    $vfrOutput=Export-Closed; Export-AssertOwner $vfrOutput
    if ($vfrOutput.outcome -cne 'exported' -or $vfrOutput.writer_fps -ne 25 -or ($vfrOutput.applied_filters -join '|') -cne 'Transform Framerate|Fix Styles') { throw 'Actual VFR-to-25 writer destination/filter order mismatch.' }
    Export-AssertEvents 'vfr-transformed.ass' @(
      'Dialogue: 0,0:00:00.78,0:00:02.38,Default,Alice,0,0,0,,{\move(10,20,30,40,100,740)\fad(140,180)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:01.58,0:00:03.22,Accent,Bob,0,0,0,,{\k18}ka{\kt42\kf24}ra',
      'Comment: 0,0:00:02.02,0:00:02.82,Default,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:03.22,0:00:04.02,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:04.02,0:00:04.86,Default,,0,0,0,,',
      'Dialogue: 0,0:00:04.86,0:00:05.66,Accent,Bob,0,0,0,,{\t(20,300,\bord4)}Final\hword')
    $vfrText=[IO.File]::ReadAllText((Join-Path $outputPath 'vfr-transformed.ass'),[Text.Encoding]::UTF8)
    if ($vfrText.Contains('[Aegisub Project Garbage]') -or $vfrText.Contains('[Aegisub Extradata]')) { throw 'VFR ExportFile leaked project/extradata sections.' }
    $null=Export-Open
    Export-Click 'all'
    $null=Export-WaitState { param($s) $s.targets.input -and $s.controls.variable.selected -and !$s.controls.reverse.selected }
    Export-Type 'input' '25'
    Export-Click 'reverse'
    $reverseVfr=Export-WaitState { param($s) $s.controls.reverse.selected -and $s.controls.variable.selected -and $s.controls.input.text -ceq '25' }
    Export-AssertOwner $reverseVfr
    Export-Capture 'input' 'Reverse VFR with real project timecodes'
    Export-Save 'reverse-vfr.ass'
    $reversed=Export-Closed; Export-AssertOwner $reversed
    if ($reversed.outcome -cne 'exported' -or !$reversed.writer_vfr -or $reversed.writer_drop -or
        ($reversed.writer_pts -join ',') -cne ($pts -join ',') -or $reversed.writer_numerator -ne 20192307692 -or
        $reversed.writer_denominator -ne 1000000000 -or $reversed.writer_last -ne 63000000000000 -or
        [Math]::Abs($reversed.writer_fps-20.1923076923077) -gt 0.0001 -or ($reversed.applied_filters -join '|') -cne 'Transform Framerate|Fix Styles') { throw 'Reverse VFR did not pass the complete real project framerate state to the writer.' }
    Export-AssertEvents 'reverse-vfr.ass' @(
      'Dialogue: 0,0:00:01.21,0:00:03.69,Default,Alice,0,0,0,,{\move(10,20,30,40,110,1110)\fad(190,273)}Hello Ω\Nsecond',
      'Dialogue: 1,0:00:02.45,0:00:04.93,Accent,Bob,0,0,0,,{\k27}ka{\kt63\kf39}ra',
      'Comment: 0,0:00:03.10,0:00:04.33,Default,,0,0,0,,{\i1}comment café',
      'Dialogue: 0,0:00:04.93,0:00:06.17,Default,Alice,0,0,0,,Plain 日本語',
      'Dialogue: 0,0:00:06.17,0:00:07.40,Default,,0,0,0,,',
      'Dialogue: 0,0:00:07.40,0:00:08.64,Accent,Bob,0,0,0,,{\t(78,524,\bord4)}Final\hword')
    $result.assertions+='Native Reverse VFR swaps CFR25 source and real VFR destination; complete 64-PTS writer state, independent six-event/tag/padded-tail literals and unchanged owner'
    Export-Click 'videoMenu'
    $null=Export-WaitState { param($s) $s.targets.videoClose }
    Export-Click 'videoClose'
    $closedVideo=Export-WaitState { param($s) !$s.video_loaded -and !$s.video_opening }
    Export-AssertOwner $closedVideo
    $result.assertions+='Owned native Video/Open picker with real VFR media/provider: all 64 independent PTS, initial variable mode, From Video, complete ASS frame/tag/tail oracle and owner isolation'
    $result.assertions+='Actual stock SDK Save/Cancel/error message and FPS Choice Cancel; no false success after void writer return or unknown-format exception'
    $null=Export-Open;Export-Click 'none'
    Export-Save 'ebu-owner-shutdown.stl'
    $shutdown=Export-WaitState { param($s) $s.ebu_open -and $s.targets.ebuLength }
    $null=Export-EbuType 'ebuLength' '88'
    Export-AssertOwner $shutdown
    $ownerId=Window-Id $false
    $null=Request 'IO' $ownerId '!Exit'
    $null=Export-Resolve 'ebuCancel'
    $stillOpen=Export-WaitState { param($s) $s.ebu_open -and !$s.owner_enabled }
    if (($stillOpen.ebu_preferences -join ',') -cne ($shutdown.ebu_preferences -join ',')) { throw 'Blocked modal owner close saved an unconfirmed EBU draft.' }
    Export-Key 'ebuLength' '!KeyPress:F9'
    $result.assertions+='EBU modal child blocks ordinary owner close; HTTP fixture lifecycle action disposes the live host, and bounded normal exit verifies stop-aware worker teardown without draft Save or output'
}
