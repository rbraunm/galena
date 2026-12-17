import datetime
import json
import os
import re
import subprocess
import sys
import tempfile
import time
import unittest

from galenaClient import body
from runningBody import RunningBody, bodyProgram, testOptions, writeTone

testsFolder = os.path.dirname(os.path.abspath(__file__))
serverArguments = ["remote-control", "--name", "Galena", "--spawn", "same-dir", "--capacity", "1"]


class KeptSession(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.removeFolder)
    self.path = lambda *names: os.path.join(self.folder.name, *names)
    self.home = self.path("home folder")
    os.makedirs(self.home)
    os.makedirs(self.path("state", "lines"))
    self.pointerPath = self.path("projects", re.sub("[^A-Za-z0-9]", "-", self.home), "bridge-pointer.json")
    self.control = {"loggedIn": True, "registers": "env_first", "pointerPath": self.pointerPath, "exitAfterStarts": 0}
    self.writeControl()
    self.claude = self.path("claude.cmd")
    with open(self.claude, "w", encoding="ascii", newline="\r\n") as command:
      command.write(f'@"{sys.executable}" "{os.path.join(testsFolder, "standInClaude.py")}" "{self.path("control.json")}" %*\n')
    self.settings = {"home": self.home, "claude": self.claude, "projects": self.path("projects"), "state": self.path("state"),
      "maximumStarts": 3, "maximumMismatches": 2, "stableRunSeconds": 0, "restartDelaySeconds": 1,
      "failedStartDelaySeconds": 1, "registrationWaitSeconds": 8, "loginCheckSeconds": 1}
    self.addCleanup(self.stopStandIns)

  def removeFolder(self):
    # Windows keeps a program's files locked for a moment after its process has gone.
    deadline = time.monotonic() + 10
    while True:
      try:
        self.folder.cleanup()
        return
      except OSError:
        if time.monotonic() >= deadline:
          raise
        time.sleep(0.2)

  def stopStandIns(self):
    for start in self.lines("serverStarts.jsonl"):
      subprocess.run(["taskkill", "/PID", str(start["pid"]), "/T", "/F"], capture_output=True)

  def writeControl(self, **changes):
    self.control.update(changes)
    partial = self.path("control.partial")
    with open(partial, "w", encoding="utf-8") as controlFile:
      json.dump(self.control, controlFile)
    os.replace(partial, self.path("control.json"))

  def pin(self, environment):
    """As a session that has run before leaves things: the environment pinned, the pointer and its backup naming it."""
    with open(self.path("state", "pinnedEnvironment.txt"), "w", encoding="ascii") as pinFile:
      pinFile.write(environment + "\n")
    os.makedirs(os.path.dirname(self.pointerPath), exist_ok=True)
    for pointer in (self.pointerPath, self.path("state", "bridge-pointer.backup.json")):
      with open(pointer, "w", encoding="utf-8") as pointerFile:
        json.dump({"environmentId": environment, "pid": 1}, pointerFile)

  def startBody(self, **changes):
    self.settings.update(changes)
    with open(self.path("settings.txt"), "w", encoding="utf-8") as settingsFile:
      settingsFile.write("".join(f"{key}={value}\n" for key, value in self.settings.items()))
    running = RunningBody(self.path("place.txt"), self.path("settings.txt"), closeCommand="shutdown")
    self.addCleanup(running.close)
    return running

  def lines(self, name):
    if not os.path.exists(self.path(name)):
      return []
    with open(self.path(name), encoding="utf-8") as recorded:
      return [json.loads(line) for line in recorded]

  def starts(self):
    return [{"arguments": start["arguments"], "folder": start["folder"]} for start in self.lines("serverStarts.jsonl")]

  def journal(self):
    with open(self.path("state", "logs", f"galena-{datetime.date.today().isoformat()}.log"), encoding="utf-8") as journal:
      return journal.read()

  def heartbeatAge(self):
    return time.time() - os.path.getmtime(self.path("heartbeat.txt"))

  def refusedStart(self, *options):
    refused = subprocess.run([bodyProgram, "--pipe", "galenaTestRefused", *testOptions(self.path("place.txt"),
      self.path("settings.txt")), *options], capture_output=True, timeout=30)
    return refused.returncode, refused.stderr.decode().strip()

  def testAPinnedSessionStartsHiddenInItsFolderWithASignInEnvironmentAndShowsReady(self):
    self.pin("env_first")
    running = self.startBody()
    self.assertEqual(running.within(20, "link", "ready"), "ready")
    self.assertEqual(self.starts(), [{"arguments": serverArguments, "folder": self.home}])
    self.assertEqual([start["marker"] for start in self.lines("serverStarts.jsonl")], [None])
    self.assertNotIn("shown in a terminal", self.journal())
    self.assertIn("[INFO] the server joined the pinned environment env_first", self.journal())
    with open(self.path("state", "bridge-pointer.backup.json"), encoding="utf-8") as backup:
      self.assertEqual(json.load(backup)["environmentId"], "env_first")

  def testSignedOutItShowsLoginSaysItsLineOnceAndStartsOnceSignedIn(self):
    self.pin("env_first")
    self.writeControl(loggedIn=False)
    writeTone(self.path("state", "lines", "login.wav"), 0.3)
    running = self.startBody()
    self.assertEqual(running.within(20, "link", "login"), "login")
    self.assertEqual(running.within(5, "button", "shown"), "shown")
    time.sleep(3)
    self.assertEqual(self.starts(), [])
    self.assertEqual(self.journal().count("[INFO] said the recorded line login.wav"), 1)
    self.writeControl(loggedIn=True)
    self.assertEqual(running.within(20, "link", "ready"), "ready")
    self.assertEqual(running.send("button"), "hidden")
    self.assertEqual(len(self.starts()), 1)

  def testAServerThatExitsIsStartedAgain(self):
    self.pin("env_first")
    self.writeControl(exitAfterStarts=1)
    running = self.startBody()
    self.assertEqual(running.within(30, "link", "ready"), "ready")
    self.assertEqual(len(self.starts()), 2)
    self.assertRegex(self.journal(), r"\[WARN\] the server exited with code 0x00000003 after \d+ s; restarting in 1 s\. "
      r"Server said: the stand-in server was told to exit")

  def testAServerThatKeepsExitingMakesItGiveUpWithTheLightDown(self):
    self.pin("env_first")
    self.writeControl(exitAfterStarts=99)
    writeTone(self.path("state", "lines", "gaveUp.wav"), 0.3)
    running = self.startBody()
    deadline = time.monotonic() + 60
    while "[ERROR]" not in self.journal() and time.monotonic() < deadline:
      time.sleep(0.2)
    self.assertRegex(self.journal(), r"\[ERROR\] Claude Code Remote Control exited 3 times in 10 minutes\. Server said: the "
      r"stand-in server was told to exit Galena has stopped trying; its power button tries again\.")
    self.assertEqual(running.within(5, "link", "down"), "down")
    self.assertEqual(running.within(5, "button", "shown"), "shown")
    self.assertEqual(len(self.starts()), 3)
    time.sleep(1)
    self.assertEqual(self.journal().count("[INFO] said the recorded line gaveUp.wav"), 1)

  def testPressingThePowerButtonAfterItGaveUpTriesAgain(self):
    self.pin("env_first")
    self.writeControl(exitAfterStarts=99)
    running = self.startBody()
    self.assertEqual(running.within(60, "button", "shown"), "shown")
    self.writeControl(exitAfterStarts=0)
    self.assertEqual(running.send("press"), "")
    self.assertEqual(running.within(20, "link", "ready"), "ready")
    self.assertEqual(running.send("button"), "hidden")
    self.assertEqual(len(self.starts()), 4)
    self.assertIn("[INFO] trying again at the press of the power button", self.journal())

  def testAFirstStartThatRegistersHiddenIsPinnedWithNoButtonAndNoWindow(self):
    running = self.startBody()
    self.assertEqual(running.within(20, "link", "ready"), "ready")
    self.assertEqual(running.send("button"), "hidden")
    self.assertNotIn("shown in a terminal", self.journal())
    with open(self.path("state", "pinnedEnvironment.txt"), encoding="ascii") as pinFile:
      self.assertEqual(pinFile.read().strip(), "env_first")
    self.assertIn("[INFO] pinned environment env_first", self.journal())

  def testAFirstStartThatEndsUnregisteredShowsThePowerButtonAndOpensNothing(self):
    self.writeControl(registers=None, exitAfterStarts=99)
    running = self.startBody()
    self.assertEqual(running.within(20, "button", "shown"), "shown")
    self.assertEqual(running.send("link"), "down")
    time.sleep(3)
    self.assertEqual(len(self.starts()), 1)
    self.assertNotIn("shown in a terminal", self.journal())
    self.assertIn("[WARN] the first start, hidden, ended without registering an environment. Server said: the stand-in server "
      "was told to exit Claude Code may need to ask something in a terminal: the power button opens one", self.journal())
    self.assertFalse(os.path.exists(self.path("state", "pinnedEnvironment.txt")))

  def testAFirstStartThatNeverRegistersIsStoppedAndShowsThePowerButton(self):
    self.writeControl(registers=None)
    running = self.startBody(registrationWaitSeconds=2)
    self.assertEqual(running.within(20, "button", "shown"), "shown")
    self.assertIn("[WARN] the first start, hidden, did not register an environment within 2 s.", self.journal())
    time.sleep(1.5)
    self.assertGreater(self.heartbeatAge(), 1)
    self.assertEqual(len(self.starts()), 1)
    self.assertFalse(os.path.exists(self.path("state", "session.txt")))

  def testAMissingRecordingIsNotedAndTheSessionIsStillKept(self):
    self.pin("env_first")
    self.writeControl(loggedIn=False)
    running = self.startBody()
    self.assertEqual(running.within(20, "link", "login"), "login")
    self.assertIn("[WARN] a line was not said: there is no recording at " + self.path("state", "lines", "login.wav"), self.journal())
    self.writeControl(loggedIn=True)
    self.assertEqual(running.within(20, "link", "ready"), "ready")

  def testShutdownStopsTheServerWithTheBody(self):
    self.pin("env_first")
    running = self.startBody()
    self.assertEqual(running.within(20, "link", "ready"), "ready")
    self.assertLess(self.heartbeatAge(), 2)
    self.assertEqual(running.close(), 0)
    time.sleep(1.5)
    self.assertGreater(self.heartbeatAge(), 1)
    self.assertFalse(os.path.exists(self.path("state", "session.txt")))

  def testQuitLeavesTheServerForTheNextBodyToPickUp(self):
    self.pin("env_first")
    first = self.startBody()
    self.assertEqual(first.within(20, "link", "ready"), "ready")
    first.send("quit")
    self.assertEqual(first.process.wait(20), 0)
    time.sleep(1.5)
    self.assertLess(self.heartbeatAge(), 1)
    second = self.startBody()
    self.assertEqual(second.within(10, "link", "ready"), "ready")
    self.assertEqual(len(self.starts()), 1)
    self.assertRegex(self.journal(), r"\[INFO\] picked up the running server \(pid \d+\)")
    self.assertEqual(second.close(), 0)
    time.sleep(1.5)
    self.assertGreater(self.heartbeatAge(), 1)

  def testAServerLeftWaitingOnItsFirstStartIsStoppedNotPickedUp(self):
    self.writeControl(registers=None)
    first = self.startBody(registrationWaitSeconds=60)
    self.assertEqual(first.within(20, "link", "starting"), "starting")
    deadline = time.monotonic() + 20
    while not self.lines("serverStarts.jsonl") and time.monotonic() < deadline:
      time.sleep(0.1)
    first.send("quit")
    self.assertEqual(first.process.wait(20), 0)
    self.writeControl(registers="env_first")
    second = self.startBody()
    self.assertEqual(second.within(20, "link", "ready"), "ready")
    left = self.lines("serverStarts.jsonl")[0]["pid"]
    self.assertRegex(self.journal(), r"\[WARN\] stopped the server left by an earlier body \(pid \d+\): it had not registered an "
      r"environment")
    self.assertEqual(len(self.starts()), 2)
    alive = subprocess.run(["tasklist", "/FI", f"PID eq {left}", "/NH"], capture_output=True, text=True).stdout
    self.assertNotIn(str(left), alive)

  def testAServerThatJoinsAnotherEnvironmentIsStoppedAndThePointerPutBack(self):
    self.pin("env_first")
    self.writeControl(registers="env_stranger")
    running = self.startBody()
    deadline = time.monotonic() + 60
    while "[ERROR]" not in self.journal() and time.monotonic() < deadline:
      time.sleep(0.2)
    self.assertRegex(self.journal(), r"\[ERROR\] Claude Code Remote Control registered a new environment instead of the "
      r"pinned env_first 2 times in a row\.")
    self.assertEqual(running.within(5, "link", "down"), "down")
    self.assertEqual(running.within(5, "button", "shown"), "shown")
    with open(self.pointerPath, encoding="utf-8") as pointer:
      self.assertEqual(json.load(pointer)["environmentId"], "env_first")
    with open(self.path("state", "pinnedEnvironment.txt"), encoding="ascii") as pinFile:
      self.assertEqual(pinFile.read().strip(), "env_first")
    self.assertEqual(len(self.starts()), 2)
    time.sleep(1.5)
    self.assertGreater(self.heartbeatAge(), 1)

  def testSettingsWithAnUnknownKeyStopTheBody(self):
    with open(self.path("settings.txt"), "w", encoding="utf-8") as settingsFile:
      settingsFile.write(f"home={self.home}\ncolour=green\n")
    self.assertEqual(self.refusedStart(), (1, 'galena: the settings do not know the key "colour"'))

  def testSettingsWithoutAnExistingHomeStopTheBody(self):
    with open(self.path("settings.txt"), "w", encoding="utf-8") as settingsFile:
      settingsFile.write(f"home={self.path('absent')}\nclaude={self.claude}\n")
    self.assertEqual(self.refusedStart(),
      (1, "galena: the settings must name the session's folder: home=<an existing folder>"))

  def testDiagnosticWithNoSettingsIsRefused(self):
    self.assertEqual(self.refusedStart("--diagnostic"),
      (1, f"galena: there is no session to show: {self.path('settings.txt')} names no session"))

  def testSettingsWithoutAVolumePlayAtOneHundredAndTurningItKeepsTheSessionLines(self):
    self.pin("env_first")
    running = self.startBody()
    self.assertEqual(running.within(20, "link", "ready"), "ready")
    self.assertEqual(running.send("volume"), "100")
    self.assertEqual(running.send("volume 70"), "")
    with open(self.path("settings.txt"), encoding="utf-8", newline="") as settingsFile:
      self.assertEqual(settingsFile.read(), "".join(f"{key}={value}\r\n" for key, value in self.settings.items()) + "volume=70\r\n")
    self.assertEqual(running.send("link"), "ready")


class NoSession(unittest.TestCase):
  def testWithNoSettingsTheLinkStaysDown(self):
    with tempfile.TemporaryDirectory() as folder:
      running = RunningBody(os.path.join(folder, "place.txt"))
      try:
        self.assertEqual(running.send("link"), "down")
        with self.assertRaises(body.BodyError) as raised:
          running.send("link ready")
        self.assertEqual(str(raised.exception), 'unknown command "link ready"')
        self.assertEqual(running.send("button"), "hidden")
        with self.assertRaises(body.BodyError) as raised:
          running.send("press")
        self.assertEqual(str(raised.exception), "there is no power button to press")
      finally:
        running.close()


if __name__ == "__main__":
  unittest.main()
