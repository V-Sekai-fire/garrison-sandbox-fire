import TrustLean.MicroC.FuncEval
import GarrisonScan

/-!
# Phase visibility's per-candidate tests (round 4), specified and emitted as C through Trust-Lean

`build_view_phase` (server/src/world.cpp, `--history-vis 2`) evaluates a pair on the target's due tick or when it
is within 50 (tools/sim/phase_vis.cpp checks the rule against a model client). Its two tests, on positions in
fixed point (1/64 unit, `uint32_t`, as `scan_run`):

- `circle_run`: the players of a Morton run `[a, b)` within a circle (axis bound `r`, squared bound `r2`), in two
  passes as `scan_run2` (a straight-line pass a C compiler vectorizes, then a compaction). The server calls it with
  150 for the due and leave passes and 50 for the near pass.
- `member_at`: whether player `q` (identity `id`) was within 150 of viewer `v` (identity `vid`) at a past tick,
  from that tick's positions and identities by slot: the membership the due pass decided then.

Both use the same circle, so a membership read later agrees exactly with the due decision it repeats.
-/

namespace GarrisonPhase
open TrustLean GarrisonScan

def AR : UInt32 := 9601          -- 150 · 64 + 1: an axis farther than this is outside 150
def NR : UInt32 := 3202          -- 50 · 64 + 2
def ALL : UInt32 := 0xFFFFFFFF   -- circle_run's word for a candidate outside

/-! ## The specification -/

/-- Within the circle: each axis within `r`, then the squared distance within `r2`. With `r ≤ 9920` the square
cannot wrap (`2 · 9920² < 2^32`); the C computes the same `uint32_t` values either way. -/
def inCircle (vx vy px py r r2 : UInt32) : Bool :=
  let dx := absDiff vx px
  let dy := absDiff vy py
  !(r < dx) && !(r < dy) && !(r2 < dx * dx + dy * dy)

