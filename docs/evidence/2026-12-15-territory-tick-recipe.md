# The territorial tick: a reuse recipe, not a rewrite (2026-12-15)

The one remaining piece to pass stage 1 is the territorial tick (the server side
of the N-dual-role design). This records the feasibility finding that makes it a
reuse of the proven, conformance-correct code rather than a from-scratch
reimplementation, and the exact recipe.

## The unlock

`World::build_view` (server/src/world.cpp) is **data-driven on the slot
arrays**: it reads `xs_`/`ys_`/`qx_`/`qy_`/`due_`, the Morton order `items_`,
the radix tree `tree_`, and writes into `views_[v]`. It does not depend on a
player having a live session -- a viewer is any slot with a `views_` entry. So
if a process loads the players of its Morton tile + the 160-unit halo into its
slot arrays (from the cell-keyed `crow` space it already reads with
`read_crows_box`), builds the grid and tree over them (`encode_and_grid`), and
marks the tile players as viewers, `build_view` produces each tile player's
exact view -- the same proven code the single-process tick runs. No view/event
logic is reimplemented, so the conformance surface (USE results, chat, fishing,
deltas) is preserved.

## The model (FDB-idiomatic: processes, not threads)

One single-threaded process a core (drop the TickPool; async FDB via coroutines,
`co_await` on futures, as `safe_read_version`/`read_aois` already pipeline). CPU
parallelism is the N processes, one a core, each doing its tile -- the FDB layer
rule (tick-inventory step 10). Within a process the tick is single-threaded.

## The recipe (behind --territory-mp, default off; each step gated on a check)

1. Connection owner writes each of its players' input as an intent keyed by the
   player's territory, tagged with its proc id (commit_intents -- built). It
   also
   writes the player's full row to the crow space (commit_crows -- built).
2. Territory owner reads its tile's intents (read_intents) and its tile + halo
   rows (read_crows_box). It loads those rows into the slot arrays, applies each
   intent's move to its tile players (reuse the move rule), and runs
   encode_and_grid + build_views over the tile players as viewers.
3. Territory owner serialises each tile player's view and writes it to the
   result relay keyed by (connection-owner proc, player id) (commit_results --
   built).
4. Connection owner reads its own result range (read_results -- built) and sends
   each view to its client over the session it owns (only it can -- spike 002).
5. No barrier: a fixed one-tick input delay (D=1), the committed-version
   snapshot read (safe_read_version, monotonic-clamped), coherent by
   determinism (#134).

## The oracles each step is checked against (before any cluster)

- own-once, aoi-cover, store coherence: tools/aoi/territory_mp_model_test
  (#138).
- the bus round trip conn->territory->conn: tools/spike/territory_bus_test
  (#139).
- the relay keys, intent routing: tools/aoi/intent_route_test (#133).
- full correctness: nproc=4 conformance on real fdb_c (local ramp), then the
  on-box ramp past 13,000 (spike 005).

## The risk, named

The move/sim step (2) territorially: the single-process move is AVBD blocks over
the process's players; territorially it must move the tile players from their
intents. Reusing the move rule on tile-loaded slots is the untested part; the
view/send reuse is feasibility-confirmed above. The nproc=4 conformance check on
real fdb_c is the oracle that catches any divergence before the box.
