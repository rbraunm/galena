import datetime
import json
import os
import tempfile
import threading
import unittest

from galenaClient import resets, usage

utc = datetime.timezone.utc


def at(day, hour=0, minute=0):
  return datetime.datetime(2026, 12, day, hour, minute, tzinfo=utc)


class Resets(unittest.TestCase):
  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.path = os.path.join(folder.name, "usage", "resets.json")

  def watch(self):
    return resets.ResetWatch(self.path)

  def testTheFirstReadingOfAWindowIsNotAReset(self):
    watch = self.watch()
    self.assertFalse(watch.observe("week", at(18), at(12)))
    self.assertIsNone(watch.lastReset("week"))

  def testReadingsOfOneWindowAreNotAReset(self):
    watch = self.watch()
    watch.observe("week", at(18), at(12))
    self.assertFalse(watch.observe("week", at(18), at(13)))
    self.assertFalse(watch.observe("week", at(18, 0, 30), at(14)))
    self.assertIsNone(watch.lastReset("week"))

  def testAWindowThatEndedAndBeganAgainIsDatedToWhenItEnded(self):
    watch = self.watch()
    watch.observe("week", at(18), at(12))
    with self.assertLogs("galena.usage.resets", "INFO") as logged:
      self.assertTrue(watch.observe("week", at(25), at(18, 6)))
    self.assertEqual(watch.lastReset("week"), at(18))
    self.assertEqual(logged.output, ["INFO:galena.usage.resets:the week window started over at 2026-12-18T00:00:00+00:00; "
      "it next resets at 2026-12-25T00:00:00+00:00"])

  def testAWindowThatEndedEarlyIsDatedToWhenItWasNoticed(self):
    watch = self.watch()
    watch.observe("voice", at(23), at(12))
    self.assertTrue(watch.observe("voice", at(30), at(15, 9)))
    self.assertEqual(watch.lastReset("voice"), at(15, 9))

  def testWindowsAreWatchedApart(self):
    watch = self.watch()
    watch.observe("week", at(18), at(12))
    watch.observe("fable", at(16), at(12))
    self.assertTrue(watch.observe("fable", at(23), at(16, 1)))
    self.assertFalse(watch.observe("week", at(18), at(16, 1)))
    self.assertEqual((watch.lastReset("week"), watch.lastReset("fable")), (None, at(16)))

  def testWhatWasSeenOutlivesTheWatch(self):
    first = self.watch()
    first.observe("week", at(18), at(12))
    second = self.watch()
    self.assertTrue(second.observe("week", at(25), at(19)))
    self.assertEqual(self.watch().lastReset("week"), at(18))
    with open(self.path, encoding="utf-8") as stored:
      self.assertEqual(json.load(stored), {"week": {"resetsAt": "2026-12-25T00:00:00+00:00", "lastReset": "2026-12-18T00:00:00+00:00"}})

  def testRecentResetsAreThoseWithinTheSpan(self):
    watch = self.watch()
    for name, resetsAt in (("week", at(18)), ("fable", at(16)), ("voice", at(23))):
      watch.observe(name, resetsAt, at(12))
    watch.observe("week", at(25), at(18, 1))
    watch.observe("fable", at(23), at(16, 1))
    self.assertEqual(watch.recentResets(at(18, 2), 3 * 3600), {"week": at(18)})
    self.assertEqual(watch.recentResets(at(18, 2), 3 * 86400), {"week": at(18), "fable": at(16)})

  def testATimeWithoutAZoneIsRefused(self):
    with self.assertRaises(resets.ResetError):
      self.watch().observe("week", datetime.datetime(2026, 12, 18), at(12))

  def testAnUnreadableFileIsRefused(self):
    os.makedirs(os.path.dirname(self.path))
    with open(self.path, "w", encoding="utf-8") as stored:
      stored.write("{\"week\": {\"lastReset\": null}}")
    with self.assertRaises(resets.ResetError):
      self.watch()


class WatchedUsage(unittest.TestCase):
  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.watch = resets.ResetWatch(os.path.join(folder.name, "resets.json"))

  def testTheUsageWatcherNoticesAWeekStartingOver(self):
    soon = datetime.datetime.now(utc) - datetime.timedelta(minutes=5)
    later = soon + datetime.timedelta(days=7)
    readings = [usage.Usage(usage.Limit(80.0, soon), {"Fable": usage.Limit(40.0, later)}),
      usage.Usage(usage.Limit(2.0, later), {"Fable": usage.Limit(41.0, later)})]
    stop = threading.Event()

    def read():
      reading = readings.pop(0)
      if not readings:
        stop.set()
      return reading

    with self.assertLogs("galena.usage.resets", "INFO"):
      usage.watchUsage(read=read, pipe="galenaTestNoBody", stop=stop, poll=0.05, jitter=0, refresh=0.02, resets=self.watch)
    self.assertEqual(self.watch.lastReset("week"), soon)
    self.assertIsNone(self.watch.lastReset("fable"))

  def testTheCreditWatcherNoticesTheMonthStartingOver(self):
    earlier = datetime.datetime.now(utc) - datetime.timedelta(hours=1)
    later = earlier + datetime.timedelta(days=30)
    readings = [usage.voice.Credits(700000, 731000, earlier), usage.voice.Credits(0, 731000, later)]
    stop = threading.Event()

    def read():
      reading = readings.pop(0)
      if not readings:
        stop.set()
      return reading

    usage.watchVoiceCredits(self.watch, read=read, pipe="galenaTestNoBody", stop=stop, poll=0.05, jitter=0, refresh=0.02)
    self.assertEqual(self.watch.lastReset("voice"), earlier)


if __name__ == "__main__":
  unittest.main()
