#!/usr/bin/env bash
# Export client/ (Godot 4.8, from the devshell) into the given directory as a
# single-threaded web build. The template comes from the devshell too
# (GODOT_WEB_TEMPLATE); Godot reads templates from its data dir, so a scratch
# XDG_DATA_HOME holds a copy. Usage: export.sh <out-dir>
set -euo pipefail
OUT=$(mkdir -p "$1" && cd "$1" && pwd)
HERE="$(cd "$(dirname "$0")" && pwd)"
: "${GODOT_WEB_TEMPLATE:?run inside the devshell}"
DATA=$(mktemp -d)
trap 'rm -rf "$DATA"' EXIT
mkdir -p "$DATA/godot/export_templates/4.8.stable"
cp "$GODOT_WEB_TEMPLATE" "$DATA/godot/export_templates/4.8.stable/web_nothreads_release.zip"
cd "$HERE/../../client"
XDG_DATA_HOME="$DATA" godot --headless --import >/dev/null 2>&1 || true
XDG_DATA_HOME="$DATA" godot --headless --export-release Web "$OUT/index.html"
