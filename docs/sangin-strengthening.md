# Sangin engine profile

2026-11-25. Sangin's native application and public WebUI now use the same
`engine_sangin.h` route. The target remains **Windows 10/11, Intel m3-8100Y,
UHD 615, four logical CPU threads and at most 10000 ms per AI move**. Server
comparisons use 7000 ms at the user's request. The server P620 is a test device,
not a GPU assumed to exist in the m3 machine.

## Default CPU route

The previous Sangin path requested a fresh Rapfi process with a 5000 ms clock
and the adapter's default one worker on each turn. Sangin now keeps Rapfi alive,
uses up to four search workers, and passes one absolute move deadline through
initialization, search, cleanup and fallback. The UI level is not a search-depth
cap. Cancellation flags belong to individual jobs; starting another game cannot
clear an older job's cancellation flag. Native workers are joined at shutdown.
The WebUI also waits for active requests before destroying retained engines.

Immediate wins and mandatory blocks precede expert calls. A bounded complete
endgame certificate may also finish a move. Missing, hung and illegal external
replies use the remaining clock for the local engine, or a legal emergency move
when no search time remains. Another WebUI request cannot start a second Sangin
search over the same four-worker budget; a busy request fails rather than
spawning another full search or silently playing a weak substitute.

The default is Rapfi CPU only. Previous MoE book, voting and draw-utility
experiments are not silently applied to this profile. The explicit
`--sangin-candidate` switch still selects the separate experimental MoE route.

An isolated [Rapfi 0.44.1 CPU candidate](sangin-rapfi-update.md) is available
with a current classical companion model. Its NNUE weights match the baseline;
the first color-swapped pair was one win and one loss. It remains opt-in.

The [matched single-versus-dual MoE audit](../tools/results/sangin_single_vs_dual_20261125/REPORT.md)
completed 27 Black games per profile at four workers and 7000 ms. Each earned
24.5 points (23 wins, 3 draws, 1 loss), so the user's strictly positive net-gain
criterion did not admit the dual MoE to default Sangin. The CPU default above
remains unchanged.

## Optional local GPU route

GPU use is opt-in through `SANGIN_GPU_PROGRAM`, `SANGIN_GPU_MODEL`, and
`SANGIN_GPU_CONFIG`. No server connection is needed by the m3 application.

The compatibility profile builds KataGomo's **OpenCL** backend at upstream
commit `9a0e65c4fc1cf999b3f61cd1f5606cd8d41ecba6` (`gomoku20261004`). It uses
the official `zhizi_renju28b_s1600.bin.gz` CNN model:

```text
SHA256 5aa1381aa37ba1b724469c5c8df3b59177079f5c57b355856e144b8146581f6f
```

This is a roughly 270 MB download. The profile does not accept a claim that a
CUDA-only Transformer model or the tournament Nano ONNX model can simply replace
this CNN file in the OpenCL engine. Other models require a compatible backend.
The upstream source and its license remain separate from Sangin's router.

The supplied configuration fixes real Renju rules using `basicRule = RENJU`,
`VCNRule = NOVC`, `maxMoves = 0` and `firstPassWin = false`, uses one search
thread and disables pondering. Plain `rules = renju` is not the pinned engine's
configuration syntax. The router validates these settings before enabling it.

Upstream can propose pass moves. The small
[`katagomo-no-pass.patch`](../deploy/sangin-gpu/katagomo-no-pass.patch) excludes
pass for both players throughout the playing search. The independently checked
Sangin move still must be a legal board intersection. An unchanged upstream
executable that passes cannot bypass legality checking.

GPU model loading and initial OpenCL tuning happen before the first game clock.
The same process and its loaded model are reused for all openings and new games;
BOARD reconstructs positions without requiring another model load. Initial tuning
may take several minutes, but it does not grant extra time to a game move.

With GPU enabled, proposal generation shares up to three Rapfi workers and one
GPU search worker. After joining the GPU proposal, all four CPU workers become
available again. Distinct proposals are compared by Rapfi at one fully completed
common depth, at least as deep as the baseline. Foreign neural scores are not
averaged with Rapfi scores. Incomplete comparisons keep the baseline. GPU failure
falls back to CPU and is not retried on every subsequent move until reset/restart
or a different configured resource set is used.

OpenCL operation was tested on the **server Quadro P620 only**, including actual
CPU/GPU proposals inside a seven-second move clock. This does not demonstrate a
speed or strength gain on UHD 615. The GPU route remains experimental: on this
low-power target CPU and iGPU also compete for resources. Enable it for normal
play only after it improves actual device games against the CPU baseline.

## Rebuild and test on the Windows target

Use the normal native toolchain. No server-specific CPU build is required.

```powershell
.\scripts\build_windows.ps1 -Jobs 4 -Test
.\scripts\test_sangin_local.ps1 -TurnMs 10000
.\.run\build-windows\sangin_probe.exe --runtime .run/build-windows/third_party/runtime --turn-ms 10000
.\.run\build-windows\gomoku_sangin.exe
```

For an optional OpenCL experiment, install the Intel graphics driver with its
OpenCL runtime, then use the same Git/CMake/w64devkit toolchain as the main build:

```powershell
.\scripts\build_sangin_gpu.ps1 -ToolchainBin "$env:USERPROFILE\Downloads\w64devkit\bin" -Jobs 4
.\scripts\configure_sangin_gpu.ps1
powershell.exe -NoProfile -File .run/sangin-gpu/start-sangin-gpu.ps1
```

The GPU build script downloads pinned official sources and the model, verifies
the model checksum, builds a private OpenCL loader and zlib, and applies the
no-pass adapter. It does not replace the display driver or system DLLs. The
configuration script initializes the model and performs two bounded moves before
creating the launcher. Check the printed **selected** OpenCL device name; the
m3 target must select UHD 615 rather than an OpenCL CPU device. Pass `-GpuIndex N`
after inspecting enumeration if selection needs correction. Do not copy the
server P620 index to the m3 configuration.

Run the launcher in a separate PowerShell process as shown. For CPU mode use a
clean shell without those three `SANGIN_GPU_*` variables. The normal application
does not require a GPU, a model download, or a GPU startup wait.

The Windows scripts and GPU build have not been executed on the m3 device in
this session. Linux builds, native fake-process checks, actual HTTP requests,
and actual server P620 execution were tested. Device thermal behavior, Intel
OpenCL reliability, Windows compilation and relative playing strength still
require the target-machine checks.

## Recorded validation

See [the diagnostic records](../tools/results/sangin_4t_7s_20261125/REPORT.md).
The software suite has 16 passing CTest entries, including Sangin worker
allocation, retained sessions, cancellation, stalled-engine fallback, GPU
failure backoff and complete-depth arbitration. HTTP checks covered two turns,
review, the ordinary WebUI and clean shutdown. These checks do not prove an Elo
gain or undefeated play.

The server seven-second CPU probe returned two legal moves at 6281 and 6105 ms.
The P620 mixed probe returned two legal moves at 6351 and 6505 ms with two expert
responses each. They are functionality/timing samples, not a GPU speedup claim.
Fresh center/White games still reproduced losses to strong opponents; GPU mixing
has not established a strength improvement. Sangin is not claimed to be unbeaten.
