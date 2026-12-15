# Growth, machines, and the real order (2026-12-15)

What drives cost, on which machines, and the order the design actually reaches.
Written once, not restated; later corrections folded in, not appended.

## Inputs

| symbol  | meaning                                                           |
| ------- | ----------------------------------------------------------------- |
| `N`     | players in the world                                              |
| `P`     | server processes (the box has 8 vCPU = 4 cores x 2 threads)       |
| `delta` | players emitting a new keyframe this tick (a trajectory change)   |
| `R`     | AOI members a viewer (output; capped by density / decoherence)    |
| `H`     | halo = the lightcone radius (not a constant): see below           |

## The order

You do NOT touch every player every tick. With makima dead reckoning
(RFD66606-6009, "intents reliable, state as timeline") a player is written and
read only at its KEYPOINTS -- trajectory changes; between them every reader
predicts its position by makima, and the t+1 fixed delay makes that
deterministic across processes. So the per-tick order is in `delta`, not `N`:

| cost        | O(N)-every-tick (leaders today)   | dead-reckoning keypoints (us)         |
| ----------- | --------------------------------- | ------------------------------------- |
| CPU a tick  | `O(N)` encode every row           | `O(delta)` total, `O(delta/P)` a core |
| egress      | `O(N*R)` full state (NIC ~22,750) | `O(delta_visible + enters/leaves)`    |
| reader      | copy the row                      | makima-extrapolate from keyframes     |

For a believable crowd `delta << N` (players coast between decisions). The
leaders sit at the ~22,750 NIC wall BECAUSE they ship every row every tick;
keyframe-on-change egress is bound by churn, not `N` -- the way to beat the
wall. (An earlier draft claimed Omega(N); that was wrong -- dead reckoning is
O(delta).)

The halo `H` is the LIGHTCONE, not a fixed number: it is the furthest a player
can enter a viewer's AOI within the delay window, the max over players of their
reach -- `H = AOI_KEEP + max_player_speed * D`. The 160 units (155 keep + 5) is
just the `D=1`, 5-units-a-tick-cap instance; a larger delay `D` or a faster
entity grows it. The lightcone proof is the read-completeness guarantee:
nothing beyond `H` can affect the view within `D` ticks, so reading the tile
grown by `H` misses no neighbour (#128 proved the 7-cell instance covers the
AOI with 0 misses). This sets a real tension with the queuing headroom below: a
larger `D` cuts keyframes and smooths bursts but grows the lightcone halo (more
read duplication), so `D` is chosen where the two balance (`D=1` here).

