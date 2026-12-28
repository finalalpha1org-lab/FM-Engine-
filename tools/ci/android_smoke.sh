#!/usr/bin/env bash
# Export smoke test on an Android emulator: installs the exported APK, starts the game with the
# probe, waits for the player's report in logcat (tag FMPlayer) and checks it.
#
#   tools/ci/android_smoke.sh <game.apk> <applicationId>
set -uo pipefail
apk=$1
pkg=$2
log=android-player.log
adb wait-for-device
adb shell getprop ro.build.version.release
adb shell dumpsys package com.google.android.webview 2>/dev/null | grep -m1 versionName || true
if ! adb install -r -g "$apk" > install.log 2>&1; then
  cat install.log
  echo "::error title=android export smoke::adb install failed: $(tr '\n' ' ' < install.log | cut -c1-1500)"
  exit 1
fi
adb logcat -c
adb shell am start -W -n "$pkg/com.fmengine.player.MainActivity" --es fmprobe Ball
line=""
for _ in $(seq 1 180); do
  line=$( (adb logcat -d -s FMPlayer:V || true) | grep -m1 -E "FM_PLAYER_(READY|ERROR)" || true)
  [ -n "$line" ] && break
  sleep 1
done
(adb logcat -d -s FMPlayer:V chromium:V AndroidRuntime:E || true) | tail -n 120 > "$log"
cat "$log"
adb exec-out screencap -p > android-screen.png 2>/dev/null || true
python3 tools/ci/check_player_report.py --text "$line" --log "$log" --title "android export smoke"
