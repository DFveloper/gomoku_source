param(
    [string]$WorkDir = '.run/sangin-rapfi',
    [string]$App = '.run/build-windows/gomoku_sangin.exe'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not [IO.Path]::IsPathRooted($WorkDir)) { $WorkDir = Join-Path $root $WorkDir }
if (-not [IO.Path]::IsPathRooted($App)) { $App = Join-Path $root $App }
$proposer = Join-Path $WorkDir 'runtime/pbrain-rapfi.exe'
if (-not (Test-Path $proposer)) { throw 'First run scripts/build_sangin_rapfi.ps1' }
if (-not (Test-Path $App)) { throw 'First run scripts/build_windows.ps1 or supply -App' }
# This candidate must not inherit earlier research switches. Restore the caller
# afterward; only the child process gets this exact CPU profile.
$names = @('GOMOKU_TURN_MS','GOMOKU_PROPOSAL_PROGRAM','GOMOKU_PRIMARY_PROGRAM',
    'GOMOKU_SAFE_ROUTER','GOMOKU_MCTS_SEARCH','GOMOKU_RECHECK_MS','GOMOKU_ALTERNATIVE_MS',
    'GOMOKU_ROLLOUT_MS','GOMOKU_JUDGE_MS','GOMOKU_SYMMETRY_COUNCIL','GOMOKU_ROOT_COUNCIL_MS',
    'GOMOKU_COUNCIL_RESCUE_MS','GOMOKU_NONLOSS_OBJECTIVE','GOMOKU_CANONICAL_SEARCH',
    'GOMOKU_OPENING_CENTER','GOMOKU_OPENING_OFFSET','GOMOKU_TANGENTIAL_OPENING',
    'GOMOKU_EXPERIENCE_BOOK','GOMOKU_ALPHA_LEGACY','GOMOKU_RAPFI_BOOK_ONLY',
    'GOMOKU_BLACK_DRAW_SAFETY','GOMOKU_ENSEMBLE_EXPERT',
    'SANGIN_RAPFI_PROGRAM','SANGIN_GPU_PROGRAM','SANGIN_GPU_MODEL','SANGIN_GPU_CONFIG')
$saved = @{}
foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name,'Process') }
try {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$null,'Process') }
    $env:GOMOKU_PROPOSAL_PROGRAM = $proposer
    $env:GOMOKU_TURN_MS = '10000'
    & $App --sangin-candidate
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$saved[$name],'Process') }
}
