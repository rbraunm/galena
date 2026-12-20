#include "secretStore.h"

#include <algorithm>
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

namespace {

// One logged-in conversation with OpenBao; its token is wiped when it ends.
class OpenBao {
 public:
  explicit OpenBao(const SecretTarget& target)
      : address(parsedAddress(target.address)),
        session(WinHttpOpen(L"galena", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0),
          "open a web session"),
        connection(connect(session.get(), address), "connect to OpenBao") {
    checkSecretPath(target.path);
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
    token = found[1].str();
    wipe(login.text);
  }
  ~OpenBao() { wipe(token); }
  OpenBao(const OpenBao&) = delete;
  OpenBao& operator=(const OpenBao&) = delete;

  Reply send(const wchar_t* verb, const std::string& apiPath, const std::string& body) {
    return sendRetrying(connection.get(), address, verb, apiPath, body, token);
  }

 private:
  static HINTERNET connect(HINTERNET session, const Address& address) {
    if (session != nullptr && !WinHttpSetTimeouts(session, requestTimeoutMilliseconds, requestTimeoutMilliseconds,
        requestTimeoutMilliseconds, requestTimeoutMilliseconds)) {
      throw windowsFailure("set the web session's timeouts");
    }
    return session == nullptr ? nullptr : WinHttpConnect(session, address.host.c_str(), address.port, 0);
  }

  Address address;
  InternetHandle session;
  InternetHandle connection;
  std::string token;
};

int hexDigit(char digit) {
  if (digit >= '0' && digit <= '9') {
    return digit - '0';
  }
  if (digit >= 'a' && digit <= 'f') {
    return digit - 'a' + 10;
  }
  if (digit >= 'A' && digit <= 'F') {
    return digit - 'A' + 10;
  }
  throw std::runtime_error("OpenBao's answer has a malformed escape");
}

void appendUTF8(std::string& text, unsigned codePoint) {
  if (codePoint < 0x80) {
    text += static_cast<char>(codePoint);
  } else if (codePoint < 0x800) {
    text += static_cast<char>(0xC0 | (codePoint >> 6));
    text += static_cast<char>(0x80 | (codePoint & 0x3F));
  } else if (codePoint < 0x10000) {
    text += static_cast<char>(0xE0 | (codePoint >> 12));
    text += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (codePoint & 0x3F));
  } else {
    text += static_cast<char>(0xF0 | (codePoint >> 18));
    text += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
    text += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (codePoint & 0x3F));
  }
}

// Reads the JSON string that starts at text[at] (its opening quote), leaving at just past its closing quote.
std::string jsonText(const std::string& text, std::size_t& at) {
  std::string value;
  for (++at; at < text.size(); ++at) {
    const char letter = text[at];
    if (letter == '"') {
      ++at;
      return value;
    }
    if (letter != '\\') {
      value += letter;
      continue;
    }
    if (++at >= text.size()) {
      break;
    }
    switch (text[at]) {
      case 'b': value += '\b'; break;
      case 'f': value += '\f'; break;
      case 'n': value += '\n'; break;
      case 'r': value += '\r'; break;
      case 't': value += '\t'; break;
      case 'u': {
        if (at + 4 >= text.size()) {
          throw std::runtime_error("OpenBao's answer has a malformed escape");
        }
        unsigned codePoint = 0;
        for (int index = 1; index <= 4; ++index) {
          codePoint = codePoint * 16 + static_cast<unsigned>(hexDigit(text[at + index]));
        }
        at += 4;
        if (codePoint >= 0xD800 && codePoint < 0xDC00 && at + 6 < text.size() && text[at + 1] == '\\' && text[at + 2] == 'u') {
          unsigned low = 0;
          for (int index = 3; index <= 6; ++index) {
            low = low * 16 + static_cast<unsigned>(hexDigit(text[at + index]));
          }
          codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
          at += 6;
        }
        appendUTF8(value, codePoint);
        break;
      }
      default: value += text[at];
    }
  }
  throw std::runtime_error("OpenBao's answer ends inside a string");
}

void skipSpace(const std::string& text, std::size_t& at) {
  while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\n' || text[at] == '\r')) {
    ++at;
  }
}

