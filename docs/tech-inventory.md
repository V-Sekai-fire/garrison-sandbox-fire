# Technology inventory

Every piece of technology Garrison plans to use, where the plan for it is
written, and its state on 2026-12-11. The sources are `docs/DESIGN.md`,
RFD66606-6001 to 6006, `docs/todo.md`, the spikes in `docs/spike/` and the
open spike 6010 (PR #2).

Settled on 2026-12-11 (6002): the source is vsrel ground facts; hard parts
come from solidcraft, soft parts are cages refined by OpenSubdiv; one glTF 2.1
file is the archive and the shipped asset, with `KHR_brep` for exact solids;
no OpenUSD.

State:

- **In the tree**: built by `build.sh` and run by `run.sh` today.
- **Spike**: code or a document under `docs/spike/`. `build.sh` does not build
  it.
- **Planned**: written in an RFD only. No code.
- **Dropped**: removed from the plan; the row says which RFD removed it.

Measured: the entry as it is today, Tidepool's server unchanged, passes
`tide-bot --mode check --terrain terrain.txt` 25 of 25 (200 players, 120 s,
`HOTSPOT_SEED=42`, a desk, not the official box). Not measured: anything in
this inventory that is not "In the tree".

## Challenge platform (fixed by the rules)

| Technology | Role | Source | State |
| --- | --- | --- | --- |
| AWS c6in.2xlarge (x86_64) | The official box: ramp and 5-minute hold give the player count | challenge README | Not run yet |
| Ubuntu 24.04 | Clean box: `install.sh` as root once, `build.sh` (10 min) as a user | challenge README, AGENTS.md | In the tree |
| UDP, ports `PORT..PORT+15` | The frozen-core wire; extensions `0xA0`-`0xFF` | challenge `docs/CORE.md` | In the tree |
| `tide-bot --mode check` | Conformance gate (25 core checks) | AGENTS.md | In the tree |
| GitHub Actions `ci.yml` | "Submission conformance check", pull requests only | AGENTS.md | In the tree |

## Server (Tidepool fork)

| Technology | Role | Source | State |
| --- | --- | --- | --- |
| Rust workspace `crates/` (`tide`, `tide-server`, `tide-bridge`, `tide-bot`) | The server, the browser bridge and the bots | README.md | In the tree |
| tokio, mio, rayon | Async runtime, UDP polling, parallel tick work | `crates/*/Cargo.toml` | In the tree |
| axum (ws) + tower-http | The bridge: WebSocket `/ws` to UDP, static files | `crates/*/Cargo.toml` | In the tree |
| serde, serde_json | Data files and messages | `crates/*/Cargo.toml` | In the tree |
| systemd unit, `tune-linux.sh`, `ops/bench` | Deployment and kernel tuning on the box | `ops/` | In the tree |
| Six primitives: MOVE, USE, LAYER (frozen); SCULPT, COMMAND, TRAIN (`0xA0`+) | The game's whole instruction set | DESIGN.md, 6001, 6003 | Planned |
| Remnant AI (server-side, same six primitives) | The rival Countess on the seeded jump route | 6001, 6003, 6004 | Planned |
| Deterministic role, ability and POI seeds | Same result from `(player_id, fortress_id, seed)` and `(zone, seed)` | 6001, 6003 | Planned |

## Storage and simulation (FoundationDB path)

| Technology | Role | Source | State |
| --- | --- | --- | --- |
| FoundationDB 8.0.1, stock (`apple/foundationdb`) | Authoritative rows, one strict-serializable transaction a tick at 20 Hz | 6003, 6005 | Spike (6008 flake builds it from source) |
| FDB C ABI (`fdb_c.h`, `libfdb_c`) | The host's only link to FDB | 6005, 6010 | Spike (6010 is a document) |
| fdbserver simulation | Deterministic local testing | 6005 | Planned |
| Rows: home, port, player, unit, terrain, remnant, POI | The world state, keyed `(zone, kind, ...)` | 6003 | Planned |
| hidama-netphysd (`netphysd`, `libnetphys`) | The referee host: FlowRV guest + FDB + UDP/WebTransport | 6005, spike 6008 | Spike (copy) |
| hidama-flowrv | Deterministic RV64GC interpreter for guests; `IIoDriver` seam | 6005, 6010, spike 6008 | Spike (subrepo) |
| hidama-island | Netphys layer (key inventory) | spike 6008 | Spike (subrepo) |
| hidama-logic-store | NetphysTxn concept, tuple codec, `Sha256.h` | spike 6008 | Spike (subrepo) |
| hidama-logic-language (vsrel/vsirel, KanrenSlang) | Relational logic guest: the codec library (6002); a resident vsirel host over FDB | 6002, 6005, spike 6010 | Spike (subrepo; host not written) |
| MuJoCo resident guest (`mjc_world_guest.elf`) | The physics guest `netphysd` already serves | spike 6010 | Spike (in netphysd) |
| asmjit (on by default, x86_64) | Native digest gate: bit-identical to the compiled build and not slower | 6005 | Planned |
| sealNetphysd check | `netphysd` closure has no fdbserver internals | 6005 | Planned |

## Network transport

| Technology | Role | Source | State |
| --- | --- | --- | --- |
| WebSocket bridge (`/ws` to UDP) | The browser path the challenge uses | 6006 | In the tree (Tidepool) |
| WebTransport (HTTP/3, QUIC datagrams) | The spike client's transport | spike 6008 `net/transport.mjs` | Spike |
| hidama-wt (picoquic, picotls) | WebTransport server side | spike 6008 | Spike (subrepo) |
| fz_quic | QUIC in the netphys sidecar | 6005 | Planned |

## Asset codec

| Technology | Role | Source | State |
| --- | --- | --- | --- |
| vsrel ground facts | The source a player edits (character, prop), stored as `edb` rows | 6002 | Planned |
| vsrel codec library | Fixed rules: check the facts, derive the rest, answer the part list | 6002 | Planned |
| solidcraft (`interactor-solidcraft-guest`, RV64GC) | Hard parts: exact solids and their triangles | 6002, 6005 | Planned (guest exposes 4 kinds) |
| OpenUSD (usd.elf, `interactor-usd-guest`) | Was the subdivision stage, then the archive | 6002, 6005 | Dropped (6002: glTF 2.1 is the archive) |
| glTF 2.1 (Khronos draft, not ratified) | Archive and shipped asset: one node a part, triangles for each | 6002 | Planned |
| `KHR_brep` (proposal, KhronosGroup/glTF#2763) | Exact solids of hard parts beside their triangles | 6002 | Planned |
| OpenSubdiv v3.8.0 (CPU `Far`, `Bfr`) | Refines soft-part Catmull-Clark cages at bake time; interpolates skin weights | 6002, 6005 | Planned |
| Lottie | Vector materials and the ability sigil badge | 6001, 6002 | Planned (spike favicon renders Lottie) |
| basis_universal (KTX2) | Every raster texture | 6002 | Planned (spike uses basis) |
| sha256 content ids | Source (canonical facts), library, dist, lottie and bake ids stored in FDB | 6002 | Planned |
| int64 micrometre positions | Global range in the codec and client | 6002, 6006 | Planned |

## Client

| Technology | Role | Source | State |
| --- | --- | --- | --- |
| Plain JS canvas client (`web/`) | Tidepool's browser client | `web/` | In the tree |
| Godot 4.8 web template, precision=double, WebGL2, no threads | The planned client | 6005, 6006 | Planned |
| Godot desktop | WASD and mouse play | 6006 | Planned |
| WebXR (`immersive-vr`, `local-floor`), Steam Frame | Headset play | 6006 | Planned (spike has an XR stand-in) |
| Existing Godot animation math | Client-side bank, climb and glide for flight | 6003, 6004 | Planned (`todo.md`: restore flight sim) |
| Emscripten pthreads WebAssembly (`cube-engine.wasm`) | The spike client's engine | spike 6008 | Spike (committed binary; a known violation) |
| WebMCP (`navigator.modelContext`) | Tools an agent calls in the page | spike 6008 `net/webmcp.mjs` | Spike |

## Contracts, build and docs

| Technology | Role | Source | State |
| --- | --- | --- | --- |
| AsyncAPI 3.1 | The wire contract | spike 6007, `todo.md` | Spike (only `package.json` with js-yaml) |
| Nix flakes, FlakeHub, nixpkgs | Hermetic builds of the FDB path | 6005, spike 6008 | Spike |
| devenv | Development shell | spike 6008 | Spike |
| CMake, Ninja | Builds `netphysd` and the tools | spike 6008 | Spike |
| git subrepo | Vendors the hidama trees and this entry | AGENTS.md | In use |
| prek, markdownlint-cli2 | Markdown gate on this repository | `prek.toml` | In use |
| RFD serials under PEN 66606 (`urn:oid:1.3.6.1.4.1.66606.1.6`) | Document numbers 6NNN | `docs/rfd/SERIALS.md` | In use |

## Conflicts to settle

1. Godot version: 6005 pins 4.8.3-stable, and 6006 says 4.8-rc3.
1. Transport: 6006 keeps the challenge's WebSocket bridge, and spike 6008
   uses WebTransport. The bots speak UDP either way.
1. FDB version: 6005 and the 6008 flake use 8.0.1. Spike 6010 measured
   7.4.10 (system) and 7.3.82 (fork) on this desk, not 8.0.1.
1. FDB on the box: `build.sh` has 10 minutes and the box starts clean. A
   source build of FDB 8.0.1 does not fit; `install.sh` must install a
   prebuilt FDB, and the rules allow no prebuilt binaries in the folder.
   Not checked against the rules yet.
1. Per-tick FDB commit at 20 Hz on the player path: no measurement of commit
   latency against the 50 ms tick exists.
1. Godot double-precision web template: not checked that a stock template
   exists; it may need a custom export template build.
1. glTF 2.1 is a draft and `KHR_brep` a proposal; both can change before the
   2026-12-26 deadline. Not checked that Godot 4.8 loads a glTF 2.1 file.
