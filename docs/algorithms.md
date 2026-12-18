# KERNIVEX — Algorithms

Version 0.2 (M01) · 16 December 2026 · **Design only — UNVERIFIED.** Parameter defaults are starting points; they are fixed using calibration seeds before any evaluation run, and later changes are recorded here.

**About the names.** DRAB, CAMO and JACO-X are this project's own names. Official expansions, confirmed by the author on 16 December 2026:

- **DRAB** — Deadline and Resource-Aware Adaptive Batching
- **CAMO** — Cost-Aware Migration Optimization
- **JACO-X** — Predictive Joint Adaptive Communication Optimization

The modes `jaco` and `predictive` (§5.6) are reduced variants of JACO-X used to isolate the effect of prediction and uncertainty.

---

## 0. The four components in plain English

Picture a post office sending letters between two buildings.

1. **DRAB — how full the bag is and how long to wait.** Sending one letter per trip wastes trips; waiting for a full bag delays the first letter. DRAB watches how fast letters arrive and how late they are getting. If letters are arriving late, it uses smaller bags and shorter waits. If everything is on time and the courier is busy, it uses bigger bags. It never waits past a letter's deadline.

2. **CAMO — whether changing the road is worth it.** Changing from the pipe road to the shared-memory road costs something: you must finish deliveries on the old road, set up the new one and agree on the switch. CAMO changes road only if the expected saving over the next stretch of time clearly beats that cost — using a *pessimistic* estimate of the saving, insisting that the advantage lasts for a while (hysteresis), and refusing to switch again too soon (cooldown).

3. **Forecaster + uncertainty — a weather forecast for traffic.** From the traffic seen so far (never the future), it predicts the message rate for the next half second, and it remembers how wrong its recent predictions were. "Expect 20 000 messages/s, give or take 3 000" is more useful than a single number, because a cautious decision can plan for the "give or take".

4. **JACO-X — choosing all the knobs together.** Instead of separate people tuning the bag size, the road, the number of outstanding file reads and the doorbell style, one planner scores every sensible combination with a single cost formula (latency, CPU, calls, memory, deadline misses, switching cost and uncertainty) and picks the best. It changes plans only when the new plan is clearly better, and falls back to a safe plan whenever its model looks unreliable.

---

## 1. Notation and the control loop

| Symbol | Meaning |
|---|---|
| Δ | Control interval (default 50 ms) |
| λ_t | Observed message arrival rate in interval t (messages/s) |
| s̄_t | Mean payload size in interval t |
| μ_t | Consumer service rate reported in FEEDBACK |
| q_t | Sender queue length at the end of interval t |
| L99_t | Observed P99 end-to-end latency in interval t |
| T | Latency target: `--deadline-us` if > 0, else 1000 µs |
| x = (t, b, w, d, n) | Configuration: transport, batch size, maximum intentional wait, eligible outstanding depth, notification strategy |
| H | Decision horizon for amortisation (default 10 intervals = 500 ms) |

Every Δ the sender thread: (1) closes the interval's observations, (2) updates the forecaster with the *just-finished* interval, (3) runs the active policy, (4) applies any change between batches. Nothing in step 3 may read data from later than the end of the just-finished interval.

## 2. DRAB — Deadline and Resource-Aware Adaptive Batching

The "resources" DRAB watches are the sender's busy time (`pressure_t` below) and the application buffer budget (b_max is limited so a full batch always fits in the budget); the "deadline" part is the deadline guard and the slack cap on w.

**State:** b ∈ [1, b_max], w ∈ [0, w_max].

**Flush rule (checked on every enqueue and on timer):** flush when any of
1. queued count ≥ b;
2. queued bytes ≥ batch byte cap (default 64 KiB);
3. age of oldest message ≥ w;
4. deadline guard: `oldest_deadline − now ≤ ĉ_flush + g` (ĉ_flush = EWMA of measured flush duration, g = guard, default 50 µs);
5. drain/shutdown request.

**Adaptation (every Δ):**

