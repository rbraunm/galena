"""The phrase bank: short lines and sounds saved on purpose, each with the words and mood it was made from, to be said
again without ElevenLabs. Anything longer or one-off is made fresh and not kept."""
import json
import os
import re

from galenaClient.voice import writeRecording

longestPhrase = 60
namePattern = re.compile(r"[a-z][A-Za-z0-9]{0,39}")
indexName = "phrases.json"


class PhraseError(Exception):
  pass


def phrasesFolder():
  return os.path.join(os.environ["LOCALAPPDATA"], "galena", "phrases")


class PhraseBank:
  def __init__(self, folder):
    self.folder = folder

  def phrases(self):
    """Every saved phrase by name, with its words and mood."""
    try:
      with open(os.path.join(self.folder, indexName), encoding="utf-8") as index:
        return json.load(index)
    except FileNotFoundError:
      return {}

  def writeIndex(self, phrases):
    os.makedirs(self.folder, exist_ok=True)
    partial = os.path.join(self.folder, indexName + ".partial")
    with open(partial, "w", encoding="utf-8") as index:
      json.dump(dict(sorted(phrases.items())), index, indent=2)
    os.replace(partial, os.path.join(self.folder, indexName))

  def recordingPath(self, name):
    return os.path.join(self.folder, name + ".wav")

  def phrase(self, name):
    phrases = self.phrases()
    if name not in phrases:
      raise PhraseError(f'no phrase is saved as "{name}"; saved: {", ".join(phrases) or "none"}')
    return phrases[name]

  def save(self, name, text, mood, voice):
    """Makes the phrase with ElevenLabs and keeps it under the name, replacing one already there."""
    if not namePattern.fullmatch(name):
      raise PhraseError(f'a phrase\'s name is letters and digits starting with a small letter, at most 40: not "{name}"')
    words = " ".join(text.split())
    if not words:
      raise PhraseError("there are no words to save")
    if len(words) > longestPhrase:
      raise PhraseError(f"a saved phrase is at most {longestPhrase} characters; this one has {len(words)}. "
        "Longer lines are said once, not kept")
    sound = voice.synthesize(words, mood)
    os.makedirs(self.folder, exist_ok=True)
    partial = self.recordingPath(name) + ".partial"
    writeRecording(partial, sound)
    os.replace(partial, self.recordingPath(name))
    phrases = self.phrases()
    phrases[name] = {"text": words, "mood": mood}
    self.writeIndex(phrases)
    return phrases[name]

  def forget(self, name):
    phrases = self.phrases()
    if name not in phrases:
      raise PhraseError(f'no phrase is saved as "{name}"; saved: {", ".join(phrases) or "none"}')
    del phrases[name]
    self.writeIndex(phrases)
    os.remove(self.recordingPath(name))
