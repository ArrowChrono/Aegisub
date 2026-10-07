function Resample-WindowId($Target) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected actual native multi-window Controls.' }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { [string]$_.windowId -ceq [string]$Target.window_id })
    if ($matches.Count -ne 1 -or !$matches[0].composition -or $matches[0].title -cne $Target.window_title) { throw 'Actual native host ID/title did not uniquely match the observed hosted target.' }
    $pending = [Collections.Generic.Stack[object]]::new()
    $pending.Push($matches[0].composition)
    $found = $false
    while ($pending.Count) {
        $node = $pending.Pop(); $b = $node.bounds; $expected = $Target.bounds
        if ($node.control -and $b.x1 -eq $expected.x1 -and $b.y1 -eq $expected.y1 -and $b.x2 -eq $expected.x2 -and $b.y2 -eq $expected.y2) { $found = $true; break }
        foreach ($child in $node.children) { $pending.Push($child) }
    }
    if (!$found) { throw 'Exact observed hosted control bounds are absent from actual Controls.' }
    return [string]$matches[0].windowId
}
function Resample-Click([string] $Name, [bool] $Unused = $false) {
    $state = Wait-State { param($s) $s.targets.$Name }
    $target = $state.targets.$Name
    if ($target.center.Count -ne 2) { throw "Actual visible native geometry missing for $Name" }
    $id = Resample-WindowId $target
    $null = Request 'IO' $id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function Resample-OpenVideo([int] $Number) {
    Resample-Click 'videoMenu'
    $null = Wait-State { param($s) $s.video_menu_open -and $s.geometry_ready -and $s.targets.videoOpen }
    Resample-Click 'videoOpen'
    $file_state = Wait-State { param($s) $s.file_open -and $s.file_request_active -and $s.file_created -eq $Number -and $s.file_returned -eq ($Number-1) -and $s.geometry_ready -and !$s.file_loading -and $s.targets.fileName -and $s.targets.fileOpen }
    $asset = [IO.Path]::GetFullPath((Join-Path $outputPath 'resample.y4m'))
    if (![string]::Equals([IO.Path]::GetFullPath($file_state.file_directory), [IO.Path]::GetFullPath($outputPath), [StringComparison]::OrdinalIgnoreCase)) { throw 'Actual SDK initial folder differs from the isolated profile fixture directory.' }
    Resample-Type 'fileName' 'resample.y4m'
    $null = Wait-State { param($s) $s.file_can_open -and $s.file_name_text -ceq 'resample.y4m' }
    Resample-Click 'fileOpen'
    $returned = Wait-State { param($s) !$s.file_open -and !$s.file_request_active -and $s.file_returned -eq $Number }
    if (!$returned.file_accepted -or $returned.file_names.Count -ne 1 -or ![StringComparer]::OrdinalIgnoreCase.Equals([IO.Path]::GetFullPath([string]$returned.file_names[0]), $asset)) { throw 'Real SDK FileName/Open did not return the independently generated asset.' }
}
function Resample-Key([string] $Target, [string] $Command) {
    $state = Wait-State { param($s) $s.targets.$Target }
    $t = $state.targets.$Target
    $id = Resample-WindowId $t
    $null = Request 'IO' $id $Command
}
function Resample-Type([string] $Target, [string] $Text) {
    Resample-Click $Target $false
    Resample-Key $Target '!KeyPress:Ctrl+A'
    Resample-Key $Target "!Type:$Text"
    $null = Wait-State { param($s) $(if ($Target -eq "fileName") { $s.file_name_text } else { $s.controls.$Target.text }) -ceq $Text }
}
function Resample-Matrix([string] $Target, [int] $Index) {
    Resample-Click $Target $false
    Resample-Key $Target '!KeyPress:Home'
    for ($i = 0; $i -lt $Index; $i++) { Resample-Key $Target '!KeyPress:Down' }
    Resample-Key $Target '!KeyPress:Enter'
    $null = Wait-State { param($s) $(if ($Target -eq 'sourceMatrix') { $s.settings.source_matrix } else { $s.settings.dest_matrix }) -eq $Index }
}
function Resample-Capture([int] $Generation) {
    Resample-Key 'sourceX' '!KeyPress:F10'
    $state = Wait-State { param($s) $s.capture_error -or $s.captures -ccontains "resample-$Generation.bmp" }
    if ($state.capture_error) { throw "Dedicated F10 capture failed: $($state.capture_error)" }
    $file = Join-Path $outputPath "resample-$Generation.bmp"
    if (!(Test-Path -LiteralPath $file) -or (Get-Item -LiteralPath $file).Length -le 54) { throw 'Real F10 callback did not generate a BMP.' }
}
function Assert-Resample($State, $Expected, [long] $Revision, [bool] $Undo, [bool] $Redo, [bool] $Modified) {
    foreach ($field in @('info','styles','events','ids','rows','extradata','event_extradata','selected_rows','text_selection')) {
        if (($State.$field -join "`n") -cne ($Expected.$field -join "`n")) { throw "Complete resample oracle mismatch: $field" }
    }
    if ($State.revision -ne $Revision -or $State.can_undo -ne $Undo -or $State.can_redo -ne $Redo -or $State.modified -ne $Modified -or
        $State.active_row -ne $Expected.active_row -or $State.anchor_row -ne $Expected.anchor_row) { throw 'Resample history/selection oracle mismatch.' }
}
function Open-Resample([int] $Generation) {
    Resample-Click 'resample' $false
    $opened = Wait-State { param($s) $s.resample_open -and $s.generation -eq $Generation -and $s.geometry_ready }
    if ($opened.owner_enabled -or $opened.playback_phase -ne 0) { throw 'Production resample command failed to stop video or block the actual owner.' }
    return $opened
}
function Close-Resample([string] $Button = 'cancel') {
    Resample-Click $Button $false
    return Wait-State { param($s) !$s.resample_open -and !$s.resample_pending -and $s.owner_enabled }
}
function Resample-Scenario {
    if ($Transport -ne 'http') { throw 'Resample representative scenario requires real HTTP.' }
    $styles = @(
        'Style: Default,Arial,24,&H40808080,&H00FFFFFF,&H00000000,&H80101010,-1,0,-1,0,110,95,2,5,1,2,3,7,10,20,30,1',
        'Style: 注釈,Arial,20,&H00404040,&H00808080,&H00000000,&H00000000,0,-1,0,0,100,100,1,0,1,1.5,0.5,2,5,6,7,1')
    $events = @(
        'Dialogue: 2,0:00:01.23,0:00:04.56,Default,語り手,11,22,33,scroll up,{=0=2}{\pos(10,20)\move(0,0,100,50,10,200)\clip(0,0,100,50)\fs12\bord1\shad2\fsp3\c&H808080&}你好🌏\Ntext',
        'Dialogue: 1,0:00:05.00,0:00:08.00,注釈,Drawing,0,0,0,,{=1}{\iclip(1,m 0 0 l 10 0 10 10)\p1}m 0 0 l 10 0 10 10 0 10{\p0}',
        'Comment: 3,0:00:09.00,0:00:12.00,Default,Untouched,7,8,9,template test,{\pos(9,8)\frx10}保留 🌙')
    $info = @('Title: Independent resample fixture','ScriptType: v4.00+','PlayResX: 320','PlayResY: 200','LayoutResX: 320','LayoutResY: 200','YCbCr Matrix: TV.601','ScaledBorderAndShadow: yes','WrapStyle: 0')
    $baseline = Wait-State { param($s) !$s.resample_open -and $s.geometry_ready }
    $rev = $baseline.revision
    $expected = [pscustomobject]@{ info=$info;styles=$styles;events=$events;ids=@($baseline.ids);selected_rows=@(0,2);rows=@(0,1,2);extradata=@("0|_aegi_folddata|0;1;17","1|_aegi_folddata|1;1;17","2|custom.key|keep");event_extradata=@("0,2","1","");text_selection=@(22,17,22);active_row=2;anchor_row=2 }
    if ($baseline.ids.Count -ne 3 -or (@($baseline.ids | Select-Object -Unique)).Count -ne 3) { throw 'Independent resample fixture IDs are invalid.' }
    Assert-Resample $baseline $expected $rev $false $false $false
    $opened = Open-Resample 1
    if ($opened.video_loaded -or $opened.settings.source_x -ne 320 -or $opened.settings.source_y -ne 200 -or
        $opened.settings.dest_x -ne 320 -or $opened.settings.dest_y -ne 200 -or $opened.settings.source_matrix -ne 1 -or
        $opened.settings.dest_matrix -ne 1 -or $opened.settings.ar_mode -ne 0 -or $opened.controls.fromVideo.enabled -or
        $opened.controls.fromScript.enabled -or $opened.controls.manual.enabled -or $opened.controls.symmetrical.enabled -or
        !$opened.controls.symmetrical.selected -or ($opened.settings.margins -join ',') -ne '0,0,0,0') { throw 'No-video wx default/policy state mismatch.' }
    Resample-Type 'destX' '0'
    $null = Wait-State { param($s) !$s.controls.accept.enabled }
    Resample-Type 'destX' '2147483648'
    $null = Wait-State { param($s) !$s.controls.accept.enabled }
    Resample-Type 'destX' '320'
    Resample-Type 'sourceX' '400'
    Resample-Matrix 'sourceMatrix' 2
    Resample-Click 'fromScript' $false
    $reset = Wait-State { param($s) $s.settings.source_x -eq 320 -and $s.settings.source_y -eq 200 -and $s.settings.source_matrix -eq 1 -and !$s.controls.fromScript.enabled }
    Assert-Resample $reset $expected $rev $false $false $false
    Resample-Click 'up0' $false
    $null = Wait-State { param($s) $s.settings.source_x -eq 321 -and $s.controls.fromScript.enabled }
    Resample-Click 'fromScript' $false
    $null = Wait-State { param($s) $s.settings.source_x -eq 320 -and !$s.controls.fromScript.enabled }
    Resample-Capture 1
    $cancelled = Close-Resample
    Assert-Resample $cancelled $expected $rev $false $false $false
    $null = Open-Resample 2
    $noop = Close-Resample 'accept'
    Assert-Resample $noop $expected $rev $false $false $false
    $result.assertions += 'Actual command no-video defaults, positive-int validation, FromScript complete reset, Cancel and identical-result OK preserve full document/history'
    Resample-OpenVideo 1
    $loaded = Wait-State { param($s) $s.video_ready -and $s.video_width -eq 320 -and $s.video_height -eq 180 -and $s.video_source_matrix -ceq 'TV.601' }
    Assert-Resample $loaded $expected $rev $false $false $false
    Resample-Click 'videoPlay' $false
    $null = Wait-State { param($s) $s.playback_phase -eq 3 }
    $videoForm = Open-Resample 3
    if ($videoForm.settings.dest_x -ne 320 -or $videoForm.settings.dest_y -ne 180 -or $videoForm.settings.dest_matrix -ne 1 -or
        !$videoForm.controls.manual.enabled -or $videoForm.controls.marginLeft.enabled -or $videoForm.controls.fromVideo.enabled) { throw 'Loaded real provider defaults do not match wx reference/policy.' }
    Resample-Type 'destX' '500'
    Resample-Matrix 'destMatrix' 4
    Resample-Click 'fromVideo' $false
    $null = Wait-State { param($s) $s.settings.dest_x -eq 320 -and $s.settings.dest_y -eq 180 -and $s.settings.dest_matrix -eq 1 -and !$s.controls.fromVideo.enabled }
    foreach ($entry in @(@('addBorder',1),@('removeBorder',2))) {
        Resample-Click $entry[0] $false
        $mode = [int]$entry[1]
        $null = Wait-State { param($s) $s.settings.ar_mode -eq $mode -and !$s.controls.marginLeft.enabled -and !$s.controls.symmetrical.enabled }
    }
    Resample-Click 'manual' $false
    $null = Wait-State { param($s) $s.settings.ar_mode -eq 3 -and $s.controls.marginLeft.enabled -and !$s.controls.marginRight.enabled }
    Resample-Type 'marginLeft' '13'
    Resample-Type 'marginTop' '17'
    $null = Wait-State { param($s) ($s.settings.margins -join ',') -eq '13,13,17,17' }
    Resample-Click 'symmetrical' $false
    $null = Wait-State { param($s) !$s.controls.symmetrical.selected -and $s.controls.marginRight.enabled -and $s.controls.marginBottom.enabled }
    Resample-Type 'marginRight' '25'
    Resample-Type 'marginBottom' '35'
    $null = Wait-State { param($s) ($s.settings.margins -join ',') -eq '13,25,17,35' }
    Resample-Click 'symmetrical' $false
    $null = Wait-State { param($s) $s.controls.symmetrical.selected -and ($s.settings.margins -join ',') -eq '13,13,17,17' -and !$s.controls.marginRight.enabled }
    Resample-Click 'stretch' $false
    $null = Wait-State { param($s) $s.settings.ar_mode -eq 0 -and !$s.controls.marginLeft.enabled -and !$s.controls.symmetrical.enabled }
    $videoCancelled = Close-Resample
    Assert-Resample $videoCancelled $expected $rev $false $false $false
    $result.assertions += 'Actual loaded YUV4MPEG provider reference/matrix and playback Stop route; all AR choices and asymmetric/symmetric margins remain draft-only through Cancel'
    $null = Open-Resample 4
    Resample-Key 'sourceX' '!KeyPress:F9'
    $external = Wait-State { param($s) $s.external_edits -eq 1 -and $s.revision -eq ($rev+1) }
    $externalExpected = [pscustomobject]@{ info=@($info | ForEach-Object { if ($_ -ceq 'Title: Independent resample fixture') { 'Title: External revision guard' } else { $_ } });styles=$styles;events=$events;ids=$expected.ids;selected_rows=$expected.selected_rows;rows=$expected.rows;extradata=$expected.extradata;event_extradata=$expected.event_extradata;text_selection=$expected.text_selection;active_row=$expected.active_row;anchor_row=$expected.anchor_row }
    Assert-Resample $external $externalExpected ($rev+1) $true $false $true
    $null = Close-Resample 'accept'
    $rejected = Wait-State { param($s) $s.errors.Count -eq 1 }
    if ($rejected.errors[0] -notmatch 'Subtitle or video state changed') { throw 'Actual deferred resample completion did not reject the stale revision.' }
    Assert-Resample $rejected $externalExpected ($rev+1) $true $false $true
    Resample-Key 'resample' '!KeyPress:Ctrl+Z'
    $guardUndone = Wait-State { param($s) $s.revision -eq ($rev+2) }
    Assert-Resample $guardUndone $expected ($rev+2) $false $true $false
    $result.assertions += 'One explicit external committed Title edit during the actual modal form causes revision rejection; owner Undo restores full independent baseline, not a partial resample'
    $null = Open-Resample 5
    Resample-Type 'destY' '200'
    $redoNoop = Close-Resample 'accept'
    Assert-Resample $redoNoop $expected ($rev+2) $false $true $false
    $staleVideo = Open-Resample 6
    Resample-Key 'sourceX' '!KeyPress:F8'
    $closedVideo = Wait-State { param($s) $s.external_video_changes -eq 1 -and !$s.video_loaded }
    Assert-Resample $closedVideo $expected ($rev+2) $false $true $false
    $null = Close-Resample 'accept'
    $videoRejected = Wait-State { param($s) $s.errors.Count -eq 2 }
    if ($videoRejected.errors[1] -notmatch 'Subtitle or video state changed') { throw 'Actual stale provider reference was not rejected.' }
    Assert-Resample $videoRejected $expected ($rev+2) $false $true $false
    Resample-OpenVideo 2
    $reloaded = Wait-State { param($s) $s.video_ready -and $s.video_source_matrix -ceq 'TV.601' -and $s.video_generation -gt $staleVideo.video_generation }
    Assert-Resample $reloaded $expected ($rev+2) $false $true $false
    $result.assertions += 'Identical-result OK preserves pending Redo; actual provider Close during modal input rejects stale video without document/history changes; real provider reload retains baseline'
    $null = Open-Resample 7
    foreach ($field in @(@('sourceX','300'),@('sourceY','200'),@('destX','640'),@('destY','480'))) { Resample-Type $field[0] $field[1] }
    Resample-Click 'manual' $false
    $null = Wait-State { param($s) $s.settings.ar_mode -eq 3 -and $s.controls.marginLeft.enabled }
    Resample-Type 'marginLeft' '10'
    Resample-Type 'marginTop' '20'
    Resample-Matrix 'sourceMatrix' 1
    Resample-Matrix 'destMatrix' 2
    $prepared = Wait-State { param($s) $s.settings.source_x -eq 300 -and $s.settings.source_y -eq 200 -and $s.settings.dest_x -eq 640 -and $s.settings.dest_y -eq 480 -and
        ($s.settings.margins -join ',') -eq '10,10,20,20' -and $s.settings.source_matrix -eq 1 -and $s.settings.dest_matrix -eq 2 -and $s.controls.accept.enabled }
    Assert-Resample $prepared $expected ($rev+2) $false $true $false
    Resample-Capture 7
    $postStyles = @(
        'Style: Default,Arial,48,&H407E7E7E,&H00EBEBEB,&H00101010,&H801E1E1E,-1,0,-1,0,110,95,4,5,1,4,6,7,40,60,100,1',
        'Style: 注釈,Arial,40,&H00474747,&H007E7E7E,&H00101010,&H00101010,0,-1,0,0,100,100,2,0,1,3,1,2,30,32,54,1')
    $postEvents = @(
        'Dialogue: 2,0:00:01.23,0:00:04.56,Default,語り手,42,64,106,scroll up,{=0=2}{\pos(40,80)\move(20,40,220,140,10,200)\clip(20,40,220,140)\fs24\bord2\shad4\fsp6\c&H7E7E7E&}你好🌏\Ntext',
        'Dialogue: 1,0:00:05.00,0:00:08.00,注釈,Drawing,0,0,0,,{=1}{\iclip(1,m 20 40 l 40 40 40 60)\p1}m 0 0 l 20 0 20 20 0 20{\p0}',
        'Comment: 3,0:00:09.00,0:00:12.00,Default,Untouched,7,8,9,template test,{\pos(9,8)\frx10}保留 🌙')
    $postInfo = @('Title: Independent resample fixture','ScriptType: v4.00+','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: PC.601','ScaledBorderAndShadow: yes','WrapStyle: 0')
    $post = [pscustomobject]@{ info=$postInfo;styles=$postStyles;events=$postEvents;ids=$expected.ids;selected_rows=$expected.selected_rows;rows=$expected.rows;extradata=$expected.extradata;event_extradata=$expected.event_extradata;text_selection=$expected.text_selection;active_row=$expected.active_row;anchor_row=$expected.anchor_row }
    [ordered]@{ provenance='Complete independent literal ASS definitions and mathematical scale2/TV601-to-PC601 neutral color expectations; no resampler called for expected data';baseline=$expected;post=$post;baseline_revision=$rev;checkpoints=@(0,1,2,3,4,5) } |
        ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'resample-expected.json') -Encoding utf8NoBOM
    $null = Close-Resample 'accept'
    $applied = Wait-State { param($s) $s.revision -eq ($rev+3) }
    Assert-Resample $applied $post ($rev+3) $true $false $true
    if (($applied.event_addresses -join ',') -cne ($prepared.event_addresses -join ',')) { throw 'Apply replaced live dialogue nodes referenced by folding instead of publishing their bases.' }
    Resample-Key 'resample' '!KeyPress:Ctrl+Z'
    $undone = Wait-State { param($s) $s.revision -eq ($rev+4) }
    Assert-Resample $undone $expected ($rev+4) $false $true $false
    Resample-Key 'resample' '!KeyPress:Ctrl+Y'
    $redone = Wait-State { param($s) $s.revision -eq ($rev+5) }
    Assert-Resample $redone $post ($rev+5) $true $false $true
    $result.assertions += 'Actual Apply publishes complete independent pos/move/clip/drawing/style/margin/color/header expectations once; owner Undo/Redo restore full data, times, IDs, noncontiguous selection and text bookmark'
    $reopened = Open-Resample 8
    if ($reopened.settings.source_x -ne 640 -or $reopened.settings.source_y -ne 480 -or $reopened.settings.source_matrix -ne 2 -or
        $reopened.settings.dest_x -ne 320 -or $reopened.settings.dest_y -ne 180 -or $reopened.settings.dest_matrix -ne 1) { throw 'Reopened actual form did not load current document and real provider references.' }
    Resample-Capture 8
    Resample-Type 'destX' '640'
    Resample-Type 'destY' '480'
    Resample-Matrix 'destMatrix' 2
    $dirtyNoop = Close-Resample 'accept'
    Assert-Resample $dirtyNoop $post ($rev+5) $true $false $true
    $null = Open-Resample 9
    $final = Close-Resample
    Assert-Resample $final $post ($rev+5) $true $false $true
    $script:resampleExitExpected = $post
    $script:resampleExitRevision = $rev+5
    $result.assertions += 'Reopen loads changed script and real-video references; identical-result OK preserves dirty state/history/revision; final Cancel preserves complete committed state'
}
function Resample-DiscardExit {
    $question = Wait-State { param($s) $s.message_open -and $s.request_active -and $s.message_created -eq 1 -and $s.message_returned -eq 0 -and $s.geometry_ready }
    if ($question.message_title -cne 'Unsaved subtitle changes') { throw 'Dirty owner did not expose actual SDK Save/Discard question.' }
    Assert-Resample $question $script:resampleExitExpected $script:resampleExitRevision $true $false $true
    Resample-Click 'message_no' $false
}
