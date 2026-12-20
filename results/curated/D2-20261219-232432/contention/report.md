# KERNIVEX benchmark results

Profile **contention**. Accepted **270/270** runs.
Recorded power mode: Balanced.
separate 10% process run; measured controller starts cold

Paired P99 difference is treatment minus baseline in microseconds. Negative values favor the treatment.
Intervals use 2000 deterministic paired-seed bootstrap samples. One-seed comparisons have no interval.

| Treatment | Baseline | Workload | Bytes | Pairs | Median difference (us) | 95% interval (us) |
|---|---|---|---:|---:|---:|---|
| camo@cpu | camo@none | alternating | 256 | 5 | 478.73 | -243663.30 to 5873.86 |
| camo@memory | camo@none | alternating | 256 | 5 | 0.00 | -237211.16 to 148464.55 |
| fixed-calibrated@cpu | fixed-calibrated@none | alternating | 256 | 5 | 603.96 | -12626.96 to 100758.23 |
| fixed-calibrated@memory | fixed-calibrated@none | alternating | 256 | 5 | 15701.28 | -24114.49 to 442560.85 |
| jaco-x@cpu | jaco-x@none | alternating | 256 | 5 | 1615.99 | -12157.29 to 15983.71 |
| jaco-x@memory | jaco-x@none | alternating | 256 | 5 | 421.84 | -23479.05 to 69900.27 |
| static-pipe@cpu | static-pipe@none | alternating | 256 | 5 | -377.21 | -45332.32 to 12599.17 |
| static-pipe@memory | static-pipe@none | alternating | 256 | 5 | 2581.22 | -42535.43 to 16800.23 |
| static-shm@cpu | static-shm@none | alternating | 256 | 5 | 25.95 | -31980.88 to 321389.60 |
| static-shm@memory | static-shm@none | alternating | 256 | 5 | 3444.06 | -19568.37 to 149909.35 |
| static-socket@cpu | static-socket@none | alternating | 256 | 5 | 4521.58 | -221006.36 to 194405.09 |
| static-socket@memory | static-socket@none | alternating | 256 | 5 | 12411.33 | -177663.76 to 1195413.74 |
| camo@none | fixed-calibrated@none | alternating | 256 | 5 | 1029.00 | -15877.82 to 255985.56 |
| jaco-x@none | fixed-calibrated@none | alternating | 256 | 5 | 98.26 | -16984.65 to 51487.62 |
| camo@cpu | fixed-calibrated@cpu | alternating | 256 | 5 | 2623.01 | -16601.91 to 6239.41 |
| jaco-x@cpu | fixed-calibrated@cpu | alternating | 256 | 5 | 1713.35 | -88693.98 to 33247.48 |
| camo@memory | fixed-calibrated@memory | alternating | 256 | 5 | 915.87 | -423786.44 to 306820.36 |
| jaco-x@memory | fixed-calibrated@memory | alternating | 256 | 5 | -14425.83 | -414552.27 to 94739.68 |
| camo@cpu | camo@none | bursty | 256 | 5 | -1644.24 | -22115.97 to 210182.87 |
| camo@memory | camo@none | bursty | 256 | 5 | 6121.91 | -13560.81 to 32505.44 |
| fixed-calibrated@cpu | fixed-calibrated@none | bursty | 256 | 5 | -15826.06 | -81005.07 to 32528.58 |
| fixed-calibrated@memory | fixed-calibrated@none | bursty | 256 | 5 | 2779.41 | -76048.74 to 50137.39 |
| jaco-x@cpu | jaco-x@none | bursty | 256 | 5 | 5829.19 | 1928.84 to 123539.11 |
| jaco-x@memory | jaco-x@none | bursty | 256 | 5 | 2176.96 | -3106.44 to 10931.86 |
| static-pipe@cpu | static-pipe@none | bursty | 256 | 5 | 1567.91 | -1615.83 to 11137.73 |
| static-pipe@memory | static-pipe@none | bursty | 256 | 5 | 5646.60 | 1103.05 to 92184.42 |
| static-shm@cpu | static-shm@none | bursty | 256 | 5 | 627.78 | -342820.94 to 4200.77 |
| static-shm@memory | static-shm@none | bursty | 256 | 5 | 1835.23 | -219812.57 to 6422.29 |
| static-socket@cpu | static-socket@none | bursty | 256 | 5 | 13784.72 | -24720.48 to 283722.32 |
| static-socket@memory | static-socket@none | bursty | 256 | 5 | 5593.50 | -5954.97 to 77386.56 |
| camo@none | fixed-calibrated@none | bursty | 256 | 5 | -168.60 | -79026.61 to 30432.68 |
| jaco-x@none | fixed-calibrated@none | bursty | 256 | 5 | -12052.27 | -78208.24 to 6196.45 |
| camo@cpu | fixed-calibrated@cpu | bursty | 256 | 5 | 1548.85 | 334.22 to 181127.52 |
| jaco-x@cpu | fixed-calibrated@cpu | bursty | 256 | 5 | 9300.24 | 3787.07 to 97206.99 |
| camo@memory | fixed-calibrated@memory | bursty | 256 | 5 | 1698.14 | -15605.62 to 25216.77 |
| jaco-x@memory | fixed-calibrated@memory | bursty | 256 | 5 | -6813.81 | -42064.31 to 10984.72 |
| camo@cpu | camo@none | steady | 256 | 5 | 108.37 | 67.68 to 1546.16 |
| camo@memory | camo@none | steady | 256 | 5 | 4723.07 | 958.26 to 86506.91 |
| fixed-calibrated@cpu | fixed-calibrated@none | steady | 256 | 5 | 132.34 | -0.84 to 14589.20 |
| fixed-calibrated@memory | fixed-calibrated@none | steady | 256 | 5 | 28835.49 | 53.07 to 186177.67 |
| jaco-x@cpu | jaco-x@none | steady | 256 | 5 | 1930.15 | -12135.57 to 50404.31 |
| jaco-x@memory | jaco-x@none | steady | 256 | 5 | 3710.98 | -11871.29 to 28507.30 |
| static-pipe@cpu | static-pipe@none | steady | 256 | 5 | 1146.59 | -8506.10 to 49492.92 |
| static-pipe@memory | static-pipe@none | steady | 256 | 5 | 929.33 | -28861.65 to 17901.74 |
| static-shm@cpu | static-shm@none | steady | 256 | 5 | 5808.19 | -1.59 to 149678.90 |
| static-shm@memory | static-shm@none | steady | 256 | 5 | 3618.34 | 13.50 to 99625.57 |
| static-socket@cpu | static-socket@none | steady | 256 | 5 | 22627.32 | 4724.53 to 307730.49 |
| static-socket@memory | static-socket@none | steady | 256 | 5 | 36786.56 | 22217.80 to 147976.31 |
| camo@none | fixed-calibrated@none | steady | 256 | 5 | 630.23 | -61618.71 to 5251.70 |
| jaco-x@none | fixed-calibrated@none | steady | 256 | 5 | 100.30 | -62159.97 to 12986.26 |
| camo@cpu | fixed-calibrated@cpu | steady | 256 | 5 | 585.96 | -74560.14 to 1738.37 |
| jaco-x@cpu | fixed-calibrated@cpu | steady | 256 | 5 | 104.49 | -26243.24 to 9023.06 |
| camo@memory | fixed-calibrated@memory | steady | 256 | 5 | 1519.44 | -157723.73 to 62923.12 |
| jaco-x@memory | fixed-calibrated@memory | steady | 256 | 5 | -22061.03 | -185062.70 to 3629.21 |
