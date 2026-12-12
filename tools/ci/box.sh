#!/usr/bin/env bash
# A clean ubuntu:24.04 box with host networking, as upstream's CI builds it:
# stock Ubuntu Server packages only, install.sh as root, build.sh as a normal
# user under the 10-minute limit. Usage: box.sh <entry-dir>
set -euo pipefail
ENTRY=$1
docker run -d --name box --network host --ulimit nofile=1000000:1000000 \
	-v "$ENTRY:/entry" ubuntu:24.04 sleep infinity
docker exec box bash -c 'export DEBIAN_FRONTEND=noninteractive; apt-get update -qq && apt-get install -y -qq --no-install-recommends ca-certificates curl wget git gnupg xz-utils python3 iproute2 procps sudo lsb-release >/dev/null'
docker exec box useradd -m -u "$(id -u)" -s /bin/bash entrant
t0=$(date +%s)
docker exec -w /entry -e DEBIAN_FRONTEND=noninteractive box bash ./install.sh
echo "install.sh: $(( $(date +%s) - t0 )) s"
t0=$(date +%s)
docker exec -u entrant -e HOME=/home/entrant -w /entry box timeout 600 bash ./build.sh
echo "build.sh: $(( $(date +%s) - t0 )) s"
test -f "$ENTRY/web/index.html"
