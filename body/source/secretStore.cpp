#include "secretStore.h"

#include <regex>
#include <stdexcept>
#include <thread>

#include <windows.h>
#include <wincred.h>
#include <winhttp.h>

#include "failure.h"
#include "text.h"

namespace {

constexpr int requestTimeoutMilliseconds = 15000;
constexpr int transientAttempts = 3;
const std::regex pathPattern("[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+)*");
const std::regex tokenPattern("\"client_token\"\\s*:\\s*\"([^\"\\\\]+)\"");
const std::regex errorsPattern("\"errors\"\\s*:\\s*\\[([^\\]]*)\\]");

struct Address {
  bool secure = true;
  std::wstring host;
  INTERNET_PORT port = 0;
};

struct Reply {
  DWORD status = 0;
  std::string text;
};

class InternetHandle {
 public:
  explicit InternetHandle(HINTERNET opened, const char* doing) : handle(opened) {
    if (handle == nullptr) {
      throw windowsFailure(doing);
    }
  }
  ~InternetHandle() { WinHttpCloseHandle(handle); }
  InternetHandle(const InternetHandle&) = delete;
  InternetHandle& operator=(const InternetHandle&) = delete;
  HINTERNET get() const { return handle; }

 private:
  HINTERNET handle;
};

// A transient failure: the connection broke or timed out, or OpenBao answered 500, 502 or 504. Worth another try.
struct Transient : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Plain http is let through only to this machine's loopback, where the secret never crosses a wire.
Address parsedAddress(const std::string& address) {
  const std::wstring wide = widen(address);
  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  wchar_t host[256]{};
  parts.lpszHostName = host;
  parts.dwHostNameLength = 256;
  parts.dwUrlPathLength = static_cast<DWORD>(-1);
  if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) {
    throw std::runtime_error("the secret store's address \"" + address + "\" is not a web address");
  }
  Address parsed{parts.nScheme == INTERNET_SCHEME_HTTPS, host, parts.nPort};
  const std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
  if (!path.empty() && path != L"/") {
    throw std::runtime_error("the secret store's address is the server alone, not \"" + address + "\"");
  }
  if (!parsed.secure && parsed.host != L"127.0.0.1") {
    throw std::runtime_error("the secret store's address must be https://, got \"" + address + "\"");
  }
  return parsed;
}

std::string jsonString(const std::string& text) {
  static const char digits[] = "0123456789abcdef";
  std::string quoted = "\"";
  for (const char letter : text) {
    const auto byte = static_cast<unsigned char>(letter);
    if (letter == '"' || letter == '\\') {
      quoted += '\\';
      quoted += letter;
    } else if (byte < 0x20) {
      quoted += "\\u00";
      quoted += digits[byte >> 4];
      quoted += digits[byte & 15];
    } else {
      quoted += letter;
    }
  }
  return quoted + "\"";
}

std::string reasons(const std::string& answer) {
  std::smatch found;
  return std::regex_search(answer, found, errorsPattern) ? ": " + found[1].str() : std::string();
}

Reply send(HINTERNET connection, const Address& address, const wchar_t* verb, const std::string& apiPath, const std::string& body,
    const std::string& token) {
  const std::wstring object = widen("/v1/" + apiPath);
  const InternetHandle request(WinHttpOpenRequest(connection, verb, object.c_str(), nullptr, WINHTTP_NO_REFERER,
    WINHTTP_DEFAULT_ACCEPT_TYPES, address.secure ? WINHTTP_FLAG_SECURE : 0), "open a request to OpenBao");
  std::wstring headers = L"Content-Type: application/json\r\n";
  if (!token.empty()) {
    headers += widen("X-Vault-Token: " + token + "\r\n");
  }
  const BOOL sent = WinHttpSendRequest(request.get(), headers.c_str(), static_cast<DWORD>(-1), const_cast<char*>(body.data()),
    static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
  SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
  if (!sent || !WinHttpReceiveResponse(request.get(), nullptr)) {
    const DWORD error = GetLastError();
    if (error == ERROR_WINHTTP_SECURE_FAILURE) {
      throw std::runtime_error("OpenBao failed TLS verification");
    }
    throw Transient("OpenBao could not be reached (WinHTTP error " + std::to_string(error) + ")");
  }
  Reply reply;
  DWORD size = sizeof(reply.status);
  if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
      &reply.status, &size, WINHTTP_NO_HEADER_INDEX)) {
    throw windowsFailure("read OpenBao's answer");
  }
  for (;;) {
    DWORD available = 0;
    if (!WinHttpQueryDataAvailable(request.get(), &available)) {
      throw Transient("OpenBao's answer broke off");
    }
    if (available == 0) {
      break;
    }
    const std::size_t had = reply.text.size();
    reply.text.resize(had + available);
    DWORD read = 0;
    if (!WinHttpReadData(request.get(), reply.text.data() + had, available, &read)) {
      throw Transient("OpenBao's answer broke off");
    }
    reply.text.resize(had + read);
  }
  if (reply.status == 500 || reply.status == 502 || reply.status == 504) {
    throw Transient("OpenBao answered " + std::to_string(reply.status) + reasons(reply.text));
  }
  return reply;
}

