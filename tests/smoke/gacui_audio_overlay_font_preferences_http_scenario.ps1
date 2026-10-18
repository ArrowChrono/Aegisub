if ($AudioOverlayFont) {
    # Reuse the representative real stereo fixture, not a synthetic renderer seam.
    $generator=Get-Content -LiteralPath 'tests/smoke/gacui_audio_parameters_preferences_http_scenario.ps1' -Raw
    $generator=$generator.Substring(0,$generator.IndexOf('function AudioParameters-Case')).Replace('if ($AudioParameters)', 'if ($AudioOverlayFont)')
    Invoke-Expression $generator
    $script:audioOverlayEvents=@($script:audioParametersEvents)
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    # This font workflow does not use the fixture's extra command buttons.
    # Seed their independent default so Restore keeps the same audio texture
    # geometry for exact glyph-byte comparison; resize is tested separately.
    $config.Subtitle['Edit Box']['Command Buttons'].Enabled=$false
    $config.Audio.Karaoke=@{'Font Face'='Verdana';'Font Size'=9}
    $config.Audio.Display.Draw['Cursor Time']=$true
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
function AudioOverlay-Case([string]$Id,$State,$Data=$null) {
    if($Id -cnotmatch '^AudioOverlay[A-Za-z0-9]+$' -or $Id -cin $script:audioOverlayCases) {throw 'Audio overlay case IDs must be unique and report safe.'}
    $script:audioOverlayCases += $Id
    $State | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    if($null -ne $Data) {$Data | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'Data.json')) -Encoding utf8NoBOM}
    $result.assertions += $Id
}
function AudioOverlay-Page {
    $null=Open-Preferences;Click 'page:audio'
    return Ensure-Target 'audioOverlayFontSize'
}
function AudioOverlay-Set([string]$Face,[string]$Size) {
    Text 'audioOverlayFontFace' $Face;Text 'audioOverlayFontSize' $Size
    return Wait-State {param($s) $s.open -and $s.fields.audio_overlay_size.text -ceq $Size -and @($s.previews | Where-Object name -ceq 'audioOverlayFontFace')[0].value -ceq $Face}
}
function AudioOverlay-Values($s,[string]$Face,[int]$Size,[switch]$Disk) {
    if($s.options.audio_overlay_font_face -cne $Face -or $s.options.audio_overlay_font_size -ne $Size) {throw 'Actual overlay options differ from independent font literals.'}
    if($Disk) {
        $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
        if($config.Audio.Karaoke['Font Face'] -cne $Face -or $config.Audio.Karaoke['Font Size'] -ne $Size) {throw 'Persisted overlay font differs from independent literals.'}
    }
}
function AudioOverlay-WithoutFont([string]$Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    if($config.Audio.ContainsKey('Karaoke')) {$null=$config.Audio.Karaoke.Remove('Font Face');$null=$config.Audio.Karaoke.Remove('Font Size');if(!$config.Audio.Karaoke.Count){$null=$config.Audio.Remove('Karaoke')}}
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function AudioOverlay-Owner($s) {
    return [ordered]@{document=(AudioParameters-Owner $s);video=@($s.video.frame,$s.video.requested,$s.video.source_generation);viewport=@($s.audio_display.start,$s.audio_display.end,$s.audio_display.zoom);range=$s.audio_display.range;contexts=$s.audio_display.contexts;audio_factory=$s.audio_factory;audio_generation=$s.advanced_media_runtime.audio_generation;audio_provider=$s.audio_playback.provider} | ConvertTo-Json -Depth 40 -Compress
}
function AudioOverlay-Unchanged($s,[string]$Expected) {
    $actual=AudioOverlay-Owner $s
    if($actual -cne $Expected) {
        [ordered]@{expected=($Expected|ConvertFrom-Json);actual=($actual|ConvertFrom-Json)} | ConvertTo-Json -Depth 50 | Set-Content (Join-Path $outputPath ('AudioOverlayOwnerMismatch'+$script:requestNumber+'.json')) -Encoding utf8NoBOM
        throw 'Overlay font edit changed committed ASS, staged invalid fields/caret, selection/history, video position, audio viewport/range or decoder/player identity.'
    }
}
function AudioOverlay-Move {
    $t=Resolve-Target 'audioDisplay';$b=$t.target.bounds
    $x=[int]($b.x1+($b.x2-$b.x1)*0.42);$y=[int]($b.y1+($b.y2-$b.y1)*0.65)
    $null=Request 'IO' $t.id "!MouseMove:$x,$y"
    return Wait-State {param($s) $(if($AudioOverlayNative){$s.audio_display.native_text.cursor_drawn}else{$s.audio_display.frame.cursor -and !$s.audio_display.frame.cursor.playback})}
}
function AudioOverlay-Pixels([string]$Id,[string]$Face,[int]$Size) {
    $null=AudioOverlay-Move
    $s=Wait-State {param($s) $(if($AudioOverlayNative){$s.audio_display.native_text.draw_count -gt 0 -and $s.audio_display.native_text.face -ceq $Face}else{$s.audio_display.frame -and !$s.audio_display.frame.pending -and $s.audio_display.frame.drawn -eq $s.audio_display.frame.revision -and $s.audio_display.frame.tiles -gt 0 -and $s.audio_display.frame.text_face -ceq $Face})}
    $s=CommandsBar-Capture $Id 'body'
    AudioOverlay-Values $s $Face $Size
    $text=if($AudioOverlayNative){$s.audio_display.native_text}else{$s.audio_display.frame}
    $scale=if($AudioOverlayNative){[double]$text.scale_y}else{[double]$text.scale}
    $em=[Math]::Clamp($Size*96.0/72.0*$scale,4.0,256.0)
    $actual=if($AudioOverlayNative){[double]$text.size*$scale}else{[double]$text.text_size}
    if([Math]::Abs($actual-$em) -gt 0.02) {throw 'Actual drawing consumer em does not match point-to-device conversion and the bounded presenter range.'}
    $bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath ('preferences-'+$s.captureDone+'.bmp')))
    $width=[BitConverter]::ToInt32($bytes,18);$signedHeight=[BitConverter]::ToInt32($bytes,22);$height=[Math]::Abs($signedHeight)
    $b=$s.targets.audioDisplay.bounds;$sx=$width/[double]$s.capture_size[0];$sy=$height/[double]$s.capture_size[1]
    $left=[int][Math]::Round($b.x1*$sx);$top=[int][Math]::Round($b.y1*$sy)
    $right=[int][Math]::Round($b.x2*$sx);$bottom=[int][Math]::Round($b.y2*$sy)
    $timeline=if($AudioOverlayNative){22*$sy}else{[double]$text.timeline_height}
    $regions=@(@{name='ruler';x1=$left+4;x2=$right-4;y1=$top+1;y2=$top+[int][Math]::Floor($timeline)-[int][Math]::Ceiling(7*$scale)},@{name='cursor';x1=$left+2;x2=$right-2;y1=$top+[int][Math]::Ceiling($timeline)+1;y2=[Math]::Min($bottom-1,$top+[int][Math]::Ceiling($timeline)+[int][Math]::Ceiling($em*1.5)+5)})
    # Do not let the stable white cursor/inactive-marker strokes masquerade as
    # glyph height or make a size-dependent ROI look like a text-rendering change.
    $excludedColumns=[Collections.Generic.HashSet[int]]::new()
    if(!$AudioOverlayNative) {
        $strokes=@(@{x=$text.cursor.x;width=1})+@($text.markers)
        foreach($stroke in $strokes) {
            $center=$left+[int][Math]::Floor($stroke.x)
            for($x=$center-[int]$stroke.width-2;$x -le $center+[int]$stroke.width+2;$x++) {$null=$excludedColumns.Add($x)}
        }
    }
    $measurements=@{}
    foreach($r in $regions) {
        $glyphs=[Collections.Generic.List[byte]]::new();$minX=$right;$maxX=-1;$minY=$bottom;$maxY=-1;$count=0;$segments=@{unfocused=0;focused=0;neutral=0}
        for($y=$r.y1;$y -lt $r.y2;$y++) {for($x=$r.x1;$x -lt $r.x2;$x++) {
            if($x -lt 0 -or $y -lt 0 -or $x -ge $width -or $y -ge $height) {throw 'Overlay ROI escaped the actual final-composition texture.'}
            $row=if($signedHeight -lt 0){$y}else{$height-1-$y};$offset=54+($row*$width+$x)*4
            $blue=[int]$bytes[$offset];$green=[int]$bytes[$offset+1];$red=[int]$bytes[$offset+2]
            # The independent Green/UI foreground is (0,200,0); after real
            # audio-button focus UI Focused is (50,255,50), both over (0,10,0).
            # Require >=60% coverage on one of those two exact AA segments,
            # not an arbitrary bright-green pixel. Keep cursor text neutral.
            $segment='neutral'
            $isGlyph=if($r.name -ceq 'ruler' -and !$AudioOverlayNative) {
                $unfocused=$red -le 2 -and $blue -le 2 -and $green -ge 124 -and $green -le 202
                $focused=$red -ge 30 -and $red -le 52 -and [Math]::Abs($red-$blue) -le 2 -and [Math]::Abs($green-(10+245.0*$red/50.0)) -le 5
                $segment=if($unfocused){'unfocused'}else{'focused'}
                $unfocused -or $focused
            } else {
                $red -ge 180 -and $green -ge 180 -and $blue -ge 180 -and ([Math]::Max($red,[Math]::Max($green,$blue))-[Math]::Min($red,[Math]::Min($green,$blue))) -le 45
            }
            if(!($r.name -ceq 'cursor' -and $excludedColumns.Contains($x)) -and $isGlyph) {
                $count++;$segments[$segment]++;$minX=[Math]::Min($minX,$x);$maxX=[Math]::Max($maxX,$x);$minY=[Math]::Min($minY,$y);$maxY=[Math]::Max($maxY,$y)
                $glyphs.AddRange([BitConverter]::GetBytes([int]($x-$left)));$glyphs.AddRange([BitConverter]::GetBytes([int]($y-$top)));$glyphs.Add([byte]$red);$glyphs.Add([byte]$green);$glyphs.Add([byte]$blue)
            }
        }}
        if($count -lt 10) {throw 'Actual final native ruler/cursor region has insufficient independently detected bright glyph pixels.'}
        $measurements[$r.name]=@{count=$count;palette_segments=$segments;bounds=@(($minX-$left),($minY-$top),($maxX-$left+1),($maxY-$top+1));hash=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($glyphs.ToArray()));roi=@($r.x1,$r.y1,$r.x2,$r.y2)}
    }
    if($AudioOverlayNative) {
        $c=$text.cursor
        if($c.Count -ne 4 -or $c[2] -le $c[0] -or $c[3] -le $c[1] -or [Math]::Abs($c[1]-24) -gt 0.1) {throw 'Measured DirectWrite cursor layout lost the fixed body-top anchor.'}
        if($Size -lt 100 -and ($c[0] -lt 1.9 -or $c[2] -gt ($s.audio_display.width-1.9))) {throw 'Measured native cursor text no longer respects the existing two-DIP client clamp.'}
    }
    [ordered]@{image=('preferences-'+$s.captureDone+'.bmp');backend=$(if($AudioOverlayNative){'DirectWrite'}else{'Skia'});face=$Face;points=$Size;device_em=$actual;owner_focus=$s.focus;regions=$measurements} | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath ($Id+'Pixels.json')) -Encoding utf8NoBOM
    AudioOverlay-Case $Id $s $measurements
    return @{state=$s;ruler=$measurements.ruler;cursor=$measurements.cursor}
}
function AudioOverlay-Apply([string]$Face,[int]$Size,[string]$Owner) {
    $null=AudioOverlay-Page;$before=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioOverlay-Set $Face ([string]$Size);Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.audio_overlay_font_face -ceq $Face -and $s.options.audio_overlay_font_size -eq $Size}
    AudioOverlay-Values $s $Face $Size -Disk;AudioOverlay-Unchanged $s $Owner
    $after=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    if((AudioOverlay-WithoutFont $after) -cne (AudioOverlay-WithoutFont $before)) {
        [IO.File]::WriteAllText((Join-Path $outputPath ('AudioOverlayApplyBefore'+$script:requestNumber+'.json')),$before)
        [IO.File]::WriteAllText((Join-Path $outputPath ('AudioOverlayApplyAfter'+$script:requestNumber+'.json')),$after)
        throw 'Font Apply changed outside its exact two existing option keys.'
    }
    Click 'cancel';$s=Wait-State {param($s) !$s.open};AudioOverlay-Unchanged $s $Owner
    return $s
}
function Run-AudioOverlayFont {
    $result.screenshots=@();$script:audioOverlayCases=@()
    $null=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass');Click 'fileAccept';$null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    $s=AudioPlayback-OpenMedia 'audioMenu' 'audioOpen' 'media-fixture/stereo.wav'
    if($s.audio_playback.rate -ne 48000 -or $s.audio_playback.samples -ne 2880000) {throw 'Representative sixty-second stereo PCM metadata differs.'}
    if($s.audio_factory.source_creations -lt 1 -or $s.audio_factory.player_creations -lt 1 -or $s.advanced_media_runtime.audio_generation -lt 1) {throw 'Real audio provider/player observation must be active and nonzero before preservation assertions.'}
    # Opening real media updates the existing in-memory Last/Audio directory.
    # Finish that preparation through native unmodified OK before the exact
    # two-key font transaction baseline; do not exclude the directory key.
    $null=Open-Preferences;Click 'accept';$s=Wait-State {param($s) !$s.open}
    AudioOverlay-Values $s 'Verdana' 9 -Disk
    $preparedConfig=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if($preparedConfig.Path.Last.Audio -cne (Join-Path $outputPath 'media-fixture')) {throw 'Native unmodified OK did not persist the actual prepared media directory.'}
    $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'AudioOverlayPreparedMediaAndNoOpOk.json') -Encoding utf8NoBOM
    Click 'gridRow2';Native-Click 'gridRow0' 'Left' 'ctrl';$null=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0,2'}
    Text 'start' '0:01:05.00';Text 'actor' 'Pending overlay actor Ω😀';Text 'effect' 'Pending overlay effect é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Home';Key 'body' @('Right','Shift+Right')
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:01:05.00' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,1,0,2'};$owner=AudioOverlay-Owner $s
    $baselineGlyphs=AudioOverlay-Pixels 'AudioOverlayDefaultVerdanaNinePointNativeGlyphs' 'Verdana' 9
    $null=AudioOverlay-Page;$disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    foreach($invalid in @('0','-1','10001','1.5','１２','Ω')) {
        Text 'audioOverlayFontSize' $invalid;$s=Wait-State {param($s) $s.fields.audio_overlay_size.text -ceq $invalid -and !$s.fields.audio_overlay_size.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        AudioOverlay-Values $s 'Verdana' 9;AudioOverlay-Unchanged $s $owner
    }
    foreach($valid in @('1','10000')) {Text 'audioOverlayFontSize' $valid;$s=Wait-State {param($s) $s.fields.audio_overlay_size.valid -and $s.fields.accept_enabled -and $s.fields.apply_enabled};AudioOverlay-Values $s 'Verdana' 9}
    if((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $disk) {throw 'Pending invalid/boundary font sizes changed persistent bytes.'}
    AudioOverlay-Case 'AudioOverlayNativeIntegerValidationAndInclusiveBounds' $s
    $null=AudioOverlay-Set 'Courier New' '17';Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $cancel=AudioOverlay-Pixels 'AudioOverlayCancelPreservesBothNativeGlyphRegions' 'Verdana' 9
    if($cancel.ruler.hash -cne $baselineGlyphs.ruler.hash -or $cancel.cursor.hash -cne $baselineGlyphs.cursor.hash) {throw 'Cancel altered actual ruler or cursor glyph pixels.'}
    $null=AudioOverlay-Apply 'Courier New' 9 $owner
    $face=AudioOverlay-Pixels 'AudioOverlayFaceOnlyApplyChangesBothNativeGlyphRegions' 'Courier New' 9
    if($face.ruler.hash -ceq $baselineGlyphs.ruler.hash -or $face.cursor.hash -ceq $baselineGlyphs.cursor.hash) {throw 'Face-only Apply did not change both final native text regions.'}
    $null=AudioOverlay-Apply 'Courier New' 17 $owner
    $size=AudioOverlay-Pixels 'AudioOverlaySizeOnlyApplyChangesBothNativeGlyphRegions' 'Courier New' 17
    if($size.ruler.hash -ceq $face.ruler.hash -or $size.cursor.hash -ceq $face.cursor.hash -or ($size.cursor.bounds[3]-$size.cursor.bounds[1]) -le ($face.cursor.bounds[3]-$face.cursor.bounds[1])) {throw 'Size-only Apply did not enlarge actual cursor glyphs and change fixed-height ruler glyphs.'}
    $null=AudioOverlay-Page;$null=AudioOverlay-Set 'Segoe UI' '13';Click 'accept';$s=Wait-State {param($s) !$s.open};AudioOverlay-Unchanged $s $owner;AudioOverlay-Values $s 'Segoe UI' 13 -Disk
    $null=AudioOverlay-Pixels 'AudioOverlayOkCommitsNativeConsumerFontWithoutOwnerMutation' 'Segoe UI' 13
    $null=AudioOverlay-Page;AudioOverlay-Values (Wait-State {param($s) $s.open}) 'Segoe UI' 13 -Disk
    $null=AudioOverlay-Set 'Courier New' '22';Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm -and $s.fields.apply_enabled -and $s.fields.audio_overlay_size.text -ceq '22'}
    AudioOverlay-Values $s 'Segoe UI' 13 -Disk;AudioOverlay-Unchanged $s $owner;AudioOverlay-Case 'AudioOverlayRestoreNoPreservesPendingFontDraft' $s
    $scope=Without-LiveOptions (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes';$s=Wait-State {param($s) !$s.confirm -and !$s.fields.apply_enabled}
    AudioOverlay-Values $s 'Verdana' 9 -Disk
    Hotkeys-DefaultOracle $s
    # Restore intentionally replaces hotkeys. Keep the field and compare its
    # complete order-independent binding multiset to the independent source
    # oracle, while every other owner field retains the original baseline.
    $defaultRows=Hotkeys-JsonRows ([IO.File]::ReadAllText((Join-Path $repo 'src/libresrc/default_hotkey.json')))
    $defaultRows += ,@('GacUI','gacui/edit/apply','Ctrl-Enter')
    $defaultRows += ,@('GacUI','edit/redo','Ctrl-Shift-Z')
    $expectedRestoreOwner=$owner | ConvertFrom-Json -AsHashtable
    $actualRestoreOwner=(AudioOverlay-Owner $s) | ConvertFrom-Json -AsHashtable
    $expectedRestoreDocument=$expectedRestoreOwner.document | ConvertFrom-Json -AsHashtable
    $actualRestoreDocument=$actualRestoreOwner.document | ConvertFrom-Json -AsHashtable
    $expectedRestoreDocument.hotkeys=Hotkeys-Normalized $defaultRows
    $actualRestoreDocument.hotkeys=Hotkeys-Normalized $actualRestoreDocument.hotkeys
    $expectedRestoreOwner.document=$expectedRestoreDocument | ConvertTo-Json -Depth 40 -Compress
    $actualRestoreOwner.document=$actualRestoreDocument | ConvertTo-Json -Depth 40 -Compress
    if(($expectedRestoreOwner | ConvertTo-Json -Depth 50 -Compress) -cne ($actualRestoreOwner | ConvertTo-Json -Depth 50 -Compress)) {
        [ordered]@{expected=$expectedRestoreOwner;actual=$actualRestoreOwner} | ConvertTo-Json -Depth 50 | Set-Content (Join-Path $outputPath 'AudioOverlayRestoreOwnerMismatch.json') -Encoding utf8NoBOM
        throw 'Restore changed an owner field beyond the independently verified default hotkey map.'
    }
    $owner=AudioOverlay-Owner $s
    if((Without-LiveOptions (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)) -cne $scope) {throw 'Immediate Restore exceeded the exact editable option set.'}
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $restored=AudioOverlay-Pixels 'AudioOverlayRestoreYesThenCancelRetainsDefaultNativeGlyphs' 'Verdana' 9
    if($restored.ruler.hash -cne $baselineGlyphs.ruler.hash -or $restored.cursor.hash -cne $baselineGlyphs.cursor.hash) {throw 'Immediate Restore did not reproduce default ruler/cursor glyphs.'}
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft};Click 'audioPlay';$playing=Wait-State {param($s) $s.audio_playback.playing -and $s.audio_playback.current -gt 48000}
    Text 'start' '0:01:05.00';Text 'actor' 'Playing overlay actor Ω😀';$playing=Wait-State {param($s) $s.draft -and $s.audio_playback.playing -and $s.owner_fields.start -ceq '0:01:05.00' -and $s.owner_fields.actor -ceq 'Playing overlay actor Ω😀'};$playingOwner=AudioOverlay-Owner $playing
    $null=AudioOverlay-Page;$null=AudioOverlay-Set 'Courier New' '17';Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.audio_overlay_font_face -ceq 'Courier New' -and $s.options.audio_overlay_font_size -eq 17 -and $s.audio_playback.playing -and $s.audio_playback.id -eq $playing.audio_playback.id -and $s.audio_playback.current -gt $playing.audio_playback.current}
    AudioOverlay-Unchanged $s $playingOwner;AudioOverlay-Case 'AudioOverlayApplyWhilePlayingPreservesSeekAndPlayerIdentities' $s @($playing.audio_playback,$s.audio_playback)
    Click 'cancel';$null=Wait-State {param($s) !$s.open};Click 'audioStop';$null=Wait-State {param($s) !$s.audio_playback.playing}
    $s=Wait-State {param($s) !$s.open};$session.ResizeCommandsBarOwner(1100,960,[string]$s.targets.body.window_title)
    $null=Wait-State {param($s) $s.capture_size[0] -ge 1000 -and $s.capture_size[0] -lt 1150}
    $null=AudioOverlay-Pixels 'AudioOverlayResizeKeepsCurrentFontAtActualNativeDrawEntry' 'Courier New' 17
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft};Click 'finish'
    if($session.WaitForExit(5000) -ne 0) {throw 'Audio overlay fixture did not close normally.'}
    $final=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($final -join "`n") -cne ($script:audioOverlayEvents -join "`n")) {throw 'Font workflow changed complete representative source ASS events.'}
    $fixture=Get-Content (Join-Path $outputPath 'fixture-result.txt') -Raw
    if($fixture -notmatch 'STATUS passed' -or $fixture -notmatch 'normal_exit=true') {throw 'Audio font report lacks actual successful native shutdown.'}
    $result.case_ids=@($script:audioOverlayCases);$result.case_count=$script:audioOverlayCases.Count;$result.expected_case_count=10
    if($result.case_count -ne 10 -or $result.assertions.Count -ne 10) {throw 'Audio overlay report omitted an independently named behavior case.'}
    $result.normal_exit=$true;$result.status='passed'
}
