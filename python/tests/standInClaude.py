"""Stands in for the claude command in the session keeper's tests. Its first argument is a control file the test
rewrites: loggedIn answers "auth status"; "remote-control" records its arguments and whether the body's own
GALENA_TEST_MARKER variable reached it, writes the pointer naming the environment in registers, exits at once while no
more than exitAfterStarts servers have started, and otherwise beats a heartbeat file until it is killed."""
import json
import os
import sys
import time

controlPath = sys.argv[1]
arguments = sys.argv[2:]
folder = os.path.dirname(controlPath)


def control():
  with open(controlPath, encoding="utf-8") as controlFile:
    return json.load(controlFile)


if arguments[:2] == ["auth", "status"]:
  loggedIn = control()["loggedIn"]
  print(json.dumps({"loggedIn": loggedIn, "authMethod": "claude.ai" if loggedIn else "none"}))
  raise SystemExit(0 if loggedIn else 1)

if arguments[:1] == ["remote-control"]:
  startsPath = os.path.join(folder, "serverStarts.jsonl")
  with open(startsPath, "a", encoding="utf-8") as starts:
    starts.write(json.dumps({"arguments": arguments, "folder": os.getcwd(), "pid": os.getpid(),
      "marker": os.environ.get("GALENA_TEST_MARKER")}) + "\n")
  with open(startsPath, encoding="utf-8") as starts:
    startCount = len(starts.readlines())
  settings = control()
  if settings["registers"] is not None:
    os.makedirs(os.path.dirname(settings["pointerPath"]), exist_ok=True)
    with open(settings["pointerPath"], "w", encoding="utf-8") as pointer:
      json.dump({"environmentId": settings["registers"], "pid": os.getpid()}, pointer)
  if startCount <= settings["exitAfterStarts"]:
    sys.stderr.write("the stand-in server was told to exit\n")
    raise SystemExit(3)
  while True:
    with open(os.path.join(folder, "heartbeat.txt"), "w", encoding="utf-8") as heartbeat:
      heartbeat.write(str(time.time()))
    time.sleep(0.1)

raise SystemExit(f"the stand-in claude does not know: {arguments}")
