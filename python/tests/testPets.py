import datetime
import os
import subprocess
import threading
import time
import unittest
from unittest import mock

from galenaClient import body, resets, usage, voice
from picture import Picture
from runningBody import RunningBody, bodyProgram
from testUsage import (Folder, canvasTop, hueApart, hueOf, lightColors, outOfRange, outlineColor, rgbOf, scale, shadeColor,
  shellColor, transparent)

tapeColor = (0x6b, 0x3b, 0x1f, 255)
catGround = 425
catHome = 414
birdX = 130
perch = 51


def at(x, y):
  """A canvas point as a pixel of a render at the test scale."""
  return round(x * scale), round((y + canvasTop) * scale)


catBody = at(catHome, catGround - 31)
upTip = at(catHome - 4, catGround - 51 - 46)
downTip = at(catHome - 4 + 46, catGround - 38 + 30)
codexPill = at(455, 300)
leftReelTape = at(birdX - 11 - 8, perch - 23)
rightReelTape = at(birdX + 11 + 8, perch - 23)
leftHub = at(birdX - 11, perch - 23)
voicePill = at(birdX + 50, perch - 23)


class PetCommand(Folder):
  def startBody(self, settings=None):
    settingsPath = self.writeFile("settings.txt", settings) if settings is not None else None
    running = RunningBody(self.path("place.txt"), settingsPath)
    self.addCleanup(running.close)
    return running

  def testEveryValueIsUnknownUntilAClientSendsIt(self):
    self.assertEqual(self.startBody().send("pet"), "codexSession=unknown codexWeek=unknown voice=unknown")

  def testEachValueTakesItsOwnPercentAndUnknownClearsIt(self):
    running = self.startBody()
    self.assertEqual(running.send("pet codexSession 26"), "")
    self.assertEqual(running.send("pet codexWeek 7"), "")
    self.assertEqual(running.send("pet voice 100"), "")
    self.assertEqual(running.send("pet"), "codexSession=26 codexWeek=7 voice=100")
    self.assertEqual(running.send("pet codexSession unknown"), "")
    self.assertEqual(running.send("pet voice 0"), "")
    self.assertEqual(running.send("pet"), "codexSession=unknown codexWeek=7 voice=0")

  def testAValueOutsideTheRangeIsRefusedAndTheShownValuesStay(self):
    running = self.startBody()
    running.send("pet codexSession 40")
    for name in ("codexSession", "codexWeek", "voice"):
      for value in outOfRange:
        with self.assertRaises(body.BodyError) as raised:
          running.send(f"pet {name} {value}")
        self.assertEqual(str(raised.exception), f'pet {name} takes a whole number from 0 to 100 or unknown, not "{value}"')
    self.assertEqual(running.send("pet"), "codexSession=40 codexWeek=unknown voice=unknown")

  def testAnUnknownValueOrAMissingPercentIsRefused(self):
    running = self.startBody()
    with self.assertRaises(body.BodyError) as raised:
      running.send("pet codex 5")
    self.assertEqual(str(raised.exception), 'unknown pet value "codex"; known: codexSession,codexWeek,voice')
    with self.assertRaises(body.BodyError) as raised:
      running.send("pet 42")
    self.assertEqual(str(raised.exception), "pet takes a value, codexSession, codexWeek or voice, and its whole percent used "
      "from 0 to 100 or unknown, or reset and the window that started over, codexSession or voice")

  def testAResetIsTakenForTheSessionAndTheVoiceAlone(self):
    running = self.startBody()
    running.send("pet voice 80")
    self.assertEqual(running.send("pet reset codexSession"), "")
    self.assertEqual(running.send("pet reset voice"), "")
    for window in ("codexWeek", "week", ""):
      with self.assertRaises(body.BodyError) as raised:
        running.send(f"pet reset {window}")
      self.assertEqual(str(raised.exception), f'pet reset takes the window that started over, codexSession or voice, not "{window}"')
    self.assertEqual(running.send("pet"), "codexSession=unknown codexWeek=unknown voice=80")

  def testEachValueNotSentAgainWithinTheHoldBecomesUnknownOnItsOwn(self):
    running = self.startBody("usageHoldSeconds=1\n")
    running.send("pet codexSession 64")
    time.sleep(0.7)
    running.send("pet voice 33")
    self.assertEqual(running.within(3, "pet", "codexSession=unknown codexWeek=unknown voice=33"),
      "codexSession=unknown codexWeek=unknown voice=33")
    self.assertEqual(running.within(3, "pet", "codexSession=unknown codexWeek=unknown voice=unknown"),
      "codexSession=unknown codexWeek=unknown voice=unknown")

  def testTheValuesAreNotKeptInTheSettingsNorByTheNextBody(self):
    running = self.startBody("volume=90\n")
    running.send("pet codexWeek 88")
    with open(self.path("settings.txt"), encoding="utf-8") as settingsFile:
      self.assertEqual(settingsFile.read(), "volume=90\n")
    self.assertEqual(running.close(), 0)
    self.assertEqual(self.startBody("volume=90\n").send("pet"), "codexSession=unknown codexWeek=unknown voice=unknown")


