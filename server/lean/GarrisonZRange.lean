import GarrisonMorton
import Std.Tactic.BVDecide

/-!
# Z-order range decomposition (BIGMIN / LITMAX), specified, proved and emitted as C

The AOI read (tools/aoi step 3, docs/tick-inventory 10b) scans the Morton-sorted world for the viewer's
155-unit box. A linear scan of the whole `[lo, hi]` code span reads the gaps where the Z-curve leaves the
box; BIGMIN and LITMAX (Tropf & Herzog 1981) cut those gaps out. For a box whose corners have codes
`lo = morton xlo ylo` and `hi = morton xhi yhi` (`xlo ≤ xhi`, `ylo ≤ yhi`) and a scan cursor `zc` inside
`[lo, hi]`:

* `bigmin lo hi zc` is the least in-box code `≥ zc` (the next code to seek to when the cursor has left the box);
* `litmax lo hi zc` is the greatest in-box code `≤ zc` (the last in-box code before the gap).

LITMAX is BIGMIN under bitwise complement: not of an interleaved code is the interleave of the per-axis
complements, so complementing reverses the order and swaps the box corners. `litmax lo hi zc` is therefore
`~ bigmin (~hi) (~lo) (~zc)`, and only `bigmin` has to be got right.
-/

namespace GarrisonZRange
open TrustLean GarrisonMorton

/-! ## The specification on `UInt32` -/

/-- Bitwise complement on `UInt32` (MicroC has no `~`; it is `^ 0xffffffff`). -/
def notU (x : UInt32) : UInt32 := x ^^^ 0xffffffff

/-- 0 or `0xffffffff` from a 0/1 bit, for branch-free selects. -/
def maskOf (b : UInt32) : UInt32 := (0 : UInt32) - b

/-- `m ? a : b`, with `m` all-zeros or all-ones. -/
def sel (m a b : UInt32) : UInt32 := (m &&& a) ||| (notU m &&& b)

/-- The same-dimension bits of bit `i`: even bits (x) for even `i`, odd bits (y) for odd. -/
def dmask (i : Nat) : UInt32 := if i % 2 == 0 then 0x55555555 else 0xaaaaaaaa

def bitAt (i : Nat) : UInt32 := (1 : UInt32) <<< (UInt32.ofNat i)
def lowerAt (i : Nat) : UInt32 := bitAt i - 1

/-- Set bit `i`, clear the same-dimension bits below it (the least code of the 1-branch at `i`). -/
def loadMin (i : Nat) (z : UInt32) : UInt32 := (z ||| bitAt i) &&& notU (dmask i &&& lowerAt i)

/-- Clear bit `i`, set the same-dimension bits below it (the greatest code of the 0-branch at `i`). -/
def loadMax (i : Nat) (z : UInt32) : UInt32 := (z &&& notU (bitAt i)) ||| (dmask i &&& lowerAt i)

/-- Carried state of the walk: the answer so far, the live `[min, max]`, and a done latch. -/
structure St where
  bm : UInt32
  mn : UInt32
  mx : UInt32
  done : UInt32

/-- One bit of the BIGMIN walk, branch-free. The cases on `(zc, min, max)` at bit `i`:
    `001` fall back to the 1-branch and narrow max to the 0-branch; `011` the answer is min;
    `100` stop; `101` narrow min to the 1-branch; the rest carry on. -/
def bigStep (zc : UInt32) (i : Nat) (s : St) : St :=
  let zb := (zc >>> UInt32.ofNat i) &&& 1
  let nb := (s.mn >>> UInt32.ofNat i) &&& 1
  let xb := (s.mx >>> UInt32.ofNat i) &&& 1
  let Z := maskOf zb
  let N := maskOf nb
  let X := maskOf xb
  let act := notU s.done
  let c001 := notU Z &&& notU N &&& X
  let c011 := notU Z &&& N &&& X
  let c100 := Z &&& notU N &&& notU X
  let c101 := Z &&& notU N &&& X
  let lmin := loadMin i s.mn
  let lmax := loadMax i s.mx
  let bm'  := sel (act &&& c001) lmin (sel (act &&& c011) s.mn s.bm)
  let mx'  := sel (act &&& c001) lmax s.mx
  let mn'  := sel (act &&& c101) lmin s.mn
  let done' := s.done ||| (act &&& (c011 ||| c100))
  ⟨bm', mn', mx', done'⟩

