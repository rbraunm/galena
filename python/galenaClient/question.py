"""Questions asked through Galena's body. A letter stands up out of a slot in Galena's head and the question's window
opens only when the owner clicks it. The body writes a secret answer to OpenBao itself, so it never crosses the pipe
and never comes back to the caller."""
import time
from urllib.parse import quote, unquote

from facetClient import secretStore
from galenaClient import body

fieldKinds = ("text", "secret", "pick")
fieldKeys = {"name", "label", "kind", "initial", "required", "options"}
pollSeconds = 0.25
longestWait = 1500

class QuestionError(Exception):
  pass


def encoded(text):
  return quote(text, safe="-._~")


def checkedFields(fields):
  checked = []
  for field in fields:
    if not isinstance(field, dict):
      raise ValueError(f"a field is an object with name, label and kind, not {field!r}")
    unknown = sorted(set(field) - fieldKeys)
    if unknown:
      raise ValueError(f"a field takes {', '.join(sorted(fieldKeys))}; not {', '.join(unknown)}")
    for key in ("name", "label", "kind"):
      if not isinstance(field.get(key), str) or not field[key]:
        raise ValueError(f"every field needs a {key}")
    if field["kind"] not in fieldKinds:
      raise ValueError(f"a field's kind is one of {', '.join(fieldKinds)}, not {field['kind']!r}")
    options = field.get("options", [])
    if not isinstance(options, list) or not all(isinstance(option, str) for option in options):
      raise ValueError(f"the field {field['name']}'s options are a list of words")
    required = field.get("required", True)
    if not isinstance(required, bool):
      raise ValueError(f"the field {field['name']}'s required is true or false")
    initial = field.get("initial", "")
    if not isinstance(initial, str):
      raise ValueError(f"the field {field['name']}'s initial is words")
    checked.append({"name": field["name"], "label": field["label"], "kind": field["kind"], "initial": initial,
      "required": required, "options": options})
  return checked


def questionLine(question, detail, fields, choices, saving=None):
  words = [f"title={encoded(question)}"]
  if detail:
    words.append(f"detail={encoded(detail)}")
  for field in fields:
    parts = [field["kind"], field["name"], field["label"], field["initial"]]
    words.append("field=" + ",".join([*map(encoded, parts), "1" if field["required"] else "0", *map(encoded, field["options"])]))
  words += [f"choice={encoded(choice)}" for choice in choices]
  if saving:
    words += [f"store={encoded(saving['address'])}", f"login={encoded(saving['login'])}", f"path={encoded(saving['path'])}"]
    words += [f"note={encoded(name)},{encoded(value)}" for name, value in saving["notes"].items()]
    if saving["replace"]:
      words.append("replace=1")
  return "ask " + " ".join(words)


def ask(question, choices, fields=(), detail="", secretPath="", secretNotes=None, replaceSecret=False, waitSeconds=300,
    pipe=body.pipeName, store=None):
  """Puts a question in the slot on Galena's head and waits up to waitSeconds for the owner's answer."""
  if not isinstance(question, str) or not question:
    raise ValueError("a question needs its words")
  if not isinstance(choices, list) or not choices or not all(isinstance(choice, str) and choice for choice in choices):
    raise ValueError("a question offers one or more choices, each with words; Not now is always offered besides them")
  checked = checkedFields(fields)
  secrets = [field["name"] for field in checked if field["kind"] == "secret"]
  notes = dict(secretNotes or {})
  if secrets and not secretPath:
    raise ValueError(f"the secret fields {', '.join(secrets)} need a secretPath in OpenBao to go to")
  if secretPath and not secrets:
    raise ValueError("secretPath is only for a question with a secret field")
  if notes and not secretPath:
    raise ValueError("secretNotes go with the secret, so they need a secretPath")
  if secrets and len(choices) != 1:
    raise ValueError("a question with a secret field offers one choice, the one that saves it; Not now declines")
  if not all(isinstance(key, str) and isinstance(value, str) for key, value in notes.items()):
    raise ValueError("secretNotes are words under names")
  clashing = sorted(notes.keys() & {field["name"] for field in checked})
  if clashing:
    raise ValueError(f"secretNotes and fields share the names {', '.join(clashing)}")
  checkedWait(waitSeconds)
  saving = None
  if secretPath:
    store = store or secretStore.defaultStore()
    if store.has(secretPath) and not replaceSecret:
      raise QuestionError(f"OpenBao already holds {secretPath}; pass replaceSecret to replace it")
    saving = {"address": store.address, "login": store.appRoleTarget, "path": secretPath, "notes": notes,
      "replace": bool(replaceSecret)}
  body.sendCommand(questionLine(question, detail, checked, choices, saving), pipe)
  return collect(waitSeconds, pipe)


