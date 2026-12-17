import json
import os
import tempfile
import unittest
import wave
from unittest import mock

from galenaClient import phrases, voice
from runningBody import toneSamples
from testVoice import RecordingTransport, spokenTexts


class PhraseBankTests(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    patcher = mock.patch.object(voice, "readSecret", return_value={"apiKey": "elevenlabs-test-key"})
    patcher.start()
    self.addCleanup(patcher.stop)
    self.bankFolder = os.path.join(self.folder.name, "phrases")
    self.bank = phrases.PhraseBank(self.bankFolder)

  def save(self, name, text, mood, *answers):
    self.transport = RecordingTransport(answers)
    return self.bank.save(name, text, mood, voice.Voice(self.transport, "galenaTestNoVoiceSettings"))

  def sound(self, name):
    with wave.open(self.bank.recordingPath(name), "rb") as recording:
      self.assertEqual((recording.getnchannels(), recording.getsampwidth(), recording.getframerate()), (1, 2, 24000))
      return recording.readframes(recording.getnframes())

  def refusal(self, name, text):
    with self.assertRaises(phrases.PhraseError) as raised:
      self.save(name, text, "neutral")
    self.assertEqual(self.transport.requests, [])
    self.assertFalse(os.path.exists(self.bankFolder))
    return str(raised.exception)

  def testASavedPhraseKeepsItsSoundWordsAndMood(self):
    self.assertEqual(self.save("onIt", "  On\n it. ", "pleased", (200, toneSamples(0.2))), {"text": "On it.", "mood": "pleased"})
    self.assertEqual(spokenTexts(self.transport), ["[warmly] On it."])
    self.assertEqual(self.sound("onIt"), toneSamples(0.2))
    self.assertEqual(self.bank.phrases(), {"onIt": {"text": "On it.", "mood": "pleased"}})
    self.assertEqual(sorted(os.listdir(self.bankFolder)), ["onIt.wav", "phrases.json"])
    with open(os.path.join(self.bankFolder, "phrases.json"), encoding="utf-8") as index:
      self.assertEqual(json.load(index), {"onIt": {"text": "On it.", "mood": "pleased"}})

  def testPhrasesAreListedByName(self):
    self.save("yep", "Yep.", "neutral", (200, toneSamples(0.1)))
    self.save("done", "Done.", "pleased", (200, toneSamples(0.1)))
    self.assertEqual(list(self.bank.phrases()), ["done", "yep"])

  def testSavingUnderAUsedNameMakesThePhraseAgain(self):
    self.save("done", "Done.", "pleased", (200, toneSamples(0.1)))
    self.assertEqual(self.save("done", "All done.", "amused", (200, toneSamples(0.3))), {"text": "All done.", "mood": "amused"})
    self.assertEqual(self.sound("done"), toneSamples(0.3))
    self.assertEqual(self.bank.phrases(), {"done": {"text": "All done.", "mood": "amused"}})

  def testNamesThatAreNotSmallLetterWordsAreRefused(self):
    for name in ("On It", "OnIt", "9lives", "on-it", "", "a" * 41):
      self.assertEqual(self.refusal(name, "On it."),
        f'a phrase\'s name is letters and digits starting with a small letter, at most 40: not "{name}"')

  def testAPhraseOverSixtyCharactersIsRefused(self):
    self.assertEqual(self.refusal("long", "a" * 61),
      "a saved phrase is at most 60 characters; this one has 61. Longer lines are said once, not kept")

  def testAPhraseWithNoWordsIsRefused(self):
    self.assertEqual(self.refusal("empty", " \n "), "there are no words to save")

  def testAnUnknownPhraseNamesTheSavedOnes(self):
    with self.assertRaises(phrases.PhraseError) as raised:
      self.bank.phrase("onIt")
    self.assertEqual(str(raised.exception), 'no phrase is saved as "onIt"; saved: none')
    self.save("yep", "Yep.", "neutral", (200, toneSamples(0.1)))
    self.save("done", "Done.", "pleased", (200, toneSamples(0.1)))
    with self.assertRaises(phrases.PhraseError) as raised:
      self.bank.phrase("onIt")
    self.assertEqual(str(raised.exception), 'no phrase is saved as "onIt"; saved: done, yep')

  def testAForgottenPhraseLosesItsRecordingAndItsEntry(self):
    self.save("yep", "Yep.", "neutral", (200, toneSamples(0.1)))
    self.save("done", "Done.", "pleased", (200, toneSamples(0.1)))
    self.bank.forget("yep")
    self.assertEqual(self.bank.phrases(), {"done": {"text": "Done.", "mood": "pleased"}})
    self.assertEqual(sorted(os.listdir(self.bankFolder)), ["done.wav", "phrases.json"])
    with self.assertRaises(phrases.PhraseError) as raised:
      self.bank.forget("yep")
    self.assertEqual(str(raised.exception), 'no phrase is saved as "yep"; saved: done')

  def testAFailedRemakeLeavesThePhraseAsItWas(self):
    self.save("done", "Done.", "pleased", (200, toneSamples(0.1)))
    with self.assertRaises(voice.VoiceError):
      self.save("done", "All done.", "amused", (500, {"detail": {"message": "busy"}}))
    self.assertEqual(self.sound("done"), toneSamples(0.1))
    self.assertEqual(self.bank.phrases(), {"done": {"text": "Done.", "mood": "pleased"}})


if __name__ == "__main__":
  unittest.main()