Reply sendRetrying(HINTERNET connection, const Address& address, const wchar_t* verb, const std::string& apiPath, const std::string& body,
    const std::string& token) {
  for (int attempt = 1;; ++attempt) {
    try {
      return send(connection, address, verb, apiPath, body, token);
    } catch (const Transient& failure) {
      if (attempt == transientAttempts) {
        throw std::runtime_error(failure.what());
      }
      std::this_thread::sleep_for(std::chrono::seconds(attempt));
    }
  }
}

std::pair<std::string, std::string> appRole(const std::string& login) {
  PCREDENTIALW credential = nullptr;
  if (!CredReadW(widen(login).c_str(), CRED_TYPE_GENERIC, 0, &credential)) {
    throw std::runtime_error("no AppRole login named " + login + " in Windows Credential Manager");
  }
  std::pair<std::string, std::string> role;
  if (credential->UserName != nullptr) {
    role.first = narrow(credential->UserName);
  }
  std::wstring secretID(reinterpret_cast<const wchar_t*>(credential->CredentialBlob), credential->CredentialBlobSize / sizeof(wchar_t));
  role.second = narrow(secretID);
  SecureZeroMemory(secretID.data(), secretID.size() * sizeof(wchar_t));
  SecureZeroMemory(credential->CredentialBlob, credential->CredentialBlobSize);
  CredFree(credential);
  if (role.first.empty() || role.second.empty()) {
    wipe(role.second);
    throw std::runtime_error("the AppRole login " + login + " lacks its role or secret");
  }
  return role;
}

}

void wipe(std::string& text) {
  SecureZeroMemory(text.data(), text.size());
  text.clear();
}

void wipe(SecretEntry& entry) {
  for (auto& [name, value] : entry) {
    wipe(value);
  }
  entry.clear();
}

void checkSecretAddress(const std::string& address) {
  parsedAddress(address);
}

void checkSecretPath(const std::string& path) {
  if (!std::regex_match(path, pathPattern)) {
    throw std::runtime_error("\"" + path + "\" is not a secret path (letters, digits, . _ - separated by /)");
  }
}

// Written check-and-set 0 unless replacing, so an entry that appeared while the question was up is not overwritten.
void saveSecret(const SecretTarget& target, const SecretEntry& entry) {
  checkSecretPath(target.path);
  const Address address = parsedAddress(target.address);
  const InternetHandle session(WinHttpOpen(L"galena", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0),
    "open a web session");
  if (!WinHttpSetTimeouts(session.get(), requestTimeoutMilliseconds, requestTimeoutMilliseconds, requestTimeoutMilliseconds,
      requestTimeoutMilliseconds)) {
    throw windowsFailure("set the web session's timeouts");
  }
  const InternetHandle connection(WinHttpConnect(session.get(), address.host.c_str(), address.port, 0), "connect to OpenBao");

  auto [roleID, secretID] = appRole(target.login);
  std::string loginBody = "{\"role_id\":" + jsonString(roleID) + ",\"secret_id\":" + jsonString(secretID) + "}";
  wipe(roleID);
  wipe(secretID);
  Reply login;
  try {
    login = sendRetrying(connection.get(), address, L"POST", "auth/approle/login", loginBody, "");
  } catch (...) {
    wipe(loginBody);
    throw;
  }
  wipe(loginBody);
  std::smatch found;
  if (login.status != 200 || !std::regex_search(login.text, found, tokenPattern)) {
    const std::string why = login.status == 200 ? ": its answer carries no client token" : reasons(login.text);
    wipe(login.text);
    throw std::runtime_error("OpenBao refused the AppRole login " + target.login + " (" + std::to_string(login.status) + ")" + why);
  }
  std::string token = found[1].str();
  wipe(login.text);

  std::string data = std::string("{") + (target.replace ? "" : "\"options\":{\"cas\":0},") + "\"data\":{";
  for (std::size_t index = 0; index < entry.size(); ++index) {
    data += (index == 0 ? "" : ",") + jsonString(entry[index].first) + ":" + jsonString(entry[index].second);
  }
  data += "}}";
  Reply written;
  try {
    written = sendRetrying(connection.get(), address, L"POST", "secret/data/" + target.path, data, token);
  } catch (...) {
    wipe(data);
    wipe(token);
    throw;
  }
  wipe(data);
  wipe(token);
  if (written.status != 200 && written.status != 204) {
    throw std::runtime_error("OpenBao did not take " + target.path + " (" + std::to_string(written.status) + ")" + reasons(written.text));
  }
}
