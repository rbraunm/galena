"""The lines Galena says by itself, when there is no Claude session to say them. They are recorded once, into the
folder the body plays them from, so the body needs neither Python nor ElevenLabs at the moment it speaks."""
import os

from galenaClient.voice import writeRecording

recordedLines = {
  "login.wav": ("worried", "I can't reach Claude. I think you need to sign in again. Right-click me to do it."),
  "gaveUp.wav": ("worried", "Claude keeps stopping, so I've stopped trying to start it. Have a look at my log."),
}


def linesFolder():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "lines")


def recordLines(voice, folder):
  """Records every line the folder lacks, and returns which ones. A line is recorded again once its file is deleted."""
  os.makedirs(folder, exist_ok=True)
  made = []
  for name, (mood, text) in recordedLines.items():
    path = os.path.join(folder, name)
    if not os.path.exists(path):
      writeRecording(path, voice.synthesize(text, mood))
      made.append(name)
  return made
