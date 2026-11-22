[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$BuildDirectory,
    [Parameter(Mandatory)] [ValidatePattern('^\d{1,5}(\.\d{1,5}){2,3}$')] [string]$Version,
    [Parameter(Mandatory)] [string]$VcRedistDirectory,
    [ValidateSet('Release', 'RelWithDebInfo')] [string]$Configuration = 'RelWithDebInfo',
    [string]$CacheDirectory = '.cache/package-win-portable'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (Get-Variable PSNativeCommandUseErrorActionPreference -ErrorAction SilentlyContinue) {
    $PSNativeCommandUseErrorActionPreference = $false
}

$repoRoot = (Resolve-Path "$PSScriptRoot/..").Path
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$redist = (Resolve-Path -LiteralPath $VcRedistDirectory).Path
$cache = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($CacheDirectory)

$buildSettings = @{}
foreach ($line in Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt')) {
    if ($line -match '^([^:#/][^:]*):[^=]+=(.*)$') {
        $buildSettings[$Matches[1]] = $Matches[2]
    }
}
$requiredSettings = @{
    AEGISUB_BUILD_GACUI_HOST = 'ON'
    AEGISUB_BUILD_WX_HOST = 'OFF'
    AEGISUB_GACUI_AUTOMATION_TRIAL = 'OFF'
    AEGISUB_LUAJIT_SHARED = 'ON'
    AEGISUB_MATROSKA_PARSING = 'ON'
    LUA_WITH_LUASOCKET = 'ON'
    VCPKG_APPLOCAL_DEPS = 'ON'
    VCPKG_TARGET_TRIPLET = 'x64-windows-release'
    WITH_FFMS2 = 'ON'
    WITH_GACUI_SKIA_AUDIO = 'ON'
    WITH_HUNSPELL = 'ON'
    WITH_LSMASNATIVE = 'ON'
    WITH_PFFFT = 'ON'
    WITH_TRANSLATION = 'ON'
    WITH_UCHARDET = 'ON'
    WITH_XAUDIO2 = 'ON'
    XAUDIO2_REDIST = 'OFF'
}
foreach ($key in $requiredSettings.Keys) {
    if ($buildSettings[$key] -ne $requiredSettings[$key]) {
        throw "The GacUI portable package requires $key=$($requiredSettings[$key]) in CMakeCache.txt."
    }
}
$runtime = $build
if ($buildSettings.ContainsKey('CMAKE_CONFIGURATION_TYPES')) {
    $runtime = Join-Path $build $Configuration
} elseif ($buildSettings['CMAKE_BUILD_TYPE'] -ne $Configuration) {
    throw "The build directory was configured for $($buildSettings['CMAKE_BUILD_TYPE']), expected $Configuration."
}

$compilerPath = $buildSettings['CMAKE_CXX_COMPILER']
if ($buildSettings['CMAKE_GENERATOR'] -like 'Visual Studio *' -or [string]::IsNullOrWhiteSpace($compilerPath)) {
    # Visual Studio records the compiler selected by MSBuild in its generated platform information.
    $cmakeFiles = Join-Path $build 'CMakeFiles'
    $cacheVersion = $buildSettings['CMAKE_CACHE_MAJOR_VERSION', 'CMAKE_CACHE_MINOR_VERSION', 'CMAKE_CACHE_PATCH_VERSION'] -join '.'
    $compilerRecords = @(Get-ChildItem -LiteralPath $cmakeFiles -Directory -Filter "$cacheVersion*" |
        Where-Object { $_.Name -eq $cacheVersion -or $_.Name -like "$cacheVersion-*" } |
        ForEach-Object { "CMakeFiles/$($_.Name)/CMakeCXXCompiler.cmake" } |
        Where-Object { Test-Path -LiteralPath (Join-Path $build $_) -PathType Leaf })
    $generationInputs = Join-Path $cmakeFiles 'generate.stamp.depend'
    if (Test-Path -LiteralPath $generationInputs -PathType Leaf) {
        # The generation stamp identifies the active record, including version suffixes such as -msvc1.
        $configuredBuild = $buildSettings['CMAKE_CACHEFILE_DIR'] ?? $build
        $dependencies = Get-Content -LiteralPath $generationInputs
        $compilerRecords = @($compilerRecords | Where-Object {
            $dependencies -contains [IO.Path]::Combine($configuredBuild, $_).Replace('\', '/')
        })
    }
    if ($compilerRecords.Count -ne 1) {
        throw "Cannot identify the C++ compiler record for CMake $cacheVersion in $cmakeFiles. Reconfigure and rebuild the release build."
    }
    $entry = Select-String -LiteralPath (Join-Path $build $compilerRecords[0]) -CaseSensitive -List `
        -Pattern '^set\(CMAKE_CXX_COMPILER "([^"]+)"\)$'
    $compilerPath = if ($entry) { $entry.Matches[0].Groups[1].Value }
}
if ([string]::IsNullOrWhiteSpace($compilerPath) -or -not [IO.Path]::IsPathFullyQualified($compilerPath) -or
    -not (Test-Path -LiteralPath $compilerPath -PathType Leaf)) {
    throw 'Cannot locate the C++ compiler recorded by CMake. Reconfigure and rebuild the release build with MSVC.'
}
$msvc = [Diagnostics.FileVersionInfo]::GetVersionInfo($compilerPath)
if ($msvc.OriginalFilename -ne 'CL.EXE') {
    throw 'The GacUI portable package requires an MSVC release build.'
}
$dumpbin = Join-Path (Split-Path -LiteralPath $compilerPath) 'dumpbin.exe'
if (-not (Test-Path -LiteralPath $dumpbin -PathType Leaf)) {
    throw "Cannot locate dumpbin.exe beside the CMake C++ compiler at $compilerPath."
}

$crtDir = @(Get-ChildItem -LiteralPath (Join-Path $redist 'x64') -Directory -Filter 'Microsoft.VC*.CRT')
if ($crtDir.Count -ne 1) {
    throw 'Point VcRedistDirectory to the Visual Studio redist directory containing one x64 Microsoft.VC*.CRT directory.'
}
$crtDlls = @(Get-ChildItem -LiteralPath $crtDir[0].FullName -File -Filter '*.dll')
if (!$crtDlls.Count) {
    throw 'The x64 Microsoft.VC CRT directory contains no DLLs.'
}
foreach ($dll in $crtDlls) {
    $signature = Get-AuthenticodeSignature -LiteralPath $dll.FullName
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch '(?:^|,\s*)O=Microsoft Corporation(?:,|$)') {
        throw "$($dll.Name) must be a signed Microsoft Visual C++ runtime DLL."
    }
    if ($dll.VersionInfo.FileMajorPart -ne 14 -or $dll.VersionInfo.FileMinorPart -lt $msvc.FileMinorPart) {
        throw "$($dll.Name) is too old for the MSVC toolset used for the release build."
    }
}

$packages = Join-Path $build 'gacui-portable'
$destination = Join-Path $packages $Version
if (Test-Path -LiteralPath $destination) {
    throw "Portable package $Version already exists at $destination. Use a new version for a new package."
}
$output = Join-Path $packages (".$Version-" + [guid]::NewGuid().ToString('N'))
$payload = Join-Path $output 'payload'
Push-Location -LiteralPath $repoRoot
try {
    & dotnet build/package-win-portable.cs -- --mode package --build-dir $runtime --output-dir $output `
        --package-name payload --skip-zip --cache-dir $cache --spec build/package-win-gacui.thirdparty.json
    if ($LASTEXITCODE -ne 0) { throw "GacUI payload staging failed with exit code $LASTEXITCODE." }
} finally {
    Pop-Location
}

$crtDlls | Copy-Item -Destination $payload
$null = New-Item -ItemType File -Path (Join-Path $payload 'portable.txt')

$languages = (Get-Content -LiteralPath (Join-Path $repoRoot 'po/LINGUAS') -Raw).Trim() -split '\s+'
foreach ($language in $languages) {
    $locale = "$language/LC_MESSAGES"
    $catalog = Join-Path $build "gacui-locales/$locale/aegisub.mo"
    if (-not (Test-Path -LiteralPath $catalog -PathType Leaf)) {
        throw "Missing the generated GacUI catalog for $language. Build AegisubGac before packaging."
    }
    $target = New-Item -ItemType Directory -Force (Join-Path $payload "locale/$locale")
    Copy-Item -LiteralPath $catalog -Destination $target.FullName
}

# The vcpkg notices come from the same installed triplet as the libraries used by this build.
$ports = @(
    'boost-container', 'boost-locale', 'boost-regex', 'brotli', 'cli11', 'ebml', 'expat',
    'freetype', 'harfbuzz', 'highway', 'hunspell', 'icu', 'libiconv', 'libjpeg-turbo',
    'libpng', 'libwebp', 'matroska', 'pffft', 'pugixml', 'skia', 'stringzilla', 'uchardet', 'zlib'
)
$portRoot = Join-Path $buildSettings['VCPKG_INSTALLED_DIR'] 'x64-windows-release/share'
$portNotices = New-Item -ItemType Directory -Force (Join-Path $payload 'licenses/vcpkg')
foreach ($port in $ports) {
    Copy-Item -LiteralPath (Join-Path $portRoot "$port/copyright") -Destination (Join-Path $portNotices.FullName "$port.txt")
}

# Check both PE imports and the dependencies of the providers loaded at runtime.
& $buildSettings['CMAKE_COMMAND'] "-DPAYLOAD=$payload" "-DCMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND=$dumpbin" `
    -P (Join-Path $repoRoot 'cmake/CheckGacuiPortableImports.cmake')
if ($LASTEXITCODE -ne 0) { throw 'The GacUI portable payload failed the DLL import check.' }

$archiveName = "AegisubGac-$Version-x64-portable.zip"
$archive = Join-Path $output $archiveName
[IO.Compression.ZipFile]::CreateFromDirectory($payload, $archive, [IO.Compression.CompressionLevel]::Optimal, $false)
$hashes = foreach ($file in Get-ChildItem -LiteralPath $payload -File -Recurse | Sort-Object FullName) {
    $relative = [IO.Path]::GetRelativePath($payload, $file.FullName).Replace('\', '/')
    "{0}  {1}" -f (Get-FileHash -LiteralPath $file.FullName).Hash, $relative
}
$hashes | Set-Content -LiteralPath (Join-Path $output 'payload.sha256') -Encoding ascii
[ordered]@{
    PackageVersion = $Version
    Configuration = $Configuration
    VcRuntimeVersion = (Get-Item -LiteralPath (Join-Path $payload 'vcruntime140.dll')).VersionInfo.FileVersionRaw.ToString()
    ArchiveSha256 = (Get-FileHash -LiteralPath $archive).Hash
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'package.json')
[IO.Directory]::Move($output, $destination)
Get-Item -LiteralPath (Join-Path $destination $archiveName)
