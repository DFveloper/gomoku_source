# Black-only MoE comparison

Four search workers, server 7000 ms; target default remains 10000 ms. Candidates use the same frozen benchmark, Alpha and routing. Only the primary Rapfi source/model profile differs. Each audit requires 27 games (three opponents × nine starts).

**Both profiles have normal Black losses and fail default Sangin admission. The default engine has not been changed.**

| Profile | Completed | Wins | Draws | Losses | Invalid | Gate |
|---|---:|---:|---:|---:|---:|---|
| [Original MoE](../moe_black_4t_7s_20261125/LIVE_REPORT.md) | 27/27 | 22 | 4 | 1 | 0 | FAIL |
| [Development Rapfi MoE](../moe_rapfi_dev_black_4t_7s_20261125/LIVE_REPORT.md) | 27/27 | 23 | 0 | 4 | 0 | FAIL |

| Opponent | Original W/D/L | Development W/D/L | Original complete | Development complete |
|---|---:|---:|---:|---:|
| rapfi | 5/3/1 | 6/0/3 | 9/9 | 9/9 |
| alpha | 8/1/0 | 8/0/1 | 9/9 | 9/9 |
| niren | 9/0/0 | 9/0/0 | 9/9 | 9/9 |

## Matched starts

27 opponent/start pairs have completed in both profiles. With win = 1 and draw = 0.5, original score is 24, development score is 23. These are one-run outcomes, not an Elo estimate or proof that the hardware target produces the same games.

| Opponent | Start (one-based) | Original | Development |
|---|---|---|---|
| alpha | (4,4) | D | W |
| alpha | (12,4) | W | L |
| rapfi | (4,4) | D | L |
| rapfi | (4,12) | D | L |
| rapfi | (12,4) | D | L |
| rapfi | (12,12) | L | W |

## Interpretation and mitigation

The admission objective is zero Black losses, so any loss rejects a profile even when its total points increase. Swapping the development engine throughout is not justified by this gate. Keep the baseline and candidate separate until a mitigation passes a fresh fixed-profile audit.

Potential mitigations, not established fixes: use the original as primary and the development engine as an alternative proposer; adjudicate disagreements at a complete common depth; analyze the first diverging moves and train on opponent continuations held out from fitting. Do not average raw evaluations from different versions. Running more engines must share the same four workers and seven-second server clock; shallower search can erase the benefit. A table that selects the winner of these nine starts needs unseen replies and repeats before it can be called robust.

The router already has an optional complete-depth council and proof override. Neither guarantees non-loss. All bounded checks that fail to find a threat remain unknown rather than safe. Mixing existing and development primaries has not been implemented or rated in this comparison.

Loss details and reported evaluation transitions are saved in [loss-review.json](loss-review.json). These reports do not independently prove where a game became lost.

## Same-position diagnostics

The [probe manifest](probes/manifest.json) contains 12 isolated searches (two profiles × two positions × three loss games). Each uses the same actual board from a loss log, four workers and seven seconds. These probes do not retain the original game search table and do not count as completed games. The versions sometimes return the same move on an adverse position; a late swap alone is not demonstrated to repair it. Distinct moves are candidates for further tests, not proven rescues.

## Provenance and limitations

Original source/model identities and outcomes are in its audit manifest; the development primary is Rapfi 0.44.1 at 1387d11312190ec66665d361ff07a7c70221b78a, networks 7eeb19b55219a48138756293f92211a1539bab4d. The NNUE files are byte-identical; the companion classical model and source changed together. This experiment cannot isolate engine-code effects from companion-model effects.

Original audit ran six concurrent games on disjoint two-core/four-SMT sets. Development audit started with three other disjoint sets; after its process stopped at 13 saved completions, the unchanged snapshot/model profile was resumed for missing games using six disjoint sets (2,3,20,21; 4,5,22,23; 6,7,24,25; 8,9,26,27; 10,11,28,29; 12,13,30,31). Incomplete games were rerun, never counted as draws. The reproduction command is in the main deployment documentation.

All 16 CTest entries passed, including 28 acceptance-runner regressions. Software tests establish routing/policy behavior, not playing strength. Windows/m3/UHD615 execution has not been tested. No GPU was used.
