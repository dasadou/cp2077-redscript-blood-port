# Configures and builds everything, then runs the tests.
#
#   .\build.bat                # Release, build + run tests
#   .\build.bat -Configuration Debug
#   .\build.bat -NoRun         # build only

[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug')]
    [string] $Configuration = 'Release',
    [switch] $NoRun,
    [switch] $Clean,
    [switch] $Install,
    [string] $GameDir = 'C:\Games\Cyberpunk_2077'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$CMake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $CMake) {
    if (Test-Path 'C:\Program Files\CMake\bin\cmake.exe') {
        $CMake = 'C:\Program Files\CMake\bin\cmake.exe'
    } else {
        throw "cmake.exe not found. Install CMake."
    }
}

$buildDir = Join-Path $root 'build'
if ($Clean -and (Test-Path $buildDir)) { Remove-Item -Recurse -Force $buildDir }

$configureArgs = @(
    '-S', $root
    '-B', $buildDir
    '-G', 'Visual Studio 18 2026'
    '-A', 'x64'
)

Write-Host "Configuring..."
& $CMake @configureArgs
if ($LASTEXITCODE -ne 0) { throw "Configure failed ($LASTEXITCODE)" }

Write-Host "Building $Configuration..."
& $CMake --build $buildDir --config $Configuration --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }

if ($NoRun) { exit 0 }

$failed = 0
foreach ($exe in 'bloodsim_test') {
    $path = Join-Path $buildDir "$Configuration\$exe.exe"
    if (-not (Test-Path $path)) { continue }
    Write-Host ""
    Write-Host "=== $exe ===" -ForegroundColor Cyan
    & $path
    if ($LASTEXITCODE -ne 0) { $failed++ }
}

Write-Host ""
if ($failed -gt 0) {
    Write-Host "$failed test program(s) failed." -ForegroundColor Red
    exit 1
}
Write-Host "All tests passed." -ForegroundColor Green

if ($Install) {
    $pluginDir = Join-Path $GameDir 'red4ext\plugins\CP2077_Blood_PhysX'
    New-Item -ItemType Directory -Force -Path $pluginDir | Out-Null

    $srcDir = Join-Path $buildDir $Configuration
    Copy-Item -Force (Join-Path $srcDir 'CP2077_Blood_PhysX.dll') $pluginDir
    $pdb = Join-Path $srcDir 'CP2077_Blood_PhysX.pdb'
    if (Test-Path $pdb) { Copy-Item -Force $pdb $pluginDir }

    foreach ($scriptName in 'blood_bridge.reds', 'physx_ext.reds') {
        $script = Join-Path $root "red4ext-plugin\$scriptName"
        if (Test-Path $script) { Copy-Item -Force $script $pluginDir }
    }

    Write-Host "Installed to $pluginDir" -ForegroundColor Green
}
