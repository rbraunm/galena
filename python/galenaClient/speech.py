"""Speaks through Galena: a new line made by the voice and said once, or a phrase from the bank said again."""
import os
import tempfile

from galenaClient import body
from galenaClient.voice import writeRecording

longestLine = 800


def requireMood(mood, pipe):
  """Raises unless the body knows the mood. Asking the body first means a mistake costs nothing at ElevenLabs."""
  moods = body.vocabulary(pipe)["moods"]
  if mood not in moods:
    raise ValueError(f'unknown mood "{mood}"; known: {", ".join(moods)}')


def say(text, mood, voice, pipe=body.pipeName):
  """Makes a line with ElevenLabs, queues it on the body, and keeps nothing: the body holds the sound once it has
  answered, so the file is removed."""
  line = " ".join(text.split())
  if not line:
    raise ValueError("there is nothing to say")
  if len(line) > longestLine:
    raise ValueError(f"a line is at most {longestLine} characters; this one has {len(line)}")
  requireMood(mood, pipe)
  sound = voice.synthesize(line, mood)
  handle, path = tempfile.mkstemp(prefix="galenaLine", suffix=".wav")
  os.close(handle)
  try:
    writeRecording(path, sound)
    milliseconds = int(body.sendCommand(f"say {mood} {path}", pipe))
  finally:
    os.remove(path)
  return {"seconds": milliseconds / 1000}


def sayPhrase(name, bank, pipe=body.pipeName):
  """Queues a saved phrase on the body in the mood it was saved with."""
  phrase = bank.phrase(name)
  milliseconds = int(body.sendCommand(f"say {phrase['mood']} {bank.recordingPath(name)}", pipe))
  return {"seconds": milliseconds / 1000, "text": phrase["text"], "mood": phrase["mood"]}


def greetingName(hour):
  """The saved phrase that greets at an hour of the day."""
  if hour < 12:
    return "goodMorning"
  return "goodAfternoon" if hour < 18 else "goodEvening"


def greet(bank, hour, pipe=body.pipeName):
  return sayPhrase(greetingName(hour), bank, pipe)


def savePhrase(name, text, mood, bank, voice, pipe=body.pipeName):
  requireMood(mood, pipe)
  return bank.save(name, text, mood, voice)
