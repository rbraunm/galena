"""OpenBao, stood in for on this machine's loopback: an AppRole login and KV v2 writes, recorded. It also answers what
the tools ask before a question goes up (has, address, appRoleTarget), and keeps a session-only AppRole login of its own
in Windows Credential Manager while it runs, as the real one is kept."""
import ctypes
import json
import threading
import uuid
from ctypes import wintypes
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

advapi32 = ctypes.WinDLL("advapi32", use_last_error=True)
genericCredential = 1
persistForThisSession = 1


class Credential(ctypes.Structure):
  _fields_ = [("Flags", wintypes.DWORD), ("Type", wintypes.DWORD), ("TargetName", wintypes.LPWSTR),
    ("Comment", wintypes.LPWSTR), ("LastWritten", wintypes.FILETIME), ("CredentialBlobSize", wintypes.DWORD),
    ("CredentialBlob", ctypes.c_void_p), ("Persist", wintypes.DWORD), ("AttributeCount", wintypes.DWORD),
    ("Attributes", ctypes.c_void_p), ("TargetAlias", wintypes.LPWSTR), ("UserName", wintypes.LPWSTR)]


advapi32.CredWriteW.argtypes = [ctypes.POINTER(Credential), wintypes.DWORD]
advapi32.CredDeleteW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD]


def writeCredential(target, userName, password):
  blob = ctypes.create_string_buffer(password.encode("utf-16-le"), len(password) * 2)
  credential = Credential(Type=genericCredential, TargetName=target, CredentialBlobSize=len(password) * 2,
    CredentialBlob=ctypes.cast(blob, ctypes.c_void_p), Persist=persistForThisSession, UserName=userName)
  if not advapi32.CredWriteW(ctypes.byref(credential), 0):
    raise ctypes.WinError(ctypes.get_last_error())


def deleteCredential(target):
  if not advapi32.CredDeleteW(target, genericCredential, 0):
    raise ctypes.WinError(ctypes.get_last_error())


class StandInOpenBao:
  token = "s.standInToken"

  def __init__(self, held=(), failures=(), loginSecret=None, entries=None):
    """failures are the statuses answered, one a request, before it answers as OpenBao would. loginSecret, when given,
    is what Credential Manager holds instead of the secret this OpenBao takes."""
    self.held = set(held)
    self.entries = dict(entries or {})
    self.failures = list(failures)
    self.written = {}
    self.requests = []
    self.roleID = "standInRole"
    self.secretID = uuid.uuid4().hex
    self.appRoleTarget = f"galenaTest/{uuid.uuid4().hex}"
    writeCredential(self.appRoleTarget, self.roleID, loginSecret or self.secretID)
    self.lock = threading.Lock()
    self.server = ThreadingHTTPServer(("127.0.0.1", 0), self.handler())
    self.address = f"http://127.0.0.1:{self.server.server_address[1]}"
    self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
    self.thread.start()

  def has(self, path):
    with self.lock:
      return path in self.held or path in self.written or path in self.entries

  def close(self):
    self.server.shutdown()
    self.server.server_close()
    deleteCredential(self.appRoleTarget)

  def answer(self, path, body, token, method="POST"):
    with self.lock:
      self.requests.append((path, body, token))
      if self.failures:
        return self.failures.pop(0), {"errors": ["stood in"]}
      if path == "/v1/auth/approle/login":
        if body != {"role_id": self.roleID, "secret_id": self.secretID}:
          return 400, {"errors": ["invalid role or secret ID"]}
        return 200, {"auth": {"client_token": self.token, "lease_duration": 60}}
      if not path.startswith("/v1/secret/data/"):
        return 404, {"errors": []}
      if token != self.token:
        return 403, {"errors": ["permission denied"]}
      key = path[len("/v1/secret/data/"):]
      if method == "GET":
        if key not in self.entries:
          return 404, {"errors": []}
        return 200, {"request_id": "r", "data": {"data": self.entries[key], "metadata": {"version": 3, "destroyed": False,
          "custom_metadata": None, "created_time": "2026-12-20T00:00:00Z", "data": "not this one"}}, "warnings": None}
      if body.get("options", {}).get("cas") == 0 and (key in self.held or key in self.written):
        return 400, {"errors": ["check-and-set parameter did not match the current version"]}
      self.written[key] = body["data"]
      return 200, {"data": {"version": 1}}

  def handler(self):
    openBao = self

    class Handler(BaseHTTPRequestHandler):
      def do_GET(self):
        status, reply = openBao.answer(self.path, None, self.headers.get("X-Vault-Token"), "GET")
        content = json.dumps(reply).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(content)))
        self.end_headers()
        self.wfile.write(content)

      def do_POST(self):
        length = int(self.headers["Content-Length"])
        status, reply = openBao.answer(self.path, json.loads(self.rfile.read(length)), self.headers.get("X-Vault-Token"))
        content = json.dumps(reply).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(content)))
        self.end_headers()
        self.wfile.write(content)

      def log_message(self, format, *arguments):
        pass

    return Handler
