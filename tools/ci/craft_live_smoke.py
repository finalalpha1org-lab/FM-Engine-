#!/usr/bin/env python3
"""Live smoke test of the packaged suite: fm_editor launches the REAL MaterialCraft / TextureCraft
desktop apps and drives them over their control channel.

    python3 tools/ci/craft_live_smoke.py <suite-dir> [materialcraft texturecraft]

Starts <suite-dir>/fm_editor --serve-only, then for each app:
  POST /__fm/craft/open {app}            -> the real app starts with --control <port>
  POST /__fm/craft/rpc  {command.list}   -> authenticated request answered by the open window
Prints every reply verbatim. Needs a display (CI: xvfb-run) and a GPU adapter wgpu accepts
(CI: Mesa llvmpipe/lavapipe). Exit status 0 only when every app answered.
"""
import json
import os
import subprocess
import sys
import time
import urllib.request

suite = os.path.abspath(sys.argv[1])
apps = sys.argv[2:] or ["materialcraft", "texturecraft"]
exe = os.path.join(suite, "fm_editor" + (".exe" if os.name == "nt" else ""))
proc = subprocess.Popen([exe, "--serve-only"], stdout=subprocess.PIPE, text=True)
url = proc.stdout.readline().strip()
print("fm_editor:", url, flush=True)
origin = url.split("/?")[0]
token = url.split("fmdesktop=")[1]


def call(path, body=None, timeout=120):
    req = urllib.request.Request(origin + path, method="POST" if body is not None else "GET",
                                 data=json.dumps(body).encode() if body is not None else None,
                                 headers={"X-FM-Token": token, "Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.loads(r.read())


failed = []
try:
    info = call("/__fm/info")
    print(json.dumps(info, indent=1), flush=True)
    for app in apps:
        opened = call("/__fm/craft/open", {"app": app})
        print(app, "open:", json.dumps(opened), flush=True)
        if not opened.get("ok"):
            failed.append(app)
            continue
        reply = None
        for _ in range(3):  # the first request waits up to 20 s for the window to start listening
            reply = call("/__fm/craft/rpc", {"app": app, "method": "command.list", "params": {}})
            if reply.get("ok"):
                break
            time.sleep(5)
        text = json.dumps(reply)
        print(app, "command.list:", text[:1500] + (" …" if len(text) > 1500 else ""), flush=True)
        result = (reply.get("reply") or {}).get("result") if reply.get("ok") else None
        if result is None:
            failed.append(app)
finally:
    proc.terminate()
    # The apps were started detached; close them so the runner can finish.
    for app in apps:
        name = app + (".exe" if os.name == "nt" else "")
        if os.name == "nt":
            subprocess.run(["taskkill", "/F", "/IM", name], capture_output=True)
        else:
            subprocess.run(["pkill", "-f", os.path.join(suite, app)], capture_output=True)

if failed:
    print("::error::live craft app smoke failed for: " + ", ".join(failed))
    sys.exit(1)
print("live craft app smoke: all apps answered")
