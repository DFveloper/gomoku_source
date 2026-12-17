# Fixed-version nine-star-point audit

Completed: 27/27. Accepted: 26/27. Gate: **FAIL**.

15×15, Black starts at each combination of rows/columns 4, 8 and 12 (one-based). The candidate plays Black only against the selected opponents. Only the first Black stone is fixed. Draws require 225 played stones. Missing, invalid and lost games cannot pass.

| Opponent | Wins | Losses | Full-board draws | Invalid | Pending |
|---|---:|---:|---:|---:|---:|
| rapfi | 5 | 1 | 3 | 0 | 0 |
| alpha | 8 | 0 | 1 | 0 | 0 |
| niren | 9 | 0 | 0 | 0 | 0 |

| Black start | rapfi, candidate Black | alpha, candidate Black | niren, candidate Black |
|---|---|---|---|
| (4, 4) | [D, 225 plies](rapfi_00.log) | [D, 225 plies](alpha_00.log) | [W, 25 plies](niren_00.log) |
| (4, 8) | [W, 61 plies](rapfi_02.log) | [W, 35 plies](alpha_02.log) | [W, 29 plies](niren_02.log) |
| (4, 12) | [D, 225 plies](rapfi_04.log) | [W, 63 plies](alpha_04.log) | [W, 21 plies](niren_04.log) |
| (8, 4) | [W, 61 plies](rapfi_06.log) | [W, 33 plies](alpha_06.log) | [W, 21 plies](niren_06.log) |
| (8, 8) | [W, 55 plies](rapfi_08.log) | [W, 31 plies](alpha_08.log) | [W, 27 plies](niren_08.log) |
| (8, 12) | [W, 65 plies](rapfi_10.log) | [W, 35 plies](alpha_10.log) | [W, 29 plies](niren_10.log) |
| (12, 4) | [D, 225 plies](rapfi_12.log) | [W, 59 plies](alpha_12.log) | [W, 23 plies](niren_12.log) |
| (12, 8) | [W, 35 plies](rapfi_14.log) | [W, 37 plies](alpha_14.log) | [W, 27 plies](niren_14.log) |
| (12, 12) | [L, 104 plies](rapfi_16.log) | [W, 65 plies](alpha_16.log) | [W, 27 plies](niren_16.log) |

This report contains one fixed executable/model version. Training episodes and counterfactual tail replays are excluded. Opponent processes play every subsequent move; the nominal protocol budget is 7000 ms. Actual response times appear in the raw logs. Hashes and settings are in [manifest.json](manifest.json).
