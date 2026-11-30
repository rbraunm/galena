"""Speaks a line through Galena: the voice makes the recording, the body plays and acts it."""
from galenaClient import body

longestLine = 800


def say(text, mood, voice, pipe=body.pipeName):
  """Queues a line on the body; returns its length and whether the recording is new. The body is asked for its moods
  first, so a mistake costs nothing at ElevenLabs."""
  line = " ".join(text.split())
  if not line:
    raise ValueError("there is nothing to say")
  if len(line) > longestLine:
    raise ValueError(f"a line is at most {longestLine} characters; this one has {len(line)}")
  moods = body.vocabulary(pipe)["moods"]
  if mood not in moods:
    raise ValueError(f'unknown mood "{mood}"; known: {", ".join(moods)}')
  path, newRecording = voice.record(line, mood)
  milliseconds = int(body.sendCommand(f"say {mood} {path}", pipe))
  return {"seconds": milliseconds / 1000, "newRecording": newRecording}
