#!/usr/bin/env python3
"""Live smoke test of the packaged suite: fm_editor launches the REAL MaterialCraft / TextureCraft
desktop apps and drives them over their control channel.

    python tools/ci/craft_live_smoke.py <suite-dir> [materialcraft texturecraft]

Starts <suite-dir>/fm_editor --serve-only, then for each app:
  POST /__fm/craft/open {app}               -> the real app starts with --control <port>
  POST /__fm/craft/rpc  {command.list}      -> authenticated request answered by the open window
  POST /__fm/craft/rpc  {session.inspect}   -> the app's live session state
Needs a display (CI: xvfb-run on Linux) and a GPU adapter wgpu accepts (CI: Mesa lavapipe /
llvmpipe on Linux, WARP on Windows). Each app's stdout/stderr is captured (FM_CRAFT_LOG_DIR) and
every failure is reported as a GitHub ::error line with the replies and the app's log tail.
Exit status 0 only when every app answered.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
import urllib.request

suite = os.path.abspath(sys.argv[1])
apps = sys.argv[2:] or ["materialcraft", "texturecraft"]
exe = os.path.join(suite, "fm_editor" + (".exe" if os.name == "nt" else ""))
log_dir = os.environ.get("FM_CRAFT_LOG_DIR") or tempfile.mkdtemp(prefix="craft-logs-")
env = dict(os.environ, FM_CRAFT_LOG_DIR=log_dir, FM_CRAFT_WAIT=os.environ.get("FM_CRAFT_WAIT", "90"))
proc = subprocess.Popen([exe, "--serve-only"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)
url = proc.stdout.readline().strip()
print("fm_editor:", url, flush=True)
if "fmdesktop=" not in url:
    err = proc.stderr.read() if proc.poll() is not None else ""
    print("::error title=craft live smoke::fm_editor --serve-only printed no URL: " + (url + " " + err)[:2000])
    sys.exit(1)
origin = url.split("/?")[0]
token = url.split("fmdesktop=")[1]


def call(path, body=None, timeout=240):
    req = urllib.request.Request(origin + path, method="POST" if body is not None else "GET",
                                 data=json.dumps(body).encode() if body is not None else None,
                                 headers={"X-FM-Token": token, "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return json.loads(r.read())
    except Exception as e:  # transport errors become a reply so they are reported, not raised
        return {"ok": False, "error": f"{path}: {e!r}"}


def tail(path, n=30):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            lines = [l.rstrip() for l in f if l.strip()]
        return lines[-n:]
    except OSError as e:
        return [f"(no log: {e})"]


def short(v, n=700):
    t = json.dumps(v)
    return t if len(t) <= n else t[:n] + " …"


failed = []
try:
    info = call("/__fm/info")
    print(json.dumps(info, indent=1), flush=True)
    for app in apps:
        opened = call("/__fm/craft/open", {"app": app})
        print(app, "open:", json.dumps(opened), flush=True)
        problems = []
        if not opened.get("ok"):
            problems.append("open: " + short(opened))
        else:
            reply = None
            for attempt in range(3):  # the first request waits up to FM_CRAFT_WAIT s for the window
                reply = call("/__fm/craft/rpc", {"app": app, "method": "command.list", "params": {}})
                inner = reply.get("reply") or {}
                if reply.get("ok") and inner.get("ok") and inner.get("result") is not None:
                    break
                print(app, f"command.list attempt {attempt + 1}:", short(reply, 1500), flush=True)
                time.sleep(5)
            inner = reply.get("reply") or {}
            text = json.dumps(reply)
            print(app, "command.list:", text[:1500] + (" …" if len(text) > 1500 else ""), flush=True)
            if not (reply.get("ok") and inner.get("ok") and inner.get("result") is not None):
                problems.append("command.list: " + short(reply))
            else:
                insp = call("/__fm/craft/rpc", {"app": app, "method": "session.inspect", "params": {}})
                print(app, "session.inspect:", short(insp, 1500), flush=True)
                if not (insp.get("ok") and (insp.get("reply") or {}).get("ok")):
                    problems.append("session.inspect: " + short(insp))
        if problems:
            failed.append(app)
            log = tail(os.path.join(log_dir, app + ".log"))
            print(f"--- {app} output ({os.path.join(log_dir, app + '.log')}) ---")
            print("\n".join(log), flush=True)
            msg = f"{app}: " + " || ".join(problems) + " || app output: " + " | ".join(log)
            print("::error title=craft live smoke " + app + "::" + msg.replace("\n", " | ")[:3800], flush=True)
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
    print("live craft app smoke FAILED for: " + ", ".join(failed))
    sys.exit(1)
print("live craft app smoke: all apps answered")
