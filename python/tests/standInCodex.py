"""Stands in for codex.exe app-server answering one request over JSON-RPC on standard input and output. Its
first argument is a JSON file saying how to behave; the rest are the arguments codex.exe would get. It records what it
was started with in that file's name plus .record.json.

  {"answer": {...}}                        answers the request after initialize with this result
  {"refuse": "reason"}                     answers it with an error
  {"silent": true}                         never answers it, and starts a child that would outlive it
  {"exitAt": "account/rateLimits/read"}    exits with code 3 when asked that
"""
import ctypes
import json
import os
import subprocess
import sys
import time

behaviourPath = sys.argv[1]
with open(behaviourPath, encoding="utf-8") as behaviourFile:
  behaviour = json.load(behaviourFile)
record = {"arguments": sys.argv[2:], "folder": os.getcwd(), "processID": os.getpid(),
  "environmentNames": sorted(os.environ), "consoleWindow": bool(ctypes.windll.kernel32.GetConsoleWindow()),
  "methods": [], "parameters": {}}


def keepRecord():
  with open(behaviourPath + ".record.json", "w", encoding="utf-8") as recordFile:
    json.dump(record, recordFile)


def write(message):
  sys.stdout.write(json.dumps(message) + "\n")
  sys.stdout.flush()


keepRecord()
for line in sys.stdin:
  message = json.loads(line)
  method = message.get("method")
  record["methods"].append(method)
  record["parameters"][method] = message.get("params")
  keepRecord()
  if "id" not in message:
    continue
  if behaviour.get("exitAt") == method:
    sys.exit(3)
  if method == "initialize":
    write({"id": message["id"], "result": {"userAgent": "standIn"}})
    continue
  if behaviour.get("silent"):
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"], creationflags=subprocess.CREATE_NO_WINDOW)
    record["childID"] = child.pid
    keepRecord()
    time.sleep(120)
  write({"method": "account/rateLimits/updated", "params": {}})
  if "refuse" in behaviour:
    write({"id": message["id"], "error": {"code": -32600, "message": behaviour["refuse"]}})
    continue
  write({"id": message["id"], "result": behaviour["answer"]})
