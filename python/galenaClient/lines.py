"""The lines Galena says without making them at the moment: when there is no Claude session to say them, and about
usage, including when ElevenLabs has no credits left to make a line. They are recorded once, ahead of need, into the
folder the body plays them from, so the body needs neither Python nor ElevenLabs credits at the moment it speaks."""
import os

from galenaClient.voice import writeRecording

recordedLines = {
  "login.wav": ("worried", "I can't reach Claude. I think you need to sign in again. Right-click me to do it."),
  "gaveUp.wav": ("worried", "Claude keeps stopping, so I've stopped trying to start it. Have a look at my log."),
  "voiceLow.wav": ("worried", "My voice credits are running low. I'll keep it short until they come back."),
  "voiceOut.wav": ("sorry", "I'm out of voice credits, so I'll go quiet. Everything I'd say is still in writing."),
  "voiceBack.wav": ("pleased", "My voice credits just came back. I can talk again."),
  "claudeLow.wav": ("worried", "Heads up. Claude's weekly usage is nearly gone."),
  "claudeOut.wav": ("worried", "Claude's out of usage for the week. It comes back when the week resets."),
  "claudeBack.wav": ("pleased", "Claude's week just reset. Plenty of room again."),
  "fableLow.wav": ("worried", "Fable's weekly usage is running low."),
  "fableBack.wav": ("pleased", "Fable just reset for the week."),
  "codexLow.wav": ("worried", "Codex is running low on usage."),
  "codexOut.wav": ("worried", "Codex is out of usage until its window resets."),
  "codexBack.wav": ("pleased", "Codex's usage just reset."),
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
