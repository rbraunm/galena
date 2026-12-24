import copy
import datetime
import json
import os
import sys
import tempfile
import threading
import time
import unittest
import uuid
from unittest import mock

from galenaClient import body, codexUsage, resets, usage
from runningBody import RunningBody
from testUsage import processAlive

standIn = os.path.join(os.path.dirname(__file__), "standInCodex.py")
utc = datetime.timezone.utc
sessionEnds = 1797136848
weekEnds = 1797688837
answer = {"ordinaryUsageAllowed": True, "rateLimits": {"limitId": "codex", "limitName": None,
  "primary": {"usedPercent": 26, "windowDurationMins": 300, "resetsAt": sessionEnds},
  "secondary": {"usedPercent": 7, "windowDurationMins": 10080, "resetsAt": weekEnds},
  "credits": {"hasCredits": False, "unlimited": False, "balance": "0"}, "planType": "plus"}}
before = datetime.datetime(2026, 12, 13, tzinfo=utc)


def changed(edit):
  copied = copy.deepcopy(answer)
  edit(copied)
  return copied


class ParsedCodexUsage(unittest.TestCase):
  def testAnAnswerGivesTheSessionAndTheWeek(self):
    parsed = codexUsage.parseCodexUsage(answer)
    self.assertEqual(parsed, codexUsage.CodexUsage(
      codexUsage.Window(26.0, datetime.datetime.fromtimestamp(sessionEnds, utc)),
      codexUsage.Window(7.0, datetime.datetime.fromtimestamp(weekEnds, utc))))
    self.assertEqual(codexUsage.shownValues(parsed, before), {"session": 26, "week": 7})

  def testWindowsAreKnownByTheirLengthNotTheirSlot(self):
    swapped = changed(lambda edit: edit["rateLimits"].update(primary=answer["rateLimits"]["secondary"],
      secondary=answer["rateLimits"]["primary"]))
    self.assertEqual(codexUsage.shownValues(codexUsage.parseCodexUsage(swapped), before), {"session": 26, "week": 7})

  def testAWindowThatHasResetShowsNoneUsed(self):
    parsed = codexUsage.parseCodexUsage(answer)
    self.assertEqual(codexUsage.shownValues(parsed, datetime.datetime.fromtimestamp(sessionEnds, utc)), {"session": 0, "week": 7})

  def testAWindowNotBegunShowsItsPercent(self):
    idle = changed(lambda edit: edit["rateLimits"]["primary"].update(usedPercent=0, resetsAt=None))
    parsed = codexUsage.parseCodexUsage(idle)
    self.assertIsNone(parsed.session.resetsAt)
    self.assertEqual(codexUsage.shownValues(parsed, before), {"session": 0, "week": 7})

  def testWhatIsNotReportedIsUnknown(self):
    noWeek = changed(lambda edit: edit["rateLimits"].update(secondary=None))
    self.assertEqual(codexUsage.shownValues(codexUsage.parseCodexUsage(noWeek), before), {"session": 26, "week": None})
    self.assertEqual(codexUsage.shownValues(None, before), {"session": None, "week": None})

  def testFreeResetsHeldAreGivenByWhenTheyEnd(self):
    def credit(status, expiresAt):
      return {"id": "one", "resetType": "codexRateLimits", "status": status, "grantedAt": 1, "expiresAt": expiresAt}

    held = changed(lambda edit: edit.update(rateLimitResetCredits={"availableCount": 3, "credits": [credit("available", None),
      credit("available", weekEnds), credit("redeemed", sessionEnds), credit("available", sessionEnds)]}))
    self.assertEqual(codexUsage.parseCodexUsage(held).freeResets, (datetime.datetime.fromtimestamp(sessionEnds, utc),
      datetime.datetime.fromtimestamp(weekEnds, utc), None))
    counted = changed(lambda edit: edit.update(rateLimitResetCredits={"availableCount": 2, "credits": None}))
    self.assertEqual(codexUsage.parseCodexUsage(counted).freeResets, (None, None))
    none = changed(lambda edit: edit.update(rateLimitResetCredits=None))
    self.assertEqual(codexUsage.parseCodexUsage(none).freeResets, ())

  def testAnAnswerOfAnotherShapeIsAnError(self):
    shapes = [
      changed(lambda edit: edit.pop("rateLimits")),
      changed(lambda edit: edit["rateLimits"].pop("primary")),
      changed(lambda edit: edit["rateLimits"]["primary"].update(usedPercent="26")),
      changed(lambda edit: edit["rateLimits"]["primary"].update(usedPercent=101)),
      changed(lambda edit: edit["rateLimits"]["primary"].update(windowDurationMins=60)),
      changed(lambda edit: edit["rateLimits"]["primary"].update(windowDurationMins=None)),
      changed(lambda edit: edit["rateLimits"]["primary"].update(resetsAt="soon")),
      changed(lambda edit: edit["rateLimits"].update(secondary=answer["rateLimits"]["primary"])),
      changed(lambda edit: edit.update(rateLimitResetCredits={"credits": []})),
      changed(lambda edit: edit.update(rateLimitResetCredits={"availableCount": 1, "credits": [{"status": "available"}]})),
      [],
    ]
    for shape in shapes:
      with self.assertRaises(usage.UsageError, msg=json.dumps(shape)):
        codexUsage.parseCodexUsage(shape)


