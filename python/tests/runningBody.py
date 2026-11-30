"""Starts the built body, hidden and silent, on a pipe of its own."""
import math
import os
import struct
import subprocess
import time
import uuid
import wave

from galenaClient import body

bodyProgram = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "..", "body", "build", "Release", "galena.exe"))
samplesPerSecond = 24000


def toneSamples(seconds):
  count = round(seconds * samplesPerSecond)
  return b"".join(struct.pack("<h", round(12000 * math.sin(2 * math.pi * 220 * index / samplesPerSecond))) for index in range(count))


def writeTone(path, seconds, channels=1):
  with wave.open(path, "wb") as recording:
    recording.setnchannels(channels)
    recording.setsampwidth(2)
    recording.setframerate(samplesPerSecond)
    recording.writeframes(toneSamples(seconds) * channels)
  return path


def testOptions(placePath, settingsPath=None):
  """A test body keeps no session unless it is given settings; without the option it would read the installed ones."""
  return ["--hidden", "--silent", "--place", placePath, "--settings", settingsPath or placePath + ".noSettings"]


class RunningBody:
  def __init__(self, placePath, settingsPath=None, pipe=None, closeCommand="quit"):
    if not os.path.exists(bodyProgram):
      raise RuntimeError(f"build the body first: {bodyProgram} is missing")
    self.pipe = pipe or f"galenaTest{uuid.uuid4().hex}"
    self.closeCommand = closeCommand
    self.process = subprocess.Popen([bodyProgram, "--pipe", self.pipe, *testOptions(placePath, settingsPath)],
      stderr=subprocess.PIPE, env={**os.environ, "GALENA_TEST_MARKER": "from the body"})
    deadline = time.monotonic() + 10
    while True:
      try:
        self.send("status")
        return
      except body.BodyError:
        if self.process.poll() is not None or time.monotonic() > deadline:
          self.process.kill()
          self.process.stderr.close()
          raise
        time.sleep(0.05)

  def send(self, line):
    return body.sendCommand(line, self.pipe)

  def within(self, seconds, command, wanted):
    """The first answer to command that equals wanted, or the last one seen when the time runs out."""
    deadline = time.monotonic() + seconds
    while True:
      answer = self.send(command)
      if answer == wanted or time.monotonic() > deadline:
        return answer
      time.sleep(0.05)

  def statusWithin(self, seconds, wanted):
    return self.within(seconds, "status", wanted)

  def close(self):
    if self.process.poll() is None:
      self.send(self.closeCommand)
    code = self.process.wait(20)
    self.process.stderr.close()
    return code
