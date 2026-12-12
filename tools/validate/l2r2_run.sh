#!/usr/bin/env bash
# Round 2 of L2 (CHANGELOG.md). Needs l2_commit built beside this script:
#   cc -O2 -o l2_commit l2_commit.c -lfdb_c -lpthread
d="$(dirname "$0")"
S="1 2 3 4 5 6 7 8"
echo "# L2.1"; for n in 2000 3000; do for s in $S; do "$d"/l2_commit $n $s 400 0; done; done
echo "# L2.1 planted"; for s in $S; do "$d"/l2_commit 2000 $s 20 1; done
echo "# L2.2"; for f in 0.5 0.25; do for s in $S; do "$d"/l2_commit 5000 $s 400 2 $f; done; done
echo "# L2.2 planted"; for s in $S; do "$d"/l2_commit 5000 $s 400 2 1; done
echo "# L2.3"; for k in 4 8; do for s in $S; do "$d"/l2_commit 5000 $s 400 3 $k; done; done
echo "# L2.3 planted"; for s in $S; do "$d"/l2_commit 5000 $s 400 3 1; done
echo DONE
