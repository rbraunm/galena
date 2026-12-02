"""Reads the snapshot of Claude plan usage that the status line (statusLine.py) writes, and shows the weekly share on
the body's usage light."""
import json
import math
import os
import sys
import threading
import time

from galenaClient import body

maximumAgeSeconds = 1800
futureToleranceSeconds = 300
checkSeconds = 5.0
refreshSeconds = 60.0


class UsageError(Exception):
  pass


def snapshotPath():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "usage.json")


def number(value, name, path):
  if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
    raise UsageError(f"the usage snapshot {path} holds {name} {value!r}, which is not a number")
  return value


def weeklyPercent(path, now, maximumAge=maximumAgeSeconds):
  """The week's share used, a whole number from 0 to 100, or None when it is not known: there is no snapshot, it is
  older than maximumAge seconds, or the week it describes has already reset."""
  try:
    with open(path, encoding="utf-8") as snapshotFile:
      text = snapshotFile.read()
  except FileNotFoundError:
    return None
  try:
    snapshot = json.loads(text)
    week = snapshot["rate_limits"]["seven_day"]
    writtenAt = snapshot["writtenAt"]
    used = week["used_percentage"]
    resetsAt = week["resets_at"]
  except (json.JSONDecodeError, KeyError, TypeError) as error:
    raise UsageError(f"the usage snapshot {path} is not one the status line writes: {error!r}") from error
  writtenAt = number(writtenAt, "writtenAt", path)
  used = number(used, "used_percentage", path)
  resetsAt = number(resetsAt, "resets_at", path)
  if writtenAt > now + futureToleranceSeconds:
    raise UsageError(f"the usage snapshot {path} was written {writtenAt - now:.0f} seconds in the future")
  if not 0 <= used <= 100:
    raise UsageError(f"the usage snapshot {path} holds used_percentage {used}, outside 0 to 100")
  if now - writtenAt > maximumAge or resetsAt <= now:
    return None
  return wholePercent(used)


def wholePercent(value):
  return math.floor(value + 0.5)


def bodyCommand(percent):
  return f"usage {'unknown' if percent is None else percent}"


def pushUsage(path, pipe=body.pipeName):
  """Shows the snapshot's weekly share on the body and returns it; None is shown as unknown."""
  percent = weeklyPercent(path, time.time())
  body.sendCommand(bodyCommand(percent), pipe)
  return percent


def watchUsage(path, pipe=body.pipeName, stop=None, every=checkSeconds, refresh=refreshSeconds):
  """Keeps the body's usage light on the snapshot until stop is set: a change is shown within every seconds, and the
  value is sent again each refresh seconds so that a restarted body has it and the body's hold does not lapse. A
  snapshot that cannot be read is shown as unknown and reported on stderr."""
  stop = stop or threading.Event()
  shown = object()
  shownAt = -math.inf
  lastProblem = None
  while not stop.is_set():
    problem = None
    try:
      percent = weeklyPercent(path, time.time())
    except PermissionError:
      # The status line is replacing the snapshot at this moment.
      stop.wait(every)
      continue
    except (UsageError, OSError) as error:
      percent = None
      problem = str(error)
    if problem is not None and problem != lastProblem:
      print(f"galena: {problem}", file=sys.stderr, flush=True)
    lastProblem = problem
    if percent != shown or time.monotonic() - shownAt >= refresh:
      try:
        body.sendCommand(bodyCommand(percent), pipe)
        shown = percent
        shownAt = time.monotonic()
      except body.BodyNotRunning:
        pass
      except body.BodyError as error:
        print(f"galena: the usage was not shown: {error}", file=sys.stderr, flush=True)
    stop.wait(every)
