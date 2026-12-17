import os
import subprocess
import tempfile
import unittest
import wave
from unittest import mock
from urllib.parse import parse_qs, urlsplit

from galenaClient import history, voice
from runningBody import toneSamples
from testVoice import RecordingTransport, apiKey


def historyItem(lineID, madeAt, text="", dialogue=None, outputFormat="pcm_24000"):
  return {"history_item_id": lineID, "date_unix": madeAt, "text": text, "dialogue": dialogue,
    "output_format": outputFormat, "source": "TTS", "model_id": "eleven_v3"}


def galenaSaid(text):
  return [{"text": text, "voice_id": voice.voiceID, "voice_name": "Galena"}]


class LineHistory(unittest.TestCase):
  def setUp(self):
    patcher = mock.patch.object(history, "readSecret", return_value={"apiKey": apiKey})
    self.readSecret = patcher.start()
    self.addCleanup(patcher.stop)
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.folder = folder.name

  def answering(self, *answers):
    self.transport = RecordingTransport(answers)
    return self.transport

  def addresses(self):
    return [(request.method, urlsplit(request.url).path) for request in self.transport.requests]

  def testRecentLinesComeNewestFirstWithTheirWords(self):
    lines = history.recentLines(2, self.answering((200, {"history": [
      historyItem("lineTwo", 1797436013, dialogue=galenaSaid("[amused] Goals noted.")),
      historyItem("lineOne", 1797435724, text="Done.")], "has_more": True})))
    self.assertEqual(lines, [
      {"lineID": "lineTwo", "madeAt": "2026-12-16T15:46:53+00:00", "text": "[amused] Goals noted."},
      {"lineID": "lineOne", "madeAt": "2026-12-16T15:42:04+00:00", "text": "Done."}])
    request = self.transport.requests[0]
    self.assertEqual(self.addresses(), [("GET", "/v1/history")])
    self.assertEqual(parse_qs(urlsplit(request.url).query), {"page_size": ["2"]})
    self.assertEqual(request.headers["xi-api-key"], apiKey)
    self.readSecret.assert_called_once_with("services/elevenlabs/api")

  def testACountOutsideOneToAHundredIsRefusedBeforeAsking(self):
    transport = self.answering()
    for count in (0, 101):
      with self.assertRaisesRegex(ValueError, f"count is from 1 to 100, not {count}"):
        history.recentLines(count, transport)
    self.assertEqual(transport.requests, [])

  def testALineIsWrittenAsTheWaveItWasMadeAs(self):
    sound = toneSamples(0.5)
    path = os.path.join(self.folder, "line.wav")
    written = history.writeLine("lineTwo", path, self.answering(
      (200, historyItem("lineTwo", 1797436013, dialogue=galenaSaid("[amused] Goals noted."))), (200, sound)))
    self.assertEqual(written, {"path": path, "seconds": 0.5, "text": "[amused] Goals noted."})
    self.assertEqual(self.addresses(), [("GET", "/v1/history/lineTwo"), ("GET", "/v1/history/lineTwo/audio")])
    with wave.open(path, "rb") as recording:
      self.assertEqual((recording.getnchannels(), recording.getsampwidth(), recording.getframerate()), (1, 2, 24000))
      self.assertEqual(recording.readframes(recording.getnframes()), sound)

  def testALineIsWrittenAsAnMP3OfTheSameLength(self):
    path = os.path.join(self.folder, "line.mp3")
    history.writeLine("lineTwo", path, self.answering(
      (200, historyItem("lineTwo", 1797436013, text="Done.")), (200, toneSamples(2.0))))
    probed = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=format_name,duration", "-of",
      "default=noprint_wrappers=1", path], check=True, capture_output=True, text=True).stdout.split()
    self.assertEqual(probed[0], "format_name=mp3")
    self.assertAlmostEqual(float(probed[1].split("=")[1]), 2.0, delta=0.06)

  def testAFileAlreadyThereIsNeverReplaced(self):
    path = os.path.join(self.folder, "line.wav")
    with open(path, "wb") as existing:
      existing.write(b"kept")
    transport = self.answering()
    with self.assertRaisesRegex(ValueError, "already exists"):
      history.writeLine("lineTwo", path, transport)
    with open(path, "rb") as existing:
      self.assertEqual(existing.read(), b"kept")
    self.assertEqual(transport.requests, [])

  def testOnlyWaveAndMP3AreWritten(self):
    transport = self.answering()
    with self.assertRaisesRegex(ValueError, r"\.wav or \.mp3, not \.ogg"):
      history.writeLine("lineTwo", os.path.join(self.folder, "line.ogg"), transport)
    self.assertEqual(transport.requests, [])

  def testARelativePathIsRefused(self):
    with self.assertRaisesRegex(ValueError, "is not an absolute path"):
      history.writeLine("lineTwo", "line.wav", self.answering())

  def testALineMadeInAnotherFormatIsRefusedBeforeItsSoundIsFetched(self):
    with self.assertRaisesRegex(voice.VoiceError, "line lineTwo was made as mp3_44100_128, not pcm_24000"):
      history.writeLine("lineTwo", os.path.join(self.folder, "line.wav"),
        self.answering((200, historyItem("lineTwo", 1797436013, text="Done.", outputFormat="mp3_44100_128"))))
    self.assertEqual(self.addresses(), [("GET", "/v1/history/lineTwo")])
    self.assertFalse(os.path.exists(os.path.join(self.folder, "line.wav")))

  def testAnUnknownLineIsReported(self):
    with self.assertRaisesRegex(voice.VoiceError, "ElevenLabs answered 404: History item not found"):
      history.writeLine("noSuchLine", os.path.join(self.folder, "line.wav"),
        self.answering((404, {"detail": {"status": "not_found", "message": "History item not found"}})))


if __name__ == "__main__":
  unittest.main()
