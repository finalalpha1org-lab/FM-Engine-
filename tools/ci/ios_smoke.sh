#!/usr/bin/env bash
# Export smoke test on an iOS Simulator: boots an iPhone simulator, installs the exported .app,
# launches it with the probe, waits for the player's report on the app's console and checks it.
#
#   tools/ci/ios_smoke.sh <Game.app> <bundle id>
set -uo pipefail
app=$1
bid=$2
log=ios-player.log
dev=$(xcrun simctl list devices available -j | python3 -c '
import json, sys
d = json.load(sys.stdin)["devices"]
c = [(r, x) for r, xs in d.items() if "iOS" in r for x in xs if x["name"].startswith("iPhone")]
c.sort(key=lambda t: t[0])
print(c[-1][1]["udid"] if c else "")')
if [ -z "$dev" ]; then
  echo "::error title=ios export smoke::no iPhone simulator available: $(xcrun simctl list devices available | head -40 | tr '\n' ' ')"
  exit 1
fi
echo "simulator: $dev"
xcrun simctl boot "$dev" 2>/dev/null || true
xcrun simctl bootstatus "$dev" -b
if ! xcrun simctl install "$dev" "$app" > install.log 2>&1; then
  cat install.log
  echo "::error title=ios export smoke::simctl install failed: $(tr '\n' ' ' < install.log | cut -c1-1500)"
  exit 1
fi
xcrun simctl launch --console --terminate-running-process "$dev" "$bid" --fmprobe Ball > "$log" 2>&1 &
launcher=$!
line=""
for _ in $(seq 1 240); do
  line=$(grep -m1 -E "FM_PLAYER_(READY|ERROR)" "$log" || true)
  [ -n "$line" ] && break
  sleep 1
done
xcrun simctl io "$dev" screenshot ios-screen.png >/dev/null 2>&1 || true
xcrun simctl terminate "$dev" "$bid" >/dev/null 2>&1 || true
kill "$launcher" 2>/dev/null || true
if [ -z "$line" ]; then
  # NSLog copy in the unified log (when the console was not attached).
  xcrun simctl spawn "$dev" log show --last 5m --style compact --predicate 'eventMessage CONTAINS "FM_PLAYER_"' >> "$log" 2>&1 || true
  line=$(grep -m1 -E "FM_PLAYER_(READY|ERROR)" "$log" || true)
fi
tail -n 80 "$log"
python3 tools/ci/check_player_report.py --text "$line" --log "$log" --title "ios export smoke"
