# Optional Rapfi CPU update

Checked on 2026-11-25 for Windows 10/11, m3-8100Y, four search workers and
10000 ms per turn. Server trials use 7000 ms. No GPU is used by this profile.

The latest published official release tag is still `250615`. The official
development source has advanced to version **0.44.1**, commit
`1387d11312190ec66665d361ff07a7c70221b78a`. This profile pins that development
revision; it is not described as a newer published release.

The official networks revision is
`7eeb19b55219a48138756293f92211a1539bab4d`. Its four Mix9-SVQ NNUE files are
byte-identical to the existing Sangin files. There is no new official NNUE
weight upgrade in this comparison. The changed model is the current-format
classical companion `model260809.bin`, accompanied by its official rule-specific
readout knots. The engine uses classical evaluation alongside NNUE according to
its switching logic. The older bundled `model210901.bin` is not substituted into
the new engine. Source, model and network checksums are in
[`manifest.json`](../deploy/sangin-rapfi/manifest.json).

The candidate config retains the baseline coordinate system, memory allocation,
draw settings and search clock settings. It adds the current companion model
and its readouts. GPU proposals and MoE voting are disabled by the launcher.
Sangin's existing retained process, legality checks, four-worker cap and whole
move deadline still apply.

## Build and run on the target

In the repository root, with the same CMake/Ninja/w64devkit setup as Sangin:

```powershell
.\scripts\build_windows.ps1 -Jobs 4 -Test
.\scripts\build_sangin_rapfi.ps1 -Jobs 4
.\scripts\start_sangin_rapfi.ps1
```

The second script downloads the pinned official source and checksum-verified
weights, then builds locally with AVX2/BMI2. AVX512 and VNNI are explicitly off.
`-Jobs` controls compilation only. The server build used 18 jobs; the target
launcher uses four search workers and a 10000 ms move budget.

Files go into `.run/sangin-rapfi/`; the existing source submodule and bundled
runtime are preserved. The launcher sets `SANGIN_RAPFI_PROGRAM` for its child
application and restores its process environment afterward. A normal Sangin
launch continues to use the original baseline.

To probe the candidate before playing:

```powershell
$env:SANGIN_RAPFI_PROGRAM = (Resolve-Path '.run/sangin-rapfi/runtime/pbrain-rapfi.exe').Path
.\.run\build-windows\sangin_probe.exe --runtime third_party/runtime --turn-ms 10000
Remove-Item Env:SANGIN_RAPFI_PROGRAM
```

For an isolated Linux build on this server:

```bash
bash scripts/build_sangin_rapfi.sh 18
SANGIN_RAPFI_PROGRAM="$PWD/.run/sangin-rapfi/runtime/pbrain-rapfi" \
  build/linux-4t/sangin_probe --runtime third_party/runtime --turn-ms 7000
```

## Validation limits

The initial candidate returned legal moves in 5875 and 5645 ms at reported
depth 18. In the center-opening pair against the bundled Rapfi, candidate Black
won at 41 plies and candidate White lost at 39 plies. Both games ended normally
without protocol errors or deadline violations. The opponent uses the existing
benchmark route, so this is an integration pilot rather than an engine-only
Elo estimate. Two games do not establish stronger play or unbeaten performance.

The candidate remains opt-in. Windows/m3 execution and thermal performance have
not been measured here. See the
[recorded trial](../tools/results/rapfi_update_4t_7s_20261125/REPORT.md) for exact
identities, clock maxima and logs.

Official sources:
[engine](https://github.com/dotb1ue/rapfi/tree/1387d11312190ec66665d361ff07a7c70221b78a),
[weights and model instructions](https://github.com/dotb1ue/rapfi-networks/tree/7eeb19b55219a48138756293f92211a1539bab4d),
[published releases](https://github.com/dotb1ue/rapfi/releases).
