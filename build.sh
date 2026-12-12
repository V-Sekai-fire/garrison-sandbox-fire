#!/usr/bin/env bash
# Submission contract: builds the server from source as a normal user (10-minute limit).
# The toolchain is the flake's devshell: install.sh's on a clean box, or realised
# here as this user on a desk with Nix (tools/devshell.sh).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=tools/devshell.sh
source "$HERE/tools/devshell.sh"
devshell_load
cd "$HERE"
mkdir -p build
# -g and frame pointers: symbols and stacks for bpftrace/perf profiling (about 1% cost)
c++ -std=c++20 -O2 -g -fno-omit-frame-pointer -ffp-contract=off -Wall -o build/garrison-server server/src/*.cpp -lfdb_c -lpthread
