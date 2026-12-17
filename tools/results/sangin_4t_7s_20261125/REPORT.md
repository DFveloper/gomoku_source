# Sangin diagnostics, 2026-11-25

Target: Windows m3-8100Y with UHD 615. This device was not available for testing. Server moves use 7000 ms; the device source default uses 10000 ms. Build parallelism was 18, independently of the four search-worker budget.

All 16 CTest entries passed. The [actual HTTP smoke test](http-smoke.json) passed two turns (6294 and 6102 ms), review, ordinary WebUI and clean shutdown. See [software checks](software-checks.log).

The [CPU probe](cpu-probe.log) returned legal moves at 6281 and 6105 ms, at reported AB depths 16 and 17. The [actual P620 mixed probe](p620-probe.log) returned legal moves at 6351 and 6505 ms, with two experts responding on each turn and reported AB depths 14 and 17. This does not establish GPU speedup or higher playing strength. P620 results do not substitute for UHD 615 measurements.

| Separate profile | Opponent | Candidate color | Result | Plies | Candidate max ms | Log |
|---|---|---|---|---:|---:|---|
| CPU pilot | Rapfi | White | Loss | 33 | 5975 | [rapfi_09.log](rapfi_09.log) |
| CPU pilot | Alpha | White | Loss | 45 | 6040 | [alpha_09.log](alpha_09.log) |
| CPU pilot | Niren | White | Win | 74 | 5976 | [niren_09.log](niren_09.log) |
| P620 mixed | Rapfi | White | Loss | 29 | 6557 | [p620/rapfi_09.log](p620/rapfi_09.log) |

The CPU pilot predates removal of an unused 350 ms reserve. Its frozen version is recorded separately from final software checks. Do not combine profile scores or treat these four games as a fixed-build acceptance run. All are center/White diagnostics, not all nine starts and both colors.

The P620 trial lost to Rapfi at 29 plies despite operating within the clock. GPU mixing is therefore not enabled by default. The source is not claimed to be undefeated or empirically strongest on the target. The optional OpenCL route, startup preparation, legal-move checks and common-depth comparison are implemented for target-side evaluation.

The official GPU engine was built locally from pinned upstream source, with the no-pass patch. Raw neural values never outrank Rapfi by averaging scores. The pinned model is unchanged. Source/model identities and limitations are in [validation.json](validation.json).
