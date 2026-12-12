# Spike 6009-001: latency-gate-frames

Question (RFD66606-6009, spike 001): when a tick's frames stop depending on its FDB commit, does the entry pass the
challenge's conformance check on all 8 seeds, and what do the fault lanes say?

## 001a: send on failure

One flag, no new code: `run.sh` starts the server with `--send-on-failure 1`, the existing planted-lane switch. A
commit that fails or passes its 40 ms gate no longer holds the tick's frames back; the next tick's commit writes the
whole block again, so it is the next viable entry for that block's state. The tick still waits for each colour's
commits (at most the gate), so tick timing can still suffer; 001b removes that wait if 001a is not enough.

Baseline: main at f373b8d failed seed 6 and seed 8 in PR 29's gate (missed ticks 5.71%, 133 and 12 late USE).

## Results

(filled in from the PR's gate run)
