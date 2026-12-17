"""Stands in for claude.exe answering get_usage over --input-format stream-json. Its first argument is a JSON file
saying how to behave; the rest are the arguments claude.exe would get. It records what it was started with in that
file's name plus .record.json.

  {"answer": {...}}       answers get_usage with this object
  {"refuse": "reason"}    answers get_usage with an error
  {"silent": true}        never answers get_usage, and starts a child that would outlive it
  {"exitAt": "get_usage"} exits with code 3 when asked that
  {"junk": true}          writes a line that is not JSON before answering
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
  "environmentNames": sorted(os.environ), "consoleWindow": bool(ctypes.windll.kernel32.GetConsoleWindow())}


def keepRecord():
  with open(behaviourPath + ".record.json", "w", encoding="utf-8") as recordFile:
    json.dump(record, recordFile)


def write(message):
  sys.stdout.write(json.dumps(message) + "\n")
  sys.stdout.flush()


keepRecord()
write({"type": "system", "subtype": "init", "session_id": "standIn"})
for line in sys.stdin:
  message = json.loads(line)
  if message.get("type") != "control_request":
    continue
  requestID = message["request_id"]
  subtype = message["request"]["subtype"]
  if behaviour.get("exitAt") == subtype:
    sys.exit(3)
  if subtype == "initialize":
    write({"type": "control_response", "response": {"subtype": "success", "request_id": requestID, "response": {"commands": []}}})
    continue
  if behaviour.get("silent"):
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"], creationflags=subprocess.CREATE_NO_WINDOW)
    record["childID"] = child.pid
    keepRecord()
    time.sleep(120)
  if behaviour.get("junk"):
    sys.stdout.write("not json\n")
    sys.stdout.flush()
  if "refuse" in behaviour:
    write({"type": "control_response", "response": {"subtype": "error", "request_id": requestID, "error": behaviour["refuse"]}})
    continue
  write({"type": "control_response", "response": {"subtype": "success", "request_id": "someoneElse", "response": {}}})
  write({"type": "control_response", "response": {"subtype": "success", "request_id": requestID, "response": behaviour["answer"]}})
