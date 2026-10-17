# Literal UI oracle, deliberately independent of the localized resource table.
$script:backendLocaleEnglish=@(
    'Use Skia Audio Display (restart required)',
    'Select Skia or the Direct2D mono waveform on the next application start. Apply does not replace the current display or audio session. Requires a GacUI Skia-audio build.',
    'Unavailable in GacUI: the subtitle grid uses GacUI list-view compositions; no GacUI Skia-grid consumer is implemented. The saved wx setting is preserved.',
    'Unavailable in GacUI: this grid uses the GacUI text renderer, not the wx Skia grid. The saved wx ClearType setting is preserved.',
    'Unavailable in this GacUI host: Avisynth provider factories are not registered by GacUI startup. The saved wx down-mixer setting is preserved.',
    'Unavailable in this GacUI host: Avisynth provider factories are not registered by GacUI startup. The saved wx sample-rate setting is preserved.',
    'Unavailable in this Windows GacUI target: PortAudio player and device enumeration are not linked. The saved wx device setting is preserved.',
    'Unavailable in this Windows GacUI target: OSS is not a registered audio player. The saved platform-specific device setting is preserved.',
    'Unavailable as a selector: GacUI parent-composited video directly uses OpenGL renderers. It does not consume the wx renderer-backend option.',
    'Unavailable as a selector: GacUI subtitle overlays require the libass premultiplied-overlay contract. Other subtitle providers are not wired to this lifetime.',
    'Unavailable in this GacUI host: Avisynth provider factories are not registered by GacUI startup. The saved wx compatibility setting is preserved.',
    'Unavailable in this GacUI host: Avisynth provider factories are not registered by GacUI startup. The saved wx runtime-library setting is preserved.',
    'Unavailable in this GacUI host: Avisynth provider factories are not registered by GacUI startup. The saved wx memory-limit setting is preserved.'
)
$script:backendLocaleChinese=@(
    '使用 Skia 音频显示（需要重启）',
    '下次启动应用时选择 Skia 或 Direct2D 单声道波形。应用设置不会替换当前显示或音频会话。需要启用 GacUI Skia 音频支持的构建。',
    'GacUI 中不可用：字幕网格使用 GacUI 列表视图组合，尚未实现 GacUI Skia 网格。保留已保存的 wx 设置。',
    'GacUI 中不可用：此网格使用 GacUI 文本渲染器，而非 wx Skia 网格。保留已保存的 wx ClearType 设置。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 混音器设置。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 采样率设置。',
    '此 Windows GacUI 目标中不可用：未链接 PortAudio 播放器及设备枚举。保留已保存的 wx 设备设置。',
    '此 Windows GacUI 目标中不可用：OSS 不是已注册的音频播放器。保留已保存的平台专用设备设置。',
    '不可作为选择器使用：GacUI 父级组合视频直接使用 OpenGL 渲染器，不使用 wx 渲染后端选项。',
    '不可作为选择器使用：GacUI 字幕叠加要求 libass 预乘叠加契约，其他字幕提供器未接入此生命周期。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 兼容性设置。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 运行库设置。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 内存限制设置。'
)
function BackendLocale-Invariants($s) {
    if(!$s.open -or !$s.layout_ready -or $s.layout.generation -ne $script:backendLocaleGeneration -or $s.layout.selected_page -ne 3 -or $s.backend_locale.pending_mru -cne '15' -or !$s.fields.apply_enabled -or
        $s.fields.audio_skia.enabled -ne $script:backendLocaleCapability -or $s.fields.audio_skia.selected -ne $script:backendLocaleSelected) {throw 'Live locale change lost the same Preferences instance, audio page, pending General MRU draft or capability-bound checkbox state.'}
    if((Srt-Snapshot $s) -cne $script:backendLocaleDocument -or (ConvertTo-Json -InputObject $s.options -Depth 40 -Compress) -cne $script:backendLocaleOptions -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $script:backendLocaleConfig) {throw 'Live locale change altered the baseline document/history, committed options or exact config bytes.'}
}
function BackendLocale-Texts($s,[string[]]$Expected) {
    if($s.backend_locale.texts.Count -ne 13 -or $Expected.Count -ne 13) {throw 'Backend locale requires exactly one caption and twelve actual tooltip labels.'}
    for($i=0;$i -lt 13;$i++) {if($s.backend_locale.texts[$i] -cne $Expected[$i]) {throw "Backend locale actual UI property $i differs from its independent literal oracle."}}
}
function BackendLocale-Capture([string]$Id,[switch]$Tooltip) {
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.capture_native.preferences_attached}
    $title=[string]$(if($Tooltip){$s.backend_locale.tooltip.title}else{$s.targets.cancel.window_title})
    $before=$s.captureDone;$triggers=$s.capture_native.triggers;$keyUps=$s.capture_native.key_ups
    Key 'cancel' $(if($Tooltip){'F9'}else{'F10'})
    $s=Wait-State {param($s) $s.captureDone -eq ($before+1) -and $s.capture_native.triggers -eq ($triggers+1) -and $s.capture_native.key_ups -gt $keyUps -and $s.capture_native.title -ceq $title -and $s.capture_native.source -ceq 'direct2d-final-composition'}
    $source=Join-Path $outputPath "preferences-$($s.captureDone).bmp";$image=$Id+$(if($Tooltip){'Tooltip'}else{''})+'.bmp'
    [IO.File]::Copy($source,(Join-Path $outputPath $image),$false)
    $pixels=[IO.File]::ReadAllBytes($source)
    if($pixels.Length -lt 54 -or $pixels[0] -ne 66 -or $pixels[1] -ne 77 -or [BitConverter]::ToUInt16($pixels,28) -ne 32) {throw 'Backend locale native final composition did not produce a 32-bit BMP.'}
    $width=[BitConverter]::ToInt32($pixels,18);$height=[Math]::Abs([BitConverter]::ToInt32($pixels,22))
    if($width -ne $s.capture_native.width -or $height -ne $s.capture_native.height -or $width -le 0 -or $height -le 0 -or $pixels.Length -ne (54+[int64]$width*$height*4)) {throw 'Backend locale native texture dimensions or pixel bytes differ.'}
    if($Tooltip -and (!$s.backend_locale.tooltip.open -or $s.backend_locale.tooltip.owner -cne 'previewLabel017' -or $s.backend_locale.tooltip.width -ne $width -or $s.backend_locale.tooltip.height -ne $height)) {throw 'Tooltip screenshot must capture the actual visible related popup host owned by the audio backend caption.'}
    $colors=[Collections.Generic.HashSet[uint32]]::new()
    for($i=54;$i -lt $pixels.Length -and $colors.Count -lt 2;$i+=4) {$null=$colors.Add([BitConverter]::ToUInt32($pixels,$i))}
    if($colors.Count -lt 2) {throw 'Backend locale native composition has no usable surface content.'}
    BackendLocale-Invariants $s
    $result.screenshots += [ordered]@{case=$Id;kind=$(if($Tooltip){'tooltip-popup'}else{'preferences'});image=$image;state=$Id+$(if($Tooltip){'TooltipCapture'}else{'PreferencesCapture'})+'.json';width=$width;height=$height;source=$s.capture_native.source;window_title=$title;native_triggers=$s.capture_native.triggers;native_key_ups=$s.capture_native.key_ups}
    $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath $result.screenshots[-1].state) -Encoding utf8NoBOM
    return $s
}
function BackendLocale-Switch([string]$Locale,[string]$Chord,[string[]]$Expected,[string]$Id,[switch]$Capture) {
    $before=Wait-State {param($s) $s.open -and $s.layout_ready};$sequence=$before.backend_locale.sequence
    Key 'cancel' $Chord
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.backend_locale.sequence -eq ($sequence+1) -and $s.backend_locale.locale -ceq $Locale}
    BackendLocale-Invariants $s;BackendLocale-Texts $s $Expected
    if($Capture) {
        $s=BackendLocale-Capture $Id
        $target=Resolve-Target 'backendLocaleCaption'
        $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
        $s=Wait-State {param($s) $s.backend_locale.tooltip.open -and $s.backend_locale.tooltip.owner -ceq 'previewLabel017' -and $s.backend_locale.tooltip.text -ceq $Expected[1]}
        $s=BackendLocale-Capture $Id -Tooltip
        $target=Resolve-Target 'cancel';$null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
        $s=Wait-State {param($s) !$s.backend_locale.tooltip.open -and $s.open -and $s.layout_ready}
    }
    BackendLocale-Invariants $s;BackendLocale-Texts $s $Expected
    Preferences-Evidence $Id $s
    $script:backendLocaleCases += $Id
    return $s
}
function Run-BackendLocale {
    $result.screenshots=@();$script:backendLocaleCases=@()
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready -and $s.backend_locale}
    if(@($initial.PSObject.Properties.Name) -cnotcontains 'spectrum_cache_available' -or $initial.spectrum_cache_available -isnot [bool]) {throw 'Backend locale requires the explicit boolean compiled Skia capability observation.'}
    if($initial.loaded -or $initial.modified -or $initial.draft -or $initial.can_undo -or $initial.can_redo -or $initial.events.Count -ne 0) {throw 'Locale-only scene requires its truthful unloaded, unmodified, history-free document baseline.'}
    $script:backendLocaleDocument=Srt-Snapshot $initial
    $script:backendLocaleOptions=ConvertTo-Json -InputObject $initial.options -Depth 40 -Compress
    $script:backendLocaleConfig=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
    $saved=[string]$initial.backend_locale.saved_locale
    $s=Open-Preferences;Click 'page:general';$null=Ensure-Target 'previewValue006';Text 'previewValue006' '15'
    $s=Wait-State {param($s) $s.backend_locale.pending_mru -ceq '15' -and $s.fields.apply_enabled}
    $script:backendLocaleGeneration=$s.layout.generation;$script:backendLocaleCapability=$initial.spectrum_cache_available;$script:backendLocaleSelected=[bool]$initial.options.audio_skia_enabled
    Click 'page:audio';$null=Ensure-Target 'audioSkiaEnabled'
    $s=Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq 3 -and $s.targets.backendLocaleCaption}
    $restoredTexts=$(if($saved -ceq 'zh-CN'){$script:backendLocaleChinese}else{$script:backendLocaleEnglish})
    BackendLocale-Texts $s $restoredTexts
    $s=BackendLocale-Switch 'en-US' 'Ctrl+Shift+F11' $script:backendLocaleEnglish 'BackendLocaleEnglishNative' -Capture
    $s=BackendLocale-Switch 'zh-CN' 'Ctrl+Shift+F12' $script:backendLocaleChinese 'BackendLocaleChineseNative' -Capture
    $s=BackendLocale-Switch 'fr-FR' 'Ctrl+Alt+Shift+F11' $script:backendLocaleEnglish 'BackendLocaleFallbackNative'
    $s=BackendLocale-Switch $saved 'Ctrl+Alt+Shift+F12' $restoredTexts 'BackendLocaleRestoredNative'
    # Restoration is part of the normal bounded flow, not a failure-path retry.
    Click 'cancel';$s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if($s.backend_locale.locale -cne $saved -or (Srt-Snapshot $s) -cne $script:backendLocaleDocument -or (ConvertTo-Json -InputObject $s.options -Depth 40 -Compress) -cne $script:backendLocaleOptions -or [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $script:backendLocaleConfig) {throw 'Normal Cancel failed to preserve restored locale, baseline document and unchanged committed configuration.'}
    Check-Process;Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Backend locale fixture did not complete normal exit.'}
    if(Test-Path -LiteralPath (Join-Path $outputPath 'final.ass')) {throw 'Unloaded locale-only scene must not claim a saved ASS document.'}
    $result.case_ids=@($script:backendLocaleCases);$result.case_count=$result.case_ids.Count;$result.expected_case_count=4
    $result.initial_locale=$saved;$result.restored_locale=$s.backend_locale.locale;$result.document_baseline='unloaded';$result.status='passed';$result.normal_exit=$true
}
