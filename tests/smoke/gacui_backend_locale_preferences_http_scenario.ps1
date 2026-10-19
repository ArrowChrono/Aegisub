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
    'Video renderer (restart required)',
    'Used on the next application start. Apply does not replace the current renderer.',
    'Apply refreshes subtitle previews with the selected provider.',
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
    '视频渲染器（需要重启）',
    '下次启动应用时生效。应用设置不会替换当前渲染器。',
    '应用设置会使用所选提供器刷新字幕预览。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 兼容性设置。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 运行库设置。',
    '此 GacUI 宿主中不可用：GacUI 启动时未注册 Avisynth 提供器工厂。保留已保存的 wx 内存限制设置。'
)

function BackendLocale-Language($s) {
    $effective=if($UiLanguage -ceq 'zh_CN'){'zh_CN'}else{'en_US'}
    if(!$s.ui_language -or $s.ui_language.requested -cne $UiLanguage -or $s.ui_language.startup -cne $effective -or $s.ui_language.configured -cne $effective) {throw 'Configured, effective and requested startup language do not satisfy the canonical language/fallback contract.'}
}
function BackendLocale-Invariants($s) {
    BackendLocale-Language $s
    if(!$s.open -or !$s.layout_ready -or $s.layout.generation -ne $script:backendLocaleGeneration -or $s.layout.selected_page -ne $script:backendLocalePage -or $s.backend_locale.pending_mru -cne $script:backendLocalePending -or $s.fields.apply_enabled -ne $script:backendLocaleApply -or
        $s.fields.audio_skia.enabled -ne $script:backendLocaleCapability -or $s.fields.audio_skia.selected -ne $script:backendLocaleSelected) {throw 'SDK locale change lost the same Preferences instance, selected page, pending MRU draft or capability-bound checkbox state.'}
    Assert-UiaOwner $s $script:backendLocaleOwner
    if (!$s.fields.subtitle_provider.enabled -or
        (ConvertTo-Json -InputObject $s.fields.subtitle_provider -Depth 4 -Compress) -cne $script:backendLocaleSubtitleProvider) { throw 'SDK locale change altered the available subtitle provider selector, native choice inventory or pending selection.' }
    if((Srt-Snapshot $s) -cne $script:backendLocaleDocument -or (ConvertTo-Json -InputObject $s.options -Depth 40 -Compress) -cne $script:backendLocaleOptions -or $s.backend_locale.committed_mru -ne $script:backendLocaleCommitted -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $script:backendLocaleConfig) {throw 'SDK locale change altered owner history, committed options or exact config bytes.'}
}
function BackendLocale-Texts($s) {
    $expected=$script:backendLocaleTexts
    if($s.backend_locale.texts.Count -ne 14 -or $expected.Count -ne 14) {throw 'Startup locale requires exactly two captions and twelve actual tooltip labels.'}
    for($i=0;$i -lt 14;$i++) {if($s.backend_locale.texts[$i] -cne $expected[$i]) {throw "Startup language actual UI property $i differs from its independent literal oracle."}}
    foreach($key in @('title','apply','cancel','accept','files_label')) {
        if($s.backend_locale.$key -cne $script:backendLocaleLabels[$key]) {throw "Startup language actual $key text differs from its independent XML literal oracle."}
    }
    $choices=if($UiLanguage -ceq 'zh_CN'){@('最大','最大 + 平均')}else{@('Maximum','Maximum + Average')}
    if(($s.backend_locale.waveform_choices -join '|') -cne ($choices -join '|')) {throw 'Native C++ waveform choices do not use the same startup gettext language as XML.'}
}
function BackendLocale-Uia([string] $Action,[string] $Name='',[string] $Value='',[string] $Label='') {
    $script:backendLocaleUiaSequence++
    $window=$script:backendLocaleWindow
    $report=Invoke-IsolatedDesktopUia $window.Handle $window.Text $session.PreferencesDesktopName ("locale-uia-{0:D2}-$Action" -f $script:backendLocaleUiaSequence) $Action $Name $Value $Label
    if(!$report.observation.WindowPatternAvailable -or !$report.observation.IsModal -or !$report.observation.Action.Completed) {throw 'Locale workflow requires the concrete UIA action on an actual modal Preferences window.'}
    if($Action -ceq 'SelectRootTreeItem') {
        $operation=$report.observation.Action
        if($operation.ParentControlType -cne 'ControlType.Tree' -or !$operation.ParentRuntimeId -or !$operation.SelectionTreeRuntimeId -or ($operation.ParentRuntimeId -join ',') -cne ($operation.SelectionTreeRuntimeId -join ',')) {throw 'Root-page UIA selection did not retain its unique actual navigation Tree parent identity.'}
    }
    return $report
}
function BackendLocale-Case([string]$Id,$s) {
    Preferences-Evidence $Id $s
    $script:backendLocaleCases += $Id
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

function BackendLocale-Switch([string]$Locale,[string]$Chord,[string]$Id) {
    $before=Wait-State {param($s) $s.open -and $s.layout_ready};$sequence=$before.backend_locale.sequence
    Key 'cancel' $Chord
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.backend_locale.sequence -eq ($sequence+1) -and $s.backend_locale.locale -ceq $Locale}
    BackendLocale-Invariants $s;BackendLocale-Texts $s
    BackendLocale-Case $Id $s
    return $s
}
function Run-BackendLocale {
    $result.screenshots=@();$script:backendLocaleCases=@();$script:backendLocaleUiaSequence=0
    $script:backendLocaleTexts=if($UiLanguage -ceq 'zh_CN'){$script:backendLocaleChinese}else{$script:backendLocaleEnglish}
    $script:backendLocaleLabels=if($UiLanguage -ceq 'zh_CN'){@{title='偏好';apply='应用';cancel='取消';accept='确定';files_label='文件';general='通用';audio='音频'}}else{@{title='Preferences';apply='Apply';cancel='Cancel';accept='OK';files_label='Files';general='General';audio='Audio'}}
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready -and $s.backend_locale}
    BackendLocale-Language $initial
    if(@($initial.PSObject.Properties.Name) -cnotcontains 'spectrum_cache_available' -or $initial.spectrum_cache_available -isnot [bool]) {throw 'Startup locale requires the explicit boolean compiled Skia capability observation.'}
    if($initial.loaded -or $initial.modified -or $initial.draft -or $initial.can_undo -or $initial.can_redo -or $initial.events.Count -ne 0) {throw 'Locale scene requires its truthful unloaded, unmodified, history-free document baseline.'}
    $script:backendLocaleOwner=$initial
    $script:backendLocaleDocument=Srt-Snapshot $initial
    $script:backendLocaleOptions=ConvertTo-Json -InputObject $initial.options -Depth 40 -Compress
    $script:backendLocaleConfig=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
    $initialConfig=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $script:backendLocaleCommitted=$initial.backend_locale.committed_mru
    if($script:backendLocaleCommitted -ne 16) {throw 'Locale scene requires the unchanged representative initial MRU limit of sixteen.'}
    $saved=[string]$initial.backend_locale.saved_locale
    $expectedSdk=if($UiLanguage -ceq 'zh_CN'){'zh-CN'}else{'en-US'}
    if($saved -cne $expectedSdk -or $initial.backend_locale.locale -cne $expectedSdk) {throw 'Startup gettext language was not mapped to its exact SDK locale.'}
    $s=Open-Preferences
    $session.SelectPreferences();$script:backendLocaleWindow=$session.Windows()[0]
    $null=BackendLocale-Uia 'Select' $script:backendLocaleLabels.general
    $null=BackendLocale-Uia 'SetValue' '' '15' $script:backendLocaleLabels.files_label
    $s=Wait-State {param($s) $s.backend_locale.pending_mru -ceq '15' -and $s.fields.apply_enabled}
    if (!$s.fields.subtitle_provider.enabled -or @($s.fields.subtitle_provider.items | Where-Object { $_ -ceq 'libass' }).Count -ne 1) { throw 'Locale scenario requires an enabled subtitle provider selector with its actual libass choice.' }
    $script:backendLocaleSubtitleProvider=ConvertTo-Json -InputObject $s.fields.subtitle_provider -Depth 4 -Compress
    $script:backendLocaleGeneration=$s.layout.generation;$script:backendLocaleCapability=$initial.spectrum_cache_available;$script:backendLocaleSelected=[bool]$initial.options.audio_skia_enabled
    $script:backendLocalePending='15';$script:backendLocaleApply=$true;$script:backendLocalePage=3
    $null=BackendLocale-Uia 'SelectRootTreeItem' $script:backendLocaleLabels.audio
    $s=Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq 3 -and $s.targets.backendLocaleCaption}
    BackendLocale-Invariants $s;BackendLocale-Texts $s
    $s=BackendLocale-Capture 'BackendLocaleStartupNative'
    $target=Resolve-Target 'backendLocaleCaption';$null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
    $s=Wait-State {param($s) $s.backend_locale.tooltip.open -and $s.backend_locale.tooltip.owner -ceq 'previewLabel017' -and $s.backend_locale.tooltip.text -ceq $script:backendLocaleTexts[1]}
    $s=BackendLocale-Capture 'BackendLocaleStartupNative' -Tooltip
    $target=Resolve-Target 'cancel';$null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
    $s=Wait-State {param($s) !$s.backend_locale.tooltip.open -and $s.open -and $s.layout_ready}
    BackendLocale-Case 'BackendLocaleStartupNative' $s
    $s=BackendLocale-Switch 'en-US' 'Ctrl+Shift+F11' 'BackendLocaleSdkEnglishIsolatedNative'
    $s=BackendLocale-Switch 'zh-CN' 'Ctrl+Shift+F12' 'BackendLocaleSdkChineseIsolatedNative'
    $s=BackendLocale-Switch 'fr-FR' 'Ctrl+Alt+Shift+F11' 'BackendLocaleSdkFallbackIsolatedNative'
    $s=BackendLocale-Switch $saved 'Ctrl+Alt+Shift+F12' 'BackendLocaleSdkRestoredNative'
    $null=BackendLocale-Uia 'Invoke' $script:backendLocaleLabels.apply
    $s=Wait-State {param($s) $s.applied -eq ($initial.applied+1) -and !$s.fields.apply_enabled -and $s.backend_locale.committed_mru -eq 15}
    $expectedConfig=$initialConfig;$expectedConfig.Limits.MRU=15
    $actualConfig=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    if(($actualConfig | ConvertTo-Json -Depth 100 -Compress) -cne ($expectedConfig | ConvertTo-Json -Depth 100 -Compress)) {throw 'Localized UIA Apply changed config outside the single expected MRU key.'}
    $script:backendLocaleConfig=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
    $script:backendLocaleCommitted=15;$script:backendLocaleApply=$false
    BackendLocale-Invariants $s;BackendLocale-Texts $s
    $null=BackendLocale-Uia 'AssertEnabled' $script:backendLocaleLabels.apply 'False'
    BackendLocale-Case 'BackendLocaleApplyNative' $s
    $null=BackendLocale-Uia 'Select' $script:backendLocaleLabels.general
    $null=BackendLocale-Uia 'SetValue' '' '13' $script:backendLocaleLabels.files_label
    $s=Wait-State {param($s) $s.backend_locale.pending_mru -ceq '13' -and $s.fields.apply_enabled -and $s.layout.selected_page -eq 0}
    $script:backendLocalePending='13';$script:backendLocaleApply=$true;$script:backendLocalePage=0
    BackendLocale-Invariants $s;BackendLocale-Texts $s
    $null=BackendLocale-Uia 'Invoke' $script:backendLocaleLabels.cancel
    $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    BackendLocale-Language $s;Assert-UiaOwner $s $script:backendLocaleOwner
    if($s.backend_locale.committed_mru -ne 15 -or $s.applied -ne ($initial.applied+1) -or (ConvertTo-Json -InputObject $s.options -Depth 40 -Compress) -cne $script:backendLocaleOptions -or [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $script:backendLocaleConfig) {throw 'Localized UIA Cancel changed the applied store, unrelated options or transaction count.'}
    BackendLocale-Case 'BackendLocaleCancelNative' $s
    $s=Open-Preferences;$session.SelectPreferences();$script:backendLocaleWindow=$session.Windows()[0]
    $null=BackendLocale-Uia 'Select' $script:backendLocaleLabels.general
    $null=BackendLocale-Uia 'AssertValue' '' '15' $script:backendLocaleLabels.files_label
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and !$s.fields.apply_enabled -and $s.backend_locale.pending_mru -ceq '15'}
    $script:backendLocaleGeneration=$s.layout.generation;$script:backendLocalePending='15';$script:backendLocaleApply=$false
    BackendLocale-Invariants $s;BackendLocale-Texts $s
    BackendLocale-Case 'BackendLocaleReopenNative' $s
    $null=BackendLocale-Uia 'Invoke' $script:backendLocaleLabels.cancel
    $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Assert-UiaOwner $s $script:backendLocaleOwner
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $script:backendLocaleConfig) {throw 'Reopened localized Cancel changed exact applied config bytes.'}
    Check-Process;Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Startup locale fixture did not complete normal exit.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $script:backendLocaleConfig) {throw 'Normal runtime shutdown changed the exact applied config bytes.'}
    if(Test-Path -LiteralPath (Join-Path $outputPath 'final.ass')) {throw 'Unloaded startup locale scene must not claim a saved ASS document.'}
    $result.case_ids=@($script:backendLocaleCases);$result.case_count=$result.case_ids.Count;$result.expected_case_count=8
    $result.requested_language=$UiLanguage;$result.effective_language=$s.ui_language.startup;$result.uia_operations=$script:backendLocaleUiaSequence
    $result.initial_locale=$saved;$result.restored_locale=$s.backend_locale.locale;$result.document_baseline='unloaded';$result.status='passed';$result.normal_exit=$true
}
