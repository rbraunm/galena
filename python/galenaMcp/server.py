"""The galena MCP server: a Claude session speaks and acts through Galena's desktop body."""
import datetime

from mcp.server.mcpserver import MCPServer
from mcp.server.mcpserver.exceptions import ToolError

from facetClient.secretStore import SecretStoreError
from galenaClient import body, deploy, history, speech, usage
from galenaClient.phrases import PhraseBank, PhraseError, phrasesFolder
from galenaClient.voice import Voice, VoiceError


server = MCPServer(name="galena", instructions=(
  "Galena is a small character on the owner's desktop: a boxy screen head on four legs, with one eye and a line of "
  "light for a mouth. These tools are its voice and body. The owner hears every line, so say what is worth hearing: a "
  "result, a question, a warning, a short remark, in plain spoken English, a sentence or two. There are two ways to "
  "speak, and each time it is a choice. sayPhrase says a short phrase or sound saved earlier (an acknowledgment, a "
  "greeting, a reaction): it is instant and costs nothing, and listPhrases shows what is saved, with the words and "
  "mood each was made from. say makes a new line with ElevenLabs, which costs credits and sends its text off this "
  "machine; the line is said once and not kept. A saved phrase followed by a new line is a good way to answer at once "
  "and then say the particular thing. savePhrase adds a short phrase that will be wanted again; long or one-off lines "
  "are never saved. A greeting is always greet, never a line of your own. setMood changes how the body rests between lines; gesture plays one short movement. The body is a "
  "separate program; when a tool says it is not running, restartBody starts it. The ElevenLabs key is the one OpenBao "
  "holds under services/elevenlabs/api."))


def attempt(action):
  try:
    return action()
  except (body.BodyError, deploy.DeployError, PhraseError, VoiceError, SecretStoreError, ValueError, OSError) as error:
    raise ToolError(str(error)) from error


def bodyStatusAfter(command):
  def run():
    body.sendCommand(command)
    return body.sendCommand("status")
  return attempt(run)


@server.tool()
def say(text: str, mood: str) -> dict:
  """Makes a new line with ElevenLabs and speaks it aloud while the body acts its mood; returns at once with the line's
  length in seconds. The recording is not kept. A line said while another is playing waits its turn. A line is at most
  800 characters. Moods: neutral, pleased, amused, dry, curious, worried, sorry, excited, sleepy."""
  return attempt(lambda: speech.say(text, mood, Voice()))


@server.tool()
def sayPhrase(name: str) -> dict:
  """Speaks a saved phrase, in the mood it was saved with, without ElevenLabs; returns its length in seconds, its words
  and its mood. name is one of listPhrases."""
  return attempt(lambda: speech.sayPhrase(name, PhraseBank(phrasesFolder())))


@server.tool()
def greet() -> dict:
  """Greets the owner with the saved phrase for this machine's time of day: goodMorning before noon, goodAfternoon until
  six in the evening, goodEvening after. Every greeting goes through here, so it is always one of those three, in the
  words they were saved with."""
  return attempt(lambda: speech.greet(PhraseBank(phrasesFolder()), datetime.datetime.now().hour))


@server.tool()
def listPhrases() -> dict:
  """Every saved phrase by name, with the words and mood it was made from."""
  return attempt(lambda: PhraseBank(phrasesFolder()).phrases())


@server.tool()
def savePhrase(name: str, text: str, mood: str) -> dict:
  """Makes a short phrase or sound with ElevenLabs and saves it under a name for sayPhrase, replacing one already saved
  under that name (which is how a poor take is made again). For words that will be wanted again and again; at most 60
  characters. name: letters and digits starting with a small letter, such as onIt. Moods: neutral, pleased, amused,
  dry, curious, worried, sorry, excited, sleepy."""
  return attempt(lambda: speech.savePhrase(name, text, mood, PhraseBank(phrasesFolder()), Voice()))


@server.tool()
def forgetPhrase(name: str) -> dict:
  """Removes a saved phrase and its recording, and returns the phrases still saved."""
  def forget():
    bank = PhraseBank(phrasesFolder())
    bank.forget(name)
    return bank.phrases()
  return attempt(forget)


@server.tool()
def listLines(count: int = 10) -> list:
  """The lines ElevenLabs made most recently (said with say, or made for a phrase), newest first: each one's lineID,
  when it was made (UTC) and its words with the delivery tag. count is from 1 to 100."""
  return attempt(lambda: history.recentLines(count))


@server.tool()
def writeLine(lineID: str, path: str) -> dict:
  """Writes a line ElevenLabs made earlier (a lineID from listLines) to a new .wav or .mp3 file at an absolute path,
  the take as it was first heard, without making it again or spending credits. Returns its path, length in seconds and
  words. It never replaces a file that is already there."""
  return attempt(lambda: history.writeLine(lineID, path))


@server.tool()
def setMood(mood: str) -> str:
  """Sets the mood the body rests in when it is not speaking, and returns the body's status. Moods: neutral, pleased,
  amused, dry, curious, worried, sorry, excited, sleepy."""
  return bodyStatusAfter(f"mood {mood}")


@server.tool()
def gesture(name: str) -> str:
  """Plays one short movement, and returns the body's status. Gestures: nod, tilt, hop, tap, shake."""
  return bodyStatusAfter(f"gesture {name}")


@server.tool()
def stopSpeaking() -> str:
  """Cuts off the line being spoken, drops the lines waiting behind it, and returns the body's status."""
  return bodyStatusAfter("stop")


@server.tool()
def restartBody() -> str:
  """Starts the body, or replaces a running one: stops it, installs the body build now on disk, starts it, and returns
  its status. Use it when the body is not running and after the body has been rebuilt. The body comes back where it
  was, in its neutral mood, with nothing queued; the Claude session it keeps carries on."""
  def restart():
    status = deploy.restartBody(deploy.buildPath, deploy.installedPath())
    usage.resend.now()
    return status
  return attempt(restart)