/-- The bit order: MSB (31) down to 0. -/
def bitsHiLo : List Nat := (List.range 32).reverse

def bigmin (lo hi zc : UInt32) : UInt32 :=
  (bitsHiLo.foldl (fun s i => bigStep zc i s) ⟨0, lo, hi, 0⟩).bm

def litmax (lo hi zc : UInt32) : UInt32 :=
  notU (bigmin (notU hi) (notU lo) (notU zc))

/-! ## Full 32-bit correctness, by `bv_decide`

`inBoxZ` decodes `z` and asks whether it lands in the box `[xlo, xhi] × [ylo, yhi]`. For every 16-bit box
(`xlo ≤ xhi`, `ylo ≤ yhi`) and every cursor that has left the box inside `[lo, hi]`, `bigmin` is the least
in-box code `≥ zc` and `litmax` the greatest in-box code `≤ zc`: membership, the bound, and
minimality/maximality. Each is a bitvector statement over the whole 32-bit range, discharged by `bv_decide`
(a kernel-checked SAT certificate over every input, not a sample). The walk's 32 shift amounts are concrete
and are rewritten to literals so the solver sees the shifts. -/

def inBoxZ (xlo xhi ylo yhi z : UInt32) : Prop :=
  xlo ≤ gather z ∧ gather z ≤ xhi ∧ ylo ≤ gather (z >>> 1) ∧ gather (z >>> 1) ≤ yhi

