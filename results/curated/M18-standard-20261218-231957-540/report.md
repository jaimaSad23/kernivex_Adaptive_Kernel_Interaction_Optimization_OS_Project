# KERNIVEX benchmark results

Profile **standard**. Accepted **720/720** runs.
Recorded power mode: unrecorded.
separate 10% process run; measured controller starts cold

Paired P99 difference is treatment minus baseline in microseconds. Negative values favor the treatment.
Intervals use 2000 deterministic paired-seed bootstrap samples. One-seed comparisons have no interval.

| Treatment | Baseline | Workload | Bytes | Pairs | Median difference (us) | 95% interval (us) |
|---|---|---|---:|---:|---:|---|
| jaco | independent | alternating | 256 | 5 | -864.20 | -8620.52 to 19334.84 |
| predictive | jaco | alternating | 256 | 5 | 29.34 | -15991.29 to 9745.10 |
| jaco-x | predictive | alternating | 256 | 5 | 34.41 | -6406.33 to 994.97 |
| jaco-x | fixed-calibrated | alternating | 256 | 5 | 468.36 | -1082.05 to 3350.74 |
| jaco | independent | alternating | 4096 | 5 | 140.14 | -6541.74 to 18033.29 |
| predictive | jaco | alternating | 4096 | 5 | -416.28 | -20490.56 to 11418.22 |
| jaco-x | predictive | alternating | 4096 | 5 | 1138.29 | -1633.82 to 11181.04 |
| jaco-x | fixed-calibrated | alternating | 4096 | 5 | 4126.82 | 2062.62 to 11549.32 |
| jaco | independent | bursty | 256 | 5 | 2840.34 | -2819.49 to 5689.50 |
| predictive | jaco | bursty | 256 | 5 | -4094.17 | -7242.58 to 1360.32 |
| jaco-x | predictive | bursty | 256 | 5 | 613.20 | -1750.37 to 14020.58 |
| jaco-x | fixed-calibrated | bursty | 256 | 5 | 1822.59 | 1237.24 to 13734.19 |
| jaco | independent | bursty | 4096 | 5 | -2645.14 | -11915.38 to 7257.96 |
| predictive | jaco | bursty | 4096 | 5 | 1943.87 | -7871.60 to 9846.83 |
| jaco-x | predictive | bursty | 4096 | 5 | -3256.79 | -23853.62 to 2255.85 |
| jaco-x | fixed-calibrated | bursty | 4096 | 5 | 601.55 | -3326.75 to 2531.99 |
| jaco | independent | deadline | 256 | 5 | 6001.98 | 157.50 to 50594.57 |
| predictive | jaco | deadline | 256 | 5 | 6192.45 | -30188.69 to 18222.76 |
| jaco-x | predictive | deadline | 256 | 5 | -21597.14 | -33774.31 to -543.89 |
| jaco-x | fixed-calibrated | deadline | 256 | 5 | 161.77 | -7307.99 to 2844.45 |
| jaco | independent | deadline | 4096 | 5 | -3647.44 | -12468.21 to 9932.28 |
| predictive | jaco | deadline | 4096 | 5 | 920.37 | -6041.25 to 15108.93 |
| jaco-x | predictive | deadline | 4096 | 5 | -347.45 | -8842.05 to 9835.66 |
| jaco-x | fixed-calibrated | deadline | 4096 | 5 | 4168.08 | -25964.72 to 10897.20 |
| jaco | independent | mixed | 256 | 5 | 13923.08 | 50.08 to 47283.24 |
| predictive | jaco | mixed | 256 | 5 | 4539.63 | -1415.51 to 16675.05 |
| jaco-x | predictive | mixed | 256 | 5 | -17532.50 | -46134.45 to -873.81 |
| jaco-x | fixed-calibrated | mixed | 256 | 5 | 178.69 | 171.62 to 2004.22 |
| jaco | independent | mixed | 4096 | 5 | -269.21 | -18106.11 to 13701.74 |
| predictive | jaco | mixed | 4096 | 5 | 5302.78 | -13727.66 to 15456.01 |
| jaco-x | predictive | mixed | 4096 | 5 | -161.34 | -14957.62 to 7838.40 |
| jaco-x | fixed-calibrated | mixed | 4096 | 5 | 318.02 | -13563.92 to 9786.92 |
| jaco | independent | slow-consumer | 256 | 5 | 20030.98 | 1679.26 to 39615.29 |
| predictive | jaco | slow-consumer | 256 | 5 | 6351.99 | -16612.08 to 11664.82 |
| jaco-x | predictive | slow-consumer | 256 | 5 | -18758.31 | -35571.38 to 1682.14 |
| jaco-x | fixed-calibrated | slow-consumer | 256 | 5 | 3565.25 | 1596.54 to 8022.77 |
| jaco | independent | slow-consumer | 4096 | 5 | 0.00 | -11025.31 to 763.81 |
| predictive | jaco | slow-consumer | 4096 | 5 | 1858.13 | -7335.13 to 9093.38 |
| jaco-x | predictive | slow-consumer | 4096 | 5 | 7509.49 | -9093.38 to 10819.72 |
| jaco-x | fixed-calibrated | slow-consumer | 4096 | 5 | 6343.40 | 2153.54 to 11478.72 |
| jaco | independent | steady | 256 | 5 | 13100.91 | -270.58 to 39790.12 |
| predictive | jaco | steady | 256 | 5 | 420.44 | -13657.88 to 22617.61 |
| jaco-x | predictive | steady | 256 | 5 | -22781.13 | -49103.53 to -1584.14 |
| jaco-x | fixed-calibrated | steady | 256 | 5 | 166.38 | -7501.93 to 190.19 |
| jaco | independent | steady | 4096 | 5 | -795.20 | -25522.23 to 16092.81 |
| predictive | jaco | steady | 4096 | 5 | 800.77 | -2426.66 to 21049.59 |
| jaco-x | predictive | steady | 4096 | 5 | -1585.77 | -18815.17 to 394.45 |
| jaco-x | fixed-calibrated | steady | 4096 | 5 | 5523.75 | -3658.92 to 15070.35 |
