"""Installs the body's build and restarts the body. The body runs from an installed copy, because Windows will
not let a build overwrite a program that is running."""
import os
import shutil
import subprocess
import time

from galenaClient import body

buildPath = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "..", "body", "build", "Release", "galena.exe"))
waitSeconds = 15
# Bodies this process started, by pipe: their exit can be waited on. A body something else started can only be watched
# through its pipe.
started = {}


class DeployError(Exception):
  pass


def installedPath():
  return os.path.join(os.environ["LOCALAPPDATA"], "Programs", "Galena", "galena.exe")


def stopBody(pipe=body.pipeName):
  """Asks the body to quit and waits until it has gone; a body that is not running is already stopped."""
  process = started.pop(pipe, None)
  try:
    body.sendCommand("quit", pipe)
  except body.BodyNotRunning:
    pass
  if process is not None:
    try:
      process.wait(waitSeconds)
    except subprocess.TimeoutExpired as error:
      raise DeployError(f"the body on pipe {pipe} is still running {waitSeconds} seconds after it was asked to quit") from error
  deadline = time.monotonic() + waitSeconds
  while True:
    try:
      body.sendCommand("status", pipe)
    except body.BodyNotRunning:
      return
    except body.BodyError:
      # A body on its way out refuses commands or drops the pipe mid-answer; only the pipe's absence means it has gone.
      pass
    if time.monotonic() >= deadline:
      raise DeployError(f"the body on pipe {pipe} is still there {waitSeconds} seconds after it was asked to quit")
    time.sleep(0.05)


def install(build, installed):
  if not os.path.exists(build):
    raise DeployError(f"there is no body build at {build}; build the body first")
  os.makedirs(os.path.dirname(installed), exist_ok=True)
  deadline = time.monotonic() + waitSeconds
  while True:
    try:
      shutil.copyfile(build, installed)
      return
    except PermissionError as error:
      # Windows keeps a program's file locked for a moment after its process has gone.
      if time.monotonic() >= deadline:
        raise DeployError(f"{installed} cannot be replaced; another body may be running from it: {error}") from error
      time.sleep(0.1)


def launch(installed, pipe, options):
  process = subprocess.Popen([installed, "--pipe", pipe, *options], close_fds=True,
    creationflags=subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP)
  deadline = time.monotonic() + waitSeconds
  while True:
    try:
      status = body.sendCommand("status", pipe)
      started[pipe] = process
      return status
    except body.BodyNotRunning as error:
      if process.poll() is not None:
        raise DeployError(f"the new body exited at once with code {process.returncode}") from error
      if time.monotonic() >= deadline:
        process.kill()
        process.wait()
        raise DeployError(f"the new body did not answer on pipe {pipe} within {waitSeconds} seconds") from error
      time.sleep(0.05)


def restartBody(build, installed, pipe=body.pipeName, options=()):
  """Stops the body if one runs, copies the build over the installed copy, starts it, and returns its status."""
  if not os.path.exists(build):
    raise DeployError(f"there is no body build at {build}; build the body first")
  stopBody(pipe)
  install(build, installed)
  return launch(installed, pipe, options)

