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
from standInOpenBao import StandInOpenBao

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

user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
user32.EnumChildWindows.argtypes = [wintypes.HWND, enumerated, wintypes.LPARAM]
user32.OpenClipboard.argtypes = [wintypes.HWND]
user32.GetClipboardData.argtypes = [wintypes.UINT]
user32.GetClipboardData.restype = wintypes.HANDLE
user32.SetClipboardData.argtypes = [wintypes.UINT, wintypes.HANDLE]
user32.SetClipboardData.restype = wintypes.HANDLE
user32.RegisterClipboardFormatW.argtypes = [wintypes.LPCWSTR]
user32.RegisterClipboardFormatW.restype = wintypes.UINT
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.GlobalLock.argtypes = [wintypes.HGLOBAL]
kernel32.GlobalLock.restype = ctypes.c_void_p
kernel32.GlobalUnlock.argtypes = [wintypes.HGLOBAL]
kernel32.GlobalAlloc.argtypes = [wintypes.UINT, ctypes.c_size_t]
kernel32.GlobalAlloc.restype = wintypes.HGLOBAL
unicodeText = 13
getPasswordCharacter = 0x00D2
showGlyph, hideGlyph, copyGlyph, copiedGlyph = "\ue890", "\ued1a", "\ue8c8", "\ue73e"
firstShowID = 300
firstCopyID = 400
loginPath = "services/example/login"
revealedFields = [{"name": "username", "label": "Username"}, {"name": "password", "label": "Password"}]


def clipboardText():
  if not user32.OpenClipboard(None):
    raise ctypes.WinError(ctypes.get_last_error())
  try:
    handle = user32.GetClipboardData(unicodeText)
    if not handle:
      return None
    text = ctypes.wstring_at(kernel32.GlobalLock(handle))
    kernel32.GlobalUnlock(handle)
    return text
  finally:
    user32.CloseClipboard()


def clipboardDWORD(formatName):
  if not user32.OpenClipboard(None):
    raise ctypes.WinError(ctypes.get_last_error())
  try:
    handle = user32.GetClipboardData(user32.RegisterClipboardFormatW(formatName))
    if not handle:
      return None
    value = ctypes.c_uint32.from_address(kernel32.GlobalLock(handle)).value
    kernel32.GlobalUnlock(handle)
    return value
  finally:
    user32.CloseClipboard()


