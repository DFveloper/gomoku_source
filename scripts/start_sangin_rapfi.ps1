param(
    [string]$WorkDir = '.run/sangin-rapfi',
    [string]$App = '.run/build-windows/gomoku_sangin.exe'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not [IO.Path]::IsPathRooted($WorkDir)) { $WorkDir = Join-Path $root $WorkDir }
if (-not [IO.Path]::IsPathRooted($App)) { $App = Join-Path $root $App }
$program = Join-Path $WorkDir 'runtime/pbrain-rapfi.exe'
if (-not (Test-Path $program)) { throw 'First run scripts/build_sangin_rapfi.ps1' }
if (-not (Test-Path $App)) { throw 'First run scripts/build_windows.ps1, or supply -App' }
$names = @('SANGIN_RAPFI_PROGRAM','SANGIN_GPU_PROGRAM','SANGIN_GPU_MODEL','SANGIN_GPU_CONFIG','GOMOKU_TURN_MS')
$saved = @{}
foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name,'Process') }
try {
    $env:SANGIN_RAPFI_PROGRAM = $program
    $env:GOMOKU_TURN_MS = '10000'
    foreach ($name in @('SANGIN_GPU_PROGRAM','SANGIN_GPU_MODEL','SANGIN_GPU_CONFIG')) { [Environment]::SetEnvironmentVariable($name,$null,'Process') }
    & $App
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$saved[$name],'Process') }
}
