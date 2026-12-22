import os
import subprocess
import threading
import time
import unittest

from galenaClient import body, codexUsage, usage
from picture import Picture
from runningBody import RunningBody, bodyProgram
from testQuestion import QuestionWindow, cancelID, firstChoiceID
from testUsage import Folder, canvasTop, hueApart, hueOf, lightColors, rgbOf, scale, shadeColor, shellColor, transparent

noon = 1797706800  # 2026-12-19 19:00 UTC, mid-month so that the month is the same in every time zone
summer = 1784487600  # 2026-07-19 19:00 UTC
day = 24 * 60 * 60
boostGreen = (0x2f, 0xb3, 0x44, 255)
nothingKnown = "claudeResets=unknown codexResets=unknown voiceResets=unknown claudeBoost=unknown"


def at(x, y):
  """A canvas point as a pixel of a render at the test scale."""
  return round(x * scale), round((y + canvasTop) * scale)


class Gift:
  """Where to look for one service's present in a render."""

  def __init__(self, option, x, floorY, width, boxHeight, lidHeight):
    self.option = option
    self.height = boxHeight + lidHeight
    self.ribbon = at(x, floorY - boxHeight / 2)
    self.paper = at(x + width / 2 - 3.5, floorY - boxHeight / 2)
    self.nextPaper = at(x + width / 2 - 1.5, floorY - self.height - boxHeight / 2)
    self.nextRibbon = at(x + 1, floorY - self.height - boxHeight / 2)


claudeGift = Gift("--claudeResets", 200, 426, 46, 30, 10)
codexGift = Gift("--codexResets", 318, 426, 32, 12, 7)
voiceGift = Gift("--voiceResets", 80, 51, 15, 18, 6)
gifts = (claudeGift, codexGift, voiceGift)
firstBulb = at(76.5, 77)
circleEdge = at(78, 87 - 9.5)


class OfferCommand(Folder):
  def startBody(self, settings=None):
    settingsPath = self.writeFile("settings.txt", settings) if settings is not None else None
    running = RunningBody(self.path("place.txt"), settingsPath)
    self.addCleanup(running.close)
    return running

  def refusal(self, running, line):
    with self.assertRaises(body.BodyError) as raised:
      running.send(line)
    return str(raised.exception)

  def testEveryOfferIsUnknownUntilAClientSendsIt(self):
    self.assertEqual(self.startBody().send("offer"), nothingKnown)

  def testEachValueIsTakenOnItsOwnAndResetsAreKeptSoonestFirst(self):
    running = self.startBody()
    self.assertEqual(running.send("offer claudeResets 4102531200,never,4102444800"), "")
    self.assertEqual(running.send("offer codexResets none"), "")
    self.assertEqual(running.send("offer claudeBoost 1.5@4102444800"), "")
    self.assertEqual(running.send("offer"),
      "claudeResets=4102444800,4102531200,never codexResets=none voiceResets=unknown claudeBoost=1.5@4102444800")
    self.assertEqual(running.send("offer claudeResets unknown"), "")
    self.assertEqual(running.send("offer claudeBoost none"), "")
    self.assertEqual(running.send("offer"), "claudeResets=unknown codexResets=none voiceResets=unknown claudeBoost=none")

  def testAValueThatMakesNoSenseIsRefusedAndTheShownOneStays(self):
    running = self.startBody()
    running.send("offer voiceResets 4102444800")
    running.send("offer claudeBoost 2@4102444800")
    for value, moment in (("soon", "soon"), ("-5", "-5"), ("4102444800,", ""), ("1.5", "1.5"), ("99999999999", "99999999999")):
      self.assertEqual(self.refusal(running, f"offer voiceResets {value}"),
        f'offer voiceResets takes times as whole seconds since 1970, not "{moment}"')
    for value in ("2", "1@4102444800", "0.5@4102444800", "x@4102444800", "2.@4102444800", "@4102444800"):
      self.assertEqual(self.refusal(running, f"offer claudeBoost {value}"),
        f'offer claudeBoost takes a factor above 1 and when it ends, as 2@1767484800, or none or unknown, not "{value}"')
    self.assertEqual(self.refusal(running, "offer claudeBoost 2@soon"),
      'offer claudeBoost takes times as whole seconds since 1970, not "soon"')
    self.assertEqual(running.send("offer"),
      "claudeResets=unknown codexResets=unknown voiceResets=4102444800 claudeBoost=2@4102444800")

  def testAnUnknownNameOrAMissingValueIsRefused(self):
    running = self.startBody()
    self.assertEqual(self.refusal(running, "offer codexBoost none"),
      'unknown offer value "codexBoost"; known: claudeResets,codexResets,voiceResets,claudeBoost')
    self.assertEqual(self.refusal(running, "offer claudeResets"),
      "offer takes a value, claudeResets, codexResets, voiceResets or claudeBoost, and what is offered, none or unknown")

  def testAValueNotSentAgainWithinTheHoldBecomesUnknownOnItsOwn(self):
    running = self.startBody("usageHoldSeconds=1\n")
    running.send("offer claudeResets 4102444800")
    time.sleep(0.7)
    running.send("offer claudeBoost 2@4102444800")
    onlyBoost = "claudeResets=unknown codexResets=unknown voiceResets=unknown claudeBoost=2@4102444800"
    self.assertEqual(running.within(3, "offer", onlyBoost), onlyBoost)
    self.assertEqual(running.within(3, "offer", nothingKnown), nothingKnown)


