#!/usr/bin/env bash
# Build an FM <-> ArtCraft bridge from the app's in-tree source (third_party/<app>, pinned tag):
#
#   tools/build-craft-bridge.sh materialcraft web|native|test
#   tools/build-craft-bridge.sh texturecraft  web|native|test
#
#   web     -> web-preview/wasm/<app>/{fm_<app>.js, fm_<app>_bg.wasm, manifest.json, licences}
#   native  -> build/<app>-bridge/{libfm_<app>_bridge.a, include/fm_<app>.h}
#   test    -> cargo test of the bridge crate (native)
#
# The bridge crate (tools/<app>-bridge) is compiled *inside* the app's workspace so it uses the
# app's own Cargo.lock, [patch.crates-io] overrides and release profiles.
#
# Needs: git, tar, python3, cargo (stable; the apps use edition 2024), and for `web` the
# wasm32-unknown-unknown target plus wasm-bindgen-cli matching the app's Cargo.lock.
set -euo pipefail

APP="${1:-}"
MODE="${2:-web}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

die() { echo "error: $*" >&2; exit 1; }

case "$APP" in
  materialcraft)
    TAG="${MC_TAG:-v0.5.0}"
    COMMIT="${MC_COMMIT:-c913d46dd0d04061be13b885212dc366e6a89123}"   # v0.5.0 (same as the embedded web app)
    SRC="${MC_SRC:-$ROOT/build/materialcraft-src}"
    ;;
  texturecraft)
    TAG="${TC_TAG:-v0.7.4}"
    COMMIT="${TC_COMMIT:-a9bcffc905db6ae3d9c421474ac21b5c3d692227}"   # v0.7.4 (same as the embedded web app)
    SRC="${TC_SRC:-$ROOT/build/texturecraft-src}"
    ;;
  *) die "usage: $0 materialcraft|texturecraft web|native|test" ;;
esac
case "$MODE" in web|native|test) ;; *) die "usage: $0 $APP web|native|test" ;; esac

CRATE="fm-$APP-bridge"
LIB="fm_${APP}_bridge"
OUTNAME="fm_$APP"
VENDOR="$ROOT/third_party/$APP"
command -v cargo >/dev/null || die "cargo not found (install Rust: https://rustup.rs)"

# The app's full source is in-tree (git submodule third_party/<app>, pinned). Nothing is downloaded
# here: the build tree is a copy of the pinned commit (keeping any cached target/), so the bridge can
# be added as a workspace member without touching the submodule.
[ -e "$VENDOR/.git" ] || die "$VENDOR is empty: run  git submodule update --init --depth 1 third_party/$APP"
got="$(git -C "$VENDOR" rev-parse HEAD)"
[ "$got" = "$COMMIT" ] || die "third_party/$APP is at $got, expected $COMMIT ($TAG): run  git submodule update --init third_party/$APP"
mkdir -p "$SRC"
find "$SRC" -mindepth 1 -maxdepth 1 ! -name target -exec rm -rf {} +
git -C "$VENDOR" archive --format=tar "$COMMIT" | tar -x -C "$SRC"
echo "[FM Engine] $APP $TAG source: third_party/$APP ($COMMIT)"

# Add the bridge as a workspace member (idempotent: the tree is re-extracted above). Handles both the
# multi-line (MaterialCraft) and single-line (TextureCraft) `members = [...]` layouts.
rm -rf "$SRC/apps/$CRATE"
cp -R "$ROOT/tools/$APP-bridge" "$SRC/apps/$CRATE"
python3 - "$SRC/Cargo.toml" "$CRATE" <<'EOF'
import re, sys
path, crate = sys.argv[1], sys.argv[2]
text = open(path).read()
entry = f'"apps/{crate}"'
for key in ("members", "default-members"):
    m = re.search(rf'^{key} = \[', text, re.M)
    if not m:
        if key == "members":
            sys.exit(f"{key} not found in {path}")
        continue
    end = text.index("]", m.end())
    if entry in text[m.end():end]:
        continue
    if text[m.end()] == "\n":
        text = text[:m.end() + 1] + f"    {entry},\n" + text[m.end() + 1:]
    else:
        text = text[:m.end()] + entry + ", " + text[m.end():]
open(path, "w").write(text)
EOF

cd "$SRC"
case "$MODE" in
  web)
    want="$(python3 - <<'EOF'
import re
lock = open("Cargo.lock").read()
m = re.search(r'name = "wasm-bindgen"\nversion = "([^"]+)"', lock)
print(m.group(1) if m else "")
EOF
)"
    [ -n "$want" ] || die "wasm-bindgen not found in $APP's Cargo.lock"
    have="$( (wasm-bindgen --version 2>/dev/null || true) | awk '{print $2}')"
    [ "$have" = "$want" ] || die "wasm-bindgen-cli $want required (found '${have:-none}'): cargo install wasm-bindgen-cli --version $want --locked"
    cargo build --profile wasm-release --target wasm32-unknown-unknown -p "$CRATE"
    out="$ROOT/web-preview/wasm/$APP"
    rm -rf "$out" && mkdir -p "$out"
    wasm-bindgen --target web --no-typescript --out-name "$OUTNAME" --out-dir "$out" \
      "target/wasm32-unknown-unknown/wasm-release/$LIB.wasm"
    for f in LICENSE LICENSE-MIT LICENSE-APACHE NOTICE ATTRIBUTION.md; do [ -f "$f" ] && cp "$f" "$out/"; done
    sha="$(sha256sum "$out/${OUTNAME}_bg.wasm" | awk '{print $1}')"
    size="$(stat -c %s "$out/${OUTNAME}_bg.wasm")"
    printf '{"app":"%s","version":"%s","commit":"%s","bridgeAbi":1,"wasm":"%s_bg.wasm","bytes":%s,"sha256":"%s"}\n' \
      "$APP" "${TAG#v}" "$COMMIT" "$OUTNAME" "$size" "$sha" > "$out/manifest.json"
    echo "[FM Engine] $APP bridge (web): $out/${OUTNAME}_bg.wasm ($size bytes, sha256 $sha)"
    ;;
  native)
    out="$ROOT/build/$APP-bridge"
    mkdir -p "$out/include"
    # Static library + the exact system libraries it needs (rustc --print native-static-libs),
    # written to link-flags.txt for the C++ link line.
    cargo rustc --release -p "$CRATE" --lib --crate-type staticlib -- --print native-static-libs 2>&1 | tee "$out/cargo.log"
    flags="$(sed -n 's/.*native-static-libs: //p' "$out/cargo.log" | tail -1)"
    [ -n "$flags" ] || die "rustc did not report native-static-libs (see $out/cargo.log)"
    printf '%s\n' "$flags" > "$out/link-flags.txt"
    cp "target/release/lib$LIB.a" "$out/" 2>/dev/null || cp "target/release/$LIB.lib" "$out/"
    cp "$ROOT/tools/$APP-bridge/include/$OUTNAME.h" "$out/include/"
    echo "[FM Engine] $APP bridge (native): $(ls "$out"/*"$LIB"*); link with: $flags"
    ;;
  test)
    cargo test --release -p "$CRATE"
    ;;
esac
