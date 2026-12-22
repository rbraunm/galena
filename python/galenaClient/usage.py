"""The Claude plan's weekly usage, asked of a claude.exe Galena starts for the purpose, and shown on the body's usage
lights. claude.exe answers with its own sign-in; Galena never handles a token. The control request it answers
(get_usage, over --input-format stream-json) is not a published interface and may change between versions, so an
answer of any other shape is an error, never a guess."""
import ctypes
import dataclasses
import datetime
import json
import logging
import logging.handlers
import math
import os
import queue
import random
import shutil
import subprocess
import threading
import time
from ctypes import wintypes

from galenaClient import body, offers, voice
from galenaClient import resets as resetsModule

log = logging.getLogger("galena.usage")
claudeArguments = ["-p", "--input-format", "stream-json", "--output-format", "stream-json", "--verbose",
  "--no-session-persistence", "--safe-mode", "--strict-mcp-config", "--tools", ""]
answerSeconds = 60.0
exitSeconds = 10.0
pollSeconds = 300.0
pollJitterSeconds = 30.0
longestBackOffSeconds = 1800.0
refreshSeconds = 60.0
lightNames = ("week", "fable")
scopedLights = {"Fable": "fable"}


class UsageError(Exception):
  pass


class Resend:
  """Wakes every watcher listening to send its values to the body at once, as when the body has just started."""

  def __init__(self):
    self.lock = threading.Lock()
    self.listeners = []

  def listen(self):
    woken = threading.Event()
    with self.lock:
      self.listeners.append(woken)
    return woken

  def now(self):
    with self.lock:
      for woken in self.listeners:
        woken.set()


resend = Resend()


def waitToSend(stop, woken, seconds):
  """Waits up to seconds, or until resend wakes the watcher; returns at once once stop is set."""
  if stop.is_set():
    return
  woken.wait(seconds)
  woken.clear()


@dataclasses.dataclass(frozen=True)
class Limit:
  percent: float
  resetsAt: datetime.datetime

  def shownPercent(self, now):
    """The whole percent to show, or None once the window has reset."""
    if self.resetsAt <= now:
      return None
    return wholePercent(self.percent)


@dataclasses.dataclass(frozen=True)
class Usage:
  week: Limit | None
  models: dict


def wholePercent(value):
  return math.floor(value + 0.5)


def usageFolder():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "usage")


def logPath():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "logs", "usage.log")


def keepLog(path, logger=log):
  os.makedirs(os.path.dirname(path), exist_ok=True)
  handler = logging.handlers.TimedRotatingFileHandler(path, when="midnight", backupCount=90, encoding="utf-8")
  handler.setFormatter(logging.Formatter("%(asctime)s %(levelname)s %(message)s"))
  logger.addHandler(handler)
  logger.setLevel(logging.INFO)


def field(container, name, kinds, where):
  if not isinstance(container, dict) or name not in container:
    raise UsageError(f"the usage answer has no {where}{name}")
  value = container[name]
  if isinstance(value, bool) and bool not in kinds or not isinstance(value, kinds):
    raise UsageError(f"the usage answer's {where}{name} is {type(value).__name__}, not {'/'.join(kind.__name__ for kind in kinds)}")
  return value


def moment(text, where):
  try:
    parsed = datetime.datetime.fromisoformat(text)
  except ValueError as error:
    raise UsageError(f"the usage answer's {where}resets_at is not a time: {text!r}") from error
  if parsed.tzinfo is None:
    raise UsageError(f"the usage answer's {where}resets_at has no time zone: {text!r}")
  return parsed


def percentOf(value, where):
  if not 0 <= value <= 100:
    raise UsageError(f"the usage answer's {where} is {value}, outside 0 to 100")
  return float(value)


