import concurrent.futures
import ctypes
import os
import subprocess
import tempfile
import unittest
from ctypes import wintypes

from galenaClient import body, question
from picture import Picture
from runningBody import RunningBody, bodyProgram

user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.SendMessageW.restype = wintypes.LPARAM
user32.GetDlgItem.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetDlgItem.restype = wintypes.HWND
user32.IsWindowEnabled.argtypes = [wintypes.HWND]
user32.IsWindow.argtypes = [wintypes.HWND]
enumerated = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
user32.EnumWindows.argtypes = [enumerated, wintypes.LPARAM]
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]

setText = 0x000C
getText = 0x000D
getTextLength = 0x000E
command = 0x0111
close = 0x0010
comboSetSelection = 0x014E
comboSelectionChanged = 1
cancelID = 2
firstFieldID = 100
firstChoiceID = 200


class StandInStore:
  """OpenBao, stood in for: what is already held, and what was written."""

  def __init__(self, held=()):
    self.held = set(held)
    self.written = {}

  def has(self, path):
    return path in self.held

  def write(self, path, fields):
    self.written[path] = dict(fields)


class QuestionWindow:
  """The question's window in a test body, worked the way the person works it: typing, picking and clicking."""

  def __init__(self, processID):
    found = []

    def look(window, parameter):
      owner = wintypes.DWORD()
      user32.GetWindowThreadProcessId(window, ctypes.byref(owner))
      name = ctypes.create_unicode_buffer(64)
      user32.GetClassNameW(window, name, 64)
      if owner.value == processID and name.value == "galenaQuestion":
        found.append(window)
      return True

    user32.EnumWindows(enumerated(look), 0)
    if len(found) != 1:
      raise AssertionError(f"the body has {len(found)} question windows, not one")
    self.window = found[0]

  def control(self, id):
    control = user32.GetDlgItem(self.window, id)
    if not control:
      raise AssertionError(f"the question's window has no control {id}")
    return control

  def type(self, fieldIndex, text):
    typed = ctypes.create_unicode_buffer(text)
    user32.SendMessageW(self.control(firstFieldID + fieldIndex), setText, 0, ctypes.cast(typed, ctypes.c_void_p).value)

  def text(self, fieldIndex):
    control = self.control(firstFieldID + fieldIndex)
    length = user32.SendMessageW(control, getTextLength, 0, 0)
    buffer = ctypes.create_unicode_buffer(length + 1)
    user32.SendMessageW(control, getText, length + 1, ctypes.cast(buffer, ctypes.c_void_p).value)
    return buffer.value

  def pick(self, fieldIndex, optionIndex):
    id = firstFieldID + fieldIndex
    control = self.control(id)
    user32.SendMessageW(control, comboSetSelection, optionIndex, 0)
    user32.SendMessageW(self.window, command, (comboSelectionChanged << 16) | id, control)

  def click(self, id):
    user32.SendMessageW(self.window, command, id, self.control(id))

  def enabled(self, id):
    return bool(user32.IsWindowEnabled(self.control(id)))

  def exists(self):
    return bool(user32.IsWindow(self.window))


