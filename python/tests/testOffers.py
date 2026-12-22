import datetime
import os
import tempfile
import threading
import unittest

from galenaClient import codexUsage, offers, plans, usage, voice
from runningBody import RunningBody

utc = datetime.timezone.utc
now = datetime.datetime(2026, 12, 22, 0, 0, tzinfo=utc)
sunday = datetime.datetime(2026, 12, 27, 16, 0, tzinfo=utc)


def day(number, hour=0):
  return datetime.datetime(2026, 12, number, hour, tzinfo=utc)


class Book(unittest.TestCase):
  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.path = os.path.join(folder.name, "offers.json")
    self.book = offers.OfferBook(self.path)


class NotedOffers(Book):
  def testWhatIsNotedIsReadByAnotherBookSoonestToEndFirst(self):
    boost = offers.Offer("claude", "boost", day(31), 2)
    reset = offers.Offer("claude", "reset", day(25, 8))
    self.book.note(boost, now)
    self.book.note(reset, now)
    self.assertEqual(offers.OfferBook(self.path).current(now), [reset, boost])

  def testAnOfferIsGoneOnceItEnds(self):
    self.book.note(offers.Offer("claude", "reset", day(25)), now)
    self.assertEqual(len(self.book.current(day(24, 23))), 1)
    self.assertEqual(self.book.current(day(25)), [])

  def testAnOfferIsNotedOnceAndNotAfterItsEnd(self):
    self.book.note(offers.Offer("claude", "reset", day(25)), now)
    with self.assertRaisesRegex(offers.OfferError, "already noted"):
      self.book.note(offers.Offer("claude", "reset", day(25)), now)
    with self.assertRaisesRegex(offers.OfferError, "already passed"):
      self.book.note(offers.Offer("claude", "reset", day(21)), now)

  def testForgettingTakesOneOfferAndRefusesAnUnknownOne(self):
    kept, dropped = offers.Offer("claude", "reset", day(25)), offers.Offer("claude", "reset", day(26))
    self.book.note(kept, now)
    self.book.note(dropped, now)
    self.book.forget(dropped.offerID)
    self.assertEqual(self.book.current(now), [kept])
    with self.assertRaisesRegex(offers.OfferError, dropped.offerID):
      self.book.forget(dropped.offerID)

  def testAnOfferThatMakesNoSenseIsRefused(self):
    for service, kind, until, factor in (("gemini", "reset", day(25), None), ("claude", "gift", day(25), None),
        ("codex", "reset", day(25), None), ("claude", "reset", datetime.datetime(2026, 12, 25), None),
        ("claude", "boost", day(25), None), ("claude", "boost", day(25), 1), ("claude", "reset", day(25), 2)):
      with self.assertRaises(offers.OfferError, msg=(service, kind, until, factor)):
        offers.Offer(service, kind, until, factor)

  def testAFileOfAnotherShapeIsAnError(self):
    for text in ("{}", "[{\"service\": \"claude\"}]", "not JSON"):
      with open(self.path, "w", encoding="utf-8") as stored:
        stored.write(text)
      with self.assertRaises(offers.OfferError, msg=text):
        self.book.current(now)


class UsedReset(Book):
  def setUp(self):
    super().setUp()
    self.first = offers.Offer("claude", "reset", day(25))
    self.second = offers.Offer("claude", "reset", day(26))
    for offer in (self.second, self.first, offers.Offer("claude", "boost", day(30), 2)):
      self.book.note(offer, now)

  def held(self):
    return [offer for offer in self.book.current(now) if offer.kind == "reset"]

  def testAWeekEmptiedBeforeItsTimeUsesTheResetThatEndsSoonest(self):
    self.assertFalse(self.book.observeClaudeWeek(97.0, sunday, now))
    self.assertTrue(self.book.observeClaudeWeek(0.4, sunday + datetime.timedelta(seconds=2), now))
    self.assertEqual(self.held(), [self.second])

  def testAWeekThatEndedOnTimeUsesNone(self):
    self.book.observeClaudeWeek(97.0, sunday, now)
    self.assertFalse(self.book.observeClaudeWeek(0.0, sunday + datetime.timedelta(days=7), now))
    self.assertEqual(self.held(), [self.first, self.second])

  def testASmallCorrectionOrARiseUsesNone(self):
    for percent in (48.0, 46.5, 60.0, 30.0):
      self.assertFalse(self.book.observeClaudeWeek(percent, sunday, now), percent)
    self.assertEqual(self.held(), [self.first, self.second])

  def testTheUsageWatcherTellsTheBook(self):
    soon = datetime.datetime.now(utc) + datetime.timedelta(days=3)
    self.book.note(offers.Offer("claude", "reset", soon), datetime.datetime.now(utc))
    readings = [usage.Usage(usage.Limit(80.0, soon), {"Fable": None}), usage.Usage(usage.Limit(1.0, soon), {"Fable": None})]
    stop = threading.Event()

    def read():
      reading = readings.pop(0)
      if not readings:
        stop.set()
      return reading

    before = len(self.book.load())
    usage.watchUsage(read=read, pipe="galenaTestNoBody", stop=stop, poll=0.05, jitter=0, refresh=0.02, offerBook=self.book)
    self.assertEqual(len(self.book.load()), before - 1)


