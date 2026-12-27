#!/usr/bin/env bash
# Build the MaterialCraft and TextureCraft desktop (PC) apps from the in-tree sources and stage them
# beside FM Engine in the ArtCraft Launcher layout:
#
#   tools/build-craft-apps.sh <suite-dir> [materialcraft|texturecraft|all]
#
#   <suite-dir>/MaterialCraft/materialcraft(.exe) materialcraft-cli(.exe) docs/...
#   <suite-dir>/TextureCraft/texturecraft(.exe)   texturecraft-cli(.exe)  docs/...
#
# Sources (git submodules, pinned to the latest stable releases, MIT OR Apache-2.0):
#   third_party/materialcraft  v0.5.0  c913d46dd0d04061be13b885212dc366e6a89123
#   third_party/texturecraft   v0.7.4  a9bcffc905db6ae3d9c421474ac21b5c3d692227
#   third_party/craft-fonts    c1db6d1a8ed772191241c3d185e2104be84d8691 (OFL fonts the UIs embed;
#                              MaterialCraft v0.5.0's release pin, a superset of TextureCraft's)
#
# Built exactly like the upstream stable releases (craft-common-actions release.yml):
#   cargo build --release --locked -p <app> -p <app>-cli
#   with CRAFT_FONTS_DIR + CRAFT_FONTS_REQUIRED=1, <APP>_BUILD_CHANNEL=stable, and on Windows a
#   static C runtime (+crt-static) so no Visual C++ redistributable is needed.
# TextureCraft finds materialcraft-cli in ../MaterialCraft by itself (link_cmds::materialcraft_tool).
#
# Needs: git, cargo (Rust stable), and on Linux the windowing/audio dev packages:
#   libxkbcommon-dev libwayland-dev libx11-dev libxrandr-dev libxi-dev libgl1-mesa-dev
#   libasound2-dev libdbus-1-dev pkg-config
set -euo pipefail

DEST="${1:-}"
WHICH="${2:-all}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
die() { echo "error: $*" >&2; exit 1; }
[ -n "$DEST" ] || die "usage: $0 <suite-dir> [materialcraft|texturecraft|all]"
case "$WHICH" in materialcraft|texturecraft|all) ;; *) die "unknown app '$WHICH'" ;; esac
command -v cargo >/dev/null || die "cargo not found (install Rust stable: https://rustup.rs)"
mkdir -p "$DEST"
DEST="$(cd "$DEST" && pwd)"

EXE=""
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) EXE=".exe" ;; esac
[ "${OS:-}" = "Windows_NT" ] && EXE=".exe"

FONTS="$ROOT/third_party/craft-fonts"
FONTS_COMMIT="c1db6d1a8ed772191241c3d185e2104be84d8691"
[ -e "$FONTS/.git" ] || die "third_party/craft-fonts is empty: run  git submodule update --init --depth 1 third_party/craft-fonts"
[ "$(git -C "$FONTS" rev-parse HEAD)" = "$FONTS_COMMIT" ] || die "third_party/craft-fonts is not at $FONTS_COMMIT"

build_one() {
  local app="$1" title="$2" commit="$3" tag="$4"
  local src="$ROOT/third_party/$app"
  local prefix
  prefix="$(echo "$app" | tr '[:lower:]' '[:upper:]')"
  [ -e "$src/.git" ] || die "third_party/$app is empty: run  git submodule update --init --depth 1 third_party/$app"
  local got
  got="$(git -C "$src" rev-parse HEAD)"
  [ "$got" = "$commit" ] || die "third_party/$app is at $got, expected $commit ($tag)"

  # Build output outside the submodule so its checkout stays pristine.
  local target_dir="${CARGO_TARGET_DIR_BASE:-$ROOT/build}/$app-target"
  echo "[FM Engine] building $title $tag ($commit) -> $target_dir"
  (
    cd "$src"
    export CARGO_TARGET_DIR="$target_dir"
    export CRAFT_FONTS_DIR="$FONTS" CRAFT_FONTS_REQUIRED=1
    export "${prefix}_BUILD_CHANNEL=stable" "${prefix}_BUILD_SHA=$commit"
    if [ -n "$EXE" ]; then
      # Same as packaging/windows/package.ps1: static CRT, no VC++ redistributable.
      export CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS="-C target-feature=+crt-static"
    fi
    cargo build --release --locked -p "$app" -p "$app-cli"
  )

  local out="$DEST/$title"
  rm -rf "$out"
  mkdir -p "$out/docs"
  cp "$target_dir/release/$app$EXE" "$target_dir/release/$app-cli$EXE" "$out/"
  for f in README.md LICENSE-MIT LICENSE-APACHE NOTICE ATTRIBUTION.md; do
    [ -f "$src/$f" ] && cp "$src/$f" "$out/docs/"
  done
  for ofl in "$FONTS"/fonts/*/OFL.txt; do
    [ -f "$ofl" ] && cp "$ofl" "$out/docs/OFL-$(basename "$(dirname "$ofl")").txt"
  done
  cat > "$out/docs/SOURCE.txt" <<EOF
$title $tag, built by FM Engine from https://github.com/storytold/$app at $commit
(third_party/$app in the FM Engine repository). Licence: MIT OR Apache-2.0 (see LICENSE-*).
Embedded fonts: https://github.com/storytold/craft-fonts at $FONTS_COMMIT (SIL OFL 1.1, OFL-*.txt).
"ArtCraft", "MaterialCraft" and "TextureCraft" are names of their authors; no trademark rights are granted.
EOF
  "$out/$app-cli$EXE" --version || die "$app-cli does not run"
  echo "[FM Engine] staged $out"
}

if [ "$WHICH" = all ] || [ "$WHICH" = materialcraft ]; then
  build_one materialcraft MaterialCraft c913d46dd0d04061be13b885212dc366e6a89123 v0.5.0
fi
if [ "$WHICH" = all ] || [ "$WHICH" = texturecraft ]; then
  build_one texturecraft TextureCraft a9bcffc905db6ae3d9c421474ac21b5c3d692227 v0.7.4
fi
