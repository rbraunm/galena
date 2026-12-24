"""The Codex plan's usage: its session window (5 hours) and its week, asked of a codex app-server Galena starts for the
purpose. Codex answers with its own sign-in; Galena never handles a token, and no model is asked anything. The
requests it answers (account/rateLimits/read, and account/rateLimitResetCredit/consume to use a free reset, over the app
server's JSON-RPC on standard input and output) are marked experimental, so an answer of any other shape is an error,
never a guess. The body's Codex pet shows the usage."""
import dataclasses
import datetime
import json
import logging
import os
import queue
import random
import shutil
import subprocess
import threading
import time
import uuid
from urllib.parse import quote

from galenaClient import body, offers
from galenaClient import resets as resetsModule
from galenaClient import usage
from galenaClient.usage import KillingJob, UsageError, field, percentOf, signInEnvironment, wholePercent

log = logging.getLogger("galena.usage.codex")
codexArguments = ["app-server"]
sessionMinutes = 300
weekMinutes = 10080
windowNames = {sessionMinutes: "session", weekMinutes: "week"}
petNames = {"session": "codexSession", "week": "codexWeek"}
answerSeconds = 60.0
exitSeconds = 10.0
wantedPollSeconds = 1.0
# Codex may still report the old usage for a moment after a reset is used.
settleSeconds = 5.0
resetOutcomes = {
  "reset": "the Codex reset was used",
  "nothingToReset": "not used: too little of Codex's limits is used",
  "noCredit": "Codex holds no free reset",
  "alreadyRedeemed": "an earlier try had already used the reset",
}
unsureWords = "not confirmed: check Codex's usage"
readAgain = threading.Event()
resetLock = threading.Lock()


@dataclasses.dataclass(frozen=True)
class Window:
  percent: float
  resetsAt: datetime.datetime | None

  def shownPercent(self, now):
    """The whole percent to show: none used once the window has reset, or while none has begun."""
    if self.resetsAt is not None and self.resetsAt <= now:
      return 0
    return wholePercent(self.percent)


@dataclasses.dataclass(frozen=True)
class CodexUsage:
  session: Window | None
  week: Window | None
  # When each free reset held ends; None for one with no end, or whose end Codex does not tell.
  freeResets: tuple = ()


def codexFolder():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "usage", "codex")


def parseWindow(window, where):
  percent = percentOf(field(window, "usedPercent", (int, float), where), where + "usedPercent")
  minutes = field(window, "windowDurationMins", (int,), where)
  if minutes not in windowNames:
    raise UsageError(f"the Codex usage answer's {where}windowDurationMins is {minutes}, neither a session nor a week")
  resetsAt = field(window, "resetsAt", (int, type(None)), where)
  moment = datetime.datetime.fromtimestamp(resetsAt, datetime.timezone.utc) if resetsAt is not None else None
  return windowNames[minutes], Window(percent, moment)


def parseFreeResets(answer):
  """When each free reset held ends, soonest first. Codex may count more than it lists."""
  summary = answer.get("rateLimitResetCredits")
  if summary is None:
    return ()
  where = "rateLimitResetCredits."
  count = field(summary, "availableCount", (int,), where)
  ends = []
  for credit in field(summary, "credits", (list, type(None)), where) or []:
    if field(credit, "status", (str,), where + "credits[].") != "available":
      continue
    ends.append(field(credit, "expiresAt", (int, type(None)), where + "credits[]."))
  ends += [None] * (count - len(ends))
  return tuple(datetime.datetime.fromtimestamp(end, datetime.timezone.utc) if end is not None else None
    for end in sorted(ends, key=lambda end: (end is None, end or 0)))


def parseCodexUsage(answer):
  """The session and week windows in an account/rateLimits/read answer, and the free resets held. A window Codex does
  not report is None."""
  limits = field(answer, "rateLimits", (dict,), "")
  found = {}
  for slot in ("primary", "secondary"):
    window = field(limits, slot, (dict, type(None)), "rateLimits.")
    if window is None:
      continue
    name, parsed = parseWindow(window, f"rateLimits.{slot}.")
    if name in found:
      raise UsageError(f"the Codex usage answer reports two {name} windows")
    found[name] = parsed
  return CodexUsage(found.get("session"), found.get("week"), parseFreeResets(answer))


