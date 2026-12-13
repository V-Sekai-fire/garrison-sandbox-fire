# Challenge inventory: the scoring box, the rules, the leaders, our position

Sources: the challenge's `docs/CORE.md` and `ops/` at upstream `6df619e`, the
leader's research notes (`submissions/hell-casino-spaceghost/research/scaling/`
at `4615a4e`), the official benchmark comments on the upstream entry pull
requests, and our own measurements (`CHANGELOG.md`, rounds 2 to 4).

## The scoring machines

| | Game server | Load generator |
| --- | --- | --- |
| Instance | AWS `c6in.2xlarge` | AWS `c6in.8xlarge` |
| CPU | 8 vCPU: 4 Ice Lake cores, 2 threads each | 32 vCPU |
| Memory | 16 GB, everything in memory | |
| OS | clean Ubuntu 24.04, no language runtimes | |
| Network | ENA, a receive queue per core (RPS off), private network, one placement group, `us-east-2`; 12.5 Gbit/s baseline, burst above it on AWS allowance credits | same placement group |
| Tuning | `ops/tune-linux.sh`: socket buffers 16 MB max, `netdev_max_backlog` 250,000, 1M files, conntrack not loaded | |

- `install.sh` runs once as root; `build.sh` runs on the scoring box as a
  normal user with network access, 10-minute limit (so a CPU-specific build,
  `-march=x86-64-v3` or runtime dispatch, is allowed: the leader does it);
  `setup.sh` runs as root for extra `sysctl` only; `run.sh` runs as a normal
  user with `HOTSPOT_SEED` and `PORT` and answers `HELLO` on 16 UDP ports
  within 30 s.
- No other machines: FoundationDB runs on the same box, in our CPU budget.

## The network rules

- Normal kernel networking only: epoll, io_uring, `sendmmsg`, UDP GSO, socket
  options, `sysctl`, CPU pinning. No AF_XDP, DPDK, raw sockets, packet-building
  eBPF, custom kernels or modules.
- Fixed wire: frames `u16 len, u8 opcode, payload`, little-endian; datagrams
  at most 1,400 bytes; the cookie handshake; a STATE record is 13 bytes (id,
  x, y, flags). Packing, batching, threads, socket count and the spread of
  clients over the 16 ports are ours.
- Clients must survive lost, duplicated and reordered datagrams (a few in a
  million on the official box).
- A server above 100 KB or 100 datagrams a player a second owns any load
  generator overload: the step fails instead of being void.
