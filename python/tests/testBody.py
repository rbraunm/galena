import ctypes
import os
import struct
import subprocess
import tempfile
import unittest
from ctypes import wintypes

from galenaClient import body
from runningBody import RunningBody, bodyProgram, testOptions, writeTone

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD,
  wintypes.HANDLE]
kernel32.CreateFileW.restype = wintypes.HANDLE
kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
advapi32 = ctypes.WinDLL("advapi32", use_last_error=True)
advapi32.GetSecurityInfo.argtypes = [wintypes.HANDLE, ctypes.c_int, wintypes.DWORD, ctypes.c_void_p, ctypes.c_void_p,
  ctypes.POINTER(ctypes.c_void_p), ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
advapi32.GetSecurityInfo.restype = wintypes.DWORD
advapi32.GetAclInformation.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, ctypes.c_int]
advapi32.GetAce.argtypes = [ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p)]
advapi32.ConvertSidToStringSidW.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.LPWSTR)]
ctypes.windll.kernel32.LocalFree.argtypes = [ctypes.c_void_p]


class AclSize(ctypes.Structure):
  _fields_ = [("AceCount", wintypes.DWORD), ("AclBytesInUse", wintypes.DWORD), ("AclBytesFree", wintypes.DWORD)]


def pipeAccess(pipe):
  """Who the pipe lets in, as (ACE type, access mask, SID) for every entry of its DACL."""
  handle = kernel32.CreateFileW(rf"\\.\pipe\{pipe}", 0x80000000 | 0x40000000, 0, None, 3, 0, None)
  if handle == wintypes.HANDLE(-1).value:
    raise ctypes.WinError(ctypes.get_last_error())
  descriptor = ctypes.c_void_p()
  try:
    dacl = ctypes.c_void_p()
    failed = advapi32.GetSecurityInfo(handle, 6, 4, None, None, ctypes.byref(dacl), None, ctypes.byref(descriptor))
    if failed:
      raise ctypes.WinError(failed)
    size = AclSize()
    if not advapi32.GetAclInformation(dacl, ctypes.byref(size), ctypes.sizeof(size), 2):
      raise ctypes.WinError(ctypes.get_last_error())
    entries = []
    for index in range(size.AceCount):
      ace = ctypes.c_void_p()
      if not advapi32.GetAce(dacl, index, ctypes.byref(ace)):
        raise ctypes.WinError(ctypes.get_last_error())
      kind = ctypes.c_ubyte.from_address(ace.value).value
      mask = wintypes.DWORD.from_address(ace.value + 4).value
      named = wintypes.LPWSTR()
      if not advapi32.ConvertSidToStringSidW(ace.value + 8, ctypes.byref(named)):
        raise ctypes.WinError(ctypes.get_last_error())
      entries.append((kind, mask, named.value))
      ctypes.windll.kernel32.LocalFree(named)
    return entries
  finally:
    ctypes.windll.kernel32.LocalFree(descriptor)
    kernel32.CloseHandle(handle)


def currentUserSID():
  listed = subprocess.run(["whoami", "/user", "/fo", "csv", "/nh"], capture_output=True, text=True, check=True).stdout
  return listed.strip().split(",")[1].strip('"')


moods = ["neutral", "pleased", "amused", "dry", "curious", "worried", "sorry", "excited", "sleepy"]
gestures = ["nod", "tilt", "hop", "tap", "shake"]


