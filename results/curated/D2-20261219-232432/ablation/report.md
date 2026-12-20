# KERNIVEX benchmark results

Profile **ablation**. Accepted **420/420** runs.
Recorded power mode: Balanced.
separate 10% process run; measured controller starts cold

Paired P99 difference is treatment minus baseline in microseconds. Negative values favor the treatment.
Intervals use 2000 deterministic paired-seed bootstrap samples. One-seed comparisons have no interval.

| Treatment | Baseline | Workload | Bytes | Pairs | Median difference (us) | 95% interval (us) |
|---|---|---|---:|---:|---:|---|
| jaco-x | fixed-calibrated | alternating | 256 | 5 | 88.13 | 71.72 to 1947.99 |
| jaco-x-no-hysteresis | jaco-x | alternating | 256 | 5 | 48.21 | 15.83 to 13080.37 |
| jaco-x-no-migration | jaco-x | alternating | 256 | 5 | 10.50 | -1900.76 to 14439.86 |
| jaco-x-no-notify | jaco-x | alternating | 256 | 5 | 1.58 | -9.89 to 46892.78 |
| jaco-x-no-prediction | jaco-x | alternating | 256 | 5 | 9.70 | -1855.61 to 2397.49 |
| jaco-x-no-uncertainty | jaco-x | alternating | 256 | 5 | -6.59 | -130.02 to 18156.60 |
| jaco-x | fixed-calibrated | alternating | 4096 | 5 | 2326.47 | -242730.96 to 104846.45 |
| jaco-x-no-hysteresis | jaco-x | alternating | 4096 | 5 | -1226.83 | -5032.62 to 177247.14 |
| jaco-x-no-migration | jaco-x | alternating | 4096 | 5 | 2180.93 | -165030.75 to 7976.48 |
| jaco-x-no-notify | jaco-x | alternating | 4096 | 5 | 0.00 | -134932.25 to 11336.50 |
| jaco-x-no-prediction | jaco-x | alternating | 4096 | 5 | -1226.83 | -93196.14 to 34122.61 |
| jaco-x-no-uncertainty | jaco-x | alternating | 4096 | 5 | 3493.85 | -133650.81 to 22123.33 |
| jaco-x | fixed-calibrated | bursty | 256 | 5 | 2405.62 | 1743.65 to 14775.08 |
| jaco-x-no-hysteresis | jaco-x | bursty | 256 | 5 | 546.98 | -2725.32 to 99056.19 |
| jaco-x-no-migration | jaco-x | bursty | 256 | 5 | 196.56 | -4525.03 to 542.68 |
| jaco-x-no-notify | jaco-x | bursty | 256 | 5 | 25.31 | -9958.11 to 32866.21 |
| jaco-x-no-prediction | jaco-x | bursty | 256 | 5 | -461.86 | -14156.06 to 747.30 |
| jaco-x-no-uncertainty | jaco-x | bursty | 256 | 5 | -897.38 | -5661.46 to 3855.48 |
| jaco-x | fixed-calibrated | bursty | 4096 | 5 | -1251.49 | -63594.40 to 2805.24 |
| jaco-x-no-hysteresis | jaco-x | bursty | 4096 | 5 | 3055.81 | -293.12 to 68189.78 |
| jaco-x-no-migration | jaco-x | bursty | 4096 | 5 | 5289.33 | 3640.48 to 925932.69 |
| jaco-x-no-notify | jaco-x | bursty | 4096 | 5 | 4179.65 | 604.04 to 32091.95 |
| jaco-x-no-prediction | jaco-x | bursty | 4096 | 5 | 4133.59 | 2741.78 to 31077.67 |
| jaco-x-no-uncertainty | jaco-x | bursty | 4096 | 5 | 4961.49 | -722.01 to 62120.60 |
| jaco-x | fixed-calibrated | deadline | 256 | 5 | -363.44 | -23954.68 to 129.04 |
| jaco-x-no-hysteresis | jaco-x | deadline | 256 | 5 | 68.36 | 55.42 to 47608.42 |
| jaco-x-no-migration | jaco-x | deadline | 256 | 5 | 177.34 | 134.23 to 37723.46 |
| jaco-x-no-notify | jaco-x | deadline | 256 | 5 | 3.84 | -1888.18 to 19248.37 |
| jaco-x-no-prediction | jaco-x | deadline | 256 | 5 | 93.91 | 6.73 to 78945.05 |
| jaco-x-no-uncertainty | jaco-x | deadline | 256 | 5 | 1.66 | -867.21 to 81367.56 |
| jaco-x | fixed-calibrated | deadline | 4096 | 5 | 15205.22 | -93616.78 to 17226.99 |
| jaco-x-no-hysteresis | jaco-x | deadline | 4096 | 5 | 8266.20 | -459.83 to 78069.39 |
| jaco-x-no-migration | jaco-x | deadline | 4096 | 5 | -15077.46 | -16851.65 to -2407.88 |
| jaco-x-no-notify | jaco-x | deadline | 4096 | 5 | 1808.50 | -2268.33 to 49664.75 |
| jaco-x-no-prediction | jaco-x | deadline | 4096 | 5 | -459.83 | -41013.20 to 33085.40 |
| jaco-x-no-uncertainty | jaco-x | deadline | 4096 | 5 | 0.00 | -1494.23 to 9322.20 |
| jaco-x | fixed-calibrated | mixed | 256 | 5 | 86.44 | -33293.56 to 430.72 |
| jaco-x-no-hysteresis | jaco-x | mixed | 256 | 5 | 74.26 | -286.17 to 7601.91 |
| jaco-x-no-migration | jaco-x | mixed | 256 | 5 | 140.79 | -173.41 to 13679.26 |
| jaco-x-no-notify | jaco-x | mixed | 256 | 5 | 0.00 | -321.22 to 4178.70 |
| jaco-x-no-prediction | jaco-x | mixed | 256 | 5 | 0.00 | -309.74 to 72.00 |
| jaco-x-no-uncertainty | jaco-x | mixed | 256 | 5 | -1.71 | -308.03 to 108489.84 |
| jaco-x | fixed-calibrated | mixed | 4096 | 5 | 2041.55 | 200.53 to 164544.53 |
| jaco-x-no-hysteresis | jaco-x | mixed | 4096 | 5 | 1524.49 | -203039.61 to 250358.03 |
| jaco-x-no-migration | jaco-x | mixed | 4096 | 5 | -75.78 | -182040.74 to 20792.85 |
| jaco-x-no-notify | jaco-x | mixed | 4096 | 5 | -1383.94 | -206947.09 to 140.79 |
| jaco-x-no-prediction | jaco-x | mixed | 4096 | 5 | -423.59 | -170440.53 to 4613.43 |
| jaco-x-no-uncertainty | jaco-x | mixed | 4096 | 5 | -423.59 | -157246.04 to 670.79 |
| jaco-x | fixed-calibrated | slow-consumer | 256 | 5 | 550.02 | -13861.54 to 52453.53 |
| jaco-x-no-hysteresis | jaco-x | slow-consumer | 256 | 5 | 372.19 | -71444.37 to 24886.85 |
| jaco-x-no-migration | jaco-x | slow-consumer | 256 | 5 | 566.69 | -39259.03 to 126240.09 |
| jaco-x-no-notify | jaco-x | slow-consumer | 256 | 5 | 0.00 | -71646.89 to 561.08 |
| jaco-x-no-prediction | jaco-x | slow-consumer | 256 | 5 | 375.91 | -375.91 to 1141737.33 |
| jaco-x-no-uncertainty | jaco-x | slow-consumer | 256 | 5 | 185.17 | -375.91 to 541467.77 |
| jaco-x | fixed-calibrated | slow-consumer | 4096 | 5 | 7782.92 | 7392.10 to 499910.41 |
| jaco-x-no-hysteresis | jaco-x | slow-consumer | 4096 | 5 | 0.00 | -284048.02 to 1274.00 |
| jaco-x-no-migration | jaco-x | slow-consumer | 4096 | 5 | -10510.92 | -305985.61 to -8260.23 |
| jaco-x-no-notify | jaco-x | slow-consumer | 4096 | 5 | -316.90 | -123127.89 to 636.97 |
| jaco-x-no-prediction | jaco-x | slow-consumer | 4096 | 5 | 643.34 | 0.00 to 168904.17 |
| jaco-x-no-uncertainty | jaco-x | slow-consumer | 4096 | 5 | 0.00 | -265574.14 to 134576.00 |
| jaco-x | fixed-calibrated | steady | 256 | 5 | 81.46 | -56377.05 to 24004.27 |
| jaco-x-no-hysteresis | jaco-x | steady | 256 | 5 | 58.10 | -26492.87 to 65.94 |
| jaco-x-no-migration | jaco-x | steady | 256 | 5 | 143.18 | -2536.77 to 3522.49 |
| jaco-x-no-notify | jaco-x | steady | 256 | 5 | -3.47 | -26164.72 to 41509.16 |
| jaco-x-no-prediction | jaco-x | steady | 256 | 5 | 11.60 | -29140.96 to 78.27 |
| jaco-x-no-uncertainty | jaco-x | steady | 256 | 5 | 18.19 | -28899.08 to 47146.23 |
| jaco-x | fixed-calibrated | steady | 4096 | 5 | 15556.88 | 14230.34 to 22437.77 |
| jaco-x-no-hysteresis | jaco-x | steady | 4096 | 5 | 1525.73 | -5863.58 to 94931.32 |
| jaco-x-no-migration | jaco-x | steady | 4096 | 5 | -10506.22 | -14078.32 to 33024.56 |
| jaco-x-no-notify | jaco-x | steady | 4096 | 5 | 743.89 | -156.35 to 18217.36 |
| jaco-x-no-prediction | jaco-x | steady | 4096 | 5 | 897.16 | -16059.32 to 9215.68 |
| jaco-x-no-uncertainty | jaco-x | steady | 4096 | 5 | 5269.33 | -616.18 to 60944.93 |
