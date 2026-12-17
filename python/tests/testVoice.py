import datetime
import json
import os
import tempfile
import unittest
from unittest import mock
from urllib.parse import parse_qs, urlsplit

import requests
from requests.adapters import BaseAdapter

from galenaClient import voice
from runningBody import toneSamples

apiKey = "elevenlabs-test-key"
# No file is there, so a test speaks with no pronunciation dictionary, whatever this machine is tuned to use.
noSettings = "galenaTestNoVoiceSettings"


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


def spokenTexts(transport):
  return [json.loads(request.body)["text"] for request in transport.requests]


class VoiceSynthesis(unittest.TestCase):
  def setUp(self):
    patcher = mock.patch.object(voice, "readSecret", return_value={"apiKey": apiKey})
    self.readSecret = patcher.start()
    self.addCleanup(patcher.stop)
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.folder = folder.name

  def voiceAnswering(self, *answers, settings=noSettings):
    self.transport = RecordingTransport(answers)
    return voice.Voice(self.transport, settings)

  def settingsHolding(self, content):
    path = os.path.join(self.folder, "voice.json")
    with open(path, "w", encoding="utf-8") as handle:
      json.dump(content, handle)
    return path

  def testALineIsAskedOfElevenLabsInTheMoodsDelivery(self):
    sound = toneSamples(0.25)
    self.assertEqual(self.voiceAnswering((200, sound)).synthesize("Nothing caught fire.", "dry"), sound)
    request = self.transport.requests[0]
    address = urlsplit(request.url)
    self.assertEqual((request.method, address.netloc, address.path),
      ("POST", "api.elevenlabs.io", "/v1/text-to-speech/c0CDVzpqBeiaBfSaFx5S"))
    self.assertEqual(parse_qs(address.query), {"output_format": ["pcm_24000"]})
    self.assertEqual(request.headers["xi-api-key"], apiKey)
    self.assertEqual(json.loads(request.body), {"text": "[deadpan] Nothing caught fire.", "model_id": "eleven_v3"})
    self.readSecret.assert_called_once_with("services/elevenlabs/api")

  def testANeutralLineCarriesNoDeliveryTag(self):
    self.voiceAnswering((200, toneSamples(0.1))).synthesize("Fine.", "neutral")
    self.assertEqual(spokenTexts(self.transport), ["Fine."])

  def testTheSameLineIsMadeAgainEachTimeItIsAskedFor(self):
    speaker = self.voiceAnswering((200, toneSamples(0.1)), (200, toneSamples(0.2)))
    self.assertEqual(speaker.synthesize("Done.", "pleased"), toneSamples(0.1))
    self.assertEqual(speaker.synthesize("Done.", "pleased"), toneSamples(0.2))
    self.assertEqual(spokenTexts(self.transport), ["[warmly] Done.", "[warmly] Done."])

  def testARefusalNamesElevenLabsReason(self):
    speaker = self.voiceAnswering((401, {"detail": {"status": "invalid_api_key", "message": "Invalid API key"}}))
    with self.assertRaises(voice.VoiceError) as raised:
      speaker.synthesize("Done.", "pleased")
    self.assertEqual(str(raised.exception), "ElevenLabs answered 401: Invalid API key")

  def testSoundThatIsNotWholeSamplesIsRefused(self):
    speaker = self.voiceAnswering((200, b"\x01\x02\x03"))
    with self.assertRaises(voice.VoiceError) as raised:
      speaker.synthesize("Done.", "pleased")
    self.assertEqual(str(raised.exception), "ElevenLabs returned 3 bytes, which is not 16-bit sound")

  def testALineCarriesThePronunciationDictionariesThisMachineIsTunedFor(self):
    settings = self.settingsHolding({"pronunciationDictionaries": [
      {"name": "personal", "id": "dictionaryOne", "version": "versionOne"},
      {"id": "dictionaryTwo", "version": "versionTwo"}]})
    self.voiceAnswering((200, toneSamples(0.1)), settings=settings).synthesize("Done.", "neutral")
    self.assertEqual(json.loads(self.transport.requests[0].body)["pronunciation_dictionary_locators"],
      [{"pronunciation_dictionary_id": "dictionaryOne", "version_id": "versionOne"},
       {"pronunciation_dictionary_id": "dictionaryTwo", "version_id": "versionTwo"}])

  def testAMachineWithNoVoiceSettingsAsksForNoDictionary(self):
    self.voiceAnswering((200, toneSamples(0.1))).synthesize("Done.", "neutral")
    self.assertNotIn("pronunciation_dictionary_locators", json.loads(self.transport.requests[0].body))

  def testAnEmptyDictionaryListAsksForNoDictionary(self):
    settings = self.settingsHolding({"pronunciationDictionaries": []})
    self.voiceAnswering((200, toneSamples(0.1)), settings=settings).synthesize("Done.", "neutral")
    self.assertNotIn("pronunciation_dictionary_locators", json.loads(self.transport.requests[0].body))

  def testMoreDictionariesThanElevenLabsTakesIsRefused(self):
    named = [{"id": f"dictionary{number}", "version": "v"} for number in range(4)]
    settings = self.settingsHolding({"pronunciationDictionaries": named})
    with self.assertRaises(voice.VoiceError) as raised:
      self.voiceAnswering((200, toneSamples(0.1)), settings=settings).synthesize("Done.", "neutral")
    self.assertEqual(str(raised.exception),
      f"ElevenLabs takes 3 pronunciation dictionaries a line, and {settings} names 4")
    self.assertEqual(self.transport.requests, [])

  def testADictionaryWithoutAVersionIsRefused(self):
    settings = self.settingsHolding({"pronunciationDictionaries": [{"id": "dictionaryOne"}]})
    with self.assertRaises(voice.VoiceError) as raised:
      self.voiceAnswering((200, toneSamples(0.1)), settings=settings).synthesize("Done.", "neutral")
    self.assertEqual(str(raised.exception), f"every entry in {settings} field pronunciationDictionaries needs an id "
      "and a version, and {'id': 'dictionaryOne'} does not")

  def testVoiceSettingsThatAreNotJSONAreRefused(self):
    settings = os.path.join(self.folder, "voice.json")
    with open(settings, "w", encoding="utf-8") as handle:
      handle.write("{not json")
    with self.assertRaises(voice.VoiceError) as raised:
      self.voiceAnswering((200, toneSamples(0.1)), settings=settings).synthesize("Done.", "neutral")
    self.assertTrue(str(raised.exception).startswith(f"{settings} is not readable JSON: "), raised.exception)



