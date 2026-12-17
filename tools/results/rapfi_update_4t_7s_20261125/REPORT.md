# Rapfi CPU update pilot, 2026-11-25

The official source candidate is Rapfi 0.44.1 at
`1387d11312190ec66665d361ff07a7c70221b78a`, with networks revision
`7eeb19b55219a48138756293f92211a1539bab4d`. The latest published release tag
checked on this date remains `250615`; this is a pinned development build.
All four official NNUE files match the bundled files by SHA256. Changes are
the engine and classical companion `model260809.bin`, with its four readouts.
The companion model is not a newly trained NNUE network.

Target: Windows m3-8100Y, CPU only, four workers, 10000 ms per turn. The target
was not available. Server builds used **18 jobs**, AVX2/BMI2 and no AVX512/VNNI.
Server search trials used **four workers and 7000 ms**, with no GPU variables.

## Integration and game results

All 16 existing CTest entries passed; see [software checks](software-checks.log).
The [initial probe](initial-probe.log) produced legal moves at 5875 and 5645 ms,
both at reported depth 18. The isolated build script was also executed from
a new directory, including source fetch, model checksums and compilation. Its
[two-turn probe](script-probe.log) passed at 6228 and 6105 ms, reported depths
18 and 21. Depth alone is not a strength estimate. The [startup log](startup.log)
confirms version 0.44.01, mix9svq and both Renju NNUE files loaded successfully.

| Center opening | Candidate | Result | Plies | Candidate max ms | Baseline max ms |
|---|---|---|---:|---:|---:|
| [case 8](rapfi_08.log) | Black | Win | 41 | 6273 | 6205 |
| [case 9](rapfi_09.log) | White | Loss | 39 | 6248 | 6368 |

Both games ended normally with no errors, illegal moves or clock violations.
The result is **one win, one loss, both won by Black**. This does not establish
a strength improvement, a rating, or unbeaten performance. The baseline is the
bundled Rapfi through the existing referee route; the candidate goes through
Sangin, including its immediate-tactics checks. This is not a perfectly
symmetric engine-only match. Alpha and Niren were not tested in this pilot.

The pair ran concurrently on disjoint logical CPU sets: `8,9,26,27` for Black
and `10,11,28,29` for White. Both are center openings with colors swapped.
Build compilation completed before the games; the second scripted build ran
after the games. Other openings and repeated trials are needed for promotion.

## Reproduction and deployment

Candidate program for the games:
`.run/rapfi-update-runtime/pbrain-rapfi`. The second build script validation
used `.run/rapfi-script-check/runtime/pbrain-rapfi`. Hashes of both binaries,
the original config used in the games, the final comment-only config revision,
baseline, referee and scripts are in [validation.json](validation.json).

The game commands use the normal retained Sangin route:

```bash
SANGIN_RAPFI_PROGRAM="$PWD/.run/rapfi-update-runtime/pbrain-rapfi" \
GOMOKU_BENCH_SANGIN=1 GOMOKU_BENCH_TRACE=1 GOMOKU_TURN_MS=7000 \
taskset -c 8,9,26,27 build/linux-4t/engine_benchmark \
  --star-case 4 8 4 third_party/runtime
# Repeat with case 9 and CPU set 10,11,28,29.
```

The candidate remains opt-in; the bundled runtime and source submodule were
not replaced. Windows scripts were reviewed but not executed on Windows.
[Target build and launch instructions](../../../docs/sangin-rapfi-update.md)
provide the local rebuild path and model provenance.