class AskedCodexUsage(unittest.TestCase):
  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.path = lambda name: os.path.join(folder.name, name)

  def ask(self, behaviour, waitSeconds=20):
    behaviourPath = self.path("behaviour.json")
    with open(behaviourPath, "w", encoding="utf-8") as written:
      json.dump(behaviour, written)
    try:
      with mock.patch.dict(os.environ, {"GALENA_TEST_MARKER": "from the tools"}):
        return codexUsage.askCodex("account/rateLimits/read", None, [sys.executable, standIn, behaviourPath], self.path("asking"),
          usage.signInEnvironment(), waitSeconds)
    finally:
      with open(behaviourPath + ".record.json", encoding="utf-8") as recordFile:
        self.record = json.load(recordFile)

  def testTheAnswerComesFromAHiddenAppServerWithTheSignInEnvironment(self):
    self.assertEqual(self.ask({"answer": answer}), answer)
    self.assertEqual(self.record["arguments"], ["app-server"])
    self.assertEqual(self.record["methods"][:3], ["initialize", "initialized", "account/rateLimits/read"])
    self.assertEqual(os.path.normcase(self.record["folder"]), os.path.normcase(self.path("asking")))
    self.assertFalse(self.record["consoleWindow"])
    self.assertNotIn("GALENA_TEST_MARKER", self.record["environmentNames"])
    self.assertFalse(processAlive(self.record["processID"]))

  def testARefusalIsAnError(self):
    with self.assertRaisesRegex(usage.UsageError, "codex app-server refused account/rateLimits/read: .*not signed in"):
      self.ask({"refuse": "not signed in"})

  def testAProcessThatEndsBeforeAnsweringIsAnError(self):
    with self.assertRaisesRegex(usage.UsageError, "codex app-server ended with code 3 before answering account/rateLimits/read"):
      self.ask({"exitAt": "account/rateLimits/read"})

  def testASilentProcessTimesOutAndIsEndedWithWhatItStarted(self):
    with self.assertRaisesRegex(usage.UsageError, "did not answer account/rateLimits/read within 3 seconds"):
      self.ask({"silent": True}, waitSeconds=3)
    self.assertFalse(processAlive(self.record["processID"]))
    self.assertFalse(processAlive(self.record["childID"]))


