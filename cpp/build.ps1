# Build script: configure with CMake and build with MSBuild (Visual Studio 2026).
# Usage:
#   powershell -ExecutionPolicy Bypass -File build.ps1            # Release
#   powershell -ExecutionPolicy Bypass -File build.ps1 -Debug     # Debug
#   powershell -ExecutionPolicy Bypass -File build.ps1 -Clean     # remove build/ first
#
# Why the Visual Studio generator instead of Ninja: on Chinese-locale MSVC the
# localized /showIncludes prefix cannot be matched by Ninja, so header changes
# were not tracked and incremental builds silently kept stale objects. MSBuild
# tracks dependencies natively.
param(
    [switch]$Debug,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path

# 1) locate CMake (winget installs may not be on the current PATH)
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
$packageRoot = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
if (-not $cmake) {
    $candidate = Get-ChildItem $packageRoot -Recurse -Filter cmake.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -like '*\bin\cmake.exe' } | Select-Object -First 1
    if ($candidate) { $cmake = $candidate.FullName }
}
if (-not $cmake) { throw "cmake not found. Run: winget install Kitware.CMake" }

# 2) pick an installed Visual Studio generator
$generator = $null
$help = & $cmake --help 2>&1 | Out-String
foreach ($name in @('Visual Studio 18 2026', 'Visual Studio 17 2022')) {
    if ($help -match [regex]::Escape($name)) { $generator = $name; break }
}
if (-not $generator) { throw "No Visual Studio generator found. Install VS with the C++ workload." }

$config = if ($Debug) { 'Debug' } else { 'Release' }
$buildDir = Join-Path $root 'build'

if ($Clean) {
    Remove-Item -Recurse -Force $buildDir -ErrorAction SilentlyContinue
}

# 3) if the existing cache uses another generator, remove it (CMake cannot switch in place)
$cache = Join-Path $buildDir 'CMakeCache.txt'
if (Test-Path $cache) {
    $cached = Select-String -Path $cache -Pattern '^CMAKE_GENERATOR:INTERNAL=(.+)$' |
        Select-Object -First 1
    if ($cached -and $cached.Matches[0].Groups[1].Value.Trim() -ne $generator) {
        Remove-Item -Recurse -Force $buildDir
    }
}

$cmd = @(
    "`"$cmake`" -S `"$root`" -B `"$buildDir`" -G `"$generator`" -A x64",
    "`"$cmake`" --build `"$buildDir`" --config $config"
) -join ' && '
cmd /c $cmd
exit $LASTEXITCODE
