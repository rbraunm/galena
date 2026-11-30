"""The galena MCP server: a Claude session speaks and acts through Galena's desktop body."""
from mcp.server.mcpserver import MCPServer
from mcp.server.mcpserver.exceptions import ToolError

from facetClient.secretStore import SecretStoreError
from galenaClient import body, deploy, speech
from galenaClient.voice import Voice, VoiceError, speechFolder


server = MCPServer(name="galena", instructions=(
  "Galena is a small character on the owner's desktop: a boxy screen head on four legs, with one eye and a green line "
  "for a mouth. These tools are its voice and body. say speaks a line aloud in Galena's own voice while the body acts "
  "the mood; setMood changes how it rests between lines; gesture plays one short movement. The owner hears every line, "
  "so say what is worth hearing: a result, a question, a warning, a short remark, in plain spoken English, a sentence "
  "or two. The body is a separate program; when a tool says it is not running, restartBody starts it. New lines are "
  "made by ElevenLabs with the key OpenBao holds under services/elevenlabs/api; a line said before in the same mood "
  "is replayed from disk."))


def attempt(action):
  try:
    return action()
  except (body.BodyError, deploy.DeployError, VoiceError, SecretStoreError, ValueError, OSError) as error:
    raise ToolError(str(error)) from error


@server.tool()
def say(text: str, mood: str) -> dict:
  """Speaks a line aloud in Galena's voice while the body acts its mood, and returns at once with the line's length in
  seconds and whether the recording is new. A line said while another is playing waits its turn. A line is at most 800
  characters. Moods: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy."""
  return attempt(lambda: speech.say(text, mood, Voice(speechFolder())))


@server.tool()
def setMood(mood: str) -> str:
  """Sets the mood the body rests in when it is not speaking, and returns the body's status. Moods: neutral, pleased,
  amused, dry, curious, worried, sorry, excited, sleepy."""
  def change():
    body.sendCommand(f"mood {mood}")
    return body.sendCommand("status")
  return attempt(change)


@server.tool()
def gesture(name: str) -> str:
  """Plays one short movement, and returns the body's status. Gestures: nod, tilt, hop, tap, shake."""
  def move():
    body.sendCommand(f"gesture {name}")
    return body.sendCommand("status")
  return attempt(move)


@server.tool()
def stopSpeaking() -> str:
  """Cuts off the line being spoken, drops the lines waiting behind it, and returns the body's status."""
  def stop():
    body.sendCommand("stop")
    return body.sendCommand("status")
  return attempt(stop)


@server.tool()
def restartBody() -> str:
  """Starts the body, or replaces a running one: stops it, installs the body build now on disk, starts it, and returns
  its status. Use it when the body is not running and after the body has been rebuilt. The body comes back where it
  was, in its neutral mood, with nothing queued."""
  return attempt(lambda: deploy.restartBody(deploy.buildPath, deploy.installedPath()))
