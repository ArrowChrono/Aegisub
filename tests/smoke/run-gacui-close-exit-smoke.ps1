#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateRange(1024,65535)] [int] $Port = 8941,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$exe = (Resolve-Path -LiteralPath $Executable).Path
$artifacts = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
$workerSeconds = 420
$supervisorSeconds = 435
$processSeconds = 60
$plan = @(
    @{id='native-discard'; profile='native-discard'},
    @{id='command-save'; profile='command-save'},
    @{id='saveas-cancel'; profile='saveas-cancel'},
    @{id='save-failure'; profile='save-failure'},
    @{id='clean-restart'; profile='command-save'},
    @{id='loader-cancel'; profile='loader-cancel'}
)
$editedBody = '{\b1}Close exit edited, 😀!\NSecond fragment'
$customColors = [ordered]@{
    'Colour/Subtitle/Background'='rgb(23, 29, 37)'
    'Colour/Subtitle/Syntax/Normal'='rgb(17, 34, 51)'
    'Colour/Subtitle/Syntax/Drawing X'='rgb(12, 34, 56)'
    'Colour/Subtitle/Syntax/Background/Error'='rgb(90, 80, 70)'
    'Colour/Subtitle/Syntax/Karaoke Variable'='rgb(65, 43, 21)'
}
function Save-Json([string] $Path, $Value) {
    ConvertTo-Json -InputObject $Value -Depth 100 | Set-Content -LiteralPath $Path -Encoding utf8NoBOM
}
function Read-Json([string] $Path) {
    $value = ConvertFrom-Json -InputObject ([IO.File]::ReadAllText($Path)) -AsHashtable -Depth 100 -NoEnumerate
    return ,$value
}
function Has-ExactKey([Collections.IDictionary] $Map, [string] $Key) {
    foreach ($candidate in $Map.Keys) { if ($candidate -is [string] -and [StringComparer]::Ordinal.Equals($candidate, $Key)) { return $true } }
    return $false
}
function Error-Evidence([Management.Automation.ErrorRecord] $Record) {
    if ($null -eq $Record) { return $null }
    $exceptions = [Collections.Generic.List[object]]::new()
    for ($exception = $Record.Exception; $exception; $exception = $exception.InnerException) {
        $exceptions.Add(@{type=$exception.GetType().FullName; message=$exception.Message; hresult=$exception.HResult; native_error_code=$(if ($exception -is [ComponentModel.Win32Exception]) {$exception.NativeErrorCode}); stack_trace=$exception.StackTrace; detail=$exception.ToString()})
    }
    return @{
        message=$Record.Exception.Message; fully_qualified_error_id=$Record.FullyQualifiedErrorId
        category=[string]$Record.CategoryInfo; script_stack_trace=$Record.ScriptStackTrace; target=[string]$Record.TargetObject; error_details=$Record.ErrorDetails.Message
        invocation=@{script=$Record.InvocationInfo.ScriptName; line=$Record.InvocationInfo.ScriptLineNumber; column=$Record.InvocationInfo.OffsetInLine; statement=$Record.InvocationInfo.Line; position=$Record.InvocationInfo.PositionMessage}
        exceptions=$exceptions.ToArray()
    }
}
function Require-Fields($Value, [string[]] $Names) {
    if ($Value -isnot [Collections.IDictionary]) { throw 'Required evidence is not a JSON object.' }
    foreach ($name in $Names) {
        if (!(Has-ExactKey $Value $name)) { throw "Required evidence field is missing: $name" }
    }
}
function Set-Option($Config, [string] $Key, $Value) {
    $parts = $Key.Split('/')
    $node = $Config
    for ($index = 0; $index -lt $parts.Count - 1; ++$index) {
        if (!$node.Contains($parts[$index])) { $node[$parts[$index]] = @{} }
        $node = $node[$parts[$index]]
    }
    $node[$parts[-1]] = $Value
}
function Merge-Config($Destination, $Source) {
    foreach ($key in $Source.Keys) {
        if ($Source[$key] -is [Collections.IDictionary] -and $Destination.Contains($key)) {
            Merge-Config $Destination[$key] $Source[$key]
        } else { $Destination[$key] = $Source[$key] }
    }
}
function Format-DefaultSeedColors($Node) {
    if ($Node -is [Array]) {
        foreach ($item in $Node) { Format-DefaultSeedColors $item }
        return
    }
    if ($Node -isnot [Collections.IDictionary]) { return }
    foreach ($key in @($Node.Keys)) {
        $value = $Node[$key]
        if ($value -isnot [string]) { Format-DefaultSeedColors $value; continue }
        if ($value -cmatch '^rgb\(\s*([0-9]{1,3})\s*,\s*([0-9]{1,3})\s*,\s*([0-9]{1,3})\s*\)$') {
            $red = [int]$Matches[1]; $green = [int]$Matches[2]; $blue = [int]$Matches[3]
            if ($red -gt 255 -or $green -gt 255 -or $blue -gt 255) { throw 'Default seed RGB component is outside the color range.' }
            $Node[$key] = 'rgb({0}, {1}, {2})' -f $red,$green,$blue
        } elseif ($value -cmatch '^&H([0-9A-Fa-f]{2})([0-9A-Fa-f]{2})([0-9A-Fa-f]{2})&$') {
            $blue = [Convert]::ToInt32($Matches[1],16); $green = [Convert]::ToInt32($Matches[2],16); $red = [Convert]::ToInt32($Matches[3],16)
            $Node[$key] = 'rgb({0}, {1}, {2})' -f $red,$green,$blue
        }
    }
}
function Config-Diff($Left, $Right) {
    $changes = [Collections.Generic.List[object]]::new()
    $compare = {
        param($A, $B, [string] $Path, [bool] $HasA = $true, [bool] $HasB = $true)
        if ($HasA -and $HasB -and $A -is [Collections.IDictionary] -and $B -is [Collections.IDictionary]) {
            $keys = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
            foreach ($key in @($A.Keys) + @($B.Keys)) { $null = $keys.Add($key) }
            foreach ($key in @($keys | Sort-Object -CaseSensitive)) {
                $presentA = Has-ExactKey $A $key; $presentB = Has-ExactKey $B $key
                $valueA = $null; $valueB = $null
                if ($presentA) { $valueA = $A[$key] }
                if ($presentB) { $valueB = $B[$key] }
                & $compare $valueA $valueB ($Path + '/' + $key.Replace('~','~0').Replace('/','~1')) $presentA $presentB
            }
            return
        }
        if ($HasA -and $HasB -and $A -is [Array] -and $B -is [Array]) {
            for ($index = 0; $index -lt [Math]::Max($A.Count, $B.Count); ++$index) {
                $presentA = $index -lt $A.Count; $presentB = $index -lt $B.Count
                $valueA = $null; $valueB = $null
                if ($presentA) { $valueA = $A[$index] }
                if ($presentB) { $valueB = $B[$index] }
                & $compare $valueA $valueB ($Path + '/' + $index) $presentA $presentB
            }
            return
        }
        $typeA = if (!$HasA) { 'missing' } elseif ($null -eq $A) { 'null' } elseif ($A -is [string]) { 'string' } elseif ($A -is [bool]) { 'bool' } elseif ($A -is [ValueType]) { 'number' } else { $A.GetType().Name }
        $typeB = if (!$HasB) { 'missing' } elseif ($null -eq $B) { 'null' } elseif ($B -is [string]) { 'string' } elseif ($B -is [bool]) { 'bool' } elseif ($B -is [ValueType]) { 'number' } else { $B.GetType().Name }
        if ($typeA -cne $typeB -or ($typeA -ceq 'string' -and ![StringComparer]::Ordinal.Equals($A, $B)) -or ($typeA -cne 'string' -and $A -ne $B)) {
            $changes.Add(@{path=$Path; before_present=$HasA; after_present=$HasB; before=$A; after=$B})
        }
    }
    & $compare $Left $Right ''
    return ,$changes.ToArray()
}
function Assert-Config($Expected, $Actual, [string] $Label, [string] $Directory) {
    $changes = Config-Diff $Expected $Actual
    Save-Json (Join-Path $Directory ($Label + '-diff.json')) $changes
    if ($changes.Count) { throw "Complete configuration differs from its independent baseline: $Label" }
}
function Assert-Sequence($Actual, $Expected, [string] $Label) {
    if ($Actual -isnot [Array] -or $Actual.Count -ne $Expected.Count) { throw "Evidence sequence count differs: $Label" }
    for ($index = 0; $index -lt $Expected.Count; ++$index) {
        if ($Actual[$index] -isnot [string] -or $Actual[$index] -cne $Expected[$index]) { throw "Evidence sequence differs: $Label" }
    }
}
function Assert-Bytes([string] $ExpectedPath, [string] $ActualPath, [string] $Label) {
    $expected = [IO.File]::ReadAllBytes($ExpectedPath)
    $actual = [IO.File]::ReadAllBytes($ActualPath)
    if (![Linq.Enumerable]::SequenceEqual[byte]($expected, $actual)) { throw "Byte-preservation contract differs: $Label" }
}
function Read-AssEvents([string] $Path) {
    $events = [Collections.Generic.List[object]]::new()
    $inside = $false
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -cmatch '^\[') { $inside = $line -ceq '[Events]'; continue }
        if (!$inside -or $line -cnotmatch '^(Dialogue|Comment):\s*(.*)$') { continue }
        $kind = $Matches[1]; $parts = $Matches[2].Split(',', 10)
        if ($parts.Count -ne 10) { throw 'ASS event must retain all ten fields.' }
        $events.Add(@{kind=$kind; layer=$parts[0]; start=$parts[1]; end=$parts[2]; style=$parts[3]; actor=$parts[4]; margin_l=[int]$parts[5]; margin_r=[int]$parts[6]; margin_v=[int]$parts[7]; effect=$parts[8]; text=$parts[9]})
    }
    if ($events.Count -ne 3) { throw 'Representative ASS must retain three events including its comment and multiline row.' }
    return ,$events.ToArray()
}
function Read-AssStructure([string] $Path, [switch] $Saved) {
    $sections = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $order = [Collections.Generic.List[string]]::new()
    $comments = [Collections.Generic.List[string]]::new()
    $section = $null
    foreach ($rawLine in [IO.File]::ReadAllLines($Path)) {
        $line = $rawLine
        if (!$line.Trim()) { continue }
        if ($line -cmatch '^\[([^\]]+)\]$') {
            $section = $Matches[1]
            if ($sections.ContainsKey($section)) { throw 'ASS section must not be repeated.' }
            $order.Add($section); $sections.Add($section, [Collections.Generic.List[string]]::new())
            continue
        }
        if ($null -eq $section) { throw 'ASS data appeared outside a section.' }
        if ($section -ceq 'Script Info' -and $line.StartsWith(';', [StringComparison]::Ordinal)) { $comments.Add($line); continue }
        $sections[$section].Add($line)
    }
    if ($Saved) {
        if ($comments.Count -ne 0) { throw 'Saved ASS must preserve exactly zero Script Info comments.' }
    } elseif ($comments.Count) { throw 'Seed ASS unexpectedly includes generator comments.' }
    foreach ($name in @($sections.Keys)) {
        $lines = $sections[$name].ToArray()
        if ($name -ceq 'V4+ Styles') {
            if ($lines.Count -lt 2 -or $lines[0] -cnotmatch '^Format: (.+)$') { throw 'ASS styles require the complete format and style records.' }
            $format = @($Matches[1].Split(',') | ForEach-Object {$_.Trim()})
            Assert-Sequence $format @('Name','Fontname','Fontsize','PrimaryColour','SecondaryColour','OutlineColour','BackColour','Bold','Italic','Underline','StrikeOut','ScaleX','ScaleY','Spacing','Angle','BorderStyle','Outline','Shadow','Alignment','MarginL','MarginR','MarginV','Encoding') 'complete ASS style fields'
            $styles = [Collections.Generic.List[object]]::new()
            foreach ($line in $lines[1..($lines.Count - 1)]) {
                if ($line -cnotmatch '^Style: (.+)$') { throw 'ASS styles contain an unexpected record.' }
                $parts = $Matches[1].Split(',')
                if ($parts.Count -ne 23) { throw 'ASS style must preserve all twenty-three fields.' }
                $fields = [object[]]$parts
                foreach ($index in @(2,11,12,13,14,16,17)) { $fields[$index] = [double]::Parse($parts[$index], [Globalization.CultureInfo]::InvariantCulture) }
                foreach ($index in @(7,8,9,10,15,18,19,20,21,22)) { $fields[$index] = [int]::Parse($parts[$index], [Globalization.CultureInfo]::InvariantCulture) }
                foreach ($index in @(3,4,5,6)) {
                    if ($parts[$index] -cnotmatch '^&H[0-9A-F]{8}$') { throw 'ASS style color must preserve its explicit eight-digit alpha and RGB value.' }
                }
                $styles.Add($fields)
            }
            $sections[$name] = @{format=$format; styles=$styles.ToArray()}
        } elseif ($name -ceq 'Events') {
            if ($lines.Count -ne 4 -or $lines[0] -cne 'Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text') { throw 'ASS event section format or record count changed.' }
            foreach ($line in $lines[1..3]) { if ($line -cnotmatch '^(Dialogue|Comment): ') { throw 'ASS events contain an unexpected record.' } }
            $sections[$name] = @{format=$lines[0]; record_count=3}
        } else { $sections[$name] = $lines }
    }
    return @{section_order=$order.ToArray(); sections=$sections}
}
function Assert-Bitmap([string] $Directory, [string] $Name) {
    if (!$Name -or [IO.Path]::GetFileName($Name) -cne $Name -or $Name -cnotmatch '^close-exit-[a-z-]+-(owner|preferences|menu)\.bmp$') { throw 'Screenshot reference is not a phase-owned relative BMP.' }
    $stream = [IO.File]::OpenRead((Join-Path $Directory $Name))
    $reader = [IO.BinaryReader]::new($stream)
    try {
        if ($stream.Length -lt 54 -or $reader.ReadUInt16() -ne 0x4d42) { throw 'Screenshot does not contain a BMP header.' }
        $declared = $reader.ReadUInt32()
        $stream.Position = 10; $offset = $reader.ReadUInt32(); $header = $reader.ReadUInt32()
        $width = $reader.ReadInt32(); $height = $reader.ReadInt32(); $planes = $reader.ReadUInt16(); $bits = $reader.ReadUInt16()
        if ($declared -ne $stream.Length -or $header -lt 40 -or $offset -lt 54 -or $width -le 0 -or $height -eq 0 -or $planes -ne 1 -or $bits -notin @(24,32)) { throw 'Screenshot dimensions or pixel format are invalid.' }
        $stride = [long]([Math]::Floor(([long]$width * $bits + 31) / 32) * 4)
        if ($offset + $stride * [Math]::Abs([long]$height) -gt $stream.Length) { throw 'Screenshot pixel data is truncated.' }
        return @{file=$Name; width=$width; height=[Math]::Abs($height); bits_per_pixel=$bits}
    } finally { $reader.Dispose() }
}
function Assert-Geometry($Geometry, [string] $Control, [long] $OwnerNative, [long] $OwnerHwnd) {
    Require-Fields $Geometry @('control','native_id','native_parent_id','owner_native_id','hwnd','rendered_frames','render_boundary','logical_bounds','logical_client','native_bounds_points','native_client','ancestor_clips','fully_allocated')
    foreach ($field in @('native_id','native_parent_id','owner_native_id','hwnd','rendered_frames','render_boundary')) {
        if ($Geometry[$field] -isnot [ValueType] -or $Geometry[$field] -is [bool] -or $Geometry[$field] -lt 0) { throw 'Native target identity/render observation is not a nonnegative number.' }
    }
    if ($Geometry.control -cne $Control -or $Geometry.native_id -le 0 -or $Geometry.native_id -eq $OwnerNative -or $Geometry.native_parent_id -ne $OwnerNative -or $Geometry.owner_native_id -ne $OwnerNative -or $Geometry.hwnd -le 0 -or $Geometry.hwnd -eq $OwnerHwnd -or $Geometry.rendered_frames -le $Geometry.render_boundary -or $Geometry.fully_allocated -isnot [bool] -or !$Geometry.fully_allocated) { throw 'Native GUI target identity, parent, rendering boundary or allocation differs.' }
    foreach ($field in @('logical_bounds','native_bounds_points','logical_client','native_client')) {
        $length = if ($field -in @('logical_bounds','native_bounds_points')) {4} else {2}
        if ($Geometry[$field] -isnot [Array] -or $Geometry[$field].Count -ne $length) { throw 'Native GUI target rectangle/extent is incomplete.' }
        foreach ($value in $Geometry[$field]) { if ($value -isnot [ValueType] -or $value -is [bool]) { throw 'Native GUI target coordinates must retain their numeric type.' } }
    }
    foreach ($pair in @(@('logical_bounds','logical_client'),@('native_bounds_points','native_client'))) {
        $rect = $Geometry[$pair[0]]; $client = $Geometry[$pair[1]]
        if ($client[0] -le 0 -or $client[1] -le 0 -or $rect[0] -lt 0 -or $rect[1] -lt 0 -or $rect[2] -le $rect[0] -or $rect[3] -le $rect[1] -or $rect[2] -gt $client[0] -or $rect[3] -gt $client[1]) { throw 'Actual target is not fully contained in its logical/native client.' }
    }
    if ($Geometry.ancestor_clips -isnot [Array] -or !$Geometry.ancestor_clips.Count) { throw 'Actual target has no retained ancestor clipping chain.' }
    $bounds = $Geometry.logical_bounds
    foreach ($clip in $Geometry.ancestor_clips) {
        if ($clip -isnot [Array] -or $clip.Count -ne 4) { throw 'Target ancestor clipping rectangle is incomplete.' }
        foreach ($value in $clip) { if ($value -isnot [ValueType] -or $value -is [bool]) { throw 'Ancestor clipping coordinates must retain their numeric type.' } }
        if ($bounds[0] -lt $clip[0] -or $bounds[1] -lt $clip[1] -or $bounds[2] -gt $clip[2] -or $bounds[3] -gt $clip[3]) { throw 'Actual target extends outside an ancestor clip.' }
    }
}
function Assert-Media($Media, [switch] $Current) {
    $ownerKeys = @('audio_loaded','video_loaded','audio_opening','video_opening','audio_path','video_path','audio_source_generation','video_source_generation','audio_playing','audio_playback_id','transport_phase','transport_audio_clock')
    Require-Fields $Media ($ownerKeys + @('video_current_frame_drawn','video_displayed_frame','video_requested_frame','video_frame_pending','video_playback_request_pending','video_drawn_frame','video_surface_frame','video_upload_revision','video_drawn_revision','video_present_count','transport_target_frame'))
    foreach ($field in @('audio_loaded','video_loaded','audio_opening','video_opening','audio_playing','transport_audio_clock','video_current_frame_drawn','video_frame_pending','video_playback_request_pending')) {
        if ($Media[$field] -isnot [bool]) { throw 'Media evidence boolean lost its actual type.' }
    }
    foreach ($field in @('audio_source_generation','video_source_generation','audio_playback_id','transport_phase','video_displayed_frame','video_requested_frame','video_drawn_frame','video_surface_frame','video_upload_revision','video_drawn_revision','video_present_count','transport_target_frame')) {
        if ($Media[$field] -isnot [ValueType] -or $Media[$field] -is [bool] -or $Media[$field] -lt 0) { throw 'Media source/frame identity is not a nonnegative number.' }
    }
    if (!$Media.audio_loaded -or !$Media.video_loaded -or $Media.audio_opening -or $Media.video_opening -or !$Media.audio_playing -or !$Media.transport_audio_clock -or $Media.audio_path -cne 'dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000' -or $Media.video_path -cne '?dummy:25:2500:1280:720:20:40:60:c' -or $Media.audio_source_generation -le 0 -or $Media.video_source_generation -le 0 -or $Media.audio_playback_id -le 0 -or $Media.transport_phase -ne 3 -or $Media.video_upload_revision -le 0 -or $Media.video_drawn_revision -le 0 -or $Media.video_drawn_revision -gt $Media.video_upload_revision -or $Media.video_present_count -le 0) { throw 'Close/exit changed the actual generated source or playing audio-clock owner.' }
    if ($Media.video_current_frame_drawn) {
        if ($Media.video_frame_pending -or $Media.video_displayed_frame -ne $Media.video_drawn_frame -or $Media.video_displayed_frame -ne $Media.video_surface_frame -or $Media.video_upload_revision -ne $Media.video_drawn_revision) { throw 'A claimed current presentation is not the actual uploaded and drawn frame.' }
    }
    if ($Current -and (!$Media.video_current_frame_drawn -or $Media.video_frame_pending -or $Media.video_playback_request_pending -or $Media.transport_target_frame -ne $Media.video_displayed_frame)) { throw 'Initial playing-media acceptance did not draw the exact current transport target.' }
    $owner = @{}
    foreach ($key in $ownerKeys) { $owner[$key] = $Media[$key] }
    return $owner
}
function Validate-Phase([string] $Phase, [string] $Directory, [long] $NativePid, [string] $ProfileDirectory, $ExpectedConfig) {
    $contract = CloseExit-Case $Phase
    $report = Read-Json (Join-Path $Directory 'close-exit-result.json')
    Require-Fields $report @('status','phase','pid','ui_thread_id','owner_hwnd','case_ids','snapshots','events','native_dialogs','preferences_geometry','menu_geometry','file_menu_dispatch','loader_gate','interactions','window_closing_count','window_ready_count','window_closed_count','teardown','normal_exit','detail','total_timeout_seconds','physical_mouse_acceptance','native_dialog_dispatch','native_close_dispatch','save_error')
    foreach ($field in @('pid','ui_thread_id','owner_hwnd','window_closing_count','window_ready_count','window_closed_count','total_timeout_seconds')) {
        if ($report[$field] -isnot [ValueType] -or $report[$field] -is [bool]) { throw 'Process/window identity and lifecycle counts must retain their numeric type.' }
    }
    Assert-Sequence $report.case_ids @($contract.case) 'phase case ID'
    Assert-Sequence @($report.snapshots.stage) $contract.stages 'phase stages'
    Assert-Sequence $report.teardown @('activation-deactivated','loader-cancelled-and-joined','workspace-retired','queue-drained','runtime-shutdown','queue-closed','owned-file-attributes-restored','normal-exit-receipt') 'ordered teardown boundaries'
    if ($report.status -cne 'passed' -or $report.phase -cne $Phase -or $report.pid -ne $NativePid -or $report.ui_thread_id -le 0 -or $report.owner_hwnd -le 0 -or $report.normal_exit -isnot [bool] -or !$report.normal_exit -or $report.detail -cne '' -or $report.total_timeout_seconds -ne $processSeconds -or $report.physical_mouse_acceptance -isnot [bool] -or $report.physical_mouse_acceptance -or $report.native_dialog_dispatch -cne 'external-worker-validated-owned-HWND-button-BM_CLICK' -or $report.native_close_dispatch -cne 'AutomationService HTTP IO !Exit/INativeWindow::Hide(true)' -or $report.window_closing_count -ne $contract.final_closing -or $report.window_ready_count -ne 1 -or $report.window_closed_count -ne 1) { throw 'Native close/exit report differs from the explicit process contract.' }
    foreach ($pair in @(@('close-exit-snapshots.json','snapshots'),@('close-exit-native-dialogs.json','native_dialogs'),@('close-exit-interactions.json','interactions'))) {
        if ($Phase -ceq 'clean-restart' -and $pair[1] -in @('native_dialogs','interactions')) {
            if (Test-Path -LiteralPath (Join-Path $Directory $pair[0])) { throw 'Clean File Exit unexpectedly created a native interaction artifact.' }
            if ($report[$pair[1]] -isnot [Array] -or $report[$pair[1]].Count -ne 0) { throw 'Clean File Exit unexpectedly prompted.' }
        } else { Assert-Config $report[$pair[1]] (Read-Json (Join-Path $Directory $pair[0])) ('retained-' + $pair[1]) $Directory }
    }
    $events = Read-Json (Join-Path $Directory 'close-exit-events.json')
    if ($events -isnot [Array]) { throw 'Native event evidence must retain its explicit JSON-array shape.' }
    Assert-Config $report.events $events 'retained-events' $Directory
    $eventOrder = if ($Phase -ceq 'loader-cancel') {@('Run','LoaderCompletionHeld','ClosePromptAfterReaderJoin','WindowClosing','StaleLoaderCompletionRejected','WindowClosing','WindowReadyToClose','WindowClosed')} else {@(@('Run') + @((1..$contract.final_closing) | ForEach-Object {'WindowClosing'}) + @('WindowReadyToClose','WindowClosed'))}
    Assert-Sequence @($events.event) $eventOrder 'native window and loader-retirement event order'
    $closing = 0; $ready = 0; $closed = 0
    for ($index = 0; $index -lt $events.Count; ++$index) {
        $event = $events[$index]
        Require-Fields $event @('event','pid','step','window_closing_count','window_ready_count','window_closed_count')
        if ($eventOrder[$index] -ceq 'WindowClosing') { ++$closing }
        if ($eventOrder[$index] -ceq 'WindowReadyToClose') { ++$ready }
        if ($eventOrder[$index] -ceq 'WindowClosed') { ++$closed }
        if ($event.pid -ne $NativePid -or $event.window_closing_count -ne $closing -or $event.window_ready_count -ne $ready -or $event.window_closed_count -ne $closed) { throw 'Native window event identity or monotonic close counters differ.' }
    }
    $palette = @{}
    foreach ($key in $customColors.Keys) {
        if ($customColors[$key] -cnotmatch '^rgb\(([0-9]+), ([0-9]+), ([0-9]+)\)$') { throw 'Custom RGB oracle is malformed.' }
        $palette[$key] = @([int]$Matches[1],[int]$Matches[2],[int]$Matches[3],0)
    }
    $images = [Collections.Generic.List[object]]::new()
    $previousOwner = $null
    $mediaOwner = $null; $previousMedia = $null
    if ($Phase -ceq 'native-discard') {
        $previousMedia = Read-Json (Join-Path $Directory 'close-exit-media-playing.json')
        $mediaOwner = Assert-Media $previousMedia -Current
    }
    for ($index = 0; $index -lt $report.snapshots.Count; ++$index) {
        $snapshot = $report.snapshots[$index]; $stage = $contract.stages[$index]
        Require-Fields $snapshot @('stage','owner','timing_query','palette','owner_hwnd','owner_enabled','native_enabled','owner_opening','modal_blocked','loader_loading','window_closing_count','window_ready_count','window_closed_count','config_file','hotkey_file','owner_image')
        $pending = $stage -ceq 'preferences-pending'
        foreach ($field in @('owner_enabled','native_enabled','owner_opening','modal_blocked','loader_loading')) {
            if ($snapshot[$field] -isnot [bool]) { throw "Snapshot boolean is missing its actual type: $field" }
        }
        $loading = $Phase -ceq 'loader-cancel' -and $stage -in @('loader-completion-held','close-cancel')
        if ($snapshot.owner_hwnd -ne $report.owner_hwnd -or $snapshot.owner_enabled -eq $pending -or $snapshot.native_enabled -eq $pending -or !$snapshot.owner_opening -or $snapshot.modal_blocked -ne $pending -or $snapshot.loader_loading -ne $loading -or $snapshot.window_closing_count -ne $contract.closing[$index] -or $snapshot.window_ready_count -ne 0 -or $snapshot.window_closed_count -ne 0) { throw 'Snapshot owner, modal, loading or close-attempt state differs.' }
        $prefix = 'close-exit-' + $stage
        if ($snapshot.config_file -cne ($prefix + '-config.json') -or $snapshot.hotkey_file -cne ($prefix + '-hotkey.json') -or $snapshot.owner_image -cne ($prefix + '-owner.bmp')) { throw 'Stage artifacts are not bound to this precise snapshot.' }
        Assert-Config $ExpectedConfig (Read-Json (Join-Path $Directory $snapshot.config_file)) ($stage + '-complete-config') $Directory
        Assert-Bytes (Join-Path $Directory 'before-launch-config.json') (Join-Path $Directory $snapshot.config_file) ($stage + ' in-process config')
        Assert-Bytes (Join-Path $seedDirectory 'hotkey.json') (Join-Path $Directory $snapshot.hotkey_file) ($stage + ' hotkeys')
        Assert-Config $palette $snapshot.palette ($stage + '-custom-rgb') $Directory
        $images.Add((Assert-Bitmap $Directory $snapshot.owner_image))
        if ($pending) {
            Require-Fields $snapshot @('preferences_image')
            if ($snapshot.preferences_image -cne ($prefix + '-preferences.bmp')) { throw 'Pending Preferences screenshot has a different stage identity.' }
            $images.Add((Assert-Bitmap $Directory $snapshot.preferences_image))
        } elseif ($snapshot.Contains('preferences_image')) { throw 'A closed Preferences transaction still claims an open dialog capture.' }
        if ($Phase -ceq 'clean-restart' -and $stage -in @('menu-open','before-menu-exit')) {
            Require-Fields $snapshot @('menu_image')
            if ($snapshot.menu_image -cne ($prefix + '-menu.bmp')) { throw 'The actual File menu capture has a different stage identity.' }
            $images.Add((Assert-Bitmap $Directory $snapshot.menu_image))
        } elseif (Has-ExactKey $snapshot 'menu_image') { throw 'A closed File menu still claims an open native popup capture.' }
        if ($Phase -ceq 'native-discard' -and $index -ge 2) {
            Require-Fields $snapshot @('media')
            $currentOwner = Assert-Media $snapshot.media
            Assert-Config $mediaOwner $currentOwner ($stage + '-cancelled-media-owner') $Directory
            if ($previousMedia) {
                foreach ($field in @('video_upload_revision','video_drawn_revision','video_present_count')) { if ($snapshot.media[$field] -lt $previousMedia[$field]) { throw 'Cancelled close regressed the current renderer publication identity.' } }
            }
            $previousMedia = $snapshot.media
        } elseif (Has-ExactKey $snapshot 'media') { throw 'An unrelated phase claims the generated-media cancellation owner.' }
        if ($Phase -ceq 'saveas-cancel') {
            if ($snapshot.Contains('mru_file')) { throw 'An unnamed cancelled Save As must not publish an accepted-path MRU.' }
        } else {
            Require-Fields $snapshot @('mru_file')
            if ($snapshot.mru_file -cne ($prefix + '-mru.json')) { throw 'MRU capture has a different stage identity.' }
            $mru = Read-Json (Join-Path $Directory $snapshot.mru_file)
            Require-Fields $mru @('Subtitle')
            Assert-Sequence $mru.Subtitle @('baseline.ass') 'accepted subtitle path MRU'
        }
        $owner = $snapshot.owner
        Require-Fields $owner @('native_id','source_id','body_control_id','path','body','body_view','revision','committed_revision','rows','active','anchor','line_id','selected','dirty','can_undo','can_redo','local_can_undo','local_can_redo','draft','committed_start_ms','committed_end_ms','start_view','end_view','duration_view','caret')
        $loaded = $stage -ceq 'loaded' -or $Phase -ceq 'clean-restart'
        $applied = $Phase -ceq 'save-failure' -and $stage -in @('save-failed','native-cancel','before-discard')
        $initialStart = if ($Phase -ceq 'saveas-cancel') {0} elseif ($Phase -ceq 'clean-restart') {1230} else {1000}
        $initialEnd = if ($Phase -ceq 'saveas-cancel') {5000} elseif ($Phase -ceq 'clean-restart') {5680} else {4000}
        $body = if ($Phase -ceq 'clean-restart' -or !$loaded) {$editedBody} elseif ($Phase -ceq 'saveas-cancel') {''} else {$expectedEvents[0].text}
        $draft = !$loaded -and !$applied
        $timingStart = if ($loaded) {$initialStart} else {1234}; $timingEnd = if ($loaded) {$initialEnd} else {5678}
        $committedStart = if ($applied) {1234} else {$initialStart}; $committedEnd = if ($applied) {5678} else {$initialEnd}
        Require-Fields $snapshot.timing_query @('available','range')
        $expectedTimingQuery = @{available=(!$loading); range=$null}
        if (!$loading) { $expectedTimingQuery.range = @($timingStart,$timingEnd) }
        Assert-Config $expectedTimingQuery $snapshot.timing_query ($stage + '-current-timing-query') $Directory
        $expectedRawTiming = if (!$loaded -or $Phase -ceq 'clean-restart') {@{start_view='0:00:01.23'; end_view='0:00:05.68'; duration_view='0:00:04.45'}} elseif ($Phase -ceq 'saveas-cancel') {@{start_view='0:00:00.00'; end_view='0:00:05.00'; duration_view='0:00:05.00'}} else {@{start_view='0:00:01.00'; end_view='0:00:04.00'; duration_view='0:00:03.00'}}
        Assert-Config $expectedRawTiming @{start_view=$owner.start_view; end_view=$owner.end_view; duration_view=$owner.duration_view} ($stage + '-raw-timing-fields') $Directory
        foreach ($field in @('dirty','can_undo','can_redo','local_can_undo','local_can_redo','draft')) {
            if ($owner[$field] -isnot [bool]) { throw "Owner boolean is missing its actual type: $field" }
        }
        if ($owner.native_id -le 0 -or $owner.source_id -le 0 -or $owner.body_control_id -le 0 -or $owner.line_id -lt 0 -or $owner.revision -lt 0 -or $owner.committed_revision -lt 0 -or $owner.rows -ne $(if ($Phase -ceq 'saveas-cancel') {1} else {3}) -or $owner.active -ne 0 -or $owner.anchor -ne 0 -or $owner.body -cne $body -or $owner.body_view -cne $body -or $owner.path -cne $(if ($Phase -ceq 'saveas-cancel') {''} else {'baseline.ass'}) -or $owner.dirty -ne (!$loaded) -or $owner.draft -ne $draft -or $owner.can_undo -ne (!$loaded) -or $owner.can_redo -or $owner.committed_start_ms -ne $committedStart -or $owner.committed_end_ms -ne $committedEnd -or $owner.selected -isnot [Array] -or $owner.selected.Count -ne 1 -or $owner.selected[0] -ne 0 -or $owner.caret -isnot [Array] -or $owner.caret.Count -ne 4 -or $owner.start_view -isnot [string] -or !$owner.start_view -or $owner.end_view -isnot [string] -or !$owner.end_view) { throw "Independent document/body/timing/history oracle differs at $stage." }
        if ($previousOwner -and $stage -cne 'edited' -and $stage -cne 'media-playing' -and $stage -cne 'save-failed') {
            Assert-Config $previousOwner $owner ($stage + '-cancelled-owner') $Directory
        }
        $previousOwner = $owner
    }
    Save-Json (Join-Path $Directory 'verified-images.json') $images.ToArray()
    foreach ($pair in @(@('preferences_geometry','close-exit-preferences-geometry.json'),@('menu_geometry','close-exit-menu-geometry.json'))) {
        $expectedControls = @(if ($pair[0] -ceq 'preferences_geometry' -and $Phase -ceq 'native-discard') {'restoreEditorColors'; 'cancel'} elseif ($pair[0] -ceq 'menu_geometry' -and $Phase -ceq 'clean-restart') {'fileExit'})
        if ($report[$pair[0]] -isnot [Array] -or $report[$pair[0]].Count -ne $expectedControls.Count) { throw 'Native action geometry count differs from the precise phase contract.' }
        if ($expectedControls.Count) {
            Assert-Config $report[$pair[0]] (Read-Json (Join-Path $Directory $pair[1])) ('retained-' + $pair[0]) $Directory
            $previousGeometry = $null
            for ($index = 0; $index -lt $expectedControls.Count; ++$index) {
                $geometry = $report[$pair[0]][$index]
                Assert-Geometry $geometry $expectedControls[$index] $report.snapshots[0].owner.native_id $report.owner_hwnd
                if ($previousGeometry -and ($geometry.native_id -ne $previousGeometry.native_id -or $geometry.hwnd -ne $previousGeometry.hwnd -or $geometry.render_boundary -lt $previousGeometry.rendered_frames)) { throw 'Preferences actions changed native host or skipped the post-action rendered boundary.' }
                $previousGeometry = $geometry
            }
        } elseif (Test-Path -LiteralPath (Join-Path $Directory $pair[1])) { throw 'An unrelated phase left an unexpected native target geometry artifact.' }
    }
    if ($report.file_menu_dispatch -cne 'AutomationService HTTP Controls/IO owner Alt+F then actual popup X access key') { throw 'File Exit was not bound to the actual owned popup access-key route.' }
    if ($report.native_dialogs -isnot [Array] -or $report.native_dialogs.Count -ne $contract.dialogs.Count) { throw 'Native dialog sequence count differs.' }
    $unsavedTitle = 'Unsaved subtitle changes'
    $unsavedText = "Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing."
    $interactions = [Collections.Generic.List[object]]::new()
    for ($index = 0; $index -lt $contract.dialogs.Count; ++$index) {
        $dialog = $report.native_dialogs[$index]; $expected = $contract.dialogs[$index]
        Require-Fields $dialog @('kind','title','text','button_id','required_button_ids','pid','ui_thread_id','dialog_thread_id','dialog_id','owner_hwnd','loader_loading')
        $loading = $Phase -ceq 'loader-cancel' -and $index -eq 1
        if ($dialog.kind -cne $expected[0] -or $dialog.button_id -ne $expected[1] -or $dialog.pid -ne $NativePid -or $dialog.ui_thread_id -ne $report.ui_thread_id -or $dialog.dialog_id -le 0 -or $dialog.owner_hwnd -ne $report.owner_hwnd -or $dialog.loader_loading -isnot [bool] -or $dialog.loader_loading -ne $loading) { throw 'Native dialog ownership, choice or loading boundary differs.' }
        if (($dialog.dialog_thread_id -isnot [int] -and $dialog.dialog_thread_id -isnot [long]) -or $dialog.dialog_thread_id -le 0 -or ($dialog.kind -cne 'saveas' -and $dialog.dialog_thread_id -ne $report.ui_thread_id)) { throw 'Actual native dialog thread differs from its kind-specific identity contract.' }
        if ($Phase -ceq 'loader-cancel' -and $index -ge 1) {
            Require-Fields $dialog @('loader_publisher_thread_id','loader_publisher_terminated')
            if ($dialog.loader_publisher_thread_id -ne $report.loader_gate.publisher_thread_id -or $dialog.loader_publisher_terminated -isnot [bool] -or !$dialog.loader_publisher_terminated) { throw 'Close confirmation preceded the actual replacement reader thread termination.' }
        } elseif (Has-ExactKey $dialog 'loader_publisher_thread_id') { throw 'A non-reader interaction claimed an unrelated loader publisher.' }
        if ($dialog.kind -ceq 'unsaved') {
            if ($dialog.title -cne $unsavedTitle -or $dialog.text -cne $unsavedText) { throw 'Real unsaved prompt content differs from the body-and-timing question.' }
            Assert-Config @(6,7,2) $dialog.required_button_ids ('dialog-' + $index + '-buttons') $Directory
            $answer = switch ($dialog.button_id) {2 {1}; 6 {2}; 7 {3}; default {throw 'Unexpected unsaved answer button.'}}
            $interactions.Add(@{title=$unsavedTitle; message=$unsavedText; result=$answer})
        } elseif ($dialog.kind -ceq 'saveas') {
            if ($dialog.title -cne 'Save ASS subtitles' -or $dialog.text -cne '') { throw 'The actual ASS Save As chooser differs.' }
            Assert-Config @(1,2) $dialog.required_button_ids ('dialog-' + $index + '-buttons') $Directory
        } else {
            if ($dialog.title -cne 'Close/exit save' -or $dialog.text -isnot [string] -or !$dialog.text -or $dialog.text -cne $report.save_error -or $dialog.text -cne [IO.File]::ReadAllText((Join-Path $Directory 'close-exit-save-error.txt'))) { throw 'Read-only write failure lacks its real reported native error.' }
            Assert-Config @(1) $dialog.required_button_ids ('dialog-' + $index + '-buttons') $Directory
        }
    }
    Assert-Config $interactions.ToArray() $report.interactions 'returned-unsaved-answers' $Directory
    CloseExit-ValidateBridgeArtifacts $report $Directory $ProfileDirectory $editedBody
    if ($Phase -cne 'save-failure' -and $report.save_error -cne '') { throw 'A non-failure phase reported a save error.' }
    $gate = $report.loader_gate
    Require-Fields $gate @('existing_threads','publisher_thread_id','publisher_created','publisher_post_count','reader_terminated_before_close_prompt','released_completion_rejected','identity')
    foreach ($field in @('publisher_thread_id','publisher_created','publisher_post_count')) { if ($gate[$field] -isnot [ValueType] -or $gate[$field] -is [bool]) { throw 'Loader publisher identity must retain its numeric type.' } }
    if ($gate.existing_threads -isnot [Array] -or $gate.reader_terminated_before_close_prompt -isnot [bool] -or $gate.released_completion_rejected -isnot [bool] -or $gate.identity -cne 'new retained thread object after actual Editor.OpenPath replacement dispatch; existing live objects and UI publications pass through') { throw 'Loader publication identity evidence is incomplete.' }
    if ($Phase -ceq 'loader-cancel') {
        Assert-Config $gate (Read-Json (Join-Path $Directory 'close-exit-loader-gate.json')) 'retained-loader-thread-identity' $Directory
        if ($gate.publisher_thread_id -le 0 -or $gate.publisher_thread_id -eq $report.ui_thread_id -or $gate.publisher_created -le 0 -or $gate.publisher_post_count -ne 1 -or !$gate.reader_terminated_before_close_prompt -or !$gate.released_completion_rejected) { throw 'Queued replacement lacks its unique new worker, real pre-prompt join or rejected completion receipt.' }
        $identities = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        foreach ($thread in $gate.existing_threads) {
            Require-Fields $thread @('thread_id','created')
            foreach ($field in @('thread_id','created')) { if ($thread[$field] -isnot [ValueType] -or $thread[$field] -is [bool]) { throw 'Existing thread-object identity must retain its numeric type.' } }
            if ($thread.thread_id -le 0 -or $thread.thread_id -eq $report.ui_thread_id -or $thread.created -le 0 -or !$identities.Add(([string]$thread.thread_id + ':' + [string]$thread.created)) -or ($thread.thread_id -eq $gate.publisher_thread_id -and $thread.created -eq $gate.publisher_created)) { throw 'Replacement reader publisher reuses a pre-existing retained thread object identity.' }
        }
    } elseif ($gate.existing_threads.Count -ne 0 -or $gate.publisher_thread_id -ne 0 -or $gate.publisher_created -ne 0 -or $gate.publisher_post_count -ne 0 -or $gate.reader_terminated_before_close_prompt -or $gate.released_completion_rejected -or (Test-Path -LiteralPath (Join-Path $Directory 'close-exit-loader-gate.json'))) { throw 'An unrelated phase claimed replacement-reader gate activity.' }
    $mruPath = Join-Path $Directory 'profile/user/mru.json'
    if ($Phase -ceq 'saveas-cancel') {
        if (Test-Path -LiteralPath $mruPath) { throw 'Cancelled unnamed Save As unexpectedly persisted an MRU file.' }
    } else { Assert-Sequence (Read-Json $mruPath).Subtitle @('baseline.ass') 'final accepted subtitle path MRU' }
    if (([IO.File]::GetAttributes((Join-Path $ProfileDirectory 'baseline.ass')) -band [IO.FileAttributes]::ReadOnly) -ne 0) { throw 'The owned baseline file attributes were not restored.' }
    $assFiles = @(Get-ChildItem -LiteralPath $Directory -File -Filter '*.ass' | Select-Object -ExpandProperty Name | Sort-Object)
    Assert-Sequence $assFiles @('baseline.ass','before-launch-baseline.ass','replacement.ass') 'no unexpected Save As or staging write'
}

