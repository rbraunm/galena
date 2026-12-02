import colorsys
import contextlib
import io
import json
import math
import os
import subprocess
import sys
import tempfile
import threading
import time
import unittest

from galenaClient import body, statusLine, usage
from picture import Picture
from runningBody import RunningBody, bodyProgram, testOptions

outOfRange = ["101", "-1", "42.5", "high", "1000", " 42", "Unknown", "0x10"]
scale = 2
ledCenter = (341 * scale, 121 * scale)
shadeColor = (216, 208, 189, 255)
shellColor = (241, 236, 223, 255)
outlineColor = (22, 19, 15, 255)
knobInkColor = (74, 65, 54, 255)
transparent = (0, 0, 0, 0)
lightColors = {"calm": 0x64b9ff, "amber": 0xffb61c, "red": 0xe8262a}


def hueOf(color):
  red, green, blue = (channel / 255 for channel in color[:3])
  return colorsys.rgb_to_hsv(red, green, blue)[0] * 360


def rgbOf(value):
  return (value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF


def hueOfHex(value):
  return hueOf(rgbOf(value))


def hueApart(first, second):
  apart = abs(first - second) % 360
  return min(apart, 360 - apart)


def onLED(dx, dy):
  return ledCenter[0] + dx, ledCenter[1] + dy


core = onLED(2, 1)
glowBeside = onLED(6 * scale, 0)
insidePill = (366 * scale, ledCenter[1])
pillLeftEdge = (362 * scale - 1, ledCenter[1])
pinMarkOnLight = onLED(8, 0)
pinMarkOnRing = onLED(9, 0)


class Folder(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    self.path = lambda name: os.path.join(self.folder.name, name)

  def writeFile(self, name, text):
    with open(self.path(name), "w", encoding="utf-8", newline="") as written:
      written.write(text)
    return self.path(name)


class UsageCommand(Folder):
  def startBody(self, settings=None):
    settingsPath = self.writeFile("settings.txt", settings) if settings is not None else None
    running = RunningBody(self.path("place.txt"), settingsPath)
    self.addCleanup(running.close)
    return running

  def testTheUsageIsUnknownUntilAClientSendsIt(self):
    self.assertEqual(self.startBody().send("usage"), "unknown")

  def testASentUsageIsAnsweredBackAndUnknownClearsIt(self):
    running = self.startBody()
    for value in ("42", "0", "100", "75"):
      self.assertEqual(running.send(f"usage {value}"), "")
      self.assertEqual(running.send("usage"), value)
    self.assertEqual(running.send("usage unknown"), "")
    self.assertEqual(running.send("usage"), "unknown")

  def testAUsageOutsideTheRangeIsRefusedAndTheShownValueStays(self):
    running = self.startBody()
    running.send("usage 42")
    for value in outOfRange:
      with self.assertRaises(body.BodyError) as raised:
        running.send(f"usage {value}")
      self.assertEqual(str(raised.exception), f'usage takes a whole number from 0 to 100 or unknown, not "{value}"')
    self.assertEqual(running.send("usage"), "42")

  def testTheUsageIsNotKeptInTheSettingsNorByTheNextBody(self):
    running = self.startBody("volume=90\n")
    running.send("usage 88")
    with open(self.path("settings.txt"), encoding="utf-8") as settingsFile:
      self.assertEqual(settingsFile.read(), "volume=90\n")
    self.assertEqual(running.close(), 0)
    self.assertEqual(self.startBody("volume=90\n").send("usage"), "unknown")

  def testAUsageNotSentAgainWithinTheHoldBecomesUnknown(self):
    running = self.startBody("usageHoldSeconds=1\n")
    running.send("usage 64")
    self.assertEqual(running.send("usage"), "64")
    self.assertEqual(running.within(5, "usage", "unknown"), "unknown")

  def testUsageSettingsAloneKeepNoSession(self):
    running = self.startBody("usageAmberAt=60\nusageRedAt=70\nusageEbb=off\nusageReducedMotion=on\nusageCalmVisible=off\n")
    self.assertEqual(running.send("link"), "down")
    self.assertEqual(running.send("button"), "hidden")


class UsageSettings(Folder):
  def refusedStart(self, settings):
    settingsPath = self.writeFile("settings.txt", settings)
    refused = subprocess.run([bodyProgram, "--pipe", "galenaTestRefusedUsage", *testOptions(self.path("place.txt"), settingsPath)],
      capture_output=True, timeout=20)
    return refused.returncode, refused.stderr.decode().strip()

  def testThresholdsOutsideTheirRangesStopTheBodyWithoutADialog(self):
    for value in ("0", "100", "x", "", "-5", "7.5"):
      self.assertEqual(self.refusedStart(f"usageAmberAt={value}\n"),
        (1, f'galena: the setting usageAmberAt takes a whole number from 1 to 99, not "{value}"'))
    for value in ("1", "101", "ninety"):
      self.assertEqual(self.refusedStart(f"usageRedAt={value}\n"),
        (1, f'galena: the setting usageRedAt takes a whole number from 2 to 100, not "{value}"'))

  def testRedMustComeAfterAmber(self):
    self.assertEqual(self.refusedStart("usageAmberAt=80\nusageRedAt=80\n"),
      (1, "galena: the setting usageRedAt (80) must be greater than usageAmberAt (80)"))
    self.assertEqual(self.refusedStart("usageAmberAt=95\n"),
      (1, "galena: the setting usageRedAt (90) must be greater than usageAmberAt (95)"))

  def testSwitchesTakeOnlyTheirWords(self):
    self.assertEqual(self.refusedStart("usageEbb=yes\n"), (1, 'galena: the setting usageEbb takes on or off, not "yes"'))
    self.assertEqual(self.refusedStart("usageCalmVisible=1\n"), (1, 'galena: the setting usageCalmVisible takes on or off, not "1"'))
    self.assertEqual(self.refusedStart("usageReducedMotion=maybe\n"),
      (1, 'galena: the setting usageReducedMotion takes system, on or off, not "maybe"'))
    self.assertEqual(self.refusedStart("usageHoldSeconds=0\n"),
      (1, 'galena: the setting usageHoldSeconds takes a whole number from 1 to 86400, not "0"'))

  def testAnUnknownOrRepeatedUsageKeyStopsTheBody(self):
    self.assertEqual(self.refusedStart("usageColour=red\n"), (1, 'galena: the settings do not know the key "usageColour"'))
    self.assertEqual(self.refusedStart("usageEbb=on\nusageEbb=off\n"), (1, "galena: the settings name usageEbb twice"))


class RenderedUsage(Folder):
  def render(self, *options, settings="usageReducedMotion=off\n"):
    path = self.path("usage.png")
    if os.path.exists(path):
      os.remove(path)
    settingsPath = self.writeFile("render.txt", settings)
    done = subprocess.run([bodyProgram, "--render", path, "--scale", str(scale), "--settings", settingsPath, *options],
      capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stderr), (0, b""))
    return Picture(path)

  def assertLitIn(self, picture, band):
    self.assertLess(hueApart(hueOf(picture.pixel(*core)), hueOfHex(lightColors[band])), 6)
    towardLight = [channel - shade for channel, shade in zip(rgbOf(lightColors[band]), shadeColor)]
    towardGlow = [channel - shade for channel, shade in zip(picture.pixel(*glowBeside), shadeColor)]
    length = lambda vector: math.sqrt(sum(part * part for part in vector))
    self.assertGreater(length(towardGlow), 20)
    self.assertGreater(sum(a * b for a, b in zip(towardLight, towardGlow)) / (length(towardLight) * length(towardGlow)), 0.9)

  def testWithoutAUsageNothingIsDrawnOnThePanel(self):
    picture = self.render()
    self.assertEqual(picture.pixel(*ledCenter), shadeColor)
    self.assertEqual(picture.pixel(*insidePill), transparent)

  def testACalmUsageAtRestIsADimUnlitLightWithNoGlowAndNoPill(self):
    picture = self.render("--usage", "42")
    self.assertTrue(all(channel < 80 for channel in picture.pixel(*core)[:3]))
    self.assertEqual(picture.pixel(*glowBeside), shadeColor)
    self.assertEqual(picture.pixel(*insidePill), transparent)

  def testHoverShowsThePillInEveryState(self):
    for value, band in (("42", "calm"), ("82", "amber"), ("94", "red")):
      picture = self.render("--usage", value, "--hover")
      self.assertLitIn(picture, band)
      self.assertEqual(picture.pixel(*insidePill), shellColor, value)
      self.assertEqual(picture.pixel(*pillLeftEdge), knobInkColor, value)
    self.assertEqual(self.render("--usage", "unknown", "--hover").pixel(*insidePill), shellColor)

  def testAnAlertLightsWithoutAPillUntilHovered(self):
    for value, band in (("82", "amber"), ("94", "red")):
      picture = self.render("--usage", value)
      self.assertLitIn(picture, band)
      self.assertEqual(picture.pixel(*insidePill), transparent, value)
      self.assertLess(picture.pixel(*pillLeftEdge)[3], 16, value)

  def testTheBandsStartAtTheSettingsThresholds(self):
    settings = "usageReducedMotion=off\nusageAmberAt=40\nusageRedAt=60\n"
    self.assertLitIn(self.render("--usage", "39", "--hover", settings=settings), "calm")
    self.assertLitIn(self.render("--usage", "40", settings=settings), "amber")
    self.assertLitIn(self.render("--usage", "60", settings=settings), "red")
    self.assertTrue(all(channel < 80 for channel in self.render("--usage", "74").pixel(*core)[:3]))
    self.assertLitIn(self.render("--usage", "75"), "amber")
    self.assertLitIn(self.render("--usage", "90"), "red")

  def testPinningKeepsTheLightLitAndMarkedButShowsNoPillWithoutHover(self):
    for value, band in (("42", "calm"), ("82", "amber"), ("94", "red")):
      pinned = self.render("--usage", value, "--pinned")
      self.assertLitIn(pinned, band)
      self.assertEqual(pinned.pixel(*insidePill), transparent, value)
      pinMark = pinned.pixel(*pinMarkOnLight)
      unpinned = self.render("--usage", value, "--hover").pixel(*pinMarkOnLight)
      self.assertLess(sum(pinMark[:3]) + 60, sum(unpinned[:3]), value)

  def testAPinnedPillUnderThePointerHasTheDarkEdge(self):
    picture = self.render("--usage", "94", "--pinned", "--hover")
    self.assertLitIn(picture, "red")
    self.assertEqual(picture.pixel(*insidePill), shellColor)
    self.assertEqual(picture.pixel(*pillLeftEdge), outlineColor)

  def testAnUnknownUsageIsHiddenAtRestAndAHollowRingWhenHovered(self):
    self.assertEqual(self.render("--usage", "unknown").pixel(*ledCenter), shadeColor)
    picture = self.render("--usage", "unknown", "--hover")
    self.assertEqual(picture.pixel(*ledCenter), shellColor)
    self.assertEqual(picture.pixel(*onLED(6, 0)), outlineColor)
    self.assertEqual(picture.pixel(*pinMarkOnRing), shadeColor)
    self.assertEqual(picture.pixel(*glowBeside), shadeColor)

  def testAPinnedUnknownUsageKeepsItsMarkedRingWithoutAPill(self):
    picture = self.render("--usage", "unknown", "--pinned")
    self.assertEqual(picture.pixel(*ledCenter), shellColor)
    self.assertEqual(picture.pixel(*onLED(6, 0)), outlineColor)
    self.assertLess(sum(picture.pixel(*pinMarkOnRing)[:3]) + 150, sum(shadeColor[:3]))
    self.assertEqual(picture.pixel(*glowBeside), shadeColor)
    self.assertEqual(picture.pixel(*insidePill), transparent)

  def testWithCalmVisibleOffACalmUsageIsHiddenUntilHoveredOrPinned(self):
    settings = "usageReducedMotion=off\nusageCalmVisible=off\n"
    self.assertEqual(self.render("--usage", "42", settings=settings).pixel(*ledCenter), shadeColor)
    self.assertLitIn(self.render("--usage", "42", "--hover", settings=settings), "calm")
    self.assertLitIn(self.render("--usage", "42", "--pinned", settings=settings), "calm")
    self.assertLitIn(self.render("--usage", "82", settings=settings), "amber")

  def testTheEbbDimsTheGlowAndNeverChangesTheHue(self):
    halfPeriod = (3.0 - 0.6 * 0.4) / 2
    peak = self.render("--usage", "94", "--seconds", "0")
    trough = self.render("--usage", "94", "--seconds", str(halfPeriod))
    self.assertLess(hueApart(hueOf(peak.pixel(*core)), hueOf(trough.pixel(*core))), 2)
    self.assertGreater(min(peak.pixel(*core)[:3]), min(trough.pixel(*core)[:3]))
    distanceFromShade = lambda color: sum(abs(channel - shade) for channel, shade in zip(color[:3], shadeColor[:3]))
    self.assertGreater(distanceFromShade(peak.pixel(*glowBeside)), distanceFromShade(trough.pixel(*glowBeside)))
    self.assertLess(hueApart(hueOf(trough.pixel(*core)), hueOfHex(lightColors["red"])), 6)

  def testWithoutMotionTheLightHoldsItsMeanBrightness(self):
    for settings, extra in (("usageReducedMotion=on\n", ()), ("usageReducedMotion=off\nusageEbb=off\n", ()),
        ("usageReducedMotion=off\n", ("--asleep",))):
      pictures = []
      for seconds in ("0", "0.7", "1.38"):
        picture = self.render("--usage", "94", "--seconds", seconds, *extra, settings=settings)
        pictures.append((picture.pixel(*core), picture.pixel(*glowBeside)))
      self.assertEqual(len(set(pictures)), 1, settings)
    moving = self.render("--usage", "94", "--seconds", "0")
    steady = self.render("--usage", "94", "--seconds", "0", settings="usageReducedMotion=on\n")
    self.assertGreater(min(moving.pixel(*core)[:3]), min(steady.pixel(*core)[:3]))

  def testRenderRefusesAUsageOutsideTheRange(self):
    path = self.path("refused.png")
    done = subprocess.run([bodyProgram, "--render", path, "--usage", "101"], capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stderr.decode().strip()),
      (1, 'galena: --usage takes a whole number from 0 to 100 or unknown, not "101"'))
    self.assertFalse(os.path.exists(path))


