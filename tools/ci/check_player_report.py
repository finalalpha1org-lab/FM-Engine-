#!/usr/bin/env python3
"""Checks an exported game's player report (the export smoke tests on every platform).

    python tools/ci/check_player_report.py --file <stdout file> --title <title> [--log <log file>]
    python tools/ci/check_player_report.py --text '<line>' --title <title> [--log <log file>]

The input holds the player's report: a JSON object, or a line "FM_PLAYER_READY {...}" /
"FM_PLAYER_ERROR {...}" somewhere in a log. It passes when the game reported "ready" with the main
scene playing, >= 60 frames rendered through the engine's RHI, the game camera active and the
probe node (Ball) moved by physics (fell from y=3). Failures print a GitHub ::error line with the
report and the log tail, and exit 1.
"""
import argparse
import json
import re
import sys

ap = argparse.ArgumentParser()
ap.add_argument("--file")
ap.add_argument("--text")
ap.add_argument("--log")
ap.add_argument("--title", default="export smoke")
a = ap.parse_args()

raw = a.text or ""
if a.file:
    try:
        raw += open(a.file, encoding="utf-8", errors="replace").read()
    except OSError as e:
        raw += f"(cannot read {a.file}: {e})"


def tail(path, n=40):
    if not path:
        return []
    try:
        return [l.rstrip() for l in open(path, encoding="utf-8", errors="replace") if l.strip()][-n:]
    except OSError as e:
        return [f"(no log {path}: {e})"]


def fail(msg):
    lines = tail(a.log)
    print(msg)
    if lines:
        print("--- log tail ---\n" + "\n".join(lines))
    print(f"::error title={a.title}::" + (msg + " || log: " + " | ".join(lines)).replace("\n", " | ")[:3900])
    sys.exit(1)


report = None
decoder = json.JSONDecoder()
for line in raw.splitlines():
    line = line.strip()
    # "FM_PLAYER_READY {...}" may carry a prefix (logcat tag, NSLog header) and a suffix
    # (Android WebView console source "(https://.../player.js:29)"): decode exactly one object.
    m = re.search(r"FM_PLAYER_(READY|ERROR)\s+\{", line)
    start = m.end() - 1 if m else (0 if line.startswith("{") else -1)
    if start < 0:
        continue
    try:
        v, _ = decoder.raw_decode(line, start)
    except ValueError:
        continue
    if isinstance(v, dict) and v.get("event") in ("ready", "error"):
        report = v
        break

if report is None:
    fail("no player report found in: " + raw[-1500:])
print("player report:", json.dumps(report))
if report.get("event") != "ready":
    fail("the game reported an error: " + str(report.get("message")))
checks = [
    (report.get("playState") == "playing", f"main scene not playing: {report.get('playState')}"),
    ((report.get("frames") or 0) >= 60, f"too few frames: {report.get('frames')}"),
    (report.get("gameCamera") is True, "game camera not active"),
    ((report.get("draws") or 0) >= 2, f"no draw calls recorded: {report.get('draws')}"),
]
probe = report.get("probe") or {}
pos = probe.get("position")
checks.append((probe.get("runtime") is True and isinstance(pos, list) and len(pos) == 3 and pos[1] < 2.5,
               f"physics did not run (Ball should fall from y=3): {probe}"))
bad = [m for ok, m in checks if not ok]
if bad:
    fail("; ".join(bad) + " — report: " + json.dumps(report))
print(f"{a.title}: OK — {report.get('name')} ran {report.get('frames')} frames, {report.get('draws')} draws, "
      f"Ball at y={pos[1]:.2f}, {report.get('width')}x{report.get('height')}, {report.get('ms')} ms to ready")
