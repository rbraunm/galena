import os
import tempfile
import time
import unittest
import uuid

from galenaClient import body, deploy
from runningBody import bodyProgram


class RestartBody(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.removeFolder)
    self.pipe = f"galenaTest{uuid.uuid4().hex}"
    self.addCleanup(deploy.stopBody, self.pipe)
    self.installed = os.path.join(self.folder.name, "installed", "galena.exe")
    self.options = ("--hidden", "--silent", "--place", os.path.join(self.folder.name, "place.txt"))

  def removeFolder(self):
    # Windows keeps a program's file locked for a moment after its process has gone.
    deadline = time.monotonic() + 10
    while True:
      try:
        self.folder.cleanup()
        return
      except PermissionError:
        if time.monotonic() >= deadline:
          raise
        time.sleep(0.1)

  def restart(self):
    return deploy.restartBody(bodyProgram, self.installed, self.pipe, self.options)

  def testWithNoBodyRunningItInstallsTheBuildAndStartsIt(self):
    self.assertEqual(self.restart(), "mood=neutral speaking=0 queued=0")
    with open(bodyProgram, "rb") as build, open(self.installed, "rb") as installed:
      self.assertEqual(installed.read(), build.read())

  def testARunningBodyIsReplacedAndComesBackWhereItWas(self):
    self.restart()
    body.sendCommand("mood dry", self.pipe)
    body.sendCommand("move 140 90", self.pipe)
    self.assertEqual(self.restart(), "mood=neutral speaking=0 queued=0")
    self.assertEqual(body.sendCommand("where", self.pipe), "140 90")

  def testAMissingBuildIsRefusedAndTheRunningBodyStays(self):
    self.restart()
    body.sendCommand("mood dry", self.pipe)
    missing = os.path.join(self.folder.name, "absent.exe")
    with self.assertRaises(deploy.DeployError) as raised:
      deploy.restartBody(missing, self.installed, self.pipe, self.options)
    self.assertEqual(str(raised.exception), f"there is no body build at {missing}; build the body first")
    self.assertEqual(body.sendCommand("status", self.pipe), "mood=dry speaking=0 queued=0")

  def testStopBodyLeavesNoBodyOnThePipe(self):
    self.restart()
    deploy.stopBody(self.pipe)
    with self.assertRaises(body.BodyNotRunning):
      body.sendCommand("status", self.pipe)
    deploy.stopBody(self.pipe)


if __name__ == "__main__":
  unittest.main()
