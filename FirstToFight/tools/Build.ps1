[CmdletBinding()]
param(
    [string]$Compiler = 'g++',
    [string]$GameExe
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$version = (Get-Content -LiteralPath (Join-Path $root 'VERSION') -Raw).Trim()
$compilerPath = (Get-Command $Compiler -ErrorAction Stop).Source
$machine = (& $compilerPath -dumpmachine | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $machine -notmatch '^i[3-6]86-.*mingw') {
    throw "An x86 MinGW-w64 compiler is required. Found $machine."
}

$build = Join-Path $root 'build'
$release = Join-Path $root 'release'
$staging = Join-Path $build 'package'
$scripts = Join-Path $staging 'scripts'
New-Item -ItemType Directory -Force -Path $scripts,$release | Out-Null
$flags = @('-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror', '-static')
$plugin = Join-Path $scripts 'FirstToFight.FOVFix.asi'
& $compilerPath @flags -shared (Join-Path $root 'src/Plugin.cpp') '-Wl,--dynamicbase,--nxcompat' -o $plugin -luser32
if ($LASTEXITCODE -ne 0) { throw 'Plugin build failed.' }

if ($GameExe) {
    $GameExe = (Resolve-Path -LiteralPath $GameExe).Path
    if ((Get-FileHash -LiteralPath $GameExe).Hash -ne '9171CC06DBBCA27876F68837058C873EF73E45FF8661A1814B31C8B90E41B2AC') {
        throw 'The supplied executable does not match the test fixture build.'
    }
    $test = Join-Path $build 'RuntimeTests.exe'
    $testIni = Join-Path $build 'runtime-test.ini'
    Copy-Item -LiteralPath (Join-Path $root 'tests/live-test.ini') -Destination $testIni -Force
    & $compilerPath @flags -municode (Join-Path $root 'tests/Test.cpp') '-Wl,--image-base,0x10000000,--disable-dynamicbase' -o $test -ld3d9 -luser32
    if ($LASTEXITCODE -ne 0) { throw 'Runtime test build failed.' }
    & $test $GameExe $testIni
    if ($LASTEXITCODE -ne 0) { throw 'Runtime tests failed.' }
}

# Reuse the repository's verified x86 loader and distribute its license with it.
$loaderDir = Join-Path (Split-Path -Parent $root) 'TheRegiment/third-party/Ultimate-ASI-Loader'
$loader = Join-Path $loaderDir 'dinput8.dll'
if ((Get-FileHash -LiteralPath $loader).Hash -ne 'EC2F4824ECA58DD40F425756A4A7CEC77B8E381F21D11D7C846EC4B339B617AB') {
    throw 'Ultimate ASI Loader checksum mismatch.'
}
Copy-Item -LiteralPath $loader -Destination $staging -Force
Copy-Item -LiteralPath (Join-Path $loaderDir 'LICENSE.txt') -Destination (Join-Path $scripts 'ThirteenAG-LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $root 'LICENSE') -Destination (Join-Path $scripts 'LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $root 'config/FirstToFight.FOVFix.ini') -Destination $scripts -Force

$name = "FirstToFight.FOVFix-v$version-preview.zip"
$zip = Join-Path $release $name
$files = 'FirstToFight.FOVFix.asi','FirstToFight.FOVFix.ini','LICENSE.txt','ThirteenAG-LICENSE.txt'
Compress-Archive -LiteralPath (Join-Path $staging 'dinput8.dll'),$scripts -DestinationPath $zip -Force
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead($zip)
try {
    $expected = @('dinput8.dll') + ($files | ForEach-Object { "scripts/$_" })
    $actual = @($archive.Entries | ForEach-Object { $_.FullName.Replace('\', '/') })
    if (Compare-Object $expected $actual) { throw 'ZIP entries differ from the expected package.' }
} finally {
    $archive.Dispose()
}
$hash = (Get-FileHash -LiteralPath $zip).Hash.ToLowerInvariant()
Set-Content -LiteralPath (Join-Path $release 'SHA256SUMS.txt') -Encoding ascii -Value "$hash  $name"
Write-Output $zip

