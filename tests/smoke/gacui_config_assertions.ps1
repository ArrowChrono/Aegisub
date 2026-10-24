function Has-ExactKey([Collections.IDictionary] $Map, [string] $Key) {
    foreach ($candidate in $Map.Keys) { if ($candidate -is [string] -and [StringComparer]::Ordinal.Equals($candidate, $Key)) { return $true } }
    return $false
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