If dead reckoning is off (every player keyframes every tick, `delta = N`), the
order degrades to the territorial `O(N/P)` a core: each shard reads its tile +
halo, not the whole world. Measured in sim (#145): a shard reads 13.6% of the
world at P=8 (7.3x less than whole-world), the CSG phased halo (#109) keeping
the duplication tax ~13%. That O(N/P) is the floor WITHOUT dead reckoning; with
it, O(delta/P) is far lower.

## Where interpolation lives

The gateway/sim split (spike 002): the gateway owns the connection (only it can
send a client); the sim owns a Morton territory. Interpolation lives in the
gateway, both sides -- it keyframes the client's raw per-tick input into
keypoint intents for the sim (so the sim's input is `delta`), and
makima-extrapolates the sim's keyframe state out to the client's render tick.
The sim is the CPU-bound keypoint engine `O(delta/P)`; the gateway is the
I/O-bound interpolator.

## Queuing headroom

`delta` is bursty (a hotspot event turns many players at once), so size by
queuing, not the mean: `rho = lambda/mu`, tick wait ~ `rho/(1-rho)` blows up as
`rho -> 1`. Keep mean `rho ~ 0.6` so a p99 burst still clears the 50 ms tick --
the inventory's "usable 240 of 400 vCPU-ms (dense 1.6x)" IS this margin. The CSG
phased ring (#109) spreads the outer read over 4 ticks and the decoherence cap
bounds one tick's `delta`, smoothing the burst. Capacity is `delta_peak`.

## The machines

| role              | machine              | CPU                        | network                    | SIMD    |
| ----------------- | -------------------- | -------------------------- | -------------------------- | ------- |
| scored server     | AWS `c6in.2xlarge`   | 8 vCPU (4 Ice Lake x2)     | ENA 12.5 Gbit/s (1.56 GB/s)| AVX-512 |
| load gen          | AWS `c6in.8xlarge`   | 32 vCPU                    | same placement group       | AVX-512 |
| CI ramp           | GitHub `ubuntu-24.04`| 4 vCPU                     | loopback                   | AVX2    |
| dev desk          | Ryzen 7 3800X        | 8c/16t Zen2                | loopback                   | AVX2    |

Only the AWS box is scored. The CI runner (4 vCPU) and dev desk (no AVX-512)
under-represent it; both differ from the box.

## Measured vs modelled, and players

| path                        | order        | players (status)                                   |
| --------------------------- | ------------ | -------------------------------------------------- |
| single process (today)      | `O(N)`       | ~9,000 box (modelled); 6,500 GitHub, 10,000 dev `--sim` (measured) |
| naive multi-proc, whole read| `O(N*P)`     | 0 (measured; barrier cascade, #147)                |
| territorial, no dead reckon | `O(N/P)`     | unmeasured; proven O(N/P) in sim (#113/#144/#145)  |
| territorial + dead reckoning| `O(delta/P)` | unmeasured; the target order                       |
| leaders (reference)         | `O(N)`       | 15,000-22,000 (official), NIC-bound                |
| stage 1 gate                | --           | 13,000 (we do NOT pass yet)                        |

No AWS run exists -- every AWS figure is modelled from the inventory's cost
model. Single-process is measured ~9,000 (box est) / 6,500 (CI) / 10,000 (dev
`--sim`, in-memory, no real FDB/NIC); naive multi-proc measured 0. The
territorial orders are proven in sim but not yet in a live conformant server
(#147). The player number between 9,000 and the NIC wall is the missing
measurement.

## Ceilings on the scored box (dead-reckoning aware)

Let `K` = the average ticks between a player's keyframes (a trajectory change --
the conic/arc or gait changes). O(N)-every-tick is `K = 1`; dead reckoning with
conic/arc prediction raises `K` (a coasting, orbiting, or ballistic player
keyframes only when its conic changes). Both walls move out with `K`:

| bound | at K=1 (leaders today) | with dead reckoning          | scaling   |
| ----- | ---------------------- | ---------------------------- | --------- |
| NIC   | ~22,750                | `~22,750 * sqrt(K)`          | `sqrt(K)` |
| CPU   | ~16,000-30,000 (by c)  | rises ~linearly in K, to the visibility floor | `~K` |

The NIC wall is `N_net = sqrt(1.5625 GB/s * 22,500 / (67.9 KB / K))`: bytes a
player a second fall ~`1/K` when a keyframe is sent every `K` ticks instead of
every tick, so `N_net` grows as `sqrt(K)` -- `K=4 -> ~45,000`, `K=9 -> ~68,000`.
The CPU wall rises ~linearly in `K` (process `delta = N/K` keyframes a tick), up
to the visibility floor: enters/leaves and per-viewer AOI maintenance are not
fully escaped by prediction, so beyond some `K` that floor, not keyframe churn,
binds.

Honest caveats: `K` is game-dependent (how often players really change
trajectory) and MUST be measured, not assumed; the conic predictor must stay
byte-exact to the authoritative sim for the keyframe to be skippable; and the
incremental-visibility floor is unquantified here. So dead reckoning moves the
ceilings from ~22,750 toward `22,750*sqrt(K)` with a real but unmeasured `K` --
the estimate to confirm live (#147), not bank. Per-player cost `c` and row bytes
still set the `K=1` anchor (leader 6.38 us at 20,000; our estimate ~10 us at
8,000; target 5.5 us).
## Deployment target

One `c6in.2xlarge`: `run.sh` with `GARRISON_NPROC=8` (one game process a vCPU,
pinned) over one colocated in-memory FoundationDB, `--territory-mp 1`, the 16
UDP ports shuffle-dealt across the processes (no SO_REUSEPORT), `D=1` fixed
delay. Target: stage 1 >= 13,000, aim the NIC wall ~22,750. One box, no proxy
hop, no kernel bypass. CI (4 vCPU) and the dev desk (AVX2) exercise it before
the box and both under-represent it.
