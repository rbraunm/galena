"""Galena's voice: a line of text becomes sound through ElevenLabs. Nothing is kept here; what is worth keeping is saved
on purpose, in the phrase bank."""
import dataclasses
import datetime
import json
import os
import wave

import requests

from facetClient.secretStore import readSecret

apiURL = "https://api.elevenlabs.io"
secretPath = "services/elevenlabs/api"
voiceID = "c0CDVzpqBeiaBfSaFx5S"
modelID = "eleven_v3"
samplesPerSecond = 24000
requestTimeoutSeconds = 120
settingsName = "voice.json"
dictionaryField = "pronunciationDictionaries"
maximumDictionaries = 3
# A mood missing here is spoken plainly.
deliveryTags = {
  "pleased": "[warmly]",
  "amused": "[amused]",
  "dry": "[deadpan]",
  "curious": "[curious]",
  "worried": "[concerned]",
  "sorry": "[apologetic]",
  "excited": "[excited]",
  "sleepy": "[sleepy]",
}


class VoiceError(Exception):
  pass


def failureDetail(response):
  try:
    return response.json()["detail"]["message"]
  except (ValueError, KeyError, TypeError):
    return response.text[:200]


def settingsPath():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", settingsName)


def dictionaryLocators(path):
  """Which pronunciation dictionaries this machine speaks with. Its own tuning, like the phrase bank, so a clone has
  none and the repo ships none."""
  try:
    with open(path, encoding="utf-8") as settings:
      named = json.load(settings).get(dictionaryField, [])
  except FileNotFoundError:
    return []
  except ValueError as error:
    raise VoiceError(f"{path} is not readable JSON: {error}") from error
  if not isinstance(named, list):
    raise VoiceError(f"{path} field {dictionaryField} holds a list, not {type(named).__name__}")
  if len(named) > maximumDictionaries:
    raise VoiceError(f"ElevenLabs takes {maximumDictionaries} pronunciation dictionaries a line, "
      f"and {path} names {len(named)}")
  locators = []
  for entry in named:
    if not isinstance(entry, dict) or not entry.get("id") or not entry.get("version"):
      raise VoiceError(f"every entry in {path} field {dictionaryField} needs an id and a version, "
        f"and {entry!r} does not")
    locators.append({"pronunciation_dictionary_id": entry["id"], "version_id": entry["version"]})
  return locators


@dataclasses.dataclass(frozen=True)
class Credits:
  used: int
  limit: int
  resetsAt: datetime.datetime

  def percent(self):
    return 100.0 * self.used / self.limit


def creditField(answer, name):
  if not isinstance(answer, dict) or name not in answer:
    raise VoiceError(f"ElevenLabs' subscription answer has no {name}")
  value = answer[name]
  if isinstance(value, bool) or not isinstance(value, int) or value < 0:
    raise VoiceError(f"ElevenLabs' subscription answer's {name} is {value!r}, not a count")
  return value


def readCredits(transport=None):
  """The month's ElevenLabs credits: how many are used, of how many, and when they start over."""
  session = requests.Session()
  if transport is not None:
    session.mount(apiURL, transport)
  try:
    response = session.get(f"{apiURL}/v1/user/subscription", headers={"xi-api-key": readSecret(secretPath)["apiKey"]},
      timeout=requestTimeoutSeconds)
  except requests.RequestException as error:
    raise VoiceError(f"ElevenLabs could not be reached: {error}") from error
  if response.status_code != 200:
    raise VoiceError(f"ElevenLabs answered {response.status_code}: {failureDetail(response)}")
  try:
    answer = response.json()
  except ValueError as error:
    raise VoiceError(f"ElevenLabs' subscription answer is not JSON: {error}") from error
  limit = creditField(answer, "character_limit")
  if limit == 0:
    raise VoiceError("ElevenLabs' subscription answer has a credit limit of 0")
  return Credits(creditField(answer, "character_count"), limit,
    datetime.datetime.fromtimestamp(creditField(answer, "next_character_count_reset_unix"), datetime.timezone.utc))


def writeRecording(path, sound):
  with wave.open(path, "wb") as recording:
    recording.setnchannels(1)
    recording.setsampwidth(2)
    recording.setframerate(samplesPerSecond)
    recording.writeframes(sound)


class Voice:
  def __init__(self, transport=None, settings=None):
    self.transport = transport
    self.settings = settings

  def synthesize(self, text, mood):
    """The sound of a line in a mood's delivery, made by ElevenLabs each time it is asked for."""
    tag = deliveryTags.get(mood)
    spoken = f"{tag} {text}" if tag else text
    session = requests.Session()
    if self.transport is not None:
      session.mount(apiURL, self.transport)
    body = {"text": spoken, "model_id": modelID}
    locators = dictionaryLocators(self.settings or settingsPath())
    if locators:
      body["pronunciation_dictionary_locators"] = locators
    try:
      response = session.post(f"{apiURL}/v1/text-to-speech/{voiceID}", params={"output_format": f"pcm_{samplesPerSecond}"},
        headers={"xi-api-key": readSecret(secretPath)["apiKey"]}, json=body, timeout=requestTimeoutSeconds)
    except requests.RequestException as error:
      raise VoiceError(f"ElevenLabs could not be reached: {error}") from error
    if response.status_code != 200:
      raise VoiceError(f"ElevenLabs answered {response.status_code}: {failureDetail(response)}")
    if not response.content or len(response.content) % 2:
      raise VoiceError(f"ElevenLabs returned {len(response.content)} bytes, which is not 16-bit sound")
    return response.content
