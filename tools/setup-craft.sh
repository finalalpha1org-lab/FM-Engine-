#!/usr/bin/env bash
# One command: the real TextureCraft / MaterialCraft source in third_party/ (+ optional PC app build).
#
#   tools/setup-craft.sh            source (git submodules at the release pins) + web builds check
#   tools/setup-craft.sh --native   also compile the PC apps from source (needs Rust/cargo);
#                                   output in build/suite/{MaterialCraft,TextureCraft}/,
#                                   full log in build/craft-build.log
#
# On Windows run it from Git Bash. The official web builds are already committed in
# web-preview/craft/, so the editor's Texture Paint / Material Nodes tabs work without this script.
#
# Pins (= tools/build-craft-apps.sh, the submodules in .gitmodules):
#   texturecraft  v0.7.4  a9bcffc905db6ae3d9c421474ac21b5c3d692227
#   materialcraft v0.5.0  c913d46dd0d04061be13b885212dc366e6a89123
#   craft-fonts           c1db6d1a8ed772191241c3d185e2104be84d8691
set -euo pipefail
cd "$(dirname "$0")/.."

get() { # name commit
  local d=third_party/$1
  if [ -e "$d/.git" ]; then
    echo "== $d present ($(git -C "$d" rev-parse --short HEAD 2>/dev/null || echo '?'))"
    return 0
  fi
  if [ -d .git ] && git config -f .gitmodules --get "submodule.$d.path" >/dev/null 2>&1; then
    # A git checkout: fill the submodule at the commit the repository pins.
    echo "== $d: git submodule update"
    git submodule update --init --depth 1 -- "$d"
  else
    # A source zip without git metadata: shallow-fetch the pinned commit.
    echo "== $d: fetching storytold/$1 @ ${2:0:12}"
    mkdir -p "$d"
    git init -q "$d"
    git -C "$d" fetch -q --depth 1 "https://github.com/storytold/$1.git" "$2"
    git -C "$d" checkout -q FETCH_HEAD
  fi
  local have
  have="$(git -C "$d" rev-parse HEAD)"
  [ "$have" = "$2" ] || echo "warning: $d is at $have, the release pin is $2" >&2
}

get texturecraft  a9bcffc905db6ae3d9c421474ac21b5c3d692227
get materialcraft c913d46dd0d04061be13b885212dc366e6a89123
get craft-fonts   c1db6d1a8ed772191241c3d185e2104be84d8691

# Web builds: committed; this only downloads when they are missing or at another pin.
bash tools/fetch-craft-web.sh

if [ "${1:-}" = "--native" ]; then
  mkdir -p build
  set -o pipefail
  if bash tools/build-craft-apps.sh build/suite all 2>&1 | tee build/craft-build.log; then
    echo "PC apps built: build/suite/MaterialCraft, build/suite/TextureCraft (log: build/craft-build.log)"
  else
    echo "error: the PC app build failed; the full log is build/craft-build.log" >&2
    exit 1
  fi
fi
