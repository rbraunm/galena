"""Galena's voice: a line of text becomes a WAV file through ElevenLabs, and every line made is kept."""
import hashlib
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


def speechFolder():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "speech")


def failureDetail(response):
  try:
    return response.json()["detail"]["message"]
  except (ValueError, KeyError, TypeError):
    return response.text[:200]


class Voice:
  """Makes recordings in a folder; a line already made with the same delivery is read from there, not made again."""

  def __init__(self, folder, transport=None):
    self.folder = folder
    self.transport = transport

  def record(self, text, mood):
    """The WAV file of a line in a mood's delivery, and whether ElevenLabs had to make it."""
    tag = deliveryTags.get(mood)
    spoken = f"{tag} {text}" if tag else text
    identity = "\n".join((voiceID, modelID, str(samplesPerSecond), spoken))
    path = os.path.join(self.folder, hashlib.sha256(identity.encode("utf-8")).hexdigest() + ".wav")
    if os.path.exists(path):
      return path, False
    sound = self.synthesize(spoken)
    os.makedirs(self.folder, exist_ok=True)
    partial = path + ".partial"
    with wave.open(partial, "wb") as recording:
      recording.setnchannels(1)
      recording.setsampwidth(2)
      recording.setframerate(samplesPerSecond)
      recording.writeframes(sound)
    os.replace(partial, path)
    return path, True

  def synthesize(self, spoken):
    session = requests.Session()
    if self.transport is not None:
      session.mount(apiURL, self.transport)
    try:
      response = session.post(f"{apiURL}/v1/text-to-speech/{voiceID}", params={"output_format": f"pcm_{samplesPerSecond}"},
        headers={"xi-api-key": readSecret(secretPath)["apiKey"]}, json={"text": spoken, "model_id": modelID},
        timeout=requestTimeoutSeconds)
    except requests.RequestException as error:
      raise VoiceError(f"ElevenLabs could not be reached: {error}") from error
    if response.status_code != 200:
      raise VoiceError(f"ElevenLabs answered {response.status_code}: {failureDetail(response)}")
    if not response.content or len(response.content) % 2:
      raise VoiceError(f"ElevenLabs returned {len(response.content)} bytes, which is not 16-bit sound")
    return response.content
