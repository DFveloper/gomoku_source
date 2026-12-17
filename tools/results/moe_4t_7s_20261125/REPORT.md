# Server 7-second, 4-thread diagnostics

Not an undefeated release. These are separate profiles, each tested once from Black center with the candidate as White. They are not one fixed-version 54-game acceptance run.

Each game was pinned to four SMT threads on two physical cores. Candidate and opponent both used a 7000 ms outer move limit and up to four search workers. Opponent Rapfi retained its search table. Runtime/model identities are in the manifests.

| Profile | Opponent | Result | Plies | Candidate max ms | Opponent max ms |
|---|---|---|---:|---:|---:|
| [rapfi-normal.log](rapfi-normal.log) | Rapfi | Loss | 37 | 6349 | 6399 |
| [rapfi-nonloss.log](rapfi-nonloss.log) | Rapfi | Loss | 47 | 6703 | 6376 |
| [alpha-nonloss.log](alpha-nonloss.log) | Alpha | Loss | 77 | 6692 | 6570 |
| [niren-normal.log](niren-normal.log) | Niren | Win | 72 | 6355 | 6522 |
| [alternatives/mcts.log](alternatives/mcts.log) | Rapfi | Loss | 35 | 6141 | 6414 |
| [alternatives/book.log](alternatives/book.log) | Rapfi | Loss | 53 | 6356 | 6378 |

Normal is the source default; nonloss, MCTS and book profiles remain opt-in. Alpha was tested with the nonloss profile, so its default-profile result is unknown. No completed game exceeded the server 7-second move cap. This is timing evidence for these games, not a worst-case timing proof on the m3-8100Y. The user will rebuild on that device and use the native 10-second clock.

The earlier 10-second pilot is separate. Its stateless Rapfi response failure is invalid, and its interrupted Alpha and retained-referee Rapfi games are incomplete. They do not count as wins or draws.
