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

## The ceiling (the other axis)

CPU is `O(N)` sharded `O(N/P)`, so cores lift the player count. The remaining
wall is bytes: egress `= O(N * R)` (every viewer's AOI members a tick), bounded
by the NIC (~1.5 GB/s) -- the 22,000 leader tripped it. Beating it is the
output-sensitive front: cut `R`'s bytes (delta encoding, quantization), not CPU.
