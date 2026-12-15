# Scaling theory: order, motion codec, interest, machines (2026-12-15)

Consolidates the scaling analysis (supersedes the separate bigo-growth,
capacity, sota and periodic-motion notes). What drives cost, how motion and
interest compress, the machines, and the honest player estimates.

## The order

Two distinct things, do not conflate them:

- **interpolation** = RECOVER the exact motion between two KNOWN keyframes (the
  t+D delay supplies the future endpoint) -- lossless, byte-exact. This is the
  server/relay compression and the only thing that holds under byte-exact
  scoring.

- **dead reckoning** = GUESS the motion forward from the last keyframe (no
  future endpoint) -- approximate. Used only at the live client edge to hide
  latency, reconciled when the real keyframe arrives.

You do NOT touch every player every tick. The sim commits a keyframe only at a
player's KEYPOINTS -- when its trajectory changes; between them every reader
INTERPOLATES its position between the bracketing keyframes -- the t+D delay
gives the receiver the NEXT keyframe before it must show the in-between, so
this is interpolation (EXACT, byte-for-byte), not extrapolation (which would be
approximate and break byte-exact conformance). So per-tick cost is in `delta`
(keyframes this tick), not `N`:

| cost       | O(N)-every-tick (leaders)         | interpolated keypoints (us)           |
| ---------- | --------------------------------- | ------------------------------------- |
| CPU a tick | `O(N)` encode every row           | `O(delta)` total, `O(delta/P)` a core |
| egress     | `O(N*R)` full state (NIC ~22,750) | `O(delta_visible + enters/leaves)`    |

