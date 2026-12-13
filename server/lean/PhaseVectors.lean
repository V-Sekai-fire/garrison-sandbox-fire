import GarrisonPhase

/-! Seeded cases for `circle_run` and `member_at`: Trust-Lean's evaluator of each must equal its specification;
then each case and its expected answer are written for tools/scan/phase_test.c, which runs the emitted C.

    lake env lean --run PhaseVectors.lean <out-file> -/

open TrustLean GarrisonScan GarrisonPhase

structure Rng where
  s : UInt64

def Rng.next (g : Rng) (n : Nat) : Nat × Rng :=
  let s := g.s * 6364136223846793005 + 1442695040888963407
  ((s >>> 33).toNat % n, ⟨s⟩)

def w (n : UInt32) : Arg32 := .val (.w n)
def toU (l : List Value) : List UInt32 := l.map fun | .int z => UInt32.ofNat z.toNat | _ => 0

def main (args : List String) : IO UInt32 := do
  let out := args.headD "phase_vectors.txt"
  let mut g : Rng := ⟨20261213⟩
  let mut lines : Array String := #[]
  let mut bad := 0
  let mut words := 0
  -- circle_run: runs around a viewer, radius 150 or 50
  for i in [0:300] do
    let (vx, g1) := g.next 640001
    let (vy, g2) := g1.next 640001
    let (si, g3) := g2.next 3
    let spread := [3400, 10240, 40000][si]!
    let (len, g4) := g3.next 100
    let (a, g5) := g4.next 30
    let (n0, g6) := g5.next 5
    g := g6
    let (r, r2) := if i % 2 == 0 then (AR, AOI2) else (NR, NEAR2)
    let mut qx : List UInt32 := []
    let mut qy : List UInt32 := []
    for _ in [0:a + len] do
      let (ox, h1) := g.next (2 * spread + 1)
      let (oy, h2) := h1.next (2 * spread + 1)
      g := h2
      qx := qx ++ [UInt32.ofNat (min 640000 (vx + ox - min (vx + ox) spread))]
      qy := qy ++ [UInt32.ofNat (min 640000 (vy + oy - min (vy + oy) spread))]
    let b := a + len
    let spec := circleSpec (UInt32.ofNat vx) (UInt32.ofNat vy) r r2 a b qx qy
    let res := evalFunc_u32 200000 circleRun
      [w (UInt32.ofNat vx), w (UInt32.ofNat vy), w (UInt32.ofNat a), w (UInt32.ofNat b), .buf qx, .buf qy, w r, w r2,
        .buf (List.replicate (n0 + len) 0), w (UInt32.ofNat n0), .buf (List.replicate len 0)]
    match res with
    | some (.int m, [_, _, ob, _]) =>
      if m.toNat != n0 + spec.length || (toU ob |>.drop n0 |>.take spec.length) != spec then bad := bad + 1
    | _ => bad := bad + 1
    words := words + spec.length
    lines := lines.push (s!"C {vx} {vy} {a} {b} {r} {r2} {n0} {qx.length} " ++ " ".intercalate (qx.map toString) ++ " "
      ++ " ".intercalate (qy.map toString) ++ s!" {spec.length} " ++ " ".intercalate (spec.map toString))
  -- member_at: slots with identities, some free (0), positions near and far
  for _ in [0:300] do
    let (n, g1) := g.next 12
    g := g1
    let n := n + 2
    let mut hx : List UInt32 := []
    let mut hy : List UInt32 := []
    let mut hid : List UInt32 := []
    for _ in [0:n] do
      let (x, h1) := g.next 30000
      let (y, h2) := h1.next 30000
      let (d, h3) := h2.next 5
      g := h3
      hx := hx ++ [UInt32.ofNat (300000 + x)]
      hy := hy ++ [UInt32.ofNat (300000 + y)]
      hid := hid ++ [UInt32.ofNat (if d == 0 then 0 else d)]
    let (vv, g2) := g.next n
    let (qq, g3) := g2.next n
    let (vidx, g4) := g3.next 5
    let (idx, g5) := g4.next 5
    g := g5
    let spec := memberSpec hx hy hid vv vidx qq idx
    let res := evalFunc_u32 10000 memberAt
      [.buf hx, .buf hy, .buf hid, w (UInt32.ofNat vv), w (UInt32.ofNat vidx), w (UInt32.ofNat qq), w (UInt32.ofNat idx)]
    match res with
    | some (.int m, _) => if UInt32.ofNat m.toNat != spec then bad := bad + 1
    | _ => bad := bad + 1
    lines := lines.push (s!"M {n} " ++ " ".intercalate (hx.map toString) ++ " " ++ " ".intercalate (hy.map toString) ++ " "
      ++ " ".intercalate (hid.map toString) ++ s!" {vv} {vidx} {qq} {idx} {spec}")
  IO.FS.writeFile out ("\n".intercalate lines.toList ++ "\n")
  IO.println s!"{lines.size} cases, {words} circle words: Trust-Lean's evaluator differs from the specification on {bad}"
  return (if bad == 0 then 0 else 1)
