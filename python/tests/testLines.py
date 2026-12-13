import os
import tempfile
import unittest
import wave
from unittest import mock

from galenaClient import lines, voice
from runningBody import toneSamples
from testVoice import RecordingTransport, spokenTexts

loginText = "[concerned] I can't reach Claude. I think you need to sign in again. Right-click me to do it."
gaveUpText = "[concerned] Claude keeps stopping, so I've stopped trying to start it. Have a look at my log."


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
    return lines.recordLines(voice.Voice(self.transport, "galenaTestNoVoiceSettings"), self.target)

  def sound(self, name):
    with wave.open(os.path.join(self.target, name), "rb") as recording:
      return recording.readframes(recording.getnframes())

  def testEveryLineIsRecordedInItsOwnDelivery(self):
    sounds = [(200, toneSamples(0.1 + index / 20)) for index in range(len(lines.recordedLines))]
    self.assertEqual(self.record(*sounds), list(lines.recordedLines))
    self.assertEqual(sorted(os.listdir(self.target)), sorted(lines.recordedLines))
    spoken = spokenTexts(self.transport)
    self.assertEqual(spoken[:2], [loginText, gaveUpText])
    self.assertIn("[apologetic] I'm out of voice credits, so I'll go quiet. Everything I'd say is still in writing.", spoken)
    self.assertIn("[warmly] Claude's week just reset. Plenty of room again.", spoken)
    for (name, _), (_, sound) in zip(lines.recordedLines.items(), sounds):
      self.assertEqual(self.sound(name), sound)

  def recordAll(self):
    return self.record(*[(200, toneSamples(0.2)) for _ in lines.recordedLines])

  def testLinesAlreadyThereAreNotMadeAgain(self):
    self.recordAll()
    self.assertEqual(self.record(), [])
    self.assertEqual(self.transport.requests, [])

  def testADeletedLineIsTheOnlyOneMadeAgain(self):
    self.recordAll()
    os.remove(os.path.join(self.target, "login.wav"))
    self.assertEqual(self.record((200, toneSamples(0.4))), ["login.wav"])
    self.assertEqual(spokenTexts(self.transport), [loginText])
    self.assertEqual((self.sound("login.wav"), self.sound("gaveUp.wav")), (toneSamples(0.4), toneSamples(0.2)))


if __name__ == "__main__":
  unittest.main()