now = 1_800_000_000.0


def snapshotText(used=41.6, resetsAt=now + 3600, writtenAt=now - 10):
  return json.dumps({"writtenAt": writtenAt, "rate_limits": {"seven_day": {"used_percentage": used, "resets_at": resetsAt}}})


class Snapshot(Folder):
  def read(self, text, at=now):
    return usage.weeklyPercent(self.writeFile("usage.json", text), at)

  def testNoSnapshotIsUnknown(self):
    self.assertIsNone(usage.weeklyPercent(self.path("absent.json"), now))

  def testAFreshSnapshotGivesTheWholePercent(self):
    self.assertEqual(self.read(snapshotText(used=41.6)), 42)
    self.assertEqual(self.read(snapshotText(used=41.5)), 42)
    self.assertEqual(self.read(snapshotText(used=41.4)), 41)
    self.assertEqual(self.read(snapshotText(used=0)), 0)
    self.assertEqual(self.read(snapshotText(used=100)), 100)

  def testASnapshotOlderThanTheMaximumAgeIsUnknown(self):
    self.assertEqual(self.read(snapshotText(writtenAt=now - usage.maximumAgeSeconds)), 42)
    self.assertIsNone(self.read(snapshotText(writtenAt=now - usage.maximumAgeSeconds - 1)))

  def testAWeekThatHasResetIsUnknown(self):
    self.assertIsNone(self.read(snapshotText(resetsAt=now)))
    self.assertIsNone(self.read(snapshotText(resetsAt=now - 60)))
    self.assertEqual(self.read(snapshotText(resetsAt=now + 1)), 42)

  def testAMalformedSnapshotIsAnError(self):
    for text in ("not json", json.dumps({"writtenAt": now}), json.dumps([]), snapshotText(used="41"), snapshotText(used=True),
        snapshotText(used=101), snapshotText(used=-1), snapshotText(resetsAt=None),
        snapshotText(writtenAt=now + usage.futureToleranceSeconds + 1)):
      with self.assertRaises(usage.UsageError, msg=text):
        self.read(text)


