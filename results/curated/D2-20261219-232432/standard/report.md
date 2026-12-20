# KERNIVEX benchmark results

Profile **standard**. Accepted **720/720** runs.
Recorded power mode: Balanced.
separate 10% process run; measured controller starts cold

Paired P99 difference is treatment minus baseline in microseconds. Negative values favor the treatment.
Intervals use 2000 deterministic paired-seed bootstrap samples. One-seed comparisons have no interval.

| Treatment | Baseline | Workload | Bytes | Pairs | Median difference (us) | 95% interval (us) |
|---|---|---|---:|---:|---:|---|
| jaco | independent | alternating | 256 | 5 | 6458.56 | 4947.28 to 6634.50 |
| predictive | jaco | alternating | 256 | 5 | -1188.60 | -5156.79 to -220.20 |
| jaco-x | predictive | alternating | 256 | 5 | -6281.81 | -7104.65 to -4259.45 |
| jaco-x | fixed-calibrated | alternating | 256 | 5 | 75.82 | -214.82 to 2423.39 |
| jaco | independent | alternating | 4096 | 5 | 5343.03 | 2315.10 to 15436.33 |
| predictive | jaco | alternating | 4096 | 5 | 4392.34 | -1868.02 to 18129.11 |
| jaco-x | predictive | alternating | 4096 | 5 | -8974.19 | -35645.87 to -4934.20 |
| jaco-x | fixed-calibrated | alternating | 4096 | 5 | 208.99 | -2019.24 to 1379.23 |
| jaco | independent | bursty | 256 | 5 | 4951.03 | 3713.97 to 9340.30 |
| predictive | jaco | bursty | 256 | 5 | -5686.47 | -10190.79 to -4746.32 |
| jaco-x | predictive | bursty | 256 | 5 | 281.33 | -705.10 to 1099.07 |
| jaco-x | fixed-calibrated | bursty | 256 | 5 | 2371.05 | -804.85 to 2751.27 |
| jaco | independent | bursty | 4096 | 5 | 1859.76 | 314.27 to 3956.30 |
| predictive | jaco | bursty | 4096 | 5 | 153.27 | -1540.99 to 2480.84 |
| jaco-x | predictive | bursty | 4096 | 5 | -3166.65 | -5559.98 to 0.00 |
| jaco-x | fixed-calibrated | bursty | 4096 | 5 | 1759.76 | -5395.65 to 3728.88 |
| jaco | independent | deadline | 256 | 5 | -330.94 | -353.97 to 1659.52 |
| predictive | jaco | deadline | 256 | 5 | -61.40 | -1700.16 to -6.17 |
| jaco-x | predictive | deadline | 256 | 5 | -170.02 | -496.53 to -134.62 |
| jaco-x | fixed-calibrated | deadline | 256 | 5 | 98.47 | 51.60 to 133.79 |
| jaco | independent | deadline | 4096 | 5 | 15261.86 | -488.12 to 15278.55 |
| predictive | jaco | deadline | 4096 | 5 | 0.00 | -3167.09 to 21796.86 |
| jaco-x | predictive | deadline | 4096 | 5 | -469.07 | -22578.70 to 2083.24 |
| jaco-x | fixed-calibrated | deadline | 4096 | 5 | 14783.34 | 12117.66 to 15295.58 |
| jaco | independent | mixed | 256 | 5 | -368.44 | -374.19 to 7854.03 |
| predictive | jaco | mixed | 256 | 5 | -3.01 | -8220.22 to 10945.78 |
| jaco-x | predictive | mixed | 256 | 5 | -151.99 | -11088.28 to -135.30 |
| jaco-x | fixed-calibrated | mixed | 256 | 5 | 89.76 | -66.35 to 120.67 |
| jaco | independent | mixed | 4096 | 5 | 887.79 | 29.63 to 7348.32 |
| predictive | jaco | mixed | 4096 | 5 | -337.16 | -6782.04 to 839.12 |
| jaco-x | predictive | mixed | 4096 | 5 | 2264.58 | -2092.96 to 16826.43 |
| jaco-x | fixed-calibrated | mixed | 4096 | 5 | 2576.54 | 252.33 to 18029.09 |
| jaco | independent | slow-consumer | 256 | 5 | 40026.16 | 35549.79 to 41805.68 |
| predictive | jaco | slow-consumer | 256 | 5 | 0.00 | 0.00 to 605.08 |
| jaco-x | predictive | slow-consumer | 256 | 5 | -41805.68 | -42595.93 to -40026.16 |
| jaco-x | fixed-calibrated | slow-consumer | 256 | 5 | 550.02 | -2557.05 to 1094.71 |
| jaco | independent | slow-consumer | 4096 | 5 | 8260.23 | 4710.73 to 38980.49 |
| predictive | jaco | slow-consumer | 4096 | 5 | 320.07 | -30957.73 to 960.24 |
| jaco-x | predictive | slow-consumer | 4096 | 5 | -630.66 | -960.24 to 5152.11 |
| jaco-x | fixed-calibrated | slow-consumer | 4096 | 5 | 7629.57 | 7466.03 to 12692.79 |
| jaco | independent | steady | 256 | 5 | -321.20 | -533.65 to 28883.95 |
| predictive | jaco | steady | 256 | 5 | -35.87 | -8692.52 to 74.67 |
| jaco-x | predictive | steady | 256 | 5 | -139.40 | -20744.77 to -106.49 |
| jaco-x | fixed-calibrated | steady | 256 | 5 | 126.06 | 74.59 to 139.76 |
| jaco | independent | steady | 4096 | 5 | 14961.14 | 14436.43 to 22672.76 |
| predictive | jaco | steady | 4096 | 5 | -153.27 | -8031.08 to 18004.30 |
| jaco-x | predictive | steady | 4096 | 5 | 330.30 | -9415.60 to 6095.66 |
| jaco-x | fixed-calibrated | steady | 4096 | 5 | 16373.80 | 15365.45 to 23972.30 |
