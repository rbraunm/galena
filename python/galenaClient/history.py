"""Lines already made, as ElevenLabs keeps them: a line said once can be written to a file afterwards without making it
again."""
import datetime
import os
import shutil
import subprocess
import tempfile

import requests

from facetClient.secretStore import readSecret
from galenaClient.voice import VoiceError, apiURL, failureDetail, samplesPerSecond, secretPath, writeRecording

mostLines = 100
madeFormat = f"pcm_{samplesPerSecond}"


def askElevenLabs(path, transport, parameters=None):
  session = requests.Session()
  if transport is not None:
    session.mount(apiURL, transport)
  try:
    response = session.get(f"{apiURL}{path}", params=parameters, headers={"xi-api-key": readSecret(secretPath)["apiKey"]},
      timeout=60)
  except requests.RequestException as error:
    raise VoiceError(f"ElevenLabs could not be reached: {error}") from error
  if response.status_code != 200:
    raise VoiceError(f"ElevenLabs answered {response.status_code}: {failureDetail(response)}")
  return response


def lineText(item):
  # A line made with eleven_v3 keeps its words under dialogue, not text.
  if item.get("dialogue"):
    return " ".join(part["text"] for part in item["dialogue"])
  return item["text"]


def recentLines(count, transport=None):
  """The lines ElevenLabs made most recently, newest first: each one's id, when it was made, and its words as sent,
  delivery tag included."""
  if not 1 <= count <= mostLines:
    raise ValueError(f"count is from 1 to {mostLines}, not {count}")
  answer = askElevenLabs("/v1/history", transport, {"page_size": count}).json()
  return [{
    "lineID": item["history_item_id"],
    "madeAt": datetime.datetime.fromtimestamp(item["date_unix"], datetime.timezone.utc).isoformat(),
    "text": lineText(item),
  } for item in answer["history"]]


def requireNewFile(path):
  if not os.path.isabs(path):
    raise ValueError(f"{path} is not an absolute path")
  if os.path.exists(path):
    raise ValueError(f"{path} already exists")
  if not os.path.isdir(os.path.dirname(path)):
    raise ValueError(f"{os.path.dirname(path)} is not a folder")
  extension = os.path.splitext(path)[1].lower()
  if extension not in (".wav", ".mp3"):
    raise ValueError(f"a line is written as .wav or .mp3, not {extension or 'a file with no extension'}")
  if extension == ".mp3" and shutil.which("ffmpeg") is None:
    raise ValueError("writing .mp3 needs ffmpeg on the PATH, and there is none")
  return extension


def writeLine(lineID, path, transport=None):
  """Writes a line ElevenLabs made earlier to a new .wav or .mp3 file, as it was first made; returns its length."""
  extension = requireNewFile(path)
  item = askElevenLabs(f"/v1/history/{lineID}", transport).json()
  if item.get("output_format") != madeFormat:
    raise VoiceError(f"line {lineID} was made as {item.get('output_format')}, not {madeFormat}")
  sound = askElevenLabs(f"/v1/history/{lineID}/audio", transport).content
  if not sound or len(sound) % 2:
    raise VoiceError(f"ElevenLabs returned {len(sound)} bytes for line {lineID}, which is not 16-bit sound")
  if extension == ".wav":
    writeRecording(path, sound)
  else:
    handle, wavePath = tempfile.mkstemp(prefix="galenaLine", suffix=".wav")
    os.close(handle)
    try:
      writeRecording(wavePath, sound)
      subprocess.run(["ffmpeg", "-v", "error", "-n", "-i", wavePath, "-codec:a", "libmp3lame", "-q:a", "2", path],
        check=True, capture_output=True)
    except subprocess.CalledProcessError as error:
      raise VoiceError(f"ffmpeg could not write {path}: {error.stderr.decode(errors='replace').strip()}") from error
    finally:
      os.remove(wavePath)
  return {"path": path, "seconds": len(sound) / 2 / samplesPerSecond, "text": lineText(item)}
