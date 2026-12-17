"""Notices when a usage window starts over: the Claude plan's week, its Fable week, and ElevenLabs' monthly credits.
What has been seen is kept in a file, so a window that started over while Galena was not running is noticed the next
time it is read. A window has started over when the time it next resets moves later; a usage figure that merely falls
is not a reset. Nothing shows a reset yet: it is logged and kept for an indicator to read."""
import datetime
import json
import logging
import os
import threading

log = logging.getLogger("galena.usage.resets")
fileName = "resets.json"
# The reset time a service reports can move by seconds between reads of one window; a new window is days later.
sameWindowSeconds = 3600.0


class ResetError(Exception):
  pass


def resetsPath():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "usage", fileName)


def aware(moment, what):
  if not isinstance(moment, datetime.datetime) or moment.tzinfo is None:
    raise ResetError(f"{what} must be a time with a time zone, not {moment!r}")
  return moment


def storedMoment(text, where):
  if text is None:
    return None
  try:
    return aware(datetime.datetime.fromisoformat(text), where)
  except (TypeError, ValueError) as error:
    raise ResetError(f"{where} is not a time: {text!r}") from error


class ResetWatch:
  def __init__(self, path):
    self.path = path
    self.lock = threading.Lock()
    self.windows = self.load()

  def load(self):
    try:
      with open(self.path, encoding="utf-8") as stored:
        raw = json.load(stored)
    except FileNotFoundError:
      return {}
    except ValueError as error:
      raise ResetError(f"{self.path} is not readable JSON: {error}") from error
    if not isinstance(raw, dict):
      raise ResetError(f"{self.path} holds a {type(raw).__name__}, not an object")
    windows = {}
    for name, entry in raw.items():
      if not isinstance(entry, dict) or "resetsAt" not in entry:
        raise ResetError(f"{self.path} entry {name} has no resetsAt")
      windows[name] = {"resetsAt": storedMoment(entry["resetsAt"], f"{self.path} {name}.resetsAt"),
        "lastReset": storedMoment(entry.get("lastReset"), f"{self.path} {name}.lastReset")}
    return windows

  def save(self):
    os.makedirs(os.path.dirname(self.path), exist_ok=True)
    partial = self.path + ".partial"
    with open(partial, "w", encoding="utf-8") as stored:
      json.dump({name: {"resetsAt": window["resetsAt"].isoformat(),
        "lastReset": window["lastReset"].isoformat() if window["lastReset"] else None}
        for name, window in sorted(self.windows.items())}, stored, indent=2)
    os.replace(partial, self.path)

  def observe(self, name, resetsAt, now):
    """Takes one reading of a window's next reset, and returns whether the window started over since the last one.
    The reset is dated to when the old window was due to end, or to now if it ended early."""
    aware(resetsAt, f"{name}'s reset time")
    aware(now, "now")
    with self.lock:
      known = self.windows.get(name)
      started = known is not None and (resetsAt - known["resetsAt"]).total_seconds() > sameWindowSeconds
      if known is not None and not started and resetsAt == known["resetsAt"]:
        return False
      lastReset = min(known["resetsAt"], now) if started else (known["lastReset"] if known else None)
      self.windows[name] = {"resetsAt": resetsAt, "lastReset": lastReset}
      self.save()
    if started:
      log.info(f"the {name} window started over at {lastReset.isoformat()}; it next resets at {resetsAt.isoformat()}")
    return started

  def lastReset(self, name):
    with self.lock:
      window = self.windows.get(name)
      return window["lastReset"] if window else None

  def recentResets(self, now, withinSeconds):
    """The windows that started over within the last withinSeconds, by name, with when."""
    aware(now, "now")
    with self.lock:
      return {name: window["lastReset"] for name, window in self.windows.items()
        if window["lastReset"] and 0 <= (now - window["lastReset"]).total_seconds() <= withinSeconds}
