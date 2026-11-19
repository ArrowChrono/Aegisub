if($AudioColors -or $AudioColorsUnlisted) {
    $savedAudioDisplay=$AudioDisplay
    try {$AudioDisplay=$true;. (Join-Path $repo 'tests/smoke/gacui_audio_display_preferences_http_scenario.ps1')}
    finally {$AudioDisplay=$savedAudioDisplay}
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Colour')) {$config['Colour']=@{}}
    if(!$config.Colour.ContainsKey('Audio Display')) {$config.Colour['Audio Display']=@{}}
    $config.Colour.'Audio Display'['Spectrum']='Icy Blue';$config.Colour.'Audio Display'['Waveform']='Green'
    if($AudioColorsUnlisted) {$config.Audio['Colour Schemes']=@(@{string='Green'})}
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
function AudioColors-Page {
    $s=Wait-State {param($s) $true}
    if(!$s.open) {$null=Open-Preferences}
    return Select-Preview 'colors' 7 'Colors'
}
function AudioColors-Tree([string]$Title) {
    $tree=(Request 'Controls') | ConvertFrom-Json
    $matches=@(@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups) | Where-Object {$_.title -ceq $Title})
    if($matches.Count -ne 1 -or !$matches[0].windowId -or !$matches[0].composition) {return $null}
    return $matches[0]
}
function AudioColors-Nodes($Window) {
    $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($Window.composition)
    while($pending.Count) {$node=$pending.Pop();[pscustomobject]@{node=$node;window=$Window};foreach($child in $node.children){$pending.Push($child)}}
}
function AudioColors-NativeText($Node) {
    if($null -ne $Node.elementText) {return [string]$Node.elementText}
    if($Node.elementDocument) {$xml=[xml]$Node.elementDocument;return [string]$xml.Doc.Content.InnerText}
    return ''
}
function AudioColors-Visible($Node,$Window) {
    $b=$Node.bounds;$w=$Window.bounds
    return $b.x2 -gt $b.x1 -and $b.y2 -gt $b.y1 -and $b.x1 -ge $w.x1 -and $b.x2 -le $w.x2 -and $b.y1 -ge $w.y1 -and $b.y2 -le $w.y2
}
function AudioColors-NativeClick($Target) {
    $b=$Target.node.bounds;$x=[int](($b.x1+$b.x2)/2);$y=[int](($b.y1+$b.y2)/2)
    $null=Request 'IO' $Target.window.windowId "!LeftClick:$x,$y"
}
function AudioColors-Picker([string]$Name,[int[]]$Rgb,[switch]$Cancel,[switch]$Html) {
    Click $Name
    $deadline=[Diagnostics.Stopwatch]::StartNew();$window=$null
    do {
        Check-Process;$w=AudioColors-Tree 'Select Color'
        if($w) {$ok=@(AudioColors-Nodes $w | Where-Object {(AudioColors-NativeText $_.node) -ceq 'OK' -and (AudioColors-Visible $_.node $w)});if($ok.Count -eq 1){$window=$w;break}}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(!$window) {throw 'Actual Select Color form did not realize its native footer within five seconds.'}
    $inputs=@(@('Red:',$Rgb[0]),@('Green:',$Rgb[1]),@('Blue:',$Rgb[2]))
    if($Html) { $inputs=,@('HTML:',('#{0:X2}{1:X2}{2:X2}' -f $Rgb[0],$Rgb[1],$Rgb[2])) }
    $w=$window
    foreach($inputField in $inputs) {
        $labels=@(AudioColors-Nodes $w | Where-Object {(AudioColors-NativeText $_.node) -ceq $inputField[0] -and (AudioColors-Visible $_.node $w)})
        if($labels.Count -ne 1) {throw 'Native color input caption is not unique.'}
        $b=$labels[0].node.bounds
        $fields=@(AudioColors-Nodes $w | Where-Object {$_.node.control -match 'TextBox' -and (AudioColors-Visible $_.node $w) -and $_.node.bounds.x1 -ge $b.x2 -and $_.node.bounds.y1 -le ($b.y1+$b.y2)/2 -and $_.node.bounds.y2 -ge ($b.y1+$b.y2)/2} | Sort-Object {$_.node.bounds.x1})
        if(!$fields.Count) {throw 'Native color editor is missing beside its caption.'}
        AudioColors-NativeClick $fields[0]
        $null=Request 'IO' $w.windowId '!KeyPress:Ctrl+A';$null=Request 'IO' $w.windowId ('!Type:'+[string]$inputField[1])
        $after=AudioColors-Tree 'Select Color'
        if(!$after -or $after.windowId -cne $w.windowId) {throw 'Native color picker identity changed after editing a field.'}
        $w=$after
    }
    $caption=$(if($Cancel){'Cancel'}else{'OK'})
    $buttons=@(AudioColors-Nodes $w | Where-Object {(AudioColors-NativeText $_.node) -ceq $caption -and (AudioColors-Visible $_.node $w)})
    if($buttons.Count -ne 1) {throw 'Native color picker answer is not unique.'}
    AudioColors-NativeClick $buttons[0]
    $null=Wait-State {param($s) $s.open -and $s.layout_ready}
    return $w.bounds
}
function AudioColors-Choice([string]$Name,[int]$Index) {
    Click $Name;Key $Name (@('Home')+@('Down')*$Index+@('Enter'))
    return Wait-State {param($s) @($s.previews | Where-Object name -ceq $Name)[0].value -ceq [string]$Index}
}
function AudioColors-Scope([string]$Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    foreach($key in @('Play Cursor','Line boundary Start','Line boundary End','Line Boundary Inactive Line','Spectrum','Waveform')) {$null=$config.Colour.'Audio Display'.Remove($key)}
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function AudioColors-Values([int[][]]$Colors,[string]$Spectrum,[string]$Waveform) {
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
    $keys=@('Play Cursor','Line boundary Start','Line boundary End','Line Boundary Inactive Line')
    for($i=0;$i -lt 4;$i++) {$expected='rgb('+($Colors[$i] -join ', ')+')';if($config.Colour.'Audio Display'.($keys[$i]) -cne $expected){throw ('Persisted audio color differs from independent RGB literal: '+$keys[$i])}}
    if($config.Colour.'Audio Display'.Spectrum -cne $Spectrum -or $config.Colour.'Audio Display'.Waveform -cne $Waveform) {throw 'Persisted audio scheme strings differ from selected independent literals.'}
}
function AudioColors-Frame([string]$Id,[int]$Kind,[int[][]]$Colors) {
    $null=AudioDisplay-Move 0.37
    $s=Wait-State {param($s) $s.audio_display.frame -and $s.audio_display.frame.kind -eq $Kind -and !$s.audio_display.frame.pending -and $s.audio_display.frame.drawn -eq $s.audio_display.frame.revision -and $s.audio_display.frame.tiles -gt 0}
    $s=CommandsBar-Capture ($Id+'NativeCapture') 'body';$frame=$s.audio_display.frame
    $file=Join-Path $outputPath ('audio-display-'+$s.captureDone+'.rgba');$pixels=[IO.File]::ReadAllBytes($file)
    if($pixels.Length -ne [int64]$frame.surface_width*$frame.surface_height*4) {throw 'Actual Skia pixel extent differs from native frame dimensions.'}
    $measurements=@()
    for($i=0;$i -lt 4;$i++) {
        $rgb=$Colors[$i];$argb=[uint64]4278190080+[uint64]($rgb[0]*65536+$rgb[1]*256+$rgb[2])
        if($i -eq 0) {$markers=@($frame.cursor)} else {$markers=@($frame.markers | Where-Object {[uint64]$_.color -eq $argb})}
        if(!$markers.Count) {throw ('Actual frame lacks independent expected audio marker kind '+$i)}
        $found=$false
        foreach($marker in $markers) {
            $x=[int][Math]::Floor($frame.x+$marker.x);$y=[int]($frame.y+$frame.height*0.23)
            if($x -lt 3 -or $x -ge ($frame.surface_width-3)) {continue}
            foreach($dx in -2..2) {$offset=($y*$frame.surface_width+$x+$dx)*4;if($pixels[$offset] -eq $rgb[0] -and $pixels[$offset+1] -eq $rgb[1] -and $pixels[$offset+2] -eq $rgb[2]) {$found=$true;break}}
            if($found){break}
        }
        if(!$found) {throw ('Actual RGBA pixels do not contain the expected independent audio marker RGB for kind '+$i)}
        $measurements+=@{kind=$i;expected_rgb=$rgb;matched=$found}
    }
    if(($s.audio_factory | ConvertTo-Json -Compress) -cne $script:audioColorsFactory) {throw 'Color-only Apply reopened the audio source or player.'}
    Srt-Unchanged $s $script:audioColorsDocument
    [ordered]@{id=$Id;rgba=[IO.Path]::GetFileName($file);kind=$Kind;markers=$measurements;factory=$s.audio_factory;sha256=(Get-FileHash $file).Hash} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ($Id+'-pixels.json')) -Encoding utf8NoBOM
    Preferences-Evidence $Id $s
    return [pscustomobject]@{state=$s;hash=(Get-FileHash $file).Hash}
}
function Run-AudioColors {
    $result.screenshots=@();$script:audioColorsChosen=@(@(17,91,203),@(229,37,61),@(23,173,89),@(181,73,211));$defaults=@(@(255,255,255),@(255,127,120),@(110,173,255),@(190,190,190))
    $s=Wait-State {param($s) !$s.open -and $s.commands_ready -and $s.geometry_ready}
    if(!$s.spectrum_cache_available) {throw 'Audio Colors pixel scenario requires this build actual Skia audio capability.'}
    AudioDisplay-Load;$null=AudioDisplay-Apply $false 3 3 $true $true;Click 'audioFit'
    $s=Wait-State {param($s) $s.audio_display.frame -and !$s.audio_display.frame.pending}
    if($s.audio_display.frame.kind -eq 1) {Click 'audioSpectrum';$null=Wait-State {param($s) $s.audio_display.frame.kind -eq 0 -and !$s.audio_display.frame.pending}}
    $s=Wait-State {param($s) !$s.open -and $s.audio_display.frame -and !$s.audio_display.frame.pending}
    Click 'audioPlay'
    $s=Wait-State {param($s) $s.audio_playback.playing -and $s.audio_factory.source_creations -gt 0 -and $s.audio_factory.player_creations -gt 0}
    $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'AudioColorsControlledPlayerStarted.json') -Encoding utf8NoBOM
    Click 'audioStop';$s=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting -and !$s.audio_playback.stopping}
    $script:audioColorsFactory=$s.audio_factory | ConvertTo-Json -Compress;$script:audioColorsDocument=Srt-Snapshot $s
    $baseline=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioColors-Page;$null=AudioColors-Picker 'previewValue118' @(5,6,7) -Cancel
    for($i=0;$i -lt 4;$i++) {$null=AudioColors-Picker ('previewValue'+(118+$i)) $audioColorsChosen[$i]}
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    if((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $baseline) {throw 'ColorPicker/Preferences Cancel changed complete persisted option bytes.'}
    AudioColors-Values $defaults 'Icy Blue' 'Green'
    $cancelFrame=AudioColors-Frame 'AudioColorsPendingPickerAndPreferencesCancelPreserveActualPixels' 0 $defaults
    $fences=$cancelFrame.state.default_config_fences;Click 'defaultConfigFence';$s=Wait-State {param($s) $s.default_config_fences -eq ($fences+1)}
    $scope=AudioColors-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw);$tool=$s.color_options|ConvertTo-Json -Depth 8 -Compress
    $null=AudioColors-Page
    for($i=0;$i -lt 4;$i++) {$null=AudioColors-Picker ('previewValue'+(118+$i)) $audioColorsChosen[$i]}
    $null=AudioColors-Choice 'audioSpectrumScheme' 0;$null=AudioColors-Choice 'audioWaveformScheme' 1
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    AudioColors-Values $audioColorsChosen 'Green' 'Icy Blue'
    if(($s.color_options|ConvertTo-Json -Depth 8 -Compress) -cne $tool -or (AudioColors-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)) -cne $scope) {throw 'Audio Colors Apply changed options outside exactly six settings or changed the arranged real picker Tool state.'}
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $waveChanged=AudioColors-Frame 'AudioColorsApplyConsumesAllFourMarkerRgbValuesWithoutSourceReopen' 0 $audioColorsChosen
    $null=AudioColors-Page;$null=AudioColors-Choice 'audioWaveformScheme' 0;Click 'apply';$null=Wait-State {param($s) !$s.fields.apply_enabled};Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $waveGreen=AudioColors-Frame 'AudioColorsWaveformSchemeChangesActualRgbaOnly' 0 $audioColorsChosen
    if($waveGreen.hash -ceq $waveChanged.hash) {throw 'Waveform scheme Apply did not change actual audio pixels.'}
    Click 'audioSpectrum';$null=Wait-State {param($s) $s.audio_display.frame.kind -eq 1 -and !$s.audio_display.frame.pending}
    $spectrumGreen=AudioColors-Frame 'AudioColorsSpectrumGreenActualPixels' 1 $audioColorsChosen
    $null=AudioColors-Page;
    $null=AudioColors-Choice 'audioSpectrumScheme' 1;Click 'apply';$null=Wait-State {param($s) !$s.fields.apply_enabled};Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $spectrumBlue=AudioColors-Frame 'AudioColorsSpectrumSchemeChangesActualRgbaWithoutSourceReopen' 1 $audioColorsChosen
    if($spectrumBlue.hash -ceq $spectrumGreen.hash) {throw 'Spectrum scheme Apply did not change actual audio pixels.'}
    $null=AudioColors-Page;$before=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$null=Wait-State {param($s) !$s.confirm}
    if((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $before) {throw 'Declined Restore changed persisted color settings.'}
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes';$s=Wait-State {param($s) !$s.confirm -and !$s.fields.apply_enabled}
    AudioColors-Values $defaults 'Icy Blue' 'Green';$null=Disk-Defaults;Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $null=AudioColors-Frame 'AudioColorsRestoreDefaultsRebuildsNativeMarkersAndPreservesDocument' 1 $defaults
    $null=AudioColors-Page;Click 'cancel';$s=Wait-State {param($s) !$s.open};Srt-Unchanged $s $audioColorsDocument
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0) {throw 'Audio Colors fixture did not close normally.'}
    $final=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($final -join "`n") -cne ($script:audioDisplayEvents -join "`n")) {throw 'Final saved ASS differs from all six source events.'}
    $fixture=Get-Content (Join-Path $outputPath 'fixture-result.txt') -Raw
    if($fixture -notmatch 'STATUS passed' -or $fixture -notmatch 'normal_exit=true') {throw 'Audio Colors report lacks a real successful native fixture shutdown.'}
    $result.normal_exit=$true;$result.status='passed'
}
function Run-AudioColorsUnlisted {
    $result.screenshots=@()
    $null=Wait-State {param($s) !$s.open -and $s.commands_ready -and $s.geometry_ready}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass');Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 6 -and $s.grid.rows.Count -eq 6}
    $document=Srt-Snapshot $s
    $null=Open-Preferences;Text 'mruLimit' '3';Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled}
    $c=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw|ConvertFrom-Json
    if($c.Limits.MRU -ne 3 -or $c.Colour.'Audio Display'.Spectrum -cne 'Icy Blue' -or $c.Colour.'Audio Display'.Waveform -cne 'Green' -or @($c.Audio.'Colour Schemes').Count -ne 1 -or $c.Audio.'Colour Schemes'[0].string -cne 'Green') {throw 'Unrelated native Apply changed an unlisted valid built-in spectrum scheme or its independent catalog.'}
    $s=AudioColors-Page;$null=Ensure-Target 'audioWaveformScheme'
    if(@($s.previews|Where-Object name -ceq 'audioSpectrumScheme')[0].value -cne '-1' -or @($s.previews|Where-Object name -ceq 'audioWaveformScheme')[0].value -cne '0') {throw 'Unlisted spectrum must remain unselected while listed waveform remains selected.'}
    $w=AudioColors-Tree 'Preferences'
    if(@(AudioColors-Nodes $w|Where-Object {(AudioColors-NativeText $_.node) -ceq 'Icy Blue' -and (AudioColors-Visible $_.node $w)}).Count -ne 1) {throw 'Actual native scheme editor did not display its retained unlisted built-in value.'}
    $null=CommandsBar-Capture 'AudioColorsUnlistedBuiltinTextAndUnrelatedApplyPreservation' 'cancel'
    Click 'cancel';$s=Wait-State {param($s) !$s.open};Srt-Unchanged $s $document
    Preferences-Evidence 'AudioColorsUnlistedCatalogPreservesCompleteDocumentAndHistory' $s
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0) {throw 'Unlisted audio scheme fixture did not close normally.'}
    $final=@(Get-Content (Join-Path $outputPath 'final.ass')|Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($final -join "`n") -cne ($script:audioDisplayEvents -join "`n")) {throw 'Unlisted scheme workflow changed final saved source events.'}
    $fixture=Get-Content (Join-Path $outputPath 'fixture-result.txt') -Raw
    if($fixture -notmatch 'STATUS passed' -or $fixture -notmatch 'normal_exit=true') {throw 'Unlisted scheme workflow lacks successful actual native shutdown.'}
    $result.normal_exit=$true;$result.status='passed'
}