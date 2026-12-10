# 6010: vsirel resident host over FDB C ABI

A resident vsirel host: the same `vkr_runtime.cpp` kernel loop, but the
tick ecall (`VKR_TICK = 1000`, a7) is served by a real FoundationDB transaction
instead of the native simulated `tick_call`. This turns the 6008 FDB demo's
`netphysd_main`/`resident_proof` pattern into a self-hosting runtime: the
`vsirel` guest can do real FDB reads/writes per tick, deterministically.

## The working seam to evolve from

`netphysd-wt-release/src/netphysd_main.cpp` already runs a **resident MuJoCo
guest on FlowRV** behind `libnetphys` and serves it per-tick over FDB. The
per-tick host is the FDB-backed `NetphysCore<FdbCTxn>` plus a single-threaded
epoll loop; the guest is loaded via FlowRV's `IIoDriver` interface:

```
class IIoDriver {  // one small vtable, flow-free by signature alone
  uint64_t now_us() override;            // ONLY clock the guest sees
  void entropy_feed(const uint8_t* p, size_t n) override;   // push fz TLS seed
  void random_fill(uint8_t* r, size_t n) override;         // pull bytes for guest getrandom()
  size_t udp_poll(uint32_t* ip, uint16_t* port, uint8_t* buf, size_t cap) override;
  void udp_send(uint32_t ip, uint16_t port, const uint8_t* b, size_t n) override;
}
```

The guest sends its per-tick log bytes + the tick times back through the
`VKR_TICK` ecall; the host returns `[timeSinceStart, timeSinceLastTick]` (two
doubles, little-endian in a 16-byte `in` buffer). The host then:
1. reads the guest's log bytes,
2. commits them into FDB (a durable per-tick op log, keyed by zone+tick),
3. feeds the next tick to the guest (resumeTick).

This is the "minimum" the 6008 demo uses, and it is the seam the vsirel host
reuses: the vsirel guest writes log bytes the same way, so the per-tick FDB
commit path is shared.

## FDB C ABI (extern "C") — the single header `foundationdb/fdb_c.h`

The C API is a thin wrapper over the C++ API; every call returns
`fdb_error_t`. The minimum set for a resident host:

```
fdb_setup_network()                     -> error   (start the FDB network threads)
fdb_run_network()                       -> error   (run the network loop; must
                                                     run on its own thread)
fdb_stop_network()                      -> error   (stop the network threads)
fdb_create_database(clusterFile, &db)   -> error
fdb_database_create_transaction(db,&tr)-> error
fdb_transaction_set(tr, key, keylen, value, valen)   -> (void)
fdb_transaction_get(tr, key, keylen)    -> FDBFuture*
fdb_transaction_commit(tr)              -> FDBFuture*
fdb_future_block_until_ready(fut)       -> error
fdb_future_get_error(fut)               -> error
fdb_future_destroy(fut)                 -> (void)
fdb_transaction_destroy(tr)             -> (void)
fdb_database_destroy(db)                -> (void)
fdb_get_error(err)                      -> const char*
```

(There is also `fdb_transaction_get` 3-arg and 5-arg variants; the 3-arg form
`fdb_transaction_get(tr, key, keylen)` is the stable one.)

## The FDB cluster pairing (CRITICAL)

Each `libfdb_c.so` pairs with the **same-version** fdbserver. The "UNIMPLEMENTED
FDB API FUNCTION" abort is the ABI mismatch: a header at API version N linked
against a `libfdb_c.so` whose actual max API is lower than N. Concrete
measurements from this machine:

| libfdb_c source | FDB_LATEST_API_VERSION | server version | cluster port |
|---|---|---|---|
| `/usr/lib64/libfdb_c.so` (system) | 740 | FoundationDB 7.4 (v7.4.10) | 4500 (via `/usr/sbin/fdbserver`) |
| `bundles/wsl-home-parked-20261126/home/fdb-fork/hdr/usr/lib/libfdb_c.so` | 730 | FoundationDB 7.3 (v7.3.82, fdbserver.linux.x86_64) | 4700 (via `weftspun/fork/fdbserver.linux.x86_64`) |

Both servers are up. The system 7.4 lib at 4500 returns "UNIMPLEMENTED" for
the no-arg `fdb_setup_network()` because the system header at API 740 declared
`fdb_setup_network(const char* local_address)` as the active overload — a header
/library mismatch within the system tree itself.

## The 6008 demo flake pins FDB 8.0.1

`docs/spike/6008-fdb-demo/flake.nix` builds FoundationDB **8.0.1 (apple tag)**
from source, installs `libfdb_c.so` + `fdbserver` into `$out/lib`,
`$out/bin`, `$out/include/foundationdb`. The flake's dev-shell is the self-contained
substrate:

```
nix develop  (or `nix run`)
# then:
#   cmake -G Ninja -B build -S . -DCMAKE_BUILD_TYPE=Release \
#         -DNETPHYS_LIBFDB_C_PREFIX=$out  (or the flake's own build)
#   ninja -C build
```

The 6008 CMakeLists links `netphysd`, `seed`, `conflict_probe`,
`resident_proof`, `space_feed_proof`, `predict_differential` against the FDB 8.0.1
`libfdb_c.so` from this flake's `NETPHYS_LIBFDB_C_PREFIX`.

## What a vsirel FDB host must do

1. `fdb_setup_network()` + spawn `fdb_run_network()` thread.
2. Load the vsirel guest ELF (a FlowRV guest, or the native build).
3. Drive it in a loop: on `VKR_TICK` ecall, commit the guest's log to FDB under
   a per-zone, per-tick key, then return the next tick times (host clock, not
   a clock syscall — the guest's clock is the one the host feeds it).
4. The guest's `event/onStart`/`event/receive` relation is the entry; the
   resident loop keeps the first answer's state and feeds it back on each tick.

## Build recipe (Nix, hermetic, isolated from host)

A dev-shell based on the 6008 flake:

```
{
  description = "vsirel resident FDB host";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  outputs = { self, nixpkgs }:
    {
      devShells.${nixpkgs.system}.default =
        nixpkgs.stdenv.mkShell {
          pkgs = nixpkgs.legacyPackages.${nixpkgs.system};
          nativeBuildInputs = [ pkgs.cmake pkgs.ninja ];
          packages = [
            (self.devShells.${nixpkgs.system}.default.packages.pkgs. ...)  # the FDB lib
          ];
        };
    };
}
```

The FDB 8.0.1 lib is already built by the 6008 flake, so `self.devShells`
inherits it. The host binary links `libfdb_c.so` and the carved FlowRV
interpreter (`netphys::FlowRV` from `hidama-flowrv`), exactly as `netphysd`
does.

## Status

Open. The substrate (FDB C lib, FlowRV guest loop, resident per-tick commit)
is the working `netphysd` host. The vsirel guest is the working `vkr_runtime.cpp`
resident loop. The missing piece is a small C++ host that:
  - starts the FDB network thread + cluster connection,
  - loads the vsirel guest ELF,
  - runs `vkr_runtime.cpp` in resident mode with the FDB-backed tick service.

The FDB 8.0.1 flake + `NETPHYS_LIBFDB_C_PREFIX` is the pairing to use.