class ShownOffers(Book):
  def testTheWatcherShowsWhatIsNotedOnTheBody(self):
    running = RunningBody(os.path.join(os.path.dirname(self.path), "place.txt"))
    self.addCleanup(running.close)
    noted = datetime.datetime.now(utc)
    ends = [datetime.datetime(2100, 1, number, tzinfo=utc) for number in (1, 2, 3, 4)]
    for offer in (offers.Offer("claude", "reset", ends[1]), offers.Offer("claude", "reset", ends[0]), offers.Offer("voice", "reset", ends[2]),
        offers.Offer("claude", "boost", ends[3], 2), offers.Offer("claude", "boost", ends[0], 1.5), offers.Offer("codex", "boost", ends[0], 3)):
      self.book.note(offer, noted)
    stop = threading.Event()

    def read():
      stop.set()
      return usage.Usage(None, {"Fable": None})

    with self.assertLogs("galena.usage", "INFO"):
      usage.watchUsage(read=read, pipe=running.pipe, stop=stop, poll=0.05, jitter=0, refresh=0.02, offerBook=self.book)
    self.assertEqual(running.send("offer"),
      "claudeResets=4102444800,4102531200 codexResets=unknown voiceResets=4102617600 claudeBoost=2@4102704000")

  def testNothingNotedIsNoneAndABookThatCannotBeReadIsUnknown(self):
    self.assertEqual(usage.notedValues(self.book, now), {"claudeResets": "none", "voiceResets": "none", "claudeBoost": "none"})
    with open(self.path, "w", encoding="utf-8") as stored:
      stored.write("not JSON")
    with self.assertLogs("galena.usage", "WARNING"):
      self.assertEqual(usage.notedValues(self.book, now),
        {"claudeResets": "unknown", "voiceResets": "unknown", "claudeBoost": "unknown"})


class EveryPlan(Book):
  def readPlans(self, **readers):
    reads = {"readClaude": lambda: usage.Usage(usage.Limit(48.2, sunday), {"Fable": usage.Limit(5.8, sunday)}),
      "readCodex": lambda: codexUsage.CodexUsage(codexUsage.Window(3.0, day(22, 4)), codexUsage.Window(50.0, day(27, 2)), (day(26, 5),)),
      "readVoice": lambda: voice.Credits(730942, 731000, day(24))}
    return plans.readPlans(self.book, now, **{**reads, **readers})

  def testEachPlanHasItsUsageItsRefillsAndItsOffers(self):
    reset, boost = offers.Offer("claude", "reset", day(25, 8)), offers.Offer("claude", "boost", day(31), 2)
    self.book.note(reset, now)
    self.book.note(boost, now)
    read = self.readPlans()
    self.assertEqual(read["claude"], {"week": {"percent": 48, "resetsAt": plans.told(sunday)},
      "fable": {"percent": 6, "resetsAt": plans.told(sunday)},
      "freeResets": [{"until": plans.told(day(25, 8)), "offerID": reset.offerID}],
      "boosts": [{"factor": 2, "until": plans.told(day(31)), "offerID": boost.offerID}]})
    self.assertEqual(read["codex"], {"session": {"percent": 3, "resetsAt": plans.told(day(22, 4))},
      "week": {"percent": 50, "resetsAt": plans.told(day(27, 2))}, "freeResets": [{"until": plans.told(day(26, 5))}], "boosts": []})
    self.assertEqual(read["voice"], {"month": {"percent": 99, "resetsAt": plans.told(day(24)), "creditsLeft": 58},
      "freeResets": [], "boosts": []})

  def testAServiceThatCannotBeReadHidesNoOther(self):
    def fail():
      raise usage.UsageError("claude.exe did not answer")

    self.book.note(offers.Offer("claude", "reset", day(25)), now)
    read = self.readPlans(readClaude=fail)
    self.assertEqual(read["claude"]["error"], "claude.exe did not answer")
    self.assertEqual(len(read["claude"]["freeResets"]), 1)
    self.assertEqual(read["codex"]["week"]["percent"], 50)


if __name__ == "__main__":
  unittest.main()
