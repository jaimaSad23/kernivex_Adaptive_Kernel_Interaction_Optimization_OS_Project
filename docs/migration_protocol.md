# KERNIVEX — Live Transport Migration Protocol

Version 0.13 (M13 implementation supplement) · 18 December 2026 · **Implemented; native verification pending.** Sections 1–9 retain the original M00 sketch; §10 documents actual implementation and limitations.

## 1. Goal in plain English

The two processes are talking over one transport (say a named pipe) and decide to continue over another (say shared memory) **while messages keep flowing**. Afterwards, the consumer must have received every message exactly once, in the original order. If anything goes wrong before the switch is final, they simply keep using the old transport. If they cannot be sure whether the switch became final, they stop and report an error instead of guessing.

Analogy: two people moving a conversation from phone to video call. One says "let's switch after I finish this sentence (message #500)". The other sets up the video call and says "ready". The first finishes sentence #500 on the phone and says "that was the last one on the phone". The listener confirms "I heard everything up to #500". Only then does the first person say "switch now", and the listener confirms. Sentence #501 is spoken on video.

## 2. Ingredients

| Ingredient | Why |
|---|---|
| **Independent control channel** (named pipe created at session start, PID-validated) | Migration messages never travel on the data transport being replaced, so a broken data transport cannot block the protocol |
| **Epoch** e (starts at 1, +1 per committed migration) | Labels which transport generation a frame belongs to; stale frames are detectable |
| **Drain boundary S** | The sequence number of the last data message sent on the old transport |
| **DRAIN_MARK** frame on the old *data* transport | Tells the receiver "nothing more will come on this transport after S" — in-band, so it arrives after all earlier data |
| **Bounded pending queue** at the sender | Holds new application messages during migration (backpressure when full) |

## 3. Messages

Control channel: `MIGRATE_PROPOSE{e+1, t′, params}`, `MIGRATE_PREPARED{e+1, endpoint info}`, `MIGRATE_NACK{e+1, reason}`, `DRAINED{e, S}`, `COMMIT{e+1}`, `COMMIT_ACK{e+1}`, `ABORT{e+1, reason}`, `ABORT_ACK{e+1}`.
Old data transport: `DRAIN_MARK{e, S}`.

## 4. Sender (producer) state machine

```
STABLE(e, t)
  --policy approves t′--> PROPOSING: send MIGRATE_PROPOSE{e+1,t′}; start timer T_prep
PROPOSING
  --MIGRATE_PREPARED--> CONNECTING: open/connect t′ endpoint (not yet used for data); timer T_conn
  --MIGRATE_NACK or T_prep timeout--> ROLLBACK
CONNECTING
  --t′ connected and authenticated--> DRAINING: stop taking messages from the batcher for t;
        flush batcher on t; S ← last sequence sent; send DRAIN_MARK{e,S} on t; timer T_drain
        (new application messages go to the bounded pending queue)
  --failure or timeout--> ROLLBACK
DRAINING
  --DRAINED{e,S} received--> COMMITTING: send COMMIT{e+1}; timer T_commit
  --timeout or error (no COMMIT sent yet)--> ROLLBACK
COMMITTING
  --COMMIT_ACK{e+1}--> STABLE(e+1, t′): send pending queue on t′ starting at S+1; close t
  --timeout / control channel failure--> FAIL_CLOSED
ROLLBACK
  send ABORT{e+1} (best effort); close t′ resources; resume on t (epoch e) with sequence S+1 or next
  --ABORT_ACK or bounded timeout--> STABLE(e, t), cooldown doubled
FAIL_CLOSED
  stop sending; cancel I/O; report exit 6 (MIGRATION_AMBIGUOUS); session → ABORTING
```

## 5. Receiver (consumer) state machine

```
STABLE(e, t)
  --MIGRATE_PROPOSE{e+1,t′}--> PREPARING: create/accept t′ endpoint; reply MIGRATE_PREPARED (or NACK)
PREPARING
  --t′ connected/authenticated--> AWAIT_DRAIN: keep delivering from t as normal
  --ABORT or timeout--> STABLE(e, t)
AWAIT_DRAIN
  --DRAIN_MARK{e,S} read from t, and last delivered seq == S--> send DRAINED{e,S} → AWAIT_COMMIT
  --DRAIN_MARK with last delivered ≠ S--> integrity failure (exit 3)
  --ABORT--> close t′; STABLE(e, t)
AWAIT_COMMIT
  --COMMIT{e+1}--> switch reading to t′ (epoch e+1); send COMMIT_ACK → STABLE(e+1, t′); close t
  --ABORT{e+1}--> close t′; continue reading t (epoch e) → STABLE(e, t)
  --timeout / control failure--> FAIL_CLOSED
```

The receiver accepts on t′ only frames with epoch e+1, and only after it has sent COMMIT_ACK. Frames arriving on t′ earlier would be a protocol violation (the sender does not send them before COMMIT_ACK), so they cause an integrity failure rather than being buffered.

## 6. Commit point and failure handling

**Commit point:** the receiver switching to t′ when it processes COMMIT. Before that, nothing has been delivered from t′, so rolling back is always safe.