def restoreClipboard(text):
  if not user32.OpenClipboard(None):
    raise ctypes.WinError(ctypes.get_last_error())
  try:
    user32.EmptyClipboard()
    if text is not None:
      data = ctypes.create_unicode_buffer(text)
      handle = kernel32.GlobalAlloc(2, ctypes.sizeof(data))
      ctypes.memmove(kernel32.GlobalLock(handle), data, ctypes.sizeof(data))
      kernel32.GlobalUnlock(handle)
      user32.SetClipboardData(unicodeText, handle)
  finally:
    user32.CloseClipboard()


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

  def caption(self, id):
    words = ctypes.create_unicode_buffer(64)
    user32.GetWindowTextW(self.control(id), words, 64)
    return words.value

  def hidden(self, fieldIndex):
    return user32.SendMessageW(self.control(firstFieldID + fieldIndex), getPasswordCharacter, 0, 0) != 0

  def labels(self):
    found = []

    def look(child, parameter):
      name = ctypes.create_unicode_buffer(16)
      user32.GetClassNameW(child, name, 16)
      if name.value == "Static":
        words = ctypes.create_unicode_buffer(256)
        user32.GetWindowTextW(child, words, 256)
        found.append(words.value)
      return True

    user32.EnumChildWindows(self.window, enumerated(look), 0)
    return found

  def has(self, id):
    return bool(user32.GetDlgItem(self.window, id))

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

  def openBao(self, **keywords):
    standIn = StandInOpenBao(**keywords)
    self.addCleanup(standIn.close)
    return standIn

  def secretAsked(self, store, path="services/example/api", **keywords):
    return self.asking("Token", ["Save"], fields=[{"name": "password", "label": "Token", "kind": "secret"}], secretPath=path,
      store=store, waitSeconds=20, **keywords)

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
    store = self.openBao()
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
    self.assertEqual([body.get("options") for path, body, sent in store.requests if path.startswith("/v1/secret/")], [{"cas": 0}])

  def testTheBodySavesTheSecretItselfAndThePipeCarriesOnlyItsName(self):
    store = self.openBao()
    self.body.send(f"ask title=Token field=secret,password,Token,,1 choice=Save store={question.encoded(store.address)} "
      f"login={question.encoded(store.appRoleTarget)} path=services%2Fexample%2Fapi")
    window = self.opened()
    window.type(0, "hunter2-not-real")
    window.click(firstChoiceID)
    reply = self.body.within(10, "question", "answered choice=Save secret=password saved=services%2Fexample%2Fapi")
    self.assertEqual(reply, "answered choice=Save secret=password saved=services%2Fexample%2Fapi")
    self.assertEqual(store.written, {"services/example/api": {"password": "hunter2-not-real"}})
    self.assertEqual(self.body.send("question"), "none")

  def testAnEntryThatAppearsWhileTheQuestionIsUpIsNotOverwritten(self):
    store = self.openBao()
    asked = self.secretAsked(store)
    store.held.add("services/example/api")
    window = self.opened()
    window.type(0, "late")
    window.click(firstChoiceID)
    with self.assertRaises(question.QuestionError) as raised:
      asked.result(10)
    self.assertEqual(str(raised.exception), "the secret was not saved to OpenBao, and has to be asked for again: OpenBao did not take "
      'services/example/api (400): "check-and-set parameter did not match the current version"')
    self.assertEqual(store.written, {})
    self.assertEqual(self.body.send("question"), "none")

  def testARefusedLoginSavesNothingAndSaysWhy(self):
    store = self.openBao(loginSecret="not the secret OpenBao takes")
    asked = self.secretAsked(store)
    window = self.opened()
    window.type(0, "refused")
    window.click(firstChoiceID)
    with self.assertRaises(question.QuestionError) as raised:
      asked.result(10)
    self.assertEqual(str(raised.exception), "the secret was not saved to OpenBao, and has to be asked for again: OpenBao refused the "
      f'AppRole login {store.appRoleTarget} (400): "invalid role or secret ID"')
    self.assertEqual(store.written, {})

  def testAnOpenBaoThatStumblesIsTriedAgain(self):
    store = self.openBao(failures=[502])
    asked = self.secretAsked(store)
    window = self.opened()
    window.type(0, "steady")
    window.click(firstChoiceID)
    self.assertEqual(asked.result(15)["saved"], "services/example/api")
    self.assertEqual([path for path, body, sent in store.requests], ["/v1/auth/approle/login", "/v1/auth/approle/login",
      "/v1/secret/data/services/example/api"])
    self.assertEqual(store.written, {"services/example/api": {"password": "steady"}})

  def revealing(self, store, **keywords):
    asked = self.pool.submit(question.reveal, "Your login", loginPath, revealedFields, pipe=self.body.pipe, store=store,
      waitSeconds=20, **keywords)
    self.assertEqual(self.body.within(10, "question", "waiting"), "waiting")
    return asked

  def testARevealKeepsTheSecretHiddenUntilShownAndOffersOnlyClose(self):
    password = 'p"a\\ss\u00e9 w0rd'
    store = self.openBao(entries={loginPath: {"username": "toshiro", "password": password, "comment": "made for the owner"}})
    asked = self.revealing(store)
    window = self.opened()
    self.assertEqual((window.caption(cancelID), window.has(firstChoiceID)), ("Close", False))
    self.assertEqual(window.labels(), ["Your login", "Username", "Password"])
    self.assertEqual((window.hidden(0), window.hidden(1)), (True, True))
    self.assertEqual(window.caption(firstShowID + 1), showGlyph)
    window.click(firstShowID + 1)
    self.assertEqual((window.hidden(1), window.text(1), window.caption(firstShowID + 1)), (False, password, hideGlyph))
    window.click(firstShowID + 1)
    self.assertTrue(window.hidden(1))
    window.click(cancelID)
    self.assertEqual(asked.result(10), {"state": "closed"})
    self.assertFalse(window.exists())
    self.assertEqual([path for path, body, token in store.requests], ["/v1/auth/approle/login", f"/v1/secret/data/{loginPath}"])

  def testCopyPutsTheSecretOnTheClipboardKeptOutOfHistoryAndTheCloud(self):
    kept = clipboardText()
    self.addCleanup(restoreClipboard, kept)
    store = self.openBao(entries={loginPath: {"username": "toshiro", "password": "copied-not-real"}})
    asked = self.revealing(store)
    window = self.opened()
    self.assertEqual(window.caption(firstCopyID + 1), copyGlyph)
    window.click(firstCopyID + 1)
    self.assertEqual((clipboardText(), window.caption(firstCopyID + 1)), ("copied-not-real", copiedGlyph))
    self.assertEqual((clipboardDWORD("CanIncludeInClipboardHistory"), clipboardDWORD("CanUploadToCloudClipboard")), (0, 0))
    window.click(cancelID)
    asked.result(10)

  def testARevealOfAnEntryOpenBaoDoesNotHoldSaysSo(self):
    store = self.openBao()
    with self.assertRaises(question.QuestionError) as raised:
      question.reveal("Your login", loginPath, revealedFields, pipe=self.body.pipe, store=store, waitSeconds=10)
    self.assertEqual(str(raised.exception), f"the secret could not be read from OpenBao: OpenBao has no {loginPath}")
    self.assertEqual(self.body.send("question"), "none")

  def testARevealOfAFieldTheEntryLacksSaysSo(self):
    store = self.openBao(entries={loginPath: {"username": "toshiro"}})
    with self.assertRaises(question.QuestionError) as raised:
      question.reveal("Your login", loginPath, revealedFields, pipe=self.body.pipe, store=store, waitSeconds=10)
    self.assertEqual(str(raised.exception), f"the secret could not be read from OpenBao: {loginPath} in OpenBao has no field password")

  def testTheBodyRefusesARevealItCannotShow(self):
    where = "store=https%3A%2F%2Fbao login=x path=services%2Fx"
    self.assertEqual(self.refusal(f"ask title=Hi field=reveal,password,Password,,0 choice=OK {where}"),
      "a question that reveals secrets offers no choices, only Close")
    self.assertEqual(self.refusal(f"ask title=Hi field=reveal,password,Password,,0 field=text,site,Site,,1 {where}"),
      "a question that reveals secrets only shows them; it asks for nothing")
    self.assertEqual(self.refusal(f"ask title=Hi field=reveal,password,Password,hunter2,0 {where}"),
      "the reveal field password is read from OpenBao, so it is given no value")
    self.assertEqual(self.refusal("ask title=Hi field=reveal,password,Password,,0"),
      "a question that reveals secrets names the store, login and path they are read from")

  def testAnEntryAlreadyInOpenBaoIsRefusedBeforeAsking(self):
    store = self.openBao(held={"services/atlassian/api"})
    with self.assertRaises(question.QuestionError) as raised:
      question.ask("Token", ["Save"], fields=[{"name": "password", "label": "Token", "kind": "secret"}],
        secretPath="services/atlassian/api", store=store, pipe=self.body.pipe)
    self.assertEqual(str(raised.exception), "OpenBao already holds services/atlassian/api; pass replaceSecret to replace it")
    self.assertEqual(self.body.send("question"), "none")

  def testReplaceSecretWritesOverTheEntry(self):
    store = self.openBao(held={"services/atlassian/api"})
    asked = self.asking("Token", ["Save"], fields=[{"name": "password", "label": "Token", "kind": "secret"}],
      secretPath="services/atlassian/api", replaceSecret=True, store=store, waitSeconds=20)
    window = self.opened()
    window.type(0, "new")
    window.click(firstChoiceID)
    self.assertEqual(asked.result(10)["saved"], "services/atlassian/api")
    self.assertEqual(store.written, {"services/atlassian/api": {"password": "new"}})
    self.assertEqual([body.get("options") for path, body, sent in store.requests if path.startswith("/v1/secret/")], [None])

  def testNotNowAnswersCancelled(self):
    asked = self.asking("Shall I?", ["Yes"], waitSeconds=20)
    window = self.opened()
    window.click(cancelID)
    self.assertEqual(asked.result(10), {"state": "cancelled"})
    self.assertEqual(self.body.send("question"), "none")

  def testClosingTheWindowAnswersCancelledAndKeepsNoSecret(self):
    store = self.openBao()
    asked = self.secretAsked(store)
    window = self.opened()
    window.type(0, "typed but not saved")
    user32.SendMessageW(window.window, close, 0, 0)
    self.assertEqual(asked.result(10), {"state": "cancelled"})
    self.assertEqual(store.requests, [])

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

  def testOneQuestionIsUpAtATime(self):
    self.body.send("ask title=First choice=OK")
    self.assertEqual(self.refusal("ask title=Second choice=OK"),
      "a question is already waiting or its answer has not been taken; withdraw it first")

  def testTheBodyRefusesAQuestionItCannotShow(self):
    self.assertEqual(self.refusal("ask title=Hi field=date,when,When,,1 choice=OK"), 'unknown field kind "date"; known: pick,reveal,secret,text')
    self.assertEqual(self.refusal("ask title=Hi"), "a question offers 1 to 6 choices")
    self.assertEqual(self.refusal("ask choice=OK"), "a question needs a title")
    self.assertEqual(self.refusal("ask title=Hi field=secret,password,Token,hunter2,1 choice=OK"), "the secret field password starts empty")
    self.assertEqual(self.refusal("ask title=Hi field=pick,plan,Plan,gold,1,free,paid choice=OK"),
      'the pick plan starts on "gold", which is not one of its options')
    self.assertEqual(self.refusal("ask title=Hi there choice=OK"), 'ask takes key=value words; "there" is not one')
    self.assertEqual(self.refusal("ask title=Hi%2 choice=OK"), 'a question\'s words are percent-encoded; "Hi%2" is not')
    self.assertEqual(self.refusal("ask title=Hi field=secret,password,Token,,1 choice=OK"),
      "a question with a secret field names the store, login and path its answer is saved to")
    self.assertEqual(self.refusal("ask title=Hi choice=OK path=services%2Fx"), "store, login, path, note and replace go with a secret field")
    where = "login=galenaTest%2Fx path=services%2Fx"
    self.assertEqual(self.refusal(f"ask title=Hi field=secret,password,Token,,1 choice=OK store=http%3A%2F%2Fexample.com {where}"),
      'the secret store\'s address must be https://, got "http://example.com"')
    self.assertEqual(self.refusal(f"ask title=Hi field=secret,password,Token,,1 choice=OK choice=Other store=https%3A%2F%2Fbao {where}"),
      "a question with a secret field offers one choice, the one that saves it")
    self.assertEqual(self.refusal("ask title=Hi field=secret,password,Token,,1 choice=OK store=https%3A%2F%2Fbao login=x path=services%2Fx%20y"),
      '"services/x y" is not a secret path (letters, digits, . _ - separated by /)')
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
        question.ask("Hi", pipe=self.body.pipe, **arguments)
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

  def testAWaitingQuestionPutsALetterInTheSlotOnTheHead(self):
    onTheLetter = (round(238 * 0.6), round((40 + 56) * 0.6))
    self.assertEqual(self.render("--question").pixel(*onTheLetter), (255, 253, 246, 255))
    self.assertEqual(self.render().pixel(*onTheLetter)[3], 0)

if __name__ == "__main__":
  unittest.main()
