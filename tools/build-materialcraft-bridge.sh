#!/usr/bin/env bash
# Kept for existing docs/CI: same as `tools/build-craft-bridge.sh materialcraft <mode>`.
exec "$(dirname "$0")/build-craft-bridge.sh" materialcraft "${1:-web}"
