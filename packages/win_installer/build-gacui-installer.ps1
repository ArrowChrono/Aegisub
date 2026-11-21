[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$BuildDirectory,
    [Parameter(Mandatory)] [ValidatePattern('^\d{1,5}(\.\d{1,5}){2,3}$')] [string]$Version,
    [Parameter(Mandatory)] [string]$InnoCompiler,
    [Parameter(Mandatory)] [string]$VcRedist,
    [ValidateSet('Release', 'RelWithDebInfo')] [string]$Configuration = 'RelWithDebInfo',
    [string]$CacheDirectory = '.cache/package-win-portable'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (Get-Variable PSNativeCommandUseErrorActionPreference -ErrorAction SilentlyContinue) {
    $PSNativeCommandUseErrorActionPreference = $false
}

$repoRoot = (Resolve-Path "$PSScriptRoot/../..").Path
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$compiler = (Resolve-Path -LiteralPath $InnoCompiler).Path
$redist = (Resolve-Path -LiteralPath $VcRedist).Path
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
        throw "GacUI installer requires $key=$($requiredSettings[$key]) in CMakeCache.txt."
    }
}
$runtime = $build
if ($buildSettings.ContainsKey('CMAKE_CONFIGURATION_TYPES')) {
    $runtime = Join-Path $build $Configuration
} elseif ($buildSettings['CMAKE_BUILD_TYPE'] -ne $Configuration) {
    throw "The build directory was configured for $($buildSettings['CMAKE_BUILD_TYPE']), expected $Configuration."
}

$redistInfo = [Diagnostics.FileVersionInfo]::GetVersionInfo($redist)
$redistSignature = Get-AuthenticodeSignature -LiteralPath $redist
if ($redistSignature.Status -ne 'Valid' -or
    $redistSignature.SignerCertificate.GetNameInfo('SimpleName', $false) -ne 'Microsoft Corporation' -or
    $redistInfo.OriginalFilename -ne 'VC_redist.x64.exe' -or $redistInfo.FileMajorPart -ne 14) {
    throw 'Use a signed Microsoft Visual C++ v14 x64 Redistributable from the release toolchain.'
}
$msvc = [Diagnostics.FileVersionInfo]::GetVersionInfo($buildSettings['CMAKE_CXX_COMPILER'])
if ($msvc.OriginalFilename -ne 'CL.EXE' -or $redistInfo.FileMinorPart -lt $msvc.FileMinorPart) {
    throw 'The VC++ Redistributable must cover the MSVC toolset used for the release build.'
}
$redistVersion = $redistInfo.FileVersionRaw.ToString()

$packages = Join-Path $build 'gacui-installer'
$destination = Join-Path $packages $Version
if (Test-Path -LiteralPath $destination) {
    throw "Installer $Version already exists at $destination. Use a new version for a new package."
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
$dumpbin = Join-Path (Split-Path $buildSettings['CMAKE_CXX_COMPILER']) 'dumpbin.exe'
& $buildSettings['CMAKE_COMMAND'] "-DPAYLOAD=$payload" "-DCMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND=$dumpbin" `
    -P (Join-Path $PSScriptRoot 'check-gacui-installer-imports.cmake')
if ($LASTEXITCODE -ne 0) { throw 'The GacUI installer payload has unresolved DLL imports.' }

$setup = Join-Path $PSScriptRoot 'aegisub-gacui-x64.iss'
& $compiler "/DPayloadDir=$payload" "/DPackageVersion=$Version" "/DVcRedist=$redist" `
    "/DVcRedistVersion=$redistVersion" "/O$output" $setup
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed with exit code $LASTEXITCODE." }

$installer = Join-Path $output "AegisubGac-$Version-x64-Setup.exe"
$hashes = foreach ($file in Get-ChildItem -LiteralPath $payload -File -Recurse | Sort-Object FullName) {
    $relative = [IO.Path]::GetRelativePath($payload, $file.FullName).Replace('\', '/')
    "{0}  {1}" -f (Get-FileHash -LiteralPath $file.FullName).Hash, $relative
}
$hashes | Set-Content -LiteralPath (Join-Path $output 'payload.sha256') -Encoding ascii
[ordered]@{
    PackageVersion = $Version
    Configuration = $Configuration
    VcRedistVersion = $redistVersion
    VcRedistSha256 = (Get-FileHash -LiteralPath $redist).Hash
    InstallerSha256 = (Get-FileHash -LiteralPath $installer).Hash
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'installer.json')
[IO.Directory]::Move($output, $destination)
Get-Item -LiteralPath (Join-Path $destination (Split-Path $installer -Leaf))
