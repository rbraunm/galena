import os
import tempfile
import unittest
from unittest import mock

from galenaClient import body, speech, voice
from galenaMcp import server
from runningBody import RunningBody, toneSamples
from testVoice import RecordingTransport


class SayThroughTheBody(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    patcher = mock.patch.object(voice, "readSecret", return_value={"apiKey": "elevenlabs-test-key"})
    patcher.start()
    self.addCleanup(patcher.stop)
    self.body = RunningBody(os.path.join(self.folder.name, "place.txt"))
    self.addCleanup(self.body.close)

  def say(self, text, mood, *answers):
    self.transport = RecordingTransport(answers)
    return speech.say(text, mood, voice.Voice(os.path.join(self.folder.name, "speech"), self.transport), self.body.pipe)

  def testANewLineIsRecordedThenPlayed(self):
    self.assertEqual(self.say("  Both drives\npass.  ", "pleased", (200, toneSamples(0.5))), {"seconds": 0.5, "newRecording": True})
    self.assertEqual(self.transport.requests[0].body, b'{"text": "[warmly] Both drives pass.", "model_id": "eleven_v3"}')
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=1 queued=0")

  def testARepeatedLinePlaysWithoutElevenLabs(self):
    self.say("Done.", "neutral", (200, toneSamples(0.2)))
    self.assertEqual(self.say("Done.", "neutral"), {"seconds": 0.2, "newRecording": False})
    self.assertEqual(self.transport.requests, [])

  def testAnUnknownMoodCostsNothingAtElevenLabs(self):
    with self.assertRaises(ValueError) as raised:
      self.say("Done.", "grumpy")
    self.assertEqual(str(raised.exception),
      'unknown mood "grumpy"; known: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy')
    self.assertEqual(self.transport.requests, [])
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testAnEmptyLineIsRefused(self):
    with self.assertRaises(ValueError) as raised:
      self.say(" \n ", "neutral")
    self.assertEqual(str(raised.exception), "there is nothing to say")
    self.assertEqual(self.transport.requests, [])

  def testALineOverTheLimitIsRefused(self):
    with self.assertRaises(ValueError) as raised:
      self.say("a" * 801, "neutral")
    self.assertEqual(str(raised.exception), "a line is at most 800 characters; this one has 801")
    self.assertEqual(self.transport.requests, [])

  def testTheToolsNameTheBodysVocabulary(self):
    words = body.vocabulary(self.body.pipe)
    moods = "Moods: " + ", ".join(words["moods"]) + "."
    self.assertIn(moods, " ".join(server.say.__doc__.split()))
    self.assertIn(moods, " ".join(server.setMood.__doc__.split()))
    self.assertIn("Gestures: " + ", ".join(words["gestures"]) + ".", " ".join(server.gesture.__doc__.split()))

  def testEveryDeliveryTagBelongsToAMoodTheBodyKnows(self):
    self.assertEqual(set(voice.deliveryTags) - set(body.vocabulary(self.body.pipe)["moods"]), set())


class SayWithoutABody(unittest.TestCase):
  def testAMissingBodyIsReportedBeforeAnythingIsRecorded(self):
    transport = RecordingTransport([])
    with tempfile.TemporaryDirectory() as folder, self.assertRaises(body.BodyError) as raised:
      speech.say("Done.", "neutral", voice.Voice(folder, transport), "galenaTestNoSuchBody")
    self.assertEqual(str(raised.exception), "Galena's body is not running (no pipe named galenaTestNoSuchBody)")
    self.assertEqual(transport.requests, [])


if __name__ == "__main__":
  unittest.main()
