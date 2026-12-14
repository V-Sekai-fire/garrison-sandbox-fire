# The proxy + territory-sim split, and why the hops are affordable (2026-12-14)

The multi-process layer has to pass **stage 1 (13,000 players)**; the
single-process server tops out near 9,000 on the official box (CPU-bound on one
core), so more cores -- more processes -- is mandatory. **Single-process is
blocklisted**: one core cannot reach 13,000, so it is not a scoring path, only
the conformance/history-vis baseline. This records the multi-process
architecture decided after measuring the dead ends, and the latency math that
makes it viable.

## The constraint that kills the obvious designs

Input latency is gated hard: **MOVE ack and USE result p95 < 100 ms, p99 <
150 ms** (`docs/challenge-inventory.md`). The ack path therefore cannot afford a
full extra tick. Two dead ends followed from ignoring this:

- **Route a player's input to another process and wait a tick** -- adds ~50 ms
  to every ack, p99 blows past 150 ms. This is why RFD66606-6009's latency gate
  keeps frames off the FDB path.
- **Per-viewer AOI read** (each process reads the union of its own players' AOI
  boxes) -- correct and O(N/P) in *data*, but **read-count bound**: one
  `getRange` a Morton interval, a player, a tick is thousands of serial reads.
  Measured (local nproc=4, `--territory-read`): fanout 10.8 ms, worst 108 ms,
  67 late ticks, the bot stalled below 3,000. The read amount was fine; the
  read *count* was not.

## The measurement that opens the door

A hop between **colocated** processes through FDB is **not a tick** -- it is one
local round trip. Every ramp this session measured `fdb ~3 ms` for the per-tick
reads, and a commit on the local cluster is ~1-2 ms. A hop costs a full tick
only
if the consumer reads on a 50 ms cadence and you wait for its next read (phase
delay); write the intent the instant the packet lands and read it at the last
moment before the sim step, and the hop is just the FDB round trip.

## The decided split: thin proxy + territory sim

- **One thin transport proxy**, colocated with FDB, **binds all 16 ports** (so
  no SO_REUSEPORT and no port slicing -- the whole port-sharing problem
  disappears). On each packet it writes the intent to FDB immediately (never
  batched to a tick), and it reads results and sends them. I/O-bound, minimal
  CPU.
- **N territory sim processes**, one a core, each owning a Morton-cell
  territory. Each reads its territory's intents plus the 160-unit halo in **one
  coarse range read** (a handful of Morton intervals total, not one a viewer --
  the read-count fix), runs the slow gameplay, writes rows. CPU-bound,
  spatially partitioned: the linear win.

## Why the latency fits

| stage | cost | why |
| --- | --- | --- |
| transport writes the intent to local FDB | ~1-2 ms | colocated commit, on packet receipt |
| sim reads intents, simulates | ~50 ms | the one irreducible tick (gameplay) |
| sim writes rows, transport reads and sends | ~2-3 ms | colocated read + send |
| **MOVE / USE ack** | **~55 ms p50** | fits p95 < 100, p99 < 150, with headroom |

The binding cost is the single sim tick, not the hops; two colocated hops add
~5 ms. What the split buys is CPU parallelism across territory processes (the
path past 13,000) and a coarse per-process read (one range, not thousands).

## Division size is free (RFD66606-6010, measured)

The process partition and the AOI are independent; the only coupling is the
fixed 160-unit halo. Bigger territories make the halo a smaller fraction (less
read duplication: `tools/aoi/territory_partition_test.cpp` measured 1.07x at
P=4, 1.22x at P=16, 1.46x at P=64) but fewer processes; the sweet spot is
territory >= AOI, sized for load balance.

## Risk and status

This is the largest structural change in the effort (N dual-role processes, an
intent stream, a result stream, territory sim, io_uring transport). It is **not
built**; it is decided on the evidence above. The first verifiable slice is the
intent stream -- a transport writes each packet's intent to FDB and a territory
sim reads its cell's intents -- gated on the ramp, with the AOI send path after.
Single-process is blocklisted (it cannot reach 13,000); the N-dual-role split is
the only scoring path.
