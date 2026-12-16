# KERNIVEX — Literature Review (initial)

Version 0.1 (M00 draft) · 16 December 2026

## 1. How references are handled

- Only sources whose bibliographic details were checked against the publisher, an official index, or the official documentation page are listed in §3 and §4. Each entry records **what was checked** and **on what date**.
- A claim about a paper is limited to what was checked (normally the abstract or official page). Statements marked *"to confirm"* must be checked against the full paper before they appear in the final report.
- Topics still to search are listed in §6 as **search topics, not citations**. Nothing there may be cited until it is found and verified.
- No citation is invented. If a source cannot be verified, it is removed.

## 2. Positioning in one paragraph

Reducing per-operation overhead by grouping work is an old and well-studied idea: TCP's Nagle algorithm delays small packets, exception-less system calls batch kernel requests, user-level IPC uses shared memory to avoid kernel crossings, and modern asynchronous interfaces (Linux io_uring, Windows I/O rings, IOCP) let programs submit and complete many operations at once. Separately, some systems pick a faster local transport automatically (Slipstream), and serving systems adapt batch sizes to meet latency objectives (Clipper). KERNIVEX's question is narrower and empirical: on Windows, for two cooperating processes, does choosing **transport, batch size, maximum wait, eligible I/O depth and notification strategy together** — with short-term prediction and an uncertainty penalty — beat choosing them **independently** when the workload fluctuates?

## 3. Verified academic and standards references

| # | Reference | Verified (16 Dec 2026) | Relevance to KERNIVEX |
|---|---|---|---|
| [1] | W. Dietz, J. Cranmer, N. Dautenhahn, V. Adve. "Slipstream: Automatic Interprocess Communication Optimization." *2015 USENIX Annual Technical Conference (USENIX ATC 15)*, pp. 431–443. https://www.usenix.org/conference/atc15/technical-session/presentation/dietz | Title, authors, venue, pages and abstract on the USENIX page | Closest prior work on **automatic transport selection**: a user-space system that transparently moves TCP communication between co-located endpoints onto more efficient local transports without kernel or application changes. Differences to test: KERNIVEX is an explicit library (not transparent), on Windows, and jointly tunes batching, depth and notification as well as transport. Which local transport Slipstream uses internally: *to confirm from the paper*. |
| [2] | M. Jasny, M. El-Hindi, T. Ziegler, V. Leis, C. Binnig. "High-Performance DBMSs with io_uring: When and How to use it." arXiv:2512.04859 [cs.DB], first submitted 4 Dec 2025 (v3 dated 26 Jul 2026). https://arxiv.org/abs/2512.04859 | Title, authors, dates and abstract on arXiv | Evidence that batched asynchronous I/O interfaces do **not** automatically improve performance; gains depend on how features are used. Supports KERNIVEX's choice to *measure* when batching helps rather than assume it. Note: an arXiv preprint (check for a peer-reviewed version before the final report). |
| [3] | L. Soares, M. Stumm. "FlexSC: Flexible System Call Scheduling with Exception-Less System Calls." *9th USENIX Symposium on Operating Systems Design and Implementation (OSDI 10)*, Vancouver, Oct 2010. https://www.usenix.org/conference/osdi10/flexsc-flexible-system-call-scheduling-exception-less-system-calls | USENIX page and BibTeX; paper abstract | Batching/decoupling system calls to cut mode-switch and cache-pollution costs; reports up to 116% (Apache), 40% (MySQL) and 105% (BIND) improvements in its setting. Motivates counting submissions and notifications separately from logical messages. |
| [4] | D. Crankshaw, X. Wang, G. Zhou, M. J. Franklin, J. E. Gonzalez, I. Stoica. "Clipper: A Low-Latency Online Prediction Serving System." *14th USENIX Symposium on Networked Systems Design and Implementation (NSDI 17)*, Boston, March 2017. https://www.usenix.org/conference/nsdi17/technical-sessions/presentation/crankshaw | USENIX page and paper front matter | Adaptive batching to trade throughput against latency objectives. Related to DRAB. The exact batch-size controller: *to confirm from the paper* before comparison. |
| [5] | B. N. Bershad, T. E. Anderson, E. D. Lazowska, H. M. Levy. "User-Level Interprocess Communication for Shared Memory Multiprocessors." *ACM Transactions on Computer Systems* 9(2):175–198, May 1991. doi:10.1145/103720.114701 | Author's publication page and DOI metadata | Classic shared-memory IPC that avoids kernel involvement on the common path; background for the `shm` transport and its notification design. |
| [6] | J. Nagle. "Congestion Control in IP/TCP Internetworks." RFC 896, January 1984 (status: Historic, obsoleted by RFC 7805). doi:10.17487/RFC896. https://www.rfc-editor.org/info/rfc896 | RFC Editor info page | Origin of the small-packet delaying behaviour known as Nagle's algorithm; reason KERNIVEX sets `TCP_NODELAY` so that its own batching is the only batching under test. |
| [7] | C. C. Holt. "Forecasting seasonals and trends by exponentially weighted moving averages." *International Journal of Forecasting* 20(1):5–10, 2004 (reprint of a 1957 report). doi:10.1016/j.ijforecast.2003.09.015 | RePEc/EconPapers record and DOI | Holt's linear trend method used by the KERNIVEX forecaster. |