class Watcher(Folder):
  def testTheWatcherKeepsTheBodyOnTheSnapshotAndShowsAnUnreadableOneAsUnknown(self):
    running = RunningBody(self.path("place.txt"))
    self.addCleanup(running.close)
    path = self.path("usage.json")
    stop = threading.Event()
    errors = io.StringIO()
    with open(path, "w", encoding="utf-8") as snapshotFile:
      snapshotFile.write(snapshotText(used=77.2, resetsAt=9e9, writtenAt=time.time()))
    watcher = threading.Thread(target=usage.watchUsage, args=(path, running.pipe, stop, 0.05))
    with contextlib.redirect_stderr(errors):
      watcher.start()
      try:
        self.assertEqual(running.within(5, "usage", "77"), "77")
        self.writeFile("usage.json", snapshotText(used=50, resetsAt=9e9, writtenAt=1.0))
        self.assertEqual(running.within(5, "usage", "unknown"), "unknown")
        self.writeFile("usage.json", snapshotText(used=30, resetsAt=9e9, writtenAt=time.time()))
        self.assertEqual(running.within(5, "usage", "30"), "30")
        self.writeFile("usage.json", "{broken")
        self.assertEqual(running.within(5, "usage", "unknown"), "unknown")
        time.sleep(0.3)
      finally:
        stop.set()
        watcher.join(5)
    self.assertEqual(errors.getvalue().count("galena: the usage snapshot"), 1)

  def testPushUsageShowsTheSnapshotOnce(self):
    running = RunningBody(self.path("place.txt"))
    self.addCleanup(running.close)
    self.assertIsNone(usage.pushUsage(self.path("absent.json"), running.pipe))
    self.assertEqual(running.send("usage"), "unknown")


