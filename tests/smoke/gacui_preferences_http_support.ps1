function Use-PreferencesCaptureBitmap([string] $Path, [scriptblock] $Action) {
    Add-Type -AssemblyName System.Drawing
    # GDI+ filename APIs can reject long artifact paths.
    $stream = [IO.File]::OpenRead($Path)
    try {
        $bitmap = [Drawing.Bitmap]::new($stream)
        try {
            & $Action $bitmap
        } finally {
            $bitmap.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

function Preferences-EvidenceFile([string] $Id) {
    return 'evidence/'+$Id+'.json'
}
function Preferences-Evidence([string] $Id,$State) {
    $file=Join-Path $outputPath (Preferences-EvidenceFile $Id)
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file))
    $State | ConvertTo-Json -Depth 40 | Set-Content $file -Encoding utf8NoBOM
    $result.assertions += $Id
}
function Preferences-ConfigDiff([string] $Before,[string] $After) {
    $changes=[Collections.Generic.List[object]]::new()
    $compare={
        param($Left,$Right,[string] $Path,[bool] $LeftPresent=$true,[bool] $RightPresent=$true)
        $leftType=if(!$LeftPresent) {'missing'} elseif($null -eq $Left) {'null'} else {$Left.GetType().FullName}
        $rightType=if(!$RightPresent) {'missing'} elseif($null -eq $Right) {'null'} else {$Right.GetType().FullName}
        if($LeftPresent -and $RightPresent -and $Left -is [Collections.IDictionary] -and $Right -is [Collections.IDictionary]) {
            $keys=@(@($Left.Keys)+@($Right.Keys) | Sort-Object -Unique)
            foreach($key in $keys) {
                $child=$Path+'/'+([string]$key).Replace('~','~0').Replace('/','~1')
                & $compare $Left[$key] $Right[$key] $child $Left.Contains($key) $Right.Contains($key)
            }
        } elseif($LeftPresent -and $RightPresent -and $Left -is [Array] -and $Right -is [Array]) {
            $count=[Math]::Max($Left.Count,$Right.Count)
            for($i=0;$i -lt $count;$i++) {
                & $compare $(if($i -lt $Left.Count) {$Left[$i]} else {$null}) $(if($i -lt $Right.Count) {$Right[$i]} else {$null}) ($Path+'/'+$i) ($i -lt $Left.Count) ($i -lt $Right.Count)
            }
        } elseif($leftType -cne $rightType -or ($Left -is [string] -and $Left -cne $Right) -or ($Left -isnot [string] -and $Left -ne $Right)) {
            $changes.Add([ordered]@{path=$Path;before_present=$LeftPresent;after_present=$RightPresent;before_type=$leftType;after_type=$rightType;before_value=$Left;after_value=$Right})
        }
    }
    $left=$Before | ConvertFrom-Json -AsHashtable
    $right=$After | ConvertFrom-Json -AsHashtable
    & $compare $left $right ''
    return ,$changes.ToArray()
}
