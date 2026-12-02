"""Claude Code's status line: reads the session's data on stdin, keeps the weekly plan usage in Galena's usage snapshot,
and prints a short line. Run as python -m galenaClient.statusLine [snapshot path]; the snapshot defaults to
usage.snapshotPath().

The snapshot is written only when the data holds a seven-day window, so a session that has not yet had an answer from
Anthropic leaves another session's snapshot alone."""
import json
import os
import sys
import tempfile
import time

from galenaClient import usage

replaceAttempts = 20


def writeSnapshot(path, week, now):
  folder = os.path.dirname(path) or "."
  os.makedirs(folder, exist_ok=True)
  snapshot = {"writtenAt": now, "rate_limits": {"seven_day": {"used_percentage": week["used_percentage"],
    "resets_at": week["resets_at"]}}}
  with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=folder, prefix="usage.", suffix=".writing", delete=False) as writing:
    json.dump(snapshot, writing)
  for attempt in range(replaceAttempts):
    try:
      os.replace(writing.name, path)
      return
    except PermissionError:
      # The snapshot is open for reading at this moment; Windows refuses to replace it until it closes.
      if attempt == replaceAttempts - 1:
        os.remove(writing.name)
        raise
      time.sleep(0.01)


def statusText(data):
  model = (data.get("model") or {}).get("display_name") or "Claude"
  week = ((data.get("rate_limits") or {}).get("seven_day") or {}).get("used_percentage")
  return model if week is None else f"{model} | week {usage.wholePercent(week)}%"


def main(arguments, stdin, stdout, now):
  path = arguments[0] if arguments else usage.snapshotPath()
  data = json.load(stdin)
  week = (data.get("rate_limits") or {}).get("seven_day")
  if week and week.get("used_percentage") is not None and week.get("resets_at") is not None:
    writeSnapshot(path, week, now)
  print(statusText(data), file=stdout)


if __name__ == "__main__":
  sys.stdin.reconfigure(encoding="utf-8")
  main(sys.argv[1:], sys.stdin, sys.stdout, time.time())
