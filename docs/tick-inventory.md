# The player tick: an inventory of ways to make it cheaper

Goal: Garrison's (GA's) player tick 5x more efficient, measured as server CPU
per player per tick. Baseline: CI's ramp on main at 8,000 players costs 18.4 ms
sim and 28.7 ms fanout per tick on 2 threads (about 5.9 µs a player-tick).

## Where the CPU goes (BPF, 2026-12-13)

`tools/ci/profile_hold.sh`, main b3caa34, seed 42, 5,048 players held. The
server used 1.81 CPUs (5,557 samples at 199 Hz over 15 s). Each sample is put
in one bucket, its innermost owner (exclusive), so the shares add up. 33.3% of
all samples were the bots' loopback receive and the desk's netfilter, not GA's:
left out below.

| Share of all | Share of GA's | Where |
| -------------: | --------------: | ------- |
| 16.4% | 24.6% | kernel send path to the device (`udp_sendmsg`, `ip_make_skb`, route, qdisc) |
| 15.8% | 23.7% | `World::build_view_node`, `was_within` (the AOI walk) |
| 9.0% | 13.4% | `TickPool` spinning and `sched_yield` (threads waiting, burning CPU) |
| 8.2% | 12.2% | `World::emit_view` (frames from the sends) |
| 6.5% | 9.7% | `Udp::send_tick` (reliable queue, packing) |
| 4.4% | 6.6% | receive and poll (`poll_until`, `recvmmsg`, datagram handling) |
| 4.3% | 6.5% | FDB (`commit_start`, `run_block`, network thread) |
| 1.5% | 2.3% | encode, radix sort, grid, tree |
| 0.6% | 0.9% | other |

Caveat: the box was meant to get 4 cores, 8 threads (CPUs 0-3, 8-11), but
`podman exec` did not pass the wrapper's affinity on, so `run.sh` saw all 16
CPUs: 8 tick threads on CPUs 0-7 (one a core) and 8 fdbservers on their
siblings 8-15. The bots (`taskset 4-7,12-15`) shared cores 4-7 with tick
threads. The shares hold; the absolute CPUs are not a c6in's.

Each CPU across the 50 ms tick (`tools/ci/spark.py`, 300 ticks): the tick
threads work from about 3 ms to 30 ms after the tick starts, then idle.

<!-- markdownlint-disable MD013 -->
```text
t01-online5048  (300 ticks; one cell = 1 ms of the 50 ms tick, from tick start)
 cpu core  0         10        20        30        40          busy  idle  peak   (ms since tick start; · idle, ▁ to █ busy; each CPU 0 to 100%)
   0    0  ▂▁·▁▁▁▁▃▄▅▅▆▅▆▆▇▇▇▇▆▆▅▄▃▂▂▁▁▁▁▁···················   27%   73%   86%  server
   1    1  ▂▁·▁▂▁▁▃▄▅▆▆▆▆▇▇▇▇▇▆▅▅▃▃▂▂▁▁▁▁····················   27%   73%   86%  server
   2    2  ▂▁·▁▂▁▂▃▄▅▅▆▆▆▇▇▇▇▇▇▆▅▄▃▂▂▂▁▁▁▁···················   28%   72%   88%  server
   3    3  ▂▁··▂▁▁▃▄▅▅▆▆▆▆▇▆▇▆▆▅▄▃▂▂▁▁▁▁▁····················   26%   74%   83%  server
   4    4  ▂▁·▁▂▁▂▃▄▅▅▅▆▆▅▆▆▆▆▅▅▄▃▃▂▂▁▁▁▁····················   26%   74%   72%  server
   5    5  ▂▁▁▁▂▁▂▄▄▅▅▆▆▆▆▆▆▆▆▆▅▄▃▃▂▂▂▁▁▁▁···················   28%   72%   78%  server
   6    6  ▂▂▁▁▂▁▂▃▄▅▅▆▆▆▆▆▆▆▅▅▅▄▃▃▂▁▁▁▁·▁···················   26%   74%   76%  server
   7    7  ▂▁·▁▂▁▂▃▄▅▅▅▅▅▅▅▅▆▅▅▅▄▃▂▂▁▁▁▁·····················   24%   76%   69%  server
   8    0  ▁▁▁▁▁▁▁▁▁▁·▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁   10%   90%   18%  bots/other
   9    1  ▂▂▂▁▂▂▁▂▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁·▁▁▁▁▁▁▁·▁▁▁·▁··▁··▁   11%   89%   26%  bots/other
  10    2  ▁▂▂▁▂▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁·▁▁▁▁▁▁▁▁▁▁▁   12%   88%   29%  bots/other
  11    3  ▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁·······▁▁▁···    9%   91%   18%  bots/other
  12    4  ▁▂▃▁▁▂▂▂▁▂▂▃▅▅▆▆▇▆▇▇▆▆▅▅▄▃▃▂▂▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁   32%   68%   84%  bots/other
  13    5  ▁▂▄▂▂▃▂▂▂▂▂▃▅▅▆▇▇▇▆▇▇▆▆▅▄▄▃▂▂▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁▁   34%   66%   85%  bots/other
  14    6  ▁▂▃▁▁▂▁▂▁▂▂▃▄▅▆▆▇▇▇▆▆▆▅▅▄▃▃▂▂▂▁▁▁▁▁▁▁▁·▁····▁▁▁▁·▁   30%   70%   84%  bots/other
  15    7  ▁▂▂▁▁▂▁▂▁▂▂▃▄▅▆▆▇▇▇▇▇▆▆▅▅▄▃▃▂▂▁▁▁▁▁▁▁▁·▁▁▁▁▁▁▁▁▁·▁   32%   68%   87%  bots/other
```
<!-- markdownlint-enable MD013 -->

