function Invoke-LayoutResNotNow {
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        $tree = (Request 'Controls') | ConvertFrom-Json
        if ($tree.WindowManagement -cne 'MultiWindow') { throw 'Video properties require the actual multi-window tree.' }
        $prompts = @($tree.SubWindows | Where-Object { $_.title -ceq 'LayoutRes not set' })
        if ($prompts.Count -gt 1) { throw 'Video load exposed duplicate LayoutRes prompts.' }
        if ($prompts.Count -eq 1) { break }
        Start-Sleep -Milliseconds 16
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    if ($prompts.Count -ne 1 -or !$prompts[0].windowId -or !$prompts[0].composition) { throw 'Video load did not expose the expected LayoutRes choice within five seconds.' }
    $prompt = $prompts[0]
    $s = Wait-State { param($s) !$s.owner_enabled }
    $revision = $s.revision
    $active = $s.active
    $canUndo = $s.can_undo
    $canRedo = $s.can_redo
    $nodes = [Collections.Generic.List[object]]::new()
    $pending = [Collections.Generic.Stack[object]]::new()
    $pending.Push($prompt.composition)
    while ($pending.Count) {
        $node = $pending.Pop()
        $nodes.Add($node)
        foreach ($child in $node.children) { $pending.Push($child) }
    }
    $notNow = @($nodes | Where-Object { $_.elementText -ceq 'Not now' })
    $setVideo = @($nodes | Where-Object { $_.elementText -ceq 'Set to video resolution' })
    $ok = @($nodes | Where-Object { $_.elementText -ceq 'OK' })
    $lists = @($nodes | Where-Object { $_.control -ceq 'TextList' })
    $rows = @($nodes | Where-Object { $_.control -ceq 'ListItemBackground' })
    if ($notNow.Count -ne 1 -or $setVideo.Count -ne 1 -or $ok.Count -ne 1 -or $lists.Count -ne 1 -or $rows.Count -ne 2) { throw 'LayoutRes choice did not contain the exact existing two choices and OK action.' }
    foreach ($target in @($notNow[0], $ok[0])) {
        $b = $target.bounds
        if ($b.x2 -le $b.x1 -or $b.y2 -le $b.y1) { throw 'LayoutRes native target has no usable geometry.' }
        $x = [int](($b.x1 + $b.x2) / 2)
        $y = [int](($b.y1 + $b.y2) / 2)
        $null = Request 'IO' ([string]$prompt.windowId) "!LeftClick:$x,$y"
    }
    $s = Wait-State { param($s) $s.owner_enabled }
    $tree = (Request 'Controls') | ConvertFrom-Json
    if (@($tree.SubWindows | Where-Object { $_.title -ceq 'LayoutRes not set' }).Count -ne 0 -or $s.revision -ne $revision) { throw 'Declining LayoutRes did not close its owned modal without changing document history.' }
    if ($s.active -ne $active -or $s.can_undo -ne $canUndo -or $s.can_redo -ne $canRedo) { throw 'Declining LayoutRes changed the active row or Undo/Redo availability.' }
    return $s
}
