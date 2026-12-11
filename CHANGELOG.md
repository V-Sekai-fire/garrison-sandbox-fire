# Changelog: the validation frontier

Each round of frontier learning on the known unknowns of
[`docs/tech-inventory.md`](docs/tech-inventory.md): the rows whose Validated
column is blank. A level is one unknown with fixed attributes; success is
written here before the run; each level has a planted lane that must fail, so
a pass means the check can tell. A level with variance runs 8 seeds; regret is
`1[s >= 1] - s/8`.

## Round 1 (2026-12-11): levels written before the run

Order: the unknowns that can stop the plan first.

- [x] **L1 FDB on a clean box.** In a fresh `ubuntu:24.04` container,
  an install script as root downloads Apple's official
  `foundationdb-clients_8.0.1-1_amd64.deb` and
  `foundationdb-server_8.0.1-1_amd64.deb` from the GitHub release, installs
  them, and the database reports available. Success: `fdbcli --exec status`
  says the database is available within 120 s of the install ending, with no
  prompt. Planted lane: a release URL that does not exist must make the script
  fail. One run (no seed variance).
  Result: **pass**. `tools/validate/l1_clean_box.sh` on the desk with podman:
  the packages installed as root with no prompt, `fdbserver --version` said
  `FoundationDB 8.0 (v8.0.1)`, and the database was available at the first
  `status` after the install (0 s). The planted lane failed: curl exit 22, a
  404 on the missing release. The install took 27 s for both lanes together.
  Not measured: the official box (systemd starts the service there; the
  container starts `fdbmonitor`).
- [ ] **L2 FDB commit at 20 Hz.** One transaction a tick that sets one row a
  player (32-byte key, 64-byte value), committed every 50 ms for 400 ticks.
  Levels: 200, 1,000 and 5,000 players. Seeds 1 to 8 draw the keys and values.
  Success of a seed: commit latency p99 at most 25 ms (half the tick) and no
  commit over 50 ms. Planted lane: one transaction a row (each committed on its
  own) must fail at 1,000 players. Against the desk's FDB 7.4.10, one process,
  memory engine: not the official box, not 8.0.1.
- [x] **L3 FDB C ABI pairing.** A C program built against the installed
  `fdb_c.h` selects the library's own maximum API version, sets, reads back and
  clears a key. Success: the value read equals the value set. Planted lane:
  selecting an API version above the library's maximum must fail with an error
  code, not run. One run.
  Result: **pass**. `tools/validate/l3_abi.c` against the desk's FDB 7.4.10
  (API 740) and, in a clean `ubuntu:24.04` with L1's 8.0.1 install, against
  8.0.1 (API 800): the value read back equal both times. The planted lane
  failed both times with error 2203, "API version not supported" (API 800 on
  7.4.10, API 999 on 8.0.1). Spike 6010's UNIMPLEMENTED abort came from a header
  and library of different versions; a host that selects the library's own
  maximum does not hit it.
- [x] **L4 The bridge round trip.** Withdrawn before its run: the bridge is
  the challenge's harness, outside Garrison's zones of control (`web/` and the
  server, AGENTS.md). As written: `tide-bridge` in front of `tide-server`, a
  WebSocket client sends `HELLO` on `/ws`, a reply within 2 s for
  `HOTSPOT_SEED` 1 to 8; planted lane, the bridge pointed at a closed port.
- [x] **L5 Godot loads glTF 2.1.** Withdrawn before its run: the Godot client
  left the plan (6006), so nothing in the plan loads glTF in Godot. As written:
  Godot 4.8 (the desk's linux editor build, headless) loads a glTF whose
  `asset.version` is `"2.1"`, with `KHR_brep` in `extensionsUsed`; success,
  `GLTFDocument.append_from_file` returns `OK` with the one mesh; planted lane,
  `KHR_brep` in `extensionsRequired` must fail to load.
- [ ] **L6 Lottie frame time** (written before its run; renderer and driver
  set by 6006). N units on a 1280x720 canvas, each showing one of 8 animated
  Lottie files drawn by ThorVG's webcanvas through the frame cache; a vsrel
  relation, run in the page as WebAssembly, picks each unit's animation and
  frame from its state and the tick. Levels: N = 100, 500 and 1,000. Seeds 1
  to 8 place the units and pick their states. Success of a seed: over 600
  frames in headless Chromium, frame time p99 at most 16.7 ms. Planted lane:
  one live ThorVG animation a unit (no cache) must miss the budget at N = 500.

Winner rule: not used this round (no competing players); each level passes or
fails on its own.
