function CloseExit-Integer($Value) {
    return $Value -is [long] -or $Value -is [int]
}
function CloseExit-Remaining([long] $DeadlineTick, [long] $NowTick, [double] $NativeElapsedMs, [double] $WorkerElapsedMs) {
    $remaining = [Math]::Floor([Math]::Min($DeadlineTick - $NowTick, [Math]::Min(60000 - $NativeElapsedMs, 420000 - $WorkerElapsedMs)))
    if ($remaining -le 0) { throw [TimeoutException]::new('Close/exit input exceeded its original absolute deadline.') }
    return [int]$remaining
}
function CloseExit-Case([string] $Phase) {
    $cases = @{
        'native-discard'=@{case='NativeDiscardClosePreservesPendingPreferencesAndCancels'; stages=@('loaded','edited','media-playing','preferences-pending','preferences-cancelled','native-cancel','before-discard'); closing=@(0,0,0,1,1,2,2); final_closing=3; dialogs=@(@('unsaved',2),@('unsaved',7))}
        'command-save'=@{case='CommandsCancelThenSaveBodyAndTiming'; stages=@('loaded','edited','subtitle-cancel','app-cancel','before-save'); closing=@(0,0,1,2,2); final_closing=3; dialogs=@(@('unsaved',2),@('unsaved',2),@('unsaved',6))}
        'saveas-cancel'=@{case='SaveAsCancelKeepsUnnamedDocument'; stages=@('loaded','edited','saveas-cancel','before-discard'); closing=@(0,0,1,1); final_closing=2; dialogs=@(@('unsaved',6),@('saveas',2),@('unsaved',7))}
        'save-failure'=@{case='SaveFailurePreservesDiskDataAndAppliedTiming'; stages=@('loaded','edited','save-failed','native-cancel','before-discard'); closing=@(0,0,1,2,2); final_closing=3; dialogs=@(@('unsaved',6),@('save-error',1),@('unsaved',2),@('unsaved',7))}
        'clean-restart'=@{case='CleanRestartFileExitPreservesSavedState'; stages=@('loaded','menu-open','before-menu-exit'); closing=@(0,0,0); final_closing=1; dialogs=@()}
        'loader-cancel'=@{case='LoaderCloseCancelRejectsQueuedReplacement'; stages=@('loaded','edited','loader-completion-held','close-cancel','stale-completion-released','before-discard'); closing=@(0,0,0,1,1,1); final_closing=2; dialogs=@(@('unsaved',7),@('unsaved',2),@('unsaved',7))}
    }
    if (!(Has-ExactKey $cases $Phase)) { throw 'Unknown close/exit input phase.' }
    return $cases[$Phase]
}
function CloseExit-OpenContract {
    return @{title='Open ASS / SSA / SRT / TTXT / TXT / MicroDVD / Matroska subtitles';wildcard='Subtitle files (*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.mkv;*.mka;*.mks)|*.ass;*.ssa;*.srt;*.ttxt;*.txt;*.sub;*.mkv;*.mka;*.mks';relative_path='replacement.ass'}
}
function CloseExit-ValidateRequest($Packet, $Context) {
    Require-Fields $Packet @('schema','sequence','phase','case_id','pid','ui_thread_id','owner_hwnd','owner_native_id','target_native_id','window_title','action','parameters','expected_dialogs','deadline_tick_ms','final_close')
    foreach ($name in @('schema','sequence','pid','ui_thread_id','owner_hwnd','owner_native_id','target_native_id','deadline_tick_ms')) {
        if (!(CloseExit-Integer $Packet[$name])) { throw "Input identity must be an integer: $name" }
    }
    if ($Packet.schema -ne 1 -or $Packet.sequence -ne $Context.Sequence -or $Packet.phase -cne $Context.Phase -or $Packet.case_id -cne $Context.Contract.case -or $Packet.pid -ne $Context.Pid -or $Packet.ui_thread_id -le 0 -or $Packet.owner_hwnd -le 0 -or $Packet.owner_native_id -le 0 -or $Packet.target_native_id -le 0 -or $Packet.window_title -isnot [string] -or $Packet.final_close -isnot [bool] -or $Packet.parameters -isnot [Collections.IDictionary] -or $Packet.expected_dialogs -isnot [Array]) { throw 'Input bridge identity, shape or sequence differs from this owned phase.' }
    if ($Context.Owner) {
        foreach ($name in @('ui_thread_id','owner_hwnd','owner_native_id','deadline_tick_ms')) { if ($Packet[$name] -ne $Context.Owner[$name]) { throw "Input bridge replaced its fixed owner/deadline: $name" } }
    }
    $actions = @('body-edit','preferences-open','preferences-colors','preferences-scroll-restore','preferences-click','key','subtitle-close','app-exit','native-close','open-subtitle')
    if ($Packet.action -isnot [string] -or $Packet.action -cnotin $actions) { throw 'Input action is outside the finite close/exit protocol.' }
    for ($index=0; $index -lt $Packet.expected_dialogs.Count; ++$index) {
        $answer=$Packet.expected_dialogs[$index]; Require-Fields $answer @('kind','button_id')
        $position=$Context.BusinessCursor+$index
        if ($position -ge $Context.Contract.dialogs.Count -or $answer.kind -cne $Context.Contract.dialogs[$position][0] -or !(CloseExit-Integer $answer.button_id) -or $answer.button_id -ne $Context.Contract.dialogs[$position][1]) { throw 'Input native queue differs from the independent business-dialog contract.' }
    }
    if ($Packet.action -ceq 'body-edit' -and $Packet.parameters.text -cne $Context.EditedBody) { throw 'Body input differs from the independent edited literal.' }
    if ($Packet.action -ceq 'key' -and $Packet.parameters.keys -cnotin @('Alt+F','X')) { throw 'Key input is outside the two declared popup operations.' }
    if ($Packet.action -ceq 'preferences-click' -and $Packet.parameters.name -cnotin @('restoreEditorColors','cancel')) { throw 'Preferences input selected an undeclared control.' }
    if ($Packet.action -ceq 'preferences-scroll-restore' -and $Packet.parameters.direction -cnotin @('up','down')) { throw 'Preferences wheel direction is invalid.' }
    if ($Packet.action -ceq 'open-subtitle' -and ($Context.Phase -cne 'loader-cancel' -or $Packet.parameters.relative_path -cne 'replacement.ass' -or $Context.OpenCount -ne 0)) { throw 'Only the loader phase may open its exact replacement once.' }
    if ($Packet.final_close -and ($Context.BusinessCursor+$Packet.expected_dialogs.Count -ne $Context.Contract.dialogs.Count -or $Packet.action -cnotin @('subtitle-close','app-exit','native-close','key') -or ($Packet.action -ceq 'key' -and ($Context.Phase -cne 'clean-restart' -or $Packet.parameters.keys -cne 'X')))) { throw 'Only the declared final retirement action may omit its post-input Controls fence.' }
}
function CloseExit-Nodes($Root) {
    $nodes=[Collections.Generic.List[object]]::new(); $stack=[Collections.Generic.Stack[object]]::new(); $stack.Push($Root)
    while ($stack.Count) { $node=$stack.Pop(); $nodes.Add($node); foreach ($child in $node.children) { $stack.Push($child) } }
    return ,$nodes.ToArray()
}
function CloseExit-Contains($Outer, $Inner) {
    return $Inner.x1 -ge $Outer.x1 -and $Inner.y1 -ge $Outer.y1 -and $Inner.x2 -le $Outer.x2 -and $Inner.y2 -le $Outer.y2
}
function CloseExit-SameBounds($Left, $Right) {
    return $Left.x1 -eq $Right.x1 -and $Left.y1 -eq $Right.y1 -and $Left.x2 -eq $Right.x2 -and $Left.y2 -eq $Right.y2
}
function CloseExit-Coordinates($Values, [int] $Count) {
    if ($Values -isnot [Array] -or $Values.Count -ne $Count) { throw 'Geometry coordinate array has an incorrect shape.' }
    foreach ($value in $Values) { if (!(CloseExit-Integer $value)) { throw 'Geometry coordinates must retain their integer type.' } }
}
function CloseExit-ControlPaths($Node, [object[]] $Ancestors=@()) {
    @{node=$Node;ancestors=$Ancestors}
    foreach ($child in $Node.children) { CloseExit-ControlPaths $child (@($Ancestors)+@($Node)) }
}
function CloseExit-NodeText($Node, [string] $Kind) {
    if ($Kind -ceq 'elementText') { return $Node.elementText }
    if ($Kind -ceq 'elementDocument') {
        if (!$Node.elementDocument) { return $null }
        $xml=[xml]$Node.elementDocument; $content=@($xml.SelectNodes('/Doc/Content'))
        if ($content.Count -ne 1) { throw 'Controls document has no unique actual Content element.' }
        return [string]$content[0].InnerText
    }
    throw 'Unknown Controls text representation.'
}
function CloseExit-ButtonName([string] $Caption) {
    $name=$Caption.TrimStart([char[]]@(' '))
    $mnemonic=$name.IndexOf('&')
    if ($mnemonic -ge 0) { $name=$name.Remove($mnemonic,1) }
    return $name
}
function CloseExit-ResolveFileName($Candidate, $Uia, $Packet) {
    $nodes=CloseExit-Nodes $Candidate
    $roles=@(foreach ($node in @($nodes | Where-Object {$_.control_id -eq 1148})) {
        $parents=@($nodes | Where-Object {$_.hwnd -eq $node.parent -and $_.class_name -ceq 'ComboBox' -and $_.control_id -eq 1148})
        if ($parents.Count -gt 1) { throw 'The actual filename parent identity is ambiguous.' }
        if ($parents.Count -eq 1) {
            $hosts=@($nodes | Where-Object {$_.hwnd -eq $parents[0].parent -and $_.class_name -ceq 'ComboBoxEx32' -and $_.control_id -eq 1148 -and $_.parent -eq $Candidate.hwnd})
            if ($hosts.Count -gt 1) { throw 'The actual filename host identity is ambiguous.' }
            if ($hosts.Count -eq 1 -and $node.visible -and $node.enabled -and $parents[0].visible -and $parents[0].enabled -and $hosts[0].visible -and $hosts[0].enabled) {
                if ($node.class_name -cne 'Edit') { throw 'The filename role under its exact ComboBox parent has a contradictory control class.' }
                @{native=$node;parent=$parents[0];host=$hosts[0]}
            }
        }
    })
    if (!$roles.Count) { return $null }
    if ($roles.Count -ne 1) { throw 'The source-backed native filename Edit/ComboBox role is ambiguous.' }
    $edit=$roles[0].native; $parent=$roles[0].parent
    $semantic=@($Uia.descendants | Where-Object {$_.hwnd -eq $edit.hwnd})
    if (!$semantic.Count) { return $null }
    if ($semantic.Count -ne 1 -or $semantic[0].control_type -cne 'ControlType.Edit' -or $semantic[0].pid -ne $Packet.pid -or $semantic[0].value_pattern_available -isnot [bool] -or !$semantic[0].value_pattern_available -or $semantic[0].value_read_only -isnot [bool] -or $semantic[0].value_read_only -or $semantic[0].value -isnot [string]) { throw 'The same actual filename HWND lacks its writable UIA Edit/Value semantics.' }
    if (!$edit.visible -or !$edit.enabled -or !$parent.visible -or !$parent.enabled -or !$semantic[0].enabled -or $semantic[0].offscreen) { return $null }
    return @{native=$edit;parent=$parent;host=$roles[0].host;uia=$semantic[0]}
}
function CloseExit-ResolveWindow($Tree, [long] $NativeId, [string] $Title) {
    Require-Fields $Tree @('WindowManagement','MainWindow','SubWindows','Popups')
    if ($Tree.WindowManagement -cne 'MultiWindow') { throw 'Automation must expose the actual multi-window Controls tree.' }
    $sameId=@(@($Tree.MainWindow)+@($Tree.SubWindows)+@($Tree.Popups) | Where-Object {$_.windowId -is [string] -and [StringComparer]::Ordinal.Equals($_.windowId,[string]$NativeId)})
    if ($sameId.Count -eq 0) { return $null }
    if ($sameId.Count -ne 1 -or $sameId[0].title -cne $Title -or !$sameId[0].composition) { throw 'Fresh Controls replaced or duplicated the requested native window identity/title.' }
    return $sameId[0]
}
function CloseExit-ResolveTarget($Tree, $Packet) {
    $target=$Packet.parameters.target
    Require-Fields $target @('name','window_title','native_id','hwnd','control_type','text_kind','text','bounds','center','geometry')
    foreach ($name in @('native_id','hwnd')) { if (!(CloseExit-Integer $target[$name])) { throw 'Input target native identity lost its integer type.' } }
    Require-Fields $target.bounds @('x1','y1','x2','y2')
    CloseExit-Coordinates @($target.bounds.x1,$target.bounds.y1,$target.bounds.x2,$target.bounds.y2) 4
    CloseExit-Coordinates $target.center 2
    if ($target.native_id -ne $Packet.target_native_id -or $target.window_title -cne $Packet.window_title -or $target.bounds.x2 -le $target.bounds.x1 -or $target.bounds.y2 -le $target.bounds.y1 -or $target.center[0] -lt $target.bounds.x1 -or $target.center[0] -ge $target.bounds.x2 -or $target.center[1] -lt $target.bounds.y1 -or $target.center[1] -ge $target.bounds.y2) { throw 'Published input target identity or positive allocation differs.' }
    $geometry=$target.geometry
    Require-Fields $geometry @('native_id','native_parent_id','owner_native_id','hwnd','rendered_frames','render_boundary','logical_bounds','logical_client','native_bounds_points','native_client','ancestor_clips','fully_allocated')
    foreach ($name in @('native_id','native_parent_id','owner_native_id','hwnd','rendered_frames','render_boundary')) { if (!(CloseExit-Integer $geometry[$name])) { throw 'Input target geometry identity lost its integer type.' } }
    if ($geometry.native_id -ne $target.native_id -or $geometry.hwnd -ne $target.hwnd -or $geometry.owner_native_id -ne $Packet.owner_native_id -or ($geometry.native_id -ne $Packet.owner_native_id -and $geometry.native_parent_id -ne $Packet.owner_native_id) -or $geometry.fully_allocated -isnot [bool] -or !$geometry.fully_allocated -or $geometry.rendered_frames -le $geometry.render_boundary) { throw 'Input target did not retain its same actual rendered native allocation.' }
    $rect=$geometry.logical_bounds; $native=$geometry.native_bounds_points
    CloseExit-Coordinates $rect 4; CloseExit-Coordinates $native 4
    CloseExit-Coordinates $geometry.logical_client 2; CloseExit-Coordinates $geometry.native_client 2
    if ($geometry.ancestor_clips -isnot [Array] -or !$geometry.ancestor_clips.Count) { throw 'Target geometry lost its actual ancestor clips.' }
    if (!(CloseExit-SameBounds $target.bounds @{x1=$rect[0];y1=$rect[1];x2=$rect[2];y2=$rect[3]}) -or $rect[0] -lt 0 -or $rect[1] -lt 0 -or $rect[2] -gt $geometry.logical_client[0] -or $rect[3] -gt $geometry.logical_client[1] -or $native[0] -lt 0 -or $native[1] -lt 0 -or $native[2] -le $native[0] -or $native[3] -le $native[1] -or $native[2] -gt $geometry.native_client[0] -or $native[3] -gt $geometry.native_client[1]) { throw 'Target is clipped outside its logical or native client.' }
    foreach ($clip in $geometry.ancestor_clips) {
        CloseExit-Coordinates $clip 4
        if (!(CloseExit-Contains @{x1=$clip[0];y1=$clip[1];x2=$clip[2];y2=$clip[3]} $target.bounds)) { throw 'Target is clipped by an actual ancestor.' }
    }
    $window=CloseExit-ResolveWindow $Tree $target.native_id $target.window_title
    if (!$window) { return $null }
    $matches=@(CloseExit-ControlPaths $window.composition | Where-Object {$_.node.control -ceq $target.control_type -and (CloseExit-SameBounds $_.node.bounds $target.bounds)})
    if ($matches.Count -ne 1) { throw 'Fresh Controls does not expose one exact target type and allocation.' }
    foreach ($ancestor in @($matches[0].ancestors)+@($window)) { if (!(CloseExit-Contains $ancestor.bounds $target.bounds)) { throw 'Fresh Controls clips the actual target allocation.' } }
    if ($target.text_kind -cne 'none') {
        if ($target.text_kind -cnotin @('elementText','elementDocument') -or $target.text -isnot [string]) { throw 'Target text selector is invalid.' }
        $textMatches=@(CloseExit-Nodes $matches[0].node | ForEach-Object {$_} | Where-Object {[StringComparer]::Ordinal.Equals((CloseExit-NodeText $_ $target.text_kind),$target.text)})
        if ($textMatches.Count -ne 1) { throw 'Fresh Controls does not expose the exact unique target text.' }
    }
    return @{window=$window;node=$matches[0].node;target=$target}
}
function CloseExit-ResolvePopup($Tree, [string[]] $Labels, [string] $ExpectedId='') {
    if ($Tree.Popups -isnot [Array]) { throw 'Fresh Controls popup inventory lost its array shape.' }
    if (!$Tree.Popups.Count) { return $null }
    if ($Tree.Popups.Count -ne 1) { throw 'Fresh Controls exposes multiple or unrelated popup windows.' }
    $popup=$Tree.Popups[0]
    if ($popup.windowId -isnot [string] -or $popup.windowId -cnotmatch '^[0-9]+$' -or ($ExpectedId -and $popup.windowId -cne $ExpectedId)) { throw 'Fresh Controls replaced the actual popup native identity.' }
    foreach ($rect in @($popup.bounds,$popup.composition.bounds)) {
        Require-Fields $rect @('x1','y1','x2','y2'); CloseExit-Coordinates @($rect.x1,$rect.y1,$rect.x2,$rect.y2) 4
        if ($rect.x2 -lt $rect.x1 -or $rect.y2 -lt $rect.y1) { throw 'The actual popup has a negative client/root allocation.' }
        if ($rect.x2 -eq $rect.x1 -or $rect.y2 -eq $rect.y1) { return @{ready=$false;window=$popup} }
    }
    $paths=@(CloseExit-ControlPaths $popup.composition); $previous=$null; $previousIndex=-1; $geometryReady=$true
    foreach ($label in $Labels) {
        $rows=@($paths | Where-Object {$_.node.elementText -is [string] -and [StringComparer]::Ordinal.Equals($_.node.elementText,$label)})
        if ($rows.Count -gt 1) { throw 'Fresh Controls duplicates an actual menu row.' }
        if (!$rows.Count) {
            if (@($paths | Where-Object {$_.node.elementText -is [string] -and $_.node.elementText}).Count) { throw 'The actual popup menu labels contradict the requested menu.' }
            return @{ready=$false;window=$popup}
        }
        $row=$rows[0]; $rect=$row.node.bounds
        $rowIndex=[Array]::IndexOf($paths,$row)
        if ($rowIndex -le $previousIndex) { throw 'Actual popup tree menu items appear in an unexpected semantic order.' }
        $previousIndex=$rowIndex
        Require-Fields $rect @('x1','y1','x2','y2'); CloseExit-Coordinates @($rect.x1,$rect.y1,$rect.x2,$rect.y2) 4
        if ($rect.x2 -lt $rect.x1 -or $rect.y2 -lt $rect.y1) { throw 'An actual popup row has a negative allocation.' }
        if ($rect.x2 -eq $rect.x1 -or $rect.y2 -eq $rect.y1) { return @{ready=$false;window=$popup} }
        foreach ($ancestor in @($row.ancestors)+@($popup)) { if (!(CloseExit-Contains $ancestor.bounds $rect)) { $geometryReady=$false } }
        if ($previous -and $previous.y2 -gt $rect.y1) { $geometryReady=$false }
        $previous=$rect
    }
    return @{ready=$geometryReady;window=$popup}
}
function CloseExit-Menu($Context, $Packet, [string[]] $Labels) {
    $nativeId=''
    do {
        $null=CloseExit-TimeLeft $Context
        $tree=CloseExit-Controls $Context $Packet
        $first=Join-Path $Context.Diagnostics ('menu-{0:D6}-first.json' -f $Context.Sequence)
        if (!(Test-Path -LiteralPath $first)) { CloseExit-SaveControls $Context $first }
        CloseExit-SaveControls $Context (Join-Path $Context.Diagnostics ('menu-{0:D6}-last.json' -f $Context.Sequence))
        $resolved=CloseExit-ResolvePopup $tree $Labels $nativeId
        if ($resolved) { $nativeId=$resolved.window.windowId; if ($resolved.ready) { return $resolved.window } }
        Start-Sleep -Milliseconds 10
    } while ($true)
}
function CloseExit-ValidateNative($Active, $Candidate, $Uia, $Packet, [long] $NativeSequence) {
    Require-Fields $Active @('input_sequence','native_sequence','kind','title','text','required_button_ids','pid','ui_thread_id','owner_hwnd','active')
    foreach ($name in @('input_sequence','native_sequence','pid','ui_thread_id','owner_hwnd')) { if (!(CloseExit-Integer $Active[$name])) { throw 'Active native request identity lost its integer type.' } }
    if ($Active.active -isnot [bool] -or !$Active.active -or $Active.input_sequence -ne $Packet.sequence -or $Active.native_sequence -ne $NativeSequence -or $Active.pid -ne $Packet.pid -or $Active.ui_thread_id -ne $Packet.ui_thread_id -or $Active.owner_hwnd -ne $Packet.owner_hwnd) { throw 'Native API request is stale or belongs to another input/owner.' }
    $kind=$Active.kind
    if ($kind -cnotin @('unsaved','save-error','saveas','open')) { throw 'Unknown active native request kind.' }
    if ($Candidate.pid -ne $Packet.pid -or $Candidate.class_name -cne '#32770' -or $Candidate.title -cne $Active.title -or $Candidate.owner_chain -notcontains $Packet.owner_hwnd -or $Candidate.owner_chain_truncated -or ($kind -cnotin @('saveas','open') -and $Candidate.thread_id -ne $Packet.ui_thread_id)) { throw 'Native dialog PID, editor owner, title or permitted thread differs.' }
    if ($Uia.root.pid -ne $Packet.pid -or $Uia.root.hwnd -ne $Candidate.hwnd -or $Uia.root.name -cne $Active.title -or $Uia.root.control_type -cne 'ControlType.Window') { throw 'UIA dialog semantics disagree with the concrete native HWND.' }
    if (!$Candidate.visible -or !$Candidate.enabled -or !$Uia.root.enabled -or $Uia.root.offscreen) { return $null }
    $required=@(switch ($kind) {'unsaved' {@(6,7,2)} 'save-error' {@(1)} default {@(1,2)}})
    if ((Config-Diff $required $Active.required_button_ids).Count) { throw 'Active native request buttons differ from their exact dialog kind.' }
    if ($kind -ceq 'unsaved' -and ($Active.title -cne 'Unsaved subtitle changes' -or $Active.text -cne "Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing.")) { throw 'Unsaved request differs from the complete independent body-and-timing question.' }
    if ($kind -ceq 'saveas' -and ($Active.title -cne 'Save ASS subtitles' -or $Active.text -cne '')) { throw 'Save As request differs from its exact chooser contract.' }
    if ($kind -ceq 'open') {
        $open=CloseExit-OpenContract
        if ($Active.title -cne $open.title -or $Active.text -cne '' -or $Active.wildcard -cne $open.wildcard -or $Active.relative_path -cne $open.relative_path) { throw 'Open request differs from the source-backed replacement picker contract.' }
    }
    if ($kind -ceq 'save-error' -and ($Active.title -cne 'Close/exit save' -or !$Active.text)) { throw 'Failed save did not supply its actual complete error.' }
    $nativeNodes=CloseExit-Nodes $Candidate
    if ($kind -in @('unsaved','save-error')) {
        $messages=@($nativeNodes | Where-Object {$_.class_name -ceq 'Static' -and [StringComparer]::Ordinal.Equals($_.title.Replace("`r`n","`n"),$Active.text.Replace("`r`n","`n"))})
        $uiaMessages=@($Uia.descendants | Where-Object {$_.control_type -ceq 'ControlType.Text' -and [StringComparer]::Ordinal.Equals($_.name.Replace("`r`n","`n"),$Active.text.Replace("`r`n","`n"))})
        if ($messages.Count -gt 1 -or $uiaMessages.Count -gt 1) { throw 'Native or UIA message text is ambiguous.' }
        if (!$messages.Count -or !$uiaMessages.Count) {
            if (@($nativeNodes | Where-Object {$_.class_name -ceq 'Static' -and $_.title -and $_.title.Replace("`r`n","`n") -cne $Active.text.Replace("`r`n","`n")}).Count -or @($Uia.descendants | Where-Object {$_.control_type -ceq 'ControlType.Text' -and $_.name -and $_.name.Replace("`r`n","`n") -cne $Active.text.Replace("`r`n","`n")}).Count) { throw 'Native or UIA message text contradicts the actual active request.' }
            return $null
        }
    }
    $nativeRequired=@(if ($kind -ceq 'save-error') {2} else {$required})
    $buttons=@{}
    foreach ($id in $required) {
        $nativeId=if ($kind -ceq 'save-error') {2} else {$id}
        $nativeButtons=@($nativeNodes | Where-Object {$_.control_id -eq $nativeId})
        if ($nativeButtons.Count -gt 1) { throw 'Required native dialog button is ambiguous.' }
        if (!$nativeButtons.Count) { return $null }
        $button=$nativeButtons[0]
        if ($button.class_name -cne 'Button') { throw 'Required native dialog ID belongs to a different control class.' }
        $uiaButtons=@($Uia.descendants | Where-Object {$_.hwnd -eq $button.hwnd})
        if (!$uiaButtons.Count) { return $null }
        $caption=CloseExit-ButtonName $button.title
        if ($uiaButtons.Count -ne 1 -or $uiaButtons[0].control_type -cne 'ControlType.Button' -or $uiaButtons[0].invoke_pattern_available -isnot [bool] -or !$uiaButtons[0].invoke_pattern_available -or !$caption -or $uiaButtons[0].name -isnot [string] -or ![StringComparer]::Ordinal.Equals($uiaButtons[0].name,$caption)) { throw 'UIA Button/Invoke semantics do not match the exact native child HWND and source-normalized localized caption.' }
        if (!$button.visible -or !$button.enabled -or !$uiaButtons[0].enabled -or $uiaButtons[0].offscreen) { return $null }
        if ($kind -ceq 'save-error' -and $uiaButtons[0].automation_id -cne '2') { throw 'Only-OK physical button lacks its exact UIA control ID.' }
        $buttons[[string]$id]=@{native=$button;uia=$uiaButtons[0]}
    }
    if ($kind -in @('unsaved','save-error') -and @($nativeNodes | Where-Object {$_.class_name -ceq 'Button' -and $_.visible -and $_.control_id -notin $nativeRequired}).Count) { throw 'The actual message box exposes an undeclared button.' }
    return $buttons
}
function CloseExit-WriteAtomic([string] $Path, $Value) {
    $temporary=$Path+'.'+[Guid]::NewGuid().ToString('N')+'.tmp'
    [IO.File]::WriteAllText($temporary,(ConvertTo-Json -InputObject $Value -Depth 100),[Text.UTF8Encoding]::new($false))
    [IO.File]::Move($temporary,$Path)
}
function CloseExit-SaveDiagnostic($Context, [string] $Destination, $Value) {
    try { Save-Json $Destination $Value }
    catch {
        $Context.StagingErrors.Add($_)
        [Console]::Error.WriteLine((ConvertTo-Json -InputObject @{boundary='driver-diagnostic-staging';destination=$Destination;unstaged=$Value;staging=(Error-Evidence $_)} -Depth 100))
        throw
    }
}
function CloseExit-SaveControls($Context, [string] $Destination) {
    try { [IO.File]::Copy($Context.ControlsResponsePath, $Destination, $true) }
    catch { $Context.StagingErrors.Add($_); throw }
}
function CloseExit-ReadLive([string] $Path) {
    $stream=[IO.FileStream]::new($Path,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    try {
        if ($stream.Length -gt 1048576) { throw 'Live native request exceeded its bounded JSON snapshot size.' }
        $reader=[IO.StreamReader]::new($stream,[Text.UTF8Encoding]::new($false,$true),$false,4096,$true)
        try { $text=$reader.ReadToEnd() } finally { $reader.Dispose() }
        $value=ConvertFrom-Json -InputObject $text -AsHashtable -Depth 100 -NoEnumerate
        if ($value -isnot [Collections.IDictionary]) { throw 'Live native request is not one complete JSON object.' }
        return ,$value
    } finally { $stream.Dispose() }
}
function CloseExit-NativeStatePath([string] $Directory, [long] $Sequence, [string] $Transition) {
    if ($Sequence -le 0 -or $Transition -cnotin @('enter','completed')) { throw 'Native state pathname has an invalid sequence or transition.' }
    return Join-Path $Directory ('native-state-{0:D6}-{1}.json' -f $Sequence,$Transition)
}
function CloseExit-ValidateNativeState($State, $Packet, [long] $Sequence, [string] $Transition, $Enter=$null) {
    Require-Fields $State @('schema','phase','transition','completed','returned','active','input_sequence','native_sequence','kind','title','text','required_button_ids','pid','ui_thread_id','owner_hwnd','loader_loading')
    foreach ($name in @('schema','input_sequence','native_sequence','pid','ui_thread_id','owner_hwnd')) { if (!(CloseExit-Integer $State[$name])) { throw 'Native state identity lost its integer type.' } }
    foreach ($name in @('active','returned','completed','loader_loading')) { if ($State[$name] -isnot [bool]) { throw 'Native state flags lost their Boolean type.' } }
    if ($State.schema -ne 1 -or $State.phase -cne $Packet.phase -or $State.transition -cne $Transition -or $State.input_sequence -ne $Packet.sequence -or $State.native_sequence -ne $Sequence -or $State.pid -ne $Packet.pid -or $State.ui_thread_id -ne $Packet.ui_thread_id -or $State.owner_hwnd -ne $Packet.owner_hwnd -or $State.kind -cnotin @('unsaved','saveas','save-error','open')) { throw 'Immutable native state has a foreign, stale or skipped identity.' }
    if ($Transition -ceq 'enter') {
        if (!$State.active -or $State.returned -or $State.completed) { throw 'Native enter state already claims completion or return.' }
    } elseif ($Transition -ceq 'completed') {
        if (!$Enter -or $State.active -or !$State.completed -or ($State.kind -cne 'save-error' -and !$State.returned) -or ($State.kind -ceq 'save-error' -and ($State.returned -or $State.completion_boundary -cne 'notification-proof-and-ui-fence'))) { throw 'Native completion does not retain its synchronous-return or deferred-notification boundary.' }
        $before=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
        $after=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
        foreach ($key in $Enter.Keys) { if ($key -cnotin @('active','returned','completed','transition')) { $before[$key]=$Enter[$key] } }
        foreach ($key in $State.Keys) { if ($key -cnotin @('active','returned','completed','transition')) { $after[$key]=$State[$key] } }
        if ((Config-Diff $before $after).Count) { throw 'Native completion changed the complete immutable enter request.' }
    } else { throw 'Unknown immutable native state transition.' }
}
function CloseExit-GuardNativeCurrent($Context, $Packet, $Enter) {
    $path=CloseExit-NativeStatePath $Context.Diagnostics $Enter.native_sequence 'enter'
    $again=CloseExit-ReadLive $path
    CloseExit-ValidateNativeState $again $Packet $Enter.native_sequence 'enter'
    if ((Config-Diff $Enter $again).Count -or (Test-Path -LiteralPath (CloseExit-NativeStatePath $Context.Diagnostics $Enter.native_sequence 'completed'))) { throw 'Native enter changed or completed before its one-shot input.' }
}
function CloseExit-ConsumeNativeCompletion($Context) {
    if ($Context.CompletedNativeSequence -eq $Context.LastNativeSequence) { return $true }
    if ($Context.CompletedNativeSequence+1 -ne $Context.LastNativeSequence -or !$Context.PostedEnter -or $Context.PostedEnter.native_sequence -ne $Context.LastNativeSequence) { throw 'Native posted/completed cursors lost their one-outstanding-operation invariant.' }
    $path=CloseExit-NativeStatePath $Context.Diagnostics $Context.LastNativeSequence 'completed'
    if (!(Test-Path -LiteralPath $path)) {
        if (!(Test-Path -LiteralPath (CloseExit-NativeStatePath $Context.Diagnostics ($Context.LastNativeSequence+1) 'enter'))) { return $false }
        if (!(Test-Path -LiteralPath $path)) { throw 'A later native enter skipped the missing prior completion.' }
    }
    $completed=CloseExit-ReadLive $path
    CloseExit-ValidateNativeState $completed $Context.PostedPacket $Context.LastNativeSequence 'completed' $Context.PostedEnter
    $Context.CompletedNativeSequence=$Context.LastNativeSequence
    return $true
}
function CloseExit-ReadNextNativeEnter($Context) {
    if (!(CloseExit-ConsumeNativeCompletion $Context)) { return $null }
    $sequence=$Context.LastNativeSequence+1
    $path=CloseExit-NativeStatePath $Context.Diagnostics $sequence 'enter'
    if (!(Test-Path -LiteralPath $path)) {
        if (!(Test-Path -LiteralPath (CloseExit-NativeStatePath $Context.Diagnostics $sequence 'completed')) -and !(Test-Path -LiteralPath (CloseExit-NativeStatePath $Context.Diagnostics ($sequence+1) 'enter'))) { return $null }
        if (!(Test-Path -LiteralPath $path)) { throw 'Native state publication skipped its expected enter.' }
    }
    return CloseExit-ReadLive $path
}
function CloseExit-ValidateNativeFileSet([string] $Directory, [long] $Count) {
    $expected=[Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    for ($index=1;$index -le $Count;++$index) { foreach ($transition in @('enter','completed')) { $null=$expected.Add([IO.Path]::GetFileName((CloseExit-NativeStatePath $Directory $index $transition))) } }
    $actual=@(Get-ChildItem -LiteralPath $Directory | Where-Object {$_.Name.StartsWith('native-state-',[StringComparison]::OrdinalIgnoreCase)})
    if ($actual.Count -ne $expected.Count) { throw 'The final native state file set has a missing, duplicate or extra publication.' }
    foreach ($file in $actual) { if ($file.PSIsContainer -or !$expected.Contains($file.Name)) { throw 'The final native state file set has a foreign or noncanonical publication.' } }
}
function CloseExit-TimeLeft($Context) {
    return CloseExit-Remaining $Context.Deadline ([Environment]::TickCount64) $Context.NativeWatch.Elapsed.TotalMilliseconds $Context.WorkerWatch.Elapsed.TotalMilliseconds
}
function CloseExit-HttpStart($Context, [string] $Operation, [string] $WindowId='', [string] $Command='') {
    $remaining=CloseExit-TimeLeft $Context; ++$Context.HttpSequence
    $stem='http-{0:D6}-{1:D6}' -f $Context.Sequence,$Context.HttpSequence
    $token=[Threading.CancellationTokenSource]::new($remaining)
    $content=$null
    try {
        try { Save-Json (Join-Path $Context.Diagnostics ($stem+'-request.json')) @{sequence=$Context.Sequence;pid=$Context.Pid;phase=$Context.Phase;operation=$Operation;window_id=$WindowId;command=$Command;deadline_tick_ms=$Context.Deadline;remaining_ms=$remaining} }
        catch { $Context.StagingErrors.Add($_); throw }
        if ($Operation -ceq 'Controls') { $task=$Context.Client.GetAsync(($Context.Base+'/Controls'),$token.Token) }
        else {
            if ($WindowId -cnotmatch '^[0-9]+$') { throw 'IO requires an explicit current native window ID.' }
            $content=[Net.Http.ByteArrayContent]::new([Text.Encoding]::UTF8.GetBytes($Command))
            $null=$content.Headers.TryAddWithoutValidation('Content-Type','application/json; charset=utf8')
            $task=$Context.Client.PostAsync(($Context.Base+'/IO/'+$WindowId),$content,$token.Token)
        }
    } catch {
        $primary=$_
        if ($content) { try { $content.Dispose() } catch { $Context.CleanupErrors.Add($_) } }
        try { $token.Cancel(); $token.Dispose() } catch { $Context.CleanupErrors.Add($_) }
        throw $primary
    }
    return @{Task=$task;Token=$token;Content=$content;Stem=$stem;Operation=$Operation}
}
function CloseExit-HttpFinish($Context, $Pending, $Packet, [switch] $NativePolling) {
    $response=$null; $body=$null; $primary=$null; $finalBypass=$false
    $cleanupBefore=$Context.CleanupErrors.Count; $stagingBefore=$Context.StagingErrors.Count
    try {
        while (!$Pending.Task.IsCompleted) {
            $null=CloseExit-TimeLeft $Context
            if ($NativePolling) { CloseExit-PollNative $Context $Packet }
            if ($Context.FinalPosted) { $finalBypass=$true; break }
            Start-Sleep -Milliseconds 10
        }
        if (!$finalBypass) {
            $response=$Pending.Task.GetAwaiter().GetResult()
            $Pending.Token.Token.ThrowIfCancellationRequested()
            $bytes=$response.Content.ReadAsByteArrayAsync($Pending.Token.Token).GetAwaiter().GetResult()
            try {
                [IO.File]::WriteAllBytes((Join-Path $Context.Diagnostics ($Pending.Stem+'-response.bin')),$bytes)
                Save-Json (Join-Path $Context.Diagnostics ($Pending.Stem+'-response.json')) @{status_code=[int]$response.StatusCode;reason_phrase=$response.ReasonPhrase;byte_count=$bytes.Length;headers=@($response.Headers|ForEach-Object {@{name=$_.Key;values=@($_.Value)}});content_headers=@($response.Content.Headers|ForEach-Object {@{name=$_.Key;values=@($_.Value)}})}
            } catch { $Context.StagingErrors.Add($_); throw }
            $body=[Text.UTF8Encoding]::new($false,$true).GetString($bytes)
            try { [IO.File]::WriteAllText((Join-Path $Context.Diagnostics ($Pending.Stem+'-response.txt')),$body,[Text.UTF8Encoding]::new($false)) }
            catch { $Context.StagingErrors.Add($_); throw }
            if (!$response.IsSuccessStatusCode) { throw ('Close/exit HTTP returned '+[int]$response.StatusCode) }
            if ($Pending.Operation -ceq 'IO' -and $body -cne 'Queued') { throw ('Standard IO rejected input: '+$body) }
        }
    } catch { $primary=$_ }
    finally {
        if ($finalBypass) { $Context.FinalHttp.Add($Pending) }
        else { CloseExit-HttpCleanup $Context $Pending $response $primary $false }
    }
    if ($primary) { throw $primary }
    if ($Context.CleanupErrors.Count -gt $cleanupBefore) { throw $Context.CleanupErrors[$cleanupBefore] }
    if ($Context.StagingErrors.Count -gt $stagingBefore) { throw $Context.StagingErrors[$stagingBefore] }
    return $body
}
function CloseExit-HttpCleanup($Context, $Pending, $Response, $Primary, [bool] $FinalBypass) {
        try { $Pending.Token.Cancel() } catch { $Context.CleanupErrors.Add($_) }
        $drainMs=[int][Math]::Max(0,[Math]::Min(1000,[Math]::Min($Context.Deadline-[Environment]::TickCount64,[Math]::Min(60000-$Context.NativeWatch.Elapsed.TotalMilliseconds,420000-$Context.WorkerWatch.Elapsed.TotalMilliseconds))))
        try {
            if (!$Pending.Task.IsCompleted -and !$Pending.Task.Wait($drainMs)) { throw [TimeoutException]::new('Cancelled HTTP task did not drain within the remaining original deadline.') }
        } catch { if (!$Pending.Task.IsCanceled) { $Context.CleanupErrors.Add($_) } }
        $lateResponseDisposed=$false
        if ($Pending.Task.Status -eq [Threading.Tasks.TaskStatus]::RanToCompletion) {
            $late=$Pending.Task.Result
            if ($late -and ![Object]::ReferenceEquals($late,$Response)) { try { $late.Dispose(); $lateResponseDisposed=$true } catch { $Context.CleanupErrors.Add($_) } }
        }
        if ($Response) { try { $Response.Dispose() } catch { $Context.CleanupErrors.Add($_) } }
        if ($Pending.Task.IsCompleted) {
            try { $Pending.Token.Dispose() } catch { $Context.CleanupErrors.Add($_) }
            if ($Pending.Content) { try { $Pending.Content.Dispose() } catch { $Context.CleanupErrors.Add($_) } }
        } else {
            if (!(Test-Path variable:script:CloseExitOutstandingHttp)) { $script:CloseExitOutstandingHttp=[Collections.Generic.List[object]]::new() }
            $script:CloseExitOutstandingHttp.Add($Pending)
        }
        try { Save-Json (Join-Path $Context.Diagnostics ($Pending.Stem+'-completion.json')) @{input_sequence=$Context.Sequence;final_native_post_proved=$FinalBypass;task_status=[string]$Pending.Task.Status;task_completed=$Pending.Task.IsCompleted;task_cancelled=$Pending.Task.IsCanceled;task_error=$(if ($Pending.Task.Exception) {$Pending.Task.Exception.ToString()});late_response_disposed=$lateResponseDisposed;late_errors_complete=$Pending.Task.IsCompleted;drain_bound_ms=$drainMs;primary_error=(Error-Evidence $Primary)} }
        catch { $Context.StagingErrors.Add($_); [Console]::Error.WriteLine((ConvertTo-Json -InputObject @{boundary='HTTP-completion-staging';primary=(Error-Evidence $Primary);staging=(Error-Evidence $_)} -Depth 100)) }
}
function CloseExit-Controls($Context, $Packet) {
    $inventory=@($Context.Session.Inventory($Context.Deadline))
    if (@($inventory | Where-Object {$_.class_name -ceq '#32770' -and $_.visible}).Count) {
        CloseExit-SaveDiagnostic $Context (Join-Path $Context.Diagnostics ('controls-{0:D6}-unexpected-native.json' -f $Context.Sequence)) $inventory
        throw 'A native dialog remains outstanding; Controls must not block its external responder.'
    }
    $pending=CloseExit-HttpStart $Context 'Controls'
    $tree=ConvertFrom-Json -InputObject (CloseExit-HttpFinish $Context $pending $Packet) -AsHashtable -Depth 256 -NoEnumerate
    $Context.ControlsResponsePath=Join-Path $Context.Diagnostics ($pending.Stem+'-response.bin')
    return ,$tree
}
function CloseExit-Io($Context, $Packet, [string] $WindowId, [string] $Command, [switch] $MayOpenNative) {
    $pending=CloseExit-HttpStart $Context 'IO' $WindowId $Command
    $null=CloseExit-HttpFinish $Context $pending $Packet -NativePolling:$MayOpenNative
}
function CloseExit-PollNative($Context, $Packet) {
    $active=CloseExit-ReadNextNativeEnter $Context
    if ($null -eq $active) { return }
    $sequence=$Context.LastNativeSequence+1
    $inventory=@($Context.Session.Inventory($Context.Deadline))
    $stem='native-{0:D6}-{1:D6}' -f $Context.Sequence,$sequence
    $first=Join-Path $Context.Diagnostics ($stem+'-first-candidates.json')
    if (!(Test-Path -LiteralPath $first)) { CloseExit-SaveDiagnostic $Context $first @{active_request=$active;windows=$inventory} }
    CloseExit-SaveDiagnostic $Context (Join-Path $Context.Diagnostics ($stem+'-last-candidates.json')) @{active_request=$active;windows=$inventory}
    CloseExit-ValidateNativeState $active $Packet $sequence 'enter'
    $candidates=@($inventory | Where-Object {$_.class_name -ceq '#32770' -and $_.visible})
    if (!$candidates.Count) {
        if ($active.input_sequence -ne $Context.Sequence -or $active.native_sequence -ne $Context.LastNativeSequence+1 -or $active.pid -ne $Context.Pid -or $active.owner_hwnd -ne $Packet.owner_hwnd) { throw 'Native active request identity changed before its window appeared.' }
        return
    }
    if ($candidates.Count -ne 1) { throw 'Multiple or unknown native dialog candidates appeared for one active request.' }
    $candidate=$candidates[0]; $uia=$null; $uiaFailure=$null; $uiaStagingFailure=$null
    try { $uia=$Context.Session.ObserveUia($candidate.hwnd,$candidate.thread_id,$Context.Deadline) }
    catch { $uiaFailure=$_ }
    try { Save-Json (Join-Path $Context.Diagnostics ($stem+'-uia.json')) @{active_request=$active;observation=$(if ($uia) {$uia} else {$Context.Session.LastUiaObservation});primary_error=(Error-Evidence $uiaFailure)} }
    catch { $uiaStagingFailure=$_; $Context.StagingErrors.Add($_); [Console]::Error.WriteLine((ConvertTo-Json -InputObject @{boundary='UIA-observation-staging';primary=(Error-Evidence $uiaFailure);staging=(Error-Evidence $_)} -Depth 100)) }
    if ($uiaFailure) { throw $uiaFailure }
    if ($uiaStagingFailure) { throw $uiaStagingFailure }
    $buttons=CloseExit-ValidateNative $active $candidate $uia $Packet ($Context.LastNativeSequence+1)
    if (!$buttons) { return }
    $null=$Context.Session.ValidateOwner($Packet.owner_hwnd,$Packet.ui_thread_id,$Context.Deadline)
    if ($Context.Session.ValidateOwner($Packet.owner_hwnd,$Packet.ui_thread_id,$Context.Deadline).enabled) { throw 'The actual native modal did not disable the exact editor owner.' }
    if ($active.kind -ceq 'open') {
        Require-Fields $active @('wildcard','relative_path')
        if ($Context.Phase -cne 'loader-cancel' -or $Packet.action -cne 'open-subtitle' -or $Context.OpenCount -ne 0) { throw 'Open chooser differs from the unique recorded replacement request.' }
        $fileControl=CloseExit-ResolveFileName $candidate $uia $Packet
        if (!$fileControl) { return }
        $edit=$fileControl.native
        $liveEdit=$Context.Session.ValidateOwner($edit.hwnd,$candidate.thread_id,$Context.Deadline)
        $liveParent=$Context.Session.ValidateOwner($fileControl.parent.hwnd,$candidate.thread_id,$Context.Deadline)
        $liveHost=$Context.Session.ValidateOwner($fileControl.host.hwnd,$candidate.thread_id,$Context.Deadline)
        if ($liveEdit.class_name -cne 'Edit' -or $liveEdit.control_id -ne 1148 -or $liveEdit.parent -ne $liveParent.hwnd -or !$liveEdit.visible -or !$liveEdit.enabled -or $liveParent.class_name -cne 'ComboBox' -or $liveParent.control_id -ne 1148 -or $liveParent.parent -ne $liveHost.hwnd -or !$liveParent.visible -or !$liveParent.enabled -or $liveHost.class_name -cne 'ComboBoxEx32' -or $liveHost.control_id -ne 1148 -or $liveHost.parent -ne $candidate.hwnd -or !$liveHost.visible -or !$liveHost.enabled) { throw 'The actual filename edit changed before input.' }
        $filename=[IO.Path]::GetFullPath('replacement.ass',$Context.Directory)
        $readback=$Context.Session.SetFileName($edit.hwnd,$filename,$candidate.thread_id,$Context.Deadline)
        if (![StringComparer]::Ordinal.Equals($filename,$readback)) { throw 'Open chooser filename did not read back exactly after actual input.' }
        $buttonId=1
        $proof=@{kind='open';title=$active.title;pid=$Context.Pid;owner_hwnd=$Packet.owner_hwnd;ui_thread_id=$Packet.ui_thread_id;dialog_thread_id=$candidate.thread_id;dialog_id=$candidate.hwnd;active_input_sequence=$Context.Sequence;active_native_sequence=$active.native_sequence;wildcard=$active.wildcard;relative_path='replacement.ass';filename_written=$filename;filename_readback=$readback;edit_hwnd=$edit.hwnd;filename_control=$fileControl;button_id=$buttonId;required_button_ids=@(1,2);buttons=$buttons}
        $Context.OpenDialogs.Add($proof); ++$Context.OpenCount
    } else {
        $position=$Context.Dialogs.Count
        if ($position -ge $Packet.expected_dialogs.Count -or $Packet.expected_dialogs[$position].kind -cne $active.kind) { throw 'Actual native API request is not next in this declared input transaction.' }
        $buttonId=$Packet.expected_dialogs[$position].button_id
        $proof=@{kind=$active.kind;title=$active.title;text=$active.text;pid=$Context.Pid;owner_hwnd=$Packet.owner_hwnd;ui_thread_id=$Packet.ui_thread_id;dialog_thread_id=$candidate.thread_id;dialog_id=$candidate.hwnd;active_input_sequence=$Context.Sequence;active_native_sequence=$active.native_sequence;button_id=$buttonId;required_button_ids=$active.required_button_ids;buttons=$buttons}
        $Context.Dialogs.Add($proof)
    }
    $nativeButtonId=if ($active.kind -ceq 'save-error') {2} else {$buttonId}
    $proof.native_button_id=$nativeButtonId
    CloseExit-SaveDiagnostic $Context (Join-Path $Context.Diagnostics ($stem+'-validated-before-click.json')) $proof
    CloseExit-GuardNativeCurrent $Context $Packet $active
    $button=$buttons[[string]$buttonId].native
    $live=$Context.Session.ValidateOwner($button.hwnd,$candidate.thread_id,$Context.Deadline)
    if ($live.class_name -cne 'Button' -or !$live.visible -or !$live.enabled -or $live.control_id -ne $nativeButtonId -or $live.title -cne $button.title) { throw 'Proved native button changed before input.' }
    $Context.Session.PostButton($button.hwnd,$candidate.thread_id,$Context.Deadline)
    $Context.LastNativeSequence=$active.native_sequence
    $Context.PostedEnter=$active; $Context.PostedPacket=$Packet
    $Context.FinalPosted=$Packet.final_close -and $Context.Dialogs.Count -eq $Packet.expected_dialogs.Count
}
function CloseExit-WaitDialogs($Context, $Packet) {
    do {
        $null=CloseExit-TimeLeft $Context; CloseExit-PollNative $Context $Packet
        if ($Context.FinalPosted) { return }
        $complete=CloseExit-ConsumeNativeCompletion $Context
        $openComplete=$Packet.action -cne 'open-subtitle' -or $Context.OpenCount -eq 1
        if ($Context.Dialogs.Count -eq $Packet.expected_dialogs.Count -and $openComplete) {
            if ($complete) { return }
            if ($Context.PostedEnter.kind -ceq 'save-error' -and $Context.PostedEnter.completion_boundary -ceq 'notification-proof-and-ui-fence') {
                $windows=@($Context.Session.Inventory($Context.Deadline))
                if (!@($windows | Where-Object {$_.class_name -ceq '#32770' -and $_.visible}).Count) { return }
            }
        }
        Start-Sleep -Milliseconds 10
    } while ($true)
}
function CloseExit-ExecuteInput($Context, $Packet) {
    $tree=CloseExit-Controls $Context $Packet
    $window=CloseExit-ResolveWindow $tree $Packet.target_native_id $Packet.window_title
    if (!$window) { throw 'Published input target native window is not present in fresh Controls.' }
    $id=[string]$Packet.target_native_id
    $target=$null
    if (Has-ExactKey $Packet.parameters 'target') {
        $target=CloseExit-ResolveTarget $tree $Packet
        if (!$target) { throw 'Published allocated input control is not present in fresh Controls.' }
    }
    switch ($Packet.action) {
        'body-edit' {
            if (!$target) { throw 'Body input requires its exact actual control target.' }
            CloseExit-Io $Context $Packet $id ('!LeftClick:'+($target.target.center -join ','))
            CloseExit-Io $Context $Packet $id '!KeyPress:Ctrl+A'
            CloseExit-Io $Context $Packet $id '!KeyPress:Backspace'
            CloseExit-Io $Context $Packet $id ('!Type:'+$Packet.parameters.text)
        }
        'preferences-colors' {
            if (!$target -or $Packet.parameters.item_text -cne 'Colors' -or !(CloseExit-Integer $Packet.parameters.index) -or $Packet.parameters.index -lt 0 -or $Packet.parameters.index -gt 64) { throw 'Colors tree selection lacks its exact finite actual target.' }
            $labels=@(CloseExit-Nodes $target.node | ForEach-Object {$_} | Where-Object {$_.elementText -ceq 'Colors'})
            if ($labels.Count -ne 1) { throw 'Fresh actual Preferences tree does not expose the unique Colors item.' }
            CloseExit-Io $Context $Packet $id ('!LeftClick:'+($target.target.center -join ','))
            CloseExit-Io $Context $Packet $id '!KeyPress:Home'
            for ($index=0;$index -lt $Packet.parameters.index;++$index) { CloseExit-Io $Context $Packet $id '!KeyPress:Down' }
            CloseExit-Io $Context $Packet $id '!KeyPress:Enter'
        }
        'preferences-scroll-restore' {
            if (!$target) { throw 'Preferences wheel requires its actual viewport target.' }
            CloseExit-Io $Context $Packet $id ('!MouseMove:'+($target.target.center -join ','))
            $direction=if ($Packet.parameters.direction -ceq 'up') {'Up'} else {'Down'}
            CloseExit-Io $Context $Packet $id ('!MouseWheel'+$direction+':1')
        }
        'preferences-click' {
            if (!$target) { throw 'Preferences click requires its actual rendered button target.' }
            CloseExit-Io $Context $Packet $id ('!LeftClick:'+($target.target.center -join ','))
        }
        'preferences-open' {
            CloseExit-Io $Context $Packet $id '!KeyPress:Alt+W'
            $popup=CloseExit-Menu $Context $Packet @('Options...')
            CloseExit-Io $Context $Packet ([string]$Packet.owner_native_id) '!KeyPress:O'
        }
        {$_ -in @('subtitle-close','app-exit')} {
            CloseExit-Io $Context $Packet $id '!KeyPress:Alt+F'
            $popup=CloseExit-Menu $Context $Packet @('Open Subtitles...','Close','Exit')
            $key=if ($Packet.action -ceq 'subtitle-close') {'L'} else {'X'}
            CloseExit-Io $Context $Packet ([string]$Packet.owner_native_id) ('!KeyPress:'+$key) -MayOpenNative
        }
        'native-close' { CloseExit-Io $Context $Packet $id '!Exit' -MayOpenNative }
        'open-subtitle' { CloseExit-Io $Context $Packet $id '!KeyPress:Ctrl+O' -MayOpenNative }
        'key' {
            if ($Packet.parameters.keys -ceq 'X') {
                $popup=CloseExit-Menu $Context $Packet @('Open Subtitles...','Close','Exit')
                if ($popup.windowId -cne $id) { throw 'File Exit input no longer addresses the same actual allocated popup.' }
            }
            CloseExit-Io $Context $Packet $(if ($Packet.parameters.keys -ceq 'X') {[string]$Packet.owner_native_id} else {$id}) ('!KeyPress:'+$Packet.parameters.keys) -MayOpenNative:($Packet.parameters.keys -ceq 'X')
        }
        default { throw 'Unhandled finite close/exit action.' }
    }
    if ($Packet.expected_dialogs.Count -or $Packet.action -ceq 'open-subtitle') { CloseExit-WaitDialogs $Context $Packet }
    if (!$Packet.final_close) { $null=CloseExit-Controls $Context $Packet; return $true }
    return $false
}
function CloseExit-ValidateResponse($Response, $Packet) {
    Require-Fields $Response @('schema','sequence','phase','pid','status','detail','controls_fence','native_dialogs','open_dialogs')
    foreach ($name in @('schema','sequence','pid')) { if (!(CloseExit-Integer $Response[$name]) -or $Response[$name] -ne $Packet[$name]) { throw 'Response identity is stale, foreign or not typed.' } }
    if ($Response.phase -cne $Packet.phase -or $Response.status -cne 'submitted' -or $Response.detail -cne '' -or $Response.controls_fence -isnot [bool] -or (!$Packet.final_close -and !$Response.controls_fence) -or $Response.native_dialogs -isnot [Array] -or $Response.native_dialogs.Count -ne $Packet.expected_dialogs.Count -or $Response.open_dialogs -isnot [Array] -or $Response.open_dialogs.Count -ne $(if ($Packet.action -ceq 'open-subtitle') {1} else {0})) { throw 'Input response lacks a successful exact transaction and actual nonfinal UI fence.' }
}
function CloseExit-ValidateBridgeArtifacts($Report, [string] $Directory, [string] $ProfileDirectory, [string] $EditedBody) {
    Require-Fields $Report @('input_source','input_count','native_requests','open_dialogs','open_dialog_requests','open_dialog_returns','open_return_path')
    if ($Report.input_source -cne 'standard-AutomationService-Controls-IO-and-external-native-worker' -or !(CloseExit-Integer $Report.input_count) -or $Report.input_count -le 0 -or $Report.native_requests -isnot [Array] -or $Report.open_dialogs -isnot [Array]) { throw 'The producer did not retain actual standard-service input provenance.' }
    $diagnostics=Join-Path $Directory 'diagnostics'
    $complete=Read-Json (Join-Path $diagnostics 'driver-complete.json')
    Require-Fields $complete @('phase','pid','input_count','business_dialog_count','open_dialogs','final_submitted')
    $contract=CloseExit-Case $Report.phase
    if ($complete.phase -cne $Report.phase -or $complete.pid -ne $Report.pid -or $complete.input_count -ne $Report.input_count -or $complete.business_dialog_count -ne $contract.dialogs.Count -or $complete.final_submitted -isnot [bool] -or !$complete.final_submitted) { throw 'External driver completion differs from the independent process/input contract.' }
    Assert-Config $Report.native_requests (Read-Json (Join-Path $diagnostics 'native-request-history.json')) 'retained-actual-native-requests' $Directory
    Assert-Config $Report.open_dialogs (Read-Json (Join-Path $diagnostics 'open-dialogs.json')) 'retained-actual-open-dialogs' $Directory
    Assert-Config $Report.open_dialogs $complete.open_dialogs 'driver-open-dialogs' $Directory
    CloseExit-ValidateNativeFileSet $diagnostics $Report.native_requests.Count
    if (@(Get-ChildItem -LiteralPath $diagnostics -File -Filter 'request-*.json').Count -ne $Report.input_count -or @(Get-ChildItem -LiteralPath $diagnostics -File -Filter 'response-*.json').Count -ne $Report.input_count) { throw 'Immutable bridge sequence files are missing or unexpected.' }
    $context=@{Sequence=1;Phase=$Report.phase;Pid=$Report.pid;Contract=$contract;Owner=$null;BusinessCursor=0;EditedBody=$EditedBody;OpenCount=0}
    $nativeSequence=0; $businessIndex=0; $finalCount=0
    for ($sequence=1;$sequence -le $Report.input_count;++$sequence) {
        $context.Sequence=$sequence
        $packet=Read-Json (Join-Path $diagnostics ('request-{0:D6}.json' -f $sequence))
        CloseExit-ValidateRequest $packet $context
        if ($packet.owner_hwnd -ne $Report.owner_hwnd -or $packet.owner_native_id -ne $Report.snapshots[0].owner.native_id -or $packet.ui_thread_id -ne $Report.ui_thread_id) { throw 'Retained input escaped the actual editor process/window.' }
        if (!$context.Owner) { $context.Owner=@{ui_thread_id=$packet.ui_thread_id;owner_hwnd=$packet.owner_hwnd;owner_native_id=$packet.owner_native_id;deadline_tick_ms=$packet.deadline_tick_ms} }
        $response=Read-Json (Join-Path $diagnostics ('response-{0:D6}.json' -f $sequence))
        CloseExit-ValidateResponse $response $packet
        if ($packet.final_close) { ++$finalCount; if ($sequence -ne $Report.input_count) { throw 'Final retirement input did not end the immutable input sequence.' } }
        foreach ($proof in @($response.open_dialogs)+@($response.native_dialogs)) {
            ++$nativeSequence
            Require-Fields $proof @('kind','title','pid','owner_hwnd','ui_thread_id','dialog_thread_id','dialog_id','active_input_sequence','active_native_sequence','button_id','native_button_id','required_button_ids','buttons')
            if ($proof.active_input_sequence -ne $sequence -or $proof.active_native_sequence -ne $nativeSequence -or $nativeSequence -gt $Report.native_requests.Count) { throw 'External proof reordered or duplicated actual native API sequences.' }
            $request=$Report.native_requests[$nativeSequence-1]
            Require-Fields $request @('active','completed','returned')
            if ($request.active -isnot [bool] -or $request.active -or $request.completed -isnot [bool] -or !$request.completed -or $request.returned -isnot [bool] -or ($proof.kind -cne 'save-error' -and !$request.returned) -or ($proof.kind -ceq 'save-error' -and ($request.returned -or $request.completion_boundary -cne 'notification-proof-and-ui-fence'))) { throw 'Native API completion/notification boundary differs from its actual contract.' }
            $enter=CloseExit-ReadLive (CloseExit-NativeStatePath $diagnostics $nativeSequence 'enter')
            $completed=CloseExit-ReadLive (CloseExit-NativeStatePath $diagnostics $nativeSequence 'completed')
            CloseExit-ValidateNativeState $enter $packet $nativeSequence 'enter'
            CloseExit-ValidateNativeState $completed $packet $nativeSequence 'completed' $enter
            $originalCompletion=[Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
            foreach ($key in $completed.Keys) { if ($key -cnotin @('schema','phase','transition')) { $originalCompletion[$key]=$completed[$key] } }
            if ((Config-Diff $request $originalCompletion).Count) { throw 'The immutable completion differs from the full original-shaped native history.' }
            $stem='native-{0:D6}-{1:D6}' -f $sequence,$nativeSequence
            $observed=Read-Json (Join-Path $diagnostics ($stem+'-uia.json'))
            $active=$observed.active_request
            Assert-Config $enter $active ('retained-immutable-native-enter-'+$nativeSequence) $Directory
            $candidates=(Read-Json (Join-Path $diagnostics ($stem+'-last-candidates.json'))).windows
            $candidate=@($candidates | Where-Object {$_.hwnd -eq $proof.dialog_id})
            if ($candidate.Count -ne 1) { throw 'Retained native/UIA proof lacks its exact concrete dialog HWND.' }
            $buttons=CloseExit-ValidateNative $active $candidate[0] $observed.observation $packet $nativeSequence
            if (!$buttons) { throw 'Retained native proof was not actually ready for input.' }
            $nativeButtonId=if ($active.kind -ceq 'save-error') {2} else {$proof.button_id}
            if (!(CloseExit-Integer $proof.native_button_id) -or $proof.native_button_id -ne $nativeButtonId -or $buttons[[string]$proof.button_id].native.control_id -ne $nativeButtonId -or (Config-Diff $buttons $proof.buttons).Count) { throw 'Retained logical answer and complete physical button proof differ.' }
            Assert-Config $proof (Read-Json (Join-Path $diagnostics ($stem+'-validated-before-click.json'))) ('retained-native-proof-'+$nativeSequence) $Directory
            foreach ($field in @('input_sequence','native_sequence','kind','title','text','required_button_ids','pid','ui_thread_id','owner_hwnd')) { if ((Config-Diff $active[$field] $request[$field]).Count) { throw 'Active pre-input proof differs from the recorded real API request.' } }
            if ($proof.kind -ceq 'open') {
                $open=CloseExit-OpenContract
                $expectedPath=[IO.Path]::GetFullPath('replacement.ass',$ProfileDirectory)
                $fileControl=CloseExit-ResolveFileName $candidate[0] $observed.observation $packet
                if (!$fileControl -or $proof.edit_hwnd -ne $fileControl.native.hwnd -or (Config-Diff $fileControl $proof.filename_control).Count) { throw 'The retained Open filename evidence lacks its exact native hierarchy and writable UIA semantics.' }
                if ($Report.phase -cne 'loader-cancel' -or $packet.action -cne 'open-subtitle' -or $proof.title -cne $open.title -or $proof.wildcard -cne $open.wildcard -or $proof.relative_path -cne $open.relative_path -or $proof.pid -ne $Report.pid -or $proof.owner_hwnd -ne $Report.owner_hwnd -or $proof.ui_thread_id -ne $Report.ui_thread_id -or !(CloseExit-Integer $proof.dialog_thread_id) -or $proof.dialog_thread_id -le 0 -or $proof.button_id -ne 1 -or $proof.filename_written -cne $expectedPath -or $proof.filename_readback -cne $expectedPath -or $proof.edit_hwnd -le 0) { throw 'Open input proof differs from the unique real replacement chooser and exact filename.' }
                ++$context.OpenCount
            } else {
                $imported=ConvertFrom-Json -InputObject (ConvertTo-Json -InputObject $Report.native_dialogs[$businessIndex] -Depth 100) -AsHashtable -Depth 100
                foreach ($field in @('loader_loading','loader_publisher_thread_id','loader_publisher_terminated')) { if (Has-ExactKey $imported $field) { $imported.Remove($field) } }
                Assert-Config $proof $imported ('imported-native-proof-'+$businessIndex) $Directory
                ++$businessIndex
            }
        }
        $context.BusinessCursor+=$response.native_dialogs.Count
    }
    $expectedOpen=if ($Report.phase -ceq 'loader-cancel') {1} else {0}
    foreach ($field in @('open_dialog_requests','open_dialog_returns')) { if (!(CloseExit-Integer $Report[$field]) -or $Report[$field] -ne $expectedOpen) { throw 'Actual Open chooser request/return count differs from the phase contract.' } }
    if ($finalCount -ne 1 -or $nativeSequence -ne $Report.native_requests.Count -or $businessIndex -ne $contract.dialogs.Count -or $context.OpenCount -ne $expectedOpen -or $Report.open_dialogs.Count -ne $expectedOpen -or $Report.open_return_path -cne $(if ($expectedOpen) {'replacement.ass'} else {''})) { throw 'External input, native proof or actual Open return coverage is incomplete.' }
}
function Invoke-CloseExitAutomation($Session, [string] $Phase, [string] $Directory, [int] $Port, [Diagnostics.Stopwatch] $NativeWatch, [Diagnostics.Stopwatch] $WorkerWatch, [string] $EditedBody, $CleanupErrors, $StagingErrors) {
    $diagnostics=Join-Path $Directory 'diagnostics'
    $handler=$null; $client=$null; $primary=$null; $context=$null
    $cleanupBefore=$CleanupErrors.Count; $stagingBefore=$StagingErrors.Count
    try {
        $handler=[Net.Http.HttpClientHandler]::new(); $handler.UseProxy=$false
        $client=[Net.Http.HttpClient]::new($handler); $client.Timeout=[Threading.Timeout]::InfiniteTimeSpan
        $context=@{Session=$Session;Phase=$Phase;Directory=$Directory;Diagnostics=$diagnostics;Pid=$Session.Process.Id;Contract=(CloseExit-Case $Phase);Sequence=1;HttpSequence=0;Owner=$null;Deadline=([Environment]::TickCount64+60000-[long]$NativeWatch.Elapsed.TotalMilliseconds);NativeWatch=$NativeWatch;WorkerWatch=$WorkerWatch;Client=$client;Base=('http://localhost:'+ $Port+'/Automation/AegisubCloseExitFixture-'+$Session.Process.Id);BusinessCursor=0;LastNativeSequence=0;CompletedNativeSequence=0;PostedEnter=$null;PostedPacket=$null;OpenCount=0;OpenDialogs=[Collections.Generic.List[object]]::new();EditedBody=$EditedBody;FinalPosted=$false;Dialogs=$null;FinalSubmitted=$false;CleanupErrors=$CleanupErrors;StagingErrors=$StagingErrors;FinalHttp=[Collections.Generic.List[object]]::new()}
        while (!$context.FinalSubmitted -and !$Session.Process.HasExited) {
            $null=CloseExit-TimeLeft $context
            if (!(CloseExit-ConsumeNativeCompletion $context)) { Start-Sleep -Milliseconds 10; continue }
            $requestPath=Join-Path $diagnostics ('request-{0:D6}.json' -f $context.Sequence)
            if (!(Test-Path -LiteralPath $requestPath)) { Start-Sleep -Milliseconds 10; continue }
            $packet=Read-Json $requestPath
            $context.Dialogs=[Collections.Generic.List[object]]::new(); $context.FinalPosted=$false
            $response=@{schema=1;sequence=$context.Sequence;phase=$Phase;pid=$context.Pid;status='failed';detail='';controls_fence=$false;native_dialogs=@();open_dialogs=@()}
            $failure=$null
            try {
                CloseExit-ValidateRequest $packet $context
                $null=$context.Session.ValidateOwner($packet.owner_hwnd,$packet.ui_thread_id,$context.Deadline)
                if (!$context.Owner) { $context.Owner=@{ui_thread_id=$packet.ui_thread_id;owner_hwnd=$packet.owner_hwnd;owner_native_id=$packet.owner_native_id;deadline_tick_ms=$packet.deadline_tick_ms}; $context.Deadline=$packet.deadline_tick_ms }
                $response.controls_fence=CloseExit-ExecuteInput $context $packet
                $response.status='submitted'; $context.FinalSubmitted=$packet.final_close
            } catch { $failure=$_; $response.detail=$_.Exception.ToString() }
            $response.native_dialogs=$context.Dialogs.ToArray(); $response.open_dialogs=@($context.OpenDialogs | Where-Object {$_.active_input_sequence -eq $context.Sequence})
            $responseStagingFailure=$null
            try { CloseExit-WriteAtomic (Join-Path $diagnostics ('response-{0:D6}.json' -f $context.Sequence)) $response }
            catch { $responseStagingFailure=$_; $StagingErrors.Add($_); [Console]::Error.WriteLine((ConvertTo-Json -InputObject @{boundary='input-response-staging';response=$response;primary=(Error-Evidence $failure);staging=(Error-Evidence $_)} -Depth 100)) }
            foreach ($pending in $context.FinalHttp.ToArray()) { CloseExit-HttpCleanup $context $pending $null $failure $true }
            $context.FinalHttp.Clear()
            if ($failure) { throw $failure }
            if ($responseStagingFailure) { throw $responseStagingFailure }
            $context.BusinessCursor+=$context.Dialogs.Count; ++$context.Sequence
        }
        CloseExit-SaveDiagnostic $context (Join-Path $diagnostics 'driver-complete.json') @{phase=$Phase;pid=$context.Pid;input_count=($context.Sequence-1);business_dialog_count=$context.BusinessCursor;open_dialogs=$context.OpenDialogs.ToArray();final_submitted=$context.FinalSubmitted}
        if (!$context.FinalSubmitted -or $context.BusinessCursor -ne $context.Contract.dialogs.Count -or $context.OpenCount -ne $(if ($Phase -ceq 'loader-cancel') {1} else {0})) { throw 'The producer exited before the complete independent input/dialog contract was submitted.' }
    } catch { $primary=$_ }
    finally {
        if ($context) { foreach ($pending in $context.FinalHttp.ToArray()) { CloseExit-HttpCleanup $context $pending $null $primary $true }; $context.FinalHttp.Clear() }
        if ($client) { try { $client.Dispose() } catch { $CleanupErrors.Add($_) } }
        if ($handler) { try { $handler.Dispose() } catch { $CleanupErrors.Add($_) } }
        try {
            $last=$Context.Session.LastUiaObservation
            Save-Json (Join-Path $diagnostics 'driver-last-uia-observation.json') @{phase=$Phase;pid=$Session.Process.Id;observation_matches_current_pid=($null -ne $last -and $last.expected_pid -eq $Session.Process.Id);observation=$last;primary_error=(Error-Evidence $primary)}
        }
        catch { $StagingErrors.Add($_); [Console]::Error.WriteLine((ConvertTo-Json -InputObject @{boundary='last-UIA-observation-staging';primary=(Error-Evidence $primary);staging=(Error-Evidence $_)} -Depth 100)) }
    }
    if ($primary) { throw $primary }
    if ($CleanupErrors.Count -gt $cleanupBefore) { throw $CleanupErrors[$cleanupBefore] }
    if ($StagingErrors.Count -gt $stagingBefore) { throw $StagingErrors[$stagingBefore] }
}