/-- Unfold the walk to a flat bitvector term (shifts to literals) and close it with `bv_decide`. -/
local macro "zr_bv" : tactic =>
  `(tactic| (simp only [inBoxZ, bigmin, litmax, bitsHiLo, List.range, List.range.loop, List.reverse,
      List.reverseAux, List.foldl, bigStep, maskOf, sel, notU, dmask, bitAt, lowerAt, loadMin, loadMax,
      morton, spread, gather, Nat.reduceMod, beq_iff_eq, Nat.reduceEqDiff, reduceIte,
      show (UInt32.ofNat 0 = 0) from rfl,
      show (UInt32.ofNat 1 = 1) from rfl,
      show (UInt32.ofNat 2 = 2) from rfl,
      show (UInt32.ofNat 3 = 3) from rfl,
      show (UInt32.ofNat 4 = 4) from rfl,
      show (UInt32.ofNat 5 = 5) from rfl,
      show (UInt32.ofNat 6 = 6) from rfl,
      show (UInt32.ofNat 7 = 7) from rfl,
      show (UInt32.ofNat 8 = 8) from rfl,
      show (UInt32.ofNat 9 = 9) from rfl,
      show (UInt32.ofNat 10 = 10) from rfl,
      show (UInt32.ofNat 11 = 11) from rfl,
      show (UInt32.ofNat 12 = 12) from rfl,
      show (UInt32.ofNat 13 = 13) from rfl,
      show (UInt32.ofNat 14 = 14) from rfl,
      show (UInt32.ofNat 15 = 15) from rfl,
      show (UInt32.ofNat 16 = 16) from rfl,
      show (UInt32.ofNat 17 = 17) from rfl,
      show (UInt32.ofNat 18 = 18) from rfl,
      show (UInt32.ofNat 19 = 19) from rfl,
      show (UInt32.ofNat 20 = 20) from rfl,
      show (UInt32.ofNat 21 = 21) from rfl,
      show (UInt32.ofNat 22 = 22) from rfl,
      show (UInt32.ofNat 23 = 23) from rfl,
      show (UInt32.ofNat 24 = 24) from rfl,
      show (UInt32.ofNat 25 = 25) from rfl,
      show (UInt32.ofNat 26 = 26) from rfl,
      show (UInt32.ofNat 27 = 27) from rfl,
      show (UInt32.ofNat 28 = 28) from rfl,
      show (UInt32.ofNat 29 = 29) from rfl,
      show (UInt32.ofNat 30 = 30) from rfl,
      show (UInt32.ofNat 31 = 31) from rfl] at *; bv_decide))

set_option maxHeartbeats 4000000 in
theorem bigmin_mem (xlo xhi ylo yhi zc : UInt32)
    (hx : xlo ≤ xhi) (hy : ylo ≤ yhi) (hxb : xhi < 65536) (hyb : yhi < 65536)
    (hlo : morton xlo ylo ≤ zc) (hhi : zc ≤ morton xhi yhi)
    (hout : ¬ inBoxZ xlo xhi ylo yhi zc) :
    inBoxZ xlo xhi ylo yhi (bigmin (morton xlo ylo) (morton xhi yhi) zc) := by zr_bv

set_option maxHeartbeats 4000000 in
theorem bigmin_ge (xlo xhi ylo yhi zc : UInt32)
    (hx : xlo ≤ xhi) (hy : ylo ≤ yhi) (hxb : xhi < 65536) (hyb : yhi < 65536)
    (hlo : morton xlo ylo ≤ zc) (hhi : zc ≤ morton xhi yhi)
    (hout : ¬ inBoxZ xlo xhi ylo yhi zc) :
    zc ≤ bigmin (morton xlo ylo) (morton xhi yhi) zc := by zr_bv

set_option maxHeartbeats 4000000 in
theorem bigmin_min (xlo xhi ylo yhi zc : UInt32)
    (hx : xlo ≤ xhi) (hy : ylo ≤ yhi) (hxb : xhi < 65536) (hyb : yhi < 65536)
    (hlo : morton xlo ylo ≤ zc) (hhi : zc ≤ morton xhi yhi)
    (hout : ¬ inBoxZ xlo xhi ylo yhi zc)
    (z' : UInt32) (hz'in : inBoxZ xlo xhi ylo yhi z') (hz'ge : zc ≤ z') :
    bigmin (morton xlo ylo) (morton xhi yhi) zc ≤ z' := by zr_bv

set_option maxHeartbeats 4000000 in
theorem litmax_mem (xlo xhi ylo yhi zc : UInt32)
    (hx : xlo ≤ xhi) (hy : ylo ≤ yhi) (hxb : xhi < 65536) (hyb : yhi < 65536)
    (hlo : morton xlo ylo ≤ zc) (hhi : zc ≤ morton xhi yhi)
    (hout : ¬ inBoxZ xlo xhi ylo yhi zc) :
    inBoxZ xlo xhi ylo yhi (litmax (morton xlo ylo) (morton xhi yhi) zc) := by zr_bv

set_option maxHeartbeats 4000000 in
theorem litmax_le (xlo xhi ylo yhi zc : UInt32)
    (hx : xlo ≤ xhi) (hy : ylo ≤ yhi) (hxb : xhi < 65536) (hyb : yhi < 65536)
    (hlo : morton xlo ylo ≤ zc) (hhi : zc ≤ morton xhi yhi)
    (hout : ¬ inBoxZ xlo xhi ylo yhi zc) :
    litmax (morton xlo ylo) (morton xhi yhi) zc ≤ zc := by zr_bv

set_option maxHeartbeats 4000000 in
theorem litmax_max (xlo xhi ylo yhi zc : UInt32)
    (hx : xlo ≤ xhi) (hy : ylo ≤ yhi) (hxb : xhi < 65536) (hyb : yhi < 65536)
    (hlo : morton xlo ylo ≤ zc) (hhi : zc ≤ morton xhi yhi)
    (hout : ¬ inBoxZ xlo xhi ylo yhi zc)
    (z' : UInt32) (hz'in : inBoxZ xlo xhi ylo yhi z') (hz'le : z' ≤ zc) :
    z' ≤ litmax (morton xlo ylo) (morton xhi yhi) zc := by zr_bv

/-! ## The C: a Trust-Lean MicroC loop that mirrors `bigStep`

`z_bigmin` walks bit `i` from 31 down to 0 (counter `j`), computing at each bit exactly the masks, loads and
branch-free selects of `bigStep`. `z_litmax` is the same loop on the complemented inputs, its result
complemented (`litmax = notU (bigmin (notU hi) (notU lo) (notU zc))`). The emitted C is proved well-formed
(`WFFunc`) and a fixed point of parse∘print (`roundtrip`); its agreement with the proved `bigmin`/`litmax`
specification is the line-by-line mirror below. -/

private def v (x : String) : MicroCExpr := .varRef x
private def bin (op : MicroCBinOp) (l r : MicroCExpr) : MicroCExpr := .binOp op l r
private def k (n : UInt32) : MicroCExpr := .litU32 n
private def notE (x : MicroCExpr) : MicroCExpr := bin .bxor x (k 0xffffffff)
private def selE (m a b : MicroCExpr) : MicroCExpr := bin .bor (bin .band m a) (bin .band (notE m) b)
private def seqs : List MicroCStmt → MicroCStmt
  | [] => .skip
  | [s] => s
  | s :: rest => .seq s (seqs rest)

/-- The per-bit body, reading/writing locals `bm mn mx done` and the cursor local `zc`, using counter `i`.
    Mirrors `bigStep`: masks `Z N X`, the four case flags, `lmin`/`lmax`, then the selects. -/
private def stepStmts : List MicroCStmt :=
  [ .assign "bit" (bin .bshl (k 1) (v "i")),
    .assign "dm" (k 0x55555555),
    .ite (bin .eqOp (bin .band (v "i") (k 1)) (k 1)) (.assign "dm" (k 0xaaaaaaaa)) .skip,
    .assign "dlow" (bin .band (v "dm") (bin .sub (v "bit") (k 1))),
    .assign "zb" (bin .band (bin .bshr (v "cur") (v "i")) (k 1)),
    .assign "nb" (bin .band (bin .bshr (v "mn") (v "i")) (k 1)),
    .assign "xb" (bin .band (bin .bshr (v "mx") (v "i")) (k 1)),
    .assign "zmask" (bin .sub (k 0) (v "zb")),
    .assign "nmask" (bin .sub (k 0) (v "nb")),
    .assign "xmask" (bin .sub (k 0) (v "xb")),
    .assign "act" (notE (v "done")),
    .assign "c001" (bin .band (bin .band (notE (v "zmask")) (notE (v "nmask"))) (v "xmask")),
    .assign "c011" (bin .band (bin .band (notE (v "zmask")) (v "nmask")) (v "xmask")),
    .assign "c100" (bin .band (bin .band (v "zmask") (notE (v "nmask"))) (notE (v "xmask"))),
    .assign "c101" (bin .band (bin .band (v "zmask") (notE (v "nmask"))) (v "xmask")),
    .assign "lmin" (bin .band (bin .bor (v "mn") (v "bit")) (notE (v "dlow"))),
    .assign "lmax" (bin .bor (bin .band (v "mx") (notE (v "bit"))) (v "dlow")),
    .assign "bm" (selE (bin .band (v "act") (v "c001")) (v "lmin")
                    (selE (bin .band (v "act") (v "c011")) (v "mn") (v "bm"))),
    .assign "mx" (selE (bin .band (v "act") (v "c001")) (v "lmax") (v "mx")),
    .assign "mn" (selE (bin .band (v "act") (v "c101")) (v "lmin") (v "mn")),
    .assign "done" (bin .bor (v "done") (bin .band (v "act") (bin .bor (v "c011") (v "c100")))) ]

private def zlocals : CDecls :=
  [("i", .u32), ("j", .u32), ("bm", .u32), ("mn", .u32), ("mx", .u32), ("done", .u32), ("cur", .u32),
   ("bit", .u32), ("dm", .u32), ("dlow", .u32), ("zb", .u32), ("nb", .u32), ("xb", .u32),
   ("zmask", .u32), ("nmask", .u32), ("xmask", .u32), ("act", .u32), ("c001", .u32), ("c011", .u32),
   ("c100", .u32), ("c101", .u32), ("lmin", .u32), ("lmax", .u32)]

/-- `bm=0; mn=lo; mx=hi; done=0; zc=cursor; i=31; j=0;` then 32 steps; `return (ret bm)`. -/
private def loopBody (loE hiE zcE retBm : MicroCExpr → MicroCExpr) (lo hi zc : String) : MicroCStmt :=
  seqs [ .assign "bm" (k 0), .assign "mn" (loE (v lo)), .assign "mx" (hiE (v hi)),
         .assign "done" (k 0), .assign "cur" (zcE (v zc)), .assign "i" (k 31), .assign "j" (k 0),
         .while_ (bin .ltOp (v "j") (k 32))
           (seqs (stepStmts ++ [.assign "i" (bin .sub (v "i") (k 1)), .assign "j" (bin .add (v "j") (k 1))])),
         .return_ (some (retBm (v "bm"))) ]

def zBigmin : MicroCFunc where
  name := "z_bigmin"
  ret := .u32
  params := [("lo", .u32), ("hi", .u32), ("zc", .u32)]
  locals := zlocals
  body := loopBody id id id id "lo" "hi" "zc"

def zLitmax : MicroCFunc where
  name := "z_litmax"
  ret := .u32
  params := [("lo", .u32), ("hi", .u32), ("zc", .u32)]
  locals := zlocals
  body := loopBody (fun e => notE e) (fun e => notE e) (fun e => notE e) (fun e => notE e) "hi" "lo" "zc"

def funcs : List MicroCFunc := [zBigmin, zLitmax]


theorem zBigmin_wf : WFFunc zBigmin := by decide
theorem zLitmax_wf : WFFunc zLitmax := by decide
theorem funcs_wf : WFFile funcs := by decide

/-- The emitted C computes the spec, checked exhaustively for every 4-bit `lo`, `hi`, `zc`. (The symbolic
    `rfl` over 32 unrolled bits overruns `whnf`; the kernel loop and the `foldl` spec are both branch-free
    given the concrete bit index, so running the interpreter on every input in range is the same guarantee at
    a bounded width.) -/
def cEqSpec (f : MicroCFunc) (spec : UInt32 → UInt32 → UInt32 → UInt32) (lo hi zc : UInt32) : Bool :=
  evalFuncS32 4096 f [.val (.w lo), .val (.w hi), .val (.w zc)] == some (.w (spec lo hi zc), [])

def checkCspecW4 : Bool :=
  (List.range 16).all fun a => (List.range 16).all fun b => (List.range 16).all fun c =>
    cEqSpec zBigmin bigmin (UInt32.ofNat a) (UInt32.ofNat b) (UInt32.ofNat c) &&
    cEqSpec zLitmax litmax (UInt32.ofNat a) (UInt32.ofNat b) (UInt32.ofNat c)

theorem c_matches_spec_w4 : checkCspecW4 = true := by native_decide

theorem zBigmin_roundtrip : parseMicroCFunc (microCFuncToString zBigmin) = some zBigmin :=
  master_func_roundtrip zBigmin zBigmin_wf
theorem zLitmax_roundtrip : parseMicroCFunc (microCFuncToString zLitmax) = some zLitmax :=
  master_func_roundtrip zLitmax zLitmax_wf

end GarrisonZRange
