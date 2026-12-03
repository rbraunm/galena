import os
import tempfile
import unittest
from unittest import mock

from galenaClient import body, phrases, speech, voice
from galenaMcp import server
from runningBody import RunningBody, toneSamples
from testVoice import RecordingTransport, spokenTexts

moodsSentence = "Moods: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy."


class SpeakingThroughTheBody(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    for patcher in (mock.patch.object(voice, "readSecret", return_value={"apiKey": "elevenlabs-test-key"}),
        mock.patch.object(tempfile, "tempdir", os.path.join(self.folder.name, "temporary"))):
      patcher.start()
      self.addCleanup(patcher.stop)
    os.makedirs(tempfile.tempdir)
    self.bank = phrases.PhraseBank(os.path.join(self.folder.name, "phrases"))
    self.body = RunningBody(os.path.join(self.folder.name, "place.txt"))
    self.addCleanup(self.body.close)

  def speaker(self, *answers):
    self.transport = RecordingTransport(answers)
    return voice.Voice(self.transport, "galenaTestNoVoiceSettings")

  def say(self, text, mood, *answers):
    return speech.say(text, mood, self.speaker(*answers), self.body.pipe)

  def savePhrase(self, name, text, mood, *answers):
    return speech.savePhrase(name, text, mood, self.bank, self.speaker(*answers), self.body.pipe)

  def testANewLineIsMadePlayedAndNotKept(self):
    self.assertEqual(self.say("  Both drives\npass.  ", "pleased", (200, toneSamples(0.5))), {"seconds": 0.5})
    self.assertEqual(spokenTexts(self.transport), ["[warmly] Both drives pass."])
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=1 queued=0")
    self.assertEqual(os.listdir(tempfile.tempdir), [])

  def testTheSameLineSaidAgainIsMadeAgain(self):
    self.say("Done.", "neutral", (200, toneSamples(0.2)))
    self.assertEqual(self.say("Done.", "neutral", (200, toneSamples(0.3))), {"seconds": 0.3})
    self.assertEqual(spokenTexts(self.transport), ["Done."])

  def testALineMadeForABodyThatHasGoneIsNotLeftBehind(self):
    transport = RecordingTransport([(200, toneSamples(0.2))])
    answer = transport.send

    def answerAfterTheBodyQuits(request, **keywordArguments):
      self.body.close()
      return answer(request, **keywordArguments)

    transport.send = answerAfterTheBodyQuits
    with self.assertRaises(body.BodyNotRunning):
      speech.say("Done.", "neutral", voice.Voice(transport, "galenaTestNoVoiceSettings"), self.body.pipe)
    self.assertEqual(len(transport.requests), 1)
    self.assertEqual(os.listdir(tempfile.tempdir), [])

  def testAnUnknownMoodCostsNothingAtElevenLabs(self):
    with self.assertRaises(ValueError) as raised:
      self.say("Done.", "grumpy")
    self.assertEqual(str(raised.exception),
      'unknown mood "grumpy"; known: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy')
    self.assertEqual(self.transport.requests, [])
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testAnEmptyLineIsRefused(self):
    with self.assertRaises(ValueError) as raised:
      self.say(" \n ", "neutral")
    self.assertEqual(str(raised.exception), "there is nothing to say")
    self.assertEqual(self.transport.requests, [])

  def testALineOverTheLimitIsRefused(self):
    with self.assertRaises(ValueError) as raised:
      self.say("a" * 801, "neutral")
    self.assertEqual(str(raised.exception), "a line is at most 800 characters; this one has 801")
    self.assertEqual(self.transport.requests, [])

  def testASavedPhraseIsSaidInItsMoodWithoutElevenLabs(self):
    self.assertEqual(self.savePhrase("onIt", "On it.", "pleased", (200, toneSamples(0.4))), {"text": "On it.", "mood": "pleased"})
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")
    with mock.patch.object(voice, "readSecret", side_effect=AssertionError("a saved phrase needs no key")):
      self.assertEqual(speech.sayPhrase("onIt", self.bank, self.body.pipe), {"seconds": 0.4, "text": "On it.", "mood": "pleased"})
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=1 queued=0")
    self.assertEqual(len(self.transport.requests), 1)

  def testTheGreetingFollowsTheHourOfTheDay(self):
    self.assertEqual([speech.greetingName(hour) for hour in (0, 11, 12, 17, 18, 23)],
      ["goodMorning", "goodMorning", "goodAfternoon", "goodAfternoon", "goodEvening", "goodEvening"])

  def testGreetSaysTheSavedGreetingForTheHourInItsOwnWords(self):
    self.savePhrase("goodEvening", "Good evening.", "neutral", (200, toneSamples(0.3)))
    self.assertEqual(speech.greet(self.bank, 21, self.body.pipe), {"seconds": 0.3, "text": "Good evening.", "mood": "neutral"})
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=1 queued=0")
    self.assertEqual(len(self.transport.requests), 1)

  def testGreetWithNoGreetingSavedForTheHourIsRefused(self):
    self.savePhrase("goodEvening", "Good evening.", "neutral", (200, toneSamples(0.3)))
    with self.assertRaises(phrases.PhraseError) as raised:
      speech.greet(self.bank, 9, self.body.pipe)
    self.assertEqual(str(raised.exception), 'no phrase is saved as "goodMorning"; saved: goodEvening')
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testAPhraseThatWasNeverSavedIsRefused(self):
    with self.assertRaises(phrases.PhraseError) as raised:
      speech.sayPhrase("onIt", self.bank, self.body.pipe)
    self.assertEqual(str(raised.exception), 'no phrase is saved as "onIt"; saved: none')
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testSavingAPhraseInAnUnknownMoodCostsNothingAndSavesNothing(self):
    with self.assertRaises(ValueError) as raised:
      self.savePhrase("onIt", "On it.", "grumpy")
    self.assertEqual(str(raised.exception),
      'unknown mood "grumpy"; known: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy')
    self.assertEqual(self.transport.requests, [])
    self.assertEqual(self.bank.phrases(), {})

  def testTheToolsNameTheBodysVocabulary(self):
    words = body.vocabulary(self.body.pipe)
    self.assertEqual("Moods: " + ", ".join(words["moods"]) + ".", moodsSentence)
    for tool in (server.say, server.savePhrase, server.setMood):
      self.assertIn(moodsSentence, " ".join(tool.__doc__.split()))
    self.assertIn("Gestures: " + ", ".join(words["gestures"]) + ".", " ".join(server.gesture.__doc__.split()))

  def testEveryDeliveryTagBelongsToAMoodTheBodyKnows(self):
    self.assertEqual(set(voice.deliveryTags) - set(body.vocabulary(self.body.pipe)["moods"]), set())

  def testTheToolsLimitsAreTheOnesTheCodeEnforces(self):
    self.assertIn(f"at most {speech.longestLine} characters", " ".join(server.say.__doc__.split()))
    self.assertIn(f"at most {phrases.longestPhrase} characters", " ".join(server.savePhrase.__doc__.split()))


class SpeakingWithoutABody(unittest.TestCase):
  def testAMissingBodyIsReportedBeforeAnythingIsMade(self):
    transport = RecordingTransport([])
    with self.assertRaises(body.BodyNotRunning) as raised:
      speech.say("Done.", "neutral", voice.Voice(transport, "galenaTestNoVoiceSettings"), "galenaTestNoSuchBody")
    self.assertEqual(str(raised.exception), "Galena's body is not running (no pipe named galenaTestNoSuchBody)")
    self.assertEqual(transport.requests, [])


if __name__ == "__main__":
  unittest.main()