Not Garrison's: everything after its datagram leaves the device. On the desk and
CI, loopback runs the bots' receive path inside GA's `sendmmsg`; on the official
box the bots are other machines. The gate counts only GA's frames and its kernel
send path, so no gain can come from the harness's side.

Already in place: one GSO buffer a player a tick (`UDP_SEGMENT`), `sendmmsg`
in batches of 32 a socket, 16 sockets, far records every 4th tick, a Morton
tree with whole-node runs, `memcpy` runs of records, a pinned fdbserver and tick
thread a core. At 6,000 players a player-tick is about 860 B: one datagram.

## The leaders (read 2026-12-13, read-only)

Hell Casino (HC, 22,000; Nelua + C, with a measured research log), DOORBUSTER
(DB, 20,000; Rust) and Ghost Town (GT, 18,000; Valk). HC measured 6.38 µs a
delivered player-tick at 20,000 players, kernel send included; Garrison (GA)
spends about 11.9 µs of its own CPU a player-tick at 5,048 (where a player sees
fewer others). HC's ceiling is the wire: 16.67 Gbit/s and 1.78 M datagrams a
second at 21,500, with ENA allowance exceedances; its `sendmmsg` costs 93-110
CPU-ms a tick whatever the build. So reaching the leaders is a CPU win of 2x or
more, and past them the wire binds, not CPU.

