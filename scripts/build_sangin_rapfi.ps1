param(
    [string]$WorkDir = '.run/sangin-rapfi',
    [string]$ToolchainBin = '',
    [int]$Jobs = [Environment]::ProcessorCount
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if ($Jobs -lt 1) { throw 'Jobs must be positive' }
if (-not [IO.Path]::IsPathRooted($WorkDir)) { $WorkDir = Join-Path $root $WorkDir }
if (-not $ToolchainBin) {
    foreach ($candidate in @("$env:USERPROFILE/Downloads/w64devkit/bin",'C:/w64devkit/bin','C:/msys64/ucrt64/bin','C:/msys64/mingw64/bin')) {
        if (Test-Path (Join-Path $candidate 'g++.exe')) { $ToolchainBin = $candidate; break }
    }
}
if ($ToolchainBin) { $env:PATH = "$ToolchainBin;$env:PATH" }
foreach ($tool in @('git','cmake','g++','ninja')) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "Missing $tool; install w64devkit or provide -ToolchainBin" }
}
function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$Program failed with exit code $LASTEXITCODE" }
}
$manifestPath = Join-Path $root 'deploy/sangin-rapfi/manifest.json'
$manifest = Get-Content $manifestPath -Raw | ConvertFrom-Json
$source = Join-Path $WorkDir 'source'
$runtime = Join-Path $WorkDir 'runtime'
New-Item -ItemType Directory -Force $runtime | Out-Null
if (-not (Test-Path $source)) { Invoke-Checked 'git' @('init',$source) }
$dirty = & git -C $source status --porcelain
if ($LASTEXITCODE -or $dirty) { throw 'Candidate source has local edits; use another WorkDir' }
$revision = & git -C $source rev-parse --verify --quiet HEAD
if ($LASTEXITCODE -or $revision -ne $manifest.source_commit) {
    Invoke-Checked 'git' @('-C',$source,'-c','fetch.recurseSubmodules=false','fetch','--depth=1',$manifest.source_url,$manifest.source_commit)
    Invoke-Checked 'git' @('-C',$source,'checkout','--detach',$manifest.source_commit)
}
foreach ($entry in $manifest.files) {
    $target = Join-Path $runtime (Split-Path $entry.path -Leaf)
    if ((Test-Path $target) -and (Get-FileHash $target -Algorithm SHA256).Hash.ToLowerInvariant() -eq $entry.sha256) { continue }
    $url = "$($manifest.networks_url)/$($manifest.networks_commit)/$($entry.path)"
    Invoke-WebRequest $url -OutFile "$target.partial" -UseBasicParsing
    if ((Get-FileHash "$target.partial" -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) { throw "Checksum mismatch: $($entry.path)" }
    Move-Item "$target.partial" $target -Force
}
Copy-Item (Join-Path $root 'deploy/sangin-rapfi/config.toml') (Join-Path $runtime 'config.toml') -Force
Copy-Item (Join-Path $source 'Copying.txt') (Join-Path $runtime 'LICENSE.engine') -Force
Copy-Item (Join-Path $source 'AUTHORS') (Join-Path $runtime 'AUTHORS') -Force
Copy-Item $manifestPath (Join-Path $runtime 'manifest.json') -Force
$build = Join-Path $WorkDir 'build'
Invoke-Checked 'cmake' @('-S',"$source/Rapfi",'-B',$build,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release','-DUSE_AVX2=ON','-DUSE_BMI2=ON','-DUSE_AVX512=OFF','-DUSE_VNNI=OFF','-DENABLE_LTO=ON','-DCMAKE_EXE_LINKER_FLAGS=-static')
Invoke-Checked 'cmake' @('--build',$build,'--parallel',"$Jobs")
Copy-Item (Join-Path $build 'pbrain-rapfi.exe') (Join-Path $runtime 'pbrain-rapfi.exe') -Force
Write-Host "Candidate: $runtime/pbrain-rapfi.exe"
Write-Host 'Run scripts/start_sangin_rapfi.ps1 after building Sangin.'
