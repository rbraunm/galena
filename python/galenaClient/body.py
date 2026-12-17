"""Talks to Galena's body over its named pipe: one command line out, one reply line back."""
import errno
import time

pipeName = "galena"
busyWaitSeconds = 2.0


class BodyError(Exception):
  pass


class BodyNotRunning(BodyError):
  pass


def connect(pipe):
  deadline = time.monotonic() + busyWaitSeconds
  while True:
    try:
      return open(rf"\\.\pipe\{pipe}", "r+b", buffering=0)
    except FileNotFoundError as error:
      raise BodyNotRunning(f"Galena's body is not running (no pipe named {pipe})") from error
    except OSError as error:
      # The body serves one client at a time; open() reports its busy pipe as EINVAL, and it clears within moments.
      if error.errno != errno.EINVAL or time.monotonic() >= deadline:
        raise BodyError(f"Galena's body did not take the command: {error}") from error
      time.sleep(0.02)


def sendCommand(line, pipe=pipeName):
  """The body's answer to one command, without its leading ok; an error answer raises BodyError."""
  if "\n" in line or "\r" in line:
    raise BodyError("a command is one line")
  with connect(pipe) as connection:
    try:
      connection.write(line.encode("utf-8") + b"\n")
      reply = bytearray()
      while not reply.endswith(b"\n"):
        chunk = connection.read(4096)
        if not chunk:
          raise BodyError("Galena's body closed the pipe without answering")
        reply += chunk
    except OSError as error:
      raise BodyError(f"Galena's body went away during the command: {error}") from error
  answer = reply[:-1].decode("utf-8")
  if answer == "ok":
    return ""
  if answer.startswith("ok "):
    return answer[3:]
  if answer.startswith("error "):
    raise BodyError(answer[6:])
  raise BodyError(f"Galena's body answered {answer!r}")


def vocabulary(pipe=pipeName):
  fields = dict(field.split("=", 1) for field in sendCommand("vocabulary", pipe).split(" "))
  return {"moods": fields["moods"].split(","), "gestures": fields["gestures"].split(",")}