```
if L99_t > T·(1 − m):                       # late: multiplicative decrease
    b ← max(1, ⌊b/2⌋);   w ← ⌊w/2⌋
elif L99_t < T·(1 − 2m) and pressure_t:     # comfortable and busy: additive increase
    b ← min(b_max, b + max(1, ⌊b/8⌋))
    w ← min(w_max, max(w, ⌈(b − 1)/λ̂_t⌉), slack_cap)
# else: hold
```

- m = 0.1 (safety margin). `pressure_t` = sender spent ≥ 50% of the interval in transport submission, or q_t is growing.
- `(b − 1)/λ̂_t` is the expected time to fill a batch at the current rate; waiting longer than that is pointless.
- `slack_cap` = 0.5·T when a deadline is set (never plan to spend more than half the deadline waiting).
- **Timer overshoot (measured).** On the author's laptop a 1000 µs high-resolution waitable-timer wait actually took 1566–2013 µs (median 1927 µs; environment_report.md §3). DRAB therefore uses the *effective* wait `w_eff = w + ô`, where ô is the timer overshoot calibrated at start-up (FR-36): the deadline guard fires when `oldest_deadline − now ≤ ĉ_flush + ô + g`, and a requested w below about 1 ms is not implemented with the waitable timer alone (the sender re-checks the flush conditions on every enqueue and completion).

This is an AIMD (additive-increase / multiplicative-decrease) controller. Adaptive batching under latency objectives also appears in prior systems such as Clipper (literature_review.md); the exact controller Clipper uses will be confirmed from the paper before the report compares the two. The DRAB-specific parts are the deadline guard and the fill-time cap on w.

**Properties to test:** b and w stay in range (T-UNIT-22); a latency violation halves b within one interval; with zero load no intentional wait accumulates.

### 2.1 M12 implementation note (native gate pending)

`optimization::Drab` uses the above AIMD rule with b=1/w=0 initial state, configurable caps, EWMA flush estimate (initial 100 µs, alpha 1/8), observed enqueue-attempt rate and queue growth. It caps the oldest-frame collection time by deadline minus flush estimate, measured overshoot and guard. Ten waitable-timer and ten condition-variable 1 ms waits are measured at startup; the largest observed overshoot is used rather than a constant. CV waits are bounded and rechecked; no promise of sub-ms scheduling. At sender batch boundaries after >=50 ms, a negotiated `SAMPLE_MARK` causes the consumer to report exact preceding interval sample count and histogram P99 over control. The sender validates the boundary and uses only that closed interval. Because this is a synchronous barrier, interval wall time can exceed 50 ms, and the wait itself affects latency and CPU; feedback elapsed and computation overhead are separately reported. Idle intervals with no completed batch clear wait without inventing P99. Final short tail may have no controller decision. Controller improvements are hypotheses pending experiments. Future migration must maintain this sampling contract independently of epoch drain markers.

## 3. CAMO — Cost-Aware Migration Optimization

CAMO answers only one question: *should we switch transport from t to t′ now?*

```
benefit_per_msg(t→t′) = ĉ_t(x) − ĉ_t′(x′)          # predicted cost per message from the cost model (§5.2)
B_lo  = benefit_per_msg · λ_lo · H·Δ                # conservative: lower-bound rate λ_lo (§4)
M̂     = EWMA of measured migration cost             # pause time × affected messages + CPU; seeded by calibration
approve if   B_lo > (1 + κ)·M̂                      # κ = 0.25 safety margin
        and  the condition held for k = 3 consecutive intervals   # hysteresis
        and  time since last migration or rollback ≥ cooldown (2 s)
        and  no migration in progress and session is RUNNING
```

- Using λ_lo (the pessimistic end of the forecast interval) means uncertain forecasts make switching *less* likely.
- After every real migration, the measured cost updates M̂ (online learning of migration cost).
- After a rollback, cooldown doubles (bounded at 16 s) to stop flapping.

`threshold-migration` (baseline) instead switches to `shm` when λ_t > θ_hi for k intervals and back to the starting transport when λ_t < θ_lo for k intervals, with θ values fixed from calibration.

## 4. Causal forecaster and uncertainty estimator

**Features per interval:** λ_t, s̄_t, coefficient of variation of inter-arrival times, μ_t, q_t.

