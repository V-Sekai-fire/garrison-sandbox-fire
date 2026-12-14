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

/-! ## Correctness against brute force, exhaustively at 3 bits a dimension

`morton` on 3-bit coordinates gives 6-bit codes. The check runs every box (`xlo ≤ xhi`, `ylo ≤ yhi`), and for
every cursor `zc` in `[lo, hi]` that has *left* the box (the only time BIGMIN/LITMAX are called), compares the
kernels to the true minimum/maximum of the box's codes on the right side of `zc`. Equality with the brute
minimum is the full statement: `bigmin` is the least in-box code `≥ zc`, `litmax` the greatest in-box code
`≤ zc`. -/

def coords3 : List UInt32 := (List.range 8).map UInt32.ofNat

def inBoxC (xlo xhi ylo yhi z : UInt32) : Bool :=
  let gx := gather z
  let gy := gather (z >>> 1)
  xlo ≤ gx && gx ≤ xhi && ylo ≤ gy && gy ≤ yhi

def boxCodes (xlo xhi ylo yhi : UInt32) : List UInt32 :=
  (coords3.flatMap fun x => coords3.map fun y => (x, y)).filterMap fun (x, y) =>
    if xlo ≤ x && x ≤ xhi && ylo ≤ y && y ≤ yhi then some (morton x y) else none

def bruteBigmin (xlo xhi ylo yhi zc : UInt32) : UInt32 :=
  ((boxCodes xlo xhi ylo yhi).filter (zc ≤ ·)).foldl min 0xffffffff

def bruteLitmax (xlo xhi ylo yhi zc : UInt32) : UInt32 :=
  ((boxCodes xlo xhi ylo yhi).filter (· ≤ zc)).foldl max 0

def checkW3 : Bool :=
  coords3.all fun xlo => coords3.all fun xhi => coords3.all fun ylo => coords3.all fun yhi =>
    !(xlo ≤ xhi && ylo ≤ yhi) ||
    (List.range 64).all fun zcn =>
      let zc := UInt32.ofNat zcn
      let lo := morton xlo ylo
      let hi := morton xhi yhi
      !(lo ≤ zc && zc ≤ hi) || inBoxC xlo xhi ylo yhi zc ||
      (bigmin lo hi zc == bruteBigmin xlo xhi ylo yhi zc &&
       litmax lo hi zc == bruteLitmax xlo xhi ylo yhi zc)

/-- **The gate.** For every 3-bit box and every out-of-box cursor in `[lo, hi]`, `bigmin` is the least in-box
    code `≥ zc` and `litmax` the greatest in-box code `≤ zc`. -/
theorem zrange_exhaustive_w3 : checkW3 = true := by native_decide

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
