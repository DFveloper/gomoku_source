param(
    [string]$WorkDir = '.run/sangin-gpu',
    [string]$ToolchainBin = '',
    [int]$Jobs = [Environment]::ProcessorCount
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not [IO.Path]::IsPathRooted($WorkDir)) { $WorkDir = Join-Path $root $WorkDir }
if ($Jobs -lt 1) { throw 'Jobs must be positive' }
if (-not $ToolchainBin) {
    foreach ($candidate in @("$env:USERPROFILE/Downloads/w64devkit/bin",'C:/w64devkit/bin','C:/msys64/ucrt64/bin','C:/msys64/mingw64/bin')) {
        if (Test-Path (Join-Path $candidate 'g++.exe')) { $ToolchainBin = $candidate; break }
    }
}
if ($ToolchainBin) { $env:PATH = "$ToolchainBin;$env:PATH" }
foreach ($tool in @('git','cmake','g++','ninja')) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "Missing $tool. Use the same w64devkit toolchain as build_windows.ps1." }
}
New-Item -ItemType Directory -Force $WorkDir | Out-Null
function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$Program failed with exit code $LASTEXITCODE" }
}
function Get-Source([string]$Name, [string]$Url, [string]$Tag) {
    $path = Join-Path $WorkDir $Name
    if (-not (Test-Path $path)) { Invoke-Checked 'git' @('-c','core.autocrlf=false','clone','--depth','1','--branch',$Tag,$Url,$path) }
    return $path
}
# Build a private OpenCL loader/import library and headers. This does not install
# or replace the Intel/NVIDIA display driver or files under Windows/System32.
$headers = Get-Source 'OpenCL-Headers' 'https://github.com/KhronosGroup/OpenCL-Headers.git' 'v2024.10.24'
$loader = Get-Source 'OpenCL-ICD-Loader' 'https://github.com/KhronosGroup/OpenCL-ICD-Loader.git' 'v2024.10.24'
$openclBuild = Join-Path $WorkDir 'opencl-build'
Invoke-Checked 'cmake' @('-S',$loader,'-B',$openclBuild,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',"-DOPENCL_ICD_LOADER_HEADERS_DIR=$headers",'-DBUILD_TESTING=OFF')
Invoke-Checked 'cmake' @('--build',$openclBuild,'--parallel',"$Jobs")
$openclLib = Get-ChildItem $openclBuild -Recurse -Filter '*OpenCL*.a' | Select-Object -First 1
$openclDll = Get-ChildItem $openclBuild -Recurse -Filter 'OpenCL.dll' | Select-Object -First 1
if (-not $openclLib -or -not $openclDll) { throw 'Private OpenCL build did not produce a MinGW import library and DLL' }
$zlib = Get-Source 'zlib' 'https://github.com/madler/zlib.git' 'v1.3.1'
$zlibBuild = Join-Path $WorkDir 'zlib-build'
$zlibSdk = Join-Path $WorkDir 'zlib-sdk'
Invoke-Checked 'cmake' @('-S',$zlib,'-B',$zlibBuild,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release','-DZLIB_BUILD_EXAMPLES=OFF',"-DCMAKE_INSTALL_PREFIX=$zlibSdk")
Invoke-Checked 'cmake' @('--build',$zlibBuild,'--target','install','--parallel',"$Jobs")
$zlibLib = Get-ChildItem $zlibSdk -Recurse -Filter '*zlibstatic*.a' | Select-Object -First 1
if (-not $zlibLib) { throw 'Static zlib library not found' }
$kata = Get-Source 'KataGomo' 'https://github.com/hzyhhzy/KataGomo.git' 'gomoku20261004'
$revision = (& git -C $kata rev-parse HEAD).Trim()
if ($LASTEXITCODE -or $revision -ne '9a0e65c4fc1cf999b3f61cd1f5606cd8d41ecba6') { throw 'Unexpected KataGomo revision; use the pinned source in a new WorkDir' }
$patch = Join-Path $root 'deploy/sangin-gpu/katagomo-no-pass.patch'
$protocolSource = Join-Path $kata 'cpp/command/gomprotocol.cpp'
if (-not (Get-Content $protocolSource -Raw).Contains('Sangin no-pass adapter')) {
    Invoke-Checked 'git' @('-C',$kata,'apply','--check',$patch)
    Invoke-Checked 'git' @('-C',$kata,'apply',$patch)
}
$kataBuild = Join-Path $WorkDir 'katagomo-build'
Invoke-Checked 'cmake' @('-S',(Join-Path $kata 'cpp'),'-B',$kataBuild,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release','-DUSE_BACKEND=OPENCL','-DUSE_AVX2=ON','-DBUILD_DISTRIBUTED=OFF',"-DOpenCL_INCLUDE_DIR=$headers","-DOpenCL_LIBRARY=$($openclLib.FullName)","-DZLIB_INCLUDE_DIR=$(Join-Path $zlibSdk 'include')","-DZLIB_LIBRARY=$($zlibLib.FullName)")
Invoke-Checked 'cmake' @('--build',$kataBuild,'--parallel',"$Jobs")
Copy-Item $openclDll.FullName (Join-Path $kataBuild 'OpenCL.dll') -Force
$compilerBin = Split-Path (Get-Command g++).Source -Parent
foreach ($dll in @('libstdc++-6.dll','libgcc_s_seh-1.dll','libwinpthread-1.dll')) {
    $candidate = Join-Path $compilerBin $dll
    if (Test-Path $candidate) { Copy-Item $candidate (Join-Path $kataBuild $dll) -Force }
}
$model = Join-Path $WorkDir 'zhizi_renju28b_s1600.bin.gz'
if (-not (Test-Path $model)) {
    Write-Host 'Downloading the official Renju CNN model (about 270 MB).'
    Invoke-WebRequest 'https://github.com/hzyhhzy/KataGomo/releases/download/Gomoku_20250206/zhizi_renju28b_s1600.bin.gz' -OutFile "$model.partial" -UseBasicParsing
    Move-Item "$model.partial" $model
}
$hash = (Get-FileHash $model -Algorithm SHA256).Hash.ToLowerInvariant()
if ($hash -ne '5aa1381aa37ba1b724469c5c8df3b59177079f5c57b355856e144b8146581f6f') { throw 'Model checksum does not match the verified official model' }
Write-Host "GPU engine: $(Join-Path $kataBuild 'katago.exe')"
Write-Host "Renju model: $model"
Write-Host 'Next: run configure_sangin_gpu.ps1 with these paths. It warms up and probes the GPU outside the game clock.'
