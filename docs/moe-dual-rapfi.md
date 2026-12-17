# Original-primary / development-proposer MoE

2026-11-25. This is an **opt-in experiment**, not the default Sangin engine.
The existing MoE has one Black loss in its 27-game gate; replacing its primary
with development Rapfi increased that to four. See the
[completed comparison](../tools/results/moe_black_comparison_20261125/REPORT.md).

The later user criterion allows losses if this profile earns more total points
than current single Rapfi. A fresh matched **54-game comparison** finished at
**23 wins / 3 draws / 1 loss for each profile (24.5 points each)**. The dual
profile gained 1 point against Alpha and lost 0.5 + 0.5 against Rapfi. Net gain
is zero, so the current single Rapfi default remains. All games used four workers
and a 7000 ms server move cap, with no invalid or over-clock results. See the
[complete deployment comparison](../tools/results/sangin_single_vs_dual_20261125/REPORT.md).
These fresh cohorts are separate from the historical pilot described below.

## Routing

`GOMOKU_PROPOSAL_PROGRAM` names an independent development Rapfi executable.
The primary stays the bundled Rapfi unless explicitly overridden by the
separate `GOMOKU_PRIMARY_PROGRAM` setting. The supplied launcher clears that
override and earlier research options.

At four workers, proposal generation uses **2 original Rapfi AB + 1 development
Rapfi AB + 1 Alpha**. A separate retained process is used for development AB;
the existing MCTS process is not reused as though it were AB. Missing proposal
files leave the ordinary primary/Alpha route in place. This optional route is
for AB; it does not add the development proposer to an MCTS primary.

Distinct legal candidates, folded only for actual board symmetries, are compared
by **the original primary with all four workers**, after all proposal workers
have joined. No development score is averaged or compared against original
scores. Promotion requires complete MultiPV coverage at a common depth at least
as deep as the initial baseline. Errors, partial results and shallower results
abstain. Positive primary mate results remain protected by the existing selector.

If the legal proposals agree, the remaining comparison time instead deepens the
retained original primary with all four workers. A positive mate does not need
that extra search. Immediate wins/blocks and bounded local proofs precede the
expert phases.

The existing move deadline remains absolute. With no explicit council budget,
55% of the existing expert-phase budget (capped at 4000 ms) is reserved for the
common comparison. Proposal generation receives the remainder. The overall
device default is 10000 ms; server trials use 7000 ms. This divides the same
clock, never adds comparison time outside it. Lower worker budgets exclude
Alpha first to keep one primary worker and one proposal worker; with one worker
the optional proposal is disabled.

## Validation

All 17 CTest entries passed, including new process fixtures for independent AB
proposal selection, full-worker arbitration, agreement continuation, illegal
proposal rejection and cancellation. Existing common-search tests cover partial
iterations, insufficient depth, ties and positive mate protection. These tests
verify routing contracts, not strength.

An actual seven-second probe at a historical loss position returned a legal move
in 5954 ms. Its candidates agreed, so the unused comparison phase deepened the
original primary. Fresh pilot games then test four historical loss starts:
Rapfi cases 16, 0, 4 and Alpha case 12, all candidate Black. The pilot finished three games: **Alpha case 12 win (55 plies), Rapfi case 0
loss (112 plies), Rapfi case 16 loss (102 plies)**. Rapfi case 4 was stopped
after admission had failed and is not a draw. The full 27-game gate was not
started; the candidate is rejected for default admission. Full raw logs and
identities are in
[`tools/results/moe_dual_rapfi_4t_7s_20261125`](../tools/results/moe_dual_rapfi_4t_7s_20261125).
Suffix probes are diagnostics and never acceptance wins. A pilot pass does not
admit the engine: all 27 fresh Black games must pass before default admission.

## Windows target

Rebuild on the m3-8100Y as requested:

```powershell
.\scripts\build_windows.ps1 -Jobs 4 -Test
.\scripts\build_sangin_rapfi.ps1 -Jobs 4
.\scripts\start_sangin_dual_rapfi.ps1
```

The launcher selects `--sangin-candidate`, original primary, development
proposal and a 10000 ms CPU clock, then restores the calling shell environment.
Normal Sangin startup is unchanged. The development source/model hashes remain
in [the pinned profile](../deploy/sangin-rapfi/manifest.json). Windows execution,
target speed and playing strength have not been established on this server.

A fresh full server gate, if the pilot warrants it:

```bash
GOMOKU_PROPOSAL_PROGRAM="$PWD/.run/sangin-rapfi/runtime/pbrain-rapfi" \
GOMOKU_BENCH_TRACE=1 python3 scripts/validate_star_points.py \
  --binary build/linux-4t/engine_benchmark --runtime third_party/runtime \
  --threads 4 --turn-ms 7000 --candidate-color black \
  --opponents rapfi alpha niren --jobs 6 \
  --cpu-sets 2,3,20,21 4,5,22,23 6,7,24,25 8,9,26,27 10,11,28,29 12,13,30,31 \
  --output tools/results/moe_dual_fresh
```