class BodyCommands(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    self.placePath = os.path.join(self.folder.name, "place.txt")
    self.body = RunningBody(self.placePath)
    self.addCleanup(self.body.close)

  def tone(self, name, seconds, channels=1):
    return writeTone(os.path.join(self.folder.name, name), seconds, channels)

  def refusal(self, line):
    with self.assertRaises(body.BodyError) as raised:
      self.body.send(line)
    return str(raised.exception)

  def testStartsNeutralAndQuiet(self):
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testVocabularyNamesEveryMoodAndGesture(self):
    self.assertEqual(body.vocabulary(self.body.pipe), {"moods": moods, "gestures": gestures})

  def testMoodSetsTheRestingMood(self):
    self.assertEqual(self.body.send("mood dry"), "")
    self.assertEqual(self.body.send("status"), "mood=dry speaking=0 queued=0")

  def testUnknownMoodIsRefusedWithTheKnownOnes(self):
    self.assertEqual(self.refusal("mood grumpy"), 'unknown mood "grumpy"; known: ' + ",".join(moods))
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testEveryGestureIsAccepted(self):
    for gesture in gestures:
      self.assertEqual(self.body.send(f"gesture {gesture}"), "")

  def testUnknownGestureIsRefusedWithTheKnownOnes(self):
    self.assertEqual(self.refusal("gesture moonwalk"), 'unknown gesture "moonwalk"; known: ' + ",".join(gestures))

  def testUnknownCommandIsRefused(self):
    self.assertEqual(self.refusal("dance now"), 'unknown command "dance now"')

  def testSayPlaysTheRecordingThenFallsQuiet(self):
    self.assertEqual(self.body.send("say dry " + self.tone("line.wav", 0.6)), "600")
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=1 queued=0")
    self.assertEqual(self.body.statusWithin(3, "mood=neutral speaking=0 queued=0"), "mood=neutral speaking=0 queued=0")

  def testASecondLineWaitsItsTurn(self):
    self.body.send("say neutral " + self.tone("first.wav", 0.6))
    self.assertEqual(self.body.send("say pleased " + self.tone("second line.wav", 0.4)), "400")
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=1 queued=1")
    self.assertEqual(self.body.statusWithin(3, "mood=neutral speaking=1 queued=0"), "mood=neutral speaking=1 queued=0")
    self.assertEqual(self.body.statusWithin(3, "mood=neutral speaking=0 queued=0"), "mood=neutral speaking=0 queued=0")

  def testStopCutsTheLineAndDropsTheQueue(self):
    self.body.send("say neutral " + self.tone("first.wav", 2.0))
    self.body.send("say neutral " + self.tone("second.wav", 2.0))
    self.assertEqual(self.body.send("stop"), "")
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testStereoRecordingIsRefused(self):
    self.assertEqual(self.refusal("say neutral " + self.tone("stereo.wav", 0.2, channels=2)),
      "the recording must be 16-bit mono PCM; it is encoding 1, 2 channels, 16 bits")
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testMissingRecordingIsRefused(self):
    self.assertEqual(self.refusal("say neutral " + os.path.join(self.folder.name, "absent.wav")), "the recording file cannot be opened")

  def testSayWithoutARecordingIsRefused(self):
    self.assertEqual(self.refusal("say neutral"), "say takes a mood and a recording's path")

  def testSayInAnUnknownMoodPlaysNothing(self):
    self.assertEqual(self.refusal("say grumpy " + self.tone("line.wav", 0.6)), 'unknown mood "grumpy"; known: ' + ",".join(moods))
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testMoveIsKeptForTheNextBody(self):
    self.assertEqual(self.body.send("move 120 80"), "")
    self.assertEqual(self.body.send("where"), "120 80")
    with open(self.placePath, encoding="utf-8") as place:
      self.assertEqual(place.read().split(), ["120", "80"])
    self.assertEqual(self.body.close(), 0)
    successor = RunningBody(self.placePath)
    self.addCleanup(successor.close)
    self.assertEqual(successor.send("where"), "120 80")

  def testAPlaceOffEveryScreenGivesWayToTheStartingCorner(self):
    startingCorner = self.body.send("where")
    self.assertEqual(self.body.close(), 0)
    with open(self.placePath, "w", encoding="utf-8") as place:
      place.write("-90000 -90000")
    successor = RunningBody(self.placePath)
    self.addCleanup(successor.close)
    self.assertEqual(successor.send("where"), startingCorner)

  def testAPlaceFileThatIsNotTwoNumbersStopsTheBody(self):
    self.assertEqual(self.body.close(), 0)
    with open(self.placePath, "w", encoding="utf-8") as place:
      place.write("over there")
    refused = subprocess.run([bodyProgram, "--pipe", self.body.pipe, *testOptions(self.placePath)],
      capture_output=True, timeout=20)
    self.assertEqual(refused.returncode, 1)
    self.assertEqual(refused.stderr.decode().strip(), "galena: the place file does not hold two whole numbers")

  def testAHiddenBodyGivenAnUnknownOptionStopsWithTheReasonOnItsErrorOutput(self):
    refused = subprocess.run([bodyProgram, "--hidden", "--colour", "green"], capture_output=True, timeout=20)
    self.assertEqual((refused.returncode, refused.stderr.decode().strip()), (1, "galena: unknown option: --colour"))

  def testMoveWithoutTwoWholeNumbersIsRefused(self):
    for words in ("move 12", "move 12 x", "move 1 2 3", "move"):
      self.assertEqual(self.refusal(words), "move takes two whole numbers, the left and top of the body on the desktop")
    self.assertFalse(os.path.exists(self.placePath))

  def testASecondBodyOnTheSamePipeExits(self):
    second = subprocess.run([bodyProgram, "--pipe", self.body.pipe, *testOptions(self.placePath)],
      capture_output=True, timeout=20)
    self.assertEqual(second.returncode, 1)
    self.assertEqual(second.stderr.decode().strip(), "galena: another Galena body already answers on this pipe")
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testOnlyThePersonTheBodyRunsAsMayUseItsPipe(self):
    allowed, everyAccess = 0, 0x1F01FF
    self.assertEqual(pipeAccess(self.body.pipe), [(allowed, everyAccess, currentUserSID())])
    self.assertEqual(self.body.send("status"), "mood=neutral speaking=0 queued=0")

  def testQuitEndsTheBodyCleanly(self):
    self.assertEqual(self.body.close(), 0)
    self.assertEqual(self.refusal("status"), f"Galena's body is not running (no pipe named {self.body.pipe})")


class StillRender(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)

  def testRenderWritesAPNGOfTheCanvasAtTheDefaultScale(self):
    path = os.path.join(self.folder.name, "pleased.png")
    done = subprocess.run([bodyProgram, "--render", path, "--mood", "pleased"], capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stderr), (0, b""))
    with open(path, "rb") as picture:
      header = picture.read(24)
    self.assertEqual(header[:8], b"\x89PNG\r\n\x1a\n")
    self.assertEqual(struct.unpack(">II", header[16:24]), (282, 298))

  def testRenderInAnUnknownMoodWritesNothing(self):
    path = os.path.join(self.folder.name, "grumpy.png")
    done = subprocess.run([bodyProgram, "--render", path, "--mood", "grumpy"], capture_output=True, timeout=20)
    self.assertEqual(done.returncode, 1)
    self.assertEqual(done.stderr.decode().strip(), 'galena: unknown mood "grumpy"; known: ' + ",".join(moods))
    self.assertFalse(os.path.exists(path))


if __name__ == "__main__":
  unittest.main()