/-- The indices of the run `[a, b)` within the circle, in order. -/
def circleSpec (vx vy r r2 : UInt32) (a b : Nat) (qx qy : List UInt32) : List UInt32 :=
  (List.range' a (b - a)).filterMap fun k =>
    if inCircle vx vy (qx.getD k 0) (qy.getD k 0) r r2 then some (UInt32.ofNat k) else none

/-- 1 when `q` was `id` and `v` was `vid` at that tick and they were within 150 of each other, else 0. -/
def memberSpec (hx hy hid : List UInt32) (v vid q id : Nat) : UInt32 :=
  if hid.getD q 0 == UInt32.ofNat id && hid.getD v 0 == UInt32.ofNat vid &&
      inCircle (hx.getD v 0) (hy.getD v 0) (hx.getD q 0) (hy.getD q 0) AR AOI2 then 1 else 0

/-! ## What the specification guarantees -/

theorem inCircle_sound (vx vy px py r r2 : UInt32) (h : inCircle vx vy px py r r2 = true) :
    ¬ r < absDiff vx px ∧ ¬ r < absDiff vy py ∧
      ¬ r2 < absDiff vx px * absDiff vx px + absDiff vy py * absDiff vy py := by
  simp only [inCircle, Bool.and_eq_true, Bool.not_eq_true', decide_eq_false_iff_not] at h
  exact ⟨h.1.1, h.1.2, h.2⟩

theorem circleSpec_sound (vx vy r r2 : UInt32) (a b : Nat) (qx qy : List UInt32) (w : UInt32)
    (h : w ∈ circleSpec vx vy r r2 a b qx qy) :
    ∃ k, a ≤ k ∧ k < b ∧ w = UInt32.ofNat k ∧ inCircle vx vy (qx.getD k 0) (qy.getD k 0) r r2 = true := by
  simp only [circleSpec, List.mem_filterMap, List.mem_range'_1] at h
  obtain ⟨k, ⟨hk1, hk2⟩, hw⟩ := h
  by_cases hc : inCircle vx vy (qx.getD k 0) (qy.getD k 0) r r2 = true
  · rw [if_pos hc] at hw
    exact ⟨k, hk1, by omega, (Option.some.inj hw).symm, hc⟩
  · rw [if_neg hc] at hw
    exact absurd hw (by simp)

/-! ## The C -/

private def v (x : String) : MicroCExpr := .varRef x
private def bin (op : MicroCBinOp) (l r : MicroCExpr) : MicroCExpr := .binOp op l r
private def k (n : UInt32) : MicroCExpr := .litU32 n
private def le (a b : MicroCExpr) : MicroCExpr := .unaryOp .lnot (bin .ltOp b a)

/-- `circle_run(vx, vy, a, b, qx, qy, r, r2, out, n, tmp)`: one word a candidate into `tmp` (its index, or all
ones outside), then compaction into `out` from `n`. Every candidate's word is stored at `out[m]`, so `out` needs
room for `n + (b - a)` words and `tmp` for `b - a`; an index is never all ones while `b < 2^32 - 1`. -/
def circleRun : MicroCFunc where
  name := "circle_run"
  ret := .u32
  params := [("vx", .u32), ("vy", .u32), ("a", .u32), ("b", .u32), ("qx", .ptrU32), ("qy", .ptrU32),
    ("r", .u32), ("r2", .u32), ("out", .ptrU32), ("n", .u32), ("tmp", .ptrU32)]
  locals := [("i", .u32), ("j", .u32), ("m", .u32), ("px", .u32), ("py", .u32), ("dx", .u32), ("dy", .u32),
    ("d2", .u32), ("w", .u32), ("len", .u32)]
  body := seqs [
    .assign "i" (v "a"),
    .while_ (bin .ltOp (v "i") (v "b")) (seqs [
      .load "px" (v "qx") (v "i"),
      .load "py" (v "qy") (v "i"),
      absInto "dx" "vx" "px",
      absInto "dy" "vy" "py",
      .assign "d2" (bin .add (bin .mul (v "dx") (v "dx")) (bin .mul (v "dy") (v "dy"))),
      .assign "w" (k ALL),
      .ite (bin .land (bin .land (le (v "dx") (v "r")) (le (v "dy") (v "r"))) (le (v "d2") (v "r2")))
        (.assign "w" (v "i")) .skip,
      .store (v "tmp") (bin .sub (v "i") (v "a")) (v "w"),
      .assign "i" (bin .add (v "i") (k 1))]),
    .assign "m" (v "n"),
    .assign "j" (k 0),
    .assign "len" (bin .sub (v "b") (v "a")),
    .while_ (bin .ltOp (v "j") (v "len")) (seqs [
      .load "w" (v "tmp") (v "j"),
      .store (v "out") (v "m") (v "w"),
      .ite (.unaryOp .lnot (bin .eqOp (v "w") (k ALL))) (.assign "m" (bin .add (v "m") (k 1))) .skip,
      .assign "j" (bin .add (v "j") (k 1))]),
    .return_ (some (v "m"))]

/-- `member_at(hx, hy, hid, v, vid, q, id)`: `memberSpec` over a past tick's positions and identities by slot. -/
def memberAt : MicroCFunc where
  name := "member_at"
  ret := .u32
  params := [("hx", .ptrU32), ("hy", .ptrU32), ("hid", .ptrU32), ("v", .u32), ("vid", .u32), ("q", .u32),
    ("id", .u32)]
  locals := [("res", .u32), ("a", .u32), ("c", .u32), ("px", .u32), ("py", .u32), ("ox", .u32), ("oy", .u32),
    ("dx", .u32), ("dy", .u32), ("d2", .u32)]
  body := seqs [
    .assign "res" (k 0),
    .load "a" (v "hid") (v "q"),
    .load "c" (v "hid") (v "v"),
    .ite (bin .land (bin .eqOp (v "a") (v "id")) (bin .eqOp (v "c") (v "vid"))) (seqs [
      .load "px" (v "hx") (v "q"),
      .load "py" (v "hy") (v "q"),
      .load "ox" (v "hx") (v "v"),
      .load "oy" (v "hy") (v "v"),
      absInto "dx" "ox" "px",
      absInto "dy" "oy" "py",
      .assign "d2" (bin .add (bin .mul (v "dx") (v "dx")) (bin .mul (v "dy") (v "dy"))),
      .ite (bin .land (bin .land (le (v "dx") (k AR)) (le (v "dy") (k AR))) (le (v "d2") (k AOI2)))
        (.assign "res" (k 1)) .skip]) .skip,
    .return_ (some (v "res"))]

theorem circleRun_wf : WFFunc circleRun := by decide
theorem circleRun_roundtrip : parseMicroCFunc (microCFuncToString circleRun) = some circleRun :=
  master_func_roundtrip circleRun circleRun_wf
theorem memberAt_wf : WFFunc memberAt := by decide
theorem memberAt_roundtrip : parseMicroCFunc (microCFuncToString memberAt) = some memberAt :=
  master_func_roundtrip memberAt memberAt_wf

end GarrisonPhase
