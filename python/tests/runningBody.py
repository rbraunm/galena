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


class RunningBody:
  def __init__(self, placePath):
    if not os.path.exists(bodyProgram):
      raise RuntimeError(f"build the body first: {bodyProgram} is missing")
    self.pipe = f"galenaTest{uuid.uuid4().hex}"
    self.process = subprocess.Popen([bodyProgram, "--hidden", "--silent", "--pipe", self.pipe, "--place", placePath],
      stderr=subprocess.PIPE)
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

  def statusWithin(self, seconds, wanted):
    """The first status that equals wanted, or the last one seen when the time runs out."""
    deadline = time.monotonic() + seconds
    while True:
      status = self.send("status")
      if status == wanted or time.monotonic() > deadline:
        return status
      time.sleep(0.05)

  def close(self):
    if self.process.poll() is None:
      self.send("quit")
    code = self.process.wait(10)
    self.process.stderr.close()
    return code
