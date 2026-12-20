# RQ5: log-processing demo comparison

Every run processed the same generated log; application results were verified identical across all variants.

| variant | runs | median time (s) | median IPC P99 (us) | lines/s |
|---|---|---|---|---|
| camo | 5 | 1.472 | 6136.2 | 135840 |
| drab | 5 | 2.055 | 5838.4 | 97304 |
| fixed-calibrated | 5 | 0.830 | 1478.9 | 241053 |
| independent | 5 | 1.481 | 5723.3 | 135084 |
| jaco-x | 5 | 1.503 | 5955.7 | 133028 |
| static-pipe | 5 | 2.401 | 6322.1 | 83295 |
| static-shm | 5 | 0.826 | 1379.4 | 242246 |
| static-socket | 5 | 9.395 | 13334.1 | 21289 |

## Paired comparisons (ratio < 1 = treatment better)

| treatment | baseline | time ratio | time verdict | P99 ratio | P99 verdict |
|---|---|---|---|---|---|
| camo | fixed-calibrated | 1.746 | worse | 4.108 | worse |
| camo | static-pipe | 0.613 | better | 0.961 | inconclusive |
| camo | static-shm | 1.782 | worse | 4.317 | worse |
| camo | static-socket | 0.157 | better | 0.456 | better |
| drab | fixed-calibrated | 2.477 | worse | 3.870 | worse |
| drab | static-pipe | 0.860 | inconclusive | 0.933 | inconclusive |
| drab | static-shm | 2.527 | worse | 4.191 | worse |
| drab | static-socket | 0.217 | better | 0.421 | better |
| fixed-calibrated | static-pipe | 0.349 | better | 0.234 | better |
| fixed-calibrated | static-shm | 1.020 | inconclusive | 1.062 | worse |
| fixed-calibrated | static-socket | 0.088 | better | 0.110 | better |
| independent | fixed-calibrated | 1.784 | worse | 3.870 | worse |
| independent | static-pipe | 0.622 | better | 0.905 | better |
| independent | static-shm | 1.821 | worse | 4.191 | worse |
| independent | static-socket | 0.158 | better | 0.425 | better |
| jaco-x | fixed-calibrated | 1.796 | worse | 4.027 | worse |
| jaco-x | static-pipe | 0.626 | better | 0.951 | inconclusive |
| jaco-x | static-shm | 1.828 | worse | 4.317 | worse |
| jaco-x | static-socket | 0.161 | better | 0.447 | better |

Verdicts come from measured runs only. "inconclusive" means the 95% interval includes 1.0.
