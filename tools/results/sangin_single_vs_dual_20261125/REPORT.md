# Sangin single Rapfi versus dual Rapfi MoE

User admission criterion: improve total points over the current single Rapfi route. Win = 1, full-board draw = 0.5, loss = 0. Both profiles must complete the same 27 Black games without invalid or over-clock outcomes. The earlier zero-loss requirement is replaced for this comparison.

Server: four workers, 7000 ms, three opponents and nine starts. Device source default remains 10000 ms. No GPU. CPU groups are disjoint and each game has two physical cores / four SMT threads. The same frozen benchmark is used.

| Profile | Complete | W/D/L | Invalid | Points so far |
|---|---:|---:|---:|---:|
| [Current Sangin single Rapfi](../sangin_score_single_black_4t_7s_20261125/LIVE_REPORT.md) | 27/27 | 23/3/1 | 0 | 24.5 |
| [Original-primary / development-proposer MoE](../sangin_score_dual_black_4t_7s_20261125/LIVE_REPORT.md) | 27/27 | 23/3/1 | 0 | 24.5 |

Matched completed starts: **27/27**. Candidate net points on these matched starts: **+0**. Partial coverage is not an admission verdict.

| Opponent / start (one-based) | Single | Dual MoE | Delta |
|---|---:|---:|---:|
| alpha (12,4) | L | W | +1 |
| rapfi (4,4) | W | D | -0.5 |
| rapfi (12,4) | D | L | -0.5 |

## Complete-trial verdict

Baseline points: 24.5; candidate points: 24.5; net: +0. Score criterion: **FAIL**.

The baseline is the actual current Sangin production CPU route with retained Rapfi and four workers. It includes its existing local tactics/endgame wrapper; this is a deployment comparison, not a pure upstream-engine benchmark. The candidate uses the original primary, one development AB proposal and Alpha, with common-depth original-engine arbitration. Old MoE trials and the earlier four-case pilot are not added to either cohort.

Each audit LIVE_REPORT uses its historical undefeated gate; ordinary losses marked FAIL there remain valid performance results in this points comparison. The separate comparison.json is the admission calculation.

One game per opponent/start is not an Elo estimate or a guarantee on Windows m3/UHD615. Exact binaries, configurations and models are recorded by each manifest. [Policy](policy.json), [runner tests](runner-tests.log), [comparison tests](comparison-tests.log).

## Default decision

**Retain current single Rapfi.** Each profile earned 24.5/27 points (23 wins, 3 draws, 1 loss). The dual profile gained 1 point by changing the Alpha (12,4) start from loss to win, but lost 0.5 at Rapfi (4,4) (win to draw) and 0.5 at Rapfi (12,4) (draw to loss). Other 24 matched starts had the same outcome. Coordinates here are one-based. Net gain is zero, so no default engine change was made.

All 54 games completed normally and within the 7000 ms move cap; measured candidate maxima were 6348 ms for single and 6600 ms for dual. This comparison is one fixed cohort, not an Elo estimate or a Windows/m3 test. See [verified decision](comparison.json) and [verification](verification.json).
