# KERNIVEX benchmark results

Profile **smoke**. Accepted **24/24** runs.
Recorded power mode: unrecorded.
separate 10% process run; measured controller starts cold

Paired P99 difference is treatment minus baseline in microseconds. Negative values favor the treatment.
Intervals use 2000 deterministic paired-seed bootstrap samples. One-seed comparisons have no interval.

| Treatment | Baseline | Workload | Bytes | Pairs | Median difference (us) | 95% interval (us) |
|---|---|---|---:|---:|---:|---|
| jaco | independent | bursty | 256 | 1 | 4546.80 | — |
| predictive | jaco | bursty | 256 | 1 | -3730.95 | — |
| jaco-x | predictive | bursty | 256 | 1 | -1420.03 | — |
| jaco-x | fixed-calibrated | bursty | 256 | 1 | 1370.02 | — |
| jaco | independent | steady | 256 | 1 | -180.64 | — |
| predictive | jaco | steady | 256 | 1 | 630.55 | — |
| jaco-x | predictive | steady | 256 | 1 | -213.17 | — |
| jaco-x | fixed-calibrated | steady | 256 | 1 | 588.14 | — |
