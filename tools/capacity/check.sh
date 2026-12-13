#!/usr/bin/env bash
# The capacity model (docs/capacity-inventory.md), run in vsrel in pieces: the
# runtime's heap is fixed and a KHR loop keeps about 262 words an iteration, so
# each viewer radius is its own program. Usage: check.sh <dir> [aim radius],
# where <dir> holds vsrel_to_json, vkrc and vkr_native (nix build .#vsrel: bin/).
# With no radius: the bots' 300 must reproduce the leaders and the planted 150
# must not. Any piece that prints a `!` line makes the run incomplete: FAIL.
set -eu
B=$1; D=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
STEP=10
piece() { # piece <name> <sed args...>: the program's output, or exit 3 if incomplete
	local n=$1; shift
	sed "$@" "$D/$n.part" >"$W/$n.vsrel"
	"$B/vsrel_to_json" "$W/$n.vsrel" "$W/$n.json" && "$B/vkrc" "$W/$n.json" "$W/$n.vkr"
	"$B/vkr_native" "$W/$n.vkr" >"$W/$n.out" 2>&1 || true
	if grep -q '^!' "$W/$n.out"; then echo "incomplete: $n: $(grep -m1 '^!' "$W/$n.out")" >&2; return 3; fi
	grep -v -e '^$' -e '^--$' "$W/$n.out"
}
model() { # model <aim>: EDGE, LEADER, CEILING and CENSUS lines
	local aim=$1 vx l p nf ff views=""
	l=$(piece lattice -e "s/@AIM@/$aim/g" -e "s/@STEP@/$STEP/g") || return 3
	read -r _ p nf ff <<<"$l"
	for ((vx = STEP / 2; vx < aim; vx += STEP)); do
		read -r _ _ ni fi <<<"$(piece viewer -e "s/@AIM@/$aim/g" -e "s/@STEP@/$STEP/g" -e "s/@VX@/$vx/g")" || return 3
		views+="  sa := add(sa, mul($vx, add(mul(20, $ni), mul(5, $fi))))\\n  sw := add(sw, $vx)\\n"
	done
	piece wire -e "s/@P@/$p/" -e "s/@NF@/$nf/" -e "s/@FF@/$ff/" -e "s/^@VIEWERS@\$/$views/"
}
# judge <lines>: every leader within 15% of the model (set after the first run
# showed chasers in transit put measured leaders 4-6% under a full disc).
judge() {
	local name n pred meas k=0
	while read -r _ name n pred meas; do
		k=$((k + 1))
		[ "$pred" -gt 0 ] && [ "$((meas * 100))" -ge "$((pred * 85))" ] && [ "$((meas * 100))" -le "$((pred * 115))" ] ||
			{ echo "  $name: measured $meas, model $pred"; return 1; }
	done < <(grep "^LEADER" <<<"$1")
	[ "$k" -eq 3 ] || { echo "  $k leaders, want 3"; return 1; }
}
if [ $# -ge 2 ]; then model "$2"; exit; fi
fail=0
out=$(model 300) || { echo "FAIL model 300: incomplete"; exit 1; }
echo "$out"
if judge "$out"; then echo "ok   model 300 reproduces the leaders"; else echo "FAIL model 300"; fail=1; fi
planted=$(model 150) || { echo "FAIL planted 150: incomplete"; exit 1; }
if judge "$planted" >/dev/null; then echo "FAIL planted aim 150 passed"; fail=1; else echo "ok   planted aim 150 caught"; fi
exit $fail
