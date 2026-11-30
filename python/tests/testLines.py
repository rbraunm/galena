import json
import os
import tempfile
import unittest
import wave
from unittest import mock

from galenaClient import lines, voice
from runningBody import toneSamples
from testVoice import RecordingTransport


class RecordedLines(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    patcher = mock.patch.object(voice, "readSecret", return_value={"apiKey": "elevenlabs-test-key"})
    patcher.start()
    self.addCleanup(patcher.stop)
    self.target = os.path.join(self.folder.name, "lines")

  def record(self, *answers):
    self.transport = RecordingTransport(answers)
    return lines.recordLines(voice.Voice(os.path.join(self.folder.name, "speech"), self.transport), self.target)

  def testEveryLineTheBodyAsksForIsRecordedInTheWorriedDelivery(self):
    self.assertEqual(self.record((200, toneSamples(0.2)), (200, toneSamples(0.3))), ["login.wav", "gaveUp.wav"])
    self.assertEqual(sorted(os.listdir(self.target)), ["gaveUp.wav", "login.wav"])
    self.assertEqual([json.loads(request.body)["text"] for request in self.transport.requests], [
      "[concerned] I can't reach Claude. I think you need to sign in again. Right-click me to do it.",
      "[concerned] Claude keeps stopping, so I've stopped trying to start it. Have a look at my log."])
    with wave.open(os.path.join(self.target, "login.wav"), "rb") as recording:
      self.assertEqual(recording.readframes(recording.getnframes()), toneSamples(0.2))
    with wave.open(os.path.join(self.target, "gaveUp.wav"), "rb") as recording:
      self.assertEqual(recording.readframes(recording.getnframes()), toneSamples(0.3))

  def testRecordingAgainAsksElevenLabsForNothing(self):
    self.record((200, toneSamples(0.2)), (200, toneSamples(0.3)))
    os.remove(os.path.join(self.target, "login.wav"))
    self.assertEqual(self.record(), [])
    self.assertEqual(sorted(os.listdir(self.target)), ["gaveUp.wav", "login.wav"])
    self.assertEqual(self.transport.requests, [])


if __name__ == "__main__":
  unittest.main()
