# Dual Rapfi MoE pilot — rejected

The original Rapfi stays primary, development Rapfi only nominates candidates, and the original performs common-depth arbitration. Four workers and one 7000 ms server move clock are shared. This is a separate opt-in profile, not default Sangin.

**The admission gate is already failed:** normal Black losses occurred against Rapfi in cases 0 and 16. The full 27-game gate will not be started for this failed profile. The final pilot case was intentionally stopped after the failed gate was established. It is incomplete and is not counted as a draw or a loss. The completed result is **1 win, 2 losses; 1 incomplete**.

| Pilot game | Result | Plies | Candidate max ms | Opponent max ms |
|---|---|---:|---:|---:|
| [rapfi_00.log](pilot/rapfi_00.log) | L | 112 | 6096 | 6430 |
| [rapfi_04.log](pilot/rapfi_04.log) | Stopped, incomplete | — | — | — |
| [rapfi_16.log](pilot/rapfi_16.log) | L | 102 | 6505 | 6426 |
| [alpha_12.log](pilot/alpha_12.log) | W | 55 | 6239 | 6547 |

## Practical finding

Keeping the original primary does not keep its previous search result: its initial search now receives two workers and only part of the clock, while the development proposal and common comparison consume the rest. More candidate diversity can therefore lose depth. In case 16, common arbitration abstained for insufficient depth 17 times, completed 14 comparisons and promoted twice; in case 0 it completed 24 comparisons and promoted four times yet still lost. Thus the regression is not explained solely by a comparison never completing. This pilot does not isolate a causal losing move.

All 17 CTest entries passed. Additional checks verify stalled proposal cleanup and rejection of changed proposal configurations on audit resume. The [HTTP smoke](http-smoke.json) returned a legal reply in 5768 ms and confirms actual candidate routing. Software checks establish behavior, not non-loss.

The [historical-position probe](probe-original-loss-62.log) is diagnostic only. Engine, model and frozen executable identities are in [the pilot manifest](pilot/manifest.json). No GPU is used. Windows/m3 execution has not been tested. The source default remains the original standalone Sangin profile.

[Implementation and target commands](../../../docs/moe-dual-rapfi.md).