class UsedReset(unittest.TestCase):
  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.addCleanup(codexUsage.readAgain.clear)
    self.path = lambda name: os.path.join(folder.name, name)

  def use(self, behaviour, waitSeconds=20):
    """Uses a reset of the stand-in's, and returns the outcome and the key it was asked with."""
    behaviourPath = self.path("behaviour.json")
    with open(behaviourPath, "w", encoding="utf-8") as written:
      json.dump(behaviour, written)
    try:
      return codexUsage.useReset([sys.executable, standIn, behaviourPath], self.path("codex"), waitSeconds)
    finally:
      with open(behaviourPath + ".record.json", encoding="utf-8") as recordFile:
        record = json.load(recordFile)
      self.assertEqual(record["methods"][:3], ["initialize", "initialized", "account/rateLimitResetCredit/consume"])
      parameters = record["parameters"]["account/rateLimitResetCredit/consume"]
      self.assertEqual(list(parameters), ["idempotencyKey"])
      self.key = str(uuid.UUID(parameters["idempotencyKey"]))

  def testAUsedResetIsReadAgainAndTheNextOneHasItsOwnKey(self):
    codexUsage.readAgain.clear()
    self.assertEqual(self.use({"answer": {"outcome": "reset"}}), "reset")
    self.assertTrue(codexUsage.readAgain.is_set())
    first = self.key
    self.assertEqual(self.use({"answer": {"outcome": "nothingToReset"}}), "nothingToReset")
    self.assertNotEqual(self.key, first)

  def testAnAttemptWhoseAnswerWasLostIsTriedAgainUnderItsOwnKey(self):
    with self.assertRaisesRegex(usage.UsageError, "did not answer account/rateLimitResetCredit/consume within 3 seconds"):
      self.use({"silent": True}, waitSeconds=3)
    lost = self.key
    with self.assertRaisesRegex(usage.UsageError, "answered the reset with 'maybe'"):
      self.use({"answer": {"outcome": "maybe"}})
    self.assertEqual(self.key, lost)
    self.assertEqual(self.use({"answer": {"outcome": "alreadyRedeemed"}}), "alreadyRedeemed")
    self.assertEqual(self.key, lost)
    self.use({"answer": {"outcome": "reset"}})
    self.assertNotEqual(self.key, lost)