`delta << N` for a believable crowd. Without keyframe interpolation the floor
is the territorial `O(N/P)` a core (a shard reads its tile + halo, not the
world; 13.6% of the world at P=8, #145). The lower bound is `delta`, not `N`.

## The motion codec: one phase manifold

Gait, trajectory, and makima are the SAME object -- a phase manifold `M(phi)`:
advance a phase and INTERPOLATE the segment between the two bracketing
keyframes through basis coefficients -- exact, because both endpoints are known
(the delay). A keyframe is `(phi, basis params)`; a new one is sent only when
the MANIFOLD (params) changes, not the phase. Differ only in basis:

| motion              | basis                                       |
| ------------------- | ------------------------------------------- |
| line/arc/orbit/jump | a CONIC (quadratic) -- a section of a cone  |
| gait (pose)         | periodic sin/cos (WalkTheDog, FSQ not VQ)   |
| free trajectory     | piecewise-cubic Hermite = makima (fallback) |
| recorded clip       | a learned loop dictionary (FSQ codes)       |

Conics cover every natural root path -- line (radius->inf), arc (strafe/turn),
ellipse (orbit), parabola (jump/ballistic), hyperbola (slingshot) -- so a whole
manoeuvre is one keyframe. Choose the most structured basis that fits
(compress), advance the phase by makima (predict), re-keyframe on a manifold
change (keypoint). Replace any VQ codebook with robust FSQ: bit-exact integer
codes, no codebook collapse -- which suits byte-exact conformance.

The geometry closes: a conic is a section of a cone, and the halo `H` IS the
lightcone (`AOI_KEEP + max_player_speed * D`, the causal cone -- #128 proved the
7-cell instance covers the AOI). One cone bounds interest AND shapes the motion
curves; the motion primitives are its spatial sections, the halo its causal one.

## Interest management: territory, gateway, queuing

- **Territory:** each process owns a Morton/octree tile; it reads the tile + the
  lightcone halo (the CSG phased ring #109: inner every tick, outer ring in 4
  quadrant phases), O(N/P + halo), never the world.

- **Gateway/sim split (spike 002):** the gateway owns the connection (only it
  can send a client), keyframes the client's raw input into keypoint intents
  for the sim, and makima-INTERPOLATES the sim's keyframe state to the delayed
  render tick (between the two keyframes it holds -- exact, not a forward
  guess). The sim is the CPU-bound keypoint engine `O(delta/P)`; the gateway
  the I/O-bound interpolator.

- **Queuing headroom:** `delta` is bursty (a hotspot event turns many at once);
size by queuing, `rho = lambda/mu`, keep mean `rho ~ 0.6` (the inventory's 240
of 400 vCPU-ms margin) so a p99 burst clears the 50 ms tick. The phased ring
and the decoherence cap smooth the burst.

## The machines (only the AWS box is scored)

| role          | machine               | CPU                  | network                     | SIMD    |
| ------------- | --------------------- | -------------------- | --------------------------- | ------- |
| scored server | AWS `c6in.2xlarge`    | 8 vCPU (4 cores x 2) | ENA 12.5 Gbit/s (1.56 GB/s) | AVX-512 |
| load gen      | AWS `c6in.8xlarge`    | 32 vCPU              | same placement group        | AVX-512 |
| CI ramp       | GitHub `ubuntu-24.04` | 4 vCPU               | loopback                    | AVX2    |
| dev desk      | Ryzen 7 3800X         | 8c/16t Zen2          | loopback                    | AVX2    |

Single-process already uses all 8 vCPU (thread pool), so the territorial design
is NOT a x-cores multiplier -- its win is the per-shard working-set reduction
(O(N/P) read, 7.3x less at P=8) and dead reckoning (O(delta)), a throughput lift
on fixed cores. The CI runner (4 vCPU, no AVX-512) and dev desk (no AVX-512)
under-represent the box.

## Measured vs modelled, and players

| path                         | order        | players (status)                                               |
| ---------------------------- | ------------ | -------------------------------------------------------------- |
| single process (today)       | `O(N)`       | ~9,000 box (modelled); 6,500 CI, 10,000 dev `--sim` (measured) |
| naive multi-proc, whole read | `O(N*P)`     | 0 (measured; barrier cascade, #147)                            |
| territorial, no dead reckon  | `O(N/P)`     | unmeasured; proven O(N/P) in sim (#113/#144/#145)              |
| territorial + dead reckoning | `O(delta/P)` | unmeasured; the target order                                   |
| leaders (reference)          | `O(N)`       | 15,000-22,000 (official), NIC-bound                            |
| stage 1 gate                 | --           | 13,000 (we do NOT pass yet)                                    |

No AWS run exists; every AWS figure is modelled. The territorial orders are
proven in sim, not in a live conformant server (#147). The player number between
9,000 and the ceilings is the missing measurement.

## Ceilings (keyframe-interpolation aware)

Let `K` = avg ticks between a player's keyframes (`K=1` is O(N)-every-tick;
interpolation between keyframes recovers the K-1 ticks between exactly).
Both walls move out with `K`:

| bound | at K=1         | with keyframe interpolation             | scaling   |
| ----- | -------------- | --------------------------------------- | --------- |
| NIC   | ~22,750        | `~22,750 * sqrt(K)`                     | `sqrt(K)` |
| CPU   | ~16,000-30,000 | `~ linear in K` to the visibility floor | `~K`      |

NIC: bytes a player a second fall ~`1/K`, so `N_net ~ sqrt(K)` (K=4 ~45,000,
K=9 ~68,000). CPU: process `delta = N/K` keyframes, up to the enters/leaves +
AOI-maintenance floor. Caveats: `K` is game-dependent and MUST be measured; the
conic interpolant is byte-exact by construction (it reconstructs the committed
segment between known keyframes, not a forward guess); the visibility floor is
unquantified. So the ceilings move from ~22,750 toward `22,750*sqrt(K)` with a
real but unmeasured `K` -- to confirm live, not bank. Per-player `c` sets the
K=1 anchor (leader 6.38 us at 20,000; our estimate ~10 us; target 5.5 us).

## Can we do better? (literature)

Our composition IS the published SOTA: aura/nimbus focus (Benford-Greenhalgh),
the lightcone halo = Predicted Area of Influence (Newcastle predictive IM), IM
and dead reckoning (DS-RT), the two-level weak-consistency architecture,
zonal/Morton interest. Beyond it does not apply under the rules: Dyconits
(bounded inconsistency) relaxes consistency -- we score byte-exact;
Servo/MetaPaper add machines -- one-box. MetaPaper stalls ~800 (entity
processing not horizontally parallelisable); Garrison reaches 15-22k because
per-entity work is tiny. So "better" is the constant, not the order: lower `c`
(dead reckoning, 192-byte rows, AVX-512) and `delta`/bytes.

## Deployment target

One `c6in.2xlarge`: `run.sh`, `GARRISON_NPROC=8` (one game process a vCPU,
pinned), one colocated in-memory FoundationDB, `--territory-mp 1`, 16 UDP ports
shuffle-dealt across the processes (no SO_REUSEPORT), `D=1` fixed delay. Target:
stage 1 >= 13,000, aim the NIC wall. One box, no proxy hop, no kernel bypass.
