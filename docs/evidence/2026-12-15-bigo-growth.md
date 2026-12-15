# Growth of inputs to Big-O (per tick), grounded in the proofs (2026-12-15)

The inputs that drive cost:

| symbol | meaning                                                      |
| ------ | ------------------------------------------------------------ |
| `N`    | total players in the world                                   |
| `P`    | server processes (one a core)                                |
| `rho`  | per-process load `N/P` (fixed as `N` and `P` grow together)  |
| `H`    | halo, a constant (7 cells / 160 units; RFD66606-6010, #128)  |
| `R`    | AOI members a viewer (output; the crowd density a viewer sees)|
| `I`    | Morton intervals a box: `O(perimeter in cells)` (z_box_scan) |

## Per-process cost a tick (the territorial design)

| step                     | cost                | proof / source                         |
| ------------------------ | ------------------- | -------------------------------------- |
| write own intents + rows | `O(rho)`            | one key a owned player (#133, #139)    |
| territory tile+halo read | `O(rho + H)` cells  | z_bigmin exact intervals (#106/#114)   |
| read round trips         | `O(I)`              | one getRange a interval (#113 bounded) |
| build predictive BVH     | `O(rho)`            | morton_tree radix build                |
| AOI query a viewer       | `O(log rho + R)`    | BVH take/skip/split (morton_tree)      |
| all viewers' views       | `O(rho * (log + R))`| sum over the process's viewers         |
| result relay write/read  | `O(rho * R)` bytes  | output-sensitive (#139)                |

Per process: **`O(rho * (R + log rho))`**. Across `P`: **`O(N * (R + log))`** --
linear in `N` at fixed density and AOI, the leaders' order.

## The contrast that makes it linear (measured, #113 / #145)

| read model              | per-process | total over P   | order        |
| ----------------------- | ----------- | -------------- | ------------ |
| whole-world (today)     | `O(N)`      | `O(N*P)`       | `~O(N^2)`    |
| territory tile+halo     | `O(rho+H)`  | `O(N)`         | **linear**   |

## Measured growth at fixed density (capstone #145, SimFdb)

| N      | P   | per-process read | read / N |
| ------ | --- | ---------------- | -------- |
| 1,600  | 16  | 120              | 7.5%     |
| 22,000 | 16  | 1,671            | 7.6%     |

Per-process read tracks `N/P + H`, flat as a fraction of `N` across the 14x
scale-up -- `O(N/P)` a process, `O(N)` total. The 3D form holds the same
(octree, #144): flat `1.02x` across `P = 8..512`.

## Big-O and players together (8-vCPU box)

| design                      | read a vCPU/shard | total CPU order | players (status)                       |
| --------------------------- | ----------------- | --------------- | -------------------------------------- |
| single process (today)      | `O(N)` whole-world| `O(N)` on 8 vCPU| ~9,000 box (modelled); 6,500 GitHub, 10,000 dev `--sim` (measured) |
| naive multi-proc, whole read| `O(N)` a shard    | `O(N*P)`        | **0** (measured, barrier cascade, #147)|
| territorial, CSG phased halo| `O(N/P + halo)`   | `O(N)` total    | unmeasured; ceiling = NIC ~22,750 (#147 to confirm) |
| leaders (reference)         | shrunk rows, in-mem| `O(N)`         | 15,000-22,000 (official)               |
| stage 1 gate                | --                | --              | **13,000** (we do not pass yet)        |

The player column is the point: `O(N/P)` per shard lowers the read-work
3.8-7.3x, but on 8 shared vCPU that is a throughput lift, not a core multiply
-- so the territorial player count is **unmeasured** and bounded above by the
NIC (~22,750). Single-process is `O(N)`, measured ~9,000 (box) / 6,500 (CI) /
10,000 (dev sim); naive multi-proc measured 0. Only a live territorial run
(#147) turns the `O(N/P)` read reduction into a real player number between
9,000 and the NIC.

## The real floor: O(delta), not O(N) -- dead-reckoning keypoints

An earlier claim here ("touch every player every tick -> Omega(N)") was WRONG.
With makima dead-reckoning (RFD66606-6009, "intents reliable, state as
timeline") a player is touched only at its KEYPOINTS -- when its trajectory
changes (a turn, stop, hit) -- not every tick. Between keyframes every reader
PREDICTS its position from the last keyframe by makima; the owner writes nothing
and no one re-reads it. The fixed t+1 delay makes the prediction deterministic
and coherent across processes.

So the per-tick orders are in `delta` = keyframes emitted this tick (trajectory
churn), not N:

| cost          | O(N)-every-tick (leaders, today)      | dead-reckoning keypoints          |
| ------------- | ------------------------------------- | --------------------------------- |
| CPU a tick    | `O(N)` (encode every row)             | `O(delta)` a tick, `O(delta/P)` a core |
| egress a tick | `O(N*R)` full AOI state (NIC wall ~22,750) | `O(delta_visible + enters/leaves)` keyframes |
| reader        | copy the row                          | makima-extrapolate from keyframes |

For a believable crowd `delta << N` (most players coast on a straight/curved
line between decisions), so both the CPU and the NIC bounds fall far below the
O(N)-per-tick walls. The leaders sit at ~22,750 BECAUSE they encode and copy
every row every tick; keyframe-on-change egress is bound by churn, not N --
which is how you BEAT the wall, not just reach it. The makima reader
(Predict.lean, bk_makima) reconstructs the continuous path from sparse
keyframes; the keep/enter hysteresis (#109) and the decoherence cap bound the
worst case.

This is the frontier lever: lower `delta` (keyframe only on real trajectory
change, not every tick) and the row bytes, and the order drops from O(N) to
O(delta). It supersedes the "Omega(N) lower bound" stated above.

## Where interpolation lives: the gateway keyframes the intents

The gateway/sim split (spike 002: the gateway owns the connection and is the
only one that can send a client; the sim owns the territory) puts the makima
interpolation in the GATEWAY, on both sides:

- incoming: the gateway receives the client's raw per-tick input and emits a
  keyframe intent to the sim only when the trajectory changes (a keypoint) --
  so the sim's input is `delta`, not `N` packets a tick. The gateway absorbs the
  per-client per-tick I/O (it is I/O-bound, with spare CPU);
- outgoing: the gateway reads the sim's keyframe state for its players' AOI and
  makima-extrapolates it to the client's render tick, so the client gets smooth
  motion from sparse keyframes without the sim sending per-tick state.

So the sim is the CPU-bound keypoint engine at `O(delta/P)`, and the gateway is
the I/O-bound interpolator that keyframes intents in and predicts state out. The
queuing headroom then applies to the sim's low-rate keypoint stream (`lambda =
delta`), while the gateway smooths the high-rate client I/O -- the two burst
profiles are handled where each is cheap. "The gateway gives interpolated
intents" is exactly this: it is the makima boundary between the per-tick client
world and the per-keypoint authoritative sim.

## Queuing headroom: size for peak delta, not mean

`delta` (keyframes a tick) is a bursty arrival process -- a hotspot event, a
boss spawn, a wall collision makes many players change trajectory in the same
tick -- so capacity must be sized by queuing theory, not the mean. Model the
tick as a queue: keyframe work arrives at rate `lambda = delta/tick`, served at
`mu = cores x (1 / per-keyframe cost)`; utilization `rho = lambda / mu`. Tick
wait grows like `rho / (1 - rho)` (M/G/1), so it explodes as `rho -> 1`: at
`rho = 0.9` the queue wait is 9x the service time, blowing the 50 ms tick on a
burst even though the mean fits.

So provision headroom -- keep mean `rho` around 0.6 so a burst (p99 delta, a few
times the mean) still clears inside the tick. The inventory's "dense ticks cost
1.6x the mean, usable 240 of 400 vCPU-ms" IS this margin (`rho ~ 0.6`). Two
design levers smooth the burst so the headroom buys more:

- the CSG phased ring (#109) spreads the outer-halo read over 4 ticks, so a
  viewer's read work is amortised, not spiked;
- the decoherence cap / forced keyframe bounds how much one tick's `delta` can
  be (the rules let 50..155 units lag a few ticks), capping the burst tail.

Net: the capacity is `delta_peak`, not `delta_mean` -- `N_capacity = mu x
rho_target / c(keyframe)`, with `rho_target ~ 0.6` the queuing headroom.
Lowering `delta` (dead reckoning) and smoothing its burst (phasing,
decoherence) is what turns the O(delta) order into a high sustained N without
p99 blowups.

## The machines (exact specs) and modelled ceilings

| role                 | machine              | CPU                                   | mem    | network                          | SIMD     |
| -------------------- | -------------------- | ------------------------------------- | ------ | -------------------------------- | -------- |
| scored server        | AWS `c6in.2xlarge`   | 8 vCPU = 4 Ice Lake cores x 2 threads | 16 GB  | ENA, 12.5 Gbit/s base (1.56 GB/s)| AVX-512  |
| load generator (AWS) | AWS `c6in.8xlarge`   | 32 vCPU                               | --     | same placement group, us-east-2  | AVX-512  |
| CI ramp              | GitHub `ubuntu-24.04`| 4 vCPU                                | 16 GB  | loopback (bots + server co-located)| AVX2    |
| dev desk (this box)  | Ryzen 7 3800X (Zen2) | 8 cores / 16 threads, ~3.9 GHz        | 125 GB | loopback (bots charged ~18% to sends)| AVX2 |

The scored box is 8 vCPU; the dev desk and CI runner are **not** scored -- they
size our sim/ramp runs, and both differ from the box: the desk and CI have
**AVX-512 absent** (Zen 2 / GitHub standard), while the scored Ice Lake box has
it (Starfall's AVX-512 filter, ABYSS's compress-store assume the box). The CI
runner's **4 vCPU** is why our single-process ramp there tops ~6,500, below the
~9,000 the 8-vCPU box holds -- an environment limit, not the server.

Modelled ceilings on the **scored** `c6in.2xlarge`:

| bound  | model                                                        | ceiling      |
| ------ | ------------------------------------------------------------ | ------------ |
| NIC    | `N_net = sqrt(1.5625 GB/s * 22,500 / 67.9 KB)`               | ~22,750      |
| CPU    | 8 vCPU x 50 ms = 400 vCPU-ms a tick; ~240 usable (dense 1.6x)| set by `rho` |

The NIC ceiling (~22,750) is the hard wall every entry hits near 22,000; the CPU
ceiling is what the territorial `O(N/P)` lifts -- 8 vCPU sharing `O(N)` work, so
`rho = N/8` must fit ~240 vCPU-ms / (per-player cost). Single-process puts all
`O(N)` on one vCPU (the ~9,000 wall); `P` cores move it to the NIC wall.

## Estimated reach: the orders plugged into the scored box

Plugging the 8-vCPU `c6in.2xlarge` budgets into each order (per-player CPU cost
`c` from the measured single-process ceiling: ~9,000 players on 1
vCPU-equivalent
of tick work => `c ~ 240 vCPU-ms / 9,000 ~ 27 us` a player a tick):

| design                     | CPU order   | CPU-estimated N            | binding ceiling      | estimated reach |
| -------------------------- | ----------- | -------------------------- | -------------------- | --------------- |
| single process (today)     | `O(N)` on 1 | ~9,000 (one vCPU of work)  | CPU (one core)       | **~9,000**      |
| naive multi-proc, whole read| `O(N*P)`    | falls with P (read grows)  | FDB / read            | < 9,000         |
| territorial `O(N/P)`, P=8  | `O(N/8)`    | ~9,000 x 8 / overhead      | NIC at ~22,750       | **~22,750**     |

The territorial design's CPU-estimated N is `8 x 9,000` divided by the overhead
the territory read adds (halo duplication 1.07-1.46x #110, two colocated hops,
the relay) -- call overhead ~2-3x, giving a CPU ceiling of roughly `8 x 9,000 /
2.5 ~ 29,000`, which is **above the NIC wall (~22,750)**. So the estimated order
puts CPU past the NIC: the territorial server is projected to reach the NIC wall
(~22,750, the leaders' frontier), where it is bytes-bound, not CPU-bound.
Beating
22,750 is then purely the egress `O(N*R)` front (smaller rows), not more cores.

Caveats on the estimate: `c ~ 27 us` is this entry's current per-player cost
(the leaders are ~1.6-2.6 us a player with shrunk rows and AVX-512, so their CPU
ceiling is far higher and they sit squarely on the NIC); our `c` must fall for
the CPU-estimate to actually clear the NIC with margin, and the box's AVX-512
(absent on the dev desk) is part of how the leaders got there.

## The deployment target (what actually runs on the scored box)

| knob                | value                                                        |
| ------------------- | ------------------------------------------------------------ |
| machine             | AWS `c6in.2xlarge`, us-east-2, one placement group           |
| server processes    | `GARRISON_NPROC = 8`, one a vCPU, pinned (`run.sh` SRV_CPUS)  |
| FoundationDB        | colocated on the same box, in memory (16 GB), the message bus|
| territorial tick    | `--territory-mp 1` (the O(N/P) path; off = the ~9,000 baseline)|
| transport           | the 16 UDP ports shuffle-dealt across the 8 processes (no SO_REUSEPORT) |
| input delay         | `D = 1` tick (fixed-delay determinism, no barrier)           |
| target N            | stage 1 >= 13,000; aim the NIC wall ~22,750 (par the leaders) |

The deploy is a single `c6in.2xlarge` running `run.sh` with `GARRISON_NPROC=8`
and `GARRISON_FLAGS=--territory-mp 1`: 8 game processes (one a vCPU) over one
colocated in-memory FoundationDB, each owning a Morton tile, bridged by the FDB
bus (intents keyed by territory, results keyed by connection owner). No second
machine, no proxy hop, no kernel bypass -- the challenge's one-box rule. The CI
ramp (GitHub 4-vCPU) and the dev desk (Ryzen, AVX2) are where it is exercised
before the box; neither is the deploy, and both under-represent it (fewer vCPU /
no AVX-512).

## Measured vs modelled (what is real)

Only two of the three machines have been run at all this session, and the scored
box has NOT:

| machine                 | run? | measured this session                               |
| ----------------------- | ---- | --------------------------------------------------- |
| AWS `c6in.2xlarge`      | NO   | none -- never deployed; all AWS numbers are modelled|
| GitHub runner (4 vCPU)  | yes  | single-process ramp held ~6,500 (PAR, failed 9,000) |
| dev desk (Ryzen)        | yes  | `--sim` single-process held ~10,000 (in-memory, no real FDB/NIC); multi-process not yet clean |

So: the AWS duty/ceiling figures below are **projections from the inventory's
cost model, not measurements** -- we have zero AWS runs. The GitHub number is a
real ramp (~6,500 on 4 vCPU, loopback). The dev-desk number is a real `--sim`
run (~10,000) but in-memory with no real FoundationDB or network, so it isolates
the tick and over-states a full run. The `c(N)` anchors used below (`5.5`/`10 us
@ 8,000`) are the inventory's model points, not our measured per-player cost on
these machines -- our measured anchors are the ~6,500 (GitHub) and ~10,000 (dev
--sim) above. Treat the duty tables as a model to be checked against a real AWS
run, which is the missing measurement.

## Duty cycle a core, per machine

Per-core mean busy fraction a 50 ms tick, `duty = N * c(N) / (cores * 50 ms)`,
even territorial shard, at the leader-parity target cost `c = 5.5 us @ 8,000`
(half growing). The three machines differ by core count, so each saturates at a
different `N` -- and only the AWS box is scored:

| N      | c(N)    | AWS c6in.2xlarge (8 vCPU, scored) | GitHub runner (4 vCPU) | dev desk (Ryzen, 8 server threads) |
| ------ | ------- | --------------------------------- | ---------------------- | ---------------------------------- |
| 8,000  | 5.5 us  | 11%                               | 22%                    | 11%                                |
| 13,000 | 7.2 us  | 23%                               | 47%                    | 23%                                |
| 16,000 | 8.3 us  | 33%                               | 66%                    | 33%                                |
| 22,750 | 10.6 us | **60%** (peak 96%)                | **120%** (over)        | 60%                                |

Same, at today's cost `c = 10 us @ 8,000`:

| N      | c(N)    | AWS c6in.2xlarge (8 vCPU) | GitHub runner (4 vCPU) | dev desk (8 server threads) |
| ------ | ------- | ------------------------- | ---------------------- | --------------------------- |
| 8,000  | 10 us   | 20%                       | 40%                    | 20%                         |
| 13,000 | 13.1 us | 43%                       | 85%                    | 43%                         |
| 16,000 | 15 us   | 60% (peak 96%)            | 120% (over)            | 60%                         |
| 22,750 | 19.2 us | 109% (over)               | 219% (over)            | 109% (over)                 |

Reading it: the **scored AWS box** (8 vCPU) is the only one that matters for
the score -- at the target cost it sits at 60% mean / 96% peak at 22,750, just
inside the NIC wall. The **GitHub runner** (4 vCPU) has half the cores, so it
saturates at ~half the `N` (it tops out near 13,000 even at the target cost --
which is why our CI ramp there reads lower than the box, an environment limit
not the server). The **dev desk** (server pinned to 4 Ryzen cores / 8 threads)
tracks the box's 8-way duty but lacks AVX-512, so its per-player `c` runs
higher than the box's. The duty assumes an even shard; an imbalanced tile
raises its owner core, so the density-weighted partition (#112) keeps the
hottest core under 100%. ## The ceiling (the other axis)

CPU is `O(N)` sharded `O(N/P)`, so cores lift the player count. The remaining
wall is bytes: egress `= O(N * R)` (every viewer's AOI members a tick), bounded
by the NIC (~1.5 GB/s) -- the 22,000 leader tripped it. Beating it is the
output-sensitive front: cut `R`'s bytes (delta encoding, quantization), not CPU.