class PressedPresent(Folder):
  def setUp(self):
    super().setUp()
    self.running = RunningBody(self.path("place.txt"))
    self.addCleanup(self.running.close)

  def refusal(self, line):
    with self.assertRaises(body.BodyError) as raised:
      self.running.send(line)
    return str(raised.exception)

  def confirm(self):
    self.running.send("offer codexResets 4102444800")
    self.running.send("unwrap codexResets")
    QuestionWindow(self.running.process.pid).click(firstChoiceID)

  def testOnlyAPresentThatIsThereOpens(self):
    self.assertEqual(self.refusal("unwrap codexResets"), "there is no present for codexResets")
    self.running.send("offer claudeResets 4102444800")
    self.running.send("offer voiceResets 4102444800")
    self.assertEqual(self.running.send("unwrap claudeResets"), "")
    self.assertEqual(self.running.send("wanted"), "none")
    self.assertEqual(self.refusal("unwrap voiceResets"), "the voice's present does not open")

  def testAResetIsWantedOnlyOnceThePersonConfirmsItAndIsHandedOverOnce(self):
    self.running.send(f"offer codexResets {summer + 100 * 365 * day}")
    self.running.send("pet codexWeek 71")
    self.running.send("unwrap codexResets")
    self.assertEqual(self.running.send("wanted"), "none")
    window = QuestionWindow(self.running.process.pid)
    title, detail = window.labels()
    self.assertEqual(title, "Use a free Codex reset?")
    until = time.localtime(summer + 100 * 365 * day)
    ends = f"{time.strftime('%A, %B', until)} {until.tm_mday} at {time.strftime('%I:%M %p', until).lstrip('0')}"
    self.assertEqual(detail, "It refills Codex's session (not known) and week (71% used) now. It cannot be undone. "
      f"The reset must be used by {ends}.")
    window.click(cancelID)
    self.assertEqual(self.running.send("wanted"), "none")
    self.confirm()
    self.assertEqual(self.running.within(2, "wanted", "codexResets"), "codexResets")
    self.assertEqual(self.running.send("wanted"), "none")
    self.assertEqual(self.refusal("unwrap codexResets"), "the Codex reset is already being used")
    self.assertEqual(self.running.send("resetDone used"), "")
    self.assertEqual(self.refusal("resetDone used"), "no reset is being used")

  def testConfirmingLeavesAWaitingQuestionAlone(self):
    self.running.send("ask title=Which choice=One")
    self.confirm()
    self.assertEqual(self.running.within(2, "wanted", "codexResets"), "codexResets")
    self.assertEqual(self.running.send("question"), "waiting")

  def watch(self, use):
    stop = threading.Event()
    watcher = threading.Thread(target=codexUsage.watchWantedReset, args=(use, self.running.pipe, stop, 0.05))
    watcher.start()
    self.addCleanup(watcher.join, 10)
    self.addCleanup(stop.set)

  def testTheToolsUseAConfirmedResetOnceAndTellTheBody(self):
    used = []
    self.watch(lambda: used.append(True) or "reset")
    time.sleep(0.3)
    self.assertEqual(used, [])
    self.confirm()
    deadline = time.monotonic() + 5
    while not used and time.monotonic() < deadline:
      time.sleep(0.05)
    time.sleep(0.3)
    self.assertEqual(used, [True])
    self.assertEqual(self.refusal("resetDone used"), "no reset is being used")

  def testAResetThatFailsIsLoggedAndCanBeTriedAgain(self):
    failed = threading.Event()

    def use():
      failed.set()
      raise usage.UsageError("codex app-server did not answer")

    with self.assertLogs("galena.usage.codex", "ERROR") as logged:
      self.watch(use)
      self.confirm()
      self.assertTrue(failed.wait(5))
      time.sleep(0.3)
    self.assertEqual(logged.output, ["ERROR:galena.usage.codex:the Codex reset was not confirmed: codex app-server did not answer"])
    self.assertEqual(self.running.send("unwrap codexResets"), "")