class Questions(unittest.TestCase):
  def setUp(self):
    self.folder = tempfile.TemporaryDirectory()
    self.addCleanup(self.folder.cleanup)
    self.body = RunningBody(os.path.join(self.folder.name, "place.txt"))
    self.addCleanup(self.body.close)
    self.pool = concurrent.futures.ThreadPoolExecutor(max_workers=1)
    self.addCleanup(self.pool.shutdown)
    question.pending = None

  def asking(self, *arguments, **keywords):
    """The answer to ask, run as the tool runs it, while the test works the window."""
    asked = self.pool.submit(question.ask, *arguments, pipe=self.body.pipe, **keywords)
    self.assertEqual(self.body.within(10, "question", "waiting"), "waiting")
    return asked

  def opened(self):
    self.assertEqual(self.body.send("open"), "")
    self.assertEqual(self.body.send("question"), "open")
    return QuestionWindow(self.body.process.pid)

  def refusal(self, line):
    with self.assertRaises(body.BodyError) as raised:
      self.body.send(line)
    return str(raised.exception)

  def testTheChoiceAndTheFieldsComeBack(self):
    asked = self.asking("What should I call myself?", ["Use these", "Ask later"], waitSeconds=20, fields=[
      {"name": "nickname", "label": "Nickname", "kind": "text", "initial": "Gal"},
      {"name": "mood", "label": "Mood", "kind": "pick", "options": ["dry", "amused"]}])
    window = self.opened()
    self.assertEqual(window.text(0), "Gal")
    window.type(0, "Galéna")
    window.pick(1, 1)
    window.click(firstChoiceID + 1)
    self.assertEqual(asked.result(10), {"state": "answered", "choice": "Ask later", "values": {"nickname": "Galéna", "mood": "amused"}})
    self.assertEqual(self.body.send("question"), "none")
    self.assertFalse(window.exists())

  def testTheChoicesStayOffUntilEveryRequiredFieldIsAnswered(self):
    asked = self.asking("Settings", ["Save"], waitSeconds=20, fields=[
      {"name": "site", "label": "Site", "kind": "text"},
      {"name": "note", "label": "Note", "kind": "text", "required": False},
      {"name": "plan", "label": "Plan", "kind": "pick", "options": ["free", "paid"]}])
    window = self.opened()
    self.assertFalse(window.enabled(firstChoiceID))
    window.type(0, "example")
    self.assertFalse(window.enabled(firstChoiceID))
    window.pick(2, 0)
    self.assertTrue(window.enabled(firstChoiceID))
    self.assertTrue(window.enabled(cancelID))
    window.type(0, "")
    self.assertFalse(window.enabled(firstChoiceID))
    window.click(firstChoiceID)
    self.assertEqual(self.body.send("question"), "open")
    window.type(0, "example")
    window.click(firstChoiceID)
    self.assertEqual(asked.result(10), {"state": "answered", "choice": "Save", "values": {"site": "example", "note": "", "plan": "free"}})

  def testASecretGoesToOpenBaoWithTheNotesAndNeverComesBack(self):
    store = StandInStore()
    token = "ATATT3xFfGF0-not-a-real-token"
    asked = self.asking("Atlassian API token", ["Save to OpenBao"], waitSeconds=20, secretPath="services/atlassian/api",
      secretNotes={"expiresAt": "2027-12-16"}, store=store, fields=[
        {"name": "username", "label": "Account email", "kind": "text"},
        {"name": "password", "label": "API token", "kind": "secret"},
        {"name": "comment", "label": "What it is for", "kind": "text", "required": False}])
    window = self.opened()
    window.type(0, "someone@example.com")
    window.type(1, token)
    window.click(firstChoiceID)
    answer = asked.result(10)
    self.assertEqual(answer, {"state": "answered", "choice": "Save to OpenBao", "values": {"username": "someone@example.com", "comment": ""},
      "saved": "services/atlassian/api", "secretFields": ["password"]})
    self.assertNotIn(token, repr(answer))
    self.assertEqual(store.written, {"services/atlassian/api": {"username": "someone@example.com", "password": token, "expiresAt": "2027-12-16"}})

  def testAnEntryAlreadyInOpenBaoIsRefusedBeforeAsking(self):
    store = StandInStore(held={"services/atlassian/api"})
    with self.assertRaises(question.QuestionError) as raised:
      question.ask("Token", ["Save"], fields=[{"name": "password", "label": "Token", "kind": "secret"}],
        secretPath="services/atlassian/api", store=store, pipe=self.body.pipe)
    self.assertEqual(str(raised.exception), "OpenBao already holds services/atlassian/api; pass replaceSecret to replace it")
    self.assertEqual(self.body.send("question"), "none")

  def testReplaceSecretWritesOverTheEntry(self):
    store = StandInStore(held={"services/atlassian/api"})
    asked = self.asking("Token", ["Save"], fields=[{"name": "password", "label": "Token", "kind": "secret"}],
      secretPath="services/atlassian/api", replaceSecret=True, store=store, waitSeconds=20)
    window = self.opened()
    window.type(0, "new")
    window.click(firstChoiceID)
    self.assertEqual(asked.result(10)["saved"], "services/atlassian/api")
    self.assertEqual(store.written, {"services/atlassian/api": {"password": "new"}})

  def testNotNowAnswersCancelled(self):
    asked = self.asking("Shall I?", ["Yes"], waitSeconds=20)
    window = self.opened()
    window.click(cancelID)
    self.assertEqual(asked.result(10), {"state": "cancelled"})
    self.assertEqual(self.body.send("question"), "none")

  def testClosingTheWindowAnswersCancelledAndKeepsNoSecret(self):
    store = StandInStore()
    asked = self.asking("Token", ["Save"], fields=[{"name": "password", "label": "Token", "kind": "secret"}],
      secretPath="services/example/api", store=store, waitSeconds=20)
    window = self.opened()
    window.type(0, "typed but not saved")
    user32.SendMessageW(window.window, close, 0, 0)
    self.assertEqual(asked.result(10), {"state": "cancelled"})
    self.assertEqual(store.written, {})

  def testTheQuestionOutlastsTheWaitUntilItIsAnsweredOrWithdrawn(self):
    self.assertEqual(question.ask("Later?", ["Yes"], waitSeconds=0, pipe=self.body.pipe),
      {"state": "waiting", "note": "the question is still up: awaitAnswer waits again, withdrawQuestion takes it down"})
    window = self.opened()
    self.assertEqual(question.awaitAnswer(0, pipe=self.body.pipe)["state"], "open")
    question.withdraw(pipe=self.body.pipe)
    self.assertEqual(self.body.send("question"), "none")
    self.assertFalse(window.exists())
    with self.assertRaises(question.QuestionError) as raised:
      question.awaitAnswer(0, pipe=self.body.pipe)
    self.assertEqual(str(raised.exception), "there is no question up; the body drops one when it restarts")

  def testAnAnswerWaitsForAWaitThatComesLater(self):
    question.ask("Later?", ["Yes", "No"], waitSeconds=0, pipe=self.body.pipe)
    self.opened().click(firstChoiceID + 1)
    self.assertEqual(question.awaitAnswer(5, pipe=self.body.pipe), {"state": "answered", "choice": "No", "values": {}})

  def testASecretAnsweredToAQuestionThisWorkerDidNotAskIsDropped(self):
    self.body.send("ask title=Token field=secret,password,Token,,1 choice=Save")
    window = self.opened()
    window.type(0, "orphaned")
    window.click(firstChoiceID)
    with self.assertRaises(question.QuestionError) as raised:
      question.awaitAnswer(5, pipe=self.body.pipe)
    self.assertIn("this worker did not ask it", str(raised.exception))
    self.assertNotIn("orphaned", str(raised.exception))
    self.assertEqual(self.body.send("question"), "none")

  def testOneQuestionIsUpAtATime(self):
    self.body.send("ask title=First choice=OK")
    self.assertEqual(self.refusal("ask title=Second choice=OK"),
      "a question is already waiting or its answer has not been taken; withdraw it first")

  def testTheBodyRefusesAQuestionItCannotShow(self):
    self.assertEqual(self.refusal("ask title=Hi field=date,when,When,,1 choice=OK"), 'unknown field kind "date"; known: pick,secret,text')
    self.assertEqual(self.refusal("ask title=Hi"), "a question offers 1 to 6 choices")
    self.assertEqual(self.refusal("ask choice=OK"), "a question needs a title")
    self.assertEqual(self.refusal("ask title=Hi field=secret,password,Token,hunter2,1 choice=OK"), "the secret field password starts empty")
    self.assertEqual(self.refusal("ask title=Hi field=pick,plan,Plan,gold,1,free,paid choice=OK"),
      'the pick plan starts on "gold", which is not one of its options')
    self.assertEqual(self.refusal("ask title=Hi there choice=OK"), 'ask takes key=value words; "there" is not one')
    self.assertEqual(self.refusal("ask title=Hi%2 choice=OK"), 'a question\'s words are percent-encoded; "Hi%2" is not')
    self.assertEqual(self.body.send("question"), "none")

  def testOpenAndWithdrawNeedAQuestion(self):
    self.assertEqual(self.refusal("open"), "there is no question waiting")
    self.assertEqual(self.refusal("withdraw"), "there is no question to withdraw")
    self.body.send("ask title=Hi choice=OK")
    self.body.send("open")
    self.assertEqual(self.refusal("open"), "the question is already open")

  def testQuestionsThatCannotBeKeptAreRefusedBeforeTheBodyHearsThem(self):
    secret = {"name": "password", "label": "Token", "kind": "secret"}
    cases = [
      (dict(fields=[secret]), "the secret fields password need a secretPath in OpenBao to go to"),
      (dict(fields=[secret], secretPath="services/x/y", choices=["Save", "Other"]),
        "a question with a secret field offers one choice, the one that saves it; Not now declines"),
      (dict(secretPath="services/x/y"), "secretPath is only for a question with a secret field"),
      (dict(fields=[{"name": "site", "label": "Site", "kind": "date"}]), "a field's kind is one of text, secret, pick, not 'date'"),
      (dict(choices=[]), "a question offers one or more choices, each with words; Not now is always offered besides them"),
      (dict(waitSeconds=1501), "waitSeconds is a whole number from 0 to 1500"),
    ]
    for keywords, reason in cases:
      arguments = {"choices": ["OK"], **keywords}
      with self.subTest(reason=reason), self.assertRaises(ValueError) as raised:
        question.ask("Hi", store=StandInStore(), pipe=self.body.pipe, **arguments)
      self.assertEqual(str(raised.exception), reason)
    self.assertEqual(self.body.send("question"), "none")


class QuestionRender(unittest.TestCase):
  def render(self, *options):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    path = os.path.join(folder.name, "still.png")
    done = subprocess.run([bodyProgram, "--render", path, "--link", "ready", *options], capture_output=True, timeout=20)
    self.assertEqual((done.returncode, done.stderr), (0, b""))
    return Picture(path)

  def testAWaitingQuestionPutsABlueHaloWhereTheEyeWas(self):
    haloEdge = (round((285 + 23) * 0.6), round((213 + 56) * 0.6))
    red, _, blue, _ = self.render("--question").pixel(*haloEdge)
    self.assertGreater(blue, red)
    red, _, blue, _ = self.render().pixel(*haloEdge)
    self.assertGreater(red, blue)


if __name__ == "__main__":
  unittest.main()
