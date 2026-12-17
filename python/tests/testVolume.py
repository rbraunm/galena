import array
import math
import os
import subprocess
import tempfile
import unittest
import wave

from galenaClient import body
from runningBody import RunningBody, bodyProgram, samplesPerSecond, testOptions, writeTone

outOfRange = ["201", "-1", "1.5", "loud", "1000"]


def writeSamples(path, samples):
  with wave.open(path, "wb") as recording:
    recording.setnchannels(1)
    recording.setsampwidth(2)
    recording.setframerate(samplesPerSecond)
    recording.writeframes(array.array("h", samples).tobytes())
  return path


def readSamples(path):
  with wave.open(path, "rb") as recording:
    return recording.getframerate(), array.array("h", recording.readframes(recording.getnframes()))


def tone(amplitude, seconds):
  return [round(amplitude * math.sin(2 * math.pi * 220 * index / samplesPerSecond)) for index in range(round(seconds * samplesPerSecond))]


def roundedAwayFromZero(value):
  return int(math.copysign(math.floor(abs(value) + 0.5), value))


class Mix(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    self.path = lambda name: os.path.join(self.folder.name, name)

  def mix(self, samples, *volume):
    source = writeSamples(self.path("source.wav"), samples)
    done = subprocess.run([bodyProgram, "--mix", source, "--into", self.path("mixed.wav"), *volume], capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stderr), (0, b""))
    rate, mixed = readSamples(self.path("mixed.wav"))
    self.assertEqual(rate, samplesPerSecond)
    return mixed

  def testOneHundredLeavesTheRecordingBitForBit(self):
    samples = tone(32767, 0.3) + [32767, -32768, 0, 1, -1] + tone(700, 0.2)
    self.assertEqual(list(self.mix(samples, "--volume", "100")), samples)

  def testWithoutAVolumeTheMixIsAtOneHundred(self):
    samples = tone(20000, 0.3)
    self.assertEqual(list(self.mix(samples)), samples)

  def testZeroIsSilenceOfTheSameLength(self):
    self.assertEqual(list(self.mix(tone(20000, 0.3), "--volume", "0")), [0] * round(0.3 * samplesPerSecond))

  def testFiftyIsAQuarterOfTheAmplitude(self):
    samples = tone(30000, 0.3)
    self.assertEqual(list(self.mix(samples, "--volume", "50")), [roundedAwayFromZero(sample * 0.25) for sample in samples])

  def testTwoHundredIsFourTimesUntilALimiterHoldsItUnderFullScaleWithoutWrappingAround(self):
    quiet = tone(2000, 0.5)
    loud = tone(16000, 0.5)
    mixed = self.mix(quiet + loud, "--volume", "200")
    untouched = round(0.45 * samplesPerSecond)
    self.assertEqual(list(mixed[:untouched]), [sample * 4 for sample in quiet[:untouched]])
    limited = mixed[len(quiet):]
    self.assertEqual([sample for sample, source in zip(limited, loud) if (sample > 0) != (source > 0) and sample != 0], [])
    self.assertLessEqual(max(abs(sample) for sample in limited), 32767)
    self.assertGreaterEqual(max(abs(sample) for sample in limited), 32700)
    loudness = lambda samples: math.sqrt(sum(sample * sample for sample in samples) / len(samples))
    self.assertGreater(loudness(limited), 1.5 * loudness(loud))

  def testAVolumeOutsideZeroToTwoHundredIsRefused(self):
    source = writeTone(self.path("source.wav"), 0.1)
    for volume in outOfRange:
      refused = subprocess.run([bodyProgram, "--mix", source, "--into", self.path("mixed.wav"), "--volume", volume],
        capture_output=True, timeout=20)
      self.assertEqual((refused.returncode, refused.stderr.decode().strip()),
        (1, f'galena: --volume takes a whole number from 0 to 200, not "{volume}"'))
    self.assertFalse(os.path.exists(self.path("mixed.wav")))