def parseUsage(answer):
  """The weekly limits in a get_usage answer. A week claude.exe does not report is None."""
  available = field(answer, "rate_limits_available", (bool,), "")
  if not available:
    return Usage(None, {model: None for model in scopedLights})
  limits = field(answer, "rate_limits", (dict,), "")
  week = None
  sevenDay = field(limits, "seven_day", (dict, type(None)), "rate_limits.")
  if sevenDay is not None:
    week = Limit(percentOf(field(sevenDay, "utilization_precise", (int, float), "seven_day."), "seven_day.utilization_precise"),
      moment(field(sevenDay, "resets_at", (str,), "seven_day."), "seven_day."))
  models = {model: None for model in scopedLights}
  for entry in field(limits, "limits", (list,), "rate_limits."):
    kind = field(entry, "kind", (str,), "limits[].")
    if kind != "weekly_scoped":
      continue
    scope = field(entry, "scope", (dict,), "weekly_scoped.")
    model = field(field(scope, "model", (dict,), "weekly_scoped.scope."), "display_name", (str,), "weekly_scoped.scope.model.")
    if model not in scopedLights:
      continue
    percent = field(entry, "percent_precise", (int, float), f"weekly_scoped {model}.")
    resetsAt = field(entry, "resets_at", (str,), f"weekly_scoped {model}.")
    models[model] = Limit(percentOf(percent, f"weekly_scoped {model} percent_precise"), moment(resetsAt, f"weekly_scoped {model}."))
  return Usage(week, models)


def windowsFunctions():
  advapi = ctypes.WinDLL("advapi32", use_last_error=True)
  userenv = ctypes.WinDLL("userenv", use_last_error=True)
  kernel = ctypes.WinDLL("kernel32", use_last_error=True)
  handle = wintypes.HANDLE
  signatures = [
    (kernel.GetCurrentProcess, handle, []),
    (kernel.CloseHandle, wintypes.BOOL, [handle]),
    (kernel.OpenProcess, handle, [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]),
    (kernel.CreateJobObjectW, handle, [ctypes.c_void_p, wintypes.LPCWSTR]),
    (kernel.SetInformationJobObject, wintypes.BOOL, [handle, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]),
    (kernel.AssignProcessToJobObject, wintypes.BOOL, [handle, handle]),
    (advapi.OpenProcessToken, wintypes.BOOL, [handle, wintypes.DWORD, ctypes.POINTER(handle)]),
    (userenv.CreateEnvironmentBlock, wintypes.BOOL, [ctypes.POINTER(ctypes.c_void_p), handle, wintypes.BOOL]),
    (userenv.DestroyEnvironmentBlock, wintypes.BOOL, [ctypes.c_void_p]),
  ]
  for function, result, arguments in signatures:
    function.restype = result
    function.argtypes = arguments
  return advapi, userenv, kernel


advapi32, userenv, kernel32 = windowsFunctions()


def windowsFailure(action):
  return UsageError(f"could not {action} (Windows error {ctypes.get_last_error()})")


def signInEnvironment():
  """The environment a fresh sign-in gives a program, never this process's own: Galena's tools run inside a Claude
  session, whose variables would make the claude.exe started here take that session's identity."""
  token = wintypes.HANDLE()
  if not advapi32.OpenProcessToken(kernel32.GetCurrentProcess(), 0x0008 | 0x0002, ctypes.byref(token)):
    raise windowsFailure("open this process's token")
  block = ctypes.c_void_p()
  try:
    if not userenv.CreateEnvironmentBlock(ctypes.byref(block), token, False):
      raise windowsFailure("read the sign-in environment")
  finally:
    kernel32.CloseHandle(token)
  try:
    environment = {}
    offset = 0
    while True:
      entry = ctypes.wstring_at(block.value + offset)
      if not entry:
        return environment
      name, _, value = entry.partition("=")
      if name:
        environment[name] = value
      offset += (len(entry) + 1) * ctypes.sizeof(ctypes.c_wchar)
  finally:
    userenv.DestroyEnvironmentBlock(block)


class KillingJob:
  """A job object that ends every process in it when it is closed, so claude.exe and anything it starts go with it."""

  def __init__(self):
    self.handle = kernel32.CreateJobObjectW(None, None)
    if not self.handle:
      raise windowsFailure("create a job object")
    limits = (ctypes.c_byte * 144)()
    ctypes.cast(ctypes.byref(limits, 16), ctypes.POINTER(wintypes.DWORD))[0] = 0x2000
    if not kernel32.SetInformationJobObject(self.handle, 9, limits, ctypes.sizeof(limits)):
      failure = windowsFailure("set the job object to kill on close")
      self.close()
      raise failure

  def take(self, processID):
    process = kernel32.OpenProcess(0x0100 | 0x0001, False, processID)
    if not process:
      raise windowsFailure("open claude.exe's process")
    try:
      if not kernel32.AssignProcessToJobObject(self.handle, process):
        raise windowsFailure("put claude.exe in its job object")
    finally:
      kernel32.CloseHandle(process)

  def close(self):
    if self.handle:
      kernel32.CloseHandle(self.handle)
      self.handle = None

