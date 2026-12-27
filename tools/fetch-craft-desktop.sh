#!/usr/bin/env bash
# Fetches the official prebuilt pure-Rust desktop releases of TextureCraft and
# MaterialCraft (ArtCraft, MIT OR Apache-2.0) and verifies SHA-256 against the
# release SHA256SUMS.txt. Used by desktop CI and local PC builds alongside the
# native C++ engine/material/MaterialGraphEngine.h implementation.
#
#   tools/fetch-craft-desktop.sh linux-x86_64
#   tools/fetch-craft-desktop.sh windows-x64
#   tools/fetch-craft-desktop.sh macos-universal
set -euo pipefail

PLATFORM="${1:-linux-x86_64}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="${FM_CRAFT_DESKTOP_DEST:-$ROOT/dist/craft/$PLATFORM}"

APPS=(
  "texturecraft  storytold/texturecraft   0.7.4"
  "materialcraft storytold/materialcraft  0.5.0"
)

asset_for() {
  local app="$1" ver="$2" plat="$3"
  case "$plat" in
    linux-x86_64)    echo "${app}-${ver}-linux-x86_64.tar.gz" ;;
    linux-aarch64)   echo "${app}-${ver}-linux-aarch64.tar.gz" ;;
    windows-x64)     echo "${app}-${ver}-windows-x64-portable.zip" ;;
    windows-arm64)   echo "${app}-${ver}-windows-arm64-portable.zip" ;;
    macos-universal) echo "${app}-${ver}-macos-universal.dmg" ;;
    *) echo "error: unsupported platform '$plat'" >&2; exit 1 ;;
  esac
}

command -v curl >/dev/null 2>&1 || { echo "error: curl is required" >&2; exit 1; }
if command -v sha256sum >/dev/null 2>&1; then SHA="sha256sum"; else SHA="shasum -a 256"; fi

mkdir -p "$DEST"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT

for row in "${APPS[@]}"; do
  read -r app repo ver <<<"$row"
  asset="$(asset_for "$app" "$ver" "$PLATFORM")"
  base="https://github.com/$repo/releases/download/v$ver"
  echo "== $app $ver ($asset)"
  curl -fL --retry 3 --retry-delay 2 -o "$tmp/$asset" "$base/$asset"
  curl -fsSL --retry 3 -o "$tmp/${app}_SHA256SUMS.txt" "$base/SHA256SUMS.txt"
  expected="$(grep -E "[[:space:]]\*?${asset}\$" "$tmp/${app}_SHA256SUMS.txt" | awk '{print $1}' | head -n 1)"
  if [ -z "$expected" ]; then
    echo "error: checksum entry for $asset not found in SHA256SUMS.txt" >&2
    exit 1
  fi
  actual="$($SHA "$tmp/$asset" | awk '{print $1}')"
  if [ "$actual" != "$expected" ]; then
    echo "error: $asset sha256 mismatch: expected $expected, got $actual" >&2
    exit 1
  fi
  rm -rf "${DEST:?}/$app"
  mkdir -p "$DEST/$app"
  case "$asset" in
    *.tar.gz) tar -xzf "$tmp/$asset" -C "$DEST/$app" ;;
    *.zip)    unzip -q "$tmp/$asset" -d "$DEST/$app" ;;
    *.dmg)    cp "$tmp/$asset" "$DEST/$app/" ;;
  esac
  for f in LICENSE-MIT LICENSE-APACHE NOTICE ATTRIBUTION.md; do
    curl -fsSL --retry 3 -o "$DEST/$app/$f" "https://raw.githubusercontent.com/$repo/v$ver/$f" || true
  done
  echo "   -> $DEST/$app (verified)"
done
