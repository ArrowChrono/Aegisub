function Entry-NativeWindow($Sample,$Window) {
    if('native_windows' -cnotin $Sample.state.tools.PSObject.Properties.Name){throw 'Fresh workflow observation omitted its native-window map.'}
    $mapped=@($Sample.state.tools.native_windows|Where-Object window_id -CEQ $Window.windowId)
    if($mapped.Count -ne 1){throw 'Controls window does not identify exactly one native-window mapping in this observation.'}
    $mapping=$mapped[0]
    foreach($field in 'window_id','hwnd','process_id','visible','enabled'){if($field -cnotin $mapping.PSObject.Properties.Name){throw ('Native-window mapping omitted required field '+$field)}}
    if(($mapping.hwnd -isnot [int] -and $mapping.hwnd -isnot [long]) -or $mapping.hwnd -le 0 -or
       ($mapping.process_id -isnot [int] -and $mapping.process_id -isnot [long]) -or $mapping.process_id -ne $session.Process.Id -or
       $mapping.visible -isnot [bool] -or !$mapping.visible -or $mapping.enabled -isnot [bool]){throw 'Mapped workflow window lacks its typed visible current-process native identity.'}
    $hwnd=$session.ValidateOwnedWindow([long]$mapping.hwnd)
    if($hwnd -ne $mapping.hwnd){throw 'Owned-desktop validation changed the mapped native-window identity.'}
    $inventory=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
    $native=@($inventory|Where-Object {$_.Handle -eq $hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible})
    if($native.Count -ne 1 -or $native[0].Enabled -ne $mapping.enabled){throw 'Mapped workflow window differs from the current owned native inventory.'}
    return [pscustomobject]@{hwnd=$hwnd;mapping=$mapping;window=$native[0];inventory=$inventory;client=$session.OwnedClientBounds($hwnd);dpi=$session.OwnedWindowDpi($hwnd)}
}
