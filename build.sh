#!/usr/bin/env bash
# Submission contract: builds the server from source as a normal user (10-minute limit).
# The toolchain is the flake's devshell, realised by install.sh.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ENV=/opt/garrison/devshell.sh
[ -f "$ENV" ] || { echo "build.sh: $ENV is missing; run install.sh as root first" >&2; exit 1; }
set +u
# shellcheck disable=SC1090
source "$ENV"
set -u
cd "$HERE"
mkdir -p build
# -g and frame pointers: symbols and stacks for bpftrace/perf profiling (about 1% cost)
# build.sh runs on the scoring box itself (CORE.md), so the code is built for that CPU (Ice Lake there):
# -march=native. -ffp-contract=off keeps float math unfused, so movement stays exact against the bots' f32.
MARCH=${GARRISON_MARCH:--march=native}
# morton2d_gen.c is generated from Lean (server/lean, Trust-Lean): compiled as C11, as it was proved against
cc -std=c11 -O2 $MARCH -g -fno-omit-frame-pointer -Wall -Werror -c server/src/morton2d_gen.c -o build/morton2d_gen.o
cc -std=c11 -O2 $MARCH -g -fno-omit-frame-pointer -Wall -Werror -c server/src/scan_run_gen.c -o build/scan_run_gen.o
c++ -std=c++20 -O2 $MARCH -g -fno-omit-frame-pointer -ffp-contract=off -Wall -o build/garrison-server server/src/*.cpp build/morton2d_gen.o build/scan_run_gen.o -lfdb_c -lpthread
