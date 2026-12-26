#!/bin/sh
# Luc Dion's GIME Twins at a pinned commit, for test_gime_twins: its
# tests/ hold reports from real CoCo 3s, one with a 1986 GIME and one with
# a 1987 (design.md §6 M23). The checkout goes in reference/gime-twins
# (gitignored), as build-xroar.sh's does; nothing of it is in the tree.
#
#   tools/gime/fetch-gime-twins.sh
#
# Re-run cmake afterwards.
set -eu
UPSTREAM="${GIME_TWINS_UPSTREAM:-https://github.com/Frozenbeefpie/gime-twins.git}"
PINNED=07539df91b411215a7b96cec3ad01cea99acabfb   # 0.2, 2026-12-25

root="$(cd "$(dirname "$0")/../.." && pwd)"
out="$root/reference/gime-twins"
if [ ! -d "$out/.git" ]; then
    mkdir -p "$(dirname "$out")"
    git clone -q "$UPSTREAM" "$out"
fi
if [ "$(git -C "$out" rev-parse HEAD)" != "$PINNED" ]; then
    git -C "$out" fetch -q origin || true
    git -C "$out" checkout -q "$PINNED"
fi
rev="$(git -C "$out" rev-parse HEAD)"
[ "$rev" = "$PINNED" ] || { echo "$out is at $rev, not $PINNED" >&2; exit 1; }
echo "GIME Twins: $out at 0.2 ($rev)"
