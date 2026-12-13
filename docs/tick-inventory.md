# The player tick: an inventory of ways to make it cheaper

Goal: Garrison's (GA's) player tick 5x more efficient, measured as server CPU
per STATE record delivered (per player-tick flatters a sparse world; see the
fixed point). Baseline: CI's ramp on main at 8,000 players costs 18.4 ms sim and
28.7 ms fanout per tick on 2 threads (about 5.9 µs a player-tick); the desk's
BPF profile at 5,048 players, 236 ns a record.

## The fixed point

**5x a record delivered is inside what a leader has shown; 5x a player-tick
is not, and is the wrong unit.** Iterating the path below to its fixed point
gives about 2.5x of GA's CPU on the box (4.1 µs a player-tick). The rest of
the 5x is HC's structure, not more waste removed: records in spatial order,
one pass, spans copied into the packet (#1, #2).

| A record delivered | GA | HC | Gap |
| --- | --: | --: | --: |
| AOI walk and emit | 85 ns | 2.2 ns | 39x |
| All of the tick | 236 ns | 14.4 ns | 16x |

A player-tick carries about 50 STATE records for GA at 5,048 players and
about 444 for HC at 21,500, so per player-tick GA looks only 1.9x behind
(11.9 µs against 6.38). GA's 236 ns is the desk's, loopback included: an
upper bound until #23.

**How it was iterated.** Apply the path, re-rank GA's buckets, pull in what
the rule picks next (a leader's technique first; an off-path row comes back
when a profile shows its bucket on top), until nothing more is picked. Shares
are of GA's CPU on the desk (100% = 3,708 samples), each row shrinking only
its own bucket:

| Round | Applied | GA's CPU | Gain | Top buckets after |
| --: | --- | --: | --: | --- |
| 0 | today | 100% | 1.00x | kernel send 25%, AOI walk 24%, spin 13%, emit 12% |
| 1 | steps 2-5: #12 (spin 13.4 to 3), #1 with #8 and #10 (AOI walk 23.7 to 7), #2 (emit 12.2 to 6), #3 (send_tick 9.7 to 5), #5 (kernel send 24.6 to 24); #13 moves the send off the tick's wall time, no CPU | 61.3% | 1.63x (1.5-1.9) | kernel send 39%, AOI walk 11%, receive 11%, FDB 11% |
| 2 | kernel send on top, no leader cuts it: off-path #4 connected sockets, #7 no checksum | 58.3% | 1.72x | kernel send 36%, AOI walk 12%, receive 11%, FDB 11% |
| 3 | receive paced on its own threads (DB, GT; HC measured a reader thread slower, so judge it), FDB writing only changed rows | 53.2% | 1.88x | kernel send 39%, AOI walk 13%, emit 11%, send_tick 9% |
| 4 | step 6: #24-#27, and the AVX2 build (#10) | 47.1% | 2.12x | kernel send 45% |
| 5 | nothing: the kernel send, at one datagram a player a tick (`TICK_END`, every player every tick: `docs/CORE.md`), is on top and no row cuts it | 47.1% | 2.12x | unchanged |

**On the box.** The desk's floor is mostly loopback: the bots' receive runs
inside GA's `sendmmsg`, 2.93 µs a datagram. HC's figures (1.78 M datagrams a
second, `sendmmsg` 93-110 CPU-ms a tick) give 1.04-1.24 µs on the c6in. With
that, GA today is about 10.1 µs a player-tick (kernel send 11%, not 25%), and
rounds 1-4 reach about 4.1 µs: 2.5x on the box's terms. The floor is the
kernel send (0.97 µs), emit (0.61), receive (0.54) and the AOI walk (0.51).

**Capacity.** With records growing in proportion to players, 22,000 players
cost about 7.8 µs a player-tick, 3.45 CPUs: inside GA's 4 colocated tick
threads, with the wire (#19) binding first (HC: 16.67 Gbit/s, 1.78 M
datagrams a second at 21,500 players).

**Not measured yet:** GA's records a player-tick (inferred from about 860 B at
6,000), records growing in proportion to players, and how much of GA's 85 ns
is per viewer, not per record. Step 1 (#23, a profile over the wire with a
records counter) settles all three and re-runs this iteration on measured
shares.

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

