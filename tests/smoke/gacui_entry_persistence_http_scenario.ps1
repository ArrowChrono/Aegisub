function Check-Process {
    if($watch.Elapsed.TotalSeconds -ge $workerTimeout) {throw ('Entry E2E exceeded its finite '+$workerTimeout+'-second worker deadline.')}
    if($session -and $session.Process.HasExited) {throw 'Real entry exited before the scenario completed.'}
}
function Entry-Request([string]$Operation,[string]$WindowId='',[string]$Command='') {
    Check-Process
    if(!$session -or $base -cne "http://localhost:$Port/Automation/AegisubGac-$($session.Process.Id)") {throw 'HTTP requests require the current owned child process lifetime route.'}
    $script:sequence++
    $requestStarted=$watch.ElapsedMilliseconds
    [ordered]@{sequence=$sequence;phase=$phase;process_id=$session.Process.Id;http_base=$base;operation=$Operation;window_id=$WindowId;command=$Command;request_timeout_seconds=3;started_elapsed_ms=$requestStarted;started_tick_ms=[Environment]::TickCount64;started_utc=[DateTime]::UtcNow.ToString('O')} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'request-starts.jsonl') -Encoding utf8NoBOM
    if($WindowId) {$null=$session.ValidateEntryWindow($WindowId)}
    $response=$null
    try {
        if($Operation -eq 'Controls') {$response=$client.GetAsync("$base/Controls").GetAwaiter().GetResult()}
        else {
            $content=[Net.Http.ByteArrayContent]::new([Text.Encoding]::UTF8.GetBytes($Command))
            $content.Headers.TryAddWithoutValidation('Content-Type','application/json; charset=utf8') | Out-Null
            try {$response=$client.PostAsync("$base/IO/$WindowId",$content).GetAwaiter().GetResult()} finally {$content.Dispose()}
        }
        if(!$response.IsSuccessStatusCode) {throw "Native HTTP returned $([int]$response.StatusCode)."}
        $bytes=$response.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult()
        $requestCompleted=$watch.ElapsedMilliseconds;$requestCompletedTick=[Environment]::TickCount64
        $file="request-$('{0:d5}' -f $sequence)-$Operation.json"
        [IO.File]::WriteAllBytes((Join-Path $outputPath $file),$bytes)
        $body=[Text.UTF8Encoding]::new($false,$true).GetString($bytes)
        [ordered]@{sequence=$sequence;phase=$phase;process_id=$session.Process.Id;http_base=$base;operation=$Operation;window_id=$WindowId;command=$Command;response_file=$file;completed_elapsed_ms=$requestCompleted;completed_tick_ms=$requestCompletedTick;elapsed_ms=$requestCompleted-$requestStarted} | ConvertTo-Json -Compress | Add-Content (Join-Path $outputPath 'requests.jsonl') -Encoding utf8NoBOM
        if($Operation -eq 'IO' -and $body -cne 'Queued') {throw "Native IO rejected input: $body"}
        return $body
    } finally {if($response) {$response.Dispose()}}
}
function Entry-Tree {return (Entry-Request 'Controls') | ConvertFrom-Json}
function Entry-ReadWorkflowObservation([string]$Path) {
    $stream=[IO.FileStream]::new($Path,[IO.FileMode]::Open,[IO.FileAccess]::Read,([IO.FileShare]::Read -bor [IO.FileShare]::Delete))
    try {
        $reader=[IO.StreamReader]::new($stream,[Text.Encoding]::UTF8,$true,1024,$true)
        try {return $reader.ReadToEnd()} finally {$reader.Dispose()}
    } finally {$stream.Dispose()}
}
function Entry-SubmitWorkflowObservation([long]$Sequence,[string]$WindowId,[switch]$Grid,[ValidateSet('','font-add','font-remove')][string]$FontAction='') {
    $directory=Join-Path $outputPath 'profile/artifacts'
    $temporary=Join-Path $directory 'workflow.request.tmp';$request=Join-Path $directory 'workflow.request';$response=Join-Path $directory 'workflow.result'
    if((Test-Path -LiteralPath $request) -or (Test-Path -LiteralPath $temporary)) {throw 'Previous workflow observation request was not consumed.'}
    $retired=$null;$retiredProcess=$null;$retiredExited=$false
    if(Test-Path -LiteralPath $response) {
        $previous=(Entry-ReadWorkflowObservation $response)|ConvertFrom-Json
        $sameProcess=$previous.process_id -eq $session.Process.Id
        $priorExits=@($result.launches|Where-Object {$_.process_id -eq $previous.process_id -and $_.exit_code -eq 0})
        if($previous.sequence -ne $Sequence-1 -or (!$sameProcess -and $priorExits.Count -ne 1) -or ($sameProcess -and $previous.window_id -cne $WindowId)) {throw 'Previous workflow result differs from the completed owned request.'}
        $retired=$previous.sequence
        $retiredProcess=$previous.process_id;$retiredExited=!$sameProcess
        Remove-Item -LiteralPath $response
    }
    $resultPresent=Test-Path -LiteralPath $response
    [ordered]@{request_sequence=$Sequence;retired_sequence=$retired;retired_process_id=$retiredProcess;retired_owner_exited=$retiredExited;process_id=$session.Process.Id;window_id=$WindowId;result_exists_before_request=$resultPresent}|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'workflow-handoffs.jsonl') -Encoding utf8NoBOM
    if($resultPresent) {throw 'Workflow result ownership was not handed back before the next request.'}
    if($Grid -and $FontAction) {throw 'Font actions and the grid scope must be requested separately.'}
    $scope=if($FontAction){' '+$FontAction}elseif($Grid){' grid'}else{''}
    [IO.File]::WriteAllText($temporary,"$Sequence $WindowId$scope")
    [IO.File]::Move($temporary,$request)
}
function Entry-Wait([scriptblock]$Predicate,[switch]$Starting) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        try {$tree=Entry-Tree} catch {
            if(!$Starting -or ($_.Exception -isnot [Net.Http.HttpRequestException] -and $_.Exception.InnerException -isnot [Net.Http.HttpRequestException])) {throw}
            Start-Sleep -Milliseconds 50
            continue
        }
        if(& $Predicate $tree) {return $tree}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Native Controls did not reach the required behavior within five seconds.'
}
function Entry-Window($Tree,[string]$Title='') {
    if($Tree.WindowManagement -cne 'MultiWindow') {throw 'Expected actual native multi-window Controls.'}
    if(!$Title) {$window=$Tree.MainWindow}
    else {
        $matches=@(@($Tree.MainWindow)+@($Tree.SubWindows)+@($Tree.Popups) | Where-Object {$_.title -ceq $Title})
        if($matches.Count -ne 1) {throw "Native window '$Title' was not unique."}
        $window=$matches[0]
    }
    if(!$window.windowId -or !$window.composition) {throw 'Native window identity/composition is missing.'}
    $null=$session.ValidateEntryWindow([string]$window.windowId)
    return $window
}
function Entry-Nodes($Window) {
    $pending=[Collections.Generic.Stack[object]]::new()
    $pending.Push(@{node=$Window.composition;ancestors=@()})
    while($pending.Count) {
        $item=$pending.Pop();$node=$item.node
        [pscustomobject]@{node=$node;ancestors=$item.ancestors;window=$Window}
        foreach($child in $node.children) {$pending.Push(@{node=$child;ancestors=@($item.ancestors)+@($node)})}
    }
}
function Entry-NodeText($Node) {
    if($null -ne $Node.elementText) {return [string]$Node.elementText}
    if($Node.elementDocument) {
        $xml=[xml]$Node.elementDocument
        $content=@($xml.SelectNodes('/Doc/Content'))
        if($content.Count -ne 1) {throw 'Native document element must have exactly one Doc/Content text node.'}
        return [string]$content[0].InnerText
    }
    return ''
}
function Entry-BodyText($Node) {
    $xml=[xml]$Node.elementDocument;$content=@($xml.SelectNodes('/Doc/Content'));$paragraphs=@($xml.SelectNodes('/Doc/Content/p'))
    if($content.Count -ne 1 -or $paragraphs.Count -ne 1 -or $content[0].ChildNodes.Count -ne 1){throw 'ASS body must expose one native document paragraph.'}
    foreach($child in @($paragraphs[0].SelectNodes('.//node()'))) {
        if($child.NodeType -eq [Xml.XmlNodeType]::Text){continue}
        if($child.NodeType -ne [Xml.XmlNodeType]::Element -or $child.Name -cnotin @('nop','font','b','b-','i','i-','u','u-','s','s-','ha','va','na','div','sp','tab','br')){throw 'ASS body contains unsupported native document content.'}
        if($child.Name -cin @('sp','tab','br') -and ($child.HasChildNodes -or $child.Attributes.Count)){throw 'ASS body contains malformed native whitespace content.'}
    }
    foreach($token in @($content[0].SelectNodes('.//sp|.//tab|.//br'))) {
        $value=switch($token.Name){sp {' '};tab {"`t"};br {"`r`n"}}
        $null=$token.ParentNode.ReplaceChild($xml.CreateTextNode($value),$token)
    }
    return [string]$paragraphs[0].InnerText
}
function Entry-Visible($Node,$Window) {
    $b=$Node.bounds;$w=$Window.bounds
    return $b.x2 -gt $b.x1 -and $b.y2 -gt $b.y1 -and $b.x1 -ge $w.x1 -and $b.y1 -ge $w.y1 -and $b.x2 -le $w.x2 -and $b.y2 -le $w.y2
}
function Entry-Caption($Window,[string]$Caption,[string]$Within='') {
    $matches=@(Entry-Nodes $Window | Where-Object {
        (Entry-NodeText $_.node) -ceq $Caption -and (Entry-Visible $_.node $Window) -and
        (!$Within -or @($_.ancestors | Where-Object {$_.control -eq $Within}).Count)
    })
    if($matches.Count -ne 1) {throw "Visible caption '$Caption' was not unique (found $($matches.Count))."}
    return $matches[0]
}
function Entry-Point($Target) {
    $b=$Target.node.bounds
    return @([int](($b.x1+$b.x2)/2),[int](($b.y1+$b.y2)/2))
}
function Entry-ClickTarget($Target,[switch]$Hover) {
    $p=Entry-Point $Target
    $command=$(if($Hover){'MouseMove'}else{'LeftClick'})
    $null=Entry-Request 'IO' $Target.window.windowId ("!"+$command+':'+$p[0]+','+$p[1])
}
function Entry-Click([string]$Caption,[string]$Title='', [string]$Within='') {
    $window=Entry-Window (Entry-Tree) $Title
    Entry-ClickTarget (Entry-Caption $window $Caption $Within)
}
function Entry-Key([string]$Key,[string]$Title='') {
    $window=Entry-Window (Entry-Tree) $Title
    $null=Entry-Request 'IO' $window.windowId ("!KeyPress:"+$Key)
}
function Entry-PreferencesGeometry($Window,$NativeBounds) {
    $nodes=@(Entry-Nodes $Window)
    $footer=@();$ready=$true
    foreach($caption in @('OK','Cancel','Apply')) {
        $labels=@($nodes | Where-Object {(Entry-NodeText $_.node) -ceq $caption})
        if($labels.Count -gt 1) {throw 'Preferences footer caption is not unique.'}
        if(!$labels.Count) {$ready=$false;$footer+=@{caption=$caption;present=$false};continue}
        $label=$labels[0];$buttons=@($label.ancestors | Where-Object {$_.control -ceq 'Button'})
        if($buttons.Count -ne 1) {throw 'Preferences footer label must belong to exactly one Button.'}
        $button=$buttons[0];$contained=$true
        foreach($target in @($label.node,$button)) {
            $clips=@($Window.bounds,$NativeBounds)
            foreach($ancestor in $label.ancestors) {
                if([object]::ReferenceEquals($target,$ancestor)) {break}
                $clips+= $ancestor.bounds
            }
            foreach($bounds in $clips) {
                if(!(Entry-Visible $target ([pscustomobject]@{bounds=$bounds}))) {$contained=$false}
            }
        }
        if(!$contained) {$ready=$false}
        $footer+=@{caption=$caption;present=$true;label=$label.node.bounds;button=$button.bounds;ancestors=@($label.ancestors | ForEach-Object {$_.bounds});contained=$contained}
    }
    return [pscustomobject]@{ready=$ready;window_id=$Window.windowId;window_bounds=$Window.bounds;native_client_logical=$NativeBounds;footer=$footer}
}
function Entry-ObservePreferences($Tree) {
    $windows=@($Tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'})
    if($windows.Count -gt 1) {throw 'Preferences opened more than one native window.'}
    if(!$windows.Count) {return $null}
    $window=Entry-Window $Tree 'Preferences'
    $main=$session.ValidateEntryWindow([string]$Tree.MainWindow.windowId)
    $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.ProcessId -eq $session.Process.Id})
    $native=@($tops | Where-Object {$_.Text -ceq 'Preferences' -and $_.Visible})
    $owner=@($tops | Where-Object {$_.Handle -eq $main})
    if($native.Count -ne 1 -or $native[0].Owner -ne $main -or $native[0].Class -cne 'VczhWindow' -or !$native[0].Enabled -or $owner.Count -ne 1 -or $owner[0].Enabled) {throw 'Preferences native modal owner/identity contract failed.'}
    $physical=$session.OwnedClientBounds($native[0].Handle);$dpi=$session.OwnedWindowDpi($native[0].Handle)
    $logical=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$physical.Right*96/$dpi);y2=[long][Math]::Truncate([long]$physical.Bottom*96/$dpi)}
    $sample=Entry-PreferencesGeometry $window $logical
    $sample | Add-Member -NotePropertyMembers @{process_id=$session.Process.Id;hwnd=$native[0].Handle;owner=$main;native_client_physical=$physical;dpi=$dpi;controls_sequence=$sequence}
    $null=$session.ValidateOwnedWindow($native[0].Handle)
    $sample | ConvertTo-Json -Depth 8 -Compress | Add-Content (Join-Path $outputPath 'preferences-readiness.jsonl') -Encoding utf8NoBOM
    return $sample
}
function Entry-WaitPreferences {
    $identity=@{window=$null;hwnd=$null}
    return Entry-Wait {
        param($tree)
        $sample=Entry-ObservePreferences $tree
        if(!$sample) {return $false}
        if($null -eq $identity.window) {$identity.window=$sample.window_id;$identity.hwnd=$sample.hwnd}
        elseif($identity.window -cne $sample.window_id -or $identity.hwnd -ne $sample.hwnd) {throw 'Preferences changed native window identity while awaiting its initial layout.'}
        return $sample.ready
    }
}
function Entry-Preferences {
    Entry-Key 'Ctrl+Shift+P'
    return Entry-WaitPreferences
}
function Entry-Page([string]$Page) {
    $ready=Entry-Wait {
        param($tree)
        $w=Entry-Window $tree 'Preferences'
        $nodes=@(Entry-Nodes $w)
        $anchors=@{}
        foreach($caption in @('General','Advanced')) {
            $items=@($nodes | Where-Object {(Entry-NodeText $_.node) -ceq $caption -and @($_.ancestors | Where-Object {$_.control -ceq 'TreeView'}).Count})
            if(!$items.Count) {return $false}
            if($items.Count -ne 1) {throw 'Unexpected duplicate semantic TreeView root anchor while awaiting realization.'}
            $anchors[$caption]=$items[0]
        }
        $view=@($anchors.General.ancestors | Where-Object {$_.control -ceq 'TreeView'})
        if($view.Count -ne 1) {throw 'The General root anchor must belong to one actual TreeView.'}
        $items=@($nodes | Where-Object {
            (Entry-NodeText $_.node) -ceq $Page -and
            @($_.ancestors | Where-Object {[object]::ReferenceEquals($_,$view[0])}).Count -and
            ($Page -in @('Colors','Commands Bar','Hotkeys') -or $_.node.bounds.x1 -eq $anchors.General.node.bounds.x1)
        })
        if(!$items.Count) {return $false}
        if($items.Count -ne 1) {throw 'Unexpected duplicate semantic TreeView page at its actual hierarchy level while awaiting realization.'}
        return $true
    }
    $window=Entry-Window $ready 'Preferences'
    $general=Entry-Caption $window 'General' 'TreeView'
    $advanced=Entry-Caption $window 'Advanced' 'TreeView'
    $views=@($general.ancestors | Where-Object {$_.control -ceq 'TreeView'})
    $advancedViews=@($advanced.ancestors | Where-Object {$_.control -ceq 'TreeView'})
    if($views.Count -ne 1 -or $advancedViews.Count -ne 1 -or ![object]::ReferenceEquals($views[0],$advancedViews[0]) -or $general.node.bounds.x1 -ne $advanced.node.bounds.x1) {throw 'Root page anchors must be siblings at the same indentation in one actual TreeView.'}
    $matches=@(Entry-Nodes $window | Where-Object {
        (Entry-NodeText $_.node) -ceq $Page -and (Entry-Visible $_.node $window) -and
        @($_.ancestors | Where-Object {[object]::ReferenceEquals($_,$views[0])}).Count
    })
    if($Page -notin @('Colors','Commands Bar','Hotkeys')) {$matches=@($matches | Where-Object {$_.node.bounds.x1 -eq $general.node.bounds.x1})}
    if($matches.Count -ne 1) {throw 'Requested semantic page is not unique at its actual tree hierarchy level.'}
    if($Page -in @('Colors','Commands Bar','Hotkeys')) {
        $interface=Entry-Caption $window 'Interface' 'TreeView'
        $backup=Entry-Caption $window 'Backup' 'TreeView'
        if($matches[0].node.bounds.x1 -le $interface.node.bounds.x1 -or $matches[0].node.bounds.y1 -le $interface.node.bounds.y2 -or $matches[0].node.bounds.y2 -ge $backup.node.bounds.y1) {throw 'The requested page must be an indented Interface child before the Backup root sibling.'}
    }
    $b=$matches[0].node.bounds;$v=$views[0].bounds
    $clipped=@{x1=[Math]::Max($b.x1,$v.x1);y1=[Math]::Max($b.y1,$v.y1);x2=[Math]::Min($b.x2,$v.x2);y2=[Math]::Min($b.y2,$v.y2)}
    if($clipped.x2 -le $clipped.x1 -or $clipped.y2 -le $clipped.y1) {throw 'Requested actual tree item is outside its viewport.'}
    Entry-ClickTarget ([pscustomobject]@{node=[pscustomobject]@{bounds=$clipped};window=$window})
    $null=Entry-Wait {param($tree) @($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
}
function Entry-WithinScrollViews($Target) {
    $b=$Target.node.bounds
    foreach($ancestor in $Target.ancestors | Where-Object {$_.control -ceq 'ScrollView'}) {
        $v=$ancestor.bounds
        if($b.x1 -lt $v.x1 -or $b.y1 -lt $v.y1 -or $b.x2 -gt $v.x2 -or $b.y2 -gt $v.y2) {return $false}
    }
    return $true
}
function Entry-Field([string]$Caption,[string]$Title='Preferences',[string]$Kind='TextBox') {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    $pendingScrollBounds=$null;$previousGeometry=$null
    do {
        $window=Entry-Window (Entry-Tree) $Title
        $nodes=@(Entry-Nodes $window)
        $labels=@($nodes | Where-Object {(Entry-NodeText $_.node) -ceq $Caption})
        if($labels.Count -gt 1) {throw "The real form has multiple labels for '$Caption'."}
        if($labels.Count -eq 1) {
            $label=$labels[0];$b=$label.node.bounds
            $labelBounds=$b | ConvertTo-Json -Compress
            if($null -ne $pendingScrollBounds) {
                if($labelBounds -ceq $pendingScrollBounds) {continue}
                $pendingScrollBounds=$null
            }
            $fields=@()
            if((Entry-Visible $label.node $window) -and (Entry-WithinScrollViews $label)) {
                $fields=@($nodes | Where-Object {
                    $_.node.control -match $Kind -and (Entry-Visible $_.node $window) -and (Entry-WithinScrollViews $_) -and
                    $_.node.bounds.x1 -ge $b.x2 -and $_.node.bounds.y1 -le ($b.y1+$b.y2)/2 -and $_.node.bounds.y2 -ge ($b.y1+$b.y2)/2
                } | Sort-Object {$_.node.bounds.x1})
            }
            if($fields.Count) {
                $geometry=[ordered]@{window=$window.bounds;label=$b;field=$fields[0].node.bounds;viewports=@($label.ancestors | Where-Object {$_.control -ceq 'ScrollView'} | ForEach-Object {$_.bounds})} | ConvertTo-Json -Depth 4 -Compress
                if($geometry -cne $previousGeometry) {$previousGeometry=$geometry;continue}
                return $fields[0]
            }
            $scrollViews=@($label.ancestors | Where-Object {$_.control -ceq 'ScrollView'})
            if(!$scrollViews.Count) {continue}
            $viewport=$scrollViews[-1]
            if(!(Entry-Visible $viewport $window)) {continue}
            $viewBounds=$viewport.bounds
            $direction=if($b.x1 -lt $viewBounds.x1){'Left'}elseif($b.x2 -gt $viewBounds.x2){'Right'}elseif($b.y1 -lt $viewBounds.y1){'Up'}else{'Down'}
            $p=Entry-Point ([pscustomobject]@{node=$viewport})
            $pendingScrollBounds=$labelBounds;$previousGeometry=$null
            $null=Entry-Request 'IO' $window.windowId ("!MouseMove:"+$p[0]+','+$p[1])
            $null=Entry-Request 'IO' $window.windowId "!MouseWheel${direction}:3"
        } else {$previousGeometry=$null}
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw "The real form did not expose a stable $Kind control beside '$Caption' within five seconds."
}
function Entry-TypeTarget($Target,[string]$Value) {
    Entry-ClickTarget $Target
    $null=Entry-Request 'IO' $Target.window.windowId '!KeyPress:Ctrl+A'
    if($Value.Length) {$null=Entry-Request 'IO' $Target.window.windowId ("!Type:"+$Value)}
    else {$null=Entry-Request 'IO' $Target.window.windowId '!KeyPress:Backspace'}
}
function Entry-Form([string]$Caption,[string]$Value) {Entry-TypeTarget (Entry-Field $Caption) $Value}
function Entry-FormReadback([string]$Caption,[string]$Expected,[string]$Kind='TextBox',[string]$Title='Preferences') {
    $field=Entry-Field $Caption $Title -Kind $Kind
    $readback=@(Entry-Nodes $field.window | Where-Object {
        ($_.node.elementDocument -or $null -ne $_.node.elementText) -and
        $_.node.bounds.x1 -ge $field.node.bounds.x1 -and $_.node.bounds.x2 -le $field.node.bounds.x2 -and
        $_.node.bounds.y1 -ge $field.node.bounds.y1 -and $_.node.bounds.y2 -le $field.node.bounds.y2 -and
        (Entry-NodeText $_.node) -ceq $Expected
    })
    if($readback.Count -ne 1) {throw "Real '$Caption' $Kind did not expose exactly the expected '$Expected' value."}
    return $field
}
function Entry-PickPreferenceColor([string]$Field,[int[]]$Rgb,[switch]$Readback,[string]$CaptureId) {
    Entry-ClickTarget (Entry-Field $Field -Kind 'Button')
    $null=Entry-Wait {
        param($tree)
        $windows=@($tree.SubWindows | Where-Object {$_.title -ceq 'Select Color'})
        if($windows.Count -gt 1) {throw 'Preferences opened more than one real color picker.'}
        return $windows.Count -eq 1 -and @(Entry-Nodes $windows[0] | Where-Object {(Entry-NodeText $_.node) -ceq 'OK' -and (Entry-Visible $_.node $windows[0])}).Count -eq 1
    }
    foreach($channel in @(@('Red:',$Rgb[0]),@('Green:',$Rgb[1]),@('Blue:',$Rgb[2]))) {
        if(!$Readback) {Entry-TypeTarget (Entry-Field $channel[0] 'Select Color') ([string]$channel[1])}
        $null=Entry-FormReadback $channel[0] ([string]$channel[1]) -Title 'Select Color'
    }
    if($CaptureId) {Entry-CaptureImage $CaptureId (Entry-Tree) 'Select Color'}
    Entry-Click $(if($Readback){'Cancel'}else{'OK'}) 'Select Color'
    return Entry-Wait {param($tree) !@($tree.SubWindows | Where-Object {$_.title -ceq 'Select Color'}).Count -and @($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
}
function Entry-GridBackground([int[]]$Rgb,[switch]$Readback) {
    Entry-Page 'Colors'
    $capture=if($Readback){'grid-background-fresh-picker'}else{''}
    return Entry-PickPreferenceColor 'Standard background' $Rgb -Readback:$Readback -CaptureId $capture
}
function Entry-GridBackgroundConfiguration($Stored) {
    if($Stored.Colour.'Subtitle Grid'.Background.Background -isnot [string] -or $Stored.Colour.'Subtitle Grid'.Background.Background -cne 'rgb(31, 67, 109)') {throw 'Grid standard background did not persist the exact independent RGB literal.'}
}
function Entry-ResolutionConfiguration($Stored) {
    $resolution=$Stored.Subtitle.'Default Resolution'
    if($resolution.Auto -isnot [bool] -or $resolution.Auto -ne $false -or $resolution.Width -isnot [long] -or $resolution.Width -ne 1920 -or $resolution.Height -isnot [long] -or $resolution.Height -ne 1080 -or $Stored.Video.'Script Resolution Mismatch' -isnot [long] -or $Stored.Video.'Script Resolution Mismatch' -ne 0) {throw 'Script Resolution did not persist exact manual 1920x1080 and Never settings.'}
}
function Entry-CaptureImage([string]$Id,$Tree,[string]$Title='',$NativeWindow=$null) {
    if($Id -cnotmatch '^[A-Za-z][A-Za-z0-9-]+$') {throw 'Capture artifact identifier is not safe.'}
    $window=if($null -eq $NativeWindow) {Entry-Window $Tree $Title} else {$NativeWindow}
    $owned=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Text -ceq $window.title})
    if(!$owned.Count -or ($null -eq $NativeWindow -and $owned.Count -ne 1)) {throw 'Capture must identify the actual owned HWND by native window title.'}
    $captureDirectory=Join-Path $outputPath 'profile/artifacts'
    $requestPath=Join-Path $captureDirectory 'capture.request'
    $temporaryPath=Join-Path $captureDirectory 'capture.request.tmp'
    $responsePath=Join-Path $captureDirectory 'capture.result'
    if((Test-Path -LiteralPath $requestPath) -or (Test-Path -LiteralPath $temporaryPath)) {throw 'Another native capture request is pending.'}
    if(Test-Path -LiteralPath $responsePath) {
        $previousBytes=[IO.File]::ReadAllBytes($responsePath)
        if($previousBytes.Length -gt 4096) {throw 'Previous capture metadata is unexpectedly large.'}
        $previous=[Text.UTF8Encoding]::new($false,$true).GetString($previousBytes) | ConvertFrom-Json
        if($previous.sequence -ne $captureSequence) {throw 'Previous native capture result does not match the consumed sequence.'}
        [IO.File]::WriteAllBytes((Join-Path $outputPath ('capture-result-'+$captureSequence+'.json')),$previousBytes)
        Remove-Item -LiteralPath $responsePath
    }
    $script:captureSequence++
    $expectedSequence=$captureSequence
    [IO.File]::WriteAllText($temporaryPath,([string]$expectedSequence+' '+[string]$window.windowId),[Text.UTF8Encoding]::new($false,$true))
    [IO.File]::Move($temporaryPath,$requestPath)
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    $metadata=$null
    do {
        Check-Process
        if(Test-Path -LiteralPath $responsePath) {
            $raw=[IO.File]::ReadAllBytes($responsePath)
            [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'-capture.json')),$raw)
            if($raw.Length -gt 4096) {throw 'Native capture metadata is unexpectedly large.'}
            $metadata=[Text.UTF8Encoding]::new($false,$true).GetString($raw) | ConvertFrom-Json
            if($metadata.sequence -ne $expectedSequence) {throw 'Native capture returned a stale or foreign sequence.'}
            break
        }
        Start-Sleep -Milliseconds 16
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(!$metadata) {throw 'Native final-composition capture did not publish its result within five seconds.'}
    if($metadata.success -isnot [bool]) {throw 'Native capture result is missing its boolean success status.'}
    if(!$metadata.success) {
        $errorPath=Join-Path $captureDirectory 'capture.error.txt'
        if(Test-Path -LiteralPath $errorPath) {Copy-Item -LiteralPath $errorPath -Destination (Join-Path $outputPath ($Id+'-capture-error.txt'))}
        throw 'Actual native final-composition capture failed; inspect the retained capture error.'
    }
    $expectedFilename='capture-'+$expectedSequence+'.bmp'
    $owned=@($owned | Where-Object {$_.Handle -eq $metadata.hwnd})
    if($owned.Count -ne 1) {throw 'Capture window identity is absent from the current process native inventory.'}
    if($metadata.window_id -isnot [string] -or $metadata.window_id -cne [string]$window.windowId -or $metadata.process_id -ne $session.Process.Id -or $metadata.hwnd -ne $owned[0].Handle -or $metadata.filename -cne $expectedFilename -or $metadata.error_file -cne '') {throw 'Native capture sequence/window/PID/HWND/filename identity does not match the requested owned window.'}
    $null=$session.ValidateOwnedWindow([long]$metadata.hwnd)
    $source=Join-Path $captureDirectory $expectedFilename
    if(!(Test-Path -LiteralPath $source -PathType Leaf)) {throw 'Native capture result was published without its complete BMP.'}
    $bmp=Join-Path $outputPath ($Id+'.bmp')
    Copy-Item -LiteralPath $source -Destination $bmp
    $colors=[ResizeProbeDesktop]::CaptureColorLowerBound($bmp)
    if($colors -lt 8) {throw 'Actual native GPU capture lacks a rendered composition; black pixels are not visual evidence.'}
    Add-Type -AssemblyName System.Drawing
    # GDI+ filename overloads reject long artifact paths even when managed file
    # IO and native capture support them. Keep the input alive through decoding
    # and use a managed output stream too, without changing captured pixels.
    $inputStream=[IO.File]::OpenRead($bmp)
    $bitmap=$null
    try {
        $bitmap=[Drawing.Bitmap]::new([IO.Stream]$inputStream)
        $physicalWidth=$bitmap.Width;$physicalHeight=$bitmap.Height
        $dpi=$session.OwnedWindowDpi([long]$metadata.hwnd)
        $logicalWidth=[long][Math]::Floor(([long]$physicalWidth*96)/$dpi)
        $logicalHeight=[long][Math]::Floor(([long]$physicalHeight*96)/$dpi)
        if($metadata.client_width -le 0 -or $metadata.client_height -le 0 -or $physicalWidth -ne $metadata.client_width -or $physicalHeight -ne $metadata.client_height -or $logicalWidth -ne ($window.bounds.x2-$window.bounds.x1) -or $logicalHeight -ne ($window.bounds.y2-$window.bounds.y1)) {throw 'Actual GPU/native physical dimensions or exact owned-window DPI conversion differ from Controls logical bounds.'}
        $outputStream=[IO.File]::Open((Join-Path $outputPath ($Id+'.png')),[IO.FileMode]::Create,[IO.FileAccess]::Write,[IO.FileShare]::None)
        try {$bitmap.Save([IO.Stream]$outputStream,[Drawing.Imaging.ImageFormat]::Png)} finally {$outputStream.Dispose()}
    } finally {if($bitmap){$bitmap.Dispose()};$inputStream.Dispose()}
    $result['capture_method']='direct2d-final-composition-gpu-readback'
    if(!$result.Contains('captures')) {$result['captures']=@()}
    $result.captures+= [ordered]@{id=$Id;sequence=$expectedSequence;process_id=$metadata.process_id;hwnd=$metadata.hwnd;window_id=$metadata.window_id;width=$metadata.client_width;height=$metadata.client_height;physical_width=$physicalWidth;physical_height=$physicalHeight;dpi=$dpi;logical_width=$logicalWidth;logical_height=$logicalHeight;distinct_colors_lower_bound=$colors;metadata_file=($Id+'-capture.json')}
}
function Entry-Evidence([string]$Id,$Tree,[switch]$Image) {
    if($Id -cnotmatch '^Entry[A-Za-z0-9]+$' -or $Id -in $result.assertions) {throw 'Evidence IDs must be safe and unique.'}
    $Tree | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    if($Image) {
        Entry-CaptureImage $Id $Tree
    }
    $result.assertions+= $Id
}
function Entry-ClosePreferences {
    Entry-Click 'Cancel' 'Preferences'
    return Entry-Wait {param($tree) !@($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count}
}
function Entry-Config {return [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json}
function Entry-Hotkey([string]$Expected) {
    $hotkey=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/hotkey.json')) | ConvertFrom-Json
    if(($hotkey.Default.'app/options' -join ',') -cne $Expected) {throw 'Persisted app/options hotkey differs from the independent expected binding.'}
}
function Entry-Fonts($Tree,[int]$Size,[string]$Body) {
    $window=Entry-Window $Tree
    $rows=@(Entry-Nodes $window | Where-Object {(Entry-NodeText $_.node) -ceq $Body -and $_.node.element -cmatch ('^Label:#[0-9A-Fa-f]{8},[^,]*,'+[string]$Size+'(?:,Ellipse)?$')})
    if(!$rows.Count) {throw 'A real rendered subtitle-grid row did not consume the configured font size.'}
}
function Entry-Start([string]$Phase,[string]$AutomationTitle='Automation',[string]$ReadyTitle='AegisubGac | No document',[string[]]$Arguments=$null,[switch]$ExpectLoadError,[int]$ExpectedAutomationModals=2,[switch]$ExpectTextImport,[switch]$ExpectFpsChoice,[switch]$ExpectMatroskaTrack) {
    if($ExpectMatroskaTrack -and ($ExpectTextImport -or $ExpectLoadError -or $ExpectFpsChoice)){throw 'Matroska startup readiness cannot be combined with another pending dialog boundary.'}
    if($ExpectFpsChoice -and ($ExpectTextImport -or $ExpectLoadError)){throw 'FPS startup readiness cannot be combined with another pending dialog boundary.'}
    $script:phase=$Phase
    $executableHash=(Get-FileHash -Algorithm SHA256 -LiteralPath $executablePath).Hash
    $actualArguments=if($null -eq $Arguments){[string[]]@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port)}else{$Arguments}
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]$actualArguments,$outputPath)
    $startup=[AttachmentShellInput]::WaitForStartup($session.OwnedDesktopHandle,$session.Process,($workerTimeout*1000-$watch.ElapsedMilliseconds),$AutomationTitle,$ReadyTitle,$ExpectLoadError.IsPresent,$ExpectedAutomationModals,$ExpectTextImport.IsPresent,$ExpectFpsChoice.IsPresent,$ExpectMatroskaTrack.IsPresent)
    $startup | ConvertTo-Json -Depth 12 | Set-Content (Join-Path $outputPath ('startup-'+$phase+'-native.json')) -Encoding utf8NoBOM
    if($startup.error) {throw $startup.error}
    $isolationPath=Join-Path $outputPath 'profile/artifacts/desktop-isolation.tsv'
    $isolation=@(Import-Csv -LiteralPath $isolationPath -Delimiter "`t")
    if($isolation.Count -ne 1 -or $isolation[0].pid -cne [string]$session.Process.Id -or
       $isolation[0].thread -cnotmatch '^[1-9][0-9]*$' -or $isolation[0].uoi_io_query_succeeded -cne '1' -or
       $isolation[0].receives_input -cne '0' -or $isolation[0].desktop_prefix_verified -cne '1') {
        throw 'Real-entry non-input desktop receipt does not identify this process lifetime.'
    }
    $isolationReceipt="desktop-isolation-$phase.tsv"
    $isolationReceiptPath=Join-Path $outputPath $isolationReceipt
    if(Test-Path -LiteralPath $isolationReceiptPath) {throw 'Real-entry desktop receipt for this phase already exists.'}
    Copy-Item -LiteralPath $isolationPath -Destination $isolationReceiptPath
    Check-Process
    $script:base="http://localhost:$Port/Automation/AegisubGac-$($session.Process.Id)"
    $spawn=[ordered]@{phase=$phase;process_id=$session.Process.Id;executable=[IO.Path]::GetRelativePath($repo,$executablePath);executable_sha256=$executableHash;http_base=$base;profile_directory=[IO.Path]::GetRelativePath($repo,(Join-Path $outputPath 'profile'));arguments=@($actualArguments);expected_automation_modals=$ExpectedAutomationModals;expected_load_error=$ExpectLoadError.IsPresent;native_inventory_status='not_requested';desktop_isolation_receipt=$isolationReceipt}
    $spawnPath=Join-Path $outputPath ('spawn-'+$phase+'.json')
    $spawn | ConvertTo-Json -Depth 10 | Set-Content $spawnPath -Encoding utf8NoBOM
    Entry-DiagnosticInventory $spawn
    $spawn | ConvertTo-Json -Depth 10 | Set-Content $spawnPath -Encoding utf8NoBOM
    if($ExpectLoadError -or $ExpectTextImport -or $ExpectFpsChoice -or $ExpectMatroskaTrack) {
        return [pscustomobject]@{process_id=$startup.process_id;desktop_name=[AttachmentShellInput]::DesktopName($session.OwnedDesktopHandle);owner=$startup.owner;load_error=$startup.load_error;text_import=$startup.text_import;fps_choice=$startup.fps_choice;matroska_track=$startup.matroska_track}
    }
    $tree=Entry-Wait {param($tree) $tree.MainWindow.title -like 'AegisubGac*' -and $tree.MainWindow.composition} -Starting
    $null=Entry-Window $tree
    return $tree
}
function Entry-Stop {
    $tree=Entry-Tree;$window=Entry-Window $tree
    $session.CloseEntryWindow($window.windowId)
    $exit=$session.WaitForExit(5000)
    $result.launches+= [ordered]@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0) {throw 'Normal real-entry close returned a nonzero exit code.'}
    $session.Dispose();$script:session=$null;$script:base=$null
}
function Entry-NativePrompt($BeforeState,[string]$Title,[string]$ExpectedMessage,[string]$Artifact,[int[]]$Choices=@(),[int]$Choice=0,[scriptblock]$BeforeChoice=$null,[switch]$FollowedByPrompt,[ValidateRange(1,20)][int]$WaitSeconds=5,[switch]$ExitsProcess) {
    if($Artifact -cnotmatch '^[A-Za-z][A-Za-z0-9-]+$' -or [string]::IsNullOrWhiteSpace($Title)) {throw 'Native prompt evidence requires a safe artifact identifier and an exact title.'}
    if($ExitsProcess -and $FollowedByPrompt){throw 'An exiting native prompt cannot be followed by another prompt.'}
    if(($Choices.Count -eq 0 -and $Choice -ne 0) -or
        ($Choices.Count -gt 0 -and ($Choice -notin $Choices -or @($Choices | Sort-Object -Unique).Count -ne $Choices.Count -or @($Choices | Where-Object {$_ -le 0}).Count))) {throw 'Native prompt choice must identify one member of the exact expected button set.'}
    if($BeforeState.process_id -ne $session.Process.Id -or $session.ValidateOwnedWindow($BeforeState.hwnd) -ne $BeforeState.hwnd) {throw 'Native prompt baseline does not identify the current process main window.'}
    $proofPath=Join-Path $outputPath ($Artifact+'-native.json')
    $proof=[ordered]@{process_id=$session.Process.Id;main_hwnd=$BeforeState.hwnd;expected_title=$Title;expected_message=$ExpectedMessage;expected_choices=@($Choices);requested_choice=$Choice;initial_wait_seconds=$WaitSeconds;windows=@();children=@();dialog=$null;uia=$null;message=$null;native_choices=@();choice_button=$null;before_choice_started=$false;before_choice_completed=$false;choice_queued=$false;dialog_closed=$false;followed_by_prompt=$FollowedByPrompt.IsPresent;exits_process=$ExitsProcess.IsPresent;process_exited=$false;exit_code=$null;owner_retired=$false;process_windows_retired=$false}
    $deadline=[Diagnostics.Stopwatch]::StartNew();$dialog=$null;$buttons=@()
    try {
        do {
            Check-Process
            $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
            $proof.windows=$tops
            $owners=@($tops | Where-Object {$_.Handle -eq $BeforeState.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible -and !$_.Enabled})
            $dialogs=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible})
            if($owners.Count -eq 1 -and $dialogs.Count -eq 1 -and $dialogs[0].Enabled -and $dialogs[0].Owner -eq $BeforeState.hwnd -and $dialogs[0].Text -ceq $Title) {
                $children=@([AttachmentShellInput]::Children($dialogs[0].Handle))
                $proof.children=$children
                $buttons=@($children | Where-Object {$_.Class -ceq 'Button' -and $_.ProcessId -eq $session.Process.Id -and $_.Parent -eq $dialogs[0].Handle -and $_.Visible})
                $matches=if($Choices.Count){$buttons.Count -eq $Choices.Count -and (($buttons.Id | Sort-Object) -join ',') -ceq (($Choices | Sort-Object) -join ',')}else{$buttons.Count -eq 1}
                if($matches -and !@($buttons | Where-Object {!$_.Enabled}).Count) {$dialog=$dialogs[0];$proof.owner_before=$owners[0];break}
            }
            Start-Sleep -Milliseconds 40
        } while($deadline.Elapsed.TotalSeconds -lt $WaitSeconds)
        $proof.dialog=$dialog
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        if(!$dialog) {throw "The exact owned native prompt and button set were not observed within $WaitSeconds seconds."}
        $read=Invoke-IsolatedDesktopUia -Handle $dialog.Handle -Title $dialog.Text -Desktop $BeforeState.desktop_name -Artifact ($Artifact+'-message') -Action Read
        $proof.uia=$read.observation
        $messages=@($read.observation.Descendants | Where-Object {$_.ControlType -ceq 'ControlType.Text' -and !$_.Offscreen -and ![string]::IsNullOrWhiteSpace($_.Name)})
        if($messages.Count -ne 1) {throw 'Owned native prompt lacks one complete visible semantic message.'}
        $proof.message=$messages[0].Name
        if($ExpectedMessage -and $proof.message.Replace("`r`n","`n") -cne $ExpectedMessage.Replace("`r`n","`n")) {throw 'Owned native prompt body differs from the complete expected message.'}
        $semanticButtons=@($read.observation.Descendants | Where-Object {$_.ControlType -ceq 'ControlType.Button' -and $_.Enabled -and !$_.Offscreen -and $_.NativeWindowHandle -in $buttons.Handle})
        if($semanticButtons.Count -ne $buttons.Count) {throw 'Owned native prompt button HWNDs do not match the visible UIA semantic button set.'}
        foreach($button in $buttons) {
            $semantic=@($semanticButtons | Where-Object {$_.NativeWindowHandle -eq $button.Handle})
            if($semantic.Count -ne 1) {throw 'A native prompt button lacks a unique visible UIA semantic counterpart.'}
            $proof.native_choices+= [ordered]@{native=$button;semantic=$semantic[0]}
        }
        $selected=if($Choices.Count){@($buttons | Where-Object {$_.Id -eq $Choice})}else{@($buttons[0])}
        if($selected.Count -ne 1) {throw 'The requested native prompt choice is not unique.'}
        $proof.choice_button=$selected[0]
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        if($BeforeChoice) {
            $proof.before_choice_started=$true
            $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
            $deadline.Restart()
            $null=& $BeforeChoice
            Check-Process
            if($deadline.Elapsed.TotalSeconds -ge 5) {throw 'The native prompt before-choice action exceeded five seconds.'}
            $proof.before_choice_completed=$true
        }
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $current=@($tops | Where-Object {$_.Handle -eq $dialog.Handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled -and $_.Owner -eq $BeforeState.hwnd -and $_.Text -ceq $Title})
        $currentButton=@([AttachmentShellInput]::Children($dialog.Handle) | Where-Object {$_.Handle -eq $selected[0].Handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'Button' -and $_.Parent -eq $dialog.Handle -and $_.Id -eq $selected[0].Id -and $_.Visible -and $_.Enabled})
        if($current.Count -ne 1 -or $currentButton.Count -ne 1) {throw 'The verified native prompt or chosen direct-child button changed before input.'}
        [AttachmentShellInput]::PostClick($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$dialog.Handle,$BeforeState.hwnd,$selected[0].Handle,$selected[0].Id)
        $proof.choice_queued=$true
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        $deadline.Restart()
        do {
            if($ExitsProcess -and $watch.Elapsed.TotalSeconds -ge $workerTimeout){throw ('Entry E2E exceeded its finite '+$workerTimeout+'-second worker deadline.')}
            if($ExitsProcess -and $session.Process.HasExited) {
                $proof.process_exited=$true;$proof.exit_code=[long]$session.Process.ExitCode
                $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle));$proof.windows_after=$tops
                $proof.dialog_closed=!@($tops|Where-Object {$_.Handle -eq $dialog.Handle -and $_.ProcessId -eq $session.Process.Id}).Count
                $proof.owner_retired=!@($tops|Where-Object {$_.Handle -eq $BeforeState.hwnd -and $_.ProcessId -eq $session.Process.Id}).Count
                $proof.process_windows_retired=!@($tops|Where-Object {$_.ProcessId -eq $session.Process.Id}).Count
                if($proof.exit_code -ne 0 -or !$proof.dialog_closed -or !$proof.owner_retired -or !$proof.process_windows_retired){throw 'Terminal native prompt did not exit zero with its owned native windows retired.'}
                return $proof
            }
            if(!$ExitsProcess){Check-Process}
            $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
            $proof.windows_after=$tops
            $proof.dialog_closed=!@($tops | Where-Object {$_.Handle -eq $dialog.Handle}).Count
            $owners=@($tops | Where-Object {$_.Handle -eq $BeforeState.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible})
            $next=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible})
            if(!$ExitsProcess -and $proof.dialog_closed -and $owners.Count -eq 1 -and ($FollowedByPrompt -or ($owners[0].Enabled -and !$next.Count))) {
                $proof.owner_after=$owners[0]
                return $proof
            }
            Start-Sleep -Milliseconds 40
        } while($deadline.Elapsed.TotalSeconds -lt 5)
        if($ExitsProcess){throw 'Terminal native prompt did not exit within five seconds.'}
        if($EndpointBatch -cin @('recovery','recovery-composition')) {
            $diagnostic=[ordered]@{artifact=$Artifact;started_elapsed_ms=$watch.ElapsedMilliseconds;post_choice_elapsed_ms=$deadline.ElapsedMilliseconds;process_id=$session.Process.Id;main_hwnd=$BeforeState.hwnd;original_dialog=$dialog.Handle;original_dialog_closed=$proof.dialog_closed;requested_choice=$Choice;windows=@();owned_modals=@();capture_error=$null;staging_error=$null;native_error_code=$null;native_error_code_source='not exposed by modal observation';input_sent=$false}
            $proof.post_choice_diagnostic=$diagnostic
            try {
                Check-Process
                $windows=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
                $diagnostic.windows=@($windows|Where-Object {$_.ProcessId -eq $session.Process.Id})
                $owner=@($windows|Where-Object {$_.Handle -eq $BeforeState.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible})
                if($owner.Count -ne 1){throw 'Recovery failure diagnostic lost its original main-window identity.'}
                $diagnostic.owner=$owner[0];$diagnostic.owner_dpi=$session.OwnedWindowDpi($owner[0].Handle)
                $modals=@($windows|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Owner -eq $BeforeState.hwnd -and $_.Class -ceq '#32770' -and $_.Visible})
                foreach($modal in $modals) {
                    Check-Process
                    $entry=[ordered]@{window=$modal;dpi=$null;children=@();children_captured=$false;native_text_scope='GetWindowTextW captions; control text is observed through UIA';uia_artifact=$null;uia=$null;uia_read_complete=$false;uia_error=$null;uia_started_remaining_ms=$null;identity_after=$null;identity_preserved=$false}
                    $diagnostic.owned_modals+=,$entry
                    $entry.dpi=$session.OwnedWindowDpi($modal.Handle)
                    $entry.children=@([AttachmentShellInput]::Children($modal.Handle))
                    $entry.children_captured=$true
                    $entry.uia_artifact=$Artifact+'-post-choice-owned-'+$diagnostic.owned_modals.Count
                    try {
                        Check-Process
                        $entry.uia_started_remaining_ms=$workerTimeout*1000-$watch.ElapsedMilliseconds
                        if($entry.uia_started_remaining_ms -le 15000){throw 'Recovery diagnostic lacks remaining business time for the bounded ten-second UIA Read and disposal.'}
                        $semantic=Invoke-IsolatedDesktopUia -Handle $modal.Handle -Title $modal.Text -Desktop $BeforeState.desktop_name -Artifact $entry.uia_artifact -Action Read
                        $entry.uia=$semantic.observation;$entry.uia_read_complete=$true
                    } catch {$entry.uia_error=$_.Exception.Message}
                    $current=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.Handle -eq $modal.Handle -and $_.ProcessId -eq $session.Process.Id})
                    if($current.Count -eq 1){$entry.identity_after=$current[0];$entry.identity_preserved=$current[0].Owner -eq $BeforeState.hwnd -and $current[0].Class -ceq '#32770' -and $current[0].Visible}
                }
            } catch {$diagnostic.capture_error=$_.Exception.Message}
            finally {
                $diagnostic.completed_elapsed_ms=$watch.ElapsedMilliseconds
                try {$diagnostic|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath ($Artifact+'-post-choice-modal.json')) -Encoding utf8NoBOM}
                catch {$diagnostic.staging_error=$_.Exception.Message}
            }
        }
        throw 'Native prompt choice did not restore its required main-window/modal state within five seconds.'
    } finally {$proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM}
}
$script:entryOverwriteSequence=0
function Entry-Picker([string]$Path,[switch]$Cancel,[switch]$Timecodes,[switch]$SaveAs,[switch]$Video,[switch]$ConfirmOverwrite,[switch]$Charset,[switch]$CharsetMenu,[switch]$Audio,[switch]$AudioClip,[switch]$Keyframes) {
    if([int]$Audio.IsPresent+[int]$AudioClip.IsPresent+[int]$Keyframes.IsPresent+[int]$Charset.IsPresent+[int]$SaveAs.IsPresent+[int]$Timecodes.IsPresent+[int]$Video.IsPresent -gt 1){throw 'Select one native file chooser route.'}
    if(($CharsetMenu -and !$Charset) -or ($Charset -and ($Timecodes -or $SaveAs -or $Video -or $ConfirmOverwrite))){throw 'Explicit charset filename selection cannot be combined with another picker route.'}
    if($ConfirmOverwrite -and (!$VisualWorkflow -or !$SaveAs -or $Cancel -or !$Path)) {throw 'Owned overwrite confirmation requires the visual workflow and an accepted Save As target.'}
    $editedCancel=$Cancel -and $Path
    if($editedCancel -or $ConfirmOverwrite) {$main=Entry-Window (Entry-Tree);$mainHandle=$session.ValidateEntryWindow($main.windowId)}
    if($Audio){Entry-Menu 'Audio' 'Open audio...'} elseif($AudioClip){Entry-Menu 'Audio' 'Create audio clip'} elseif($Keyframes){Entry-Menu 'Video' 'Open Keyframes...'} elseif($Charset) {if($CharsetMenu){Entry-Menu 'File' 'Open Subtitles with Charset...'}else{Entry-Key 'Ctrl+Shift+O'}} elseif($SaveAs) {Entry-Menu 'File' 'Save Subtitles as...'} elseif($Timecodes) {Entry-Menu 'Video' 'Open Timecodes File...'} elseif($Video) {Entry-Menu 'Video' 'Open Video...'} else {Entry-Key 'Ctrl+O'}
    $deadline=[Diagnostics.Stopwatch]::StartNew();$shell=$null
    $pickerTimeline=if($Video02Workflow){,[Collections.Generic.List[object]]::new()}else{$null}
    $pickerFailure=$null
    try {
        do {
            Check-Process
            $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
            if($null -ne $pickerTimeline){$pickerTimeline.Add([ordered]@{elapsed_ms=$deadline.ElapsedMilliseconds;windows=@($tops|Where-Object ProcessId -EQ $session.Process.Id)})}
            $dialogs=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled})
            if($dialogs.Count -eq 1) {
                $owners=@($tops | Where-Object {$_.Handle -eq $dialogs[0].Owner -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and !$_.Enabled})
                $children=@([AttachmentShellInput]::Children($dialogs[0].Handle))
                $edits=@($children | Where-Object {$_.Class -ceq 'Edit' -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
                $buttons=@($children | Where-Object {$_.Class -ceq 'Button' -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled -and $_.Id -eq $(if($Cancel){2}else{1})})
                if($owners.Count -eq 1 -and $edits.Count -eq 1 -and $buttons.Count -eq 1) {$shell=@{dialog=$dialogs[0];owner=$owners[0];edit=$edits[0];button=$buttons[0]};break}
            }
            Start-Sleep -Milliseconds 40
        } while($deadline.Elapsed.TotalSeconds -lt 5)
    } catch {$pickerFailure=$_;throw}
    finally {
        if($null -ne $pickerTimeline) {
            try {ConvertTo-Json -InputObject $pickerTimeline.ToArray() -Depth 7|Set-Content (Join-Path $outputPath ('picker-timeline-'+$sequence+'.json')) -Encoding utf8NoBOM}
            catch {if(!$pickerFailure){throw};$result.picker_timeline_error=$_.Exception.Message}
        }
    }
    if(!$shell) {
        if($Video02Workflow) {
            try {
                $ownWindows=@($tops|Where-Object ProcessId -EQ $session.Process.Id)
                $nativePickers=@($ownWindows|Where-Object {$_.Class -ceq '#32770' -and $_.Text -ne ''})
                $threadIds=@($ownWindows.ThreadId|Where-Object {$_ -gt 0}|Sort-Object -Unique)
                $script:entryPickerFailureSnapshot=[ordered]@{request_sequence=$sequence;process_id=$session.Process.Id;elapsed_ms=$watch.ElapsedMilliseconds;tick=[Environment]::TickCount64;picker_wait_ms=$deadline.ElapsedMilliseconds;windows=$ownWindows;threads=@();children=@()}
                foreach($thread in $threadIds){$script:entryPickerFailureSnapshot.threads+=@([AttachmentShellInput]::ReadGuiThread($thread))}
                foreach($picker in $nativePickers){$script:entryPickerFailureSnapshot.children+=@{dialog=$picker.Handle;thread_id=$picker.ThreadId;windows=@([AttachmentShellInput]::Children($picker.Handle))}}
                $script:entryPickerFailureSnapshot|ConvertTo-Json -Depth 9|Set-Content (Join-Path $outputPath 'failure-picker-native.json') -Encoding utf8NoBOM
            } catch {$result.picker_failure_snapshot_error=$_.Exception.Message}
        }
        try {$tops | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $outputPath 'unexpected-picker.json') -Encoding utf8NoBOM}
        catch {$result.unexpected_picker_artifact_error=$_.Exception.Message}
        throw 'A unique real file picker on the owned desktop was not observed.'
    }
    if($Charset) {
        if($shell.dialog.Text -cne 'Open ASS / SSA / SRT / TXT / MicroDVD subtitles with charset'){throw 'Explicit charset route did not expose its exact restricted input chooser title.'}
        $script:entryCharsetPickerSequence++
        $charsetProof=[ordered]@{id=('charset-picker-'+$entryCharsetPickerSequence);process_id=$session.Process.Id;title=$shell.dialog.Text;menu=$CharsetMenu.IsPresent;cancel=$Cancel.IsPresent;source=[IO.Path]::GetFileName($Path);dialog=$shell.dialog;owner=$shell.owner;edit=$shell.edit;button=$shell.button}
        $charsetProof|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath ($charsetProof.id+'.json')) -Encoding utf8NoBOM
        $result.charset_pickers+=@{id=$charsetProof.id;process_id=$session.Process.Id;title=$charsetProof.title;menu=$charsetProof.menu;cancel=$charsetProof.cancel;source=$charsetProof.source}
    }
    if($editedCancel -or $ConfirmOverwrite) {
        if($shell.owner.Handle -ne $mainHandle) {throw 'Observed filename edit must belong to the original main window.'}
        $originalName=[AttachmentShellInput]::ReadPath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle)
    }
    if(!$Cancel -or $Path) {[AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle,$Path)}
    if($editedCancel) {
        $actualName=[AttachmentShellInput]::ReadPath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle)
        if($actualName -cne $Path -or $actualName -ceq $originalName) {throw 'Cancel requires a changed, fully read-back native filename.'}
        $proof=[ordered]@{process_id=$session.Process.Id;window_id=$main.windowId;dialog=$shell.dialog;owner_before=$shell.owner;edit_handle=$shell.edit.Handle;cancel_button=$shell.button;original_filename=$originalName;requested_filename=$Path;actual_filename=$actualName;dialog_closed=$false}
        $proof | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath ($phase+'-edited-cancel-picker.json')) -Encoding utf8NoBOM
    }
    if($ConfirmOverwrite) {
        $actualName=[AttachmentShellInput]::ReadPath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle)
        if($actualName -cne $Path) {throw 'Overwrite requires the complete accepted filename to match native readback.'}
        $script:entryOverwriteSequence++
        $artifact=$phase+'-overwrite-picker-'+$script:entryOverwriteSequence
        $proofPath=Join-Path $outputPath ($artifact+'.json')
        $desktop=[AttachmentShellInput]::DesktopName($session.OwnedDesktopHandle)
        $proof=[ordered]@{sequence=$script:entryOverwriteSequence;process_id=$session.Process.Id;window_id=$main.windowId;desktop_name=$desktop;dialog=$shell.dialog;owner_before=$shell.owner;edit_handle=$shell.edit.Handle;save_button=$shell.button;original_filename=$originalName;requested_filename=$Path;actual_filename=$actualName;prompt=$null;prompt_uia=$null;confirmation_action=$null;dialog_closed=$false;prompt_closed=$false}
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        $observePrompt={
            $windows=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
            $chooser=@($windows | Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Owner -eq $mainHandle -and $_.Visible})
            $owner=@($windows | Where-Object {$_.Handle -eq $mainHandle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible -and !$_.Enabled})
            if($chooser.Count -ne 1 -or $owner.Count -ne 1) {throw 'The original Save chooser/main owner chain disappeared before overwrite confirmation.'}
            $prompts=@($windows | Where-Object {$_.Owner -eq $shell.dialog.Handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled})
            if($prompts.Count -gt 1) {throw 'The Save chooser owns multiple enabled native prompts.'}
            if($prompts.Count -eq 1 -and !$chooser[0].Enabled) {return $prompts[0]}
            return $null
        }
        [AttachmentShellInput]::PostClick($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.button.Handle,$shell.button.Id)
        $deadline.Restart();$prompt=$null
        do {
            Check-Process
            $prompt=& $observePrompt
            if($prompt) {break}
            Start-Sleep -Milliseconds 40
        } while($deadline.Elapsed.TotalSeconds -lt 5)
        if(!$prompt) {throw 'The owned Save chooser did not expose overwrite confirmation within five seconds.'}
        $proof.prompt=$prompt
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        $read=Invoke-IsolatedDesktopUia -Handle $prompt.Handle -Title $prompt.Text -Desktop $desktop -Artifact ($artifact+'-prompt') -Action Read
        $proof.prompt_uia=$read.observation
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        $yes=@($read.observation.Descendants | Where-Object {$_.AutomationId -ceq 'CommandButton_6' -and $_.ControlType -ceq 'ControlType.Button' -and $_.Enabled -and !$_.Offscreen -and $_.NativeWindowHandle})
        $no=@($read.observation.Descendants | Where-Object {$_.AutomationId -ceq 'CommandButton_7' -and $_.ControlType -ceq 'ControlType.Button' -and $_.Enabled -and !$_.Offscreen -and $_.NativeWindowHandle})
        $filename=[IO.Path]::GetFileName($Path)
        $body=@($read.observation.Descendants | Where-Object {$_.ControlType -ceq 'ControlType.Text' -and !$_.Offscreen -and $_.Name.IndexOf($filename,[StringComparison]::Ordinal) -ge 0})
        if($yes.Count -ne 1 -or $no.Count -ne 1 -or $yes[0].NativeWindowHandle -eq $no[0].NativeWindowHandle -or $body.Count -ne 1) {throw 'Native overwrite confirmation lacks unique semantic Yes/No button HWNDs and the exact target filename body.'}
        $children=@([AttachmentShellInput]::Children($prompt.Handle))
        $nativeChoices=@{}
        foreach($semantic in @($yes[0],$no[0])) {
            $button=@($children | Where-Object {$_.Handle -eq $semantic.NativeWindowHandle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'Button' -and $_.Visible -and $_.Enabled})
            if($button.Count -ne 1) {throw 'The semantic overwrite button is not a unique enabled native child of its prompt.'}
            $sink=@($children | Where-Object {$_.Handle -eq $button[0].Parent -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'CtrlNotifySink'})
            if($sink.Count -ne 1) {throw 'The semantic overwrite button lost its direct native notification-sink parent.'}
            $directUi=@($children | Where-Object {$_.Handle -eq $sink[0].Parent -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'DirectUIHWND' -and $_.Parent -eq $prompt.Handle})
            if($directUi.Count -ne 1) {throw 'The semantic overwrite button lost its direct native prompt ancestry.'}
            $nativeChoices[$semantic.AutomationId]=[ordered]@{semantic=$semantic;button=$button[0];sink=$sink[0];direct_ui=$directUi[0]}
        }
        $current=& $observePrompt
        if(!$current -or $current.Handle -ne $prompt.Handle -or $current.Text -cne $prompt.Text) {throw 'The owned overwrite confirmation changed before acceptance.'}
        $proof.native_choices=$nativeChoices
        $confirm=$nativeChoices['CommandButton_6'].button
        $proof.confirmation_action=[ordered]@{action='PostClick';semantic_id='CommandButton_6';button_handle=$confirm.Handle;native_control_id=$confirm.Id;queued=$false;completed=$false}
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        [AttachmentShellInput]::PostClick($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$prompt.Handle,$shell.dialog.Handle,$confirm.Handle,$confirm.Id)
        $proof.confirmation_action.queued=$true
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        $deadline.Restart()
        do {
            Check-Process
            $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
            $proof.dialog_closed=!@($tops | Where-Object {$_.Handle -eq $shell.dialog.Handle}).Count
            $proof.prompt_closed=!@($tops | Where-Object {$_.Handle -eq $prompt.Handle}).Count
            if($proof.dialog_closed -and $proof.prompt_closed) {
                $owners=@($tops | Where-Object {$_.Handle -eq $mainHandle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible})
                if($owners.Count -ne 1) {throw 'The original main window disappeared after accepted overwrite.'}
                $proof.owner_after=$owners[0]
                $proof.confirmation_action.completed=$true
                $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
                return
            }
            Start-Sleep -Milliseconds 40
        } while($deadline.Elapsed.TotalSeconds -lt 5)
        $proof | ConvertTo-Json -Depth 10 | Set-Content $proofPath -Encoding utf8NoBOM
        throw 'Accepted overwrite did not destroy both its native prompt and Save chooser within five seconds.'
    }
    [AttachmentShellInput]::Click($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.button.Handle,$shell.button.Id)
    $deadline.Restart()
    do {
        Check-Process
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        if(!@($tops | Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.Visible}).Count) {
            if($editedCancel) {
                $restored=@($tops | Where-Object {$_.Handle -eq $mainHandle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Visible -and $_.Enabled})
                if($restored.Count -ne 1) {Start-Sleep -Milliseconds 40;continue}
                $proof.owner_after=$restored[0];$proof.dialog_closed=$true
                $proof | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath ($phase+'-edited-cancel-picker.json')) -Encoding utf8NoBOM
            }
            return
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Real file picker did not close within five seconds.'
}
function Entry-Body([string]$Body,[string]$FileName='',[switch]$RequireGridRow) {
    return Entry-Wait {
        param($tree)
        $main=Entry-Window $tree
        if($FileName -and $main.title -cne ('AegisubGac | '+$FileName)) {return $false}
        $matches=@(Entry-Nodes $main | Where-Object {(Entry-NodeText $_.node) -ceq $Body})
        if(!$RequireGridRow) {return $matches.Count -gt 0}
        return @($matches | Where-Object {
            $_.node.elementText -and $_.node.element -clike 'Label:*' -and
            @($_.ancestors | Where-Object {$_.control -ceq 'ListView'}).Count -gt 0
        }).Count -gt 0
    }
}
function Entry-Menu([string]$Menu,[string]$Item) {
    Entry-Click $Menu
    $tree=Entry-Wait {param($t) @(foreach($p in $t.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq $Item}}).Count -eq 1}
    $matches=@(foreach($p in $tree.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq $Item}})
    Entry-ClickTarget $matches[0]
}
function Entry-Dummy {
    Entry-Menu 'Video' 'Use Dummy Video...'
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Dummy video options'}).Count -eq 1}
    Entry-Click 'OK' 'Dummy video options'
    $null=Entry-Wait {param($t) !@($t.SubWindows | Where-Object {$_.title -ceq 'Dummy video options'}).Count}
    Entry-Menu 'Video' 'Show Video Details'
    $tree=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Video Details'}).Count -eq 1}
    $window=Entry-Window $tree 'Video Details'
    foreach($expected in @('640x480 (4:3)','25.000 fps','300 frames (0:00:11.960)','Dummy Video Provider')) {
        if(@(Entry-Nodes $window | Where-Object {(Entry-NodeText $_.node) -ceq $expected}).Count -ne 1) {throw 'Real Dummy video details differ from independently seeded dimensions, FPS, frame count or provider.'}
    }
    Entry-Click 'OK' 'Video Details'
}
function Entry-Mru([string[]]$Names) {
    $mru=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/mru.json')) | ConvertFrom-Json
    $actual=@($mru.Timecodes | ForEach-Object {[IO.Path]::GetFileName([string]$_)})
    if(($actual -join ',') -cne ($Names -join ',')) {throw 'Actual persisted Timecodes MRU order/capacity differs from accepted real operations.'}
}
function Entry-TimecodeConsumer([int]$Milliseconds) {
    Entry-Key 'Ctrl+G'
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Jump to'}).Count -eq 1}
    Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '10'
    Entry-Click 'OK' 'Jump to'
    $expected='0:00:'+('{0:00.000}' -f ($Milliseconds/1000.0))
    return Entry-Wait {
        param($t)
        if(@($t.SubWindows | Where-Object {$_.title -ceq 'Jump to'}).Count) {return $false}
        $w=Entry-Window $t
        $nodes=@(Entry-Nodes $w)
        $times=@($nodes | Where-Object {$_.node.elementDocument -and (Entry-NodeText $_.node) -ceq $expected -and (Entry-Visible $_.node $w)})
        if($times.Count -gt 1) {throw 'Displayed video timestamp is not unique.'}
        if($times.Count -ne 1) {return $false}
        $video=@($times[0].ancestors | Where-Object {$_.control -ceq 'CustomControl'} | Select-Object -Last 1)
        if($video.Count -ne 1) {throw 'Displayed video timestamp has no unique native owner region.'}
        $region=@($nodes | Where-Object {@($_.ancestors | Where-Object {[object]::ReferenceEquals($_,$video[0])}).Count})
        $frames=@($region | Where-Object {$_.node.elementDocument -and (Entry-NodeText $_.node) -ceq '10' -and (Entry-Visible $_.node $w)})
        $zoom=@($region | Where-Object {$_.node.elementText -ceq '100%'})
        if($frames.Count -gt 1 -or $zoom.Count -gt 1) {throw 'Video owner region exposes duplicate frame or zoom controls.'}
        return $frames.Count -eq 1 -and $zoom.Count -eq 1
    }
}
function Entry-Recent([string[]]$Names,[string]$Choose='',[switch]$ReenterRecent) {
    Entry-Click 'Video'
    $tree=Entry-Wait {param($t) @(foreach($p in $t.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq 'Open Timecodes File...'}}).Count -eq 1}
    $open=@(foreach($p in $tree.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq 'Open Timecodes File...'}})[0]
    $labels=@(Entry-Nodes $open.window | Where-Object {(Entry-NodeText $_.node) -ceq 'Recent' -and $_.node.bounds.y1 -gt $open.node.bounds.y1} | Sort-Object {$_.node.bounds.y1})
    if(!$labels.Count) {throw 'Actual Video menu lacks the Timecodes Recent group.'}
    if($ReenterRecent) {Entry-ClickTarget $open -Hover}
    Entry-ClickTarget $labels[0] -Hover
    $tree=Entry-Wait {
        param($t)
        $rows=@(foreach($p in $t.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -match '\.txt$'}})
        if($rows.Count -gt $Names.Count) {throw 'Native Recent submenu exposes too many filename rows.'}
        $labels=@($rows | ForEach-Object {Entry-NodeText $_.node})
        if(@($labels | Select-Object -Unique).Count -ne $labels.Count) {throw 'Native Recent submenu exposes duplicate filename captions.'}
        return $rows.Count -eq $Names.Count -and @($rows | Where-Object {!(Entry-Visible $_.node $_.window)}).Count -eq 0
    }
    $items=@(@(foreach($popup in $tree.Popups) {Entry-Nodes $popup | Where-Object {(Entry-NodeText $_.node) -match '\.txt$'}}) | Sort-Object {$_.node.bounds.y1})
    $actual=@($items | ForEach-Object {[IO.Path]::GetFileName(((Entry-NodeText $_.node) -replace '^&?\d+\s*[:.]?\s*',''))})
    if(($actual -join ',') -cne ($Names -join ',')) {throw 'Actual native Timecodes Recent menu does not expose exact persisted order.'}
    if($Choose) {
        $chosen=@($items | Where-Object {(Entry-NodeText $_.node) -like ('*'+$Choose)})
        if($chosen.Count -ne 1) {throw 'Requested Recent timecodes source is not unique.'}
        Entry-ClickTarget $chosen[0]
    } else {Entry-Key 'Esc';Entry-Key 'Esc'}
    return $tree
}
function Entry-IntersectBounds($Bounds,[object[]]$Clips) {
    $visible=@{x1=$Bounds.x1;y1=$Bounds.y1;x2=$Bounds.x2;y2=$Bounds.y2}
    foreach($clip in $Clips) {
        $visible.x1=[Math]::Max($visible.x1,$clip.x1);$visible.y1=[Math]::Max($visible.y1,$clip.y1)
        $visible.x2=[Math]::Min($visible.x2,$clip.x2);$visible.y2=[Math]::Min($visible.y2,$clip.y2)
    }
    if($visible.x2 -gt $visible.x1 -and $visible.y2 -gt $visible.y1) {return $visible}
}
function Entry-SetHotkey([string]$Command,[string]$Chord) {
    Entry-Page 'Hotkeys'
    $window=Entry-Window (Entry-Tree) 'Preferences'
    $search=@(Entry-Nodes $window | Where-Object {$_.node.control -match 'TextBox'} | Sort-Object {$_.node.bounds.y1})[0]
    Entry-TypeTarget $search $Command

    $lookup=@{row=$null;hwnd=$null;rewinding=$true;lastItems=$null}
    $null=Entry-Wait {
        param($tree)
        $w=Entry-Window $tree 'Preferences'
        $geometry=Entry-ObservePreferences $tree
        if($w.windowId -cne $window.windowId -or ($lookup.hwnd -and $geometry.hwnd -ne $lookup.hwnd)) {
            throw 'Preferences changed identity during hotkey lookup.'
        }
        if(!$geometry.ready) {return $false}
        $lookup.hwnd=$geometry.hwnd
        $nodes=@(Entry-Nodes $w)
        $headers=@($nodes | Where-Object {$_.node.elementText -ceq 'Context / Hotkey' -and $_.ancestors.control -ccontains 'ListView'})
        if(!$headers.Count) {return $false}
        if($headers.Count -ne 1) {throw 'Hotkeys column header must identify one actual ListView.'}
        $header=$headers[0]
        $list=@($header.ancestors | Where-Object control -CEQ 'ListView')[-1]
        $columns=@($header.ancestors | Where-Object layout -CEQ 'Stack')[-1]
        if(!$columns) {throw 'Hotkeys detail columns have no header composition.'}
        # The column header and virtualized rows share the inner viewport.
        $clips=@($w.bounds,$geometry.native_client_logical)
        foreach($ancestor in $header.ancestors) {
            if([object]::ReferenceEquals($ancestor,$columns)) {break}
            $clips+=$ancestor.bounds
        }
        $body=Entry-IntersectBounds $list.bounds $clips
        if(!$body) {return $false}
        $body.y1=[Math]::Max($body.y1,$columns.bounds.y2)
        if($body.y2 -le $body.y1) {return $false}

        $cells=@($nodes | Where-Object {$_.node.elementText -and $_.ancestors.control -ccontains 'ListItemBackground' -and $_.ancestors.Contains($list)})
        $rows=@($cells | Where-Object {$_.node.elementText -ceq $Command})
        if($rows.Count -gt 1) {throw 'Filtered hotkey command must be unique in its actual ListView.'}
        if($rows.Count -eq 1) {
            $row=$rows[0]
            $bounds=Entry-IntersectBounds $row.node.bounds (@($body)+@($row.ancestors.bounds))
            if($bounds -and $bounds.y1 -eq $row.node.bounds.y1 -and $bounds.y2 -eq $row.node.bounds.y2) {
                $lookup.row=[pscustomobject]@{node=[pscustomobject]@{bounds=$bounds};window=$w}
                return $true
            }
        }

        # Filtering retains all context headers. Walk the list within the existing wait.
        $items=($cells | ForEach-Object {"$($_.node.bounds.y1):$($_.node.elementText)"}) -join [char]10
        if($items -ceq $lookup.lastItems) {
            if(!$lookup.rewinding) {return $false}
            $lookup.rewinding=$false
        }
        $lookup.lastItems=$items
        Entry-ClickTarget ([pscustomobject]@{node=[pscustomobject]@{bounds=$body};window=$w}) -Hover
        $wheel=if($lookup.rewinding) {'!MouseWheelUp:20'} else {'!MouseWheelDown:1'}
        $null=Entry-Request 'IO' $w.windowId $wheel
        return $false
    }
    Entry-ClickTarget $lookup.row
    Entry-Click 'Edit' 'Preferences'
    $capture=Entry-Field 'Hotkey'
    if($capture.window.windowId -cne $window.windowId) {throw 'Hotkey capture belongs to a different Preferences window.'}
    Entry-ClickTarget $capture
    $null=Entry-Request 'IO' $capture.window.windowId ('!KeyPress:'+$Chord)
}
function Entry-SetOptionsHotkey([string]$Chord) {Entry-SetHotkey 'app/options' $Chord}
function Entry-Failure([string]$Id,[string[]]$Arguments,[string]$Preserve='') {
    if($watch.Elapsed.TotalSeconds -ge 300) {throw 'Failure boundary exceeded total deadline.'}
    $sentinelPath=''
    if($Preserve) {
        $sentinelPath=$(if(Test-Path -LiteralPath $Preserve -PathType Leaf) {$Preserve} else {Join-Path $Preserve 'owned.txt'})
        if(!(Test-Path -LiteralPath $sentinelPath -PathType Leaf)) {throw 'Failure boundary requires an existing caller-owned sentinel.'}
        $sentinelBefore=[IO.File]::ReadAllBytes($sentinelPath)
    }
    $candidate=[ResizeProbeDesktop]::new($executablePath,$Arguments,$outputPath)
    try {
        $exit=$candidate.WaitForExit(5000)
        $windows=@([AttachmentShellInput]::TopWindows($candidate.OwnedDesktopHandle) | Where-Object {$_.ProcessId -eq $candidate.Process.Id -and $_.Visible})
        if($exit -ne 2 -or $windows.Count) {throw 'Invalid formal entry must exit exactly 2 without a live window or fallback runtime.'}
        if($Preserve -and !(Test-Path -LiteralPath $Preserve)) {throw 'Failed entry removed a caller-owned file or directory.'}
        if($sentinelPath -and [Convert]::ToBase64String([IO.File]::ReadAllBytes($sentinelPath)) -cne [Convert]::ToBase64String($sentinelBefore)) {throw 'Failed entry changed caller-owned sentinel bytes.'}
        $result.failures+= [ordered]@{id=$Id;exit_code=$exit;arguments=$Arguments;visible_windows=$windows.Count}
        $result.assertions+= $Id
    } finally {$candidate.Dispose()}
}
function Entry-Portable {
    $stage=Join-Path $outputPath 'portable'
    $null=New-Item -ItemType Directory -Path $stage
    $binaryDirectory=[IO.Path]::GetDirectoryName($executablePath)
    Copy-Item -LiteralPath $executablePath -Destination (Join-Path $stage 'AegisubGac.exe')
    foreach($dll in Get-ChildItem -LiteralPath $binaryDirectory -Filter '*.dll' -File) {Copy-Item -LiteralPath $dll.FullName -Destination $stage}
    $config=@{App=@{Language='';'First Start'=$false};Discord=@{Enabled=$false};Limits=@{MRU=2}}
    $config | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $stage 'config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $stage 'hotkey.json'),'{"Default":{"app/options":["Alt-O"]}}')
    [IO.File]::WriteAllText((Join-Path $stage 'mru.json'),'{"Subtitle":[]}')
    $candidate=[ResizeProbeDesktop]::new((Join-Path $stage 'AegisubGac.exe'),[string[]]@(),$stage)
    try {
    $ready=[Diagnostics.Stopwatch]::StartNew()
    $startup=[AttachmentShellInput]::WaitForStartup($candidate.OwnedDesktopHandle,$candidate.Process,(300000-$watch.ElapsedMilliseconds))
    $startup | ConvertTo-Json -Depth 12 | Set-Content (Join-Path $outputPath 'portable-startup-native.json') -Encoding utf8NoBOM
    $result['portable_startup_native_file']='portable-startup-native.json'
    if($startup.error) {throw $startup.error}
    if($watch.Elapsed.TotalSeconds -ge 300) {throw 'Portable entry startup exceeded total scenario deadline.'}
    $owner=$startup.owner
    if(!$owner){throw 'Two distinct owned Automation startup modals did not finish within original five-second readiness'}
    $ping=$candidate.PingOwnedWindow($owner.Handle)
    [ordered]@{process_id=$candidate.Process.Id;arguments=@();owned_ready_window=$owner;wm_null_elapsed_ms=$ping} | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'portable-ready-native.json') -Encoding utf8NoBOM
    if($ready.ElapsedMilliseconds -ge 5000){throw 'Startup modal readiness and responsiveness exceeded original five-second budget'}
        $candidate.CloseOwnedWindow($owner.Handle)
        if($candidate.WaitForExit(5000) -ne 0) {throw 'Portable no-argument entry did not exit normally.'}
        $stored=[IO.File]::ReadAllText((Join-Path $stage 'config.json')) | ConvertFrom-Json
        if($stored.App.Language -cne 'en_US') {throw 'Default entry did not load and persist the staged portable configuration.'}
        foreach($file in @('config.json','hotkey.json','mru.json')) {if(!(Test-Path -LiteralPath (Join-Path $stage $file) -PathType Leaf)) {throw 'Portable configuration sibling was not retained.'}}
        $result.default_profile_runtime_tested=$true
        $result['portable_pixel_capture']='not_available_in_normal_no-automation_mode'
        $result.assertions+= 'EntryDefaultPortableConfigurationPersists'
        [ordered]@{process_id=$candidate.Process.Id;exit_code=0;arguments=@();language=$stored.App.Language;windows=@($owner);pixel_capture=$result.portable_pixel_capture} | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'EntryDefaultPortableConfigurationPersists.json') -Encoding utf8NoBOM
    } catch {
        $primary=$_
        $native=[ordered]@{process_id=$candidate.Process.Id;error=$primary.Exception.Message;inventory_status='not_requested'}
        try {
            $tops=@([AttachmentShellInput]::TopWindows($candidate.OwnedDesktopHandle) | Where-Object {$_.ProcessId -eq $candidate.Process.Id})
            $native['windows']=$tops
            $native['dialog_children']=@(foreach($dialog in $tops | Where-Object {$_.Class -ceq '#32770' -and $_.Visible}) {[AttachmentShellInput]::Children($dialog.Handle)})
            $native.inventory_status='captured'
        } catch {$native.inventory_status='failed';$native['inventory_error']=$_.Exception.Message}
        $native | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'portable-failure-native.json') -Encoding utf8NoBOM
        throw $primary
    } finally {$candidate.Dispose()}
}
function Entry-DurationConsumer {
    Entry-Menu 'Subtitle' 'Insert (after)';Entry-Key 'Ctrl+S'
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $saved=[IO.File]::ReadAllText((Join-Path $outputPath 'document.ass'))
        $blank=@($saved -split '\r?\n' | Where-Object {$_ -match '^Dialogue:.*,$'})
        if($blank.Count -eq 1) {break}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if($blank.Count -ne 1) {throw 'Duration consumer did not save exactly one inserted blank subtitle.'}
    $fields=$blank[0] -split ','
    if($fields[1] -cne '0:00:02.00' -or $fields[2] -cne '0:00:03.23') {throw 'Real line insertion/save did not consume committed 1230ms duration.'}
    Entry-Key 'Ctrl+Z';Entry-Key 'Ctrl+S'
    $null=Entry-Body 'Entry document first Ω'
    $deadline.Restart()
    do {
        Check-Process
        $restored=[IO.File]::ReadAllText((Join-Path $outputPath 'document.ass'))
        $rows=@($restored -split '\r?\n' | Where-Object {$_ -match '^Dialogue:'})
        $bodies=@($rows | ForEach-Object {($_ -split ',',10)[9]})
        if(($bodies -join '|') -ceq 'Entry document first Ω|Entry document second|Entry document third') {break}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(($bodies -join '|') -cne 'Entry document first Ω|Entry document second|Entry document third') {throw 'Actual Undo/save did not restore the complete original event sequence.'}
}
function Entry-DiagnosticInventory($Record) {
    try {
        $Record.owned_native_windows=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.ProcessId -eq $session.Process.Id})
        $Record.native_inventory_status='captured'
    } catch {
        $Record.native_inventory_status='failed'
        $Record.owned_native_windows=$null
        $Record.native_inventory_error=$_.Exception.Message
    }
}
function Entry-FailureArtifacts($Exception) {
    $chain=@()
    $error=$Exception
    while($error -and $chain.Count -lt 16) {
        $chain+= [ordered]@{type=$error.GetType().FullName;message=$error.Message;hresult=$error.HResult}
        $error=$error.InnerException
    }
    $diagnostic=[ordered]@{phase=$phase;elapsed_ms=$watch.ElapsedMilliseconds;exception_chain=$chain;http_base=$base;native_inventory_status='not_requested'}
    $diagnosticPath=Join-Path $outputPath 'failure-startup-native.json'
    $diagnostic | ConvertTo-Json -Depth 10 | Set-Content $diagnosticPath -Encoding utf8NoBOM
    if($session) {
        try {
            $diagnostic.process_id=$session.Process.Id
            $diagnostic.dotnet_process_exited=$session.Process.HasExited
        } catch {$diagnostic.dotnet_process_state_error=$_.Exception.Message}
        try {
            $exitCode=$session.WaitForExit(0)
            $diagnostic.process_exited=$true
            $diagnostic.process_exit_code=$exitCode
            $unsignedCode=[BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$exitCode),0)
            $diagnostic.process_exit_code_hex=('0x{0:X8}' -f $unsignedCode)
            $diagnostic.process_state_source='retained CreateProcessW handle'
        } catch {
            $waitError=$_.Exception
            if($waitError -is [TimeoutException] -or $waitError.InnerException -is [TimeoutException]) {
                $diagnostic.process_exited=$false
                $diagnostic.process_state_source='retained CreateProcessW handle'
            } else {$diagnostic.process_state_error=$waitError.Message}
        }
        Entry-DiagnosticInventory $diagnostic
    }
    $diagnostic | ConvertTo-Json -Depth 10 | Set-Content $diagnosticPath -Encoding utf8NoBOM
}
function Entry-RestoreDefaults([ValidateSet('Yes','No')][string]$Answer) {
    $tree=Entry-Tree;$window=Entry-Window $tree 'Preferences'
    $mainHandle=$session.ValidateEntryWindow($window.windowId)
    $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
    $owners=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Preferences' -and $_.Visible -and $_.Enabled -and $_.Owner -eq $mainHandle})
    if($owners.Count -ne 1) {throw 'Restore requires one actual enabled Preferences window owned by the current main window.'}
    $owner=$owners[0];$id=$(if($Answer -ceq 'Yes'){6}else{7})
    Entry-Click 'Restore Defaults' 'Preferences'
    $deadline=[Diagnostics.Stopwatch]::StartNew();$shell=$null
    do {
        Check-Process
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $dialogs=@($tops | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Text -ceq 'Restore defaults?' -and $_.Visible -and $_.Enabled -and $_.Owner -eq $owner.Handle})
        $parents=@($tops | Where-Object {$_.Handle -eq $owner.Handle -and $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Preferences' -and $_.Visible -and !$_.Enabled -and $_.Owner -eq $mainHandle})
        if($dialogs.Count -eq 1 -and $parents.Count -eq 1) {
            $buttons=@([AttachmentShellInput]::Children($dialogs[0].Handle) | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'Button' -and $_.Visible -and $_.Enabled -and $_.Id -eq $id})
            if($buttons.Count -eq 1) {$shell=@{dialog=$dialogs[0];owner=$parents[0];button=$buttons[0]};break}
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(!$shell) {throw 'Exact owned native Restore confirmation and standard answer button did not appear within five seconds.'}
    [ordered]@{answer=$Answer;button_id=$id;process_id=$session.Process.Id;main_hwnd=$mainHandle;native=$shell;inventory=$tops;readiness_elapsed_ms=$deadline.ElapsedMilliseconds} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ('mru-restore-'+$Answer+'.json')) -Encoding utf8NoBOM
    [AttachmentShellInput]::Click($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.button.Handle,$id)
    $deadline.Restart()
    do {
        Check-Process
        if(!@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.Visible}).Count) {break}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $shell.dialog.Handle -and $_.Visible}).Count) {throw 'Owned native Restore confirmation did not close within five seconds.'}
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1 -and @($t.SubWindows).Count -eq 1}
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false}};Discord=@{Enabled=$false};Limits=@{MRU=2};Path=@{Last=@{Subtitles=$outputPath;Timecodes=$outputPath}};Timing=@{'Default Duration'=3000};Subtitle=@{Grid=@{'Font Size'=8};'Default Resolution'=@{Auto=$true;Width=1280;Height=720}};Video=@{'Script Resolution Mismatch'=1;Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    $config | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"video/jump":["Ctrl-G"]}}')
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/preferences.ass.in'))
    $header=($template -split '\r?\n' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join [Environment]::NewLine
    $events=@("Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,Entry document first Ω","Dialogue: 0,0:00:10.00,0:00:12.00,Default,,0,0,0,,Entry document second","Dialogue: 0,0:00:20.00,0:00:22.00,Default,,0,0,0,,Entry document third")
    [IO.File]::WriteAllText((Join-Path $outputPath 'document.ass'),$header+[Environment]::NewLine+($events -join [Environment]::NewLine))
    foreach($source in @(@('alpha',70),@('beta',90),@('gamma',110))) {
        $mapping=@('# timecode format v2')+@(for($frame=0;$frame -lt 300;$frame++) {$frame*$source[1]})
        $mapping | Set-Content (Join-Path $outputPath ($source[0]+'.txt')) -Encoding utf8NoBOM
    }
    $tree=Entry-Start 'first'
    Entry-Picker (Join-Path $outputPath 'document.ass')
    $null=Entry-Body 'Entry document first Ω' -FileName 'document.ass'
    $resolutionBefore=Join-Path $outputPath 'resolution-before.ass'
    Entry-Picker $resolutionBefore -SaveAs
    $null=Entry-Wait {param($tree) Test-Path -LiteralPath $resolutionBefore -PathType Leaf}
    $resolutionDocumentBefore=[IO.File]::ReadAllBytes($resolutionBefore)
    $beforeText=[Text.Encoding]::UTF8.GetString($resolutionDocumentBefore)
    if($beforeText -cnotmatch '(?m)^PlayResX: 1280\r?$' -or $beforeText -cnotmatch '(?m)^PlayResY: 720\r?$' -or @($beforeText -split '\r?\n' | Where-Object {$_ -match '^Dialogue:'}).Count -ne 3) {throw 'The complete document baseline does not contain the original script resolution and three events.'}
    Entry-Key 'Alt+O'
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
    Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '19'
    Entry-CaptureImage 'interface-pending' (Entry-Tree) 'Preferences'
    Entry-Page 'Audio';Entry-Form 'Default timing length (ms)' '1230'
    Entry-CaptureImage 'audio-pending' (Entry-Tree) 'Preferences'
    Entry-Page 'Video'
    Entry-ClickTarget (Entry-Field 'Use resolution of first video opened' -Kind 'CheckBox')
    Entry-Form 'Default width' '1920'
    Entry-Form 'Default height' '1080'
    $null=Entry-FormReadback 'Default width' '1920'
    $null=Entry-FormReadback 'Default height' '1080'
    Entry-ClickTarget (Entry-Field 'Match video resolution on open' -Kind 'ComboBox')
    $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup | Where-Object {(Entry-NodeText $_.node) -ceq 'Never'}}).Count -eq 1}
    $choice=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup | Where-Object {(Entry-NodeText $_.node) -ceq 'Never'}})
    Entry-ClickTarget $choice[0]
    $null=Entry-FormReadback 'Match video resolution on open' 'Never' 'ComboBox'
    Entry-CaptureImage 'script-resolution-pending' (Entry-Tree) 'Preferences'
    $paletteBefore=[IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))
    $null=Entry-GridBackground @(31,67,109)
    $palettePending=[IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))
    if([Convert]::ToBase64String($palettePending) -cne [Convert]::ToBase64String($paletteBefore)) {throw 'Accepting a Grid color picker wrote pending Preferences into the current configuration.'}
    Entry-CaptureImage 'grid-background-pending' (Entry-Tree) 'Preferences'
    Entry-SetOptionsHotkey 'Ctrl+Shift+P'
    Entry-CaptureImage 'hotkeys-pending' (Entry-Tree) 'Preferences'
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($tree) $committed=Entry-Config; return $committed.Subtitle.Grid.'Font Size' -eq 19 -and $committed.Timing.'Default Duration' -eq 1230 -and $committed.Subtitle.'Default Resolution'.Auto -eq $false -and $committed.Subtitle.'Default Resolution'.Width -eq 1920 -and $committed.Subtitle.'Default Resolution'.Height -eq 1080 -and $committed.Video.'Script Resolution Mismatch' -eq 0 -and $committed.Colour.'Subtitle Grid'.Background.Background -ceq 'rgb(31, 67, 109)'}
    $stored=Entry-Config
    if($stored.Subtitle.Grid.'Font Size' -ne 19 -or $stored.Timing.'Default Duration' -ne 1230) {throw 'Apply did not persist exact cross-page option values.'}
    Entry-Hotkey 'Ctrl-Shift-P'
    $tree=Entry-ClosePreferences
    Entry-Evidence 'EntryCrossPageApplyPersistsOptionsAndHotkey' $tree -Image
    Entry-ResolutionConfiguration (Entry-Config)
    $resolutionAfter=Join-Path $outputPath 'resolution-after.ass'
    Entry-Picker $resolutionAfter -SaveAs
    $tree=Entry-Wait {param($tree) Test-Path -LiteralPath $resolutionAfter -PathType Leaf}
    $resolutionDocumentAfter=[IO.File]::ReadAllBytes($resolutionAfter)
    if([Convert]::ToBase64String($resolutionDocumentAfter) -cne [Convert]::ToBase64String($resolutionDocumentBefore)) {throw 'Preferences Apply modified the complete current script, including its resolution, styles or events.'}
    Entry-Evidence 'EntryScriptResolutionApplyPersistsWithoutChangingCompleteDocument' $tree
    Entry-GridBackgroundConfiguration (Entry-Config)
    Entry-Evidence 'EntryGridBackgroundApplyPersistsWithoutChangingCompleteDocument' $tree
    $appliedBytes=@{}
    foreach($name in @('config.json','hotkey.json')) {
        $appliedBytes[$name]=[IO.File]::ReadAllBytes((Join-Path $outputPath ('profile/user/'+$name)))
        [IO.File]::WriteAllBytes((Join-Path $outputPath ('apply-'+$name)),$appliedBytes[$name])
    }
    $null=Entry-Preferences
    Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '27'
    Entry-Page 'Audio';Entry-Form 'Default timing length (ms)' '2220'
    $null=Entry-GridBackground @(211,73,19)
    Entry-SetOptionsHotkey 'Ctrl+Shift+Q'
    $tree=Entry-ClosePreferences
    foreach($name in @('config.json','hotkey.json')) {
        $cancelledBytes=[IO.File]::ReadAllBytes((Join-Path $outputPath ('profile/user/'+$name)))
        [IO.File]::WriteAllBytes((Join-Path $outputPath ('cancel-'+$name)),$cancelledBytes)
        if([Convert]::ToBase64String($cancelledBytes) -cne [Convert]::ToBase64String($appliedBytes[$name])) {throw 'Cancel changed the exact committed configuration or hotkey bytes.'}
    }
    $stored=Entry-Config
    if($stored.Subtitle.Grid.'Font Size' -ne 19 -or $stored.Timing.'Default Duration' -ne 1230) {throw 'Cancel persisted pending cross-page changes.'}
    Entry-Hotkey 'Ctrl-Shift-P'
    Entry-Key 'Ctrl+Shift+Q'
    $tree=Entry-Tree
    if(@($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count) {throw 'Cancelled pending shortcut became active.'}
    $null=Entry-Preferences;$tree=Entry-ClosePreferences
    Entry-GridBackgroundConfiguration (Entry-Config)
    Entry-Evidence 'EntryCancelPreservesCommittedOptionsAndShortcutConsumer' $tree
    Entry-Picker (Join-Path $outputPath 'document.ass')
    $tree=Entry-Body 'Entry document first Ω' -FileName 'document.ass' -RequireGridRow;Entry-Fonts $tree 25 'Entry document first Ω'
    Entry-Evidence 'EntryRealDocumentGridConsumesCommittedFont' $tree -Image
    Entry-DurationConsumer
    Entry-Evidence 'EntryCommittedAudioDurationConsumedByLineInsertionAndNativeSave' (Entry-Tree)
    Entry-Dummy
    foreach($source in @(@('alpha',700),@('beta',900),@('gamma',1100))) {
        Entry-Picker (Join-Path $outputPath ($source[0]+'.txt')) -Timecodes
        $tree=Entry-TimecodeConsumer $source[1]
    }
    Entry-Mru @('gamma.txt','beta.txt')
    $tree=Entry-Recent @('gamma.txt','beta.txt')
    Entry-Evidence 'EntryRealTimecodesLoadsEnforceMruLimitAndOrder' $tree
    Entry-Picker '' -Timecodes -Cancel
    Entry-Mru @('gamma.txt','beta.txt')
    $tree=Entry-TimecodeConsumer 1100
    Entry-Evidence 'EntryTimecodesNativePickerCancelPreservesMappingAndMru' $tree
    $null=Entry-Recent @('gamma.txt','beta.txt') 'beta.txt'
    $tree=Entry-TimecodeConsumer 900
    Entry-Mru @('beta.txt','gamma.txt')
    Entry-Evidence 'EntryTimecodesRecentReopensMappingAndReordersHistory' $tree -Image
    Entry-Stop
    foreach($file in @('config.json','hotkey.json','mru.json')) {
        $path=Join-Path $outputPath ('profile/user/'+$file)
        if(!(Test-Path -LiteralPath $path -PathType Leaf)) {throw 'Normal close deleted explicit caller-owned profile state.'}
        Copy-Item -LiteralPath $path -Destination (Join-Path $outputPath ('first-close-'+$file))
    }
    $tree=Entry-Start 'second'
    Entry-Key 'Alt+O'
    $tree=Entry-Tree
    if(@($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count) {throw 'Replaced original shortcut survived fresh startup.'}
    Entry-Key 'Esc'
    $tree=Entry-Preferences
    Entry-Page 'Interface'
    $field=Entry-Field 'Font Size (pt)'
    $readback=@(Entry-Nodes $field.window | Where-Object {$_.node.elementDocument -and $_.node.bounds.x1 -ge $field.node.bounds.x1 -and $_.node.bounds.x2 -le $field.node.bounds.x2 -and $_.node.bounds.y1 -ge $field.node.bounds.y1 -and $_.node.bounds.y2 -le $field.node.bounds.y2 -and (Entry-NodeText $_.node) -ceq '19'})
    if(!$readback.Count) {throw 'Fresh Preferences did not read committed grid font 19.'}
    Entry-Page 'Audio'
    $field=Entry-Field 'Default timing length (ms)'
    $readback=@(Entry-Nodes $field.window | Where-Object {$_.node.elementDocument -and $_.node.bounds.x1 -ge $field.node.bounds.x1 -and $_.node.bounds.x2 -le $field.node.bounds.x2 -and $_.node.bounds.y1 -ge $field.node.bounds.y1 -and $_.node.bounds.y2 -le $field.node.bounds.y2 -and (Entry-NodeText $_.node) -ceq '1230'})
    if(!$readback.Count) {throw 'Fresh Preferences did not read committed duration 1230.'}
    Entry-GridBackgroundConfiguration (Entry-Config)
    $tree=Entry-GridBackground @(31,67,109) -Readback
    Entry-Evidence 'EntryFreshProcessRestoresGridBackgroundPickerRgb' $tree
    Entry-ResolutionConfiguration (Entry-Config)
    Entry-Page 'Video'
    $null=Entry-Field 'Use resolution of first video opened' -Kind 'CheckBox'
    $null=Entry-FormReadback 'Default width' '1920'
    $null=Entry-FormReadback 'Default height' '1080'
    $null=Entry-FormReadback 'Match video resolution on open' 'Never' 'ComboBox'
    Entry-Form 'Default width' '1921'
    $null=Entry-FormReadback 'Default width' '1921'
    Entry-Form 'Default height' '1081'
    $null=Entry-FormReadback 'Default height' '1081'
    Entry-ClickTarget (Entry-Field 'Use resolution of first video opened' -Kind 'CheckBox')
    Entry-Form 'Default width' '1922'
    $null=Entry-FormReadback 'Default width' '1921'
    Entry-Form 'Default height' '1082'
    $null=Entry-FormReadback 'Default height' '1081'
    Entry-CaptureImage 'script-resolution-fresh-auto-dependency' (Entry-Tree) 'Preferences'
    $tree=Entry-ClosePreferences
    Entry-ResolutionConfiguration (Entry-Config)
    Entry-Evidence 'EntryFreshProcessRestoresScriptResolutionControlsAndAutoDependency' $tree
    Entry-Hotkey 'Ctrl-Shift-P';Entry-Mru @('beta.txt','gamma.txt')
    Entry-Evidence 'EntryFreshProcessReadsOptionsAndUsesReplacedShortcut' $tree
    Entry-Picker (Join-Path $outputPath 'document.ass')
    $tree=Entry-Body 'Entry document first Ω' -FileName 'document.ass' -RequireGridRow;Entry-Fonts $tree 25 'Entry document first Ω'
    Entry-Evidence 'EntryFreshProcessGridConsumesPersistedFont' $tree -Image
    Entry-DurationConsumer
    Entry-Evidence 'EntryFreshProcessLineInsertionConsumesPersistedDurationAndUndoRestoresEvents' (Entry-Tree)
    Entry-Dummy
    $null=Entry-Recent @('beta.txt','gamma.txt') 'gamma.txt'
    $tree=Entry-TimecodeConsumer 1100
    Entry-Mru @('gamma.txt','beta.txt')
    Entry-Evidence 'EntryFreshProcessReopensPersistedTimecodesRecentMapping' $tree -Image
    Entry-Stop
    foreach($file in @('config.json','hotkey.json','mru.json')) {
        $path=Join-Path $outputPath ('profile/user/'+$file)
        if(!(Test-Path -LiteralPath $path -PathType Leaf)) {throw 'Second normal close removed caller-owned state.'}
        Copy-Item -LiteralPath $path -Destination (Join-Path $outputPath ('second-close-'+$file))
    }
    Entry-Hotkey 'Ctrl-Shift-P';Entry-Mru @('gamma.txt','beta.txt')
    $result.assertions+= 'EntryExplicitProfileRetainedAfterBothNormalCloses'
    $resolvedProfile=[IO.Path]::GetFullPath((Join-Path $outputPath 'profile'))
    $stored=Entry-Config
    if(!(Test-Path -LiteralPath $resolvedProfile -PathType Container) -or $stored.Subtitle.Grid.'Font Size' -ne 19 -or $stored.Timing.'Default Duration' -ne 1230) {throw 'Quoted Unicode caller profile was not retained with the real committed configuration.'}
    Entry-ResolutionConfiguration $stored
    Entry-GridBackgroundConfiguration $stored
    $profileEvidence=[ordered]@{script_resolution_auto=$stored.Subtitle.'Default Resolution'.Auto;script_resolution_width=$stored.Subtitle.'Default Resolution'.Width;script_resolution_height=$stored.Subtitle.'Default Resolution'.Height;script_resolution_mismatch=$stored.Video.'Script Resolution Mismatch';profile_directory=[IO.Path]::GetRelativePath($repo,$resolvedProfile);caller_directory_retained=$true;configuration_file='user/config.json';grid_font_points=$stored.Subtitle.Grid.'Font Size';grid_background_rgb=$stored.Colour.'Subtitle Grid'.Background.Background;timing_duration_ms=$stored.Timing.'Default Duration';normal_entry_launches=$result.launches}
    $profileEvidence | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'EntryQuotedUnicodeProfileDirectoryPersistsRealConfiguration.json') -Encoding utf8NoBOM
    $result.assertions+= 'EntryQuotedUnicodeProfileDirectoryPersistsRealConfiguration'
    $invalid=Join-Path $outputPath 'invalid-profile-file'
    [IO.File]::WriteAllText($invalid,'caller-owned profile obstruction')
    Entry-Failure 'EntryInvalidArgumentNeverFallsBackToDefaultProfile' @('--unsupported') $invalid
    Entry-Failure 'EntryAutomationWithoutProfileNeverFallsBackToDefault' @('--automation-port',[string]$Port) $invalid
    Entry-Failure 'EntryMissingProfileValueNeverFallsBackToDefault' @('--profile-dir') $invalid
    Entry-Failure 'EntryFileProfileFailsWithoutDeletingCallerFile' @('--profile-dir',$invalid,'--automation-port',[string]$Port) $invalid
    if([IO.File]::ReadAllText($invalid) -cne 'caller-owned profile obstruction') {throw 'Failed startup modified caller-owned obstruction contents.'}
    $failureDirectory=Join-Path $outputPath 'failure-profile'
    $null=New-Item -ItemType Directory -Path $failureDirectory
    $sentinel=Join-Path $failureDirectory 'owned.txt'
    [IO.File]::WriteAllText($sentinel,'externally owned directory evidence')
    Entry-Failure 'EntryBadArgumentRetainsCallerOwnedDirectory' @('--profile-dir',$failureDirectory,'--unsupported') $failureDirectory
    Entry-Failure 'EntryZeroPortFailsWithoutDefaultProfileFallback' @('--profile-dir',$failureDirectory,'--automation-port','0') $failureDirectory
    Entry-Failure 'EntryOutOfRangePortFailsWithoutDefaultProfileFallback' @('--profile-dir',$failureDirectory,'--automation-port','65536') $failureDirectory
    Entry-Failure 'EntryEmptyProfileValueNeverFallsBackToDefault' @('--profile-dir','','--automation-port',[string]$Port) $failureDirectory
    Entry-Failure 'EntryDuplicateProfileArgumentNeverFallsBackToDefault' @('--profile-dir',$failureDirectory,'--profile-dir',$failureDirectory) $failureDirectory
    Entry-Failure 'EntryNonnumericPortFailsWithoutDefaultProfileFallback' @('--profile-dir',$failureDirectory,'--automation-port','not-a-port') $failureDirectory
    Entry-Failure 'EntryFractionalPortFailsWithoutDefaultProfileFallback' @('--profile-dir',$failureDirectory,'--automation-port','12.5') $failureDirectory
    Entry-Failure 'EntryOverflowPortFailsWithoutDefaultProfileFallback' @('--profile-dir',$failureDirectory,'--automation-port','18446744073709551616') $failureDirectory
    Entry-Failure 'EntryDuplicatePortArgumentNeverFallsBackToDefault' @('--profile-dir',$failureDirectory,'--automation-port',[string]$Port,'--automation-port',[string]$Port) $failureDirectory
    if([IO.File]::ReadAllText($sentinel) -cne 'externally owned directory evidence') {throw 'Failed startup changed caller-owned directory contents.'}
    Entry-Portable
}
