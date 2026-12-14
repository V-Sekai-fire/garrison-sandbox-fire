import GarrisonMorton
import GarrisonScan
import GarrisonRow
import GarrisonZRange

/-! Writes `server/src/morton2d_gen.{h,c}` (`GarrisonMorton.funcs`) and `server/src/scan_run_gen.{h,c}`
(`GarrisonScan.scanRun`, `GarrisonScan.scanRun2`) and `server/src/z_range_gen.{h,c}`
(`GarrisonZRange.funcs`), printed by
Trust-Lean's proved printer (`emitFile`). CI runs it and fails on any difference from the committed files.

    lake env lean --run Export.lean [out-dir]   (default ../src) -/

def main (args : List String) : IO Unit := do
  let dir := args.headD "../src"
  let (h, c) := TrustLean.emitFile "morton2d_gen" "V-Sekai-fire/trust-lean 39a6c26" GarrisonMorton.funcs
  IO.FS.writeFile (dir ++ "/morton2d_gen.h") h
  IO.FS.writeFile (dir ++ "/morton2d_gen.c") c
  let (h2, c2) := TrustLean.emitFile "scan_run_gen" "V-Sekai-fire/trust-lean 39a6c26" [GarrisonScan.scanRun, GarrisonScan.scanRun2]
  IO.FS.writeFile (dir ++ "/scan_run_gen.h") h2
  IO.FS.writeFile (dir ++ "/scan_run_gen.c") c2
  let (h3, c3) := TrustLean.emitFile "row_gen" "V-Sekai-fire/trust-lean 39a6c26" GarrisonRow.funcs
  IO.FS.writeFile (dir ++ "/row_gen.h") h3
  IO.FS.writeFile (dir ++ "/row_gen.c") c3
  let (h4, c4) := TrustLean.emitFile "z_range_gen" "V-Sekai-fire/trust-lean 39a6c26" GarrisonZRange.funcs
  IO.FS.writeFile (dir ++ "/z_range_gen.h") h4
  IO.FS.writeFile (dir ++ "/z_range_gen.c") c4
  IO.println s!"wrote {dir}/morton2d_gen.*, scan_run_gen.*, row_gen.* and z_range_gen.*"