class RenderedOffers(Folder):
  def render(self, *options, now=noon):
    path = self.path("offers.png")
    if os.path.exists(path):
      os.remove(path)
    settingsPath = self.writeFile("render.txt", "usageReducedMotion=off\n")
    done = subprocess.run([bodyProgram, "--render", path, "--scale", str(scale), "--settings", settingsPath, "--now", str(now),
      *map(str, options)], capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stderr), (0, b""))
    return Picture(path)

  def pixels(self, picture):
    return [picture.pixel(x, y) for y in range(0, picture.height, 2) for x in range(0, picture.width, 2)]

  def assertLitIn(self, picture, band, point):
    self.assertLess(hueApart(hueOf(picture.pixel(*point)), hueOf(rgbOf(lightColors[band]))), 6, band)

  def testEachServicesPresentShowsWithItsOwnResetAlone(self):
    for held in gifts:
      picture = self.render(held.option, noon + 3 * day)
      for gift in gifts:
        if gift is held:
          self.assertEqual(picture.pixel(*gift.ribbon)[:3], rgbOf(lightColors["calm"]), gift.option)
          self.assertEqual(picture.pixel(*gift.paper), shadeColor, gift.option)
        else:
          self.assertNotEqual(picture.pixel(*gift.paper), shadeColor, gift.option)

  def testNoneUnknownAndEndedOffersDrawNothing(self):
    bare = self.pixels(self.render())
    for value in ("none", "unknown", noon, noon - day):
      self.assertEqual(self.pixels(self.render(*[word for gift in gifts for word in (gift.option, value)])), bare, value)
    for value in ("none", "unknown", f"2@{noon}"):
      self.assertEqual(self.pixels(self.render("--claudeBoost", value)), bare, value)

  def testTheRibbonTurnsAmberOnTheLastDay(self):
    for gift in gifts:
      self.assertEqual(self.render(gift.option, noon + day + 1).pixel(*gift.ribbon)[:3], rgbOf(lightColors["calm"]))
      self.assertEqual(self.render(gift.option, noon + day).pixel(*gift.ribbon)[:3], rgbOf(lightColors["amber"]))

  def testMorePresentsStackWithTheSoonestOnTop(self):
    one = self.render("--claudeResets", noon + 3 * day)
    self.assertNotEqual(one.pixel(*claudeGift.nextPaper), shadeColor)
    two = self.render("--claudeResets", f"{noon + 3 * day},{noon + day // 2}")
    self.assertEqual(two.pixel(*claudeGift.nextPaper), shadeColor)
    self.assertEqual(two.pixel(*claudeGift.nextRibbon)[:3], rgbOf(lightColors["amber"]))
    self.assertEqual(two.pixel(*claudeGift.ribbon)[:3], rgbOf(lightColors["calm"]))

  def testThePresentsWordsShowOnlyWhilePointedAt(self):
    inPill = at(200 - 70, 426 - 40 - 15 - 18 - 9)
    self.assertEqual(self.render("--claudeResets", noon + 3 * day).pixel(*inPill), transparent)
    self.assertEqual(self.render("--claudeResets", noon + 3 * day, "--offerHover").pixel(*inPill), shellColor)

  def testAUsedPresentOpensAndIsGoneAtTheEnd(self):
    opening = self.render("--claudeResets", "none", "--opening", "0.6")
    self.assertEqual(opening.pixel(*claudeGift.paper), shadeColor)
    self.assertEqual(self.render("--claudeResets", "none", "--opening", "1.8").pixel(*claudeGift.paper)[3], self.render().pixel(*claudeGift.paper)[3])

  def testTheBoostIsChristmasLightsInDecemberAndJanuaryAndTheCircleOtherwise(self):
    for month, moment, lights in (("December", noon, True), ("January", noon + 31 * day, True), ("February", noon + 62 * day, False),
        ("July", summer, False), ("November", noon - 31 * day, False)):
      picture = self.render("--claudeBoost", f"2@{moment + 5 * day}", now=moment)
      if lights:
        self.assertLitIn(picture, "amber", firstBulb)
        self.assertNotEqual(picture.pixel(*circleEdge), boostGreen, month)
      else:
        self.assertEqual(picture.pixel(*circleEdge), boostGreen, month)
        self.assertEqual(picture.pixel(*at(261.5, 77)), shellColor, month)

  def testNothingMovesWhileGalenaIsDormant(self):
    options = ("--asleep", "--link", "down", "--claudeResets", noon + 3 * day, "--claudeBoost", f"2@{noon + 3 * day}")
    pictures = [self.pixels(self.render(*options, "--seconds", seconds)) for seconds in ("0", "0.9", "2.3")]
    self.assertEqual(pictures[1], pictures[0])
    self.assertEqual(pictures[2], pictures[0])

  def testTheLightsTwinkleWhileSomeoneIsThere(self):
    options = ("--claudeBoost", f"2@{noon + 3 * day}")
    glow = at(76.5, 77 + 9.5)
    self.assertNotEqual(self.render(*options, "--seconds", "0").pixel(*glow), self.render(*options, "--seconds", "1").pixel(*glow))

  def testTheUsageLightsAndTheirWordsStayAsTheyWere(self):
    usage = ("--usageWeek", "48", "--usageFable", "80", "--hover")
    bare = self.render(*usage)
    offered = self.render(*usage, "--claudeResets", noon + 3 * day, "--codexResets", noon + 3 * day, "--claudeBoost", f"2@{noon + 3 * day}")
    region = [at(x, y) for y in range(84, 190) for x in range(328, 465)]
    self.assertEqual([offered.pixel(*point) for point in region], [bare.pixel(*point) for point in region])


if __name__ == "__main__":
  unittest.main()
