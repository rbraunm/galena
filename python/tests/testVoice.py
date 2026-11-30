import json
import os
import tempfile
import unittest
import wave
from unittest import mock
from urllib.parse import parse_qs, urlsplit

import requests
from requests.adapters import BaseAdapter

from galenaClient import voice
from runningBody import toneSamples

apiKey = "elevenlabs-test-key"


class RecordingTransport(BaseAdapter):
  """Stands in for the network: keeps each prepared request and answers with the next canned (status, body)."""

  def __init__(self, answers):
    super().__init__()
    self.answers = list(answers)
    self.requests = []

  def send(self, request, **keywordArguments):
    self.requests.append(request)
    status, content = self.answers.pop(0)
    response = requests.Response()
    response.status_code = status
    response._content = content if isinstance(content, bytes) else json.dumps(content).encode()
    response.request = request
    response.url = request.url
    return response

  def close(self):
    pass


class VoiceRecordings(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    self.speech = os.path.join(self.folder.name, "speech")
    patcher = mock.patch.object(voice, "readSecret", return_value={"apiKey": apiKey})
    self.readSecret = patcher.start()
    self.addCleanup(patcher.stop)

  def voiceAnswering(self, *answers):
    self.transport = RecordingTransport(answers)
    return voice.Voice(self.speech, self.transport)

  def testANewLineIsAskedOfElevenLabsInTheMoodsDelivery(self):
    sound = toneSamples(0.25)
    path, newRecording = self.voiceAnswering((200, sound)).record("Nothing caught fire.", "dry")
    request = self.transport.requests[0]
    address = urlsplit(request.url)
    self.assertEqual((request.method, address.netloc, address.path),
      ("POST", "api.elevenlabs.io", "/v1/text-to-speech/c0CDVzpqBeiaBfSaFx5S"))
    self.assertEqual(parse_qs(address.query), {"output_format": ["pcm_24000"]})
    self.assertEqual(request.headers["xi-api-key"], apiKey)
    self.assertEqual(json.loads(request.body), {"text": "[deadpan] Nothing caught fire.", "model_id": "eleven_v3"})
    self.readSecret.assert_called_once_with("services/elevenlabs/api")
    self.assertTrue(newRecording)
    self.assertEqual(os.path.dirname(path), self.speech)
    with wave.open(path, "rb") as recording:
      self.assertEqual((recording.getnchannels(), recording.getsampwidth(), recording.getframerate()), (1, 2, 24000))
      self.assertEqual(recording.readframes(recording.getnframes()), sound)

  def testANeutralLineCarriesNoDeliveryTag(self):
    self.voiceAnswering((200, toneSamples(0.1))).record("Fine.", "neutral")
    self.assertEqual(json.loads(self.transport.requests[0].body)["text"], "Fine.")

  def testARepeatedLineIsReadFromDisk(self):
    speaker = self.voiceAnswering((200, toneSamples(0.1)))
    first = speaker.record("Done.", "pleased")
    second = speaker.record("Done.", "pleased")
    self.assertEqual(second, (first[0], False))
    self.assertEqual(len(self.transport.requests), 1)
    self.readSecret.assert_called_once_with("services/elevenlabs/api")

  def testTheSameWordsInAnotherMoodAreRecordedAgain(self):
    speaker = self.voiceAnswering((200, toneSamples(0.1)), (200, toneSamples(0.2)))
    pleased, _ = speaker.record("Done.", "pleased")
    worried, newRecording = speaker.record("Done.", "worried")
    self.assertNotEqual(pleased, worried)
    self.assertTrue(newRecording)
    self.assertEqual([json.loads(request.body)["text"] for request in self.transport.requests],
      ["[warmly] Done.", "[concerned] Done."])

  def testARefusalNamesElevenLabsReasonAndLeavesNoRecording(self):
    speaker = self.voiceAnswering((401, {"detail": {"status": "invalid_api_key", "message": "Invalid API key"}}))
    with self.assertRaises(voice.VoiceError) as raised:
      speaker.record("Done.", "pleased")
    self.assertEqual(str(raised.exception), "ElevenLabs answered 401: Invalid API key")
    self.assertFalse(os.path.exists(self.speech))

  def testSoundThatIsNotWholeSamplesIsRefused(self):
    speaker = self.voiceAnswering((200, b"\x01\x02\x03"))
    with self.assertRaises(voice.VoiceError) as raised:
      speaker.record("Done.", "pleased")
    self.assertEqual(str(raised.exception), "ElevenLabs returned 3 bytes, which is not 16-bit sound")
    self.assertFalse(os.path.exists(self.speech))


if __name__ == "__main__":
  unittest.main()
