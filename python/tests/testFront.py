import json
import os
import tempfile
import unittest

import anyio

from galenaMcp.front import Front, WorkerError, galenaWorker


class FrontTests(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    self.definitionPath = os.path.join(self.folder.name, "worker.json")
    self.notifications = 0

  def define(self, version, tools, instructions="first", failToStart=False):
    with open(self.definitionPath, "w", encoding="utf-8") as definitionFile:
      json.dump({"version": version, "tools": tools, "instructions": instructions, "failToStart": failToStart},
        definitionFile)

  async def notify(self):
    self.notifications += 1

  def withFront(self, work, workerArguments=None):
    async def run():
      async with anyio.create_task_group() as taskGroup:
        front = Front(taskGroup, workerArguments or ["-m", "tests.standInWorker", self.definitionPath])
        await front.start()
        try:
          return await work(front)
        finally:
          await front.stop()
    return anyio.run(run)

  async def text(self, front, name, arguments=None):
    result = await front.call(name, arguments or {}, self.notify)
    return result.is_error, result.content[0].text

  def testCallsReachTheWorkerAndReloadServesTheNewCode(self):
    self.define(1, ["alpha", "beta"])

    async def work(front):
      before = await self.text(front, "alpha", {"text": "hi"})
      self.define(2, ["alpha", "gamma"], instructions="second")
      reloaded = await front.call("reloadGalena", {}, self.notify)
      after = await self.text(front, "alpha")
      gone = await self.text(front, "beta")
      return before, reloaded.structured_content, after, gone, sorted(tool.name for tool in front.tools())

    before, changes, after, gone, names = self.withFront(work)
    self.assertEqual(before, (False, "alpha 1 hi"))
    self.assertEqual(changes, {"added": ["gamma"], "removed": ["beta"], "changed": ["alpha"],
      "instructionsChanged": True})
    self.assertEqual(after, (False, "alpha 2"))
    self.assertEqual(gone, (True, "galena has no tool beta"))
    self.assertEqual(names, ["alpha", "gamma", "reloadGalena", "slow"])
    self.assertEqual(self.notifications, 1)

  def testABuildThatFailsToStartLeavesTheRunningOne(self):
    self.define(1, ["alpha"])

    async def work(front):
      self.define(2, ["alpha"], failToStart=True)
      refused = await self.text(front, "reloadGalena")
      return refused, await self.text(front, "alpha")

    refused, still = self.withFront(work)
    self.assertTrue(refused[0])
    self.assertRegex(refused[1], "^Galena's tools did not start: .*; their stderr ends: this build does not start; the "
      "running tools stay$")
    self.assertEqual(still, (False, "alpha 1"))
    self.assertEqual(self.notifications, 0)

  def testReloadIsRefusedWhileACallRuns(self):
    self.define(1, ["alpha"])
    release = os.path.join(self.folder.name, "release")

    async def work(front):
      results = {}

      async def slowCall():
        results["slow"] = await self.text(front, "slow", {"release": release})

      async with anyio.create_task_group() as calls:
        calls.start_soon(slowCall)
        while front.running == 0:
          await anyio.sleep(0.01)
        results["reload"] = await self.text(front, "reloadGalena")
        open(release, "w").close()
      return results

    results = self.withFront(work)
    self.assertEqual(results["reload"], (True, "1 galena calls are running; reload when they finish"))
    self.assertEqual(results["slow"], (False, "released"))

  def testAWorkerThatFailsAtStartupStopsTheFront(self):
    self.define(1, ["alpha"], failToStart=True)
    with self.assertRaises(ExceptionGroup) as caught:
      self.withFront(lambda front: anyio.sleep(0))
    self.assertEqual([type(error) for error in caught.exception.exceptions], [WorkerError])
    self.assertRegex(str(caught.exception.exceptions[0]), "^Galena's tools did not start: .+")

  def testTheRealWorkerServesGalenasTools(self):
    async def work(front):
      return sorted(tool.name for tool in front.tools())

    self.assertEqual(self.withFront(work, galenaWorker),
      ["ask", "awaitAnswer", "forgetOffer", "forgetPhrase", "gesture", "greet", "listLines", "listPhrases",
        "noteOffer", "readPlans", "reloadGalena", "restartBody", "savePhrase", "say", "sayPhrase", "setMood", "showSecret",
        "stopSpeaking", "useCodexReset", "withdrawQuestion", "writeLine"])


if __name__ == "__main__":
  unittest.main()