. (Join-Path $PSScriptRoot 'gacui_close_exit_automation.ps1')

if (!$Worker) {
    $RunDirectory = Join-Path $artifacts ('run-' + [Guid]::NewGuid().ToString('N'))
    $null = [IO.Directory]::CreateDirectory($RunDirectory)
    $start = [Diagnostics.ProcessStartInfo]::new((Join-Path $PSHOME 'pwsh.exe'))
    $start.UseShellExecute = $false; $start.CreateNoWindow = $true; $start.WorkingDirectory = $repo
    $start.RedirectStandardOutput = $true; $start.RedirectStandardError = $true
    foreach ($argument in @('-NoLogo','-NoProfile','-NonInteractive','-File',$PSCommandPath,'-Executable',$exe,'-ArtifactsRoot',$artifacts,'-Port',[string]$Port,'-Worker','-RunDirectory',$RunDirectory)) { $start.ArgumentList.Add($argument) }
    $temp = Join-Path $RunDirectory 'temp'; $null = [IO.Directory]::CreateDirectory($temp)
    $start.Environment['TEMP'] = $temp; $start.Environment['TMP'] = $temp
    $process = [Diagnostics.Process]::new(); $process.StartInfo = $start
    $started = $false; $timedOut = $false; $forced = $false; $exitCode = $null; $failure = $null
    $cleanupErrors = [Collections.Generic.List[Management.Automation.ErrorRecord]]::new()
    $stagingErrors = [Collections.Generic.List[Management.Automation.ErrorRecord]]::new()
    $streams = [ordered]@{stdout=@{task=$null; captured=$false; text=$null; staging_error=$null}; stderr=@{task=$null; captured=$false; text=$null; staging_error=$null}}
    $watch = [Diagnostics.Stopwatch]::StartNew()
    Save-Json (Join-Path $RunDirectory 'plan.json') @{phases=$plan; native_process_timeout_seconds=$processSeconds; worker_timeout_seconds=$workerSeconds; supervisor_timeout_seconds=$supervisorSeconds; automatic_retry=$false; maximum_native_launches=$plan.Count}
    try {
        if (!$process.Start()) { throw 'Could not start the isolated close/exit worker.' }
        $started = $true
        $streams.stdout.task = $process.StandardOutput.ReadToEndAsync(); $streams.stderr.task = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit($supervisorSeconds * 1000)) {
            $timedOut = $true; $forced = $true; $process.Kill($true)
            if (!$process.WaitForExit(3000)) { throw 'Close/exit worker termination exceeded its deadline.' }
        }
        $exitCode = $process.ExitCode
        if ($timedOut -or $forced -or $exitCode -ne 0) { throw 'Close/exit worker failed; inspect the retained phase evidence.' }
        $result = Read-Json (Join-Path $RunDirectory 'result.json')
        Require-Fields $result @('status','normal_exit','processes','phase_ids','primary_error','final_staging_errors')
        Assert-Sequence $result.phase_ids @($plan.id) 'complete process phases'
        Assert-Sequence @($result.processes.id) @($plan.id) 'actual process order'
        if ($result.status -cne 'passed' -or $result.normal_exit -isnot [bool] -or !$result.normal_exit -or $null -ne $result.primary_error -or $result.final_staging_errors -isnot [Array] -or $result.final_staging_errors.Count -ne 0 -or $result.processes.Count -ne $plan.Count -or @($result.processes.pid | Sort-Object -Unique).Count -ne $plan.Count) { throw 'Acceptance requires six distinct normally exited GUI processes without worker or final-staging errors.' }
        foreach ($record in $result.processes) {
            Require-Fields $record @('status','pid','exit_code','normal_exit','timed_out','forced_termination','exit_confirmed','primary_error','cleanup_errors','staging_errors')
            if ($record.status -cne 'passed' -or $record.pid -isnot [ValueType] -or $record.pid -le 0 -or $record.exit_code -ne 0 -or $record.normal_exit -isnot [bool] -or !$record.normal_exit -or $record.timed_out -isnot [bool] -or $record.timed_out -or $record.forced_termination -isnot [bool] -or $record.forced_termination -or $record.exit_confirmed -isnot [bool] -or !$record.exit_confirmed -or $null -ne $record.primary_error -or $record.cleanup_errors -isnot [Array] -or $record.cleanup_errors.Count -or $record.staging_errors -isnot [Array] -or $record.staging_errors.Count) { throw 'A phase lacks a successful original-handle normal-exit receipt.' }
        }
    } catch { $failure = $_ }
    finally {
        try {
            if ($started -and !$process.WaitForExit(0)) {
                $forced = $true; $process.Kill($true)
                if (!$process.WaitForExit(3000)) { throw 'Close/exit worker cleanup termination exceeded its deadline.' }
            }
        } catch { $cleanupErrors.Add($_) }
        foreach ($name in $streams.Keys) {
            $stream = $streams[$name]
            if ($null -eq $stream.task) { continue }
            try {
                if (!$stream.task.Wait(1000)) { throw [TimeoutException]::new("Close/exit worker $name drain exceeded its one-second deadline.") }
                $stream.text = $stream.task.Result; $stream.captured = $true
            } catch { $cleanupErrors.Add($_) }
        }
        try { $process.Dispose() } catch { $cleanupErrors.Add($_) }
        foreach ($name in $streams.Keys) {
            $stream = $streams[$name]
            if (!$stream.captured) { continue }
            try { [IO.File]::WriteAllText((Join-Path $RunDirectory ($name + '.log')), $stream.text) }
            catch {
                $stagingErrors.Add($_); $stream.staging_error = Error-Evidence $_
                [Console]::Error.WriteLine("Unstaged worker $name follows:")
                [Console]::Error.WriteLine($stream.text)
            }
        }
        $supervisorResult = @{status=$(if ($null -eq $failure -and !$cleanupErrors.Count -and !$stagingErrors.Count) {'passed'} else {'failed'}); worker_exit_code=$exitCode; timed_out=$timedOut; forced_termination=$forced; timeout_seconds=$supervisorSeconds; worker_timeout_seconds=$workerSeconds; native_process_timeout_seconds=$processSeconds; elapsed_ms=$watch.Elapsed.TotalMilliseconds; desktop_mode='inactive-private'; isolated_inactive_desktop=$true; global_input=$false; real_clipboard=$false; output_drain_timeout_ms=1000; output_streams=@(foreach ($name in $streams.Keys) {@{name=$name; captured=$streams[$name].captured; staging_error=$streams[$name].staging_error}}); primary_error=(Error-Evidence $failure); cleanup_errors=@($cleanupErrors | ForEach-Object {Error-Evidence $_}); staging_errors=@($stagingErrors | ForEach-Object {Error-Evidence $_})}
        try { Save-Json (Join-Path $RunDirectory 'supervisor.json') $supervisorResult }
        catch { $stagingErrors.Add($_); $supervisorResult.status = 'failed'; $supervisorResult.staging_errors = @($stagingErrors | ForEach-Object {Error-Evidence $_}) }
        if ($stagingErrors.Count) {
            [Console]::Error.WriteLine((ConvertTo-Json -InputObject $supervisorResult -Depth 100))
        }
    }
    Write-Output ('Close/exit automation artifacts: ' + [IO.Path]::GetRelativePath($repo, $RunDirectory))
    if ($failure) { throw $failure }
    if ($cleanupErrors.Count) { throw $cleanupErrors[0] }
    if ($stagingErrors.Count) { throw $stagingErrors[0] }
    return
}