class Credits(unittest.TestCase):
  def setUp(self):
    patcher = mock.patch.object(voice, "readSecret", return_value={"apiKey": apiKey})
    patcher.start()
    self.addCleanup(patcher.stop)

  def read(self, *answers):
    self.transport = RecordingTransport(answers)
    return voice.readCredits(self.transport)

  def testTheSubscriptionGivesUseLimitAndReset(self):
    credits = self.read((200, {"character_count": 714150, "character_limit": 731000, "next_character_count_reset_unix": 1798070918,
      "tier": "pro"}))
    self.assertEqual(credits, voice.Credits(714150, 731000,
      datetime.datetime(2026, 12, 24, 0, 8, 38, tzinfo=datetime.timezone.utc)))
    self.assertAlmostEqual(credits.percent(), 97.695, places=3)
    request = self.transport.requests[0]
    self.assertEqual((request.method, urlsplit(request.url).path, request.headers["xi-api-key"]),
      ("GET", "/v1/user/subscription", apiKey))

  def testAnAnswerMissingAFieldIsRefused(self):
    with self.assertRaisesRegex(voice.VoiceError, "no next_character_count_reset_unix"):
      self.read((200, {"character_count": 1, "character_limit": 731000}))

  def testACountThatIsNotACountIsRefused(self):
    with self.assertRaisesRegex(voice.VoiceError, "character_count is '12', not a count"):
      self.read((200, {"character_count": "12", "character_limit": 731000, "next_character_count_reset_unix": 1}))

  def testAZeroLimitIsRefused(self):
    with self.assertRaisesRegex(voice.VoiceError, "credit limit of 0"):
      self.read((200, {"character_count": 0, "character_limit": 0, "next_character_count_reset_unix": 1}))

  def testARefusalIsReported(self):
    with self.assertRaisesRegex(voice.VoiceError, "ElevenLabs answered 401: Invalid API key"):
      self.read((401, {"detail": {"status": "invalid_api_key", "message": "Invalid API key"}}))


if __name__ == "__main__":
  unittest.main()
