# MoE: four search workers and a ten-second device clock

2026-11-25. **The undefeated objective has not been achieved.** Timing and routing
repairs passed software checks, but fresh games still reproduce Rapfi losses.
This is not an unbeaten engine release or a demonstrated strength improvement.

## Black-only admission and Rapfi development comparison

The user's later admission criterion is **no losses as Black against Rapfi,
Alpha and Niren**. `scripts/validate_star_points.py --candidate-color black`
tests nine starts per opponent, requiring all **27** complete games to pass.
White results do not enter this gate. The existing default `both` still requires
54 games for three opponents; the two acceptance scopes must not be mixed.
Time overruns, crashes, missing results and incomplete draws fail either gate.

Two separate frozen audits compare four workers and 7000 ms. The original
finished at **22 wins, 4 full-board draws, 1 loss**. The development profile
finished at **23 wins, 0 draws, 4 losses**, including losses against Rapfi and
Alpha, so both admission gates fail.
Neither profile has replaced the default Sangin engine. See the
[completed 54-game comparison](../tools/results/moe_black_comparison_20261125/REPORT.md):

- [Original MoE](../tools/results/moe_black_4t_7s_20261125/LIVE_REPORT.md),
  using the bundled Rapfi primary with Alpha proposals.
- [Development Rapfi MoE](../tools/results/moe_rapfi_dev_black_4t_7s_20261125/LIVE_REPORT.md),
  using `GOMOKU_PRIMARY_PROGRAM` to select the pinned Rapfi 0.44.1 CPU build,
  preserving Alpha, routing and verification. Its companion model is updated;
  its NNUE weights match the bundled files. See the
  [pinned source/model profile](sangin-rapfi-update.md).

`GOMOKU_PRIMARY_PROGRAM` selects the primary inside MoE;
`SANGIN_RAPFI_PROGRAM` instead selects the standalone Sangin Rapfi route.
Each audit records the executable/model hashes and exact overrides. An optional
`--cpu-sets` list assigns each concurrent game to its own four logical CPUs.
Neither partial results nor the earlier standalone Rapfi pair admits an MoE
profile to the default Sangin route. Any eventual admission applies only to the
tested Black criterion, not a White or universal unbeaten claim.

An [original-primary / development-proposer experiment](moe-dual-rapfi.md)
now uses `GOMOKU_PROPOSAL_PROGRAM`. It preserves the original primary and
considers development/Alpha candidates only through complete common-depth
arbitration. It remains separate from both measured profiles above.

The target is the user's Intel Core m3-8100Y. The user will rebuild there and
reports that seven seconds on this server approximates ten seconds on the
m3. Consequently the server acceptance clock is 7000 ms, while the production
source default is 10000 ms. This empirical speed comparison does not establish
identical search trees or results across machines. No CPU-specific build profile
or prebuilt target executable is required by this change.

## Why it loses

The historical fixed-version council audit finished 36 games with 31 non-losses:
Rapfi 6 wins / 4 losses / 8 draws; Alpha 13 wins / 1 loss / 4 draws. It used
six requested workers, a five-second nominal clock and learned experience;
Niren was absent. It is not evidence for four-thread, ten-second deployment.

The [historical loss extraction](../tools/results/moe_4t_10s_20261125/historical-loss-analysis.json)
shows three Rapfi White losses becoming adversely evaluated at board plies
1, 3 and 1. The first reported negative mate evaluations appeared at plies
5, 21 and 15. These are engine evaluations, not independent game-theoretic
proofs. In the center/White loss the council kept the primary eight times,
abstained for shallow depth six times, and promoted no candidate. In another
White loss it kept thirteen times and promoted none. Dividing the search clock
among proposal generation and complete MultiPV arbitration often failed to
produce a sufficiently deep alternative.

There were also concrete resource/control problems:

- The source default recreated expert processes each move, losing retained
  search tables, and gave only two of four workers to Rapfi while the local
  search and Alpha consumed the other two.
- The production clock was hard-coded to 5000 ms. Verification, retry waits,
  optional rescue, rollout, and local fallback could consume additional time.
- The Windows match GUI had an independent old MoE path. Its external opponent
  path still sent `max_depth` equal to the UI level, weakening opponents, and
  had a separate much longer wait policy. Such games cannot validate strength.