def codexCommand(environment):
  found = shutil.which("codex.exe", path=environment.get("Path") or environment.get("PATH"))
  if found is None:
    raise UsageError("codex.exe is not on the sign-in PATH")
  return [found]


def askCodex(method, params, command, folder, environment, waitSeconds=answerSeconds):
  """Starts command (codex.exe, or a stand-in) as an app server in folder, asks it one request, and returns the answer's
  result. The process is ended however this returns."""
  os.makedirs(folder, exist_ok=True)
  job = KillingJob()
  try:
    process = subprocess.Popen([*command, *codexArguments], cwd=folder, env=environment, stdin=subprocess.PIPE,
      stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW, close_fds=True)
  except OSError:
    job.close()
    raise
  try:
    job.take(process.pid)
    lines = queue.Queue()
    errorTail = []

    def readOutput():
      for line in process.stdout:
        lines.put(line)
      lines.put(None)

    def readErrors():
      for line in process.stderr:
        errorTail[:] = (errorTail + [line])[-5:]

    threading.Thread(target=readOutput, daemon=True).start()
    threading.Thread(target=readErrors, daemon=True).start()
    deadline = time.monotonic() + waitSeconds

    def send(message):
      process.stdin.write(json.dumps(message).encode("utf-8") + b"\n")
      process.stdin.flush()

    def request(requestID, method, params):
      send({"jsonrpc": "2.0", "id": requestID, "method": method, "params": params})
      while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
          raise UsageError(f"codex app-server did not answer {method} within {waitSeconds:.0f} seconds")
        try:
          line = lines.get(timeout=remaining)
        except queue.Empty:
          continue
        if line is None:
          process.wait(exitSeconds)
          tail = b"".join(errorTail).decode("utf-8", "replace").strip()[-200:]
          raise UsageError(f"codex app-server ended with code {process.returncode} before answering {method}: "
            f"{tail or '(no error output)'}")
        try:
          message = json.loads(line)
        except json.JSONDecodeError as error:
          raise UsageError(f"codex app-server wrote a line that is not JSON: {error}") from error
        if not isinstance(message, dict) or message.get("id") != requestID:
          continue
        if "error" in message:
          raise UsageError(f"codex app-server refused {method}: {str(message['error'])[:200]}")
        return field(message, "result", (dict,), f"{method} answer's ")

    request(1, "initialize", {"clientInfo": {"name": "galena", "version": "1"}})
    send({"jsonrpc": "2.0", "method": "initialized"})
    answer = request(2, method, params)
    process.stdin.close()
    return answer
  finally:
    job.close()
    process.wait(exitSeconds)
    for stream in (process.stdin, process.stdout, process.stderr):
      if not stream.closed:
        try:
          stream.close()
        except OSError:
          pass


def readCodexUsage(command=None, folder=None):
  environment = signInEnvironment()
  return parseCodexUsage(askCodex("account/rateLimits/read", None, command or codexCommand(environment),
    folder or codexFolder(), environment))


def resetKey(path):
  """The key of the reset attempt not yet settled, or a new one. Codex uses one reset for one key, however often it is
  asked, so an attempt whose answer was lost is tried again under its own key."""
  try:
    with open(path, encoding="utf-8") as stored:
      return str(uuid.UUID(stored.read().strip()))
  except FileNotFoundError:
    pass
  except ValueError as error:
    raise UsageError(f"{path} does not hold a reset attempt's key: {error}") from error
  key = str(uuid.uuid4())
  os.makedirs(os.path.dirname(path), exist_ok=True)
  partial = path + ".partial"
  with open(partial, "w", encoding="utf-8") as stored:
    stored.write(key)
  os.replace(partial, path)
  return key


def useReset(command=None, folder=None, waitSeconds=answerSeconds):
  """Uses one free Codex reset, which cannot be undone, and returns Codex's outcome, one of resetOutcomes. When this
  raises, the reset may or may not have been used; the next call settles that same attempt."""
  with resetLock:
    environment = signInEnvironment()
    folder = folder or codexFolder()
    command = command or codexCommand(environment)
    path = os.path.join(folder, "resetAttempt.txt")
    answer = askCodex("account/rateLimitResetCredit/consume", {"idempotencyKey": resetKey(path)}, command, folder, environment,
      waitSeconds)
    outcome = field(answer, "outcome", (str,), "reset ")
    if outcome not in resetOutcomes:
      raise UsageError(f"codex app-server answered the reset with {outcome!r}, not one of {', '.join(resetOutcomes)}")
    os.remove(path)
  log.info(f"asked Codex to use a free reset: {outcome}")
  readAgain.set()
  usage.resend.now()
  return outcome