class WatchedCodexUsage(unittest.TestCase):
  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.folder = folder.name

  def startBody(self):
    running = RunningBody(os.path.join(self.folder, "place.txt"))
    self.addCleanup(running.close)
    return running

  def testTheWatcherShowsTheReadingAndNoticesTheSessionStartingOver(self):
    running = self.startBody()
    watch = resets.ResetWatch(os.path.join(self.folder, "resets.json"))
    now = datetime.datetime.now(utc)
    first = codexUsage.CodexUsage(codexUsage.Window(90.0, now - datetime.timedelta(minutes=1)),
      codexUsage.Window(30.0, now + datetime.timedelta(days=3)))
    second = codexUsage.CodexUsage(codexUsage.Window(1.0, now + datetime.timedelta(hours=5)), first.week)
    readings = [first, second]
    stop = threading.Event()

    def read():
      reading = readings.pop(0)
      if not readings:
        stop.set()
      return reading

    with self.assertLogs("galena.usage", "INFO") as logged:
      codexUsage.watchCodexUsage(watch, read=read, pipe=running.pipe, stop=stop, poll=0.05, jitter=0, refresh=0.02)
    self.assertEqual(running.send("pet"), "codexSession=1 codexWeek=30 voice=unknown")
    self.assertEqual(watch.lastReset("codexSession"), first.session.resetsAt)
    self.assertIsNone(watch.lastReset("codexWeek"))
    self.assertIn("INFO:galena.usage.codex:the Codex usage is session 1, week 30", logged.output)

  def testANewSessionIsToldToThePetBeforeItsValues(self):
    watch = resets.ResetWatch(os.path.join(self.folder, "resets.json"))
    now = datetime.datetime.now(utc)
    week = codexUsage.Window(30.0, now + datetime.timedelta(days=3))
    readings = [codexUsage.CodexUsage(codexUsage.Window(90.0, now - datetime.timedelta(minutes=1)), week),
      codexUsage.CodexUsage(codexUsage.Window(1.0, now + datetime.timedelta(hours=5)), week)]
    stop = threading.Event()
    sent = []

    def read():
      reading = readings.pop(0)
      if not readings:
        stop.set()
      return reading

    with mock.patch.object(body, "sendCommand", lambda line, pipe: sent.append(line) or ""), self.assertLogs("galena.usage", "INFO"):
      codexUsage.watchCodexUsage(watch, read=read, pipe="galenaTestCodex", stop=stop, poll=0.05, jitter=0, refresh=1)
    self.assertEqual(sent, ["pet codexSession 0", "pet codexWeek 30", "offer codexResets none", "pet reset codexSession",
      "pet codexSession 1", "pet codexWeek 30", "offer codexResets none"])

  def testTheFreeResetsHeldAreShownAndUnknownWhenTheReadFails(self):
    running = self.startBody()
    ends = datetime.datetime(2100, 1, 1, tzinfo=utc)
    held = codexUsage.CodexUsage(None, None, (ends, None))
    outcomes = [held, usage.UsageError("no answer")]
    offered = []
    stop = threading.Event()

    def read():
      if len(outcomes) == 1:
        offered.append(running.send("offer"))
        stop.set()
        raise outcomes[0]
      return outcomes.pop(0)

    with self.assertLogs("galena.usage.codex", "INFO"):
      codexUsage.watchCodexUsage(None, read=read, pipe=running.pipe, stop=stop, poll=0.05, jitter=0, refresh=0.02)
    self.assertEqual(offered, ["claudeResets=unknown codexResets=4102444800,never voiceResets=unknown claudeBoost=unknown"])
    self.assertEqual(running.send("offer"), "claudeResets=unknown codexResets=unknown voiceResets=unknown claudeBoost=unknown")

  def testAResendSendsTheValuesAtOnce(self):
    running = self.startBody()
    week = codexUsage.Window(30.0, datetime.datetime.now(utc) + datetime.timedelta(days=3))
    reading = codexUsage.CodexUsage(codexUsage.Window(12.0, None), week)
    stop = threading.Event()
    watcher = threading.Thread(target=codexUsage.watchCodexUsage,
      kwargs={"read": lambda: reading, "pipe": running.pipe, "stop": stop, "poll": 60, "jitter": 0, "refresh": 60})
    with self.assertLogs("galena.usage.codex", "INFO"):
      watcher.start()
      try:
        self.assertEqual(running.within(5, "pet", "codexSession=12 codexWeek=30 voice=unknown"), "codexSession=12 codexWeek=30 voice=unknown")
        running.send("pet codexSession unknown")
        running.send("pet codexWeek unknown")
        usage.resend.now()
        self.assertEqual(running.within(2, "pet", "codexSession=12 codexWeek=30 voice=unknown"), "codexSession=12 codexWeek=30 voice=unknown")
      finally:
        stop.set()
        usage.resend.now()
        watcher.join(10)

  def testAUsedResetIsReadOnceItHasSettled(self):
    self.addCleanup(codexUsage.readAgain.clear)
    running = self.startBody()
    window = lambda percent: codexUsage.Window(percent, datetime.datetime.now(utc) + datetime.timedelta(days=3))
    readings = [codexUsage.CodexUsage(None, window(90.0)), codexUsage.CodexUsage(None, window(0.0))]
    readAt = []
    stop = threading.Event()

    def read():
      readAt.append(time.monotonic())
      return readings.pop(0)

    watcher = threading.Thread(target=codexUsage.watchCodexUsage,
      kwargs={"read": read, "pipe": running.pipe, "stop": stop, "poll": 60, "jitter": 0, "refresh": 60, "settle": 1})
    with self.assertLogs("galena.usage.codex", "INFO"):
      watcher.start()
      try:
        before = "codexSession=unknown codexWeek=90 voice=unknown"
        self.assertEqual(running.within(5, "pet", before), before)
        used = time.monotonic()
        codexUsage.readAgain.set()
        usage.resend.now()
        after = "codexSession=unknown codexWeek=0 voice=unknown"
        self.assertEqual(running.within(5, "pet", after), after)
        self.assertEqual(len(readAt), 2)
        self.assertGreaterEqual(readAt[1] - used, 1)
      finally:
        stop.set()
        usage.resend.now()
        watcher.join(10)

  def testAFailedReadShowsUnknownAndIsLogged(self):
    running = self.startBody()
    running.send("pet codexSession 40")
    running.send("pet codexWeek 12")
    stop = threading.Event()

    def read():
      stop.set()
      raise usage.UsageError("codex.exe is not on the sign-in PATH")

    with self.assertLogs("galena.usage.codex", "INFO") as logged:
      codexUsage.watchCodexUsage(None, read=read, pipe=running.pipe, stop=stop, poll=0.05, jitter=0, refresh=0.02)
    self.assertEqual(running.send("pet"), "codexSession=unknown codexWeek=unknown voice=unknown")
    self.assertIn("WARNING:galena.usage.codex:the Codex usage is unknown: codex.exe is not on the sign-in PATH", logged.output)


if __name__ == "__main__":
  unittest.main()
