#requires -Version 7.2
param(
    [Parameter(Mandatory)] [string] $SmokeExe,
    [Parameter(Mandatory)] [string] $Artifacts,
    [string] $RuntimeProbe
)
$ErrorActionPreference = 'Stop'

# The loader resolves runtimes relative to the executable, independently of cwd.
$run = New-Item -ItemType Directory -Path (Join-Path $Artifacts ([guid]::NewGuid().ToString('N')))
Write-Host "Detached visual tool artifacts: $run"
$smoke = Copy-Item -LiteralPath $SmokeExe -Destination $run -PassThru
$env:PATH = "$((Get-Item -LiteralPath $SmokeExe).DirectoryName);$env:PATH"
if ($RuntimeProbe) {
    $probe = Copy-Item -LiteralPath $RuntimeProbe -Destination $run -PassThru
    $runtime = New-Item -ItemType Directory -Path (Join-Path $run 'runtimes')
    $dll = Join-Path $runtime 'libplacebo.dll'
    if ($env:AEGISUB_SMOKE_LIBPLACEBO_DLL) {
        Copy-Item -LiteralPath $env:AEGISUB_SMOKE_LIBPLACEBO_DLL -Destination $dll
    }
    else {
        $manifest = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../../build/package-win-portable.thirdparty.json') | ConvertFrom-Json
        $url = ($manifest.dependency | Where-Object name -eq 'libplacebo').url
        if ($url -notlike 'https://*') { throw 'Missing libplacebo HTTPS archive in the portable manifest.' }
        $key = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($url)))
        $archive = Join-Path $Artifacts "libplacebo-$key.zip"
        $source = $archive
        if (!(Test-Path -LiteralPath $archive)) {
            $source = Join-Path $run 'libplacebo.zip'
            Invoke-WebRequest -Uri $url -OutFile $source -TimeoutSec 90
        }
        $zip = [IO.Compression.ZipFile]::OpenRead($source)
        try {
            $entry = $zip.GetEntry('bin/libplacebo.dll')
            if (!$entry) { throw "Missing bin/libplacebo.dll in $source" }
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $dll)
        }
        finally { $zip.Dispose() }
        if ($source -ne $archive) { [IO.File]::Move($source, $archive, $true) }
    }
}

Push-Location -LiteralPath $run
try {
    if ($RuntimeProbe) {
        & $probe.FullName
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    & $smoke.FullName
    exit $LASTEXITCODE
}
finally { Pop-Location }
