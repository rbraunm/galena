"""Galena's voice: a line of text becomes sound through ElevenLabs. Nothing is kept here; what is worth keeping is saved
on purpose, in the phrase bank."""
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


def failureDetail(response):
  try:
    return response.json()["detail"]["message"]
  except (ValueError, KeyError, TypeError):
    return response.text[:200]


def writeRecording(path, sound):
  with wave.open(path, "wb") as recording:
    recording.setnchannels(1)
    recording.setsampwidth(2)
    recording.setframerate(samplesPerSecond)
    recording.writeframes(sound)


class Voice:
  def __init__(self, transport=None):
    self.transport = transport

  def synthesize(self, text, mood):
    """The sound of a line in a mood's delivery, made by ElevenLabs each time it is asked for."""
    tag = deliveryTags.get(mood)
    spoken = f"{tag} {text}" if tag else text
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
