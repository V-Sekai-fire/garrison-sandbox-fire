# 6009: vsirel railroad viewer (Lottie / SVG)

A viewer for `.vsirel` programs that renders the compiled KHR_interactivity
behavior graph as a railroad diagram. Goal: a GitHub-viewer-friendly artifact
for the 6008 FDB demo and, in general, for any `.vsirel` example.

## The working substrate (reuse, don't re-derive)

- `relations/compiler/vsirel.cpp` turns `.vsirel` (shrubbery) text into
  KHR_interactivity graph JSON via `vsirel_to_json(source, baked)`. Proven by
  `tests/run_tests.sh`.
- `relations/compiler/vkrc.cpp` turns graph JSON into microKanren goal
  bytecode (`.vkr`), embedded into a copy of the guest ELF.
- `relations/runtime/vkr_runtime.cpp` hosts the kernel (`kanren_search.cpp`,
  Slang-generated from `slang/KanrenSlang/Search.lean`). Exposes the C-ABI:
  - guest entry `_start` (naked, section ".text.start") calls `vkr_main`.
  - resident mode: `vkr_main` -> `kernel(1)` -> if `tick_rel != VKR_NONE` ->
    `resident(st0)` which loops `tick_call()` (a7=VKR_TICK=1000 ecall).
  - native: `main` reads a `.vkr` file into `vkr_program` section and calls
    `vkr_main()`.

## The head of a graph, in the JSON

`vkr_runtime.cpp` reads, from the `.vkr` header:
  [0]=VKR_MAGIC, [1]=relation count R, [2]=answers, [3]=const count C,
  [4]=tick relation index or VKR_NONE; then relation slot/parameter tables,
  constants (int/float = 2 words, symbol/bool = 1 word), symbol strings, then
  the goal/term byte arrays.

Node layout in the compiled graph JSON:
  - `declaration`: index into `declarations[]` (op name: event/receive,
    math/unify, flow/branch, flow/choose, relation/call, variable/fresh,
    variable/set, debug/log, type/pair, ...).
  - `values`: per-declaration value sockets (node ref or inline value).
  - `flows`: per-node output sockets (name -> node ref).
  - The relational graph is `extensions.KHR_interactivity.graphs[0]` (graph 0
    is the compatibility-profile plain-KHR fallback; the extension's relational
    program is the one named by `extensions.VSEKAI_interactivity_relations.graph`
    when present, else graph 0).

## Renderer plan (minimal, C++)

A single C++ binary `tools/vsirel_diagrams.cpp`:

  1. Parse `.vsirel` -> `JSON` using the existing `vsirel.cpp` (include it).
  2. Extract `extensions.KHR_interactivity.graphs[0]` (or the extension-named
     graph when present).
  3. For each node, emit:
     - a box labelled by the node's vsirel text-form primitive (see table
       below), width proportional to label length (min 120, max 340), height 30.
     - a vertical backbone rail through all boxes (x = RAILX).
     - for each out-edge (flows[<socket>] -> node <n>):
       - draw a horizontal rail from box-right to SIDE_X,
       - a vertical rail at SIDE_X from source-y to target-y,
       - a horizontal rail from SIDE_X to box-right at target-y,
       - a label "socket" near the middle of the vertical segment.
     - primary continuation (the one the runtime advances on) uses a different
       rail color than side arms.
  4. Emit SVG (static, self-contained, no CSS/JS, inline presentation attrs)
     for GitHub `<img>` rendering. Lottie is a follow-up: same node model,
     shape-layer + text-layer + opacity/scale keyframes per node for draw-in.

## Label mapping (KHR op -> vsirel text form)

| KHR op                  | vsirel label                 |
|-------------------------|------------------------------|
| event/receive           | `relation NAME(p1, p2, ...)`|
| relation/call           | `NAME(a, b, c)`              |
| event/onStart           | `run [n] (q1, q2, ...)` or `on start` |
| math/unify              | `a == b` (guard)             |
| math/eq                 | `a == b`                     |
| math/add        | `a + b`   |
| math/sub        | `a - b`   |
| math/mul        | `a * b`   |
| math/div        | `a / b`   |
| math/rem        | `a % b`   |
| math/lt         | `a < b`   |
| math/le         | `a <= b`  |
| math/ge         | `a >= b`  |
| math/gt         | `a > b`   |
| variable/set            | `v := e`                     |
| variable/get            | `v`                          |
| variable/fresh          | `fresh (v1, v2, ...)`        |
| flow/choose             | `conde` (arms = alternatives)|
| flow/branch             | `if c | then-arm | else-arm` |
| flow/while              | `while c: body`              |
| flow/switch             | `switch c | n: arm | ...`    |
| debug/log               | `log("msg {v}")`             |
| type/pair               | `(first, rest)`              |

Any KHR op not in the table prints literally by name (KHR ops keep their
meaning per the extension compatibility profile).

## Status

In progress. Parser (vsirel.cpp) and label table are done. The SVG renderer
`tools/vsirel_diagrams.cpp` is sketched but not yet emitted to a file for a
working example; Lottie serializer is the next piece. The FDB C-ABI substrate
for a resident host is in 6010-vsirel-fdb-host.