- The bytes the rules require grow with crowd density: a group of `K` players
  all within 50 units needs `2,080 × K × (K − 1)` bit/s of records alone. At
  the standard crowd (40% chase the hotspot) 22,500 players need about 12.2
  Gbit/s of IPv4 traffic, the NIC's baseline. Past about 22,000 every entry
  is limited by the network, not the CPU (leader's measurement).

## The game rules (core v1, frozen)

- One 2D world, 10,000 by 10,000 units, no shards, instances or layers of
  the world. Splitting the work inside the box is free.
- 20 ticks a second; every player gets TICK_END every tick. Movement 100
  units a second (5 a tick), exact, on the shared terrain map (at most 20%
  blocked, connected, no dead zones, spawns on layer 0).
- The hotspot jumps exactly 3,000 units every 60 s (radius 200, splitmix64
  from `HOTSPOT_SEED`). Bots: 40% wander, 40% chase the hotspot, 20% stand and
  USE. At least 50% of chasers must reach the hotspot before each jump.
- Visibility: everyone within 150, nobody beyond 155; within 50 a position
  every tick; 50 to 155 at least every 4th tick; enter and leave within 4
  ticks; INFO before the first position.
- USE: one outcome from `data/core.json`, answered within 2 ticks, too-early
  USE rejected (`REJECT 0x03, 15`), balances exact, odds within 5σ over the
  run (a miss scores the run 0).
- Spawn points are each game's choice; spreading them thins crowds and can
  raise the score (CORE.md design notes). Extension opcodes 0xA0 to 0xFF are
  free. No special-casing bots (audited in the open source).
- A playable browser client in `web/index.html`, through the bridge's
  WebSocket at `/ws`. MIT. One entry a person, a pull request into
  `submissions/<game>-<user>/` before 2026-12-26.

## Scoring

| Check | Pass |
| --- | --- |
| Tick jitter | p95 < 50 ms, p99 < 100 ms |
| Input latency | MOVE ack and USE result: p95 < 100 ms, p99 < 150 ms |
| Coverage | missed ticks + drops < 0.5%; 99% connected; 99.9% welcomed in 2 s |
| Visibility | 99.9% of checks; at most 0.01% of records beyond 155.5 |
| Exact rules | at most 0.2% wrong |

The ramp starts at 1,000 and adds 1,000 a minute; on a failure it drops 500
and judges once more. A fresh run then holds that count for 5 minutes,
stepping down 1,000 until a hold passes: the score. Ties: hold jitter p99,
then bytes a player. A maintainer labels the pull request `benchmark` to run
it. The top 5 go live in the browser for the Best MMO vote.

## The leaders (official scores, upstream pull requests, 2026-12-13)

| Entry | Score | What it does |
| --- | --- | --- |
| Hell Casino (Spaceghost, Nelua) | **22,000** (23,000 failed the hold) | in memory; each 13-byte row encoded once a tick and copied in runs; 16 ports claimed by an atomic counter; 4 transmit blocks a port and up to 8 sender threads (`sendmmsg` of 64, GSO); per-viewer survey turns spread over each port; 5-tick shared position history; x86-64-v3 code path chosen at startup; hot record shrunk 2,376 to 192 bytes; in-process replay harness with byte-identical checks |
| Starfall Arena | 15,000 | AVX-512 filter, 16 positions at a time |
| Starfall Meadow | 14,000 | |
| Snow Man's Land, ABYSS | 13,000 | |
| Ghost Town | no official score (claims about 20,000 to 21,000) | pre-encoded fixed-width records written straight into packets |
| DOORBUSTER | needs review (claims 30,000) | |
| Million-Pound Fish | | shares interior STATE blocks between nearby viewers |

Leader cost: 6.38 µs of server CPU a delivered player tick (20,000 players,
in-process delivery 32.03 CPU-ms a tick, about 1.6 µs a player; the kernel
send call the rest). Official hold at 22,000: jitter 17 / 23 ms, 64.5 KB a
player a second.

## Our position (2026-12-13)

Desk: Ryzen 7 3800X (Zen 2), the server on 4 cores (8 threads), the bots on
the other 4, one machine, an empty network namespace (no firewall). The desk
charges the bots' loopback receive to the server's sends (about 18% of the
server CPUs); the official box does not, so desk numbers read pessimistic.

| | Garrison (desk) | Leader (official) |
| --- | --- | --- |
| Capacity | 9,000 passes; 9,500 passes or fails between runs | 22,000 |
| CPU a player tick | 13.4 µs at 8,000 (node visibility, #76) | 6.4 to 7.3 µs |
| User-space part | about 7 to 8 µs | about 1.6 µs |
| Jitter at our capacity | p95 19 to 23, p99 25 to 29 ms | 17 / 23 ms at 22,000 |
| FoundationDB | 0.23 ms of the tick; every row committed | none |
| Official score | none (submission later, by decision) | 22,000 |

## Frontier learning policy (from round 5)

- A **level** is a hold at `N` players on the desk split (server CPUs 0-3 and
  8-11, bots 4-7 and 12-15, empty network namespace), 60 s judged, on round
  2's 8 crowd-situation seeds (3, 6, 106, 44, 1, 28, 19, 2) by `HOTSPOT_SEED`.
- **Success** of a seed: the hold PASSes every bot check. `s` of 8; regret is
  1[s ≥ 1] − s/8. The frontier is the lowest `N` where main's `s` is below 8.
- **Keep a player** when its `s` beats main's on the same desk session by at
  least 2 (the null margin measured in round 3); at a mastered level, when its
  CPU a player tick falls beyond the spread of main's own holds. Tick p99 and
  bytes a player break ties.
- Every round: a null lane (main against main), a planted lane (a known cost
  or defect that must be seen), success written before any result, and the
  8-seed conformance gate in CI. Sim first: a model with a brute-force rule
  check and a planted bug before any server change.
- Level search: a level both sides master moves up 500 players.
- Validation, not training: the official box, through the upstream pull
  request, when the operator decides.

## The commitment rule (operator, 2026-12-13)

Any optimization that frontier learning discovers and validates (kept by the
policy above, through the CI gate) is committed and shipped, unless one of
the items below forbids it explicitly. Nothing else holds a validated
optimization back. FoundationDB is used in every build: every player's row
reaches it; its settings, commit shape and timing may be tuned.

Explicitly forbidden (the complete list we check a change against):

| Source | Forbidden |
| --- | --- |
| CORE.md, wire | changing the frame layout, the datagram layout, the handshake, or the 1,400-byte datagram limit; v1 is frozen |
| CORE.md, world | shards, instances, layers or copies of the world: two players next to each other always see each other |
| CORE.md, movement | any movement other than the exact rule on the shared terrain map; a terrain map breaking its validity rules (at most 20% blocked, connected, no dead zones, spawns on layer 0, free layers reachable, the crowd can follow the hotspot) |
| CORE.md, visibility | any position beyond 155 units; near players less than every tick; far players less than every 4th tick; enter or leave later than 4 ticks; a position before INFO |
| CORE.md, USE | other odds than `data/core.json`; a balance anything but USE's own total; answers later than 2 ticks; accepting a too-early USE or an illegal LAYER |
| CORE.md, networking | kernel bypass: AF_XDP, DPDK, raw sockets, packet-building eBPF, custom kernels or kernel modules |
| CORE.md, bots | special-casing bots: a human and a bot get the same bytes from the same code path and the same build |
| CORE.md, machine | other machines or services off the box; anything not built and run from our submission folder by the four scripts within their limits (`build.sh` 10 minutes, `run.sh` answering in 30 s) |
| CORE.md, load generator | more than 100 KB or 100 datagrams a player a second if it overloads the load generator (the step fails) |
| CORE.md, entry | more than one entry; a license other than MIT; no playable browser client in `web/`; dropping a client for anything but a malformed or unknown core frame |
| AWS Acceptable Use Policy | touching anything but our own instance: the load generator, the benchmark account, other hosts, network abuse or security probing |

Allowed by name, and so in scope for frontier learning: packing and batching
(`sendmmsg`, GSO, io_uring), threads, sockets, the spread over the 16 ports,
resend timing, socket options, `sysctl` through `setup.sh`, CPU pinning,
memory layout, a CPU-specific build on the scoring box, splitting the work
over threads or processes on the box, spawn placement (CORE.md: "spreading
spawns out thins crowds and can raise your score"), extension opcodes, and
lighter games ("a server that sends minimal data outside the core can score
higher").

## Round 5 players, toward parity, in order

1. Node visibility, near ticks: skip a near-tick node that no player entered
   or left since the survey; grow bulk runs from leaves to their parents.
2. Frames written once: rows go straight into the GSO datagram buffer, no
   `view.out` then `Packer` copy (Ghost Town).
3. The scoring CPU's instruction set: `-march=x86-64-v3` for the kernels with
   a runtime fallback (Hell Casino).
4. A compact hot record per player (Hell Casino's 2,376 to 192 bytes).
5. Senders overlap building: transmit blocks a port and sender threads.
6. Spawn spread (game design, allowed by CORE.md): fewer visible pairs, fewer
   bytes; judged in the fun round as much as the score.

## Viability

- The leader's design is the measured path to 22,000: our three previous
  visibility rewrites moved per-pair work; node visibility is the first that
  removed it (−15.6%). The remaining 2× is user space (frames, records, the
  per-player work node mode leaves).
- FoundationDB is not the cost (0.23 ms a tick) and stays.
- The desk is a training signal only. The score is the official box; a
  submission gives it, 13 days before the deadline.
- Every change lands as a pull request with a task list, a simulation first,
  a planted lane, the 8-seed gate and a measured result, so many people can
  work on it in parallel and every claim is checkable.