def reveal(title, secretPath, fields, detail="", waitSeconds=300, pipe=body.pipeName, store=None):
  """Shows fields of an OpenBao entry in Galena's window, hidden until the owner asks to see them, with a copy button
  and only Close. The body reads them from OpenBao itself, so they never pass through here."""
  if not isinstance(title, str) or not title:
    raise ValueError("a reveal needs a title")
  if not secretPath:
    raise ValueError("a reveal needs the secretPath it shows")
  if not isinstance(fields, list) or not fields:
    raise ValueError("a reveal shows one or more fields, each {name, label}")
  checked = []
  for field in fields:
    if not isinstance(field, dict) or set(field) != {"name", "label"} or not all(isinstance(field[key], str) and field[key]
        for key in ("name", "label")):
      raise ValueError(f"a field to reveal is {{name, label}}: the entry's field name and the label shown, not {field!r}")
    checked.append({"kind": "reveal", "name": field["name"], "label": field["label"], "initial": "", "required": False,
      "options": []})
  checkedWait(waitSeconds)
  store = store or secretStore.defaultStore()
  saving = {"address": store.address, "login": store.appRoleTarget, "path": secretPath, "notes": {}, "replace": False}
  body.sendCommand(questionLine(title, detail, checked, [], saving), pipe)
  return collect(waitSeconds, pipe)


def checkedWait(waitSeconds):
  if not isinstance(waitSeconds, int) or not 0 <= waitSeconds <= longestWait:
    raise ValueError(f"waitSeconds is a whole number from 0 to {longestWait}")


def awaitAnswer(waitSeconds=300, pipe=body.pipeName):
  """Waits again for the answer to the question already up."""
  checkedWait(waitSeconds)
  return collect(waitSeconds, pipe)


def withdraw(pipe=body.pipeName):
  body.sendCommand("withdraw", pipe)


def collect(waitSeconds, pipe):
  deadline = time.monotonic() + waitSeconds
  while True:
    reply = body.sendCommand("question", pipe)
    if reply == "none":
      raise QuestionError("there is no question up; the body drops one when it restarts")
    if reply in ("cancelled", "closed"):
      return {"state": reply}
    if reply.startswith("answered "):
      return answered(reply)
    if reply.startswith("failed reason="):
      raise QuestionError(unquote(reply[len("failed reason="):], errors="strict"))
    if reply not in ("waiting", "open", "saving", "reading"):
      raise QuestionError(f"Galena's body answered {reply!r} about the question")
    if time.monotonic() >= deadline:
      return {"state": reply, "note": "the question is still up: awaitAnswer waits again, withdrawQuestion takes it down"}
    time.sleep(pollSeconds)


def answered(reply):
  words = reply.split(" ")[1:]
  if not words or not words[0].startswith("choice="):
    raise QuestionError("Galena's body answered the question without a choice")
  result = {"state": "answered", "choice": unquote(words[0][len("choice="):], errors="strict"), "values": {}}
  secrets = []
  for word in words[1:]:
    key, _, value = word.partition("=")
    if key == "field":
      name, kind, typed = value.split(",")
      if kind == "secret":
        raise QuestionError("Galena's body sent a secret's value over the pipe")
      result["values"][name] = unquote(typed, errors="strict")
    elif key == "secret":
      secrets.append(value)
    elif key == "saved":
      result["saved"] = unquote(value, errors="strict")
    else:
      raise QuestionError("Galena's body answered the question in words it should not use")
  if secrets:
    result["secretFields"] = sorted(secrets)
  return result