class RenderedPets(Folder):
  def render(self, *options):
    path = self.path("pets.png")
    if os.path.exists(path):
      os.remove(path)
    settingsPath = self.writeFile("render.txt", "usageReducedMotion=off\n")
    done = subprocess.run([bodyProgram, "--render", path, "--scale", str(scale), "--settings", settingsPath, *options],
      capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stderr), (0, b""))
    return Picture(path)

  def assertLitIn(self, picture, band, point):
    self.assertLess(hueApart(hueOf(picture.pixel(*point)), hueOf(rgbOf(lightColors[band]))), 6, band)

  def testWithoutValuesNeitherPetIsDrawn(self):
    picture = self.render()
    for point in (catBody, upTip, leftHub, leftReelTape):
      self.assertEqual(picture.pixel(*point), transparent, point)

  def testTheCatShowsWithEitherCodexValue(self):
    self.assertEqual(self.render("--petSession", "10").pixel(*catBody), shellColor)
    self.assertEqual(self.render("--petWeek", "10").pixel(*catBody), shellColor)
    self.assertEqual(self.render("--petVoice", "10").pixel(*catBody), transparent)

  def testTheAntennaTipIsLitInTheWeeksBand(self):
    for week, band in (("7", "calm"), ("80", "amber"), ("95", "red")):
      self.assertLitIn(self.render("--petSession", "0", "--petWeek", week), band, upTip)

  def testAnUnknownWeekIsAHollowTip(self):
    picture = self.render("--petSession", "0")
    self.assertEqual(picture.pixel(*upTip), shellColor)
    self.assertEqual(picture.pixel(upTip[0] + round(4.3 * scale), upTip[1]), outlineColor)

  def testTheAntennaHangsToTheFloorWhenTheSessionIsSpent(self):
    fresh = self.render("--petSession", "0", "--petWeek", "95")
    spent = self.render("--petSession", "100", "--petWeek", "95")
    self.assertLitIn(fresh, "red", upTip)
    self.assertEqual(fresh.pixel(*downTip), transparent)
    self.assertLitIn(spent, "red", downTip)
    self.assertEqual(spent.pixel(*upTip), transparent)

  def testTheReelsHoldTheUnusedCreditsOnTheLeftAndTheUsedOnTheRight(self):
    fresh = self.render("--petVoice", "0")
    self.assertEqual(fresh.pixel(*leftReelTape), tapeColor)
    self.assertEqual(fresh.pixel(*rightReelTape), shadeColor)
    spent = self.render("--petVoice", "99")
    self.assertEqual(spent.pixel(*leftReelTape), shadeColor)
    self.assertEqual(spent.pixel(*rightReelTape), tapeColor)

  def testTheBirdHoversWhileGalenaSpeaks(self):
    lifted = at(birdX - 11, perch - 23 - 8)
    self.assertEqual(self.render("--petVoice", "0").pixel(*lifted), tapeColor)
    self.assertEqual(self.render("--petVoice", "0", "--level", "0.5").pixel(*lifted), outlineColor)

  def testNothingMovesWhileGalenaIsDormant(self):
    pictures = [self.render("--asleep", "--level", "0.5", "--petVoice", "80", "--petSession", "30", "--seconds", seconds)
      for seconds in ("0", "0.37", "1.9")]
    regions = [(at(birdX - 45, perch - 75), at(birdX + 45, perch + 15)), (at(catHome - 45, catGround - 115), at(catHome + 52, catGround + 5))]
    region = lambda picture: [picture.pixel(x, y) for (left, top), (right, bottom) in regions
      for y in range(top, bottom, 3) for x in range(left, right, 3)]
    for picture in pictures[1:]:
      self.assertEqual(region(picture), region(pictures[0]))

  def testTheZoomiesRunUnderGalenaAndNotWhileDormant(self):
    running = self.render("--petSession", "10", "--zoomies", "1")
    self.assertEqual(running.pixel(*catBody), transparent)
    self.assertEqual(running.pixel(*at(catHome - 330 * 0.70711, catGround - 5 - 35)), shellColor)
    self.assertEqual(self.render("--petSession", "10", "--zoomies", "1", "--asleep").pixel(*catBody), shellColor)

  def testANewMonthRewindsTheTape(self):
    started = self.render("--petVoice", "0", "--rewind", "0")
    self.assertEqual(started.pixel(*leftReelTape), shadeColor)
    self.assertEqual(started.pixel(*rightReelTape), tapeColor)
    finished = self.render("--petVoice", "0", "--rewind", "2.5")
    self.assertEqual(finished.pixel(*leftReelTape), tapeColor)
    self.assertEqual(finished.pixel(*rightReelTape), shadeColor)

  def testHoverShowsEachPetsPill(self):
    quiet = self.render("--petSession", "0", "--petWeek", "7", "--petVoice", "20")
    hovered = self.render("--petSession", "0", "--petWeek", "7", "--petVoice", "20", "--petHover")
    for point in (codexPill, voicePill):
      self.assertEqual(quiet.pixel(*point), transparent, point)
      self.assertEqual(hovered.pixel(*point), shellColor, point)

  def testRenderRefusesAPetValueOutsideTheRange(self):
    path = self.path("refused.png")
    for option in ("--petSession", "--petWeek", "--petVoice"):
      done = subprocess.run([bodyProgram, "--render", path, option, "101"], capture_output=True, timeout=20)
      self.assertEqual((done.returncode, done.stderr.decode().strip()),
        (1, f'galena: {option} takes a whole number from 0 to 100 or unknown, not "101"'))