// Skips one JSON value of any kind, strings and nesting included.
void skipValue(const std::string& text, std::size_t& at) {
  skipSpace(text, at);
  if (at < text.size() && text[at] == '"') {
    std::string skipped = jsonText(text, at);
    wipe(skipped);
    return;
  }
  int depth = 0;
  for (; at < text.size(); ++at) {
    const char letter = text[at];
    if (letter == '"') {
      std::string skipped = jsonText(text, at);
      wipe(skipped);
      --at;
    } else if (letter == '{' || letter == '[') {
      ++depth;
    } else if (letter == '}' || letter == ']') {
      if (depth == 0) {
        return;
      }
      if (--depth == 0) {
        ++at;
        return;
      }
    } else if (letter == ',' && depth == 0) {
      return;
    }
  }
}

// The string members of the JSON object starting at text[at]; members of other kinds are passed over.
SecretEntry stringMembers(const std::string& text, std::size_t at) {
  SecretEntry members;
  skipSpace(text, at);
  if (at >= text.size() || text[at] != '{') {
    throw std::runtime_error("OpenBao's answer holds no entry");
  }
  ++at;
  for (;;) {
    skipSpace(text, at);
    if (at < text.size() && text[at] == '}') {
      return members;
    }
    if (at >= text.size() || text[at] != '"') {
      throw std::runtime_error("OpenBao's answer is not the JSON it should be");
    }
    std::string name = jsonText(text, at);
    skipSpace(text, at);
    if (at >= text.size() || text[at] != ':') {
      throw std::runtime_error("OpenBao's answer is not the JSON it should be");
    }
    ++at;
    skipSpace(text, at);
    if (at < text.size() && text[at] == '"') {
      members.emplace_back(std::move(name), jsonText(text, at));
    } else {
      skipValue(text, at);
    }
    skipSpace(text, at);
    if (at < text.size() && text[at] == ',') {
      ++at;
    }
  }
}

const std::regex entryPattern("\"data\"\\s*:\\s*\\{\\s*\"data\"\\s*:\\s*");

}

// Written check-and-set 0 unless replacing, so an entry that appeared while the question was up is not overwritten.
void saveSecret(const SecretTarget& target, const SecretEntry& entry) {
  OpenBao openBao(target);
  std::string data = std::string("{") + (target.replace ? "" : "\"options\":{\"cas\":0},") + "\"data\":{";
  for (std::size_t index = 0; index < entry.size(); ++index) {
    data += (index == 0 ? "" : ",") + jsonString(entry[index].first) + ":" + jsonString(entry[index].second);
  }
  data += "}}";
  Reply written;
  try {
    written = openBao.send(L"POST", "secret/data/" + target.path, data);
  } catch (...) {
    wipe(data);
    throw;
  }
  wipe(data);
  if (written.status != 200 && written.status != 204) {
    throw std::runtime_error("OpenBao did not take " + target.path + " (" + std::to_string(written.status) + ")" + reasons(written.text));
  }
}

SecretEntry readSecret(const SecretTarget& target, const std::vector<std::string>& names) {
  OpenBao openBao(target);
  Reply read = openBao.send(L"GET", "secret/data/" + target.path, "");
  if (read.status == 404) {
    throw std::runtime_error("OpenBao has no " + target.path);
  }
  if (read.status != 200) {
    throw std::runtime_error("OpenBao did not give " + target.path + " (" + std::to_string(read.status) + ")" + reasons(read.text));
  }
  std::smatch found;
  if (!std::regex_search(read.text, found, entryPattern)) {
    wipe(read.text);
    throw std::runtime_error("OpenBao's answer for " + target.path + " holds no entry");
  }
  SecretEntry members;
  try {
    members = stringMembers(read.text, static_cast<std::size_t>(found.position(0) + found.length(0)));
  } catch (...) {
    wipe(read.text);
    throw;
  }
  wipe(read.text);
  SecretEntry chosen;
  for (const std::string& name : names) {
    const auto member = std::find_if(members.begin(), members.end(), [&](const auto& entry) { return entry.first == name; });
    if (member == members.end()) {
      wipe(members);
      wipe(chosen);
      throw std::runtime_error(target.path + " in OpenBao has no field " + name);
    }
    chosen.emplace_back(name, member->second);
  }
  wipe(members);
  return chosen;
}