- A positive experience weight is not a non-loss certificate. The book pilot
  accepted opening entries weighted 20/76 and 20/56, then lost after an unseen
  opponent continuation. A failed bounded VCF/VCT check also means unknown,
  rather than a proof that its candidate is safe.

Fresh center/White tests reproduced losses with normal AB routing, draw utility,
MCTS and the previous positive experience book. The weakness therefore remains
in move selection and long tactical/positional consequences after these clock
repairs. Merely setting draw utility or adding another expert did not repair it.

## Source changes

`choose_strong_move` now uses the retained expert route by default. On a
four-worker device it uses three AB workers and one Alpha worker; preliminary
local proofs run before those experts. If Alpha is absent, AB can use all four.
MCTS, council, symmetry, judge and rollout paths share the configured worker
limit. Judge/rollout fan-out no longer multiplies the worker budget.

Every production move starts one monotonic deadline. Endgame analysis is counted
in the move clock, and the remaining budget leaves space for tactical checking
and cleanup. External initialization, reading, verification and optional further
searches share that deadline. Rescue no longer adds time outside the move cap.
`GOMOKU_TURN_MS` selects 100..10000 ms; unset or malformed values use 10000 ms.

A retained child receives a smaller protocol allocation to leave time for its
response. If it misses the shared deadline after reporting a complete AB
iteration, the router preserves that completed iteration and reaps the child.
It never substitutes a partial deeper MultiPV leader. A child without a usable
completed result fails normally. The trace reports `deadline_fallback`.

The Windows match GUI now uses the same strong route and shared external
adapter. Its extracted resource names match the adapter's runtime layout. Reset
cancels prior work; closing joins the worker and closes retained sessions before
removing temporary engine files. The Windows build and timing still require
validation on the target device; this session compiled and ran Linux only.

The benchmark gives the opponent its explicit worker budget and outer clock.
Rapfi retains its table as well. Protocol failures and over-clock games fail
acceptance instead of being counted as engine wins. Niren (ID 6) now participates
in nine-star-point cases and the acceptance runner. Three opponents require
54 complete games, not 36. Historical reports retain their historical meaning.

## Evidence and reproduction

The [7-second diagnostic report](../tools/results/moe_4t_7s_20261125/REPORT.md)
links every fresh game. Each used four SMT threads on two physical server cores.
Different routing profiles are kept separate; their scores are not combined
into a fixed-version acceptance result. The default route lost to Rapfi at
37 plies and beat Niren at 72 plies. The nonloss Alpha profile lost at 77 plies;
the default Alpha profile has not been rated in this run.

All 15 CTest entries passed. The acceptance-runner entry includes 24 Python
tests, including the 54-game requirement and rejection of time overruns. Native
session tests cover stalled children, cancellation, cleanup/reset and recovery
of the last complete iteration after a partial deeper one. None of these
software tests establishes playing strength.

Build on this server with independent build and engine worker limits:

```sh
cmake -S . -B build/linux-4t -DCMAKE_BUILD_TYPE=Release
cmake --build build/linux-4t --parallel 18
ctest --test-dir build/linux-4t --output-on-failure -j 8
```

A fresh server acceptance run uses an empty output directory and freezes its
binary, configuration identities and any explicit experience book:

```sh
python3 scripts/validate_star_points.py \
  --binary build/linux-4t/engine_benchmark \
  --threads 4 --turn-ms 7000 --opponents rapfi alpha niren \
  --jobs 4 --order hard-first --fail-fast \
  --output tools/results/moe_7s_fresh
```

Clear experimental `GOMOKU_*` routing variables when testing the default. A
fail-fast partial run never passes. Since fresh losses already falsify the gate,
this revision does not claim completion of a 54-game audit. The acceptance
orchestrator uses POSIX process-group timeout cleanup; Windows can run native
`engine_benchmark.exe --star-case OPPONENT CASE 4 RUNTIME_ROOT` cases individually.

On the target device, rebuild the same sources using its native toolchain,
use four engine workers, and leave `GOMOKU_TURN_MS` unset for the 10000 ms cap.
Run games serially there. Recheck the actual response clock, legal moves,
all nine starts and both colors before treating any build as non-losing.
