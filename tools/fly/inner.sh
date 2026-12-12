#!/usr/bin/env bash
# Runs inside the Fly bench machine (performance-16x, ubuntu:24.04), started by
# tools/fly/bench.sh. The entry gets the official box's share: CPUs 0-7, and its
# memory is sampled against 16 GB. The official tide-bot runs on CPUs 8-15.
# Env: REF (entry commit or branch), MODE (ramp|hold), SEED, START, STEP, MAX,
# COUNT, SECS, HARNESS_REF.
set -euo pipefail
: "${REF:?}" "${MODE:?}"
SEED=${SEED:-42} START=${START:-1000} STEP=${STEP:-1000} MAX=${MAX:-25000}
COUNT=${COUNT:-5000} SECS=${SECS:-300} HARNESS_REF=${HARNESS_REF:-main}
log() { echo "bench: $*"; }
fail() { echo "bench: FAILED $*"; exit 1; }
trap 'echo "bench: FAILED line $LINENO"' ERR
export DEBIAN_FRONTEND=noninteractive
log "machine: $(nproc) CPUs, $(free -g | awk '/Mem:/ {print $2}') GB, kernel $(uname -r)"

# 1. A clean box, as upstream's CI builds it (tools/ci/box.sh).
apt-get update -qq
apt-get install -y -qq --no-install-recommends ca-certificates curl wget git \
	gnupg xz-utils python3 iproute2 procps sudo lsb-release util-linux >/dev/null
useradd -m -s /bin/bash entrant
git clone -q https://github.com/V-Sekai-fire/garrison-sandbox-fire /entry
git -C /entry checkout -q "$REF" || fail "checkout $REF"
log "entry $(git -C /entry rev-parse --short HEAD) ($REF)"
chown -R entrant: /entry
t0=$(date +%s)
(cd /entry && bash ./install.sh) || fail install.sh
log "install.sh $(($(date +%s) - t0)) s"
t0=$(date +%s)
su entrant -c "cd /entry && timeout 600 bash ./build.sh" || fail build.sh
log "build.sh $(($(date +%s) - t0)) s"

# 2. The harness: the official bot and box tuning, after the entry is built.
apt-get install -y -qq --no-install-recommends build-essential pkg-config >/dev/null
curl -sSf https://sh.rustup.rs | sh -s -- -y -q --profile minimal >/dev/null
# shellcheck disable=SC1091
. "$HOME/.cargo/env"
git clone -q https://github.com/arjaythedev/mmo-server-challenge /harness
git -C /harness checkout -q "$HARNESS_REF"
(cd /harness && taskset -c 8-15 cargo build -q --release -p tide-bot) || fail tide-bot
bash /harness/ops/tune-linux.sh >/tmp/tune.log 2>&1 || log "tune-linux.sh: some settings refused (see below)"
grep -i -E "error|denied|cannot" /tmp/tune.log | head -5 || true
ulimit -n 1000000

# 3. The entry on CPUs 0-7, its memory sampled every 2 s.
taskset -c 0-7 su entrant -c "cd /entry && HOTSPOT_SEED=$SEED PORT=7000 exec bash ./run.sh" >/tmp/server.log 2>&1 &
SRV=$!
for _ in $(seq 1 30); do ss -uln | grep -q ':7000 ' && break; sleep 1; done
ss -uln | grep -q ':7000 ' || { tail -30 /tmp/server.log; fail "server did not bind in 30 s"; }
log "server bound"
(peak=0; while kill -0 $SRV 2>/dev/null; do
	kb=$(ps -u entrant -o rss= | awk '{s += $1} END {print s + 0}')
	[ "$kb" -gt "$peak" ] && peak=$kb && echo "$peak" >/tmp/peak_kb
	sleep 2
done) &

# 4. The official bot on CPUs 8-15.
BOT=(/harness/target/release/tide-bot --port 7000 --seed "$SEED" --transport udp
	--terrain /entry/terrain.txt --threads 8)
rc=0
if [ "$MODE" = ramp ]; then
	taskset -c 8-15 "${BOT[@]}" --mode ramp --start "$START" --step "$STEP" \
		--step-secs 60 --window 45 --max "$MAX" --out /tmp/ramp.json >/tmp/bot.log 2>&1 || rc=$?
else
	taskset -c 8-15 "${BOT[@]}" --mode hold --count "$COUNT" --secs "$SECS" \
		>/tmp/bot.log 2>&1 || rc=$?
fi
grep -E "^tick [0-9]+ \|" /tmp/server.log | tail -3 | cut -c1-400
tail -40 /tmp/bot.log
[ -f /tmp/ramp.json ] && cat /tmp/ramp.json
peak_gb=$(awk '{printf "%.2f", $1 / 1048576}' /tmp/peak_kb 2>/dev/null || echo "?")
log "entry peak memory ${peak_gb} GB (official box: 16 GB)"
kill "$SRV" 2>/dev/null || true
log "done: $MODE, bot exit $rc"