$output = [IO.Path]::GetFullPath($RunDirectory, $repo)
if (!$output.StartsWith($artifacts.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Worker outputs must stay inside the requested artifacts directory.' }
$watch = [Diagnostics.Stopwatch]::StartNew()
. (Join-Path $PSScriptRoot 'gacui_close_exit_native.ps1')
Initialize-CloseExitNative
$build = [IO.DirectoryInfo]::new([IO.Path]::GetDirectoryName($exe))
$platformPath = $null
for ($level = 0; $level -lt 8 -and $build; ++$level) {
    $candidate = Join-Path $build.FullName 'src/libresrc/default_config_platform.json'
    if ((Test-Path -LiteralPath (Join-Path $build.FullName 'CMakeCache.txt')) -and (Test-Path -LiteralPath $candidate)) { $platformPath = $candidate; break }
    $build = $build.Parent
}
if (!$platformPath) { throw 'The executable requires its CMake-generated platform default source.' }
$defaults = Read-Json (Join-Path $repo 'src/libresrc/default_config.json')
Merge-Config $defaults (Read-Json $platformPath)
Format-DefaultSeedColors $defaults
$versionSource = 'build/git_version.h'
$revision = [regex]::Matches([IO.File]::ReadAllText((Join-Path $repo $versionSource)), '(?m)^#define BUILD_GIT_VERSION_NUMBER ([0-9]+)\s*$')
if ($revision.Count -ne 1) { throw 'The fixture requires one generated compiled version-number definition.' }
$defaults.Version.'Last Version' = [long]::Parse($revision[0].Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture)
$defaults.App.'GacUI Grid Colors Initialized' = $true
$defaults.App.Language = 'en_US'
$completedHotkeyMigrations = @('cj','7035','7070','edit/line/duplicate/shift_back','grid/selection/history','lua/code-edit-box/open-workspace','visual_tool_nudge','visual_tool_nudge_alt_large','visual_tool_shear','duplicate -> split')
$defaults.App.'Hotkey Migrations' = @($completedHotkeyMigrations | ForEach-Object { @{string=$_} })
$hotkeySource = 'src/libresrc/default_hotkey.json'
$hotkeySeed = Read-Json (Join-Path $repo $hotkeySource)
Require-Fields $hotkeySeed @('Default','Video')
foreach ($pair in @(@('edit/line/duplicate/shift','edit/line/split/before'),@('edit/line/duplicate/shift_back','edit/line/split/after'))) {
    Require-Fields $hotkeySeed.Default @($pair[0])
    if (Has-ExactKey $hotkeySeed.Default $pair[1]) { throw 'The shipped split binding changed; re-audit the independent current-profile seed.' }
    $hotkeySeed.Default[$pair[1]] = $hotkeySeed.Default[$pair[0]]
    $hotkeySeed.Default.Remove($pair[0])
}
if ((Has-ExactKey $hotkeySeed.Video 'time/align') -or (Has-ExactKey $hotkeySeed 'GacUI')) { throw 'The shipped host bindings changed; re-audit the independent current-profile seed.' }
$hotkeySeed.Video['time/align'] = @('KP_TAB')
$hotkeySeed.GacUI = [ordered]@{'edit/redo'=@('Ctrl-Shift-Z'); 'gacui/edit/apply'=@('Ctrl-Enter')}
$hotkeySeedAdjustments = @(
    @{context='Default'; from='edit/line/duplicate/shift'; command='edit/line/split/before'; source='src/hotkey_config.cpp:237-245'},
    @{context='Default'; from='edit/line/duplicate/shift_back'; command='edit/line/split/after'; source='src/hotkey_config.cpp:237-245'},
    @{context='Video'; command='time/align'; keys=@('KP_TAB'); source='src/hotkey_config.cpp:15-17'},
    @{context='GacUI'; command='gacui/edit/apply'; keys=@('Ctrl-Enter'); source='src/ui/gacui/keyboard_shortcuts.cpp:118-134'},
    @{context='GacUI'; command='edit/redo'; keys=@('Ctrl-Shift-Z'); source='src/ui/gacui/keyboard_shortcuts.cpp:118-134'}
)
$defaults.Subtitle.Highlight.Syntax = $true
$defaults.Audio.Lead.IN = 137
$defaults.Colour.'Visual Tools'.'Shaded Area Alpha' = 0.375
$defaults.Player.Audio.OSS.Device = 'close-exit-sentinel'
$defaults.Subtitle.'Edit Box'.'Font Size' = 13
$defaults.Subtitle.'Character Counter'.'Ignore Whitespace' = $false
foreach ($key in $customColors.Keys) { Set-Option $defaults $key $customColors[$key] }
$baselineSource = 'tests/smoke/fixtures/gacui/preferences.ass.in'
$baselineText = [IO.File]::ReadAllText((Join-Path $repo $baselineSource))
$baselineText = $baselineText.Replace('ScriptType: v4.00+', "ScriptType: v4.00+`nTitle: Close exit preservation sentinel`nOriginal Script: Unicode 😀, punctuation & metadata`nOriginal Translation: Independent saved ASS oracle`nWrapStyle: 2`nScaledBorderAndShadow: yes`nClose Exit Sentinel: Preserve every non-UI Script Info field")
$baselineText = $baselineText.Replace('[Events]', "Style: CloseExitSentinel,Arial,27.5,&H11335577,&H2299BBDD,&H33446688,&H44557799,-1,-1,0,-1,97.5,103.25,1.75,12.5,1,2.5,1.25,7,13,24,35,1`n[Graphics]`nfilename: close-exit-sentinel.bin`n!!!!`n[Events]")
$baselineText = $baselineText.Replace('0:00:09.00,Default,Other', '0:00:09.00,CloseExitSentinel,Other')
$seedDirectory = Join-Path $output 'seed'; $null = [IO.Directory]::CreateDirectory($seedDirectory)
[IO.File]::WriteAllText((Join-Path $seedDirectory 'baseline.ass'), $baselineText, [Text.UTF8Encoding]::new($false))
$replacementText = $baselineText.Replace('{\i1}A b, 😀—z!', 'Loader replacement must not be adopted').Replace('Preserve comment, punctuation & tags', 'Replacement comment sentinel').Replace('Second line\Nwith words and punctuation.', 'Replacement final sentinel')
[IO.File]::WriteAllText((Join-Path $seedDirectory 'replacement.ass'), $replacementText, [Text.UTF8Encoding]::new($false))
Save-Json (Join-Path $seedDirectory 'config.json') $defaults
Save-Json (Join-Path $seedDirectory 'hotkey.json') $hotkeySeed
$expectedEvents = Read-AssEvents (Join-Path $seedDirectory 'baseline.ass')
$savedEvents = ConvertFrom-Json -InputObject (ConvertTo-Json -InputObject $expectedEvents -Depth 100) -AsHashtable -Depth 100
$savedEvents[0].start = '0:00:01.23'; $savedEvents[0].end = '0:00:05.68'; $savedEvents[0].text = $editedBody
Save-Json (Join-Path $seedDirectory 'saved-events-oracle.json') $savedEvents
$savedStructure = Read-AssStructure (Join-Path $seedDirectory 'baseline.ass')
$savedStructure.section_order = @('Script Info','Aegisub Project Garbage','V4+ Styles','Graphics','Events')
$savedStructure.sections.Add('Aegisub Project Garbage', [string[]]@())
Save-Json (Join-Path $seedDirectory 'saved-structure-oracle.json') $savedStructure
$profiles = @{}; $profileConfigs = @{}
foreach ($name in @($plan.profile | Sort-Object -Unique)) {
    $directory = Join-Path $output ('profiles/' + $name)
    foreach ($leaf in @('profile/user','profile/local')) { $null = [IO.Directory]::CreateDirectory((Join-Path $directory $leaf)) }
    $config = ConvertFrom-Json -InputObject (ConvertTo-Json -InputObject $defaults -Depth 100) -AsHashtable -Depth 100
    if ($name -ceq 'loader-cancel') { $config.App.Auto.'Reload External Changes' = $false; $config.App.Auto.Save = $false }
    Save-Json (Join-Path $directory 'profile/user/config.json') $config
    Save-Json (Join-Path $seedDirectory ($name + '-config.json')) $config
    Copy-Item -LiteralPath (Join-Path $seedDirectory 'hotkey.json') -Destination (Join-Path $directory 'profile/user/hotkey.json')
    foreach ($namePart in @('baseline.ass','replacement.ass')) { Copy-Item -LiteralPath (Join-Path $seedDirectory $namePart) -Destination (Join-Path $directory $namePart) }
    $profiles[$name] = $directory
    $profileConfigs[$name] = $config
}
Save-Json (Join-Path $output 'default-oracle.json') @{shared_source='src/libresrc/default_config.json'; platform_source=[IO.Path]::GetRelativePath($repo,$platformPath); version_source=$versionSource; compiled_revision=$defaults.Version.'Last Version'; custom_rgb=$customColors; config_changes_allowed=@(); hotkey_seed_kind='independent current profile'; hotkey_seed_source=$hotkeySource; hotkey_seed_adjustments=$hotkeySeedAdjustments; completed_hotkey_migrations=$completedHotkeyMigrations; hotkey_migrations_source='src/hotkey_config.cpp:180-255'; loader_cancel_initial_override=@{'App/Auto/Reload External Changes'=$false; 'App/Auto/Save'=$false}; baseline_source=$baselineSource; ass_seed_extensions=@('six non-UI Script Info sentinels','complete second style referenced by third event','valid three-byte Graphics attachment'); saved_ass_structure_oracle='seed/saved-structure-oracle.json'; saved_ass_writer_changes=@('exactly zero Script Info comments','empty Aegisub Project Garbage section','line-ending and empty-line formatting','style number canonicalization'); body_edit=$editedBody; draft_start_ms=1234; draft_end_ms=5678; persisted_start_ms=1230; persisted_end_ms=5680; process5_reuses_profile_and_saved_file=$true}
$processes = [Collections.Generic.List[object]]::new()
$status = 'failed'; $failure = $null; $finalStagingFailure = $null; $session = $null
try {
    foreach ($phase in $plan) {
        if ($watch.Elapsed.TotalSeconds -ge $workerSeconds) { throw 'Close/exit workflow exceeded its non-resetting whole-run deadline.' }
        $directory = $profiles[$phase.profile]
        $expectedConfig = $profileConfigs[$phase.profile]
        $phaseOutput = Join-Path $output ('phases/' + $phase.id)
        $null = [IO.Directory]::CreateDirectory($phaseOutput)
        [IO.File]::WriteAllText((Join-Path $directory 'close-exit-phase.txt'), $phase.id)
        Assert-Config $expectedConfig (Read-Json (Join-Path $directory 'profile/user/config.json')) 'before-launch-config' $phaseOutput
        Assert-Bytes (Join-Path $seedDirectory 'hotkey.json') (Join-Path $directory 'profile/user/hotkey.json') 'before-launch hotkeys'
        Copy-Item -LiteralPath (Join-Path $directory 'profile/user/config.json') -Destination (Join-Path $phaseOutput 'before-launch-config.json')
        Copy-Item -LiteralPath (Join-Path $directory 'baseline.ass') -Destination (Join-Path $phaseOutput 'before-launch-baseline.ass')
        $record = [ordered]@{id=$phase.id; profile=$phase.profile; status='failed'; pid=$null; process_created=$false; process_state='not-created'; start_completed=$false; session_closed=$null; owner_retained=$false; cleanup_deadline_tick_ms=$null; termination_requested=$false; exit_code=$null; normal_exit=$false; timed_out=$false; elapsed_ms=$null; exit_confirmed=$false; forced_termination=$false; primary_error=$null; cleanup_errors=@(); staging_errors=@()}
        $processes.Add($record)
        $session = $null; $nativeWatch = [Diagnostics.Stopwatch]::StartNew()
        $phaseFailure = $null
        $cleanupErrors = [Collections.Generic.List[Management.Automation.ErrorRecord]]::new()
        $stagingErrors = [Collections.Generic.List[Management.Automation.ErrorRecord]]::new()
        try {
            $diagnostics = Join-Path $directory 'diagnostics'
            if (Test-Path -LiteralPath $diagnostics) { throw 'A new phase must not reuse earlier live bridge diagnostics.' }
            $null = [IO.Directory]::CreateDirectory($diagnostics)
            [IO.File]::WriteAllText((Join-Path $diagnostics 'transport.txt'), ('http ' + $Port), [Text.UTF8Encoding]::new($false))
            $nativeDeadline = [Environment]::TickCount64 + 60000 - [long]$nativeWatch.Elapsed.TotalMilliseconds
            $session = [CloseExitNative+InactiveDesktopSession]::new($exe, [string[]]@(), $directory, $nativeDeadline)
            $session.Start()
            $record.pid = $session.ProcessId
            Save-Json (Join-Path $diagnostics 'desktop-session.json') @{mode='inactive-private'; desktop_name=$session.DesktopName; owned_desktop_handle=$session.OwnedDesktopHandle.ToInt64(); native_worker_thread_id=$session.NativeWorkerThreadId; native_worker_desktop_name=$session.NativeWorkerDesktopName; inactive=$session.DesktopIsInactive; deadline_tick_ms=$session.DeadlineTickMs; pid=$record.pid; global_input=$false; real_clipboard=$false}
            Invoke-CloseExitAutomation $session $phase.id $directory $Port $nativeWatch $watch $editedBody $cleanupErrors $stagingErrors
            $remaining = [int][Math]::Floor([Math]::Min($processSeconds * 1000 - $nativeWatch.Elapsed.TotalMilliseconds, $workerSeconds * 1000 - $watch.Elapsed.TotalMilliseconds))
            if ($remaining -le 0) { throw [TimeoutException]::new('Native close/exit process exceeded its predeclared deadline.') }
            $record.exit_code = $session.WaitForExit($remaining)
            $record.exit_confirmed = $true
            $nativeReport = Join-Path $directory 'close-exit-result.json'
            if (Test-Path -LiteralPath $nativeReport) {
                $nativeResult = Read-Json $nativeReport
                if ($nativeResult.status -ceq 'failed') { throw ('Close/exit producer failed: ' + $nativeResult.detail) }
            }
            if ($record.exit_code -ne 0) { throw 'Close/exit native process did not exit successfully.' }
            $receipt = [IO.File]::ReadAllText((Join-Path $directory 'fixture-result.txt'))
            Assert-Sequence @($receipt.TrimEnd("`r","`n") -split '\r?\n') @('STATUS passed','normal_exit=true') 'native normal-exit receipt'
            $record.normal_exit = $true
        } catch {
            $phaseFailure = $_
            for ($exception = $_.Exception; $exception; $exception = $exception.InnerException) {
                if ($exception -is [TimeoutException]) { $record.timed_out = $true }
            }
        } finally {
            $cleanupDeadline = [Environment]::TickCount64 + 5000
            $record.cleanup_deadline_tick_ms = $cleanupDeadline
            if ($session) {
                $record.pid = $session.ProcessId
                $record.process_created = $session.ProcessCreated
                $record.start_completed = $session.StartCompleted
                if ($record.process_created -and !$record.exit_confirmed) {
                    try {
                        $record.exit_code = $session.WaitForExit(0)
                        $record.exit_confirmed = $true
                    } catch {
                        if ($_.Exception.InnerException -isnot [TimeoutException] -and $_.Exception -isnot [TimeoutException]) { $cleanupErrors.Add($_) }
                    }
                }
                if ($record.process_created -and !$record.exit_confirmed) {
                    try { $record.forced_termination = $true; $session.Terminate($cleanupDeadline) } catch { $cleanupErrors.Add($_) }
                    try { $record.exit_code = $session.WaitForExitUntil($cleanupDeadline); $record.exit_confirmed = $true } catch { $cleanupErrors.Add($_) }
                }
                try { $session.Close($cleanupDeadline) } catch { $cleanupErrors.Add($_) }
                $record.termination_requested = $session.TerminationRequested
                $record.session_closed = $session.Closed
                if (!$record.session_closed) {
                    $ownerFailure = if ($phaseFailure) { $phaseFailure } else { $cleanupErrors[0] }
                    $ownerFailure.Exception.Data['CloseExitSessionOwner'] = $session
                    $record.owner_retained = $true
                }
                try { Save-Json (Join-Path $diagnostics 'native-worker-evidence.json') @{desktop_name=$session.DesktopName; native_worker_thread_id=$(if ($session.NativeWorkerThreadId) {$session.NativeWorkerThreadId} else {$null}); native_worker_desktop_name=$session.NativeWorkerDesktopName; inactive=$(if ($null -ne $session.NativeWorkerDesktopName) {$session.DesktopIsInactive} else {$null}); native_worker_exit_confirmed=$session.NativeWorkerExitConfirmed; native_worker_alive=$session.NativeWorkerAlive; native_worker_failure=$session.NativeWorkerFailure; native_late_errors=$session.NativeLateErrors; first_window_observation=$session.FirstWindowObservation; uia_observation=$session.LastUiaObservation; session_closed=$record.session_closed; owner_retained=$record.owner_retained} } catch { $stagingErrors.Add($_) }
            }
            $record.process_state = if (!$record.process_created) { 'not-created' } elseif ($record.exit_confirmed) { 'created-exit-confirmed' } else { 'created-exit-unconfirmed' }
            $record.elapsed_ms = $nativeWatch.Elapsed.TotalMilliseconds
            $record.primary_error = Error-Evidence $phaseFailure
            $record.cleanup_errors = @($cleanupErrors | ForEach-Object {Error-Evidence $_})
            try { Save-Json (Join-Path $phaseOutput 'actual-exit.json') $record } catch { $stagingErrors.Add($_) }
            if ($record.exit_confirmed) {
                try {
                    foreach ($file in @(Get-ChildItem -LiteralPath $directory -File)) {
                        try {
                            if ($file.Name -in @('baseline.ass','replacement.ass','close-exit-phase.txt')) {
                                Copy-Item -LiteralPath $file.FullName -Destination (Join-Path $phaseOutput $file.Name)
                            } else { Move-Item -LiteralPath $file.FullName -Destination (Join-Path $phaseOutput $file.Name) }
                        } catch { $stagingErrors.Add($_) }
                    }
                    Copy-Item -LiteralPath (Join-Path $directory 'profile') -Destination (Join-Path $phaseOutput 'profile') -Recurse
                } catch { $stagingErrors.Add($_) }
                try {
                    $diagnosticsSource = [IO.Path]::GetFullPath((Join-Path $directory 'diagnostics'))
                    $diagnosticsTarget = [IO.Path]::GetFullPath((Join-Path $phaseOutput 'diagnostics'))
                    if (![StringComparer]::OrdinalIgnoreCase.Equals([IO.Path]::GetDirectoryName($diagnosticsSource), [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($directory))) -or ![StringComparer]::OrdinalIgnoreCase.Equals([IO.Path]::GetDirectoryName($diagnosticsTarget), [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($phaseOutput)))) { throw 'Diagnostics archive paths escaped their exact phase roots.' }
                    if (Test-Path -LiteralPath $diagnosticsTarget) { throw 'The phase diagnostics archive must not merge with earlier evidence.' }
                    Move-Item -LiteralPath $diagnosticsSource -Destination $diagnosticsTarget
                } catch { $stagingErrors.Add($_) }
            }
            $record.staging_errors = @($stagingErrors | ForEach-Object {Error-Evidence $_})
            try { Save-Json (Join-Path $phaseOutput 'actual-exit.json') $record } catch { $stagingErrors.Add($_) }
            $record.staging_errors = @($stagingErrors | ForEach-Object {Error-Evidence $_})
        }
        if ($phaseFailure) { throw $phaseFailure }
        if ($cleanupErrors.Count) { throw $cleanupErrors[0] }
        if ($stagingErrors.Count) { throw $stagingErrors[0] }
        Assert-Config $expectedConfig (Read-Json (Join-Path $phaseOutput 'profile/user/config.json')) 'after-exit-config' $phaseOutput
        Assert-Bytes (Join-Path $seedDirectory 'hotkey.json') (Join-Path $phaseOutput 'profile/user/hotkey.json') 'after-exit hotkeys'
        Assert-Bytes (Join-Path $seedDirectory 'replacement.ass') (Join-Path $phaseOutput 'replacement.ass') 'replacement fixture'
        if ($phase.id -in @('command-save','clean-restart')) {
            Assert-Config $savedEvents (Read-AssEvents (Join-Path $phaseOutput 'baseline.ass')) 'saved-ass-events' $phaseOutput
            Assert-Config $savedStructure (Read-AssStructure (Join-Path $phaseOutput 'baseline.ass') -Saved) 'saved-ass-complete-structure' $phaseOutput
        } else { Assert-Bytes (Join-Path $seedDirectory 'baseline.ass') (Join-Path $phaseOutput 'baseline.ass') 'discarded or failed-save ASS' }
        Validate-Phase $phase.id $phaseOutput $record.pid $directory $expectedConfig
        $record.status = 'passed'
        Save-Json (Join-Path $phaseOutput 'actual-exit.json') $record
    }
    if ($watch.Elapsed.TotalSeconds -gt $workerSeconds) { throw 'Close/exit workflow exceeded its whole-run deadline.' }
    $status = 'passed'
} catch {
    $failure = $_
    if ($session -and !$session.Closed) { $failure.Exception.Data['CloseExitSessionOwner'] = $session }
    if ($processes.Count -gt 0 -and $processes[-1].status -cne 'passed' -and $null -eq $processes[-1].primary_error -and !$processes[-1].cleanup_errors.Count -and !$processes[-1].staging_errors.Count) {
        $processes[-1].primary_error = Error-Evidence $_
        try { Save-Json (Join-Path $output ('phases/' + $processes[-1].id + '/actual-exit.json')) $processes[-1] }
        catch { $processes[-1].staging_errors += @(Error-Evidence $_) }
    }
} finally {
    $result = @{status=$status; normal_exit=($status -ceq 'passed'); elapsed_ms=$watch.Elapsed.TotalMilliseconds; total_timeout_seconds=$workerSeconds; native_process_timeout_seconds=$processSeconds; phase_ids=@($processes.id); processes=$processes.ToArray(); primary_error=(Error-Evidence $failure); final_staging_errors=@()}
    try { Save-Json (Join-Path $output 'result.json') $result }
    catch {
        $finalStagingFailure = $_
        $result.status = 'failed'; $result.normal_exit = $false
        $result.final_staging_errors = @(Error-Evidence $finalStagingFailure)
        [Console]::Error.WriteLine((ConvertTo-Json -InputObject $result -Depth 100))
    }
}
if ($failure) { throw $failure }
if ($finalStagingFailure) { throw $finalStagingFailure }
