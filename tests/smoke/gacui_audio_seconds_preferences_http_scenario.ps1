if ($AudioSeconds) {
    # Reuse real stereo PCM and the representative ASS, not an artificial
    # provider, duration override, renderer or timing-controller substitute.
    $generator=Get-Content -LiteralPath 'tests/smoke/gacui_audio_parameters_preferences_http_scenario.ps1' -Raw
    $generator=$generator.Substring(0,$generator.IndexOf('function AudioParameters-Case')).Replace('if ($AudioParameters)', 'if ($AudioSeconds)')
    # The core-only build has the real RIFF integer-PCM provider but may have
    # no FFmpegSource decoder for the shared fixture's float/extensible WAV.
    # Keep both channels, waveform, rate and sixty-second duration unchanged.
    if(!$generator.Contains("'-c:a','pcm_f32le','stereo.wav'")) {throw 'Representative stereo fixture codec declaration is missing or ambiguous.'}
    $generator=$generator.Replace("'-c:a','pcm_f32le','stereo.wav'", "'-c:a','pcm_s16le','stereo.wav'")
    Invoke-Expression $generator
    $script:audioSecondsEvents=@($script:audioParametersEvents)
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    $config.Subtitle['Edit Box']['Command Buttons'].Enabled=$false
    $config.Audio.Display.Draw.Seconds=$true
    if(!$config.ContainsKey('Colour')) {$config.Colour=@{}}
    if(!$config.Colour.ContainsKey('Audio Display')) {$config.Colour['Audio Display']=@{}}
    $config.Colour['Audio Display']['Seconds Line']='rgb(0,100,255)'
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
function AudioSeconds-Case([string]$Id,$State,$Data=$null) {
    if($Id -cnotmatch '^AudioSeconds[A-Za-z0-9]+$' -or $Id -cin $script:audioSecondsCases) {throw 'Seconds case IDs must be unique and report safe.'}
    $script:audioSecondsCases += $Id
    $State | ConvertTo-Json -Depth 50 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    if($null -ne $Data) {$Data | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'Data.json')) -Encoding utf8NoBOM}
    $result.assertions += $Id
}
function AudioSeconds-Page([string]$Page='audio') {
    $s=Wait-State {param($s) $s.geometry_ready}
    if(!$s.open) {$null=Open-Preferences}
    Click ('page:'+$Page)
    return Wait-State {param($s) $s.open -and $s.layout_ready}
}
function AudioSeconds-Control($s,[string]$Key) {
    $fields=@($s.previews | Where-Object key -ceq $Key)
    if($fields.Count -ne 1 -or !$fields[0].enabled -or !$fields[0].input_capable) {throw ('Exactly one active existing seconds control is required: '+$Key)}
    return $fields[0]
}
function AudioSeconds-Toggle([bool]$Enabled) {
    $s=AudioSeconds-Page;$field=AudioSeconds-Control $s 'Audio/Display/Draw/Seconds'
    if(($field.value -ceq 'true') -ne $Enabled) {Click $field.name}
    return Wait-State {param($s) ((AudioSeconds-Control $s 'Audio/Display/Draw/Seconds').value -ceq 'true') -eq $Enabled}
}
function AudioSeconds-Color([int[]]$Rgb,[switch]$Cancel) {
    $s=AudioSeconds-Page 'colors';$field=AudioSeconds-Control $s 'Colour/Audio Display/Seconds Line'
    # AudioColors-Picker discovers the actual native Select Color form,
    # edits all three native RGB textboxes and presses its real OK/Cancel.
    $null=AudioColors-Picker $field.name $Rgb -Cancel:$Cancel
    return Wait-State {param($s) $s.open -and $s.layout_ready}
}
function AudioSeconds-Values($s,[bool]$Enabled,[int[]]$Rgb,[switch]$Disk) {
    if($s.options.audio_seconds -ne $Enabled -or ($s.options.audio_seconds_color -join ',') -cne ($Rgb -join ',')) {throw 'Active seconds flag or RGB differs from independent literals.'}
    if($Disk) {
        $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
        if($config.Audio.Display.Draw.Seconds -ne $Enabled) {throw 'Persisted seconds flag differs from the independent literal.'}
        $color=[string]$config.Colour.'Audio Display'.'Seconds Line'
        if($color -cnotmatch '^rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)$' -or (@([int]$Matches[1],[int]$Matches[2],[int]$Matches[3]) -join ',') -cne ($Rgb -join ',')) {throw 'Persisted seconds color differs from independent RGB channel literals.'}
    }
}
function AudioSeconds-Scope([string]$Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    $null=$config.Audio.Display.Draw.Remove('Seconds');$null=$config.Colour.'Audio Display'.Remove('Seconds Line')
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function AudioSeconds-Preserved($s,[string]$Owner,$Playback,[switch]$Playing) {
    # Keep the full existing owner oracle: no document/caret/history/selection,
    # hotkey, provider, factory, viewport or timing-range fields are omitted.
    AudioOverlay-Unchanged $s $Owner
    $expected=$Playback | ConvertTo-Json -Depth 20 -Compress | ConvertFrom-Json -AsHashtable
    $actual=$s.audio_playback | ConvertTo-Json -Depth 20 -Compress | ConvertFrom-Json -AsHashtable
    if($Playing) {
        if(!$actual.playing -or $actual.id -ne $expected.id -or $actual.current -le $expected.current -or $actual.current -gt $actual.end) {throw 'Real playing Apply stopped/restarted/seeks backward or failed to progress on the same playback identity.'}
        # Current sample is the only deliberately evolving field. Assert its
        # forward progress above, then preserve every other playback field.
        $actual.current=$expected.current
    }
    if(($actual | ConvertTo-Json -Depth 20 -Compress) -cne ($expected | ConvertTo-Json -Depth 20 -Compress)) {throw 'Seconds preferences changed the full stationary/playing audio playback snapshot beyond allowed forward progress.'}
}
function AudioSeconds-ViewPreserved($s,[string]$Owner,$Playback,[int]$TextColumnGrowth=0) {
    $expected=$Owner | ConvertFrom-Json -AsHashtable
    $expected.viewport=@($s.audio_display.start,$s.audio_display.end,$s.audio_display.zoom)
    if($TextColumnGrowth) {
        $document=$expected.document | ConvertFrom-Json -AsHashtable
        $snapshot=$document.owner | ConvertFrom-Json -AsHashtable
        $snapshot.columns[-1]+=$TextColumnGrowth
        $document.owner=$snapshot | ConvertTo-Json -Depth 30 -Compress
        $expected.document=$document | ConvertTo-Json -Depth 40 -Compress
    }
    AudioSeconds-Preserved $s ($expected | ConvertTo-Json -Depth 40 -Compress) $Playback
    return AudioOverlay-Owner $s
}
function AudioSeconds-PreparePicker([int[]]$Rgb,[string]$Owner,$Playback,[switch]$Playing) {
    $before=Wait-State {param($s) !$s.open}
    $enabled=[bool]$before.options.audio_seconds;$active=@($before.options.audio_seconds_color)
    if(($active -join ',') -cne ($Rgb -join ',')) {
        $null=AudioSeconds-Color $Rgb;Click 'cancel';$null=Wait-State {param($s) !$s.open}
    }
    # Accepting a native picker intentionally updates its own recent-color
    # state even when Preferences is cancelled. Persist that real preparation
    # explicitly, then reuse the same RGB so the transaction's strict two-key
    # scope includes every Tool option without blanket exclusions.
    $s=Wait-State {param($s) !$s.open};$fences=$s.default_config_fences
    Click 'defaultConfigFence';$s=Wait-State {param($s) $s.default_config_fences -eq ($fences+1)}
    AudioSeconds-Values $s $enabled $active -Disk;AudioSeconds-Preserved $s $Owner $Playback -Playing:$Playing
    return $s
}
function AudioSeconds-Apply([bool]$Enabled,[int[]]$Rgb,[string]$Owner,$Playback,[switch]$Playing) {
    $null=AudioSeconds-PreparePicker $Rgb $Owner $Playback -Playing:$Playing
    $before=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioSeconds-Toggle $Enabled
    $s=Wait-State {param($s) $s.open}
    if(($s.options.audio_seconds_color -join ',') -cne ($Rgb -join ',')) {$null=AudioSeconds-Color $Rgb}
    Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.audio_seconds -eq $Enabled -and ($s.options.audio_seconds_color -join ',') -ceq ($Rgb -join ',')}
    AudioSeconds-Values $s $Enabled $Rgb -Disk;AudioSeconds-Preserved $s $Owner $Playback -Playing:$Playing
    if((AudioSeconds-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)) -cne (AudioSeconds-Scope $before)) {throw 'Seconds Apply changed outside exactly its two existing option keys.'}
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    AudioSeconds-Preserved $s $Owner $Playback -Playing:$Playing
    return $s
}
function AudioSeconds-Columns([int64]$Start,[int64]$End,[int]$Width) {
    $columns=[Collections.Generic.SortedSet[int]]::new()
    # This independent oracle enumerates actual visible seconds. The production
    # helper uses bounded projection and must never supply this expected list.
    for($ms=[int64]([Math]::Ceiling($Start/1000.0)*1000);$ms -lt $End;$ms+=1000) {$null=$columns.Add([int][Math]::Floor(($ms-$Start)*[double]$Width/($End-$Start)))}
    return @($columns)
}
function AudioSeconds-ObservedFlag($Object,[string]$Name,[string]$Label) {
    if($null -eq $Object -or $null -eq $Object.PSObject.Properties[$Name] -or $Object.$Name -isnot [bool]) {throw ('Actual fixture boolean is missing or unknown: '+$Label+'.'+$Name)}
    return $Object.$Name
}
function AudioSeconds-ObservedBounds($Bounds,[string]$Label) {
    if($null -eq $Bounds) {throw ('Actual fixture bounds are missing: '+$Label)}
    foreach($edge in @('x1','y1','x2','y2')) {
        $property=$Bounds.PSObject.Properties[$edge]
        if($null -eq $property -or $null -eq $property.Value -or $property.Value -isnot [ValueType] -or $property.Value -is [bool] -or ![double]::IsFinite([double]$property.Value)) {throw ('Actual fixture coordinate is missing or unknown: '+$Label+'.'+$edge)}
    }
    if($Bounds.x2 -le $Bounds.x1 -or $Bounds.y2 -le $Bounds.y1) {throw ('Visible fixture bounds have no usable extent: '+$Label)}
    return $Bounds
}
function AudioSeconds-SameBounds($First,$Second) {
    return $First.x1 -eq $Second.x1 -and $First.y1 -eq $Second.y1 -and $First.x2 -eq $Second.x2 -and $First.y2 -eq $Second.y2
}
function AudioSeconds-Overlaps($First,$Second) {
    return $First.x1 -lt $Second.x2 -and $Second.x1 -lt $First.x2 -and $First.y1 -lt $Second.y2 -and $Second.y1 -lt $First.y2
}
function AudioSeconds-ViewportClick([string]$Requested) {
    $names=@('audioSecondsOffset','audioSecondsEndpoints','audioSecondsShort','audioSecondsEmpty')
    if($Requested -cnotin $names) {throw 'Seconds native viewport input requested an unknown fixture control.'}
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    $tree=(Request 'Controls') | ConvertFrom-Json
    if($tree.WindowManagement -cne 'MultiWindow') {throw 'Seconds fixture geometry requires the actual native multi-window tree.'}
    $target=$s.targets.$Requested
    if($null -eq $target -or !$target.window_title) {throw 'Seconds click target is missing its actual owner identity.'}
    $windows=@(@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups) | Where-Object {$null -ne $_ -and $_.title -ceq $target.window_title})
    if($windows.Count -ne 1 -or !$windows[0].windowId -or !$windows[0].composition) {throw 'Seconds fixture owner does not uniquely match an actual native window.'}
    $window=$windows[0]
    $evidence=[ordered]@{requested=$Requested;phase='observed';owner_window_id=$window.windowId;owner_title=$window.title;native_owner_bounds=$window.bounds;fixture_client=$s.fixture_client;fixture_controls=$s.fixture_controls;seconds_targets=[ordered]@{};native_button=$null}
    foreach($name in $names) {$evidence.seconds_targets[$name]=$s.targets.$name}
    $file=Join-Path $outputPath ('AudioSecondsFixtureGeometry'+$script:requestNumber+'.json')
    $evidence | ConvertTo-Json -Depth 25 | Set-Content $file -Encoding utf8NoBOM
    if(!(AudioSeconds-ObservedFlag $s.fixture_client 'visible' 'fixture_client')) {throw 'Actual seconds fixture client is not visible.'}
    $fixtureClient=AudioSeconds-ObservedBounds $s.fixture_client.bounds 'fixture_client.bounds'
    $nativeClient=AudioSeconds-ObservedBounds $window.bounds 'native_owner.bounds'
    if(!(Contains-Bounds $nativeClient $fixtureClient)) {throw 'Actual fixture client escaped its matched native owner.'}
    if($null -eq $s.fixture_controls) {throw 'Actual fixture control availability observations are missing.'}
    $visiblePeers=[ordered]@{}
    foreach($property in $s.fixture_controls.PSObject.Properties) {
        $control=$property.Value;$label='fixture_controls.'+$property.Name
        $sameLayer=AudioSeconds-ObservedFlag $control 'same_layer' $label
        $visible=AudioSeconds-ObservedFlag $control.geometry 'visible' ($label+'.geometry')
        $null=AudioSeconds-ObservedFlag $control 'enabled' $label
        $null=AudioSeconds-ObservedFlag $control 'visually_enabled' $label
        if($sameLayer -and $visible) {$visiblePeers[$property.Name]=AudioSeconds-ObservedBounds $control.geometry.bounds ($label+'.geometry.bounds')}
    }
    foreach($name in $names) {
        $control=$s.fixture_controls.$name;$label='fixture_controls.'+$name
        if(!(AudioSeconds-ObservedFlag $control 'same_layer' $label) -or !(AudioSeconds-ObservedFlag $control.geometry 'visible' ($label+'.geometry')) -or !(AudioSeconds-ObservedFlag $control 'enabled' $label) -or !(AudioSeconds-ObservedFlag $control 'visually_enabled' $label)) {throw ('Actual seconds button is not visible, enabled and available on its fixture layer: '+$name)}
        $bounds=AudioSeconds-ObservedBounds $control.geometry.bounds ($label+'.geometry.bounds')
        if(!(Contains-Bounds $fixtureClient $bounds)) {throw ('Actual seconds button is outside the owner client: '+$name)}
        $actualTarget=$s.targets.$name
        if($null -eq $actualTarget -or $actualTarget.window_title -cne $window.title -or !(AudioSeconds-SameBounds $bounds (AudioSeconds-ObservedBounds $actualTarget.bounds ('targets.'+$name+'.bounds')))) {throw ('Seconds target does not match its actual fixture control: '+$name)}
        foreach($peer in $visiblePeers.GetEnumerator()) {
            if($peer.Key -cne $name -and (AudioSeconds-Overlaps $bounds $peer.Value)) {throw ('Seconds button overlaps a visible same-layer fixture interactive control: '+$name+' / '+$peer.Key)}
        }
    }
    $clickedBounds=$s.fixture_controls.$Requested.geometry.bounds
    $nativeButtons=@(AudioColors-Nodes $window | Where-Object {$_.node.control -ceq 'Button' -and (AudioSeconds-SameBounds $_.node.bounds $clickedBounds)})
    if($nativeButtons.Count -ne 1) {throw 'The requested seconds button does not uniquely match an actual native Button rectangle.'}
    $nativeButton=$nativeButtons[0].node;$pending=[Collections.Generic.Stack[object]]::new();$pending.Push($nativeButton);$captionMatches=0
    while($pending.Count) {$node=$pending.Pop();if((AudioColors-NativeText $node) -ceq $Requested) {$captionMatches++};foreach($child in $node.children){$pending.Push($child)}}
    if($captionMatches -ne 1) {throw 'The exact native seconds Button rectangle does not contain its unique expected caption.'}
    $x=[int][Math]::Floor(($clickedBounds.x1+$clickedBounds.x2)/2);$y=[int][Math]::Floor(($clickedBounds.y1+$clickedBounds.y2)/2)
    if($target.center.Count -ne 2 -or $target.center[0] -ne $x -or $target.center[1] -ne $y) {throw 'The requested seconds click center differs from its verified native Button.'}
    $evidence.phase='verified';$evidence.native_button=[ordered]@{control=$nativeButton.control;bounds=$nativeButton.bounds;caption=$Requested;caption_matches=$captionMatches;center=@($x,$y)};$evidence.visible_same_layer_peer_count=$visiblePeers.Count
    $evidence | ConvertTo-Json -Depth 25 | Set-Content $file -Encoding utf8NoBOM
    # No target re-resolution or input intervenes between this verified native
    # geometry/availability observation and the actual official HTTP click.
    $null=Request 'IO' $window.windowId "!LeftClick:$x,$y"
}
function AudioSeconds-MenuReady([string]$Item,[string]$Action,[switch]$AuditionOpen) {
    $resolved=@{}
    $s=Wait-State {
        param($s)
        $control=$s.seconds_menu_controls.$Item;$label='seconds_menu_controls.'+$Item
        $popupVisible=AudioSeconds-ObservedFlag $control 'popup_visible' $label
        $visible=AudioSeconds-ObservedFlag $control.geometry 'visible' ($label+'.geometry')
        $enabled=AudioSeconds-ObservedFlag $control 'enabled' $label
        $visuallyEnabled=AudioSeconds-ObservedFlag $control 'visually_enabled' $label
        $null=AudioSeconds-ObservedFlag $control 'submenu_open' $label
        if(!$popupVisible -or !$visible -or !$enabled -or !$visuallyEnabled -or !$s.geometry_ready) {return $false}
        if($AuditionOpen -and !(AudioSeconds-ObservedFlag $s.seconds_menu_controls.secondsAudition 'submenu_open' 'seconds_menu_controls.secondsAudition')) {return $false}
        $target=$s.targets.$Item
        if($null -eq $target -or $control.geometry.bounds.x2 -le $control.geometry.bounds.x1 -or $control.geometry.bounds.y2 -le $control.geometry.bounds.y1) {return $false}
        $bounds=AudioSeconds-ObservedBounds $control.geometry.bounds ($label+'.geometry.bounds')
        if(!(AudioSeconds-SameBounds $bounds (AudioSeconds-ObservedBounds $target.bounds ('targets.'+$Item+'.bounds')))) {throw 'Actual native audio menu target differs from its observed item rectangle.'}
        $tree=(Request 'Controls') | ConvertFrom-Json
        if($tree.WindowManagement -cne 'MultiWindow') {throw 'Seconds audio actions require the actual native multi-window popup tree.'}
        $hits=[Collections.Generic.List[object]]::new()
        foreach($window in @($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups)) {
            if($null -eq $window -or $window.title -cne $target.window_title -or !$window.windowId -or !$window.composition) {continue}
            $nodes=@(AudioColors-Nodes $window | Where-Object {$_.node.control -ceq 'MenuItemButton' -and (AudioSeconds-SameBounds $_.node.bounds $bounds)})
            if($nodes.Count -gt 1) {throw 'Audio menu item rectangle matches multiple actual native MenuItemButton controls.'}
            if($nodes.Count -eq 1) {$hits.Add([ordered]@{window=$window;node=$nodes[0].node})}
        }
        if($hits.Count -gt 1) {throw 'Audio menu item rectangle matches multiple actual native popup windows.'}
        if(!$hits.Count) {return $false}
        $nativePopup=$hits[0].window
        if(!(Contains-Bounds (AudioSeconds-ObservedBounds $nativePopup.bounds 'native_audio_popup.bounds') $bounds)) {throw 'Audio menu item escaped its matched actual native popup.'}
        if($target.center.Count -ne 2 -or $target.center[0] -ne [Math]::Floor(($bounds.x1+$bounds.x2)/2) -or $target.center[1] -ne [Math]::Floor(($bounds.y1+$bounds.y2)/2)) {throw 'Audio menu click center differs from its matched native MenuItemButton.'}
        $resolved.window=$nativePopup;$resolved.node=$hits[0].node;return $true
    }
    $evidence=[ordered]@{action=$Action;item=$Item;phase='before-official-native-menu-leaf-click';menu_controls=$s.seconds_menu_controls;target=$s.targets.$Item;native_popup=[ordered]@{window_id=$resolved.window.windowId;title=$resolved.window.title;bounds=$resolved.window.bounds};native_item=[ordered]@{control=$resolved.node.control;bounds=$resolved.node.bounds};audition_open_required=[bool]$AuditionOpen}
    $file=Join-Path $outputPath ('AudioSecondsNativeMenu'+$Action+$Item+$script:requestNumber+'.json')
    $evidence | ConvertTo-Json -Depth 25 | Set-Content $file -Encoding utf8NoBOM
    return @{state=$s;evidence=$evidence;path=$file}
}
function AudioSeconds-MenuAction([string]$Requested) {
    if($Requested -cnotin @('secondsZoomIn','secondsZoomOut','secondsPlay','secondsStop')) {throw 'Unknown real audio popup action in seconds scenario.'}
    Click 'audioMenu'
    if($Requested -ceq 'secondsPlay') {
        $parentReady=AudioSeconds-MenuReady 'secondsAudition' $Requested
        # GacUI opens a cascading submenu on mouse-enter while its parent is
        # active. A complete click then treats the already-open owner as an
        # executed menu item and closes it (GuiMenuButton::OnBeforeClicked).
        $point=$parentReady.evidence.target.center
        $null=Request 'IO' $parentReady.evidence.native_popup.window_id "!MouseMove:$($point[0]),$($point[1])"
        $opened=Wait-State {param($s) (AudioSeconds-ObservedFlag $s.seconds_menu_controls.secondsAudition 'submenu_open' 'seconds_menu_controls.secondsAudition') -and (AudioSeconds-ObservedFlag $s.seconds_menu_controls.secondsPlay 'popup_visible' 'seconds_menu_controls.secondsPlay')}
        $parentReady.evidence.phase='official-native-menu-owner-hover-completed';$parentReady.evidence.post_hover_controls=$opened.seconds_menu_controls
        $parentReady.evidence | ConvertTo-Json -Depth 25 | Set-Content $parentReady.path -Encoding utf8NoBOM
    }
    $ready=AudioSeconds-MenuReady $Requested $Requested -AuditionOpen:($Requested -ceq 'secondsPlay')
    # Reuse the established official HTTP menu-leaf path. It rechecks the real
    # native Controls rectangle and sends actual input, never an event/command.
    AudioPlayback-ClickMenuLeaf $Requested
    $closed=Wait-State {
        param($s)
        foreach($item in @('secondsZoomIn','secondsZoomOut','secondsPlay','secondsStop','secondsAudition')) {
            if(AudioSeconds-ObservedFlag $s.seconds_menu_controls.$item 'popup_visible' ('seconds_menu_controls.'+$item)) {return $false}
        }
        return !(AudioSeconds-ObservedFlag $s.seconds_menu_controls.secondsAudition 'submenu_open' 'seconds_menu_controls.secondsAudition')
    }
    $ready.evidence.phase='official-native-menu-leaf-click-completed';$ready.evidence.post_leaf_controls=$closed.seconds_menu_controls;$ready.evidence.all_popups_closed=$true
    $ready.evidence | ConvertTo-Json -Depth 25 | Set-Content $ready.path -Encoding utf8NoBOM
}
function AudioSeconds-OldPhysicalEdge([double]$DipEdge,[single]$Dpi) {
    # Match the established C++ int-edge * float-DPI operation before its
    # promotion to double for /96.0, then truncate each edge independently.
    $product=[single]([single]$DipEdge*$Dpi)
    $exact=[double]$product/96.0
    return [ordered]@{dip_edge=$DipEdge;dpi_single=$Dpi;product_single=$product;device_before_truncation=$exact;physical_edge=[int][Math]::Truncate($exact)}
}
function AudioSeconds-Pixels([string]$Id,[bool]$Enabled,[int[]]$Rgb,[int]$Minimum=3,[switch]$BoundaryPriority,[switch]$TimingBoundary) {
    $argb=[uint64]4278190080+[uint64]($Rgb[0]*65536+$Rgb[1]*256+$Rgb[2])
    $s=Wait-State {
        param($s)
        if($AudioSecondsNative) {
            $draw=$s.audio_display.native_seconds
            if($draw.draw_count -le 0 -or $draw.enabled -ne $Enabled -or [uint64]$draw.color -ne $argb) {return $false}
            $device=[int][Math]::Round($s.audio_display.width*$draw.scale_x,[MidpointRounding]::AwayFromZero);$columns=@($draw.x)
        } else {
            $draw=$s.audio_display.frame
            if(!$draw -or $draw.pending -or $draw.drawn -ne $draw.revision -or $draw.tiles -le 0) {return $false}
            $markers=@($draw.markers | Where-Object dotted)
            if(@($markers | Where-Object {[uint64]$_.color -ne $argb}).Count) {return $false}
            $device=[int]$draw.width;$columns=@($markers | ForEach-Object {[int]$_.x})
        }
        $expectedDraw=@(if($Enabled){AudioSeconds-Columns $s.audio_display.start $s.audio_display.end $device})
        return ($columns -join ',') -ceq ($expectedDraw -join ',')
    }
    $s=CommandsBar-Capture $Id 'body';AudioSeconds-Values $s $Enabled $Rgb
    $s | ConvertTo-Json -Depth 50 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    $bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath ('preferences-'+$s.captureDone+'.bmp')))
    $width=[BitConverter]::ToInt32($bytes,18);$signedHeight=[BitConverter]::ToInt32($bytes,22);$height=[Math]::Abs($signedHeight)
    $captureScaleX=$width/[double]$s.capture_size[0];$captureScaleY=$height/[double]$s.capture_size[1];$b=$s.targets.audioDisplay.bounds
    $sx=$captureScaleX;$sy=$captureScaleY
    if($AudioSecondsNative) {
        $native=$s.audio_display.native_seconds;$sx=[double]$native.scale_x;$sy=[double]$s.audio_display.native_text.scale_y
        if(![double]::IsFinite($sx) -or ![double]::IsFinite($sy) -or $sx -le 0 -or $sy -le 0) {throw 'Actual native draw scales must be finite and positive.'}
        # Match std::round/std::lround in the actual native consumer, including
        # midpoint ties. A rounded client capture extent is not a DPI source.
        $left=[int][Math]::Round($b.x1*$sx,[MidpointRounding]::AwayFromZero)
        $top=[int][Math]::Floor($b.y1*$sy)
        $deviceWidth=[int][Math]::Round($s.audio_display.width*$sx,[MidpointRounding]::AwayFromZero)
        $actual=@($native.x);$bodyTop=[double]$native.body_top;$bodyBottom=[double]$native.body_bottom
        $bodyDeviceTop=$b.y1*$sy+$bodyTop;$bodyDeviceBottom=$b.y1*$sy+$bodyBottom
        if([uint64]$native.color -ne $argb) {throw 'Actual native seconds draw lost the configured opaque RGB.'}
        $projection=[ordered]@{scale_source='actual native_seconds.scale_x and native_text.scale_y';scale_x=$sx;scale_y=$sy;capture_extent_ratio_x=$captureScaleX;capture_extent_ratio_y=$captureScaleY;origin_dip=@($b.x1,$b.y1);origin_device_exact=@(($b.x1*$sx),($b.y1*$sy));left_pixel=$left;left_rounding='AwayFromZero (std::round)';top_pixel=$top;top_rounding='Floor (fully above body boundary)';device_width=$deviceWidth;device_width_rounding='AwayFromZero (std::lround)';body_top_local_device=$bodyTop;body_bottom_local_device=$bodyBottom;body_top_absolute_device=$bodyDeviceTop;body_bottom_absolute_device=$bodyDeviceBottom}
    } else {
        $frame=$s.audio_display.frame;$sx=[double]$frame.scale;$sy=$sx
        if(![double]::IsFinite($sx) -or $sx -le 0) {throw 'Actual Skia frame RT scale must be finite and positive.'}
        $dpi=[single]($sx*96.0);$physicalEdges=[ordered]@{}
        foreach($edge in @('x1','y1','x2','y2')) {$physicalEdges[$edge]=AudioSeconds-OldPhysicalEdge $b.$edge $dpi}
        $left=$physicalEdges.x1.physical_edge;$top=$physicalEdges.y1.physical_edge
        $right=$physicalEdges.x2.physical_edge;$bottom=$physicalEdges.y2.physical_edge
        if($right-$left -ne $frame.surface_width -or $bottom-$top -ne $frame.surface_height) {throw 'Independent old truncated physical edges do not match the actual Skia surface extent.'}
        $deviceWidth=[int]$frame.width;$bodyTop=[double]$frame.y;$bodyBottom=[double]($frame.y+$frame.height)
        $bodyDeviceTop=$top+$bodyTop;$bodyDeviceBottom=$top+$bodyBottom
        $projection=[ordered]@{scale_source='actual frame.scale RT DPI; independently truncated legacy physical edges';scale_x=$sx;scale_y=$sy;dpi_single=$dpi;capture_extent_ratio_x=$captureScaleX;capture_extent_ratio_y=$captureScaleY;physical_edge_operations=$physicalEdges;origin_dip=@($b.x1,$b.y1);left_pixel=$left;top_pixel=$top;image_right_pixel=$right;image_bottom_pixel=$bottom;device_width=$deviceWidth;body_top_absolute_device=$bodyDeviceTop;body_bottom_absolute_device=$bodyDeviceBottom}
        $markers=@($frame.markers | Where-Object dotted)
        if(@($markers | Where-Object {$_.width -ne 1 -or [uint64]$_.color -ne $argb -or $_.x -ne [Math]::Floor($_.x)}).Count) {throw 'Actual Skia seconds must be dotted, exactly one device pixel wide, device-aligned and literal RGB.'}
        $actual=@($markers | ForEach-Object {[int]$_.x})
    }
    $expected=@(if($Enabled){AudioSeconds-Columns $s.audio_display.start $s.audio_display.end $deviceWidth})
    if(($actual -join ',') -cne ($expected -join ',') -or @($actual | Sort-Object -Unique).Count -ne $actual.Count) {throw 'Drawn seconds are not exactly unique whole-second columns in [ceil(start/1000)*1000,end); adaptive ruler ticks and end-inclusive lines are forbidden.'}
    if($deviceWidth -le 0 -or $bodyBottom -le $bodyTop -or [Math]::Abs($deviceWidth-($b.x2-$b.x1)*$sx) -gt 1.1) {throw 'Actual seconds device geometry does not match the final native audio composition.'}
    $y1=[int][Math]::Ceiling($bodyDeviceTop)+4;$y2=[Math]::Min([int][Math]::Floor($bodyDeviceBottom)-4,$y1+64)
    if($y2-$y1 -lt 24 -or $y1 -lt 0 -or $y2 -gt $height -or $left -lt 0 -or $left+$deviceWidth -gt $width) {throw 'Seconds raster ROI is missing or escaped the actual BMP surface.'}
    $partition=$null
    if(!$AudioSecondsNative) {
        $clipLeft=$physicalEdges.x1.device_before_truncation;$clipTop=$physicalEdges.y1.device_before_truncation
        $clipRight=$physicalEdges.x2.device_before_truncation;$clipBottom=$physicalEdges.y2.device_before_truncation
        $samples=[Collections.Generic.List[object]]::new();$points=[Collections.Generic.List[object]]::new()
        foreach($y in @($y1,($y1+1),($y1+2),($y1+3))) {
            foreach($x in @($left,($left+1),($right-2),($right-1))) {$points.Add([ordered]@{x=$x;y=$y;region='body-side-edge-and-adjacent-interior'})}
        }
        foreach($y in @($top,($top+1),($bottom-2),($bottom-1))) {
            foreach($x in @($left,($left+1),([int][Math]::Floor(($left+$right)/2)),($right-1))) {$points.Add([ordered]@{x=$x;y=$y;region='top-bottom-edge-and-corners'})}
        }
        foreach($point in $points) {
            $x=[int]$point.x;$y=[int]$point.y
            $coverageX=[Math]::Max(0.0,[Math]::Min($x+1.0,[Math]::Min($right,$clipRight))-[Math]::Max($x,[Math]::Max($left,$clipLeft)))
            $coverageY=[Math]::Max(0.0,[Math]::Min($y+1.0,[Math]::Min($bottom,$clipBottom))-[Math]::Max($y,[Math]::Max($top,$clipTop)))
            $sample=[ordered]@{x=$x;y=$y;region=$point.region;candidate_per_primitive_coverage=($coverageX*$coverageY);inside_capture=($x -ge 0 -and $x -lt $width -and $y -ge 0 -and $y -lt $height);rgb=$null}
            if($sample.inside_capture) {$row=if($signedHeight -lt 0){$y}else{$height-1-$y};$offset=54+($row*$width+$x)*4;$sample.rgb=@([int]$bytes[$offset+2],[int]$bytes[$offset+1],[int]$bytes[$offset])}
            $samples.Add($sample)
        }
        $partition=[ordered]@{status='observation';image=('preferences-'+$s.captureDone+'.bmp');source='actual final parent composition BMP';scale=$sx;projection=$projection;image_integer_edges=@($left,$top,$right,$bottom);composition_fractional_clip=@($clipLeft,$clipTop,$clipRight,$clipBottom);interior_body_roi=@(($left+1),$y1,($right-1),$y2);edge_candidate_seconds_columns=@($expected | Where-Object {$_ -lt 1 -or $_ -ge $deviceWidth-1});candidate_coverage_model='intersection of unit pixel, old integer image edges and fractional composition bounds; ancestor clip may narrow';edge_color_verdict='unknown: independent source/background color contract not established';interior_exact_rgb_single_column_and_paint_gap_assertions='unchanged and required separately';samples=$samples}
        $partition | ConvertTo-Json -Depth 25 | Set-Content (Join-Path $outputPath ($Id+'ParentPartition.json')) -Encoding utf8NoBOM
    }
    $timingEvidence=$null
    if($BoundaryPriority -or $TimingBoundary) {
        # Both timing probes run after Restore, so the bundled marker default
        # supplies the expected stroke color on either renderer.
        $defaults=Get-Content -LiteralPath (Join-Path $repo 'src/libresrc/default_config.json') -Raw | ConvertFrom-Json
        $startColor=$defaults.Colour.'Audio Display'.'Line boundary Start'
        if($startColor -cnotmatch '^rgb\(\s*(\d{1,3})\s*,\s*(\d{1,3})\s*,\s*(\d{1,3})\s*\)$') {
            throw 'The bundled Line boundary Start default must be an RGB triplet.'
        }
        $timingRgb=@([byte]$Matches[1],[byte]$Matches[2],[byte]$Matches[3])
        $expectedCollision=[bool]($BoundaryPriority -or (!$AudioSecondsNative -and $TimingBoundary))
        if($s.audio_display.range[0] -ne 2000) {throw 'The active two-second timing draft is missing from timing/seconds coverage.'}
        $span=$s.audio_display.end-$s.audio_display.start
        $firstWhole=[int64]([Math]::Ceiling($s.audio_display.start/1000.0)*1000)
        $ordinal=[int]((2000-$firstWhole)/1000)
        if(2000 -lt $s.audio_display.start -or 2000 -ge $s.audio_display.end -or $ordinal -lt 0 -or $ordinal -ge $expected.Count) {throw 'The independent whole-second vector does not contain the two-second boundary.'}
        $secondsLocal=[int]$expected[$ordinal];$secondsGlobal=$left+$secondsLocal
        $expectedTimingLocal=(2000.0-$s.audio_display.start)*$deviceWidth/$span
        $observedTimingMarker=$null;$timingMetadataMatches=$null
        if($AudioSecondsNative) {
            # Existing native timing strokes retain their continuous DIP center;
            # seconds instead use a rounded origin plus projected integer column.
            $timingContinuous=($b.x1+(2000.0-$s.audio_display.start)*$s.audio_display.width/$span)*$sx
        } else {
            $timingArgb=[uint64]4278190080+[uint64]($timingRgb[0]*65536+$timingRgb[1]*256+$timingRgb[2])
            $timingMarkers=@($frame.markers | Where-Object {!$_.dotted -and [uint64]$_.color -eq $timingArgb})
            if($timingMarkers.Count -ne 1) {throw 'Actual Skia frame does not uniquely expose the solid active timing-start marker.'}
            $observedTimingMarker=$timingMarkers[0]
            $timingMetadataMatches=[float]$observedTimingMarker.x -eq [float]$expectedTimingLocal
            $timingContinuous=$left+$frame.x+[double]$observedTimingMarker.x
        }
        $timingGlobal=[int][Math]::Floor($timingContinuous)
        $timingEvidence=[ordered]@{phase='projected-before-bmp-assertions';backend=$(if($AudioSecondsNative){'DirectWrite'}else{'Skia'});time_ms=2000;start_ms=$s.audio_display.start;end_ms=$s.audio_display.end;expected_seconds_columns=$expected;seconds_ordinal=$ordinal;seconds_local_column=$secondsLocal;seconds_global_column=$secondsGlobal;independent_timing_local=$expectedTimingLocal;observed_skia_timing_marker=$observedTimingMarker;skia_timing_metadata_matches=$timingMetadataMatches;timing_center_global_exact=$timingContinuous;timing_opaque_global_column=$timingGlobal;positions_match=($timingGlobal -eq $secondsGlobal);collision_expected=$expectedCollision;exact_timing_rgb=$timingRgb;body_rows=@($y1,$y2)}
        $timingEvidence | ConvertTo-Json -Depth 15 | Set-Content (Join-Path $outputPath ($Id+'TimingProjection.json')) -Encoding utf8NoBOM
        if($timingEvidence.positions_match -ne $expectedCollision) {throw 'The independently projected timing center and seconds column do not match the intended backend collision/noncollision scene.'}
        if(!$AudioSecondsNative -and !$timingMetadataMatches) {throw 'Observed Skia timing metadata does not match the independent two-second time projection.'}
        if($timingGlobal -lt 0 -or $timingGlobal -ge $width) {throw 'The independently projected opaque timing column escaped the actual BMP.'}
    }
    # Include every device row wholly above the body boundary. A fractional
    # boundary can legitimately share its last pixel row with the body.
    $rulerBottom=[int][Math]::Floor($bodyDeviceTop);$rulerHits=0
    if($top -lt 0 -or $rulerBottom -le $top -or $rulerBottom -ge $height) {throw 'Seconds ruler-clipping ROI is missing or escaped the actual BMP surface.'}
    for($y=$top;$y -lt $rulerBottom;$y++) {for($x=0;$x -lt $deviceWidth;$x++) {
        $row=if($signedHeight -lt 0){$y}else{$height-1-$y};$offset=54+($row*$width+$left+$x)*4
        if($bytes[$offset] -eq $Rgb[2] -and $bytes[$offset+1] -eq $Rgb[1] -and $bytes[$offset+2] -eq $Rgb[0]) {$rulerHits++}
    }}
    if($rulerHits) {throw 'Configured seconds RGB leaked into the native ruler instead of remaining clipped to the audio body.'}
    $hits=@{};$unexpected=[Collections.Generic.HashSet[int]]::new()
    for($y=$y1;$y -lt $y2;$y++) {for($x=0;$x -lt $deviceWidth;$x++) {
        $row=if($signedHeight -lt 0){$y}else{$height-1-$y};$offset=54+($row*$width+$left+$x)*4
        if($bytes[$offset] -eq $Rgb[2] -and $bytes[$offset+1] -eq $Rgb[1] -and $bytes[$offset+2] -eq $Rgb[0]) {
            if($x -notin $expected) {$null=$unexpected.Add($x)}
            if(!$hits.ContainsKey($x)) {$hits[$x]=[Collections.Generic.List[int]]::new()};$hits[$x].Add($y)
        }
    }}
    if($unexpected.Count) {throw 'Final native body contains configured seconds RGB in an unexpected/adjacent column (not a one-device-pixel second line).'}
    $occluded=[Collections.Generic.HashSet[int]]::new();$span=$s.audio_display.end-$s.audio_display.start
    $overlayTimes=@($s.audio_display.range)+@($s.audio_display.contexts | ForEach-Object {$_[0];$_[1]})
    if(!$AudioSecondsNative) {$overlayTimes+=@(1000,3000,5000)}
    foreach($ms in $overlayTimes) {
        if($null -eq $ms) {continue};$x=[int][Math]::Floor(([double]$ms-$s.audio_display.start)*$deviceWidth/$span)
        foreach($dx in -3..3) {$null=$occluded.Add($x+$dx)}
    }
    $measurements=@();$visible=0
    foreach($x in $expected) {
        if($occluded.Contains($x)) {continue}
        $rows=@(if($hits.ContainsKey($x)){$hits[$x]});$transitions=0;$last=$false
        for($y=$y1;$y -lt $y2;$y++) {$painted=$y -in $rows;if($y -gt $y1 -and $painted -ne $last){$transitions++};$last=$painted}
        if($rows.Count -lt 8 -or ($y2-$y1-$rows.Count) -lt 8 -or $transitions -lt 12) {throw 'An unobstructed final native second column is missing, solid instead of dotted, or lacks repeated painted/gap runs.'}
        $visible++;$measurements+=@{x=$x;painted_rows=$rows.Count;gap_rows=($y2-$y1-$rows.Count);transitions=$transitions}
    }
    if($visible -lt $Minimum) {throw 'Insufficient independently measured unoccluded native dotted seconds columns.'}
    if($BoundaryPriority -or $TimingBoundary) {
        # Measure the real timing stroke's fully opaque center column. Native
        # endpoint rounding differs; Skia timing and seconds share frame space.
        $boundary=0
        for($y=$y1;$y -lt $y2;$y++) {
            $row=if($signedHeight -lt 0){$y}else{$height-1-$y};$offset=54+($row*$width+$timingGlobal)*4
            $r=[int]$bytes[$offset+2];$g=[int]$bytes[$offset+1];$bl=[int]$bytes[$offset]
            if($r -eq $timingRgb[0] -and $g -eq $timingRgb[1] -and $bl -eq $timingRgb[2]) {$boundary++}
        }
        $timingEvidence.phase='measured';$timingEvidence.exact_timing_rgb_rows=$boundary;$timingEvidence.minimum_opaque_rows=$y2-$y1-4
        $timingEvidence | ConvertTo-Json -Depth 15 | Set-Content (Join-Path $outputPath ($Id+'TimingProjection.json')) -Encoding utf8NoBOM
        if($boundary -lt ($y2-$y1-4)) {throw 'The independently located active timing center is not a solid exact-RGB stroke over the body.'}
        $measurements+=@{global_x=$timingGlobal;seconds_global_x=$secondsGlobal;time_ms=2000;timing_boundary_rows=$boundary;collision_expected=$expectedCollision;positions_match=$timingEvidence.positions_match}
    }
    $data=[ordered]@{image=('preferences-'+$s.captureDone+'.bmp');backend=$(if($AudioSecondsNative){'DirectWrite'}else{'Skia'});start_ms=$s.audio_display.start;end_ms=$s.audio_display.end;device_width=$deviceWidth;projection=$projection;parent_partition=$partition;expected_columns=$expected;drawn_columns=$actual;rgb=$Rgb;body_roi=@($left,$y1,($left+$deviceWidth),$y2);ruler_roi=@($left,$top,($left+$deviceWidth),$rulerBottom);ruler_seconds_rgb_pixels=$rulerHits;timing_boundary=$timingEvidence;unoccluded_dots=$measurements;native_dense_coverage='unreachable by unchanged viewport clamp; separate shared-helper geometry is asserted'}
    $data | ConvertTo-Json -Depth 25 | Set-Content (Join-Path $outputPath ($Id+'Pixels.json')) -Encoding utf8NoBOM
    return @{state=$s;pixels=$data}
}
function AudioSeconds-SelectBodyCharacter {
    Click 'body'
    # Plain Home navigates ASS blocks from the clicked caret. Ctrl+Home starts at the body origin.
    Key 'body' @('Ctrl+Home', 'Right', 'Shift+Right')
}
function Run-AudioSeconds {
    $result.screenshots=@();$script:audioSecondsCases=@();$default=@(0,100,255);$custom=@(17,91,203);$other=@(211,63,149)
    $s=Wait-PreferencesStartup
    if(!$AudioSecondsNative -and !$s.spectrum_cache_available) {throw 'Skia seconds requires the actual compiled Skia capability.'}
    if(($s.audio_display.seconds_geometry.dense -join ',') -cne ((0..36) -join ',') -or $s.audio_display.seconds_geometry.native_dense_reachable -ne $false) {throw 'Shared-helper dense geometry or explicit native-reachability report is wrong.'}
    AudioSeconds-Case 'AudioSecondsDenseProjectionAndHalfOpenGeometry' $s $s.audio_display.seconds_geometry
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'input.ass');Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    $s=AudioPlayback-OpenMedia 'audioMenu' 'audioOpen' 'media-fixture/stereo.wav'
    if($s.audio_playback.rate -ne 48000 -or $s.audio_playback.samples -ne 2880000 -or $s.audio_factory.source_creations -lt 1 -or $s.audio_factory.player_creations -lt 1 -or $s.advanced_media_runtime.audio_generation -lt 1) {throw 'Real sixty-second stereo source/player observations must be active before preservation assertions.'}
    AudioPlayback-Menu 'videoMenu' 'keyframesOpen';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'media-fixture/keyframes.txt');Click 'fileAccept';$null=Wait-State {param($s) !$s.file_open}
    # Commit preparation through a real no-op OK. No last-directory key is
    # silently removed from the subsequent exact two-option config oracle.
    $null=Open-Preferences;Click 'accept';$s=Wait-State {param($s) !$s.open};AudioSeconds-Values $s $true $default -Disk
    Click 'gridRow2';Native-Click 'gridRow0' 'Left' 'ctrl';$null=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0,2'}
    Text 'start' '0:00:02.00';Text 'actor' 'Pending seconds actor Ω😀';Text 'effect' 'Pending seconds effect é';Text 'layer' '-';Text 'margin' 'oops'
    AudioSeconds-SelectBodyCharacter
    $s=Wait-State {
        param($s)
        $s.draft -and $s.owner_fields.start -ceq '0:00:02.00' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops' -and
            $s.focus.body -and $s.focus.host_body -and ($s.body_caret -join ',') -ceq '0,1,0,2'
    }
    if(($s.audio_display.range -join ',') -cne '2000,55000') {throw 'The complex pending timing draft must retain the valid 2000..55000ms range for collision coverage.'}
    $owner=AudioOverlay-Owner $s;$playback=$s.audio_playback
    AudioSeconds-ViewportClick 'audioSecondsOffset';$s=Wait-State {param($s) $s.audio_display.start -eq 123 -and $s.audio_display.end -eq 10123};$owner=AudioSeconds-ViewPreserved $s $owner $playback
    $p=AudioSeconds-Pixels 'AudioSecondsDefaultWholeSecondBodyDotsAtOffset' $true $default;AudioSeconds-Preserved $p.state $owner $playback;AudioSeconds-Case 'AudioSecondsDefaultWholeSecondBodyDotsAtOffset' $p.state $p.pixels
    $disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioSeconds-Toggle $false;$null=AudioSeconds-Color $custom;Click 'cancel';$s=Wait-State {param($s) !$s.open};AudioSeconds-Values $s $true $default -Disk;AudioSeconds-Preserved $s $owner $playback
    if((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $disk) {throw 'Pending toggle/color Cancel changed persistent bytes.'}
    $p=AudioSeconds-Pixels 'AudioSecondsCancelKeepsNativeDotsAndPersistentBytes' $true $default;AudioSeconds-Case 'AudioSecondsCancelKeepsNativeDotsAndPersistentBytes' $p.state $p.pixels
    $null=AudioSeconds-Apply $false $default $owner $playback;$p=AudioSeconds-Pixels 'AudioSecondsApplyOffRemovesOnlyBodySeconds' $false $default 0;AudioSeconds-Case 'AudioSecondsApplyOffRemovesOnlyBodySeconds' $p.state $p.pixels
    $null=AudioSeconds-Apply $true $custom $owner $playback;$p=AudioSeconds-Pixels 'AudioSecondsApplyOnUsesCustomRgbNativeDots' $true $custom;AudioSeconds-Case 'AudioSecondsApplyOnUsesCustomRgbNativeDots' $p.state $p.pixels
    $disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioSeconds-Color $other -Cancel;$s=Wait-State {param($s) !$s.fields.apply_enabled};AudioSeconds-Values $s $true $custom -Disk;AudioSeconds-Preserved $s $owner $playback;Click 'cancel';$s=Wait-State {param($s) !$s.open}
    if((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $disk) {throw 'Actual native RGB picker Cancel changed persisted bytes.'}
    AudioSeconds-Case 'AudioSecondsPickerCancelLeavesNoPendingRgb' $s
    $null=AudioSeconds-PreparePicker $other $owner $playback;$disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioSeconds-Color $other;Click 'accept';$s=Wait-State {param($s) !$s.open};AudioSeconds-Values $s $true $other -Disk;AudioSeconds-Preserved $s $owner $playback
    if((AudioSeconds-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)) -cne (AudioSeconds-Scope $disk)) {throw 'Seconds OK changed unrelated persisted options.'}
    $p=AudioSeconds-Pixels 'AudioSecondsOkCommitsIndependentRgbToNativeDraw' $true $other;AudioSeconds-Case 'AudioSecondsOkCommitsIndependentRgbToNativeDraw' $p.state $p.pixels
    $null=AudioSeconds-PreparePicker $custom $owner $playback
    $null=AudioSeconds-Toggle $false;$null=AudioSeconds-Color $custom;Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm -and $s.fields.apply_enabled}
    if((AudioSeconds-Control $s 'Audio/Display/Draw/Seconds').value -cne 'false') {throw 'Restore No discarded the pending seconds toggle.'}
    AudioSeconds-Values $s $true $other -Disk;AudioSeconds-Preserved $s $owner $playback
    $beforeNoApply=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.options.audio_seconds -and ($s.options.audio_seconds_color -join ',') -ceq ($custom -join ',')}
    AudioSeconds-Values $s $false $custom -Disk;AudioSeconds-Preserved $s $owner $playback
    if((AudioSeconds-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)) -cne (AudioSeconds-Scope $beforeNoApply)) {throw 'Applying the Restore No draft altered unrelated options.'}
    AudioSeconds-Case 'AudioSecondsRestoreNoKeepsPendingToggleAndRgb' $s
    $scope=Without-LiveOptions (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -EditorPalette
    $generation=$s.generation
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) $s.open -and $s.generation -eq ($generation+1) -and !$s.confirm -and !$s.fields.apply_enabled}
    AudioSeconds-Values $s $true $default -Disk;Hotkeys-DefaultOracle $s
    # Restore intentionally replaces hotkeys. Retain their complete field and
    # compare the independent default multiset, rather than omit the field.
    $defaultRows=Hotkeys-JsonRows ([IO.File]::ReadAllText((Join-Path $repo 'src/libresrc/default_hotkey.json')));$defaultRows+=,@('GacUI','gacui/edit/apply','Ctrl-Enter');$defaultRows+=,@('GacUI','edit/redo','Ctrl-Shift-Z')
    $expectedOwner=$owner | ConvertFrom-Json -AsHashtable;$actualOwner=(AudioOverlay-Owner $s) | ConvertFrom-Json -AsHashtable
    $expectedDocument=$expectedOwner.document | ConvertFrom-Json -AsHashtable;$actualDocument=$actualOwner.document | ConvertFrom-Json -AsHashtable
    $expectedDocument.hotkeys=Hotkeys-Normalized $defaultRows;$actualDocument.hotkeys=Hotkeys-Normalized $actualDocument.hotkeys
    $expectedOwner.document=$expectedDocument | ConvertTo-Json -Depth 40 -Compress;$actualOwner.document=$actualDocument | ConvertTo-Json -Depth 40 -Compress
    if(($expectedOwner | ConvertTo-Json -Depth 50 -Compress) -cne ($actualOwner | ConvertTo-Json -Depth 50 -Compress)) {throw 'Restore mutated complete owner snapshot beyond independently verified default hotkeys.'}
    $restored=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    Assert-EditorPaletteDefaults -State $s -Config ($restored | ConvertFrom-Json)
    $script:restoredEditorPalette=$true
    if((Without-LiveOptions $restored -EditorPalette) -cne $scope) {throw 'Immediate Restore exceeded its exact active option scope.'}
    $owner=AudioOverlay-Owner $s;AudioSeconds-Preserved $s $owner $playback;Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $p=AudioSeconds-Pixels 'AudioSecondsRestoreYesThenCancelRetainsNativeDefaults' $true $default -BoundaryPriority;AudioSeconds-Case 'AudioSecondsRestoreYesThenCancelRetainsNativeDefaults' $p.state $p.pixels
    AudioSeconds-ViewportClick 'audioSecondsEndpoints';$s=Wait-State {param($s) $s.audio_display.start -eq 1000 -and $s.audio_display.end -eq 4000};$owner=AudioSeconds-ViewPreserved $s $owner $playback
    $p=AudioSeconds-Pixels 'AudioSecondsEndpointsKeepTimingBoundaryPriority' $true $default 0 -TimingBoundary
    if($p.pixels.expected_columns.Count -ne 3 -or $p.pixels.expected_columns[0] -ne 0 -or $p.pixels.expected_columns -contains $p.pixels.device_width) {throw 'Exact viewport start/end does not include 1000 and exclude 4000 milliseconds.'}
    AudioSeconds-Case 'AudioSecondsEndpointsKeepTimingBoundaryPriority' $p.state $p.pixels
    AudioSeconds-ViewportClick 'audioSecondsShort';$s=Wait-State {param($s) $s.audio_display.start -eq 990 -and $s.audio_display.end -eq 1010};$owner=AudioSeconds-ViewPreserved $s $owner $playback
    $short=AudioSeconds-Pixels 'AudioSecondsShortViewportSingleBoundaryCapture' $true $default 0
    if($short.pixels.expected_columns.Count -ne 1) {throw 'A 990..1010ms viewport must contain exactly the 1000ms second boundary.'}
    AudioSeconds-ViewportClick 'audioSecondsEmpty';$s=Wait-State {param($s) $s.audio_display.start -eq 1001 -and $s.audio_display.end -eq 1999};$owner=AudioSeconds-ViewPreserved $s $owner $playback
    $empty=AudioSeconds-Pixels 'AudioSecondsBoundaryFreeViewportCapture' $true $default 0
    if($empty.pixels.expected_columns.Count) {throw 'A 1001..1999ms viewport has no visible whole second.'}
    AudioSeconds-Case 'AudioSecondsShortAndBoundaryFreeViewports' $empty.state @($short.pixels,$empty.pixels)
    AudioSeconds-ViewportClick 'audioSecondsOffset';$s=Wait-State {param($s) $s.audio_display.start -eq 123 -and $s.audio_display.end -eq 10123};$owner=AudioSeconds-ViewPreserved $s $owner $playback
    # These existing menu commands scale the viewport by 0.5/2.0 directly;
    # unlike wheel zoom they do not rewrite the horizontal zoom-level option.
    $views=@()
    foreach($view in @(@{item='secondsZoomIn';start=2623;end=7623},@{item='secondsZoomOut';start=123;end=10123})) {
        AudioSeconds-MenuAction $view.item
        $s=Wait-State {param($s) $s.audio_display.start -eq $view.start -and $s.audio_display.end -eq $view.end}
        $owner=AudioSeconds-ViewPreserved $s $owner $playback
        $p=AudioSeconds-Pixels ('AudioSeconds'+$view.item+'Capture') $true $default
        $views+=,$p.pixels
    }
    AudioSeconds-Case 'AudioSecondsZoomUsesAbsoluteWholeSecondsNotRulerTicks' $p.state $views
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft};AudioSeconds-MenuAction 'secondsPlay';$playing=Wait-State {param($s) $s.audio_playback.playing -and $s.audio_playback.current -gt 48000}
    Text 'start' '0:01:05.00';Text 'actor' 'Playing seconds actor Ω😀';Text 'effect' 'Playing seconds effect é';Text 'layer' '-';Text 'margin' 'oops'
    AudioSeconds-SelectBodyCharacter
    $playing=Wait-State {
        param($s)
        $s.draft -and $s.audio_playback.playing -and $s.focus.body -and $s.focus.host_body -and ($s.body_caret -join ',') -ceq '0,1,0,2'
    }
    $playingOwner=AudioOverlay-Owner $playing
    $off=AudioSeconds-Apply $false $default $playingOwner $playing.audio_playback -Playing
    $on=AudioSeconds-Apply $true $custom $playingOwner $off.audio_playback -Playing
    AudioSeconds-Case 'AudioSecondsPlayingToggleAndRgbApplyPreservePositionAndIdentities' $on @($playing.audio_playback,$off.audio_playback,$on.audio_playback)
    AudioSeconds-MenuAction 'secondsStop';$s=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.stopping};$owner=AudioOverlay-Owner $s;$playback=$s.audio_playback
    $resizeBeforeWindow=@($s.capture_size);$resizeBeforeAudio=[int]$s.audio_display.width
    $beforeGrid=$s.grid
    Grid-Columns $s
    if($beforeGrid.manual_columns[-1] -or $beforeGrid.columns[-1] -le $beforeGrid.column_minimums[-1]) {throw 'Resize requires an automatic Text column already filling surplus grid width.'}
    $resizeObserved=@{}
    $resizeEvidence=[ordered]@{requested_window=@(1520,960);before_window=$resizeBeforeWindow;before_audio_width=$resizeBeforeAudio;observed=$false;actual_window=$null;actual_audio_width=$null}
    $resizeFile=Join-Path $outputPath 'AudioSecondsResizeRequest.json'
    $resizeEvidence | ConvertTo-Json -Depth 8 | Set-Content $resizeFile -Encoding utf8NoBOM
    $session.ResizeCommandsBarOwner(1520,960,[string]$s.targets.body.window_title)
    try {
        $s=Wait-State {
            param($s)
            $resizeObserved.state=$s
            return $s.geometry_ready -and $s.capture_size[0] -ge 1500 -and $s.capture_size[0] -le 1540 -and $s.capture_size[0] -ne $resizeBeforeWindow[0] -and
                $s.capture_size[1] -eq 960 -and $s.audio_display.width -ne $resizeBeforeAudio -and $s.grid.column_layout_publications -gt $beforeGrid.column_layout_publications
        }
    } finally {
        if($resizeObserved.ContainsKey('state')) {
            $resizeEvidence.observed=$true;$resizeEvidence.actual_window=@($resizeObserved.state.capture_size);$resizeEvidence.actual_audio_width=$resizeObserved.state.audio_display.width
        }
        $resizeEvidence | ConvertTo-Json -Depth 8 | Set-Content $resizeFile -Encoding utf8NoBOM
    }
    Grid-Columns $s
    $beforeGridWidth=$beforeGrid.viewport_bounds[2]-$beforeGrid.viewport_bounds[0]
    $gridWidth=$s.grid.viewport_bounds[2]-$s.grid.viewport_bounds[0]
    if($gridWidth -le $beforeGridWidth -or ($s.grid.manual_columns -join ',') -cne ($beforeGrid.manual_columns -join ',')) {throw 'Resize must widen the grid viewport and preserve manual column ownership.'}
    # The automatic Text column absorbs all extra width in this wide layout.
    $owner=AudioSeconds-ViewPreserved $s $owner $playback -TextColumnGrowth ($gridWidth-$beforeGridWidth)
    $p=AudioSeconds-Pixels 'AudioSecondsResizeKeepsOneDevicePixelDottedBody' $true $custom;AudioSeconds-Preserved $p.state $owner $playback;AudioSeconds-Case 'AudioSecondsResizeKeepsOneDevicePixelDottedBody' $p.state $p.pixels
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft};Click 'finish'
    if($session.WaitForExit(5000) -ne 0) {throw 'Audio seconds fixture did not close normally.'}
    $final=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($final -join "`n") -cne ($script:audioSecondsEvents -join "`n")) {throw 'Seconds workflow changed complete representative source ASS events.'}
    $fixture=Get-Content (Join-Path $outputPath 'fixture-result.txt') -Raw
    if($fixture -notmatch 'STATUS passed' -or $fixture -notmatch 'normal_exit=true') {throw 'Audio seconds report lacks actual successful native shutdown.'}
    $result.case_ids=@($script:audioSecondsCases);$result.case_count=$script:audioSecondsCases.Count;$result.expected_case_count=14
    if($result.case_count -ne 14 -or $result.assertions.Count -ne 14) {throw 'Audio seconds report omitted an independently named behavior case.'}
    $result.normal_exit=$true;$result.status='passed'
}
