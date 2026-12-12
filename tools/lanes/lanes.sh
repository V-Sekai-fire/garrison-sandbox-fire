#!/usr/bin/env bash
# The fault lanes: control, gold, fuzz, planted. Each is the minimal valid check
# (200 players, 65 s, seed 1) against the server in container gramp, with --audit 20.
BOT=$HOME/src/mmo-server-challenge/target/release/tide-bot
OUT=/tmp/ramp/lanes; mkdir -p $OUT
LANES=${LANES:-control gold fuzz planted release} # run a subset: LANES="fuzz30" lanes.sh
lane() { # name, server flags, rule
	local name=$1 flags=$2 rule=$3
	case " $LANES " in *" $name "*) ;; *) return ;; esac
	podman exec gramp bash -c 'pkill -u u -x garrison-server; pkill -u u -x fdbserver; sleep 1; rm -rf /tmp/garrison-fdb.*'
	podman exec gramp sed -i "s|--cluster \"\$CF\" --t0 \"\$T0\"[^&]*&|--cluster \"\$CF\" --t0 \"\$T0\" --threads 4 --audit 20 $flags \&|" /work/run.sh
	podman exec -d gramp su u -c "cd /work && PORT=7400 HOTSPOT_SEED=1 taskset -c 0-7 bash run.sh > /work/lane-$name.log 2>&1"
	for i in $(seq 1 40); do ss -uln | grep -q ':7400 ' && break; sleep 1; done
	taskset -c 8-15 $BOT --port 7400 --ports 16 --seed 1 --bot-seed 1 --mode check --secs 65 --terrain /tmp/ramp/terrain.txt > $OUT/bot-$name.log 2>&1
	podman exec gramp cat /work/lane-$name.log > $OUT/server-$name.log
	local verdict=$(grep -oE "CONFORMANT|NOT CONFORMANT" $OUT/bot-$name.log | head -1)
	local exact=$(grep -E "FAIL +(positions exact|movement exact|move acks|USE balances exact|layer switches|terrain respected)" $OUT/bot-$name.log | wc -l)
	local last=$(grep -E "^tick [0-9]+ \|" $OUT/server-$name.log | tail -1)
	local r=$(echo "$last" | grep -oE "retries [0-9]+" | cut -d' ' -f2) g=$(echo "$last" | grep -oE "gave-up [0-9]+" | cut -d' ' -f2)
	local inj=$(echo "$last" | grep -oE "injected [0-9]+" | cut -d' ' -f2) bad=$(echo "$last" | grep -oE "audit [0-9]+/[0-9]+" | cut -d' ' -f2) sk=$(echo "$last" | grep -oE "skipped [0-9]+" | cut -d' ' -f2)
	local lo=$(echo "$last" | grep -oE "lost [0-9]+" | cut -d' ' -f2) st=$(echo "$last" | grep -oE "stale [0-9]+" | cut -d' ' -f2)
	local cr=$(echo "$last" | grep -oE "crossings [0-9]+" | cut -d' ' -f2) ke=$(echo "$last" | grep -oE "kept [0-9]+" | cut -d' ' -f2) re=$(echo "$last" | grep -oE "released [0-9]+" | cut -d' ' -f2)
	local ok=$(L=$lo T=$st C=$cr S=$sk R=$r G=$g I=$inj B=${bad%%/*} N=${bad##*/} V="$verdict" X=$exact bash -c "$rule" && echo SUCCESS || echo FAILURE)
	echo "$name | flags: $flags | bot: $verdict, exact-check failures $exact | retries $r gave-up $g injected $inj | audit bad/checked $bad | skipped ticks $sk | braid: crossings $cr kept $ke released $re lost $lo stale $st | lane: $ok"
}
lane control "" '[ "$V" = CONFORMANT ] && [ "$R" = 0 ] && [ "$B" = 0 ] && [ "$N" -gt 0 ] && [ "$S" = 0 ] && [ "$C" -gt 0 ] && [ "$L" = 0 ] && [ "$T" = 0 ]'
lane gold "--inject-fail 50" '[ "$V" = CONFORMANT ] && [ "$I" -gt 0 ] && [ "$R" -ge "$I" ] && [ "$B" = 0 ] && [ "$L" = 0 ] && [ "$T" = 0 ]'
# fuzz explores the failure space; it is not a gate. It reports, and fails only on a bad block.
lane fuzz "--buggify 5" '[ "$B" = 0 ] && [ "$L" = 0 ] && [ "$T" = 0 ]'
lane planted "--buggify 5 --no-retry 1 --send-on-failure 1" '[ "$B" -gt 0 ]'
# release: a source drops a crossing player before its destination is confirmed; the audit must see a player lost
lane release "--buggify 5 --no-retry 1 --early-release 1" '[ "$L" -gt 0 ]'