| Failure happens | Outcome | Why it is safe |
|---|---|---|
| before DRAIN_MARK is sent | rollback | old transport untouched; nothing sent on t′ |
| after DRAIN_MARK, before COMMIT is sent | rollback; sender resumes on t with seq S+1 | receiver has delivered exactly 1..S and is still reading t |
| after COMMIT sent, COMMIT_ACK not received | **fail closed (exit 6)** | the sender cannot know whether the receiver switched; resuming on either transport could lose or duplicate messages |
| control channel lost at any time | before COMMIT → rollback attempt with bounded timeout, then abort session; after COMMIT → fail closed | the control channel is required for agreement |

**Not claimed:** exactly-once delivery across arbitrary process crashes. If a process crashes, the session fails and reports how many messages were delivered and verified.

## 7. Invariants

| ID | Invariant |
|---|---|
| MIG-I1 | Data sequence numbers increase by exactly 1 per message across epochs (no gap, no duplicate). |
| MIG-I2 | The receiver delivers messages in sequence order; delivered sequence numbers are exactly 1..n at the end of a successful run. |
| MIG-I3 | At any time at most one transport carries data that the receiver will deliver. |
| MIG-I4 | No frame of epoch e+1 is delivered before frame S of epoch e. |
| MIG-I5 | Epoch numbers are monotonic; a frame with a stale or future epoch on the wrong transport is an integrity failure. |
| MIG-I6 | During migration, memory stays within budget: new messages wait in the bounded pending queue (producers see backpressure). |
| MIG-I7 | Migration messages use only the control channel, except DRAIN_MARK, which must be in-band on the old data transport. |
| MIG-I8 | Every migration state has a timeout; before COMMIT a timeout leads to rollback, after COMMIT to fail-closed. |
| MIG-I9 | At most one migration is in progress per session. |

## 8. Timeouts (defaults, configurable)

T_prep 500 ms · T_conn 1 s · T_drain 2 s · T_commit 1 s · ABORT_ACK wait 500 ms.

## 9. Tests (from testing.md)

T-MIG-01..06: migrate between every ordered pair (pipe→socket, pipe→shm, socket→pipe, socket→shm, shm→pipe, shm→socket) at seeded random points under load, verifying MIG-I1..I5.
T-MIG-07: inject failure at each pre-commit stage → rollback, run completes with full integrity.
T-MIG-08: drop COMMIT_ACK → both sides fail closed with exit 6 within the timeout.
T-MIG-09: slow consumer during migration → memory stays within budget, producer sees backpressure.
T-MIG-10: repeated migrations (≥ 100 in one run) → no handle leaks; handle count returns to baseline.


## 10. M13 actual implementation

The existing transport factories make the producer the server. To preserve
single-thread ownership and avoid competing control reads, the sender opens
a candidate server in the next epoch, then sends MIGRATION_MARK(e,S) in-band
on the old data transport at a batch boundary. The consumer validates epoch,
boundary, empty payload and zero enqueue timestamp and rendezvouses on the
control pipe. This additional marker is separate from DRAIN_MARK and does
not commit anything. The producer then sends MIGRATE_PROPOSE with the
candidate offer (12 bytes + test-only reject flag), while its accept runs
concurrently with the consumer connecting. Consumer echoes the offer in
MIGRATE_PREPARED or sends MIGRATE_NACK. Producer signals its readiness using
an empty MIGRATE_PREPARED; this prevents a consumer waiting on the old data
stream when an early ABORT must instead be processed on control.
The sender sends DRAIN_MARK(e,S), receiver replies DRAINED(e, 8-byte LE S),
and sender sends COMMIT(e+1). Receiver changes endpoint, updates epoch and
sends COMMIT_ACK; sender changes endpoint only on validated ACK. EOS,
feedback and SHUTDOWN/ACK use committed epoch. Consumer does not read the
candidate until commit/ACK, and trusted sender never writes there before ACK.
This implementation does not actively sample the new stream to detect
malicious premature writes; cooperating processes are the trust model.

Precommit failures with an intact old stream and control pipe are rolled
back with ABORT/ABORT_ACK, releasing candidate resources before acknowledging.
A candidate listen failure before the rendezvous leaves the old stream
untouched. If the control channel times out it closes by design (M04);
if the old data endpoint failed or agreement cannot be proven, the session
aborts instead of resuming blindly. This is stricter than the draft's
unconditional timeout rollback; no exactly-once guarantee across arbitrary
transport/control failures or crashes. Once COMMIT has been attempted,
missing or invalid ACK causes exit 6. Consumer timeout awaiting COMMIT/ABORT
after DRAINED also fails closed. Test-only flags simulate rejection and an
actual receiver commitment without ACK; neither is a production CLI knob.

All state transitions are bounded by the run deadline and stage caps
(500 ms control sends/abort ACK, 1 s candidate connect/accept,
1.5–3 s preparation/ready coordination, 2 s old-stream marker/drain, 1 s
commit ACK). These caps include local synchronization; each stage can have
multiple operations, not a promise of total migration pause <= one cap.
Sender remains single owner, one migration at a time. Queue admission
backpressure and the shared per-process budget cover simultaneous old/new
endpoints; no replay of DATA on rollback. Measured data-path stats sum retired
epochs plus final epoch, excluding candidate setup and close, and include
rendezvous/drain marker operations; control traffic is separately excluded
from those selected wrapper counts. Migration pause includes full handshake
and rollback time, not merely COMMIT, and is measured on producer.
Measurement negotiation v4 advertises migration; legacy offers retained.
M13 supports synchronous data migration with sleep-flag notification;
IOCP and joint DRAB/CAMO configurations are subsequent work.
