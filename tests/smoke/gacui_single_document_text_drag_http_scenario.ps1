$script:singleDocumentDragCases=@(
    'EntrySingleDocumentUnicodeDragMoveAndSingleHistoryCompose',
    'EntrySingleDocumentUnicodeCtrlCopyAndSingleHistoryCompose',
    'EntrySingleDocumentDragCancelLateReleaseAndRenderedMarkerCompose'
)
$script:singleDocumentExpectedCases=@($singleDocumentCases[0..1])+@($singleDocumentDragCases)+@($singleDocumentCases[2..12])
function SingleDocument-DragInvariant($After,$Before,[string]$Body) {
    SingleDocument-Require ($After.state.grid.fields.body.text -ceq $Body -and $After.state.ass.events.Count -eq 1 -and
        $After.state.ass.events[0] -ceq $Before.state.ass.events[0].Replace($Before.state.grid.fields.body.text,$Body)) 'Body drag changed more than the exact authored event text.'
    $excluded=@('revision','committed_revision','modified','can_undo','can_redo','bookmark')
    SingleDocument-Require (($After.state.document|Select-Object * -ExcludeProperty $excluded|ConvertTo-Json -Depth 12 -Compress) -ceq
        ($Before.state.document|Select-Object * -ExcludeProperty $excluded|ConvertTo-Json -Depth 12 -Compress)) 'Body drag changed primary ownership, selected/active rows or draft state.'
    foreach($name in 'styles','info','row_ids','extradata','attachments') {
        SingleDocument-Require (($After.state.ass.$name|ConvertTo-Json -Depth 12 -Compress) -ceq ($Before.state.ass.$name|ConvertTo-Json -Depth 12 -Compress)) ('Body drag changed ASS '+$name)
    }
    foreach($name in $Before.state.grid.fields.PSObject.Properties.Name|Where-Object {$_ -cne 'body'}) {
        SingleDocument-Require ($After.state.grid.fields.$name.text -ceq $Before.state.grid.fields.$name.text) ('Body drag changed an independent editor field: '+$name)
    }
    SingleDocument-Require (($After.state.grid.subtitle_recent.path -join "`n") -ceq ($Before.state.grid.subtitle_recent.path -join "`n") -and
        $After.state.video.source_generation -eq $Before.state.video.source_generation -and $After.state.video.open_revision -eq $Before.state.video.open_revision -and
        $After.state.secondary.source_revision -eq $Before.state.secondary.source_revision -and $After.state.secondary.path -ceq $Before.state.secondary.path) 'Body drag replaced media, secondary source or subtitle MRU.'
}
function SingleDocument-DragSelection([string]$Id,[string]$Body) {
    $current=Grid-Observe ($Id+'-focus');Entry-ClickTarget (Grid-Field $current 'body');Entry-Key 'Ctrl+Home'
    Entry-Key 'Shift+Right';Entry-Key 'Shift+Right'
    return Grid-Wait ($Id+'-selected') {param($s) $s.grid.fields.body.text -ceq $Body -and $s.grid.fields.body.focused -and
        $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 3 -and $s.document.bookmark.insertion_point -eq 3 -and
        $s.grid.body_drag.phase -eq 0 -and !$s.capturing -and $s.grid.body_drag.single_paragraph -and
        $s.grid.body_drag.targets.Count -eq 2 -and @($s.grid.body_drag.targets|Where-Object {!$_.visible}).Count -eq 0}
}
function SingleDocument-BodyMouse([string]$Id,$Sample,[int]$Offset,[uint32]$Message,[uint32]$Flags) {
    Check-Process
    $geometry=Grid-MainClient $Sample
    $native=Entry-NativeWindow $Sample $Sample.tree.MainWindow
    SingleDocument-Require ($native.hwnd -eq $Sample.state.hwnd -and $native.window.Enabled -and $native.window.ProcessId -eq $session.Process.Id) 'Drag input lost its fresh Controls/native main owner.'
    $targets=@($Sample.state.grid.body_drag.targets|Where-Object {$_.offset -eq $Offset -and $_.visible})
    SingleDocument-Require ($targets.Count -eq 1) 'Drag input lacks a unique scalar-safe, ancestor-contained stock caret target.'
    $target=$targets[0]
    SingleDocument-Require ($target.device_x -ge 0 -and $target.device_y -ge 0 -and $target.device_x -lt $geometry.client.Right -and $target.device_y -lt $geometry.client.Bottom) 'Drag input escapes its actual native client.'
    $receipt=[ResizeProbeDesktop+EntryBodyMouseReceipt]::new()
    try {
        $session.SendEntryBodyMouse($native.hwnd,$Sample.state.video.host.thread_id,$geometry.dpi,$target.device_x,$target.device_y,$Message,$Flags,$script:bodyDragDeadlineTick,$receipt)
    } finally {
        [ordered]@{id=$Id;sequence=$Sample.state.sequence;window_id=$Sample.state.window_id;target=$target;receipt=$receipt}|
            ConvertTo-Json -Depth 8 -Compress|Add-Content (Join-Path $outputPath 'single-body-drag-native.jsonl') -Encoding utf8NoBOM
    }
    SingleDocument-Require ($receipt.Delivered -eq $true -and $receipt.NonInputDesktop -eq $true -and $receipt.DpiRestored -eq $true -and
        !$receipt.PrimaryError -and !$receipt.RestoreError -and $receipt.FinishedTick -lt $script:bodyDragDeadlineTick) 'Drag native completion, non-input desktop or caller restoration is incomplete.'
}
function SingleDocument-MarkerPixels([string]$Id,$Area,$Color) {
    $stream=[IO.File]::OpenRead((Join-Path $outputPath ($Id+'.bmp')));$bitmap=$null
    try {
        $bitmap=[Drawing.Bitmap]::new([IO.Stream]$stream)
        $x=[int][Math]::Floor(($Area.x1+$Area.x2-1)/2);$top=[int]$Area.y1+1;$bottom=[int]$Area.y2-1
        SingleDocument-Require ($x -ge 0 -and $x -lt $bitmap.Width -and $top -ge 0 -and $bottom -le $bitmap.Height -and $bottom-$top -ge 5) 'Actual marker image lacks its complete native ROI.'
        $count=0
        for($y=$top;$y -lt $bottom;$y++) {$pixel=$bitmap.GetPixel($x,$y);if($pixel.R -eq $Color.r -and $pixel.G -eq $Color.g -and $pixel.B -eq $Color.b){$count++}}
        return [pscustomobject]@{count=$count;height=$bottom-$top;x=$x;top=$top;bottom=$bottom}
    } finally {if($bitmap){$bitmap.Dispose()};$stream.Dispose()}
}
function SingleDocument-DragPreview([string]$Id,$Before,[bool]$Copy) {
    $flags=[uint32]$(if($Copy){9}else{1})
    Entry-CaptureImage ($Id+'-before') $Before.tree
    SingleDocument-BodyMouse ($Id+'-down') $Before 1 0x201 $flags
    $armed=Grid-Wait ($Id+'-armed') {param($s) $s.grid.body_drag.phase -eq 1 -and $s.capture_hwnd -eq $s.hwnd}
    Project-PreserveMain $armed $Before
    SingleDocument-BodyMouse ($Id+'-move') $armed $Before.state.grid.fields.body.text.Length 0x200 $flags
    $preview=Grid-Wait ($Id+'-preview') {param($s) $s.grid.body_drag.phase -eq 2 -and $s.grid.body_drag.target_valid -and
        $s.grid.body_drag.target_utf16 -eq $Before.state.grid.fields.body.text.Length -and $s.grid.body_drag.copy -eq $Copy -and $s.capture_hwnd -eq $s.hwnd}
    Project-PreserveMain $preview $Before
    SingleDocument-Require ($preview.state.grid.body_drag.marker.x2-$preview.state.grid.body_drag.marker.x1 -eq $(if($Copy){4}else{2})) 'Move/copy marker did not retain its distinct live allocation.'
    Entry-CaptureImage ($Id+'-preview') $preview.tree
    $drag=$preview.state.grid.body_drag
    $baseline=SingleDocument-MarkerPixels ($Id+'-before') $drag.native_marker $drag.foreground
    $pixels=SingleDocument-MarkerPixels ($Id+'-preview') $drag.native_marker $drag.foreground
    SingleDocument-Require ($pixels.count -ge $pixels.height-1 -and $baseline.count -lt $pixels.count-3) 'Actual composed GPU drop marker is absent although drag state reports a valid target.'
    $result.drag_marker_receipts+=@{id=$Id;process_id=$session.Process.Id;hwnd=$preview.state.hwnd;sequence=$preview.state.sequence;copy=$Copy;area=$drag.native_marker;color=$drag.foreground;before=$baseline;preview=$pixels}
    return $preview
}
function SingleDocument-DragClearedImage([string]$Id,$After,$Preview) {
    SingleDocument-Require ($After.state.grid.body_drag.phase -eq 0 -and !$After.state.capturing -and
        $After.state.grid.body_drag.marker.x1 -eq $After.state.grid.body_drag.marker.x2) 'Completed/cancelled drag retained its native capture or marker.'
    Entry-CaptureImage ($Id+'-clear') $After.tree
    $pixels=SingleDocument-MarkerPixels ($Id+'-clear') $Preview.state.grid.body_drag.native_marker $Preview.state.grid.body_drag.foreground
    $receipt=$result.drag_marker_receipts[-1]
    SingleDocument-Require ($receipt.id -ceq $Id -and $pixels.count -lt $receipt.preview.count-3) 'Actual composed GPU drop marker remained after completion/cancellation.'
    $receipt.clear=$pixels
}
function SingleDocument-DragHistory([string]$Id,$Before,$Committed,[string]$Body) {
    SingleDocument-DragInvariant $Committed $Before $Body
    SingleDocument-Require ($Committed.state.document.revision -eq $Before.state.document.revision+1 -and
        $Committed.state.document.committed_revision -eq $Before.state.document.committed_revision+1 -and $Committed.state.document.can_undo -and !$Committed.state.document.can_redo) 'One drag did not create exactly one committed document revision.'
    Entry-Key 'Ctrl+Z'
    $undone=Grid-Wait ($Id+'-undo') {param($s) $s.grid.fields.body.text -ceq $Before.state.grid.fields.body.text -and $s.document.can_redo}
    SingleDocument-DragInvariant $undone $Before $Before.state.grid.fields.body.text
    SingleDocument-Require (($undone.state.document.bookmark|ConvertTo-Json -Compress) -ceq ($Before.state.document.bookmark|ConvertTo-Json -Compress)) 'One drag Undo did not restore its exact Unicode selection bookmark.'
    Entry-Key 'Ctrl+Y'
    $redone=Grid-Wait ($Id+'-redo') {param($s) $s.grid.fields.body.text -ceq $Body -and !$s.document.can_redo}
    SingleDocument-DragInvariant $redone $Committed $Body
    SingleDocument-Require (($redone.state.document.bookmark|ConvertTo-Json -Compress) -ceq ($Committed.state.document.bookmark|ConvertTo-Json -Compress)) 'One drag Redo did not restore its exact committed Unicode bookmark.'
    $result.drag_history_receipts+=@{id=$Id;process_id=$session.Process.Id;hwnd=$Before.state.hwnd;before_revision=$Before.state.document.revision;committed_revision=$Committed.state.document.revision;before=$Before.state.document.bookmark;committed=$Committed.state.document.bookmark;undone=$undone.state.document.bookmark;redone=$redone.state.document.bookmark;body=$Body}
    return $redone
}
function SingleDocument-TextDragCompose($Before) {
    $result.drag_marker_receipts=@();$result.drag_history_receipts=@()
    $script:bodyDragDeadlineTick=[Environment]::TickCount64+[long]($workerTimeout*1000-$watch.ElapsedMilliseconds)
    $initial='你😀{\c&H00FF00&\alpha&H80&}Primary combined Ω'
    $moved='{\c&H00FF00&\alpha&H80&}Primary combined Ω你😀'
    $copied='你😀{\c&H00FF00&\alpha&H80&}Primary combined Ω你😀'
    SingleDocument-Require ($Before.state.grid.fields.body.text -ceq $initial) 'Composed drag did not start from the independently authored color/alpha/Unicode body.'
    $selected=SingleDocument-DragSelection 'single-drag-move' $initial
    $preview=SingleDocument-DragPreview 'single-drag-move' $selected $false
    SingleDocument-BodyMouse 'single-drag-move-up' $preview $initial.Length 0x202 0
    $committed=Grid-Wait 'single-drag-move-released' {param($s) $s.grid.body_drag.phase -eq 0 -and !$s.capturing}
    SingleDocument-Require ($committed.state.grid.fields.body.text -ceq $moved) 'Released real-entry Unicode move did not commit its exact authored body.'
    $null=SingleDocument-DragHistory 'single-drag-move' $selected $committed $moved
    Entry-Key 'Ctrl+Z'
    $restored=Grid-Wait 'single-drag-move-restored' {param($s) $s.grid.fields.body.text -ceq $initial -and $s.document.can_redo}
    SingleDocument-DragClearedImage 'single-drag-move' $restored $preview
    Entry-Evidence $singleDocumentDragCases[0] $restored.tree

    $selected=SingleDocument-DragSelection 'single-drag-copy' $initial
    $preview=SingleDocument-DragPreview 'single-drag-copy' $selected $true
    SingleDocument-BodyMouse 'single-drag-copy-up' $preview $initial.Length 0x202 8
    $committed=Grid-Wait 'single-drag-copy-released' {param($s) $s.grid.body_drag.phase -eq 0 -and !$s.capturing}
    SingleDocument-Require ($committed.state.grid.fields.body.text -ceq $copied) 'Released real-entry Unicode Ctrl-copy did not commit its exact authored body.'
    $null=SingleDocument-DragHistory 'single-drag-copy' $selected $committed $copied
    $selected=SingleDocument-DragSelection 'single-drag-cancel' $copied
    SingleDocument-DragClearedImage 'single-drag-copy' $selected $preview
    Entry-Evidence $singleDocumentDragCases[1] $selected.tree

    $preview=SingleDocument-DragPreview 'single-drag-cancel' $selected $false
    SingleDocument-BodyMouse 'single-drag-cancel-mode' $preview $copied.Length 0x1F 0
    $cancelled=Grid-Wait 'single-drag-cancelled' {param($s) $s.grid.body_drag.phase -eq 0 -and !$s.capturing}
    Project-PreserveMain $cancelled $selected
    SingleDocument-BodyMouse 'single-drag-late-up' $cancelled $copied.Length 0x202 0
    $late=Grid-Observe 'single-drag-after-late-up'
    Project-PreserveMain $late $selected
    SingleDocument-DragClearedImage 'single-drag-cancel' $late $preview
    Entry-Evidence $singleDocumentDragCases[2] $late.tree
    return $late
}
