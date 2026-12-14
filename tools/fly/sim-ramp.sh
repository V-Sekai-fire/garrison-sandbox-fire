#!/usr/bin/env bash
# Run the challenge ramp against the server on the in-memory SimFdb driver (--sim 1), no FoundationDB cluster: it
# isolates the game tick and fan-out from FDB, and runs anywhere (no fdbserver). Raises the open-file limit to the
# challenge's level (ops/tune-linux.sh sets NOFILE=1,000,000 so the test is about simulation and fan-out, not
# socket limits); the bot opens a socket a player, so the default soft limit of 1024 otherwise caps the load near
# 1,005 -- an environment limit, not the server. The server and the load generator share this box, so the ceiling
# is whichever saturates first; a VOID "load generator overloaded" means the bot, not the server.
# Usage: tools/fly/sim-ramp.sh [start step step_secs max port seed]
set -uo pipefail
HERE="$(cd "$(dirname "$0")/../.." && pwd)"; cd "$HERE"
START="${1:-2000}"; STEP="${2:-2000}"; SECS="${3:-30}"; MAX="${4:-12000}"; PORT="${5:-7500}"; SEED="${6:-42}"
ulimit -n "$(ulimit -Hn)" 2>/dev/null || true
echo "sim-ramp: --sim 1, ulimit -n $(ulimit -Sn), ramp $START..$MAX step $STEP/${SECS}s on port $PORT seed $SEED"
L="$(mktemp)"; B="$(mktemp)"
cleanup(){ for n in garrison-server tide-bot; do for p in $(pgrep -x "$n"); do kill -TERM "$p" 2>/dev/null; done; done; }
trap cleanup EXIT
T0=$(date +%s%N)
setsid env HOTSPOT_SEED="$SEED" build/garrison-server --sim 1 --port "$PORT" --ports 16 --terrain terrain.txt \
	--data data --cluster "" --t0 "$T0" --frames-wait 0 --warm-until 0 --bind-by 0 >"$L" 2>&1 &
for i in $(seq 1 20); do grep -aq 'garrison server' "$L" && break; sleep 1; done
sleep 2
./target/release/tide-bot --port "$PORT" --ports 16 --seed "$SEED" --terrain terrain.txt \
	--mode ramp --start "$START" --step "$STEP" --step-secs "$SECS" --window "$((SECS<40?SECS-10:30))" --max "$MAX" \
	2>&1 | tee "$B" | grep -iE 'players \||SCORE'
echo "server log: $L"
