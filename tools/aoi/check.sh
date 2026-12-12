#!/usr/bin/env bash
# The phased far-band scan, checked with vsrel against the visibility rules
# (docs/CORE.md): every run of one viewer and one other player over 6 ticks, in
# 32 cases (phase, band at tick 0, visible before it). Answers are runs that
# break a rule. Usage: check.sh <dir>, where tools/braid/build.sh <dir> built
# vsrel_to_json, vkrc and vkr_native.
set -eu
B=$1; D=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d)
DUES=("[#'y, #'n, #'n, #'n, #'y, #'n]" "[#'n, #'n, #'n, #'y, #'n, #'n]" "[#'n, #'n, #'y, #'n, #'n, #'n]" "[#'n, #'y, #'n, #'n, #'n, #'y]")
# total <step part>: the answers over every case, or "incomplete" if a case ran out of heap
total() {
	local n=0 c=0
	for p in 0 1 2 3; do for s in n f k o; do for v in in out; do
		f="$W/$1-$p$s$v"
		{ cat "$D/$1.part"; sed -e "s/@DUES@/${DUES[$p]}/" -e "s/@START@/#'$s/" -e "s/@VIS0@/#'$v/" "$D/common.part"; } >"$f.vsrel"
		"$B/vsrel_to_json" "$f.vsrel" "$f.json" && "$B/vkrc" "$f.json" "$f.vkr"
		"$B/vkr_native" "$f.vkr" >"$f.out" 2>&1 || true
		grep -q '^!' "$f.out" && { echo "incomplete ($p$s$v: $(grep -m1 '^!' "$f.out"))"; return; }
		n=$((n + $(grep -c '^--$' "$f.out" || true))); c=$((c + 1))
	done; done; done
	echo "$n"
}
fail=0
expect() { local got; got=$(total "$1"); if [ "$got" = "$2" ]; then echo "ok   $1: $got"; else echo "FAIL $1: $got, want $2"; fail=1; fi; }
caught() { local got; got=$(total "$1"); if [[ "$got" =~ ^[0-9]+$ ]] && [ "$got" -gt 0 ]; then echo "ok   $1: $got (caught)"; else echo "FAIL $1: $got, want > 0"; fail=1; fi; }
expect step_full 0   # control: today's full scan breaks no rule
expect step_phased 0 # the phased scan breaks no rule
# planted lanes, one a rule: each must be caught
caught step_planted_near       # within 50, not sent every tick
caught step_planted_send_beyond # a position beyond 155
caught step_planted_quiet      # a visible far player not sent at 5 Hz
caught step_planted_no_enter   # within 150, never entering
caught step_planted_no_leave   # beyond 155, never leaving
# Sub-sims cut by Morton (Z-order) code against row-major strips, 4x4 cells:
# adjacent pairs straddling two sub-sims (fewer: more locality, fewer contacts).
one() { "$B/vsrel_to_json" "$D/$1.vsrel" "$W/$1.json" && "$B/vkrc" "$W/$1.json" "$W/$1.vkr"
	"$B/vkr_native" "$W/$1.vkr" >"$W/$1.out" 2>&1 || true
	if grep -q '^!' "$W/$1.out"; then echo incomplete; else grep -c '^--$' "$W/$1.out" || true; fi; }
fixed() { local got; got=$(one "$1"); if [ "$got" = "$2" ]; then echo "ok   $1: $got"; else echo "FAIL $1: $got, want $2"; fail=1; fi; }
fixed adjacent_all 84    # control: a 4x4 grid has 84 ordered adjacent pairs
fixed boundary_rows 60   # row-major strips (the server today)
fixed boundary_morton 36 # Morton quadrants
# Ring halos: a sub-sim reads its inner halo (0-50 units past its border) every
# tick and the due quarter of its outer halo (50-155); the pairs it would miss.
fixed halo_inner50 0           # an inner halo 50 wide misses nothing
fixed halo_planted_inner25 15  # planted: 25 wide misses 15 (5 + 4 + 3 + 2 + 1)
# Move and view across two sub-sims: orders, and views at the wrong tick.
fixed order_barrier 8          # a barrier between moving and viewing: 8 orders
fixed order_barrier_wrong 0    # none reads a neighbour at the wrong tick
fixed order_ahead 20           # planted: sub-sims run ahead: 20 orders
fixed order_ahead_wrong 12     # 12 of them read a neighbour at the wrong tick
# Halos as boxes in Morton form: a box read as Morton intervals (quadtree
# nodes inside it; nodes that stick out split), 4x4 cells, all 100 boxes.
fixed box_area 400             # control: (box, cell) pairs in the boxes
fixed box_covered 400          # the intervals cover every cell of every box
fixed box_extra 0              # and no cell outside it
fixed box_planted_extra 384    # planted: partial nodes emitted whole
# A sub-sim owns a contiguous Morton range; its halo is the range's bounding
# box grown by the view radius (one cell at this scale).
fixed halo_box_regions 136     # control: every range gets a halo box
fixed halo_box_margin1 0       # no viewer's neighbour falls outside it
fixed halo_box_planted_margin0 612 # planted: the box not grown misses 612
exit $fail
