# Fly benchmark, 2026-12-12: stopped before it measured anything

The run of entry `0e8467f` on a 16-CPU, 31 GB Fly machine was interrupted just after the server bound its ports, so there
is no player count or tick time here. It records only the setup: `install.sh` took 39 s and `build.sh` 36 s, and
`tune-linux.sh` had some settings refused. One private network address is removed from the log.