class KeptVolume(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    self.placePath = os.path.join(self.folder.name, "place.txt")
    self.settingsPath = os.path.join(self.folder.name, "settings.txt")

  def startBody(self):
    running = RunningBody(self.placePath, self.settingsPath)
    self.addCleanup(running.close)
    return running

  def writeSettings(self, text):
    with open(self.settingsPath, "w", encoding="utf-8", newline="") as settingsFile:
      settingsFile.write(text)

  def readSettings(self):
    with open(self.settingsPath, encoding="utf-8", newline="") as settingsFile:
      return settingsFile.read()

  def refusedStart(self):
    refused = subprocess.run([bodyProgram, "--pipe", "galenaTestRefused", *testOptions(self.placePath, self.settingsPath)],
      capture_output=True, timeout=20)
    return refused.returncode, refused.stderr.decode().strip()

  def testWithNoSettingsTheVolumeIsOneHundred(self):
    self.assertEqual(self.startBody().send("volume"), "100")
    self.assertFalse(os.path.exists(self.settingsPath))

  def testATurnedVolumeIsKeptInTheSettingsForTheNextBodyWithoutMakingASession(self):
    running = self.startBody()
    self.assertEqual(running.send("volume 140"), "")
    self.assertEqual(running.send("volume"), "140")
    self.assertEqual(self.readSettings(), "volume=140\r\n")
    self.assertEqual(running.send("link"), "down")
    self.assertEqual(running.close(), 0)
    self.assertEqual(self.startBody().send("volume"), "140")

  def testTheVolumeLineIsReplacedInPlace(self):
    self.writeSettings("volume=30\n")
    running = self.startBody()
    self.assertEqual(running.send("volume"), "30")
    self.assertEqual(running.send("volume 0"), "")
    self.assertEqual(self.readSettings(), "volume=0\n")

  def testTurningTheVolumeWhileALineIsPlayingKeepsItPlaying(self):
    running = self.startBody()
    running.send("say neutral " + writeTone(os.path.join(self.folder.name, "line.wav"), 2.0))
    self.assertEqual(running.send("volume 200"), "")
    self.assertEqual(running.send("status"), "mood=neutral speaking=1 queued=0")

  def testAVolumeOutsideTheRangeIsRefusedAndNothingIsKept(self):
    running = self.startBody()
    for volume in outOfRange + [" 50"]:
      with self.assertRaises(body.BodyError) as raised:
        running.send(f"volume {volume}")
      self.assertEqual(str(raised.exception), f'volume takes a whole number from 0 to 200, not "{volume}"')
    self.assertEqual(running.send("volume"), "100")
    self.assertFalse(os.path.exists(self.settingsPath))

  def testASettingsVolumeOutsideTheRangeStopsTheBody(self):
    for volume in outOfRange + [""]:
      self.writeSettings(f"volume={volume}\n")
      self.assertEqual(self.refusedStart(), (1, f'galena: the setting volume takes a whole number from 0 to 200, not "{volume}"'))

  def testSettingsNamingTheVolumeTwiceStopTheBody(self):
    self.writeSettings("volume=40\nvolume=60\n")
    self.assertEqual(self.refusedStart(), (1, "galena: the settings name the volume twice"))


class RenderedKnob(unittest.TestCase):
  def testRenderRefusesAVolumeOutsideTheRange(self):
    with tempfile.TemporaryDirectory() as folder:
      path = os.path.join(folder, "knob.png")
      done = subprocess.run([bodyProgram, "--render", path, "--volume", "250"], capture_output=True, timeout=20)
      self.assertEqual((done.returncode, done.stderr.decode().strip()), (1, 'galena: --volume takes a whole number from 0 to 200, not "250"'))
      self.assertFalse(os.path.exists(path))

  def testTheKnobTurnsWithTheVolume(self):
    with tempfile.TemporaryDirectory() as folder:
      pictures = []
      for volume in ("0", "100", "200"):
        path = os.path.join(folder, f"knob{volume}.png")
        done = subprocess.run([bodyProgram, "--render", path, "--volume", volume], capture_output=True, timeout=20)
        self.assertEqual((done.returncode, done.stderr), (0, b""))
        with open(path, "rb") as picture:
          pictures.append(picture.read())
      self.assertEqual(len(set(pictures)), 3)


if __name__ == "__main__":
  unittest.main()
