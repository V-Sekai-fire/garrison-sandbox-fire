#!/usr/bin/env bash
# A manual benchmark run on Fly.io at the official box's size, from the desk.
# Usage: tools/fly/bench.sh <ref> ramp [start step max]
#        tools/fly/bench.sh <ref> hold <count> [secs]
# Needs flyctl signed in. One performance-16x machine (16 dedicated vCPU,
# 32 GB) in app garrison-bench: the entry on 8 CPUs, the official bot on the
# other 8. The machine removes itself when the run ends; this script destroys
# it on any exit too, then checks that the app has no machines left.
set -euo pipefail
F=${FLYCTL:-flyctl}
command -v "$F" >/dev/null || F="$HOME/.fly/bin/flyctl"
APP=${APP:-garrison-bench} REGION=${REGION:-iad} SEED=${SEED:-42}
REF=${1:?ref} MODE=${2:?ramp or hold}
ENV=(--env "REF=$REF" --env "MODE=$MODE" --env "SEED=$SEED")
case "$MODE" in
ramp) ENV+=(--env "START=${3:-1000}" --env "STEP=${4:-1000}" --env "MAX=${5:-25000}") ;;
hold) ENV+=(--env "COUNT=${3:?count}" --env "SECS=${4:-300}") ;;
*) echo "mode: ramp or hold" >&2; exit 2 ;;
esac
HERE="$(cd "$(dirname "$0")" && pwd)"
NAME="bench-$(date +%Y%m%d-%H%M%S)"
mkdir -p out
LOG="out/fly-$NAME.log"
ID=
cleanup() {
	[ -n "$ID" ] && "$F" machine destroy "$ID" --app "$APP" --force >/dev/null 2>&1 || true
	left=$("$F" machine list --app "$APP" --json | python3 -c 'import json,sys; print(len(json.load(sys.stdin)))')
	echo "fly: machines left in $APP: $left"
	[ "$left" = 0 ] || echo "fly: WARNING: machines still exist; run: $F machine list --app $APP"
}
trap cleanup EXIT
"$F" apps list --json | grep -q "\"$APP\"" || "$F" apps create "$APP" --org personal
ID=$("$F" machine run ubuntu:24.04 --app "$APP" --region "$REGION" \
	--vm-size performance-16x --vm-memory 32768 --restart no --rm --name "$NAME" \
	--detach --file-local "/bench/inner.sh=$HERE/inner.sh" "${ENV[@]}" \
	-- bash /bench/inner.sh | grep -oE 'Machine ID: [0-9a-f]+' | cut -d' ' -f3)
[ -n "$ID" ] || { echo "fly: machine did not start"; exit 1; }
echo "fly: machine $ID ($NAME) in $REGION; log in $LOG"
started=$(date +%s)
# Follow the machine's log until the run reports done or FAILED.
"$F" logs --app "$APP" --machine "$ID" 2>&1 | sed -u 's/^.*\] //' | tee "$LOG" |
	awk '/bench: (done|FAILED)/ {print; exit} {print}'
mins=$(( ($(date +%s) - started + 59) / 60 ))
echo "fly: about $mins min of performance-16x (about \$$(python3 -c "print(round($mins/60*16*0.045835,2))") at iad prices)"