| Technique | HC | DB | GT | GA |
| --- | --- | --- | --- | --- |
| Records encoded once a tick, in spatial order, spans copied into the packet | yes | yes | yes | yes (Morton `srec_`), but through `view.unrel` then `Packer` (#2) |
| Per-cell occupied bounds: whole cells in or out without per-player tests | yes | yes | interior row spans | Morton node boxes |
| SIMD circle masks at edge cells | SSE/AVX2, 32 wide | AVX-512, 32 wide | no | no (#10) |
| Enter/leave from bit diffs, now against 4 ticks ago | yes | 4-tick bounds | stamps on full ticks | history lookups, `was_within` (#8) |
| Far ring staggered per viewer, near ticks stateless | yes | yes | yes | staggered; near ticks keep state |
| Threads block, no spin | condvar | 200 spins, then park | barrier | spin and `sched_yield` (#12) |
| Separate sender threads, recycled per-port blocks | yes (`DEPTH` 4) | yes (12 blocks) | no | no (#13) |
| Packing straight into the send buffer, no allocation | yes (arena) | yes (`TxBlock`) | yes | no (#2, #3) |
| `sendmmsg` batch | 64 | 128 | 64 | 32 (#5) |
| `UDP_SEGMENT` once on the socket | no | yes | no | cmsg a message |
| Non-final segments padded to one stride | yes | yes | yes | yes (`DGRAM_MAX`) |
| Receive: batched, paced | main thread, 64 | 2 threads, 512, sleep 2 ms | 2 threads, 512, sleep 4 ms | `poll_until` on the tick thread |
| Pinning | no (by choice) | off | no | fdbserver and tick thread a core |
| Connected sockets, io_uring, zerocopy | no | no | no | no |
| Rejected by measurement | tiles 36-38 ms, neighbourhood reuse 34.44 ms, reader thread slower, `-O3 -flto` worse | - | - | - |

## The inventory: the critical path

Each row is a leader's technique (the owner's rule: if a leader has done it,
it gets more priority) or the measurement that decides the ceiling. Estimated
gain is on GA's share of the tick. Everything else is in
[the off-path inventory](tick-inventory-off-path.md).

| # | Way | Where it cuts | Est. gain | Legal | Cost |
| --: | ----- | --------------- | ----------- | ------- | ------ |
| 1 | ~~Shared per-cell STATE blocks~~ (Hell Casino measured tile grouping slower: 36-38 ms against 34.25). Instead, **direct row gather** (all three leaders): per-cell occupied bounds, 32-wide SIMD circle masks at edge cells, enter/leave from bit diffs of the mask now against 4 ticks ago, spans copied into the packet | AOI walk + emit (35.9% of GA's) | 3-4x on view work (HC: 44.38 → 19.29 ms) | yes | large |
| 2 | Write records straight into the datagram buffer (no `view.unrel` then `Packer` copy) | emit + send_tick | 1.3x on those | yes | medium |
| 3 | No heap allocation per reliable frame (`RelOut` `Buf` copies, `make_shared` broadcast chunks): one arena a tick | send_tick | 1.5x on it | yes | medium |
| 5 | Larger `sendmmsg` batches (32 → 64 HC, 128 DB), `UDP_SEGMENT` set once on the socket (DB) | syscall entry | small (HC: calls halved, CPU under 1%) | yes | small |
| 8 | `was_within`: a per-viewer bitset or sorted span instead of the history lookup | 4.4% | 2-4x on it | yes | small |
| 10 | AVX-512 distance tests in the leaf loops (c6in has AVX-512) | view walk | 1.5-2x on leaves | yes | medium |
| 12 | `TickPool`: block (condvar or spin-then-park), not spin and `sched_yield` (all three leaders) | pool 13.4% of GA's | 4x on it | yes | small |
| 13 | Sender threads: workers pack into recycled per-port blocks, sender threads `sendmmsg` them while packing goes on (HC, DB) | tick wall time; the kernel send leaves the critical path | wall 1.3-1.6x | yes | medium |
| 19 | Watch the ENA PPS allowance (`ethtool -S`: `pps_allowance_exceeded`): AWS shapes, then drops, packets above an instance's PPS limit (web). At one datagram a player-tick, 22,000 players is 440,000 packets a second; if that is over the allowance, packet count is the ceiling, not CPU | measurement | decides 1 vs 4 | yes | small |

## Estimates for what is open

On GA's CPU (100% = the 3,708 samples that are GA's), each open row applied in
order; a row only shrinks its own bucket. Mid estimates, low to high in
brackets:

| # | Way | Bucket (now) | After | Saves |
| --: | ----- | -------------- | ------: | ------: |
| 12 | futex wait, no spin | pool 13.4% | 3% | 10.4 (8-12) |
| 1 | direct row gather (leaders) | AOI walk 23.7% | 7% | 16.7 (12-18) |
| 2 | write into the datagram | emit 12.2% | 6% | 6.2 (4-8) |
| 3 | no allocation per reliable frame | send_tick 9.7% | 5% | 4.7 (3-6) |
| 8, 10 | bit-diff enter/leave, SIMD edge masks (with #1) | AOI walk after #1 | - | 1-3 |
| 19 | PPS allowance | measurement | - | decides the ceiling |
| 5 | batches of 64-128, `UDP_SEGMENT` on the socket | kernel send 24.6% | 24% | 0.5 (0-1) |
| 13 | sender threads | wall time | - | 0 CPU; the kernel send leaves the critical path |
| | **the critical path** | 100% | **about 61%** | **1.6x (1.5-1.9x)** |

What this says: the critical path gives about 1.6x of CPU, not 5x. The floor is
what no row touches: GA's kernel send (about 24%), receive (6.6%), FDB (6.5%),
grid (2.3%), about 39% together. Even with the AOI walk, emit, packing and
spinning at zero, GA's CPU per player-tick falls at most 2.5x. 5x needs a new
idea for the kernel send and receive (one datagram a player a tick is the rules'
minimum), or counting wall time instead of CPU, where #13 moves the kernel send
off the tick's critical path.

## Fixed point

Iterate: apply the path, re-rank GA's buckets, pull in what the rule picks next
(a leader's technique first; an off-path row comes back when a profile shows
its bucket on top), until nothing more is picked. Shares are of today's CPU:

| Round | Applied | GA's CPU | Gain | Top buckets after |
| --: | --- | --: | --: | --- |
| 0 | today | 100% | 1.00x | kernel send 25%, AOI walk 24%, spin 13%, emit 12% |
| 1 | the path: #12, #1 with #8 and #10, #2, #3, #5 | 61.3% | 1.63x | kernel send 39%, AOI walk 11%, receive 11%, FDB 11% |
| 2 | kernel send on top, no leader cuts it: off-path #4 connected sockets, #7 no checksum | 58.3% | 1.72x | kernel send 36%, AOI walk 12%, receive 11%, FDB 11% |
| 3 | receive paced on its own threads (DB, GT; HC measured a reader thread slower, so judge it), FDB writing only changed rows (plan level 6) | 53.2% | 1.88x | kernel send 39%, AOI walk 13%, emit 11%, send_tick 9% |
| 4 | nothing: the top bucket is the kernel send, at one datagram a player a tick (the rules' minimum), and no row cuts it further | 53.2% | 1.88x | unchanged |

The path is at a fixed point after round 3: **about 1.9x of GA's CPU (1.6-2.2x),
and 5x is not reachable on CPU.** What is left is the floor every leader also
pays: HC's `sendmmsg` costs 93-110 CPU-ms a tick whatever the build, and the
AOI walk at round 3 is at HC's measured level.

On the tick's wall time the fixed point is further: #13 moves the kernel send
(21% of today's CPU at round 3) to sender threads off the tick's critical path,
leaving about 32% of today's work on it: **about 3x**. Past that, the wire
binds (HC: 16.67 Gbit/s, 1.78 M datagrams a second at 21,500 players), which
row #19 measures.

So the path changes when either: a profile after round 1 ranks the buckets
differently from this model (then re-run the iteration on the measured
shares), or a new idea cuts the kernel send per datagram.

## Order

A leader's technique goes first (the owner's rule: if a leader has done it,
it gets more priority), largest share first, one change a step, each judged
by `profile_hold.sh` before and after on the same CPU set:

1. **#12** block, not spin (all three leaders): 13.4% of GA's, small change.
2. **#2 and #3** pack straight into a recycled send block, no allocation (all
   three): emit and packing, 21.9% of GA's.
3. **#1** direct row gather with occupied bounds, bit-diff enter/leave and
   SIMD edge masks (HC, DB): the AOI walk, 23.7% of GA's.
4. **#13** sender threads (HC, DB), with **#5** batches of 64-128 and
   `UDP_SEGMENT` on the socket (DB).
5. **#19** on a c6in (needs the owner's approval): whether the ceiling is
   packets or CPU.

Leaders' work alone (#12, #2, #3, #1, #13, #5) is about 1.6x of GA's CPU and
moves the kernel send off the tick's critical path; the 5x needs the wall time
of the tick, not only its CPU.
