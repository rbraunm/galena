import colorsys
import copy
import ctypes
import datetime
import json
import math
import os
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

from galenaClient import body, usage
from picture import Picture
from runningBody import RunningBody, bodyProgram, testOptions

outOfRange = ["101", "-1", "42.5", "high", "1000", " 42", "Unknown", "0x10"]
scale = 2
canvasTop = 56
shadeColor = (216, 208, 189, 255)
shellColor = (241, 236, 223, 255)
outlineColor = (22, 19, 15, 255)
knobInkColor = (74, 65, 54, 255)
transparent = (0, 0, 0, 0)
lightColors = {"calm": 0x64b9ff, "amber": 0xffb61c, "red": 0xe8262a}
standIn = os.path.join(os.path.dirname(__file__), "standInUsageClaude.py")


def rgbOf(value):
  return (value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF


def hueOf(color):
  red, green, blue = (channel / 255 for channel in color[:3])
  return colorsys.rgb_to_hsv(red, green, blue)[0] * 360


def hueApart(first, second):
  apart = abs(first - second) % 360
  return min(apart, 360 - apart)


class Light:
  """Where to look for one usage light in a render at the test scale."""

  def __init__(self, name, y):
    self.name = name
    x, y = 341 * scale, (y + canvasTop) * scale
    self.center = (x, y)
    self.core = (x + 2, y + 1)
    self.glow = (x + 6 * scale, y)
    self.ring = (x + 6, y)
    self.pinMark = (x + 8, y)
    self.pinMarkOnRing = (x + 9, y)
    self.insidePill = (366 * scale, y)
    self.pillEdge = (362 * scale - 1, y)


week = Light("week", 121)
fable = Light("fable", 158)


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

  def testBothLightsAreUnknownUntilAClientSendsThem(self):
    self.assertEqual(self.startBody().send("usage"), "week=unknown fable=unknown")

  def testEachLightTakesItsOwnValueAndUnknownClearsIt(self):
    running = self.startBody()
    self.assertEqual(running.send("usage week 42"), "")
    self.assertEqual(running.send("usage"), "week=42 fable=unknown")
    self.assertEqual(running.send("usage fable 100"), "")
    self.assertEqual(running.send("usage"), "week=42 fable=100")
    self.assertEqual(running.send("usage week 0"), "")
    self.assertEqual(running.send("usage fable unknown"), "")
    self.assertEqual(running.send("usage"), "week=0 fable=unknown")

  def testAValueOutsideTheRangeIsRefusedAndTheShownValuesStay(self):
    running = self.startBody()
    running.send("usage week 42")
    running.send("usage fable 7")
    for name in ("week", "fable"):
      for value in outOfRange:
        with self.assertRaises(body.BodyError) as raised:
          running.send(f"usage {name} {value}")
        self.assertEqual(str(raised.exception), f'usage {name} takes a whole number from 0 to 100 or unknown, not "{value}"')
    self.assertEqual(running.send("usage"), "week=42 fable=7")

  def testAnUnknownLightOrAMissingValueIsRefused(self):
    running = self.startBody()
    with self.assertRaises(body.BodyError) as raised:
      running.send("usage moon 5")
    self.assertEqual(str(raised.exception), 'unknown usage light "moon"; known: week,fable')
    with self.assertRaises(body.BodyError) as raised:
      running.send("usage 42")
    self.assertEqual(str(raised.exception), "usage takes a light, week or fable, and its whole percent from 0 to 100 or unknown")
    self.assertEqual(running.send("usage"), "week=unknown fable=unknown")

  def testTheUsageIsNotKeptInTheSettingsNorByTheNextBody(self):
    running = self.startBody("volume=90\n")
    running.send("usage week 88")
    running.send("usage fable 12")
    with open(self.path("settings.txt"), encoding="utf-8") as settingsFile:
      self.assertEqual(settingsFile.read(), "volume=90\n")
    self.assertEqual(running.close(), 0)
    self.assertEqual(self.startBody("volume=90\n").send("usage"), "week=unknown fable=unknown")

  def testEachValueNotSentAgainWithinTheHoldBecomesUnknownOnItsOwn(self):
    running = self.startBody("usageHoldSeconds=1\n")
    running.send("usage week 64")
    time.sleep(0.7)
    running.send("usage fable 33")
    self.assertEqual(running.within(3, "usage", "week=unknown fable=33"), "week=unknown fable=33")
    self.assertEqual(running.within(3, "usage", "week=unknown fable=unknown"), "week=unknown fable=unknown")

  def testUsageSettingsAloneKeepNoSession(self):
    running = self.startBody("usageAmberAt=60\nusageRedAt=70\nusageEbb=off\nusageReducedMotion=on\n")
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
    self.assertEqual(self.refusedStart("usageEbb=1\n"), (1, 'galena: the setting usageEbb takes on or off, not "1"'))
    self.assertEqual(self.refusedStart("usageReducedMotion=maybe\n"),
      (1, 'galena: the setting usageReducedMotion takes system, on or off, not "maybe"'))
    self.assertEqual(self.refusedStart("usageHoldSeconds=0\n"),
      (1, 'galena: the setting usageHoldSeconds takes a whole number from 1 to 86400, not "0"'))

  def testTheFrameRateTakesOneToAThousandOnce(self):
    for value in ("0", "1001", "30.5", "fast"):
      self.assertEqual(self.refusedStart(f"framesPerSecond={value}\n"),
        (1, f'galena: the setting framesPerSecond takes a whole number from 1 to 1000, not "{value}"'))
    self.assertEqual(self.refusedStart("framesPerSecond=30\nframesPerSecond=60\n"),
      (1, "galena: the settings name framesPerSecond twice"))

  def testAFrameRateAloneKeepsNoSession(self):
    running = RunningBody(self.path("place.txt"), self.writeFile("settings.txt", "framesPerSecond=30\n"))
    self.addCleanup(running.close)
    self.assertEqual(running.send("link"), "down")
    self.assertEqual(running.send("button"), "hidden")

  def testAnUnknownOrRepeatedUsageKeyStopsTheBody(self):
    for key in ("usageColour", "usageCalmVisible"):
      self.assertEqual(self.refusedStart(f"{key}=on\n"), (1, f'galena: the settings do not know the key "{key}"'))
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

  def assertLitIn(self, picture, band, light=week):
    self.assertLess(hueApart(hueOf(picture.pixel(*light.core)), hueOf(rgbOf(lightColors[band]))), 6, light.name)
    towardLight = [channel - shade for channel, shade in zip(rgbOf(lightColors[band]), shadeColor)]
    towardGlow = [channel - shade for channel, shade in zip(picture.pixel(*light.glow), shadeColor)]
    length = lambda vector: math.sqrt(sum(part * part for part in vector))
    self.assertGreater(length(towardGlow), 20, light.name)
    self.assertGreater(sum(a * b for a, b in zip(towardLight, towardGlow)) / (length(towardLight) * length(towardGlow)), 0.9, light.name)

  def assertNotShown(self, picture, light):
    for point in (light.center, light.core, light.ring, light.glow):
      self.assertEqual(picture.pixel(*point), shadeColor, light.name)

  def assertNoPill(self, picture, light):
    self.assertEqual(picture.pixel(*light.insidePill), transparent, light.name)
    self.assertLess(picture.pixel(*light.pillEdge)[3], 16, light.name)

  def testWithoutUsageNothingIsDrawnOnThePanel(self):
    picture = self.render()
    for light in (week, fable):
      self.assertEqual(picture.pixel(*light.center), shadeColor)
      self.assertNoPill(picture, light)

  def testBothCalmAtRestShowNothing(self):
    picture = self.render("--usageWeek", "42", "--usageFable", "30")
    for light in (week, fable):
      self.assertNotShown(picture, light)
      self.assertNoPill(picture, light)

  def testEitherAlertLightsBothInTheirOwnColoursWithoutPills(self):
    picture = self.render("--usageWeek", "82", "--usageFable", "30")
    self.assertLitIn(picture, "amber", week)
    self.assertLitIn(picture, "calm", fable)
    picture = self.render("--usageWeek", "42", "--usageFable", "94")
    self.assertLitIn(picture, "calm", week)
    self.assertLitIn(picture, "red", fable)
    picture = self.render("--usageWeek", "82", "--usageFable", "94")
    self.assertLitIn(picture, "amber", week)
    self.assertLitIn(picture, "red", fable)
    for light in (week, fable):
      self.assertNoPill(picture, light)

  def testHoverShowsBothPillsInEveryState(self):
    for weekValue, fableValue, weekBand, fableBand in (("42", "30", "calm", "calm"), ("82", "94", "amber", "red")):
      picture = self.render("--usageWeek", weekValue, "--usageFable", fableValue, "--hover")
      self.assertLitIn(picture, weekBand, week)
      self.assertLitIn(picture, fableBand, fable)
      for light in (week, fable):
        self.assertEqual(picture.pixel(*light.insidePill), shellColor, light.name)
        self.assertEqual(picture.pixel(*light.pillEdge), knobInkColor, light.name)
    picture = self.render("--hover")
    for light in (week, fable):
      self.assertEqual(picture.pixel(*light.insidePill), shellColor, light.name)

  def testThePillsLeaveRoomBetweenThemAndTheVolumePill(self):
    picture = self.render("--usageWeek", "100", "--usageFable", "100", "--hover", "--turning")
    x = 385 * scale
    for y in (122, 133, 146, 158, 170, 194, 206):
      self.assertNotEqual(picture.pixel(x, (y + canvasTop) * scale)[3], 0, y)
    for y in (139, 182):
      self.assertEqual(picture.pixel(x, (y + canvasTop) * scale), transparent, y)

  def testTheBandsStartAtTheSettingsThresholds(self):
    settings = "usageReducedMotion=off\nusageAmberAt=40\nusageRedAt=60\n"
    self.assertLitIn(self.render("--usageWeek", "39", "--hover", settings=settings), "calm")
    self.assertLitIn(self.render("--usageWeek", "40", settings=settings), "amber")
    self.assertLitIn(self.render("--usageWeek", "60", settings=settings), "red")
    self.assertLitIn(self.render("--usageFable", "60", settings=settings), "red", fable)
    self.assertNotShown(self.render("--usageWeek", "74", "--usageFable", "74"), week)
    self.assertLitIn(self.render("--usageWeek", "75"), "amber")
    self.assertLitIn(self.render("--usageWeek", "90"), "red")

  def testPinningKeepsBothLightsLitAndMarkedWithoutPills(self):
    pinned = self.render("--usageWeek", "42", "--usageFable", "30", "--pinned")
    hovered = self.render("--usageWeek", "42", "--usageFable", "30", "--hover")
    for light in (week, fable):
      self.assertLitIn(pinned, "calm", light)
      self.assertNoPill(pinned, light)
      self.assertLess(sum(pinned.pixel(*light.pinMark)[:3]) + 60, sum(hovered.pixel(*light.pinMark)[:3]), light.name)

  def testAPinnedPillUnderThePointerHasTheDarkEdge(self):
    picture = self.render("--usageWeek", "94", "--usageFable", "10", "--pinned", "--hover")
    for light in (week, fable):
      self.assertEqual(picture.pixel(*light.insidePill), shellColor, light.name)
      self.assertEqual(picture.pixel(*light.pillEdge), outlineColor, light.name)

  def testAnUnknownFableIsHiddenAtRestAndAHollowRingWhenHovered(self):
    picture = self.render("--usageWeek", "82")
    self.assertLitIn(picture, "amber", week)
    self.assertEqual(picture.pixel(*fable.center), shadeColor)
    self.assertNoPill(picture, fable)
    picture = self.render("--usageWeek", "82", "--hover")
    self.assertEqual(picture.pixel(*fable.center), shellColor)
    self.assertEqual(picture.pixel(*fable.ring), outlineColor)
    self.assertEqual(picture.pixel(*fable.pinMarkOnRing), shadeColor)
    self.assertEqual(picture.pixel(*fable.insidePill), shellColor)

  def testAPinnedUnknownKeepsItsMarkedRingWithoutAPill(self):
    picture = self.render("--usageWeek", "unknown", "--pinned")
    self.assertEqual(picture.pixel(*week.center), shellColor)
    self.assertEqual(picture.pixel(*week.ring), outlineColor)
    self.assertLess(sum(picture.pixel(*week.pinMarkOnRing)[:3]) + 150, sum(shadeColor[:3]))
    self.assertEqual(picture.pixel(*week.glow), shadeColor)
    self.assertNoPill(picture, week)

  def testACalmLightShowsItsDotAndGlowTogetherOnlyWhenHoveredPinnedOrAlerting(self):
    self.assertNotShown(self.render("--usageWeek", "42"), week)
    self.assertLitIn(self.render("--usageWeek", "42", "--hover"), "calm")
    self.assertLitIn(self.render("--usageWeek", "42", "--pinned"), "calm")
    self.assertLitIn(self.render("--usageWeek", "42", "--usageFable", "82"), "calm")

  def testTheEbbDimsTheGlowAndNeverChangesTheHue(self):
    halfPeriod = (3.0 - 0.6 * 0.4) / 2
    peak = self.render("--usageWeek", "94", "--seconds", "0")
    trough = self.render("--usageWeek", "94", "--seconds", str(halfPeriod))
    self.assertLess(hueApart(hueOf(peak.pixel(*week.core)), hueOf(trough.pixel(*week.core))), 2)
    self.assertGreater(min(peak.pixel(*week.core)[:3]), min(trough.pixel(*week.core)[:3]))
    distanceFromShade = lambda color: sum(abs(channel - shade) for channel, shade in zip(color[:3], shadeColor[:3]))
    self.assertGreater(distanceFromShade(peak.pixel(*week.glow)), distanceFromShade(trough.pixel(*week.glow)))
    self.assertLess(hueApart(hueOf(trough.pixel(*week.core)), hueOf(rgbOf(lightColors["red"]))), 6)

  def testEachLightBreathesOnItsOwnValue(self):
    fableHalfPeriod = (3.0 - 0.6 * 0.4) / 2
    peak = self.render("--usageWeek", "42", "--usageFable", "94", "--seconds", "0")
    fableTrough = self.render("--usageWeek", "42", "--usageFable", "94", "--seconds", str(fableHalfPeriod))
    self.assertGreater(min(peak.pixel(*fable.core)[:3]), min(fableTrough.pixel(*fable.core)[:3]))
    self.assertEqual(peak.pixel(*week.core), fableTrough.pixel(*week.core))

  def testWithoutMotionTheLightHoldsItsMeanBrightness(self):
    for settings, extra in (("usageReducedMotion=on\n", ()), ("usageReducedMotion=off\nusageEbb=off\n", ()),
        ("usageReducedMotion=off\n", ("--asleep",))):
      pictures = []
      for seconds in ("0", "0.7", "1.38"):
        picture = self.render("--usageWeek", "94", "--seconds", seconds, *extra, settings=settings)
        pictures.append((picture.pixel(*week.core), picture.pixel(*week.glow)))
      self.assertEqual(len(set(pictures)), 1, settings)
    moving = self.render("--usageWeek", "94", "--seconds", "0")
    steady = self.render("--usageWeek", "94", "--seconds", "0", settings="usageReducedMotion=on\n")
    self.assertGreater(min(moving.pixel(*week.core)[:3]), min(steady.pixel(*week.core)[:3]))

  def testRenderRefusesAUsageOutsideTheRange(self):
    path = self.path("refused.png")
    for option in ("--usageWeek", "--usageFable"):
      done = subprocess.run([bodyProgram, "--render", path, option, "101"], capture_output=True, timeout=20)
      self.assertEqual((done.returncode, done.stderr.decode().strip()),
        (1, f'galena: {option} takes a whole number from 0 to 100 or unknown, not "101"'))
    self.assertFalse(os.path.exists(path))


resets = "2026-12-06T15:59:59.927227+00:00"
before = datetime.datetime(2026, 12, 2, 12, 0, tzinfo=datetime.timezone.utc)
answer = {
  "subscription_type": "max",
  "rate_limits_available": True,
  "behaviors": {},
  "session": None,
  "rate_limits": {
    "five_hour": None,
    "seven_day": {"utilization": 61, "utilization_precise": 60.7, "resets_at": resets, "limit_dollars": None},
    "limits": [
      {"kind": "weekly_all", "percent": 61, "percent_precise": 60.7, "resets_at": resets, "severity": "normal",
        "is_active": False, "scope": None},
      {"kind": "weekly_scoped", "percent": 62, "percent_precise": 61.6, "resets_at": "2026-12-06T15:59:59.927421+00:00",
        "severity": "normal", "is_active": True, "scope": {"model": {"id": None, "display_name": "Fable"}, "surface": None}},
    ],
  },
}


def changed(change):
  edited = copy.deepcopy(answer)
  change(edited)
  return edited


class ParsedUsage(unittest.TestCase):
  def testAnAnswerGivesTheWeekAndFable(self):
    parsed = usage.parseUsage(answer)
    self.assertEqual(parsed.week, usage.Limit(60.7, datetime.datetime.fromisoformat(resets)))
    self.assertEqual(parsed.models["Fable"].percent, 61.6)
    self.assertEqual(usage.shownValues(parsed, before), {"week": 61, "fable": 62})

  def testAWindowThatHasResetIsShownAsUnknown(self):
    parsed = usage.parseUsage(answer)
    self.assertEqual(usage.shownValues(parsed, datetime.datetime.fromisoformat(resets)), {"week": None, "fable": 62})
    self.assertEqual(usage.shownValues(parsed, datetime.datetime(2026, 12, 7, tzinfo=datetime.timezone.utc)),
      {"week": None, "fable": None})

  def testWholePercentsRoundHalfUp(self):
    for precise, shown in ((60.5, 61), (60.49, 60), (0, 0), (100, 100)):
      edited = changed(lambda edit: edit["rate_limits"]["seven_day"].update(utilization_precise=precise))
      self.assertEqual(usage.shownValues(usage.parseUsage(edited), before)["week"], shown)

  def testWhatIsNotReportedIsUnknownNotZero(self):
    unavailable = changed(lambda edit: edit.update(rate_limits_available=False, rate_limits=None))
    self.assertEqual(usage.shownValues(usage.parseUsage(unavailable), before), {"week": None, "fable": None})
    noWeek = changed(lambda edit: edit["rate_limits"].update(seven_day=None))
    self.assertEqual(usage.shownValues(usage.parseUsage(noWeek), before), {"week": None, "fable": 62})
    noFable = changed(lambda edit: edit["rate_limits"]["limits"].pop())
    self.assertEqual(usage.shownValues(usage.parseUsage(noFable), before), {"week": 61, "fable": None})
    otherModel = changed(lambda edit: edit["rate_limits"]["limits"][1]["scope"]["model"].update(display_name="Opus"))
    self.assertEqual(usage.shownValues(usage.parseUsage(otherModel), before), {"week": 61, "fable": None})
    self.assertEqual(usage.shownValues(None, before), {"week": None, "fable": None})

  def testAnAnswerOfAnotherShapeIsAnError(self):
    shapes = [
      changed(lambda edit: edit.pop("rate_limits_available")),
      changed(lambda edit: edit.update(rate_limits_available="yes")),
      changed(lambda edit: edit.pop("rate_limits")),
      changed(lambda edit: edit["rate_limits"].pop("seven_day")),
      changed(lambda edit: edit["rate_limits"]["seven_day"].update(utilization_precise="60.7")),
      changed(lambda edit: edit["rate_limits"]["seven_day"].update(utilization_precise=True)),
      changed(lambda edit: edit["rate_limits"]["seven_day"].update(utilization_precise=100.5)),
      changed(lambda edit: edit["rate_limits"]["seven_day"].update(resets_at="Sunday")),
      changed(lambda edit: edit["rate_limits"]["seven_day"].update(resets_at="2026-12-06T16:00:00")),
      changed(lambda edit: edit["rate_limits"].update(limits={})),
      changed(lambda edit: edit["rate_limits"]["limits"][1].pop("scope")),
      changed(lambda edit: edit["rate_limits"]["limits"][1]["scope"]["model"].pop("display_name")),
      changed(lambda edit: edit["rate_limits"]["limits"][1].update(percent_precise=-1)),
      changed(lambda edit: edit["rate_limits"]["limits"][1].pop("resets_at")),
      [],
    ]
    for shape in shapes:
      with self.assertRaises(usage.UsageError, msg=json.dumps(shape)):
        usage.parseUsage(shape)


def processAlive(processID):
  kernel = ctypes.WinDLL("kernel32", use_last_error=True)
  kernel.OpenProcess.restype = ctypes.c_void_p
  handle = kernel.OpenProcess(0x1000, False, processID)
  if not handle:
    return False
  try:
    code = ctypes.c_ulong()
    kernel.GetExitCodeProcess(ctypes.c_void_p(handle), ctypes.byref(code))
    return code.value == 259
  finally:
    kernel.CloseHandle(ctypes.c_void_p(handle))


class AskedUsage(Folder):
  def ask(self, behaviour, waitSeconds=20):
    behaviourPath = self.writeFile("behaviour.json", json.dumps(behaviour))
    command = [sys.executable, standIn, behaviourPath]
    try:
      with mock.patch.dict(os.environ, {"GALENA_TEST_MARKER": "from the tools"}):
        return usage.askUsage(command, self.path("asking"), usage.signInEnvironment(), waitSeconds)
    finally:
      with open(behaviourPath + ".record.json", encoding="utf-8") as recordFile:
        self.record = json.load(recordFile)

  def testTheAnswerComesFromAHiddenProcessInItsOwnFolderWithTheSignInEnvironment(self):
    self.assertEqual(self.ask({"answer": answer}), answer)
    self.assertEqual(self.record["arguments"], usage.claudeArguments)
    self.assertEqual(os.path.normcase(self.record["folder"]), os.path.normcase(self.path("asking")))
    self.assertFalse(self.record["consoleWindow"])
    self.assertNotIn("GALENA_TEST_MARKER", self.record["environmentNames"])
    self.assertIn("USERPROFILE", self.record["environmentNames"])
    self.assertFalse(processAlive(self.record["processID"]))

  def testTheArgumentsAskForNoSessionNoCustomisationsAndNoTools(self):
    arguments = usage.claudeArguments
    for flag in ("-p", "--no-session-persistence", "--safe-mode", "--strict-mcp-config"):
      self.assertIn(flag, arguments)
    self.assertEqual(arguments[arguments.index("--tools") + 1], "")
    self.assertEqual(arguments[arguments.index("--input-format") + 1], "stream-json")

  def testARefusalIsAnError(self):
    with self.assertRaises(usage.UsageError) as raised:
      self.ask({"refuse": "not signed in"})
    self.assertEqual(str(raised.exception), "claude.exe refused get_usage: not signed in")

  def testAProcessThatEndsBeforeAnsweringIsAnError(self):
    with self.assertRaises(usage.UsageError) as raised:
      self.ask({"exitAt": "get_usage"})
    self.assertTrue(str(raised.exception).startswith("claude.exe ended with code 3 before answering get_usage"), str(raised.exception))

  def testALineThatIsNotJSONIsAnError(self):
    with self.assertRaises(usage.UsageError) as raised:
      self.ask({"junk": True, "answer": answer})
    self.assertTrue(str(raised.exception).startswith("claude.exe wrote a line that is not JSON"))

  def testASilentProcessTimesOutAndIsEndedWithWhatItStarted(self):
    started = time.monotonic()
    with self.assertRaises(usage.UsageError) as raised:
      self.ask({"silent": True}, waitSeconds=3)
    self.assertEqual(str(raised.exception), "claude.exe did not answer get_usage within 3 seconds")
    self.assertLess(time.monotonic() - started, 15)
    self.assertIn("childID", self.record)
    self.assertFalse(processAlive(self.record["processID"]))
    self.assertFalse(processAlive(self.record["childID"]))

  def testReadUsageParsesWhatTheProcessAnswers(self):
    behaviourPath = self.writeFile("behaviour.json", json.dumps({"answer": answer}))
    parsed = usage.readUsage([sys.executable, standIn, behaviourPath], self.path("asking"))
    self.assertEqual(usage.shownValues(parsed, before), {"week": 61, "fable": 62})


class Watcher(Folder):
  def startBody(self):
    running = RunningBody(self.path("place.txt"))
    self.addCleanup(running.close)
    return running

  def watch(self, read, running, **timing):
    stop = threading.Event()
    watcher = threading.Thread(target=usage.watchUsage, kwargs={"read": read, "pipe": running.pipe, "stop": stop, **timing})
    watcher.start()

    def finish():
      stop.set()
      watcher.join(10)
    self.addCleanup(finish)
    return finish

  def testTheWatcherShowsBothLightsFromTheProcessAndUnknownWhenAskingFails(self):
    running = self.startBody()
    def farResets(edit):
      for window in (edit["rate_limits"]["seven_day"], *edit["rate_limits"]["limits"]):
        window["resets_at"] = "2099-01-01T00:00:00+00:00"

    behaviourPath = self.writeFile("behaviour.json", json.dumps({"answer": changed(farResets)}))
    asked = []

    def read():
      asked.append(time.monotonic())
      if len(asked) > 1:
        raise usage.UsageError("claude.exe did not answer get_usage within 60 seconds")
      return usage.readUsage([sys.executable, standIn, behaviourPath], self.path("asking"))

    with self.assertLogs("galena.usage", "INFO") as logged:
      finish = self.watch(read, running, poll=1.5, jitter=0, refresh=0.1)
      self.assertEqual(running.within(20, "usage", "week=61 fable=62"), "week=61 fable=62")
      self.assertEqual(running.within(10, "usage", "week=unknown fable=unknown"), "week=unknown fable=unknown")
      finish()
    self.assertIn("INFO:galena.usage:the usage shown is week 61, fable 62", logged.output)
    self.assertIn("WARNING:galena.usage:the usage is unknown: claude.exe did not answer get_usage within 60 seconds", logged.output)

  def testFailingAsksBackOff(self):
    running = self.startBody()
    asked = []

    def read():
      asked.append(time.monotonic())
      raise usage.UsageError("refused")

    with self.assertLogs("galena.usage", "WARNING"):
      finish = self.watch(read, running, poll=0.05, jitter=0, longestBackOff=0.4, refresh=0.02)
      time.sleep(1.3)
      finish()
    gaps = [later - earlier for earlier, later in zip(asked, asked[1:])]
    for gap, wanted in zip(gaps, (0.1, 0.2, 0.4, 0.4)):
      self.assertAlmostEqual(gap, wanted, delta=0.07)
    self.assertLessEqual(len(asked), 6)


if __name__ == "__main__":
  unittest.main()