def watchWantedReset(use=useReset, pipe=body.pipeName, stop=None, poll=wantedPollSeconds):
  """Uses a Codex reset when the person confirms it at the body's present, and tells the body how it went."""
  stop = stop or threading.Event()
  lastError = None
  while not stop.wait(poll):
    try:
      if body.sendCommand("wanted", pipe) == "none":
        lastError = None
        continue
      try:
        words = resetOutcomes[use()]
      except (UsageError, OSError) as error:
        log.error(f"the Codex reset was not confirmed: {error}")
        words = unsureWords
      body.sendCommand(f"resetDone {quote(words, safe='-._~')}", pipe)
    except body.BodyNotRunning:
      continue
    except body.BodyError as error:
      if str(error) != lastError:
        log.warning(f"the body could not be asked about a reset: {error}")
      lastError = str(error)


def shownValues(codex, now):
  """Each window's whole percent, or None for unknown."""
  if codex is None:
    return {name: None for name in windowNames.values()}
  return {"session": codex.session.shownPercent(now) if codex.session else None,
    "week": codex.week.shownPercent(now) if codex.week else None}


def observeResets(resets, codex, now):
  """Tells resets the next reset of each Codex window that has one, and returns the names of those that started over."""
  started = []
  for name, window in (("codexSession", codex.session), ("codexWeek", codex.week)):
    if window is not None and window.resetsAt is not None and resets.observe(name, window.resetsAt, now):
      started.append(name)
  return started


def show(values, pipe=body.pipeName):
  for name, value in values.items():
    body.sendCommand(f"pet {petNames[name]} {'unknown' if value is None else value}", pipe)


def watchCodexUsage(resets=None, read=readCodexUsage, pipe=body.pipeName, stop=None, poll=usage.pollSeconds,
    jitter=usage.pollJitterSeconds, longestBackOff=usage.longestBackOffSeconds, refresh=usage.refreshSeconds,
    settle=settleSeconds):
  """Keeps the body's Codex pet on the Codex plan's usage until stop is set: reads it every poll seconds (give or take
  jitter), backing off up to longestBackOff while reading fails, and sends the values every refresh seconds so that a
  restarted body has them and the body's hold does not lapse. Each reading is logged when its values change and given
  to resets to notice a window starting over; a new session is shown on the pet. A used reset is read settle seconds
  after it."""
  stop = stop or threading.Event()
  woken = usage.resend.listen()
  codex = None
  nextRead = time.monotonic()
  backOff = poll
  shown = None
  while not stop.is_set():
    if readAgain.is_set():
      readAgain.clear()
      nextRead = time.monotonic() + settle
    if time.monotonic() >= nextRead:
      try:
        codex = read()
        backOff = poll
        if resets is not None and "codexSession" in observeResets(resets, codex, datetime.datetime.now(datetime.timezone.utc)):
          usage.showPetReset("codexSession", pipe)
      except (UsageError, resetsModule.ResetError, OSError) as error:
        codex = None
        backOff = min(backOff * 2, longestBackOff)
        log.warning(f"the Codex usage is unknown: {error}")
      nextRead = time.monotonic() + max(0.0, (poll if codex is not None else backOff) + random.uniform(-jitter, jitter))
    values = shownValues(codex, datetime.datetime.now(datetime.timezone.utc))
    if values != shown:
      log.info("the Codex usage is " + ", ".join(f"{name} {value if value is not None else 'unknown'}"
        for name, value in values.items()))
      shown = values
    try:
      show(values, pipe)
      usage.showOffers({"codexResets": offers.resetsValue(codex.freeResets if codex is not None else None)}, pipe)
    except body.BodyNotRunning:
      pass
    except body.BodyError as error:
      log.warning(f"the Codex usage was not shown: {error}")
    usage.waitToSend(stop, woken, min(refresh, max(0.05, nextRead - time.monotonic())))