statusData = {"model": {"display_name": "Opus"},
  "rate_limits": {"five_hour": {"used_percentage": 23.5, "resets_at": 1738425600},
    "seven_day": {"used_percentage": 41.2, "resets_at": now + 3600}}}


class StatusLine(Folder):
  def statusOf(self, data, *arguments):
    output = io.StringIO()
    statusLine.main([*arguments], io.StringIO(json.dumps(data)), output, now)
    return output.getvalue()

  def testTheWeekIsKeptAsTheSnapshotAndShownInTheLine(self):
    path = os.path.join(self.folder.name, "state", "usage.json")
    self.assertEqual(self.statusOf(statusData, path), "Opus | week 41%\n")
    with open(path, encoding="utf-8") as snapshotFile:
      self.assertEqual(json.load(snapshotFile),
        {"writtenAt": now, "rate_limits": {"seven_day": {"used_percentage": 41.2, "resets_at": now + 3600}}})
    self.assertEqual(usage.weeklyPercent(path, now), 41)
    self.assertEqual([name for name in os.listdir(os.path.dirname(path))], ["usage.json"])

  def testDataWithoutAWeekLeavesTheSnapshotAlone(self):
    path = self.writeFile("usage.json", snapshotText(used=12))
    for data in ({"model": {"display_name": "Opus"}}, {"model": {"display_name": "Opus"}, "rate_limits": {"five_hour": {}}}):
      self.assertEqual(self.statusOf(data, path), "Opus\n")
    with open(path, encoding="utf-8") as snapshotFile:
      self.assertEqual(snapshotFile.read(), snapshotText(used=12))

  def testTheModuleRunsAsAStatusLineCommand(self):
    path = self.path("usage.json")
    done = subprocess.run([sys.executable, "-m", "galenaClient.statusLine", path], input=json.dumps(statusData).encode("utf-8"),
      capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stdout.decode().strip(), done.stderr), (0, "Opus | week 41%", b""))
    self.assertEqual(usage.weeklyPercent(path, time.time()), 41)


if __name__ == "__main__":
  unittest.main()
