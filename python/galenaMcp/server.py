"""The galena MCP server: a Claude session speaks and acts through Galena's desktop body."""
import datetime

from mcp.server.mcpserver import MCPServer
from mcp.server.mcpserver.exceptions import ToolError

from facetClient.secretStore import SecretStoreError
from galenaClient import body, codexUsage, deploy, history, offers, plans, speech, usage
from galenaClient import question as questions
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
  "are never saved. A greeting is always greet, never a line of your own. setMood changes how the body rests between lines; gesture plays one short movement. ask is only for what must not pass "
  "through chat: a secret the owner types, which goes to OpenBao and never comes back; showSecret shows them one "
  "OpenBao holds. Feedback, choices and settings are asked in chat. The body is a "
  "separate program; when a tool says it is not running, restartBody starts it. The ElevenLabs key is the one OpenBao "
  "holds under services/elevenlabs/api."))


def attempt(action):
  try:
    return action()
  except (body.BodyError, deploy.DeployError, offers.OfferError, PhraseError, questions.QuestionError, VoiceError,
      SecretStoreError, usage.UsageError, ValueError, OSError) as error:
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
def ask(question: str, choices: list[str], fields: list[dict] | None = None, detail: str = "", secretPath: str = "",
    secretNotes: dict[str, str] | None = None, replaceSecret: bool = False, waitSeconds: int = 300) -> dict:
  """Asks the owner something at their desk: a letter stands up out of a slot in Galena's head, and the question's
  window opens only when they click it, so say aloud that there is a question. Use it only when the input or what is shown must be
  secured and kept out of chat; feedback, choices and settings are asked in chat, not here. question is the heading; detail is optional text under it.
  choices are the buttons (one or more); "Not now" is always offered besides them and answers cancelled. fields are
  inputs, each {"name", "label", "kind"} with kind text, secret (typed hidden) or pick (a list: "options", a list of
  words), and optionally "initial" (not for a secret) and "required" (true by default; the buttons stay off until every
  required field has an answer). A question with a secret field offers one choice, and its answer goes to OpenBao at
  secretPath (such as services/atlassian/api): every answered field by its name, plus secretNotes (such as
  {"expiresAt": "2027-12-16", "comment": "..."}). The body writes it to OpenBao itself, so the secret never comes back
  here. An entry already at secretPath is refused before asking, and is not overwritten if it appears while the
  question is up, unless replaceSecret; a secret OpenBao did not take raises, and has to be asked for again. One question is up at a time. Waits up to waitSeconds (0 to 1500) and
  returns {"state": "answered", "choice", "values" (the fields that are not secret), and "saved" and "secretFields"
  when a secret was stored}, {"state": "cancelled"}, or the state "waiting" (not yet opened), "open" or "saving" when
  the time ran out; then awaitAnswer waits again and withdrawQuestion takes it down."""
  return attempt(lambda: questions.ask(question, choices, fields or (), detail, secretPath, secretNotes, replaceSecret,
    waitSeconds))


@server.tool()
def awaitAnswer(waitSeconds: int = 300) -> dict:
  """Waits again, up to waitSeconds (0 to 1500), for the answer to the question already up, and returns as ask does."""
  return attempt(lambda: questions.awaitAnswer(waitSeconds))


@server.tool()
def showSecret(title: str, secretPath: str, fields: list[dict], detail: str = "", waitSeconds: int = 300) -> dict:
  """Shows the owner fields of an OpenBao entry (a login made for them, a key they need) in Galena's window, through
  the letter in its slot: each hidden until they press Show, with Copy beside it, and only Close. fields are
  {"name": the entry's field, "label": what the window calls it}. The body reads them from OpenBao itself, so they never
  come here. Waits up to waitSeconds (0 to 1500) for the window to be closed and returns {"state": "closed"}, or
  "waiting" or "open" when the time ran out; then awaitAnswer waits again and withdrawQuestion takes it down."""
  return attempt(lambda: questions.reveal(title, secretPath, fields, detail, waitSeconds))


@server.tool()
def withdrawQuestion() -> str:
  """Takes down the question that is up, closing its window if it is open, without an answer."""
  def withdraw():
    questions.withdraw()
    return "withdrawn"
  return attempt(withdraw)


@server.tool()
def readPlans() -> dict:
  """What is used of each plan Galena runs on (Claude, Codex, ElevenLabs' voice credits), read now: the percent used and
  when each window refills, the free resets held and when each must be used by, and any time when usage goes further.
  Codex reports its own free resets. Claude's free resets and boosts are only the ones noted with noteOffer, since
  claude.exe does not report them: none noted does not mean there are none."""
  return attempt(lambda: plans.readPlans(offers.OfferBook(offers.offersPath())))


@server.tool()
def noteOffer(service: str, kind: str, until: str, factor: float | None = None) -> dict:
  """Notes an offer a service does not report itself, from what the owner shows (claude.ai Settings > Usage) or the
  service publishes, and returns the IDs of all the offers noted. service is claude, codex or voice; kind is reset (a free
  reset, used by until) or boost (usage goes factor times as far until then); until is an ISO 8601 time with its offset.
  A noted offer is forgotten by itself once until passes, and a Claude reset once it is seen to be used."""
  def note():
    book = offers.OfferBook(offers.offersPath())
    now = datetime.datetime.now(datetime.timezone.utc)
    book.note(offers.Offer(service, kind, offers.parseMoment(until), factor), now)
    usage.resend.now()
    return {"offers": [offer.offerID for offer in book.current(now)]}
  return attempt(note)


@server.tool()
def forgetOffer(offerID: str) -> dict:
  """Forgets an offer noted with noteOffer, by its ID from readPlans: it was used, withdrawn or noted wrongly."""
  def forget():
    book = offers.OfferBook(offers.offersPath())
    book.forget(offerID)
    usage.resend.now()
    return {"offers": [offer.offerID for offer in book.current(datetime.datetime.now(datetime.timezone.utc))]}
  return attempt(forget)


@server.tool()
def useCodexReset() -> dict:
  """Uses one of the owner's free Codex resets, which refills Codex's limits now and cannot be undone: only when the owner
  has asked for it to be used, at the point they named. Read readPlans first. The outcome is reset (used), nothingToReset
  (too little is used yet; the reset is still held), noCredit (none held) or alreadyRedeemed (an earlier attempt whose
  answer was lost had used it). An error leaves it unsure; calling again settles the same attempt and uses no second one.
  The owner can also use it by clicking Codex's present."""
  def use():
    outcome = codexUsage.useReset()
    return {"outcome": outcome, "meaning": codexUsage.resetOutcomes[outcome]}
  return attempt(use)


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
