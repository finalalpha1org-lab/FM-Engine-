#!/usr/bin/env bash
# Fetches the official, prebuilt web builds of TextureCraft and MaterialCraft
# (ArtCraft, MIT OR Apache-2.0) from their GitHub releases, verifies the pinned
# SHA-256, and unpacks them into web-preview/craft/<app>/ where the FM editor
# embeds them (Materials workspace -> TextureCraft / MaterialCraft tabs).
#
# The bundles are 11-30 MB, so they are NOT committed: CI runs this script
# before publishing the editor, and local checkouts run it once.
#
#   tools/fetch-craft-web.sh            # both apps
#   tools/fetch-craft-web.sh texturecraft
#
# To update a pin: change VERSION and SHA256 below (the digest is shown by
#   gh api repos/storytold/<app>/releases/tags/<tag> --jq '.assets[].digest').
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="${FM_CRAFT_DEST:-$ROOT/web-preview/craft}"

#            app            repo                     tag      sha256 of <app>-web-<ver>.zip
PINS=(
  "texturecraft  storytold/texturecraft   0.7.4  a3e9927b5a2dd6300a9a847c2fddf391c42ce369cb29d1bd953a4c3f77eb7d58"
  "materialcraft storytold/materialcraft  0.5.0  fe7f3c7295f7ab709702c5c8f23beee7b68eafdf06e73d55208fc29d7fa57120"
)

want=("$@")
selected() {
  [ ${#want[@]} -eq 0 ] && return 0
  local a; for a in "${want[@]}"; do [ "$a" = "$1" ] && return 0; done; return 1
}

need() { command -v "$1" >/dev/null 2>&1 || { echo "error: '$1' is required" >&2; exit 1; }; }
need curl; need unzip
if command -v sha256sum >/dev/null 2>&1; then SHA="sha256sum"; else need shasum; SHA="shasum -a 256"; fi

mkdir -p "$DEST"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
manifest_entries=()

for pin in "${PINS[@]}"; do
  read -r app repo ver sha <<<"$pin"
  selected "$app" || continue
  zip="$app-web-$ver.zip"
  url="https://github.com/$repo/releases/download/v$ver/$zip"
  echo "== $app $ver"
  curl -fL --retry 3 --retry-delay 2 -o "$tmp/$zip" "$url"
  got="$($SHA "$tmp/$zip" | cut -d' ' -f1)"
  if [ "$got" != "$sha" ]; then
    echo "error: $zip sha256 mismatch: expected $sha, got $got" >&2
    exit 1
  fi
  rm -rf "${DEST:?}/$app" "$tmp/x"
  mkdir -p "$tmp/x"
  unzip -q "$tmp/$zip" -d "$tmp/x"
  # The zip holds one folder <app>-web-<ver>/ with index.html at its root.
  site="$(dirname "$(find "$tmp/x" -maxdepth 3 -name index.html -print -quit)")"
  [ -f "$site/index.html" ] || { echo "error: $zip has no index.html" >&2; exit 1; }
  if grep -Eq '(src|href)="/[^/]' "$site/index.html"; then
    echo "error: $zip index.html uses root-absolute URLs; it cannot be embedded under /craft/$app/" >&2
    exit 1
  fi
  mv "$site" "$DEST/$app"
  # Licence + attribution travel with the bundle (MIT OR Apache-2.0, NOTICE, ATTRIBUTION.md).
  for f in LICENSE-MIT LICENSE-APACHE NOTICE ATTRIBUTION.md; do
    curl -fsSL --retry 3 -o "$DEST/$app/$f" "https://raw.githubusercontent.com/$repo/v$ver/$f" \
      || echo "warning: could not fetch $f for $app (see https://github.com/$repo)" >&2
  done
  manifest_entries+=("\"$app\": {\"version\": \"$ver\", \"repo\": \"$repo\", \"sha256\": \"$sha\", \"entry\": \"$app/index.html\"}")
  echo "   -> $DEST/$app ($(du -sh "$DEST/$app" | cut -f1))"
done

# Merge with an existing manifest so fetching one app keeps the other.
python3 - "$DEST/manifest.json" "${manifest_entries[@]}" <<'PY'
import json, sys, os
path = sys.argv[1]
cur = {}
if os.path.exists(path):
    try: cur = json.load(open(path))
    except Exception: cur = {}
for e in sys.argv[2:]:
    cur.update(json.loads("{" + e + "}"))
json.dump(cur, open(path, "w"), indent=2, sort_keys=True)
print("manifest:", path, sorted(cur))
PY
