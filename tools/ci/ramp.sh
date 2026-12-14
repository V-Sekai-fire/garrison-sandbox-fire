#!/usr/bin/env bash
# The one ramp, shared by a desk run and CI. The official benchmark
# (tide-bot --mode ramp): add players a step at a time until a step fails, drop
# --half and judge once more; the highest held count is the score. It drives the
# frozen harness (the server you started with run.sh, and tide-bot); it adds no
# load logic of its own. CI's check.sh calls this with per-job --start/--step/
# --max; on a desk you call it the same way against your own run.sh server:
#   PORT=7400 HOTSPOT_SEED=42 bash run.sh &
#   bash tools/ci/ramp.sh target/release/tide-bot --port 7400 --seed 42 --terrain terrain.txt
# It writes ramp.json and prints the score; exit code is tide-bot's (0 valid,
# 2 invalid run, 3 load generator stalled).
#   ramp.sh <tide-bot> [opts]
#     --host H (127.0.0.1)  --port P (7000)  --seed S (42)  --terrain F (none)
#     --start N (1000)  --step N (1000)  --max N (9500, just past our 9,000/9,500 edge)
#     --step-secs S (60)  --window S (45 judged)  --half N (500; 0 = off)
#     --transport T (udp)  --out FILE (ramp.json)
set -uo pipefail
[ $# -ge 1 ] || { echo "usage: ramp.sh <tide-bot> [opts]  (see the header)" >&2; exit 2; }
BOT=$1; shift
HOST=127.0.0.1 PORT=7000 SEED=42 TERRAIN= START=1000 STEP=1000 MAX=9500 STEP_SECS=60 WINDOW=45 HALF=500 TRANSPORT=udp OUT=ramp.json
while [ $# -gt 0 ]; do case $1 in
	--host) HOST=$2;; --port) PORT=$2;; --seed) SEED=$2;; --terrain) TERRAIN=$2;;
	--start) START=$2;; --step) STEP=$2;; --max) MAX=$2;; --step-secs) STEP_SECS=$2;;
	--window) WINDOW=$2;; --half) HALF=$2;; --transport) TRANSPORT=$2;; --out) OUT=$2;;
	*) echo "ramp.sh: unknown $1" >&2; exit 2;; esac; shift 2; done
term=(); [ -n "$TERRAIN" ] && term=(--terrain "$TERRAIN")
"$BOT" --host "$HOST" --port "$PORT" --seed "$SEED" --transport "$TRANSPORT" "${term[@]}" \
	--mode ramp --start "$START" --step "$STEP" --max "$MAX" --step-secs "$STEP_SECS" --window "$WINDOW" --half "$HALF" \
	--out "$OUT"
rc=$?
score=$(grep -o '"score":[0-9]*' "$OUT" 2>/dev/null | head -1 | cut -d: -f2)
echo "RAMP score: ${score:-0} players"
exit "$rc"