def claudeCommand(environment):
  found = shutil.which("claude.exe", path=environment.get("Path") or environment.get("PATH"))
  if found is None:
    raise UsageError("claude.exe is not on the sign-in PATH")
  return [found]


def askUsage(command, folder, environment, waitSeconds=answerSeconds):
  """Starts command (claude.exe, or a stand-in) with the usage arguments in folder, asks it for its usage, and
  returns the answer's object. The process is ended however this returns."""
  os.makedirs(folder, exist_ok=True)
  job = KillingJob()
  try:
    process = subprocess.Popen([*command, *claudeArguments], cwd=folder, env=environment, stdin=subprocess.PIPE,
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

    def request(requestID, subtype):
      process.stdin.write(json.dumps({"type": "control_request", "request_id": requestID, "request": {"subtype": subtype}})
        .encode("utf-8") + b"\n")
      process.stdin.flush()
      while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
          raise UsageError(f"claude.exe did not answer {subtype} within {waitSeconds:.0f} seconds")
        try:
          line = lines.get(timeout=remaining)
        except queue.Empty:
          continue
        if line is None:
          process.wait(exitSeconds)
          tail = b"".join(errorTail).decode("utf-8", "replace").strip()[-200:]
          raise UsageError(f"claude.exe ended with code {process.returncode} before answering {subtype}: {tail or '(no error output)'}")
        try:
          message = json.loads(line)
        except json.JSONDecodeError as error:
          raise UsageError(f"claude.exe wrote a line that is not JSON: {error}") from error
        if not isinstance(message, dict) or message.get("type") != "control_response":
          continue
        response = field(message, "response", (dict,), "control_response.")
        if response.get("request_id") != requestID:
          continue
        if field(response, "subtype", (str,), "control_response.response.") != "success":
          raise UsageError(f"claude.exe refused {subtype}: {str(response.get('error'))[:200]}")
        return field(response, "response", (dict,), "control_response.response.")

    request("initialize", "initialize")
    answer = request("usage", "get_usage")
    process.stdin.close()
    try:
      process.wait(exitSeconds)
    except subprocess.TimeoutExpired:
      pass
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


def readUsage(command=None, folder=None):
  environment = signInEnvironment()
  return parseUsage(askUsage(command or claudeCommand(environment), folder or usageFolder(), environment))


def shownValues(usage, now):
  """The body's value for each light: a whole percent, or None for unknown."""
  if usage is None:
    return {name: None for name in lightNames}
  values = {"week": usage.week.shownPercent(now) if usage.week else None}
  for model, name in scopedLights.items():
    limit = usage.models.get(model)
    values[name] = limit.shownPercent(now) if limit else None
  return values


def show(values, pipe=body.pipeName):
  for name in lightNames:
    value = values[name]
    body.sendCommand(f"usage {name} {'unknown' if value is None else value}", pipe)


def notedValues(offerBook, now):
  """The body's values for the offers noted in offerBook, unknown when it cannot be read."""
  try:
    return offers.bodyValues(offerBook.current(now))
  except (offers.OfferError, OSError) as error:
    log.warning(f"the offers noted are unknown: {error}")
    return offers.unknownValues


def showOffers(values, pipe=body.pipeName):
  for name, value in values.items():
    body.sendCommand(f"offer {name} {value}", pipe)


def observeResets(resets, usage, now):
  """Tells resets the next reset of each window the usage reports, and returns the names of the windows that started
  over."""
  started = []
  if usage.week is not None and resets.observe("week", usage.week.resetsAt, now):
    started.append("week")
  for model, name in scopedLights.items():
    limit = usage.models.get(model)
    if limit is not None and resets.observe(name, limit.resetsAt, now):
      started.append(name)
  return started


def watchUsage(read=readUsage, pipe=body.pipeName, stop=None, poll=pollSeconds, jitter=pollJitterSeconds,
    longestBackOff=longestBackOffSeconds, refresh=refreshSeconds, resets=None, offerBook=None):
  """Keeps the body's usage lights on the plan's usage until stop is set: asks every poll seconds (give or take
  jitter), backing off up to longestBackOff while asking fails, and sends the values every refresh seconds so that a
  restarted body has them and the body's hold does not lapse. A failed ask shows unknown and logs why. Each answer is
  also given to resets, when there is one, to notice a week starting over, and to offerBook, when there is one, to
  notice a free reset being used; the offers it holds are sent with the values."""
  stop = stop or threading.Event()
  woken = resend.listen()
  usage = None
  nextAsk = time.monotonic()
  backOff = poll
  shown = None
  while not stop.is_set():
    if time.monotonic() >= nextAsk:
      try:
        usage = read()
        backOff = poll
        if resets is not None:
          observeResets(resets, usage, datetime.datetime.now(datetime.timezone.utc))
        if offerBook is not None and usage.week is not None:
          offerBook.observeClaudeWeek(usage.week.percent, usage.week.resetsAt, datetime.datetime.now(datetime.timezone.utc))
      except (UsageError, OSError, resetsModule.ResetError, offers.OfferError) as error:
        usage = None
        backOff = min(backOff * 2, longestBackOff)
        log.warning(f"the usage is unknown: {error}")
      nextAsk = time.monotonic() + max(0.0, (poll if usage is not None else backOff) + random.uniform(-jitter, jitter))
    values = shownValues(usage, datetime.datetime.now(datetime.timezone.utc))
    try:
      show(values, pipe)
      if values != shown:
        log.info("the usage shown is " + ", ".join(f"{name} {values[name] if values[name] is not None else 'unknown'}" for name in lightNames))
        shown = values
      if offerBook is not None:
        showOffers(notedValues(offerBook, datetime.datetime.now(datetime.timezone.utc)), pipe)
    except body.BodyNotRunning:
      pass
    except body.BodyError as error:
      log.warning(f"the usage was not shown: {error}")
    waitToSend(stop, woken, min(refresh, max(0.05, nextAsk - time.monotonic())))


def showPetReset(window, pipe=body.pipeName):
  """Tells the body's pet that window started over, before the new window's value reaches it."""
  try:
    body.sendCommand(f"pet reset {window}", pipe)
  except body.BodyNotRunning:
    pass
  except body.BodyError as error:
    log.warning(f"the {window} reset was not shown: {error}")


def shownCredits(credits):
  """The body's voice value: the whole percent of the month's credits used, 100 only once none are left."""
  if credits.used >= credits.limit:
    return 100
  return min(99, wholePercent(credits.percent()))


def watchVoiceCredits(resets, read=voice.readCredits, pipe=body.pipeName, stop=None, poll=pollSeconds, jitter=pollJitterSeconds,
    longestBackOff=longestBackOffSeconds, refresh=refreshSeconds):
  """Keeps the body's voice pet on ElevenLabs' credits until stop is set: reads them every poll seconds (give or take
  jitter), backing off up to longestBackOff while reading fails, and sends the value every refresh seconds. Each
  reading's reset time goes to resets to notice the month starting over, which is shown on the pet."""
  stop = stop or threading.Event()
  woken = resend.listen()
  shown = None
  nextRead = time.monotonic()
  backOff = poll
  while not stop.is_set():
    if time.monotonic() >= nextRead:
      try:
        credits = read()
        shown = shownCredits(credits)
        if resets.observe("voice", credits.resetsAt, datetime.datetime.now(datetime.timezone.utc)):
          showPetReset("voice", pipe)
        backOff = poll
      except (voice.VoiceError, resetsModule.ResetError, OSError) as error:
        shown = None
        backOff = min(backOff * 2, longestBackOff)
        log.warning(f"ElevenLabs' credits are unknown: {error}")
      nextRead = time.monotonic() + max(0.0, (poll if shown is not None else backOff) + random.uniform(-jitter, jitter))
    try:
      body.sendCommand(f"pet voice {'unknown' if shown is None else shown}", pipe)
    except body.BodyNotRunning:
      pass
    except body.BodyError as error:
      log.warning(f"the voice credits were not shown: {error}")
    waitToSend(stop, woken, min(refresh, max(0.05, nextRead - time.monotonic())))
