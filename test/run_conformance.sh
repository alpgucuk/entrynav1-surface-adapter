#!/bin/sh
# run_conformance.sh — 800x480 cross-implementation conformance flow.
# SPDX-License-Identifier: GPL-3.0-only
#
# Pipes the deterministic cp_testgen signal through the REAL adapter plugin seam into the
# hashing plugin, and writes a manifest both sides can compare (frame count, per-frame
# pixel hash, stride, colour format). Run the SAME flow against a partner adapter by
# pointing CP_ADAPTER_PLUGIN at that adapter's .so (it must export cp_surface_sink_plugin,
# or wrap the partner path behind the hash plugin — see CONFORMANCE.md).
#
# Env:
#   W, H, FRAMES   geometry / frame count (default 800 480 30)
#   SHLIB          shared-lib extension (dylib on macOS, so on Linux; auto-detected)
#   CP_HASH_OUT    manifest path (default build/manifest.txt)
set -eu
cd "$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"

W=${W:-800}; H=${H:-480}; FRAMES=${FRAMES:-30}
if [ -z "${SHLIB:-}" ]; then
  case "$(uname -s)" in Darwin) SHLIB=dylib;; *) SHLIB=so;; esac
fi
OUT=build
ADAPTER=$OUT/cp_ilm_adapter
GEN=$OUT/cp_testgen
# Default sink is our hashing plugin. Set CP_ADAPTER_PLUGIN to a partner .so that either
# exports cp_surface_sink_plugin directly, or forwards frames to cp_hash_plugin.
PLUGIN=${CP_ADAPTER_PLUGIN:-$OUT/cp_hash_plugin.$SHLIB}
CP_HASH_OUT=${CP_HASH_OUT:-$OUT/manifest.txt}
export CP_HASH_OUT

for f in "$ADAPTER" "$GEN" "$PLUGIN"; do
  [ -e "$f" ] || { echo "missing $f — run 'make' first (or fix CP_ADAPTER_PLUGIN)" >&2; exit 1; }
done

echo "== conformance: ${W}x${H} RGBA8888, ${FRAMES} frame(s) =="
echo "generator -> cp_ilm_adapter(--backend external) -> $PLUGIN -> $CP_HASH_OUT"

"$GEN" --width "$W" --height "$H" --frames "$FRAMES" ${CP_GEN_EXTRA:-} \
  | "$ADAPTER" --source - --width "$W" --height "$H" \
               --backend external --adapter "$PLUGIN" --frames "$FRAMES" \
  >/dev/null

echo "--- manifest ($CP_HASH_OUT) ---"
cat "$CP_HASH_OUT"
echo "--- summary ---"
grep '^frames=' "$CP_HASH_OUT" || true

# Exact-count assertion: --frames is a CAP in the adapter, so the runner verifies the
# manifest actually recorded the expected number of frames (catches short/under-delivered
# streams that the adapter, by design, treats as a clean end).
got=$(sed -n 's/^frames=\([0-9][0-9]*\).*/\1/p' "$CP_HASH_OUT")
if [ "$got" != "$FRAMES" ]; then
  echo "CONFORMANCE FAIL: expected $FRAMES frame(s), manifest recorded '${got:-none}'" >&2
  exit 1
fi
echo "OK: manifest recorded exactly $FRAMES frame(s)."
echo "Compare this manifest with the partner adapter's manifest for the same W/H/FRAMES."