**Forecast (Holt's linear exponential smoothing on λ):**

```
ℓ_t = α·λ_t + (1 − α)·(ℓ_{t−1} + β_{t−1})
β_t = γ·(ℓ_t − ℓ_{t−1}) + (1 − γ)·β_{t−1}
λ̂_{t+h} = max(0, ℓ_t + h·β_t)          # h = 1..H
```

Defaults α = 0.3, γ = 0.1. Mean size is forecast with plain EWMA (α = 0.2).

**Uncertainty (empirical residual quantile):** keep the last N = 64 absolute errors `e = |λ_actual − λ̂|` of forecasts made h intervals earlier (an error is recorded only when its actual value has been observed, so this is causal). Let q̂ = 90th percentile of those errors.

`λ_lo = max(0, λ̂ − q̂)`, `λ_hi = λ̂ + q̂`, uncertainty width `u = q̂ / max(λ̂, ε)`.

**Shift detector:** if the error exceeds 3·q̂ for 2 consecutive intervals, reset the trend β to 0, re-initialise ℓ to λ_t and temporarily double q̂ for H intervals. This makes the optimiser cautious right after a phase change (important for `alternating` and `bursty`).

**Warm-up:** until N_min = 8 errors exist, the forecaster reports "not ready" and JACO-X stays in SAFE_DEFAULT.

"Causal" here means *uses only the past*. It is not a claim about cause and effect, and "prediction" is not clairvoyance: a sudden burst cannot be predicted before it begins; the design goal is to react sensibly and avoid overreacting.

## 5. JACO-X — Predictive Joint Adaptive Communication Optimization

### 5.1 Feasible configuration space X(t)

| Knob | Candidate values | Feasibility rules |
|---|---|---|
| transport t | pipe, socket, shm | must be supported on this machine |
| batch b | 1, 2, 4, 8, 16, 32, 64, 128 | b × max frame ≤ batch buffer share of the budget |
| wait w (µs) | 0, 50, 100, 250, 500, 1000, 2000 | w ≤ 0.5·T when a deadline is set |
| depth d | 1, 2, 4, 8 | applies only to independent operations (file-read stage); ordered sends always d = 1 |
| notify n | per-message, per-batch, sleep-flag, grouped | only for t = shm; for pipe/socket n = "kernel" (single value) |

Also infeasible: predicted utilisation ρ̂(x) ≥ 0.85 under λ_hi, or predicted memory above budget. Upper bound on candidates: shm 8·7·4·4 = 896, pipe and socket 8·7·4 = 224 each → **≤ 1 344 evaluations per decision**, each O(1) table lookups and arithmetic.

### 5.2 Cost model (calibrated, then corrected online)

Offline **calibration** (`kernivex_bench --mode fixed` sweeps on calibration seeds) measures, per transport, execution mode and size bin: per-flush fixed cost a_t, per-byte cost c_t, CPU per message, calls per flush, and notification cost. Stored in `benchmarks/calibration/<machine>.json`.

Predictions for configuration x at load λ:

```
s(b)      = a_t + c_t·b·s̄                         # service time of one batch
ρ̂         = λ·s(b)/b                              # sender utilisation
fill99    = min(w, (b − 1)/λ)                     # wait for the batch to fill (worst message)
queue99   = s(b)·ρ̂/(1 − ρ̂)·z                       # heuristic queueing term; z fitted in calibration
L̂99(x,λ) = k_t · (fill99 + s(b) + queue99)        # k_t = online correction factor
```

`k_t` is the EWMA of observed/predicted P99 for the *current* configuration (bounded to [0.5, 4]); it corrects the model for this machine and moment. The model is a heuristic; its accuracy is reported (prediction error per run) instead of assumed.

### 5.3 Objective

```
J(x) = w_L·L̂99(x, λ̂)/r_L + w_S·Ŝ(x)/r_S + w_C·Ĉ(x)/r_C + w_M·M̂(x)/r_M
     + w_D·D̂(x)/r_D + w_R·(R(x_cur → x)/H)/r_R + w_U·U(x)
U(x) = (L̂99(x, λ_hi) − L̂99(x, λ̂)) / r_L
```

| Term | Meaning | Default weight |
|---|---|---|
| L̂99 | predicted P99 latency | w_L = 0.35 |
| Ŝ | submissions + notifications per message × measured per-call cost | w_S = 0.10 |
| Ĉ | CPU time per message | w_C = 0.15 |
| M̂ | application buffer memory | w_M = 0.05 |
| D̂ | predicted soft-deadline miss fraction | w_D = 0.25 |
| R/H | reconfiguration cost (migration cost if t changes, small constant otherwise) amortised over H | w_R = 0.10 |
| U | how much worse latency gets if load reaches λ_hi | w_U = 0.20 |

Normalisers r_k are the same metric for the reference configuration (best fixed calibrated configuration) at the same load, so each term is roughly "1 = as good as the reference". Weights are fixed before evaluation; a weight-sensitivity study is part of the ablations (testing.md §6).

### 5.4 Decision procedure (every Δ)

```
if forecaster not ready or calibration missing or k_t out of bounds: state ← FALLBACK; return safe default
compute λ̂, λ_lo, λ_hi
x* ← argmin_{x ∈ X(t)} J(x)                       # bounded enumeration
if J(x*) < (1 − h)·J(x_cur) for k = 3 consecutive intervals:   # hysteresis, h = 0.05
    if x*.t ≠ x_cur.t: ask CAMO (§3); if approved → MIGRATING else apply best x with t = x_cur.t
    else: apply (b, w, d, n) between batches
```

**Depth d** is applied to the file-read stage: the reader keeps at most d OVERLAPPED reads in flight at distinct offsets; results are re-ordered by offset before lines are emitted, so application order is unchanged. From M10B, where the start-up probe confirms I/O ring READ support, the same stage may instead queue d reads and submit them with **one** `SubmitIoRing` call (architecture.md §13). Whether the file backend (`overlapped_iocp` vs `ioring`) becomes an extra knob in x will be decided at M10B from measurements; until then it is a fixed experimental factor.

### 5.5 Bounded cost and safety

- ≤ 1 344 candidate evaluations per Δ; controller CPU time is measured and reported (NFR-14).
- Hysteresis + cooldown prevent oscillation; FALLBACK on any model inconsistency.
- Transport changes always go through the migration protocol; any failure there returns to the previous transport.

### 5.6 Variants (for the research comparison)

| Mode | Load used in J | Uncertainty term | CAMO gating | Hysteresis |
|---|---|---|---|---|
| `jaco` (reactive) | last observed λ_t | no (w_U = 0) | yes | yes |
| `predictive` | point forecast λ̂ | no (w_U = 0) | yes | yes |
| `jaco-x` | forecast λ̂ with λ_lo/λ_hi | yes | yes | yes |

## 6. Baselines and policy modes (`--mode`)

| Mode | Transport | Batching | Depth d | Notify | Notes |
|---|---|---|---|---|---|
| `static` | fixed (`--transport`) | b = 1, w = 0 | 1 | sleep-flag (shm) | Plain message-at-a-time |
| `fixed` | fixed | `--batch`, `--max-wait-us` | `--queue-depth` | `--notify` | Also used for calibration sweeps |
| `queue-adaptive` | fixed | flush whatever is queued, w = 0 | 1 | sleep-flag | Opportunistic batching |
| `drab` | fixed | DRAB | 1 | sleep-flag | |
| `threshold-migration` | starts at `--transport` | fixed | 1 | sleep-flag | Rate thresholds (§3) |
| `camo` | starts at `--transport` | fixed | 1 | sleep-flag | CAMO decides transport |
| `independent` | CAMO | DRAB | separate AIMD on read latency | separate rule (grouped if λ high) | Each knob tuned alone — the key comparison |
| `jaco` / `predictive` / `jaco-x` | joint | joint | joint | joint | §5.6 |

**Best fixed calibrated configuration:** the single x that minimises mean J across *all* workloads on calibration seeds only (never on evaluation seeds). Run with `--mode fixed` and the chosen parameters. An "oracle per-workload best fixed" may be reported **only** as a hindsight reference line, clearly labelled, never as a competitor.

## 7. No-future-information rules (checked in code review and by T-UNIT-51)

1. Policies receive an `ObservationWindow` that ends at the last closed interval.
2. Workload generators expose no API to policies.
3. Calibration and weight tuning use seeds disjoint from evaluation seeds (calibration seeds 1000–1999, evaluation seeds 1–999).
4. Forecast errors are recorded only after the actual value is observed.

## 8. Parameter defaults (summary)

| Parameter | Default | Where |
|---|---|---|
| Δ control interval | 50 ms | all adaptive policies |
| b_max, w_max | 128, 2000 µs | DRAB, JACO |
| m, guard g | 0.1, 50 µs | DRAB |
| κ, k, cooldown | 0.25, 3, 2 s (max 16 s) | CAMO |
| α, γ, N, N_min | 0.3, 0.1, 64, 8 | forecaster |
| H | 10 intervals (500 ms) | CAMO, JACO |
| h (hysteresis) | 5% | JACO |
| ρ_max | 0.85 | JACO feasibility |


### M13 threshold baseline implementation note

Until M15 calibration, threshold constants are provisional 30,000/10,000
enqueue attempts per second (strict inequalities), three consecutive intervals
of at least 50 ms; reset streak on contrary or migration outcome. Observed
attempt rate may be constrained by backpressure. The migration pause is
excluded from the next observation window. Start pipe/socket -> SHM when
high, SHM -> original when low; start SHM remains SHM. Fixed batching,
sync data path, sleep-flag notification. Actual timing varies with scheduler
and workload; this is a baseline, not the CAMO cost policy.


### M14 CAMO implementation note

The gate implements §3 with a provisional model until M15. A closed observation
rate lower proxy is 0.8 times the minimum of three actual enqueue-attempt
rates. It is deliberately conservative, not a statistically calibrated bound.
With x=lower proxy rate/50000 capped at 2, idle=1-min(rate/20000,1),
s=mean delivered payload bytes, b=mean delivered batch messages, provisional
costs (us-equivalent/message) are:

- pipe: 1.5 + 18/b + 0.001*s + 3*x
- socket: 2.5 + 22/b + 0.0015*s + 4*x
- shm: 0.8 + 4/b + 0.0005*s + 4*idle

These chosen priors are only to exercise policy mechanics and are not measured
characteristics of the machine, nor the final J objective. M15 provides
calibrated estimates. Select the candidate maximizing net conservative benefit
over required cost (strictly positive); same candidate/current pair must
remain eligible for three intervals. One outstanding approval allowed.
Migration cost seed 25000 us-equivalent per directed pair; update with EWMA
0.25*(actual pause_us*estimated affected records + measured combined CPU_us)
+ 0.75*previous estimate after any confirmed outcome. Approximate affected
records with queued/pending at migration start plus new enqueue attempts.
Cooldown 2 s after a commit; rollback doubles it, capped at 16 s. Initial
decision has no previous outcome cooldown. Fixed b/w, sync, sleep-flag remain
constant while CAMO selects transport only. No prediction/uncertainty
ablation claim until M15-M17. Run JSON explicitly labels provisional-m14.


### M15 implementation note

The M15 forecaster implements §4 with H=10 observation-indexed prediction
scoring. The shift boost is max(2*q90, triggering absolute error) for H
intervals, rather than doubling zero during an abrupt shift. JSON
error_q90 is the effective (possibly inflated) uncertainty width. Rate
observations are enqueue-attempt rates with finite-capacity backpressure,
not hidden offered workload schedule. Size uses delivered payload EWMA.
The native calibration sweep uses send wall time as a service proxy,
nonnegative fit, and bin-specific measured metrics. M15 CAMO evaluates
the previous effective batch and configured wait using lambda_lo for cost
and lambda_hi for feasibility. Its service-plus-fill-plus-queue-plus-CPU
cost is only an interim scalar; z=1, no online correction or full J
optimization yet. Explicit measured calibration is optional for CAMO and
invalid explicit files fail; absent file retains labeled provisional M14
behavior. Record actual machine data before claiming validated predictions.