How the leaders do each of these is in [the leaders](tick-leaders.md): Hell
Casino (HC), DOORBUSTER (DB) and Ghost Town (GT); Garrison is GA.

## The critical path, in order

One list: each row a to-do, in the order it is done. A leader's technique goes
first (the owner's rule: if a leader has done it, it gets more priority), then
the largest share; one step at a time, each judged by `profile_hold.sh` before
and after on the same CPU set. Estimated gain is on GA's share of the tick.
Step 7 needs the owner's approval (a c6in). Everything else is in
[the off-path inventory](tick-inventory-off-path.md).

| Step | Done | # | Way | Where it cuts | Est. gain | Legal | Cost |
| --: | --- | --: | ----- | --------------- | ----------- | ------- | ------ |
| 1 | [ ] | 23 | Profile over a wire, not loopback: the bots in a network namespace on a USB NIC (RTL8156, 2.5 Gbit/s), the server on `enp6s0` (igc, 2.5 Gbit/s), through the router. Takes the bots' receive out of GA's `sendmmsg`; no NIC here or (as far as is known) on ENA offloads UDP segmentation. Up to about 15,000 players a NIC | measurement | rebases the fixed point | yes | small |
| 2 | [ ] | 12 | `TickPool`: block (condvar or spin-then-park), not spin and `sched_yield` (all three leaders) | pool 13.4% of GA's | 4x on it | yes | small |
| 3 | [ ] | 2 | Write records straight into the datagram buffer (no `view.unrel` then `Packer` copy) | emit + send_tick | 1.3x on those | yes | medium |
| 3 | [ ] | 3 | No heap allocation per reliable frame (`RelOut` `Buf` copies, `make_shared` broadcast chunks): one arena a tick | send_tick | 1.5x on it | yes | medium |
| 4 | [ ] | 1 | ~~Shared per-cell STATE blocks~~ (Hell Casino measured tile grouping slower: 36-38 ms against 34.25). Instead, **direct row gather** (all three leaders): per-cell occupied bounds, 32-wide SIMD circle masks at edge cells, enter/leave from bit diffs of the mask now against 4 ticks ago, spans copied into the packet | AOI walk + emit (35.9% of GA's) | 3-4x on view work (HC: 44.38 → 19.29 ms) | yes | large |
| 4 | [ ] | 8 | `was_within`: a per-viewer bitset or sorted span instead of the history lookup | 4.4% | 2-4x on it | yes | small |
| 4 | build flags (#84) | 10 | SIMD distance masks at edge cells: AVX2, 32 wide, as HC does (DB uses AVX-512 for the same width). `build.sh` chooses the instructions at compile time as FoundationDB does (PR #84: `USE_AVX` on, `USE_AVX512F` off); the desk (Zen 2) has AVX2 and no AVX-512, the c6in both | view walk | 1.5-2x on leaves | yes | medium |
| 5 | [ ] | 13 | Sender threads: workers pack into recycled per-port blocks, sender threads `sendmmsg` them while packing goes on (HC, DB) | tick wall time; the kernel send leaves the critical path | wall 1.3-1.6x | yes | medium |
| 5 | [ ] | 5 | Larger `sendmmsg` batches (32 → 64 HC, 128 DB), `UDP_SEGMENT` set once on the socket (DB) | syscall entry | small (HC: calls halved, CPU under 1%) | yes | small |
| 6 | [ ] | 24 | Near ticks stateless: the 3 near-only ticks of 4 test distance, no history (all three leaders) | AOI walk on near ticks | 1.5x on those | yes | small |
| 6 | [ ] | 25 | Skip a survey whose cells did not change (DB) | AOI walk | small | yes | small |
| 6 | [ ] | 26 | Reliable fast path: nothing pending, no reliable work (DB, GT; DB: about 90% of ticks) | send_tick | 1.5x on it | yes | small |
| 6 | [ ] | 27 | A smaller hot record: only what the tick reads, in one cache line (HC: 2,376 to 192 B) | AOI walk, emit | about 5% | yes | medium |
| 7 | [ ] | 19 | Watch the ENA PPS allowance (`ethtool -S`: `pps_allowance_exceeded`): AWS shapes, then drops, packets above an instance's PPS limit (web). At one datagram a player-tick, 22,000 players is 440,000 packets a second; if that is over the allowance, packet count is the ceiling, not CPU | measurement | decides 1 vs 4 | yes | small |
