$script:workflowSequence=0
$script:visualGeneration=$null
$script:visualAppliedBytes=$null
$script:visualCancelledPath=$null
$script:visualConflict=$null
function Entry-Preferences {
    Entry-Key 'Alt+O'
    return Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -eq 1}
}
function Visual-Observe([string]$Id) {
    $tree=Entry-Tree;$main=Entry-Window $tree
    $script:workflowSequence++
    $directory=Join-Path $outputPath 'profile/artifacts'
    $temporary=Join-Path $directory 'workflow.request.tmp';$request=Join-Path $directory 'workflow.request'
    if(Test-Path -LiteralPath $request) {throw 'Previous workflow request was not consumed.'}
    [IO.File]::WriteAllText($temporary,"$workflowSequence $($main.windowId)")
    [IO.File]::Move($temporary,$request)
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $tree=Entry-Tree
        $path=Join-Path $directory 'workflow.result'
        if(Test-Path -LiteralPath $path) {
            $sample=[IO.File]::ReadAllText($path) | ConvertFrom-Json
            if($sample.sequence -eq $workflowSequence) {
                $sample | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath ("observation-$workflowSequence-$Id.json")) -Encoding utf8NoBOM
                if(!$sample.success -or $sample.error -or $sample.window_id -cne $main.windowId -or
                    $sample.process_id -ne $session.Process.Id -or $sample.hwnd -ne $session.ValidateEntryWindow($main.windowId)) {throw 'Fresh workflow observation failed its sequence/process/native-main identity contract.'}
                if($null -ne $script:visualAppliedBytes -and (Visual-ConfigBytes) -cne $script:visualAppliedBytes) {throw 'Combined workflow changed the complete applied configuration bytes.'}
                return [pscustomobject]@{state=$sample;tree=(Entry-Tree)}
            }
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Fresh workflow observation exceeded five seconds.'
}
function Visual-Wait([string]$Id,[scriptblock]$Predicate) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $sample=Visual-Observe $Id
        if($sample.state.video.failed) {throw 'Actual video presentation failed.'}
        if(& $Predicate $sample.state $sample.tree) {return $sample}
    } while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ("Asynchronous workflow did not settle within twenty seconds: "+$Id)
}
function Visual-Drawn($State,[string]$Backend) {
    $v=$State.video
    if(!$v.loaded -or $v.opening -or !$v.current_frame_drawn -or $v.frame_pending -or !$v.subtitles_ready -or $v.subtitles_pending -or $v.visual_pending) {return $false}
    if($null -ne $script:visualGeneration -and $v.source_generation -ne $script:visualGeneration) {throw 'Combined workflow silently replaced the current process video source.'}
    if($v.renderer_backend -cne $Backend -or $v.path -cne $script:visualVideo -or $v.displayed_frame -ne 0 -or
        $v.frame_number -ne 0 -or $v.drawn_frame_number -ne 0 -or $v.upload_revision -ne $v.drawn_revision -or
        !$v.host.visible -or !$v.host.display_host_matches -or $v.host.process_id -ne $session.Process.Id -or
        $v.host.window_id -cne $State.window_id -or $v.host.hwnd -ne $State.hwnd -or
        $v.frame_width -ne 320 -or $v.frame_height -ne 180) {throw 'Actual source/renderer/drawn frame/host differs from the independent workflow oracle.'}
    if([IO.File]::ReadAllBytes((Join-Path $outputPath ('profile/artifacts/'+$v.filename))).Length -ne 320*180*4) {throw 'Natural frame has the wrong byte count.'}
    return $true
}
function Visual-Pixels($State) {return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath ('profile/artifacts/'+$State.video.filename))))}
function Visual-Body($Tree,[string]$Expected) {
    $main=Entry-Window $Tree
    $matches=@(Entry-Nodes $main | Where-Object {$_.node.elementDocument -and
        @($_.ancestors | Where-Object {$_.control -ceq 'MultilineTextBox'}).Count -and
        (Entry-NodeText $_.node) -ceq $Expected -and (Entry-Visible $_.node $main)})
    if($matches.Count -ne 1) {throw 'Actual native multiline body is not unique or differs from expected full ASS text.'}
    return $matches[0]
}
function Visual-Bookmark($Sample,[string]$Body,[int]$Start,[int]$End) {
    $native=Visual-Body $Sample.tree $Body
    if($native.node.element -cnotmatch '^Document:Selection\(0,(\d+)\)-\(0,(\d+)\)') {throw 'Native body lacks its UTF-16 selection descriptor.'}
    $positions=@([int]$Matches[1],[int]$Matches[2]) | Sort-Object
    $b=$Sample.state.document.bookmark
    if($positions[0] -ne $Start -or $positions[1] -ne $End -or $b.selection_start -ne $Start -or $b.selection_end -ne $End -or $b.insertion_point -ne $End) {throw "Independent UTF-16 bookmark differs: expected [$Start,$End)."}
}
function Visual-Pristine($State,$Baseline) {
    $d=$State.document;$b=$Baseline.document
    if($d.revision -ne $b.revision -or $d.committed_revision -ne $b.committed_revision -or $d.modified -or $d.can_undo -or $d.can_redo -or $d.draft -or
        $d.active_row -ne 0 -or ($d.selected_rows -join ',') -cne '0' -or $State.video.source_generation -ne $Baseline.video.source_generation) {throw 'Preferences or spell traversal changed pristine document/history/selection/source.'}
}
function Visual-Word([string]$Word,[string]$Body,[int]$Start,[int]$End) {
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Spell Checker'}).Count -eq 1}
    $null=Entry-FormReadback 'Misspelled word:' $Word -Kind 'DocumentViewer' -Title 'Spell Checker'
    $s=Visual-Observe 'word'
    Visual-Bookmark $s $Body $Start $End
    return $s
}
function Visual-CloseSpell([string]$Body,[int]$Start,[int]$End) {
    Entry-Click 'Cancel' 'Spell Checker'
    $null=Entry-Wait {param($t) !@($t.SubWindows | Where-Object {$_.title -ceq 'Spell Checker'}).Count}
    $s=Visual-Observe 'spell-cancel';Visual-Bookmark $s $Body $Start $End
    return $s
}
function Visual-ConfigBytes {return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))}
function Visual-ConfigValues {
    $c=Entry-Config
    if($c.Path.Dictionary -cne $script:visualNextPath -or $c.Video.Renderer.Backend -cne 'libplacebo' -or $c.Subtitle.'Edit Box'.'Display Height' -ne 180) {throw 'Applied dictionary/renderer/editor-height preferences were not retained.'}
}
function Visual-AdvancedVideo {
    Entry-Page 'Advanced'
    $w=Entry-Window (Entry-Tree) 'Preferences';$root=Entry-Caption $w 'Advanced' 'TreeView'
    Entry-ClickTarget $root
    $null=Entry-Request 'IO' $w.windowId '!KeyPress:End'
    $tree=Entry-Wait {param($t) @(Entry-Nodes (Entry-Window $t 'Preferences') | Where-Object {(Entry-NodeText $_.node) -ceq 'Video renderer (restart required)'}).Count -eq 1}
    $w=Entry-Window $tree 'Preferences';$root=Entry-Caption $w 'Advanced' 'TreeView'
    $children=@(Entry-Nodes $w | Where-Object {(Entry-NodeText $_.node) -ceq 'Video' -and @($_.ancestors | Where-Object {$_.control -ceq 'TreeView'}).Count -and $_.node.bounds.x1 -gt $root.node.bounds.x1 -and $_.node.bounds.y1 -gt $root.node.bounds.y1})
    if($children.Count -ne 1) {throw 'Advanced Video must be the unique indented child after Advanced.'}
}
function Visual-Tool([string]$Name,[int]$Mode) {
    $s=Visual-Observe ('tool-'+$Mode);$w=Entry-Window $s.tree
    $null=Invoke-IsolatedDesktopUia -Handle $s.state.hwnd -Title $w.title -Desktop $s.state.desktop_name -Artifact ("tool-$phase-$Mode") -Action Invoke -Name $Name
    return Visual-Wait ('tool-'+$Mode) {param($state,$tree) $state.video.visual_mode -eq $Mode -and (Visual-Drawn $state 'opengl')}
}
function Visual-Point($Video,[double]$X,[double]$Y) {
    $v=$Video.viewport;$b=$Video.display_bounds
    $point=@([int][Math]::Round($b.x1+($v.x+$X*$v.width/320)*$Video.logical_width/$Video.width),[int][Math]::Round($b.y1+($Video.height-$v.y-$v.height+$Y*$v.height/180)*$Video.logical_height/$Video.height))
    foreach($bounds in @($Video.display_bounds,$Video.ancestor_clip_bounds,$Video.clip_bounds,$Video.native_client_bounds)) {
        if($point[0] -lt $bounds.x1 -or $point[0] -ge $bounds.x2 -or $point[1] -lt $bounds.y1 -or $point[1] -ge $bounds.y2) {throw 'Native drag point falls outside actual display/ancestor/native-client clipping.'}
    }
    return $point
}
function Visual-Timing($Sample,[string]$End,[string]$Duration) {
    $main=Entry-Window $Sample.tree
    $fields=@(Entry-Nodes $main | Where-Object {$_.node.elementDocument -and
        @($_.ancestors | Where-Object {$_.control -ceq 'SinglelineTextBox'}).Count -and
        (Entry-NodeText $_.node) -cmatch '^\d+:\d{2}:\d{2}\.\d{2}$' -and (Entry-Visible $_.node $main)} | Sort-Object {$_.node.bounds.x1})
    if($fields.Count -ne 3 -or ((@($fields | ForEach-Object {Entry-NodeText $_.node})) -join '|') -cne ('0:00:00.00|'+$End+'|'+$Duration) -or
        @($fields | Where-Object {$_.node.bounds.y1 -ne $fields[0].node.bounds.y1 -or $_.node.bounds.y2 -ne $fields[0].node.bounds.y2}).Count) {throw 'Native start/end/duration fields do not match the independent ordered timing oracle.'}
    return $fields[1]
}
function Visual-File([string]$Path,[string]$Body,[string]$Id,[string]$End='0:00:00.99') {
    if($script:visualConflict) {Visual-ConflictDisk}
    if($script:visualCancelledPath -and (Test-Path -LiteralPath $script:visualCancelledPath)) {throw 'The cancelled Save As candidate was created.'}
    $bytes=[IO.File]::ReadAllBytes($Path)
    $raw=[Text.UTF8Encoding]::new($false,$true).GetString($bytes).TrimStart([char]0xfeff);$lines=$raw -split '\r?\n'
    $events=@($lines | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $expected=@($script:visualOriginalEvents);$expected[0]='Dialogue: 0,0:00:00.00,'+$End+',Default,,0,0,0,,'+$Body
    $styles=@($lines | Where-Object {$_ -match '^Style:'})
    if(($events -join "`n") -cne ($expected -join "`n") -or ($styles -join "`n") -cne ($script:visualOriginalStyles -join "`n")) {throw 'Complete saved ASS event/style sequence differs from independent fixture oracle.'}
    $sections=@{};$section=''
    foreach($line in $lines) {
        if($line -match '^\[(.+)\]$') {$section=$Matches[1];continue}
        if($line -and !$line.StartsWith(';') -and $section -eq 'Script Info') {$sections[$line.Split(':',2)[0]]=$line.Split(':',2)[1].Trim()}
    }
    foreach($line in $script:visualInfo) {if($sections[$line.Split(':',2)[0]] -cne $line.Split(':',2)[1].Trim()) {throw 'Save changed original Script Info.'}}
    $video=@($lines | Where-Object {$_ -match '^Video File: '})
    if($video.Count -ne 1 -or [IO.Path]::GetFullPath($video[0].Substring(12),[IO.Path]::GetDirectoryName($Path)) -cne $script:visualVideo) {throw 'Saved subtitle does not retain the actual associated video.'}
    if(@($lines | Where-Object {$_ -match '^\[(Fonts|Graphics|Aegisub Extradata)\]$|^(Audio File|Timecodes File|Secondary Subtitles File): .+'}).Count) {throw 'Save introduced unexpected attachments/data/media references.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($script:visualInput)) -cne $script:visualInputBytes) {throw 'Save As or continued save changed the original input bytes.'}
    [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'.ass')),$bytes)
    return [Convert]::ToBase64String($bytes)
}
function Visual-NoSave([string]$Target) {
    if((Test-Path -LiteralPath $Target) -or (Test-Path -LiteralPath $script:visualCancelledPath)) {throw 'Cancel or continued editing created a Save As destination before acceptance.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($script:visualInput)) -cne $script:visualInputBytes) {throw 'Cancel or continued editing changed the original input bytes.'}
}
function Visual-SaveError($Before) {
    $proof=Entry-NativePrompt -BeforeState $Before -Title 'AegisubGac' -ExpectedMessage '' -Artifact 'save-failure'
    $proof.expected_win32_code=32
    $proof | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'save-failure-native.json') -Encoding utf8NoBOM
    return $proof
}
function Visual-FailedDestination([string]$Target,[string]$Sentinel) {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Target)) -cne $Sentinel -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($script:visualInput)) -cne $script:visualInputBytes -or
        (Test-Path -LiteralPath $script:visualCancelledPath)) {throw 'Failed save or continued editing changed the original, blocked destination or cancelled candidate.'}
    if(@(Get-ChildItem -LiteralPath $outputPath -File -Filter '.aegisub-gac-save-*').Count) {throw 'Document Save As left an abandoned staging file after failure.'}
}
function Visual-SaveFailureLog($NativeError,$DraftError) {
    $logs=@(Get-ChildItem -LiteralPath (Join-Path $outputPath 'profile/user/log') -File -Filter '*.ndjson')
    if($logs.Count -ne 1) {throw 'Process A must have exactly one isolated runtime log before process B starts.'}
    $records=@(Get-Content -LiteralPath $logs[0].FullName | ForEach-Object {$_ | ConvertFrom-Json})
    $errors=@();$stages=@()
    for($i=0;$i -lt $records.Count;$i++) {
        $r=$records[$i]
        if($r.section -ceq 'filesystem') {$errors+=@{index=$i;record=$r}}
        if($r.section -ceq 'agi/io/save/file' -and [IO.Path]::GetDirectoryName($r.message) -ceq $outputPath -and
            [IO.Path]::GetFileName($r.message) -cmatch '^\.aegisub-gac-save-[0-9a-f]{8}\.ass$') {$stages+=@{index=$i;record=$r}}
    }
    if($errors.Count -ne 2 -or $stages.Count -ne 5 -or
        $stages[0].index -ge $errors[0].index -or $errors[0].index -ge $stages[1].index -or $stages[1].index -ge $stages[2].index -or
        $stages[2].index -ge $stages[3].index -or $stages[3].index -ge $errors[1].index -or $errors[1].index -ge $stages[4].index) {throw 'Runtime log does not prove exactly the initial failure/retry, conflict recovery and timing-draft failure/retry staging writes.'}
    $nativeErrors=@($NativeError,$DraftError)
    for($i=0;$i -lt $errors.Count;$i++) {
        if($errors[$i].record.func -cne 'agi::fs::Rename' -or
            $errors[$i].record.message -cnotmatch "^Unknown error when calling 'detail::Rename\(from, to, ec\)': system:32: (.+)$") {throw 'Save failure did not reach the actual sharing-violation Rename boundary.'}
        if($Matches[1].TrimEnd() -cne $nativeErrors[$i].message.TrimEnd()) {throw 'Native application error differs from the corresponding filesystem sharing-violation message.'}
    }
    [ordered]@{expected_win32_code=32;native_error=$NativeError;runtime_log=[IO.Path]::GetRelativePath($outputPath,$logs[0].FullName);staging_writes=$stages;failure=$errors[0];draft_native_error=$DraftError;draft_failure=$errors[1]} |
        ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'save-failure-proof.json') -Encoding utf8NoBOM
}
function Visual-ConflictDisk {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($script:visualConflict.path)) -cne $script:visualConflict.expected_bytes -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($script:visualInput)) -cne $script:visualInputBytes -or
        (Test-Path -LiteralPath $script:visualCancelledPath)) {throw 'Conflict recovery changed the external author, original input or cancelled candidate.'}
    if(@(Get-ChildItem -LiteralPath $outputPath -File -Filter '.aegisub-gac-save-*').Count) {throw 'Conflict recovery left an abandoned document staging file.'}
}
function Visual-ExternalWrite([string]$Version) {
    $bytes=[Convert]::FromBase64String($script:visualConflict.versions[$Version])
    $temporary=Join-Path $outputPath 'external-author-write.ass'
    if(Test-Path -LiteralPath $temporary) {throw 'Previous external author write was not consumed.'}
    [IO.File]::WriteAllBytes($temporary,$bytes)
    [IO.File]::Move($temporary,$script:visualConflict.path,$true)
    $script:visualConflict.expected_bytes=$script:visualConflict.versions[$Version]
    [IO.File]::WriteAllBytes((Join-Path $outputPath ('external-author-'+$Version+'.ass')),$bytes)
    Visual-ConflictDisk
}
function Visual-ConflictState($Sample,$Before,[string]$Body,[int]$End,[string]$Pixels) {
    Visual-Bookmark $Sample $Body $End $End
    if(($Sample.state.document | ConvertTo-Json -Depth 8 -Compress) -cne ($Before.document | ConvertTo-Json -Depth 8 -Compress) -or
        $Sample.state.window_id -cne $Before.window_id -or $Sample.state.hwnd -ne $Before.hwnd -or $Sample.state.capturing -or
        $Sample.state.video.visual_mode -ne 0 -or (Visual-Pixels $Sample.state) -cne $Pixels) {throw 'Conflict decision changed complete local document/history/bookmark, native owner or drawn content.'}
    Visual-ConflictDisk
}
function Visual-History($UndoStates,$RedoStates,[string]$Target,[string]$SavedBody,[string]$SavedBytes,[int]$Prefix,[string]$Id,[string]$SavedEnd='0:00:00.99') {
    foreach($direction in @('undo','redo')) {
        $states=if($direction -ceq 'undo') {$UndoStates} else {$RedoStates}
        for($index=0;$index -lt $states.Count;$index++) {
            $expected=$states[$index];$isFinal=$index -eq $states.Count-1
            $stage=$Id+'-'+$direction+'-'+$expected.id
            Entry-Key $(if($direction -ceq 'undo'){'Ctrl+Z'}else{'Ctrl+Y'})
            $sample=Visual-Wait $stage {param($s,$t) (Visual-Drawn $s 'opengl')}
            $d=$sample.state.document
            if($d.path -cne $Target -or $d.draft -or $d.modified -ne ($direction -ceq 'undo' -or !$isFinal) -or
                $d.can_undo -ne ($direction -ceq 'redo' -or !$isFinal) -or $d.can_redo -ne ($direction -ceq 'undo' -or !$isFinal)) {throw 'Saved checkpoint did not preserve the exact editing transactions and its clean final stage.'}
            if($expected.end -ge 0) {Visual-Bookmark $sample $expected.body ($Prefix+$expected.end) ($Prefix+$expected.end)} else {$null=Visual-Body $sample.tree $expected.body}
            $time=if($expected.time){$expected.time}else{'0:00:00.99'}
            $null=Visual-Timing $sample $time $time
            if((Visual-File $Target $SavedBody $stage $SavedEnd) -cne $SavedBytes -or (Visual-Pixels $sample.state) -cne $expected.pixels) {throw 'History traversal changed either saved file or restored the wrong subtitle image.'}
        }
    }
    return $sample
}
function Entry-Scenario {
    $script:visualNextPath='?user/combined visual dictionaries/字典'
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=1}};Discord=@{Enabled=$false};Path=@{Dictionary='?user/dictionaries';Last=@{Subtitles=$outputPath;Video=$outputPath}};Tool=@{'Spell Checker'=@{Language='en_US';'Skip Comments'=$true;'Skip Uppercase'=$true}};Subtitle=@{'Edit Box'=@{'Display Height'=160};Grid=@{'Hide Overrides'=0}};Video=@{Renderer=@{Backend='opengl'};'Default Zoom'=7;'Script Resolution Mismatch'=0;'Open Audio'=$false}}
    $config | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/spellcheck":["Alt-K"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]}}')
    foreach($pair in @(@('spell-checker-dictionaries','dictionaries'),@('spell-checker-dictionaries-next','combined visual dictionaries/字典'))) {
        $dest=Join-Path $outputPath ('profile/user/'+$pair[1]);$null=New-Item -ItemType Directory -Path $dest -Force
        foreach($file in Get-ChildItem (Join-Path $repo ('tests/smoke/fixtures/gacui/'+$pair[0])) -File) {Copy-Item -LiteralPath $file.FullName -Destination $dest}
    }
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $script:visualOriginalEvents=@($template -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $script:visualOriginalStyles=@($template -split '\r?\n' | Where-Object {$_ -match '^Style:'})
    $script:visualInfo=@(($template -split '\[V4\+ Styles\]')[0] -split '\r?\n' | Where-Object {$_ -match '^[^\[;][^:]*:'})
    $body='{\an7\pos(30,35)\fs40}MMMM\N{\fs12}😀 café wrng typo wrng'
    $script:visualInput=Join-Path $outputPath 'input.ass';$target=Join-Path $outputPath 'combined-visual.ass'
    [IO.File]::WriteAllText($visualInput,$template);$script:visualInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($visualInput))
    $script:visualVideo=Join-Path $outputPath 'source.y4m'
    $stream=[IO.File]::Create($visualVideo)
    try {
        $header=[Text.Encoding]::ASCII.GetBytes("YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg`n");$stream.Write($header)
        $frame=[byte[]]::new(320*180*3/2);[Array]::Fill[byte]($frame,128);[Array]::Fill[byte]($frame,16,0,320*180)
        $marker=[Text.Encoding]::ASCII.GetBytes("FRAME`n")
        for($i=0;$i -lt 75;$i++) {$stream.Write($marker);$stream.Write($frame)}
    } finally {$stream.Dispose()}
    $null=Entry-Start 'first';Entry-Picker $visualInput;$null=Entry-Body $body;Entry-Picker $visualVideo -Video
    $initial=Visual-Wait 'initial' {param($s,$t) !$s.document.loading -and (Visual-Drawn $s 'opengl')}
    $script:visualGeneration=$initial.state.video.source_generation
    $null=Entry-Preferences;Entry-Click 'OK' 'Preferences';$null=Entry-Wait {param($t) !@($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count}
    Entry-ClickTarget (Visual-Body (Entry-Tree) $body);Entry-Key 'Ctrl+Home';Entry-Key 'Alt+K'
    $first=Visual-Word 'wrng' $body 43 47;Visual-Pristine $first.state $initial.state
    $oldWindow=(Entry-Window $first.tree 'Spell Checker').windowId
    Entry-TypeTarget (Entry-Field 'Replace with:' 'Spell Checker') 'pending Ω😀'
    $initialPixels=Visual-Pixels $initial.state
    Entry-Evidence 'EntryVisualInitialRealSourceAndOldDictionary' $first.tree -Image
    $beforeBytes=Visual-ConfigBytes;$beforeConfig=Entry-Config
    $null=Entry-Preferences;Entry-Page 'Interface';Entry-Form 'Dictionaries path' $visualNextPath;Entry-Form 'Edit box height' '180'
    Visual-AdvancedVideo
    Entry-ClickTarget (Entry-Field 'Video renderer (restart required)' -Kind 'ComboBox')
    $popupGeometry=@{previous=''}
    $popup=Entry-Wait {
        param($t)
        $rows=@(foreach($p in $t.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -cin @('OpenGL','libplacebo')}})
        if($rows.Count -ne 2) {return $false}
        $rows=@($rows | Sort-Object {$_.node.bounds.y1})
        if((Entry-NodeText $rows[0].node) -cne 'OpenGL' -or (Entry-NodeText $rows[1].node) -cne 'libplacebo' -or
            $rows[0].window.windowId -cne $rows[1].window.windowId -or $rows[0].node.bounds.y2 -gt $rows[1].node.bounds.y1 -or
            !(Entry-Visible $rows[0].node $rows[0].window) -or !(Entry-Visible $rows[1].node $rows[1].window)) {return $false}
        $geometry=@($rows | ForEach-Object {@{window=$_.window.windowId;bounds=$_.window.bounds;row=$_.node.bounds}}) | ConvertTo-Json -Depth 5 -Compress
        $stable=$geometry -ceq $popupGeometry.previous;$popupGeometry.previous=$geometry
        return $stable
    }
    $choice=@(foreach($p in $popup.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq 'libplacebo'}})[0]
    Entry-CaptureImage 'renderer-popup' $popup -NativeWindow $choice.window
    $current=@(foreach($p in (Entry-Tree).Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq 'libplacebo'}})
    if($current.Count -ne 1 -or $current[0].window.windowId -cne $choice.window.windowId -or ($current[0].node.bounds | ConvertTo-Json -Compress) -cne ($choice.node.bounds | ConvertTo-Json -Compress)) {throw 'Renderer popup identity/target changed after native client validation.'}
    Entry-ClickTarget $choice
    $null=Entry-Wait {param($t) !$t.Popups.Count}
    $null=Entry-FormReadback 'Video renderer (restart required)' 'libplacebo' -Kind 'ComboBox'
    if((Visual-ConfigBytes) -cne $beforeBytes) {throw 'Preferences draft wrote configuration before Apply.'}
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($t) (Entry-Config).Path.Dictionary -ceq $visualNextPath}
    Visual-ConfigValues
    $beforeConfig.Path.Dictionary=$visualNextPath;$beforeConfig.Video.Renderer.Backend='libplacebo';$beforeConfig.Subtitle.'Edit Box'.'Display Height'=180
    if(((Entry-Config) | ConvertTo-Json -Depth 100 -Compress) -cne ($beforeConfig | ConvertTo-Json -Depth 100 -Compress)) {throw 'Apply changed configuration outside the three expected keys.'}
    $appliedBytes=Visual-ConfigBytes
    $script:visualAppliedBytes=$appliedBytes
    [IO.File]::WriteAllBytes((Join-Path $outputPath 'applied-config.json'),[Convert]::FromBase64String($appliedBytes))
    Entry-Page 'Interface';Entry-Form 'Dictionaries path' '?user/discarded Ω';Entry-Form 'Edit box height' '190'
    if((Visual-ConfigBytes) -cne $appliedBytes) {throw 'Subsequent draft overwrote the applied baseline.'}
    $null=Entry-ClosePreferences
    if((Visual-ConfigBytes) -cne $appliedBytes) {throw 'Cancel changed applied configuration bytes.'}
    $same=Visual-Word 'wrng' $body 43 47;Visual-Pristine $same.state $initial.state
    $null=Entry-FormReadback 'Replace with:' 'pending Ω😀' -Title 'Spell Checker'
    if((Entry-Window $same.tree 'Spell Checker').windowId -cne $oldWindow -or !(Visual-Drawn $same.state 'opengl')) {throw 'Apply replaced the live spell checker or renderer.'}
    Entry-Evidence 'EntryVisualPreferencesDraftApplyCancelPreserveOwnerAndSession' $same.tree -Image
    Entry-Click 'Ignore' 'Spell Checker';$next=Visual-Word 'typo' $body 48 52;Visual-Pristine $next.state $initial.state
    Entry-Click 'Ignore' 'Spell Checker';$old=Visual-Word 'wrng' $body 53 57;Visual-Pristine $old.state $initial.state
    if((Entry-Window $old.tree 'Spell Checker').windowId -cne $oldWindow) {throw 'Old-session traversal replaced its native window.'}
    Entry-CaptureImage 'old-session-after-apply' $old.tree 'Spell Checker'
    $closed=Visual-CloseSpell $body 53 57;Visual-Pristine $closed.state $initial.state
    Entry-Evidence 'EntryVisualOldSessionStillRejectsSecondWordAfterApply' $closed.tree
    $drag=Visual-Tool 'Drag subtitles' 1;$v=$drag.state.video
    $start=Visual-Point $v 30 35;$end=Visual-Point $v 54 47
    $dpi=$session.OwnedWindowDpi($drag.state.hwnd)
    $deliveredStart=@($start | ForEach-Object {[Math]::Truncate([Math]::Truncate($_*$dpi/96)*96/$dpi)})
    $deliveredEnd=@($end | ForEach-Object {[Math]::Truncate([Math]::Truncate($_*$dpi/96)*96/$dpi)})
    $x=30+($deliveredEnd[0]-$deliveredStart[0])*$v.width/$v.logical_width*320/$v.viewport.width
    $y=35+($deliveredEnd[1]-$deliveredStart[1])*$v.height/$v.logical_height*180/$v.viewport.height
    $position=([Math]::Round($x,3).ToString('0.###',[Globalization.CultureInfo]::InvariantCulture))+','+([Math]::Round($y,3).ToString('0.###',[Globalization.CultureInfo]::InvariantCulture))
    $edited='{\an7\fs40\pos('+$position+')}MMMM\N{\fs12}😀 café wrng typo wrng'
    [ordered]@{dpi=$dpi;requested_start=$start;requested_end=$end;delivered_start=$deliveredStart;delivered_end=$deliveredEnd;expected_body=$edited;surface=$v} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'native-drag-oracle.json') -Encoding utf8NoBOM
    $id=$drag.state.window_id
    $null=Entry-Request 'IO' $id ("!MouseMove:"+($start -join ','));$null=Entry-Request 'IO' $id ("!LeftDown:"+($start -join ','))
    $null=Entry-Request 'IO' $id ("!MouseMove:"+($end -join ','))
    $preview=Visual-Wait 'drag-preview' {param($s,$t) $s.capturing}
    Visual-Pristine $preview.state $initial.state
    if($preview.state.capture_hwnd -ne $preview.state.hwnd) {throw 'Visual drag captured a foreign native window.'}
    $null=Entry-Request 'IO' $id ("!LeftUp:"+($end -join ','))
    $committed=Visual-Wait 'drag-final' {param($s,$t) !$s.capturing -and $s.document.modified -and $s.document.can_undo -and (Visual-Drawn $s 'opengl')}
    $null=Visual-Body $committed.tree $edited
    $editedPixels=Visual-Pixels $committed.state
    if($editedPixels -ceq $initialPixels -or $committed.state.document.can_redo -or $committed.state.document.draft) {throw 'Visual gesture did not commit an independently changed subtitle image and one history entry.'}
    Entry-Key 'Ctrl+Z';$undo=Visual-Wait 'drag-undo' {param($s,$t) !$s.document.modified -and !$s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    $null=Visual-Body $undo.tree $body
    if((Visual-Pixels $undo.state) -cne $initialPixels) {throw 'One Undo did not restore initial subtitle pixels.'}
    Entry-Key 'Ctrl+Y';$redo=Visual-Wait 'drag-redo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    $null=Visual-Body $redo.tree $edited
    if((Visual-Pixels $redo.state) -cne $editedPixels) {throw 'One Redo did not restore committed subtitle pixels.'}
    $null=Visual-Tool 'None' 0
    Entry-Evidence 'EntryVisualNativeDragCommitsOneUndoRedoWithDrawnPixels' $redo.tree -Image
    $prefix=$edited.IndexOf('MMMM',[StringComparison]::Ordinal)
    Entry-ClickTarget (Visual-Body (Entry-Tree) $edited);Entry-Key 'Ctrl+End'
    $beforeCancel=Visual-Wait 'before-save-cancel' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $beforeCancel $edited ($prefix+35) ($prefix+35)
    $candidate='cancelled visual Ω😀.ass';$script:visualCancelledPath=Join-Path $outputPath $candidate
    Visual-NoSave $target
    Entry-Picker $candidate -SaveAs -Cancel
    $cancelled=Visual-Wait 'save-cancel' {param($s,$t) !$t.SubWindows.Count -and !$t.Popups.Count -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $cancelled $edited ($prefix+35) ($prefix+35)
    if(($cancelled.state.document | ConvertTo-Json -Depth 8 -Compress) -cne ($beforeCancel.state.document | ConvertTo-Json -Depth 8 -Compress) -or
        $cancelled.state.window_id -cne $beforeCancel.state.window_id -or $cancelled.state.hwnd -ne $beforeCancel.state.hwnd -or
        $cancelled.state.capturing -or $cancelled.state.video.visual_mode -ne 0 -or $cancelled.state.video.frame_revision -ne $beforeCancel.state.video.frame_revision -or
        (Visual-Pixels $cancelled.state) -cne $editedPixels) {throw 'Save As Cancel changed document identity, dirty checkpoint, history, bookmark, native owner or drawn content.'}
    Visual-NoSave $target
    Entry-Evidence 'EntryVisualSaveAsEditedCandidateCancelPreservesUnsavedState' $cancelled.tree -Image
    Entry-ClickTarget (Visual-Body $cancelled.tree $edited);Entry-Key 'Ctrl+End'
    $null=Entry-Request 'IO' $cancelled.state.window_id '!Type: Ж😀'
    $savedBody=$edited+' Ж😀'
    $retryEdit=Visual-Wait 'cancel-continued-edit' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $retryEdit $savedBody ($prefix+39) ($prefix+39)
    $savedPixels=Visual-Pixels $retryEdit.state
    if($savedPixels -ceq $editedPixels -or $retryEdit.state.document.path -cne $visualInput -or $retryEdit.state.document.draft) {throw 'Post-cancel Unicode editing did not retain the unsaved original document and change drawn content.'}
    Visual-NoSave $target
    Entry-Key 'Ctrl+Z';$retryUndo=Visual-Wait 'cancel-continued-undo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $retryUndo $edited ($prefix+35) ($prefix+35)
    if((Visual-Pixels $retryUndo.state) -cne $editedPixels) {throw 'Post-cancel Undo did not restore the still-unsaved visual result.'}
    Visual-NoSave $target
    Entry-Key 'Ctrl+Y';$retryRedo=Visual-Wait 'cancel-continued-redo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $retryRedo $savedBody ($prefix+39) ($prefix+39)
    if((Visual-Pixels $retryRedo.state) -cne $savedPixels) {throw 'Post-cancel Redo did not restore the complete Unicode edit.'}
    Visual-NoSave $target
    Entry-Evidence 'EntryVisualCancelledSaveAsContinuedUnicodeUndoRedo' $retryRedo.tree -Image
    $postCancelBody=$savedBody;$postCancelPixels=$savedPixels
    [IO.File]::WriteAllText($target,'Original destination sentinel Ω😀',[Text.UTF8Encoding]::new($false))
    $sentinel=[Convert]::ToBase64String([IO.File]::ReadAllBytes($target))
    $lock=[IO.File]::Open($target,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite)
    try {
        Entry-Picker $target -SaveAs -ConfirmOverwrite
        $nativeError=Visual-SaveError $retryRedo.state
        $failed=Visual-Wait 'save-failed' {param($s,$t) !$t.SubWindows.Count -and !$t.Popups.Count -and (Visual-Drawn $s 'opengl')}
        Visual-Bookmark $failed $postCancelBody ($prefix+39) ($prefix+39)
        if(($failed.state.document | ConvertTo-Json -Depth 8 -Compress) -cne ($retryRedo.state.document | ConvertTo-Json -Depth 8 -Compress) -or
            $failed.state.window_id -cne $retryRedo.state.window_id -or $failed.state.hwnd -ne $retryRedo.state.hwnd -or
            $failed.state.capturing -or $failed.state.video.visual_mode -ne 0 -or
            (Visual-Pixels $failed.state) -cne $postCancelPixels) {throw 'Failed Save As changed the committed unsaved document, bookmark, history, owner or drawn content.'}
        Visual-FailedDestination $target $sentinel
        Entry-Evidence 'EntryVisualSaveAsWriteFailurePreservesUnsavedStateAndDestination' $failed.tree -Image
        Entry-ClickTarget (Visual-Body $failed.tree $postCancelBody);Entry-Key 'Ctrl+End'
        $null=Entry-Request 'IO' $failed.state.window_id '!Type: 界😀'
        $savedBody=$postCancelBody+' 界😀'
        $afterFailure=Visual-Wait 'failure-continued-edit' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
        Visual-Bookmark $afterFailure $savedBody ($prefix+43) ($prefix+43)
        $savedPixels=Visual-Pixels $afterFailure.state
        if($savedPixels -ceq $postCancelPixels -or $afterFailure.state.document.path -cne $visualInput -or $afterFailure.state.document.draft) {throw 'Post-failure Unicode edit did not change actual content in the original unsaved document.'}
        Visual-FailedDestination $target $sentinel
        Entry-Key 'Ctrl+Z';$failureUndo=Visual-Wait 'failure-continued-undo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
        Visual-Bookmark $failureUndo $postCancelBody ($prefix+39) ($prefix+39)
        if((Visual-Pixels $failureUndo.state) -cne $postCancelPixels) {throw 'Post-failure Undo did not restore the exact failed-save content and pixels.'}
        Visual-FailedDestination $target $sentinel
        Entry-Key 'Ctrl+Y';$failureRedo=Visual-Wait 'failure-continued-redo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
        Visual-Bookmark $failureRedo $savedBody ($prefix+43) ($prefix+43)
        if((Visual-Pixels $failureRedo.state) -cne $savedPixels) {throw 'Post-failure Redo did not restore the complete Unicode edit and pixels.'}
        Visual-FailedDestination $target $sentinel
        Entry-Evidence 'EntryVisualFailedSaveAsContinuedUnicodeUndoRedo' $failureRedo.tree -Image
    } finally {$lock.Dispose()}
    Entry-Picker $target -SaveAs -ConfirmOverwrite
    $saved=Visual-Wait 'save-as' {param($s,$t) !$s.document.modified -and $s.document.path -ceq $target -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $saved $savedBody ($prefix+43) ($prefix+43)
    $disk=Visual-File $target $savedBody 'saved-visual'
    Entry-Key 'Ctrl+Z';$postCancel=Visual-Wait 'checkpoint-failure-undo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $postCancel $postCancelBody ($prefix+39) ($prefix+39)
    if((Visual-File $target $savedBody 'saved-checkpoint-failure-undo') -cne $disk -or (Visual-Pixels $postCancel.state) -cne $postCancelPixels) {throw 'First Undo across the retry checkpoint did not restore failed-save content without changing disk.'}
    Entry-Key 'Ctrl+Z';$checkpoint=Visual-Wait 'checkpoint-undo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $checkpoint $edited ($prefix+35) ($prefix+35)
    if((Visual-File $target $savedBody 'saved-checkpoint-undo') -cne $disk -or (Visual-Pixels $checkpoint.state) -cne $editedPixels) {throw 'Undo across the retried save checkpoint changed disk or did not restore the visual result.'}
    Entry-Key 'Ctrl+Z';$original=Visual-Wait 'checkpoint-visual-undo' {param($s,$t) $s.document.modified -and !$s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    $null=Visual-Body $original.tree $body
    if((Visual-File $target $savedBody 'saved-checkpoint-visual-undo') -cne $disk -or (Visual-Pixels $original.state) -cne $initialPixels) {throw 'Third Undo did not exhaust history at original visual content without changing saved bytes.'}
    Entry-Key 'Ctrl+Y';$visualRedo=Visual-Wait 'checkpoint-visual-redo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    $null=Visual-Body $visualRedo.tree $edited
    if((Visual-File $target $savedBody 'saved-checkpoint-visual-redo') -cne $disk -or (Visual-Pixels $visualRedo.state) -cne $editedPixels) {throw 'First Redo did not restore the unsaved visual intermediate without changing saved bytes.'}
    Entry-Key 'Ctrl+Y';$postCancel=Visual-Wait 'checkpoint-failure-redo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $postCancel $postCancelBody ($prefix+39) ($prefix+39)
    if((Visual-File $target $savedBody 'saved-checkpoint-failure-redo') -cne $disk -or (Visual-Pixels $postCancel.state) -cne $postCancelPixels) {throw 'Second Redo did not restore failed-save content without changing saved bytes.'}
    Entry-Key 'Ctrl+Y';$saved=Visual-Wait 'checkpoint-redo' {param($s,$t) !$s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $saved $savedBody ($prefix+43) ($prefix+43)
    if((Visual-File $target $savedBody 'saved-checkpoint') -cne $disk -or (Visual-Pixels $saved.state) -cne $savedPixels) {throw 'Checkpoint Undo/Redo changed saved bytes or failed to restore the complete retried save.'}
    Entry-Evidence 'EntryVisualSaveAsPreservesCompleteAssAndSavedCheckpoint' $saved.tree -Image
    $beforeConflictBody=$savedBody;$beforeConflictPixels=$savedPixels
    Entry-ClickTarget (Visual-Body $saved.tree $savedBody);Entry-Key 'Ctrl+End'
    $null=Entry-Request 'IO' $saved.state.window_id '!Type: Δ😀'
    $localBody=$savedBody+' Δ😀'
    $local=Visual-Wait 'conflict-local-edit' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $local $localBody ($prefix+47) ($prefix+47)
    $localPixels=Visual-Pixels $local.state
    if($localPixels -ceq $beforeConflictPixels -or $local.state.document.path -cne $target -or $local.state.document.draft) {throw 'Local conflict edit did not change the committed body on the saved document.'}
    $raw=[Text.UTF8Encoding]::new($false,$true).GetString([Convert]::FromBase64String($disk))
    $secondEvent=$script:visualOriginalEvents[1]
    if([regex]::Matches($raw,[regex]::Escape($secondEvent)).Count -ne 1) {throw 'External author requires the unique complete second event from the independent fixture.'}
    $script:visualConflict=@{path=$target;expected_bytes=$disk;versions=@{}}
    foreach($version in @('first','second')) {
        $external=$raw.Replace($secondEvent,$secondEvent+" External author $version Ω😀")
        $script:visualConflict.versions[$version]=[Convert]::ToBase64String([Text.UTF8Encoding]::new($false,$true).GetBytes($external))
    }
    $reloadMessage="The subtitle file has been modified by another program.`n`nDo you want to reload it?`n`nYou have unsaved edits in Aegisub. Reloading will discard the current in-memory changes.`n`nReloading only updates the subtitle script. The currently loaded audio, video, timecodes, and keyframes will be kept."
    $overwriteMessage="The subtitle file has been modified by another program since it was last loaded or saved.`n`nSaving now will overwrite those external changes. Continue?"
    $closeMessage="Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    Visual-ExternalWrite 'first'
    $null=Entry-NativePrompt -BeforeState $local.state -Title 'Subtitle file changed' -ExpectedMessage $reloadMessage -Artifact 'conflict-reload-no' -Choices @(6,7) -Choice 7 -WaitSeconds 20
    $kept=Visual-Wait 'conflict-reload-declined' {param($s,$t) (Visual-Drawn $s 'opengl')}
    Visual-ConflictState $kept $local.state $localBody ($prefix+47) $localPixels
    Entry-Evidence 'EntryVisualExternalReloadDeclinedPreservesBothVersions' $kept.tree -Image
    Entry-Key 'Ctrl+S'
    $null=Entry-NativePrompt -BeforeState $kept.state -Title 'Subtitle file changed' -ExpectedMessage $overwriteMessage -Artifact 'conflict-save-no' -Choices @(6,7) -Choice 7
    $declined=Visual-Wait 'conflict-save-declined' {param($s,$t) (Visual-Drawn $s 'opengl')}
    Visual-ConflictState $declined $local.state $localBody ($prefix+47) $localPixels
    Entry-Evidence 'EntryVisualExternalSaveDeclinedPreservesBothVersions' $declined.tree
    $session.CloseEntryWindow($declined.state.window_id)
    $null=Entry-NativePrompt -BeforeState $declined.state -Title 'Unsaved subtitle changes' -ExpectedMessage $closeMessage -Artifact 'conflict-close-save' -Choices @(6,7,2) -Choice 6 -FollowedByPrompt
    $null=Entry-NativePrompt -BeforeState $declined.state -Title 'Subtitle file changed' -ExpectedMessage $overwriteMessage -Artifact 'conflict-close-overwrite-race' -Choices @(6,7) -Choice 6 -BeforeChoice {Visual-ExternalWrite 'second'} -FollowedByPrompt
    $racePrompts=@()
    for($step=0;$step -lt 2;$step++) {
        $deadline=[Diagnostics.Stopwatch]::StartNew();$next=$null
        do {
            Check-Process
            $candidates=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Owner -eq $declined.state.hwnd -and $_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled})
            if($candidates.Count -eq 1) {$next=$candidates[0];break}
            if($candidates.Count -gt 1) {throw 'Raced close/save produced multiple enabled main-owned dialogs.'}
            Start-Sleep -Milliseconds 40
        } while($deadline.Elapsed.TotalSeconds -lt 20)
        if(!$next -or $next.Text -cnotin @('AegisubGac','Subtitle file changed') -or $next.Text -cin $racePrompts) {throw 'Raced close/save did not produce exactly one error and one new-version reload prompt.'}
        if($next.Text -ceq 'AegisubGac') {
            $null=Entry-NativePrompt -BeforeState $declined.state -Title 'AegisubGac' -ExpectedMessage 'The subtitle file changed while the save was pending; no file was written' -Artifact 'conflict-close-race-error' -FollowedByPrompt:($step -eq 0)
        } else {
            $null=Entry-NativePrompt -BeforeState $declined.state -Title 'Subtitle file changed' -ExpectedMessage $reloadMessage -Artifact 'conflict-raced-reload-no' -Choices @(6,7) -Choice 7 -FollowedByPrompt:($step -eq 0)
        }
        $racePrompts+=$next.Text
        Visual-ConflictDisk
    }
    $racePrompts | ConvertTo-Json | Set-Content (Join-Path $outputPath 'conflict-raced-prompt-order.json') -Encoding utf8NoBOM
    $retained=Visual-Wait 'conflict-close-refused' {param($s,$t) (Visual-Drawn $s 'opengl')}
    Visual-ConflictState $retained $local.state $localBody ($prefix+47) $localPixels
    Entry-Evidence 'EntryVisualCloseSaveRechecksExternalFileAndRetainsOwner' $retained.tree -Image
    $session.CloseEntryWindow($retained.state.window_id)
    $null=Entry-NativePrompt -BeforeState $retained.state -Title 'Unsaved subtitle changes' -ExpectedMessage $closeMessage -Artifact 'conflict-close-cancel' -Choices @(6,7,2) -Choice 2
    $closeCancelled=Visual-Wait 'conflict-close-cancelled' {param($s,$t) (Visual-Drawn $s 'opengl')}
    Visual-ConflictState $closeCancelled $local.state $localBody ($prefix+47) $localPixels
    Entry-ClickTarget (Visual-Body $closeCancelled.tree $localBody);Entry-Key 'Ctrl+End'
    $null=Entry-Request 'IO' $closeCancelled.state.window_id '!Type: Λ😀'
    $savedBody=$localBody+' Λ😀'
    $continuedA=Visual-Wait 'conflict-continued-edit' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $continuedA $savedBody ($prefix+51) ($prefix+51)
    $savedPixels=Visual-Pixels $continuedA.state
    if($savedPixels -ceq $localPixels -or $continuedA.state.document.path -cne $target -or $continuedA.state.document.draft) {throw 'Post-conflict editing did not retain the original dirty document and change actual pixels.'}
    Visual-ConflictDisk
    Entry-Key 'Ctrl+Z';$conflictUndo=Visual-Wait 'conflict-continued-undo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $conflictUndo $localBody ($prefix+47) ($prefix+47)
    if((Visual-Pixels $conflictUndo.state) -cne $localPixels) {throw 'Post-conflict Undo did not restore the retained local version.'}
    Visual-ConflictDisk
    Entry-Key 'Ctrl+Y';$conflictRedo=Visual-Wait 'conflict-continued-redo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $conflictRedo $savedBody ($prefix+51) ($prefix+51)
    if((Visual-Pixels $conflictRedo.state) -cne $savedPixels) {throw 'Post-conflict Redo did not restore the complete new Unicode edit.'}
    Visual-ConflictDisk
    Entry-Evidence 'EntryVisualConflictCloseCancelContinuedUnicodeUndoRedo' $conflictRedo.tree -Image
    $target=Join-Path $outputPath 'recovered-visual.ass'
    if(Test-Path -LiteralPath $target) {throw 'Conflict recovery must choose a new destination without changing the external file.'}
    Entry-Picker $target -SaveAs
    $saved=Visual-Wait 'conflict-save-as' {param($s,$t) !$s.document.modified -and $s.document.path -ceq $target -and (Visual-Drawn $s 'opengl')}
    Visual-Bookmark $saved $savedBody ($prefix+51) ($prefix+51)
    $disk=Visual-File $target $savedBody 'conflict-recovered'
    $undoStates=@(
        @{id='local';body=$localBody;end=47;pixels=$localPixels},
        @{id='before-conflict';body=$beforeConflictBody;end=43;pixels=$beforeConflictPixels},
        @{id='post-cancel';body=$postCancelBody;end=39;pixels=$postCancelPixels},
        @{id='visual';body=$edited;end=35;pixels=$editedPixels},
        @{id='original';body=$body;end=-1;pixels=$initialPixels})
    $redoStates=@($undoStates[3],$undoStates[2],$undoStates[1],$undoStates[0],@{id='saved';body=$savedBody;end=51;pixels=$savedPixels})
    $saved=Visual-History $undoStates $redoStates $target $savedBody $disk $prefix 'recovery'
    Entry-Evidence 'EntryVisualConflictSaveAsRecoversCompleteHistoryAndExternalBytes' $saved.tree -Image
    $beforeDraft=$saved;$beforeDraftBody=$savedBody;$beforeDraftPixels=$savedPixels;$beforeDraftDisk=$disk
    Entry-TypeTarget (Visual-Timing $saved '0:00:00.99' '0:00:00.99') '0:00:00.87'
    $draft=Visual-Wait 'timing-pending' {param($s,$t) $s.document.draft -and (Visual-Drawn $s 'opengl')}
    $null=Visual-Timing $draft '0:00:00.87' '0:00:00.99'
    Visual-Bookmark $draft $savedBody ($prefix+51) ($prefix+51)
    $expectedDraft=$beforeDraft.state.document | ConvertTo-Json -Depth 8 | ConvertFrom-Json
    $expectedDraft.draft=$true
    if(($draft.state.document | ConvertTo-Json -Depth 8 -Compress) -cne ($expectedDraft | ConvertTo-Json -Depth 8 -Compress) -or
        $draft.state.hwnd -ne $beforeDraft.state.hwnd -or $draft.state.window_id -cne $beforeDraft.state.window_id -or
        (Visual-File $target $savedBody 'timing-pending-disk') -cne $disk -or (Visual-Pixels $draft.state) -cne $savedPixels) {throw 'Native timing input committed early or changed the clean document, owner, body or disk.'}
    Entry-Evidence 'EntryVisualPendingTimingDraftDoesNotCommitBeforeClose' $draft.tree -Image
    $lock=[IO.File]::Open($target,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::ReadWrite)
    try {
        $session.CloseEntryWindow($draft.state.window_id)
        $null=Entry-NativePrompt -BeforeState $draft.state -Title 'Unsaved subtitle changes' -ExpectedMessage $closeMessage -Artifact 'timing-close-save' -Choices @(6,7,2) -Choice 6 -FollowedByPrompt
        $draftError=Entry-NativePrompt -BeforeState $draft.state -Title 'AegisubGac' -ExpectedMessage '' -Artifact 'timing-save-failure'
        $timingFailed=Visual-Wait 'timing-save-failed' {param($s,$t) !$s.document.draft -and $s.document.modified -and (Visual-Drawn $s 'opengl')}
        $expectedApplied=$beforeDraft.state.document | ConvertTo-Json -Depth 8 | ConvertFrom-Json
        $expectedApplied.modified=$true;$expectedApplied.revision++;$expectedApplied.committed_revision++
        if(($timingFailed.state.document | ConvertTo-Json -Depth 8 -Compress) -cne ($expectedApplied | ConvertTo-Json -Depth 8 -Compress) -or
            $timingFailed.state.hwnd -ne $beforeDraft.state.hwnd -or $timingFailed.state.window_id -cne $beforeDraft.state.window_id -or
            $timingFailed.state.capturing -or (Visual-Pixels $timingFailed.state) -cne $beforeDraftPixels) {throw 'Close/save failure did not retain exactly one applied timing transaction in the original owner.'}
        $null=Visual-Timing $timingFailed '0:00:00.87' '0:00:00.87'
        Visual-Bookmark $timingFailed $savedBody ($prefix+51) ($prefix+51)
        Visual-FailedDestination $target $beforeDraftDisk;Visual-ConflictDisk
        Entry-Evidence 'EntryVisualCloseSaveWriteFailureRetainsAppliedTimingAndOwner' $timingFailed.tree -Image
        Entry-ClickTarget (Visual-Body $timingFailed.tree $savedBody);Entry-Key 'Ctrl+End'
        Entry-Key 'Ctrl+Z'
        $timingUndo=Visual-Wait 'timing-failure-undo' {param($s,$t) !$s.document.modified -and $s.document.can_undo -and $s.document.can_redo -and !$s.document.draft -and (Visual-Drawn $s 'opengl')}
        $null=Visual-Timing $timingUndo '0:00:00.99' '0:00:00.99'
        Visual-Bookmark $timingUndo $savedBody ($prefix+51) ($prefix+51)
        if((Visual-File $target $beforeDraftBody 'timing-failure-undo-disk') -cne $beforeDraftDisk -or (Visual-Pixels $timingUndo.state) -cne $beforeDraftPixels) {throw 'Timing Undo after failed close/save did not reach the previous clean checkpoint.'}
        Entry-Key 'Ctrl+Y'
        $timingRedo=Visual-Wait 'timing-failure-redo' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and !$s.document.draft -and (Visual-Drawn $s 'opengl')}
        $null=Visual-Timing $timingRedo '0:00:00.87' '0:00:00.87'
        Visual-Bookmark $timingRedo $savedBody ($prefix+51) ($prefix+51)
        if((Visual-File $target $beforeDraftBody 'timing-failure-redo-disk') -cne $beforeDraftDisk -or (Visual-Pixels $timingRedo.state) -cne $beforeDraftPixels) {throw 'Timing Redo changed disk or the retained frame-zero subtitle image.'}
        Entry-ClickTarget (Visual-Body $timingRedo.tree $savedBody);Entry-Key 'Ctrl+End'
        $null=Entry-Request 'IO' $timingRedo.state.window_id '!Type: Ψ😀'
        $savedBody+=' Ψ😀'
        $continuedTiming=Visual-Wait 'timing-failure-continued' {param($s,$t) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo -and !$s.document.draft -and (Visual-Drawn $s 'opengl')}
        Visual-Bookmark $continuedTiming $savedBody ($prefix+55) ($prefix+55)
        $null=Visual-Timing $continuedTiming '0:00:00.87' '0:00:00.87'
        $savedPixels=Visual-Pixels $continuedTiming.state
        if($savedPixels -ceq $beforeDraftPixels) {throw 'Continued Unicode edit after timing save failure did not change actual pixels.'}
        $timingStages=@(
            @{key='Ctrl+Z';id='body-undo';body=$beforeDraftBody;time='0:00:00.87';end=51;dirty=$true;redo=$true;pixels=$beforeDraftPixels},
            @{key='Ctrl+Z';id='timing-undo';body=$beforeDraftBody;time='0:00:00.99';end=51;dirty=$false;redo=$true;pixels=$beforeDraftPixels},
            @{key='Ctrl+Y';id='timing-redo';body=$beforeDraftBody;time='0:00:00.87';end=51;dirty=$true;redo=$true;pixels=$beforeDraftPixels},
            @{key='Ctrl+Y';id='body-redo';body=$savedBody;time='0:00:00.87';end=55;dirty=$true;redo=$false;pixels=$savedPixels})
        foreach($expected in $timingStages) {
            Entry-Key $expected.key
            $saved=Visual-Wait ('timing-continued-'+$expected.id) {param($s,$t) (Visual-Drawn $s 'opengl')}
            $d=$saved.state.document
            if($d.path -cne $target -or $d.draft -or $d.modified -ne $expected.dirty -or !$d.can_undo -or $d.can_redo -ne $expected.redo) {throw 'Timing and continued text were not independent undoable transactions around the old saved checkpoint.'}
            $null=Visual-Timing $saved $expected.time $expected.time
            Visual-Bookmark $saved $expected.body ($prefix+$expected.end) ($prefix+$expected.end)
            if((Visual-File $target $beforeDraftBody ('timing-continued-'+$expected.id+'-disk')) -cne $beforeDraftDisk -or (Visual-Pixels $saved.state) -cne $expected.pixels) {throw 'Continued edit history changed the locked saved file or restored the wrong pixels.'}
            Visual-FailedDestination $target $beforeDraftDisk
        }
        Entry-Evidence 'EntryVisualFailedTimingSaveContinuedUnicodeUndoRedo' $saved.tree -Image
    } finally {$lock.Dispose()}
    Entry-Key 'Ctrl+S'
    $saved=Visual-Wait 'timing-save-retry' {param($s,$t) !$s.document.modified -and !$s.document.draft -and $s.document.path -ceq $target -and (Visual-Drawn $s 'opengl')}
    $null=Visual-Timing $saved '0:00:00.87' '0:00:00.87'
    Visual-Bookmark $saved $savedBody ($prefix+55) ($prefix+55)
    $disk=Visual-File $target $savedBody 'timing-retried' '0:00:00.87'
    $timingUndoStates=@(
        @{id='applied';body=$beforeDraftBody;end=51;pixels=$beforeDraftPixels;time='0:00:00.87'},
        @{id='previous-save';body=$beforeDraftBody;end=51;pixels=$beforeDraftPixels})+$undoStates
    $timingRedoStates=@($undoStates[3],$undoStates[2],$undoStates[1],$undoStates[0],$timingUndoStates[1],$timingUndoStates[0],
        @{id='saved';body=$savedBody;end=55;pixels=$savedPixels;time='0:00:00.87'})
    $saved=Visual-History $timingUndoStates $timingRedoStates $target $savedBody $disk $prefix 'timing-checkpoint' '0:00:00.87'
    Entry-Evidence 'EntryVisualTimingSaveRetryPreservesCompleteHistory' $saved.tree -Image
    Visual-ConfigValues;Entry-Stop
    Visual-SaveFailureLog $nativeError $draftError
    if((Visual-ConfigBytes) -cne $appliedBytes) {throw 'Process A shutdown changed applied configuration bytes.'}
    Entry-Evidence 'EntryVisualFirstProcessExitsWithPersistedProfileAndDocument' $saved.tree
    $script:visualGeneration=$null
    $null=Entry-Start 'second';Visual-ConfigValues;Entry-Picker $target
    $fresh=Visual-Wait 'fresh-process' {param($s,$t) !$s.document.loading -and $s.document.path -ceq $target -and (Visual-Drawn $s 'libplacebo')}
    $script:visualGeneration=$fresh.state.video.source_generation
    $null=Visual-Body $fresh.tree $savedBody
    $null=Visual-Timing $fresh '0:00:00.87' '0:00:00.87'
    if($fresh.state.document.modified -or $fresh.state.document.can_undo -or $fresh.state.document.can_redo -or $fresh.state.document.draft) {throw 'Fresh process did not start a clean document history.'}
    if((Visual-File $target $savedBody 'fresh-process-disk' '0:00:00.87') -cne $disk) {throw 'Restart changed recovered subtitle bytes or lost timing, cancellation, failure or conflict-recovery edits.'}
    Entry-Evidence 'EntryVisualFreshProcessConsumesNewRendererAndSavedSource' $fresh.tree -Image
    Entry-ClickTarget (Visual-Body $fresh.tree $savedBody);Entry-Key 'Ctrl+Home';Entry-Key 'Alt+K'
    $wordStart=$prefix+26
    $new=Visual-Word 'typo' $savedBody $wordStart ($wordStart+4);Visual-Pristine $new.state $fresh.state
    Entry-CaptureImage 'fresh-session-new-dictionary' $new.tree 'Spell Checker'
    $null=Visual-CloseSpell $savedBody $wordStart ($wordStart+4)
    Entry-Evidence 'EntryVisualFreshDictionaryUsesPersistedDirectoryAndUtf16Bookmark' $new.tree -Image
    Entry-Picker $target
    $reopen=Visual-Wait 'reopen' {param($s,$t) !$s.document.loading -and $s.document.revision -gt $fresh.state.document.revision -and (Visual-Drawn $s 'libplacebo')}
    Visual-Bookmark $reopen $savedBody 0 0
    $null=Visual-Timing $reopen '0:00:00.87' '0:00:00.87'
    if($reopen.state.video.source_generation -ne $fresh.state.video.source_generation -or $reopen.state.document.modified -or $reopen.state.document.can_undo -or $reopen.state.document.can_redo) {throw 'Reopen reloaded the retained video or failed to reset history.'}
    $baselineB=Visual-Pixels $reopen.state
    Entry-Evidence 'EntryVisualReopenRetainsMediaAndStartsCleanHistory' $reopen.tree -Image
    Entry-ClickTarget (Visual-Body $reopen.tree $savedBody);Entry-Key 'Ctrl+End'
    $null=Entry-Request 'IO' $reopen.state.window_id '!Type: Ω😀'
    $continued=$savedBody+' Ω😀'
    $live=Visual-Wait 'continued-edit' {param($s,$t) $s.document.modified -and $s.document.can_undo -and (Visual-Drawn $s 'libplacebo')}
    Visual-Bookmark $live $continued ($prefix+59) ($prefix+59)
    $null=Visual-Timing $live '0:00:00.87' '0:00:00.87'
    $continuedPixels=Visual-Pixels $live.state
    if($continuedPixels -ceq $baselineB) {throw 'Continued Unicode edit did not change real subtitle pixels.'}
    Entry-Key 'Ctrl+Z';$undo=Visual-Wait 'continued-undo' {param($s,$t) !$s.document.modified -and !$s.document.can_undo -and $s.document.can_redo -and (Visual-Drawn $s 'libplacebo')}
    $null=Visual-Body $undo.tree $savedBody
    $null=Visual-Timing $undo '0:00:00.87' '0:00:00.87'
    if((Visual-Pixels $undo.state) -cne $baselineB) {throw 'Continued Undo did not restore reopened pixels.'}
    Entry-Key 'Ctrl+Y';$redo=Visual-Wait 'continued-redo' {param($s,$t) $s.document.modified -and !$s.document.can_redo -and (Visual-Drawn $s 'libplacebo')}
    Visual-Bookmark $redo $continued ($prefix+59) ($prefix+59)
    $null=Visual-Timing $redo '0:00:00.87' '0:00:00.87'
    if((Visual-Pixels $redo.state) -cne $continuedPixels) {throw 'Continued Redo changed expected pixels.'}
    Entry-Key 'Ctrl+S';$final=Visual-Wait 'continued-save' {param($s,$t) !$s.document.modified -and (Visual-Drawn $s 'libplacebo')}
    Visual-Bookmark $final $continued ($prefix+59) ($prefix+59)
    $null=Visual-Timing $final '0:00:00.87' '0:00:00.87'
    $finalDisk=Visual-File $target $continued 'continued-saved' '0:00:00.87'
    Entry-Evidence 'EntryVisualContinuedUnicodeEditUndoRedoAndSave' $final.tree -Image
    Visual-ConfigValues;Entry-Stop
    if((Visual-File $target $continued 'final-disk' '0:00:00.87') -cne $finalDisk) {throw 'Normal process B exit changed saved ASS.'}
    Visual-ConfigValues
    if((Visual-ConfigBytes) -cne $appliedBytes) {throw 'Process B shutdown changed applied configuration bytes.'}
    $result.uia_client=Stop-IsolatedDesktopUia
    Entry-Evidence 'EntryVisualBothProcessesExitWithFinalDiskAndProfileIntact' $final.tree
}
