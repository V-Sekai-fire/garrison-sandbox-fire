# The Godot web client: can build.sh afford it? (spike, 2026-12-12)

Stock Godot 4.8 (official release 4.8-stable, 2026-12-10), from the Nix
devshell like the rest of the toolchain (`flake.nix`; nixpkgs carries 4.7), not
the entities-godot fork, which cannot build from source in build.sh's 10
minutes and whose exports would be committed binaries. The flake's `godot` is
the official 63 MB Linux editor pinned by Godot's published SHA-512 (it links
only libc and libm, so setting its interpreter is enough; a wrapper adds
fontconfig). `godotWebTemplate` is a fixed-output derivation that reads the
9.3 MB single-threaded web template out of the 1.3 GB template bundle with HTTP
range requests (`rangezip.py`), so Nix checks the template's own SHA-256
(pinned from a bundle that matched the official SHA-512) and the bundle is
never downloaded. Both are in the v-sekai-fire Cachix cache. `export.sh`
exports `client/` from inside the devshell. `crates/bridge` serves `web/` with
no COOP/COEP headers, so the export is single-threaded.

Three checks, each measured:

1. **Inside build.sh's 10 minutes.** A clean `ubuntu:24.04` container
   (podman): the repo's `install.sh` as root, 23 s (Godot 4.8 and the template
   copied from Cachix, not built), then as a normal user, from
   `/opt/garrison/devshell.sh`, `export.sh` in 6 s: Godot
   4.8.stable.official, 0 error lines, the 9 files of the web build. On the
   Fedora desk a separate `--import` aborted (core dumped) once; the export
   still wrote every file, and the Ubuntu container ran clean.
2. **Runs as the bridge serves it.** `tide-bridge` (the harness's, unchanged)
   serving the export to headless Chromium: HTTP 200, no COOP/COEP headers,
   `crossOriginIsolated` false, `SharedArrayBuffer` undefined; Godot 4.8 starts
   ("single-threaded, no GDExtension support", WebGL 2.0, Compatibility) and
   draws (the frame's pixel deviation 0.117; a blank frame 0.002).
3. **Draws the crowd.** 1,250 moving figures (a `MultiMesh` of low-poly
   capsules, the crowd one player sees at 25,000 players): 60 fps minimum and
   median on the desk's GPU (the frame cap), 6 to 8 fps on software rendering
   (SwiftShader), the floor for a machine without a GPU.

Not measured: skinned VRM figures (the spike's figures are static capsules;
skinned meshes cost far more, so distant figures need instancing and coarse
LODs), the WebSocket transport through the bridge to the server, the download
time of the 32 MB `index.wasm` (the bridge serves it uncompressed), and a
browser other than Chromium.
