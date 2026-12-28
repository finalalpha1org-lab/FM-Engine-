#!/usr/bin/env bash
# Checks the committed TextureCraft / MaterialCraft web builds (web-preview/craft/) against the
# official GitHub releases: downloads the pinned zips (SHA-256 verified by fetch-craft-web.sh)
# into a scratch folder and compares every file byte for byte, in both directions.
#
#   tools/verify-craft-web.sh
#
# Exit 0 = the committed builds are exactly the released ones (plus the same LICENSE/NOTICE/
# ATTRIBUTION files and manifest.json that fetch-craft-web.sh writes).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
COMMITTED="$ROOT/web-preview/craft"
[ -f "$COMMITTED/manifest.json" ] || { echo "error: $COMMITTED/manifest.json missing (the builds are not committed)" >&2; exit 1; }
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
FM_CRAFT_DEST="$tmp/craft" bash "$ROOT/tools/fetch-craft-web.sh" --force
python3 - "$COMMITTED/manifest.json" "$tmp/craft/manifest.json" <<'PY'
import json, sys
a, b = (json.load(open(p)) for p in sys.argv[1:3])
if a != b:
    print("::error::web-preview/craft/manifest.json differs from the release pins:\n", json.dumps(a, indent=1), "\n", json.dumps(b, indent=1))
    sys.exit(1)
PY
if ! diff -r "$COMMITTED" "$tmp/craft" > "$tmp/diff.txt"; then
  echo "::error::web-preview/craft differs from the official release builds"
  head -50 "$tmp/diff.txt"
  exit 1
fi
n=$(find "$COMMITTED" -type f | wc -l)
echo "OK: web-preview/craft ($n files, $(du -sh "$COMMITTED" | cut -f1)) is identical to the official releases:"
cat "$COMMITTED/manifest.json"
