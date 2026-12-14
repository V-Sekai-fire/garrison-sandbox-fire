# The multi-process collapse, read against FoundationDB's rules (2026-12-14)

Studied: FoundationDB 8.0.1 docs (Developer Guide "Conflict ranges" and
"Snapshot reads"; Known Limitations) against the GHA ramp of the shared-nothing
split (PRs 115-118). The ramp is a GitHub `ubuntu-24.04` runner (4 cores), not
the official 8-core box, and dispatches `run.sh` with `GARRISON_NPROC>1`.

## Measured (the ramp)

- **Single process:** held 6,500 players (PAR 9,000 fails on this 4-core runner;
  the 8-core box holds 9,000). `world-read 0.00ms`, sim ~10 ms, fanout ~14 ms --
  fanout/tail bound, reads nothing from FDB.
- **nproc=4 and nproc=2** (whole-world read, with and without the barrier wait
  and with SO_REUSEPORT): held **0**. Process 0 ran (~500 players, ticks
  healthy); **every process above proc 0 churned its connections to zero**
  (`conns +N -N`), `online` ~0, with `colour-conflicts` frozen (109) and
  `timeouts` climbing.

## What FoundationDB's rules say about it

- **Conflict ranges (strict serializability):** a transaction fails
  (`not_committed`, 1020) if, between its read version and commit, another
  transaction wrote a key it read. Garrison adds each block's written rows as
  read+write conflict ranges so same-colour blocks that touch a row conflict
  (checked by FDB, the planted lane). Block ids are namespaced per process, so a
  cross-process block conflict should not arise from the blocks themselves.
- **A timed-out commit may still land.** Known Limitations and the layer's own
  note: a commit that misses `commit_timeout_ms` (default 40 ms) can still
  commit, so the block's **next** commit conflicts once (1020) per timeout.
  Under multi-process FDB contention on an oversubscribed box (4 game + 4
  fdbserver processes on 4 cores), proc>0's commits miss 40 ms, maybe-land, and
  the next commit takes the 1020 -- a timeout -> conflict -> timeout spiral,
  which matches the frozen `colour-conflicts` with rising `timeouts` on the
  losing process.
- **The five-second limit.** After 5 s from a transaction's first read, a commit
  raises `transaction_too_old`/`not_committed`. Not the direct cause here (ticks
  were 100-160 ms, not 5 s), but a hard ceiling the design must stay under.
- **Reducing conflicts (the levers the docs name):** snapshot reads add no read
  conflict range; atomic operations add no read conflict range and cannot cause
  the transaction to fail; a transaction option can drop write conflict ranges.

## The diagnosis

The collapse is not the AOI read (the design proved linear, in main) and not the
two-phase barrier alone (removing its waits, PR 116, did not move it off 0). It
is the **per-player commit path under contention**: on an oversubscribed box the
losing process's commits miss the 40 ms timeout, and the "a timed-out commit may
land, so the next conflicts" rule turns that into a self-sustaining conflict
loop, so that process never confirms its players' state, never sends their
frames, and the bots drop them (`conns +N -N`).

## Not measured, and the levers to try (each gated on the ramp, P <= cores)

- **Do not oversubscribe:** the ramp ran 4 game + 4 fdbserver on 4 cores; `P`
  must be `<= cores` (the 8-core box is the target), pinned.
- **The commit timeout:** `commit_timeout_ms` of 40 ms is tight under
  multi-process contention; the timeout -> maybe-land -> 1020 spiral argues for
  a larger (or no) per-commit timeout on the ungated per-player publish, so a
  slow commit retries cleanly instead of maybe-landing.
- **Snapshot reads / atomic ops** for the publish, per the docs, to shrink the
  conflict ranges the publish contributes.
- **Read-version chain:** `committed_max` (the `--fdb-rv-chain` flag) avoids a
  GRV round trip a commit, cheaper under proxy contention.
- **The FDB client trace (PR 118):** read the per-process `trace.*.json` for the
  exact error codes (1020 vs 1007 vs 1031) to confirm which rule fires.