## 4. Verified Microsoft documentation (platform facts)

| # | Page (Microsoft Learn) | Fact relied on |
|---|---|---|
| [M1] | "I/O Completion Ports" — https://learn.microsoft.com/en-us/windows/win32/fileio/i-o-completion-ports | IOCP queues completion packets for overlapped I/O on files, sockets and named pipes; threads wait with GetQueuedCompletionStatus; the concurrency value limits runnable threads. |
| [M2] | "StartTrace function (evntrace.h)" — https://learn.microsoft.com/windows/win32/api/evntrace/nf-evntrace-starttracea | Only administrators, members of Performance Log Users, and certain service accounts can control event tracing sessions; only administrators and LocalSystem can control the NT Kernel Logger session (risk R-01). |
| [M3] | "CreateWaitableTimerExW function (synchapi.h)" — https://learn.microsoft.com/windows/win32/api/synchapi/nf-synchapi-createwaitabletimerexw | `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` creates a high-resolution timer, supported in Windows 10 version 1803 and later (risk R-03). |
| [M4] | "ioringapi.h header" and "BuildIoRingReadFile function" — https://learn.microsoft.com/en-us/windows/win32/api/ioringapi/ | I/O rings hold a submission queue and a completion queue; minimum supported client is Windows build 22000; operation support should be checked with IsIoRingOpSupported / QueryIoRingCapabilities (risk R-02). |

More Win32 API pages (CreateProcessW, CreateNamedPipeW, CreateFileMappingW, Interlocked functions, CancelIoEx, QueryPerformanceCounter) will be verified and summarised in `docs/windows_api_reference.md` during M02.

## 5. Research-gap hypothesis (not a novelty claim)

> **H1.** Under fluctuating local IPC workloads on Windows, a joint, predictive, uncertainty-aware configuration policy (JACO-X) achieves lower P99 latency and fewer soft-deadline misses than independently tuned policies (DRAB + CAMO + separate depth/notification rules), at equal or lower CPU cost and within the same memory budget.
>
> **H2.** The uncertainty penalty reduces harmful reconfigurations (migrations later found unprofitable, oscillations) compared with point-forecast predictive JACO.

These hypotheses may be **rejected** by the results; that would still be a valid project outcome. Before claiming that no prior work does this, the searches in §6 must be completed and documented.

## 6. Search plan (topics to verify — NOT citations)

| Topic | Why | Planned in |
|---|---|---|
| Windows Registered I/O (RIO) and its batching model | Windows-specific batched socket I/O; possible related work or comparison | Week 2 |
| Shared-memory IPC libraries and lock-free SPSC queues on Windows | Prior art for `shm` design and wake-up protocols | Week 3 |
| Transport selection / migration in RPC and messaging systems after 2015 | Check whether joint transport+batching selection already exists | Week 2–3 |
| Adaptive batching and interrupt/notification coalescing in networking (e.g., NIC interrupt moderation, kernel polling hybrids) | Related to the notification knob | Week 4 |
| Robust or uncertainty-aware control for system configuration (e.g., conformal or quantile prediction intervals in systems) | Related to the uncertainty penalty | Week 6 |
| Online configuration tuning of systems (auto-tuners, Bayesian optimisation for systems) | Contrast with bounded on-line enumeration | Week 6 |
| Peer-reviewed version of [2] and confirmation of [1] and [4] details | Accuracy of citations | Week 7 |

Each search result will be added to §3 only after its details are checked, with the date of checking.
