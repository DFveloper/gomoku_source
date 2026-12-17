param(
    [string]$BuildDir = '.run/build-windows',
    [string]$GpuDir = '.run/sangin-gpu',
    [string]$GpuProgram = '',
    [string]$Model = '',
    [int]$GpuIndex = -1
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
function Absolute([string]$path) {
    if (-not [IO.Path]::IsPathRooted($path)) { $path = Join-Path $root $path }
    return [IO.Path]::GetFullPath($path)
}
function Literal([string]$value) { return "'" + $value.Replace("'", "''") + "'" }
$BuildDir = Absolute $BuildDir
$GpuDir = Absolute $GpuDir
if (-not $GpuProgram) { $GpuProgram = Join-Path $GpuDir 'katagomo-build/katago.exe' }
if (-not $Model) { $Model = Join-Path $GpuDir 'zhizi_renju28b_s1600.bin.gz' }
$GpuProgram = Absolute $GpuProgram
$Model = Absolute $Model
$probe = Join-Path $BuildDir 'sangin_probe.exe'
$app = Join-Path $BuildDir 'gomoku_sangin.exe'
foreach ($file in @($GpuProgram,$Model,$probe,$app)) { if (-not (Test-Path $file -PathType Leaf)) { throw "Missing $file" } }
New-Item -ItemType Directory -Force $GpuDir | Out-Null
$config = Join-Path $GpuDir 'sangin-opencl.cfg'
$lines = Get-Content (Join-Path $root 'deploy/sangin-gpu/katagomo-opencl.cfg')
if ($GpuIndex -ge 0) { $lines += "openclGpuToUse = $GpuIndex" }
$lines += "homeDataDir = $(Join-Path $GpuDir 'cache')"
[IO.File]::WriteAllLines($config,$lines,(New-Object Text.UTF8Encoding($false)))
$names = @('SANGIN_GPU_PROGRAM','SANGIN_GPU_MODEL','SANGIN_GPU_CONFIG')
$saved = @{}
foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name,'Process') }
try {
    $env:SANGIN_GPU_PROGRAM = $GpuProgram
    $env:SANGIN_GPU_MODEL = $Model
    $env:SANGIN_GPU_CONFIG = $config
    Write-Host 'Cold GPU initialization is outside the game clock. Check the printed device name: the m3 target should use Intel UHD 615.'
    & $probe --warmup-gpu
    if ($LASTEXITCODE) { throw 'GPU initialization failed. Keep using the default CPU route.' }
    & $probe --runtime (Join-Path $BuildDir 'third_party/runtime') --turn-ms 10000
    if ($LASTEXITCODE) { throw 'GPU mixed-route legal-move or deadline check failed. Keep using the default CPU route.' }
    $gpuLauncher = @(
        '$ErrorActionPreference = ''Stop''',
        "`$env:SANGIN_GPU_PROGRAM = $(Literal $GpuProgram)",
        "`$env:SANGIN_GPU_MODEL = $(Literal $Model)",
        "`$env:SANGIN_GPU_CONFIG = $(Literal $config)",
        "`$env:GOMOKU_TURN_MS = '10000'",
        "& $(Literal $app)"
    )
    [IO.File]::WriteAllLines((Join-Path $GpuDir 'start-sangin-gpu.ps1'),$gpuLauncher,(New-Object Text.UTF8Encoding($false)))
    Write-Host "Prepared $(Join-Path $GpuDir 'start-sangin-gpu.ps1')"
    Write-Host 'This checks operation and timing, not playing strength. Keep GPU optional until full games beat the CPU baseline on UHD 615.'
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$saved[$name],'Process') }
}