class ShownCredits(unittest.TestCase):
  def credits(self, used):
    return voice.Credits(used, 1000, datetime.datetime(2027, 1, 12, tzinfo=datetime.timezone.utc))

  def testTheVoiceValueIsTheWholePercentUsedAndFullOnlyWhenNoneAreLeft(self):
    for used, shown in ((0, 0), (4, 0), (5, 1), (374, 37), (995, 99), (999, 99), (1000, 100), (1200, 100)):
      self.assertEqual(usage.shownCredits(self.credits(used)), shown, used)


class WatchedCredits(Folder):
  def testTheWatcherShowsTheCreditsUsedAndUnknownWhenReadingFails(self):
    running = RunningBody(self.path("place.txt"))
    self.addCleanup(running.close)
    watch = resets.ResetWatch(self.path("resets.json"))
    resetsAt = datetime.datetime.now(datetime.timezone.utc) + datetime.timedelta(days=9)
    readings = [voice.Credits(374, 1000, resetsAt), voice.VoiceError("ElevenLabs answered 503: busy")]
    stop = threading.Event()

    def read():
      reading = readings.pop(0)
      if isinstance(reading, Exception):
        raise reading
      return reading

    watcher = threading.Thread(target=usage.watchVoiceCredits, args=(watch,),
      kwargs={"read": read, "pipe": running.pipe, "stop": stop, "poll": 1.0, "jitter": 0, "refresh": 0.05})
    with self.assertLogs("galena.usage", "WARNING") as logged:
      watcher.start()
      try:
        self.assertEqual(running.within(5, "pet", "codexSession=unknown codexWeek=unknown voice=37"),
          "codexSession=unknown codexWeek=unknown voice=37")
        self.assertEqual(running.within(5, "pet", "codexSession=unknown codexWeek=unknown voice=unknown"),
          "codexSession=unknown codexWeek=unknown voice=unknown")
      finally:
        stop.set()
        watcher.join(10)
    self.assertEqual(logged.output, ["WARNING:galena.usage:ElevenLabs' credits are unknown: ElevenLabs answered 503: busy"])

  def testANewMonthIsToldToThePetBeforeItsValue(self):
    watch = resets.ResetWatch(self.path("resets.json"))
    now = datetime.datetime.now(datetime.timezone.utc)
    readings = [voice.Credits(900, 1000, now - datetime.timedelta(minutes=5)), voice.Credits(3, 1000, now + datetime.timedelta(days=30))]
    stop = threading.Event()
    sent = []

    def read():
      reading = readings.pop(0)
      if not readings:
        stop.set()
      return reading

    with mock.patch.object(body, "sendCommand", lambda line, pipe: sent.append((line, pipe)) or ""):
      usage.watchVoiceCredits(watch, read=read, pipe="galenaTestPets", stop=stop, poll=0.05, jitter=0, refresh=1)
    self.assertEqual(sent, [("pet voice 90", "galenaTestPets"), ("pet reset voice", "galenaTestPets"), ("pet voice 0", "galenaTestPets")])


if __name__ == "__main__":
  unittest.main()
