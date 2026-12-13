# The player tick: an inventory of ways to make it cheaper

Goal: the player tick 5x more efficient, measured as server CPU per player
per tick. Baseline: CI's ramp on main at 8,000 players costs 18.4 ms sim and
28.7 ms fanout per tick on 2 threads (about 5.9 µs a player-tick).

## Where the CPU goes (BPF, 2026-12-13)

`tools/ci/profile_hold.sh`, main b3caa34, seed 42, 5,048 players held, the box
on a c6in-like CPU set (4 cores, 8 threads), the bots on the other CPUs. The
server used 1.81 CPUs. Inclusive shares of the server's samples:

| Share | Where | Ours? |
|------:|-------|-------|
| 50.8% | `Udp::flush` → `sendmmsg` (kernel) | part |
| ~28% | of that: loopback delivery into the bots' sockets, and the desk's netfilter | no |
| ~22% | of that: our send path to the device (`udp_sendmsg`, `ip_make_skb`, route) | yes |
| 10.9% | `World::build_view_node` (the AOI walk) | yes |
| 8.2% | `World::emit_view` (frames from the sends) | yes |
| 6.5% | `Udp::send_tick` (reliable queue, packing) | yes |
| 4.4% | `World::was_within` (history membership) | yes |
| ~3% | `TickPool` spinning, `sched_yield` | yes |
| ~2% | FDB (`commit_start`, `run_block`, network thread) | yes |

What we do not own: everything after our datagram leaves the device. On the
desk and CI, loopback runs the bots' receive path inside our `sendmmsg`; on the
official box the bots are other machines. The gate counts only our frames and
our kernel send path, so no gain can come from the harness's side.

Already in place: one GSO buffer a player a tick (`UDP_SEGMENT`), `sendmmsg`
in batches of 32 a socket, 16 sockets, far records every 4th tick, a Morton
tree with whole-node runs, `memcpy` runs of records, a pinned fdbserver and tick
thread a core. At 6,000 players a player-tick is about 860 B: one datagram.

## The inventory

Estimated gain is on our share of the tick; legality is against the rules
(`docs/CORE.md` in the challenge) and AWS policy.

| # | Way | Where it cuts | Est. gain | Legal | Cost |
|--:|-----|---------------|-----------|-------|------|
| 1 | Shared per-cell STATE blocks: build each cell's records once a tick, each viewer copies the cells it sees | view walk + emit (~19%) | 3-5x on view work | yes | large |
| 2 | Write records straight into the datagram buffer (no `view.unrel` then `Packer` copy) | emit + send_tick | 1.3x on those | yes | medium |
| 3 | No heap allocation per reliable frame (`RelOut` `Buf` copies, `make_shared` broadcast chunks): one arena a tick | send_tick | 1.5x on it | yes | medium |
| 4 | Connected socket a player (`SO_REUSEPORT` + `connect`): the route and address are cached, no `msg_name` | kernel send (`ip_route_output` 3.8%, lookups) | 5-15% of send | yes | medium |
| 5 | Larger `sendmmsg` batches (32 → 256 or 1,024) | syscall entry | small | yes | small |
| 6 | `io_uring` sends (`IORING_OP_SENDMSG`, SQPOLL): sends leave the tick threads | tick wall time; CPU moves to a kernel thread | wall 1.5x, CPU same | yes | large |
| 7 | `SO_NO_CHECK` (no UDP checksum on IPv4) | `ip_make_skb` csum | small (ENA offloads) | yes | small |
| 8 | `was_within`: a per-viewer bitset or sorted span instead of the history lookup | 4.4% | 2-4x on it | yes | small |
| 9 | Emit in walk order (the tree is Morton order): no `sends_k` sort | sort ~1% | small | yes | small |
| 10 | AVX-512 distance tests in the leaf loops (c6in has AVX-512) | view walk | 1.5-2x on leaves | yes | medium |
| 11 | Far ring by temporal coherence: re-test only players near the 150 edge | view walk on due ticks | 2x on far work | yes | medium |
| 12 | `TickPool`: wait on a futex, not spin and `sched_yield` | ~3% | small | yes | small |
| 13 | Pipeline: send tick t while building t+1 | tick wall time | wall 1.3-1.6x | yes | medium |
| 14 | Fewer bytes a record where the format allows (fixed by the harness; far rows already every 4th tick) | copy, NIC | small | yes | small |
| 15 | `setup.sh` sysctls: busy poll, buffer caps (not `*_default`: on CI it reaches the bots) | kernel | small | yes (sysctl only) | small |
| 16 | qdisc `noqueue`, XPS/RPS by `tc` or sysfs | qdisc lock (`_raw_spin_unlock_irqrestore` 4.6%) | 5-10% of send | unclear: not sysctl | small |
| 17 | Kernel bypass (AF_XDP, DPDK) | all of send | large | **no** (rule) | - |
| 18 | Skip or merge ticks to a player | datagrams | large | **no** (20 Hz near records) | - |

## Order

Largest share and clearly legal first, one change a step, each judged by
`profile_hold.sh` before and after on the same CPU set:

1. **#1 shared per-cell blocks**, with #2 and #9 (the emit rewrite they share).
2. **#3** allocation-free reliable frames.
3. **#4** connected sockets, then #5.
4. **#8, #10, #11** in the view walk.
5. **#12, #13** threading.

5x needs #1 to deliver its 3-5x on view work and #2 to #4 to roughly halve our
send path; the rest are smaller. Ask before #16 (legality).
