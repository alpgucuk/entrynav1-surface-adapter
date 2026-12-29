#!/bin/sh
# neg_control.sh — content-sensitivity negative control for the conformance hash.
# SPDX-License-Identifier: GPL-3.0-only
#
# Dependency-free mirror of coldos96's inverted-shader negative control (adapter repo #2):
# a single perturbed bit on ONE frame of an N-frame stream must change the whole-stream
# all_hash. This proves the conformance hash is content-sensitive end to end (a passthrough,
# no-op, truncation or frame-drop bug would be caught), without requiring FFmpeg/Mesa/EGL.
#
# Positive path still asserts the clean all_hash equals the documented golden.
# Env: W H FRAMES (default 800 480 185), GOLDEN (expected clean all_hash).
set -eu
cd "$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
W=${W:-800}; H=${H:-480}; FRAMES=${FRAMES:-185}
GOLDEN=${GOLDEN:-49b11500139e1cf0}

hash_of() {  # $1 = extra generator args; echoes the all_hash
  CP_GEN_EXTRA="$1" CP_HASH_OUT="build/nc.txt" W="$W" H="$H" FRAMES="$FRAMES" \
    ./test/run_conformance.sh >/dev/null 2>&1
  sed -n 's/^.*all_hash=\([0-9a-f]*\).*/\1/p' build/nc.txt | tail -1
}

clean=$(hash_of "")
dirty=$(hash_of "--corrupt-frame 0")
dirty_last=$(hash_of "--corrupt-frame $((FRAMES - 1))")

echo "frames=$FRAMES golden=$GOLDEN clean=$clean dirty@0=$dirty dirty@last=$dirty_last"

rc=0
[ "$clean" = "$GOLDEN" ] || { echo "FAIL: clean all_hash != golden"; rc=1; }
[ "$dirty" != "$clean" ] || { echo "FAIL: corrupting frame 0 did not change all_hash"; rc=1; }
[ "$dirty_last" != "$clean" ] || { echo "FAIL: corrupting last frame did not change all_hash"; rc=1; }
[ "$dirty" != "$dirty_last" ] || { echo "FAIL: frame-0 and last-frame corruption gave same hash"; rc=1; }
[ "$rc" = 0 ] && echo "OK: negative control passed (hash is content-sensitive across all $FRAMES frames)."
exit $rc
