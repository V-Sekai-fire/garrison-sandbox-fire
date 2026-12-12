# Manual benchmark runs on Fly.io

The leaderboard scores how many bots an entry holds on the official box, not
the 200-player check, so capacity needs runs at the official size.

```sh
tools/fly/bench.sh <ref> ramp [start step max]   # default 1000 1000 25000
tools/fly/bench.sh <ref> hold <count> [secs]     # default 300 s
```

Needs `flyctl` signed in (`fly auth login`). Each run starts one
`performance-16x` machine (16 dedicated vCPU, 32 GB) in app `garrison-bench`,
region `iad` (`REGION=` to change). The entry is built on a clean Ubuntu 24.04
box the way CI builds it, then runs pinned to CPUs 0-7, the official box's 8
vCPU; its memory is sampled and reported against the official 16 GB. The
official `tide-bot` from `arjaythedev/mmo-server-challenge` runs on CPUs 8-15,
and `ops/tune-linux.sh` tunes the machine as on the official box.

The machine removes itself when the run ends, and `bench.sh` destroys it on any
exit and prints how many machines the app still has (0 expected). The log is
kept in `out/fly-<name>.log`.

## Cost

Fly bills machines by the second while they run. A performance vCPU costs
about $0.046 an hour with 2 GB RAM included, so the machine costs about $0.73
an hour in `iad`. Setup (clean box, `install.sh`, `build.sh`, the bot) takes
about 10-15 minutes; a ramp adds a minute per 1,000 bots and a hold its
seconds. A ramp to 25,000 is about 40 minutes, about $0.50; the official
attempt (ramp, then a 5-minute hold) is about $0.60.

## How it differs from the official run

- Bots reach the entry over loopback on the same machine, not over a NIC.
  Fly's private network is IPv6 only and caps an IPv4 tunnel at an MTU of
  1300, below the challenge's 1,400-byte datagrams, so two machines would
  fragment every full datagram.
- The 16 GB limit is reported, not enforced: the Fly guest has no cgroup
  controllers, so CPUs are pinned with `taskset` and memory is sampled.
- Fly's CPUs are not the c6in.2xlarge's, so compare runs with each other.
