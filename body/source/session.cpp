#include "session.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <deque>
#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>

#include "place.h"
#include "process.h"
#include "text.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr DWORD statusTimeoutSeconds = 30;
constexpr size_t errorTailCharacters = 300;
const std::regex loggedInPattern("\"loggedIn\"\\s*:\\s*(true|false)");
const std::regex environmentPattern("\"environmentId\"\\s*:\\s*\"(env_[A-Za-z0-9]+)\"");
const std::regex pinPattern("env_[A-Za-z0-9]+");

struct GaveUp : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct NumberSetting {
  const char* key;
  int SessionSettings::* field;
};

constexpr NumberSetting numberSettings[] = {
  {"maximumStarts", &SessionSettings::maximumStarts},
  {"startWindowMinutes", &SessionSettings::startWindowMinutes},
  {"maximumMismatches", &SessionSettings::maximumMismatches},
  {"stableRunSeconds", &SessionSettings::stableRunSeconds},
  {"restartDelaySeconds", &SessionSettings::restartDelaySeconds},
  {"failedStartDelaySeconds", &SessionSettings::failedStartDelaySeconds},
  {"registrationWaitSeconds", &SessionSettings::registrationWaitSeconds},
  {"loginCheckSeconds", &SessionSettings::loginCheckSeconds},
};

std::optional<std::string> readText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return std::nullopt;
  }
  std::ostringstream text;
  text << file.rdbuf();
  return text.str();
}

std::string trimmed(const std::string& text) {
  const char* const blanks = " \t\r\n";
  const size_t first = text.find_first_not_of(blanks);
  if (first == std::string::npos) {
    return {};
  }
  return text.substr(first, text.find_last_not_of(blanks) - first + 1);
}

int wholeNumber(const std::string& key, const std::string& value) {
  size_t used = 0;
  int number = -1;
  try {
    number = std::stoi(value, &used);
  } catch (const std::exception&) {
    used = 0;
  }
  if (used != value.size() || used == 0 || number < 0) {
    throw std::runtime_error("the setting " + key + " takes a whole number, not \"" + value + "\"");
  }
  return number;
}

std::filesystem::path environmentFolder(const wchar_t* name) {
  wchar_t folder[MAX_PATH];
  const DWORD length = GetEnvironmentVariableW(name, folder, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) {
    throw std::runtime_error("the environment variable " + narrow(name) + " is not set");
  }
  return folder;
}

std::string shown(const std::filesystem::path& path) {
  return narrow(path.wstring());
}

void removeFile(const std::filesystem::path& path) {
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
}

}

std::optional<SessionSettings> readSessionSettings(const std::filesystem::path& path) {
  std::optional<std::string> text = readText(path);
  if (!text) {
    return std::nullopt;
  }
  if (text->rfind("\xEF\xBB\xBF", 0) == 0) {
    text->erase(0, 3);
  }
  SessionSettings settings;
  std::istringstream lines(*text);
  std::string line;
  while (std::getline(lines, line)) {
    line = trimmed(line);
    if (line.empty()) {
      continue;
    }
    const size_t equals = line.find("=");
    if (equals == std::string::npos) {
      throw std::runtime_error("a settings line is not key=value: " + line);
    }
    const std::string key = trimmed(line.substr(0, equals));
    const std::string value = trimmed(line.substr(equals + 1));
    bool known = true;
    if (key == "home") {
      settings.home = widen(value);
    } else if (key == "claude") {
      settings.claude = widen(value);
    } else if (key == "projects") {
      settings.projects = widen(value);
    } else if (key == "state") {
      settings.state = widen(value);
    } else if (key == "name") {
      settings.name = widen(value);
    } else {
      known = false;
      for (const NumberSetting& number : numberSettings) {
        if (key == number.key) {
          settings.*number.field = wholeNumber(key, value);
          known = true;
        }
      }
    }
    if (!known) {
      throw std::runtime_error("the settings do not know the key \"" + key + "\"");
    }
  }
  if (settings.home.empty() || !std::filesystem::is_directory(settings.home)) {
    throw std::runtime_error("the settings must name the session's folder: home=<an existing folder>");
  }
  if (settings.claude.empty()) {
    wchar_t found[MAX_PATH];
    if (SearchPathW(nullptr, L"claude.exe", nullptr, MAX_PATH, found, nullptr) == 0) {
      throw std::runtime_error("the settings name no claude program, and claude.exe is not on the PATH");
    }
    settings.claude = found;
  } else if (!std::filesystem::exists(settings.claude)) {
    throw std::runtime_error("the settings' claude program does not exist: " + shown(settings.claude));
  }
  if (settings.name.empty()) {
    throw std::runtime_error("the settings' session name is empty");
  }
  if (settings.projects.empty()) {
    settings.projects = environmentFolder(L"USERPROFILE") / L".claude" / L"projects";
  }
  if (settings.state.empty()) {
    settings.state = localFolder();
  }
  return settings;
}

SessionKeeper::SessionKeeper(SessionSettings chosen, bool showServer, HWND bodyWindow, Journal& sessionJournal)
  : settings(std::move(chosen)), diagnostic(showServer), window(bodyWindow), journal(sessionJournal),
    stopEvent(CreateEventW(nullptr, TRUE, FALSE, nullptr)), pressEvent(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
  std::wstring folderName = settings.home.wstring();
  while (!folderName.empty() && (folderName.back() == L'\\' || folderName.back() == L'/')) {
    folderName.pop_back();
  }
  settings.home = folderName;
  // Claude Code keeps a folder's files under its path with every character that is not a letter or digit made a dash.
  for (wchar_t& character : folderName) {
    if (character > 127 || !std::isalnum(static_cast<unsigned char>(character))) {
      character = L'-';
    }
  }
  pointerPath = settings.projects / folderName / L"bridge-pointer.json";
  pointerBackup = settings.state / L"bridge-pointer.backup.json";
  pinPath = settings.state / L"pinnedEnvironment.txt";
  recordPath = settings.state / L"session.txt";
  errorLog = settings.state / L"logs" / L"serverError.log";
  std::filesystem::create_directories(settings.state / L"logs");
  thread = std::thread(&SessionKeeper::run, this);
}

SessionKeeper::~SessionKeeper() {
  stop(false);
  CloseHandle(stopEvent);
  CloseHandle(pressEvent);
}

void SessionKeeper::press() {
  SetEvent(pressEvent);
}

void SessionKeeper::stop(bool withServer) {
  stopsServer = withServer;
  SetEvent(stopEvent);
  if (thread.joinable()) {
    thread.join();
  }
}

void SessionKeeper::note(const char* level, const std::string& message) {
  journal.write(level, message);
}

void SessionKeeper::show(const char* link) {
  PostMessageW(window, linkMessage, 0, reinterpret_cast<LPARAM>(link));
}

void SessionKeeper::say(const wchar_t* recording) {
  auto* path = new std::wstring((settings.state / L"lines" / recording).wstring());
  if (!PostMessageW(window, lineMessage, 0, reinterpret_cast<LPARAM>(path))) {
    delete path;
  }
}

void SessionKeeper::askForPress(bool asking) {
  PostMessageW(window, buttonMessage, asking ? 1 : 0, 0);
}

// Shows the power button until it is pressed. False when the keeper is being stopped instead.
bool SessionKeeper::waitForPress() {
  askForPress(true);
  const HANDLE waits[] = {stopEvent, pressEvent};
  const bool pressed = WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1;
  askForPress(false);
  return pressed;
}

bool SessionKeeper::waitStop(DWORD milliseconds) {
  return WaitForSingleObject(stopEvent, milliseconds) == WAIT_OBJECT_0;
}

void SessionKeeper::run() {
  try {
    keep();
  } catch (const std::exception& error) {
    note("ERROR", std::string("the session keeper failed and has stopped: ") + error.what());
    show("down");
  }
  releaseServer();
}

void SessionKeeper::dropServer() {
  terminateTree(serverID);
  CloseHandle(server);
  server = nullptr;
  removeFile(recordPath);
}

void SessionKeeper::releaseServer() {
  if (server == nullptr) {
    return;
  }
  if (stopsServer) {
    const DWORD stopped = serverID;
    dropServer();
    note("INFO", "stopped the server (pid " + std::to_string(stopped) + ")");
    return;
  }
  CloseHandle(server);
  server = nullptr;
}

void SessionKeeper::keep() {
  std::deque<Clock::time_point> starts;
  Clock::time_point serverSince = Clock::now();
  Login lastLogin = Login::in;
  bool shownNext = false;
  ResetEvent(pressEvent);
  if (adoptServer()) {
    note("INFO", "picked up the running server (pid " + std::to_string(serverID) + ")");
    show("ready");
  }
  for (;;) {
    if (server == nullptr) {
      if (waitStop(0)) {
        return;
      }
      const Login login = claudeLogin();
      if (login == Login::out) {
        show("login");
        if (lastLogin != Login::out) {
          note("WARN", "Claude Code is signed out; the power button opens the sign-in");
          say(L"login.wav");
        }
        lastLogin = login;
        askForPress(true);
        const HANDLE waits[] = {stopEvent, pressEvent};
        const DWORD woke = WaitForMultipleObjects(2, waits, FALSE, static_cast<DWORD>(settings.loginCheckSeconds) * 1000);
        if (woke == WAIT_OBJECT_0) {
          return;
        }
        if (woke == WAIT_OBJECT_0 + 1) {
          note("INFO", "opening the Claude Code sign-in");
          CloseHandle(startConsole(quotedArgument(settings.claude.wstring()) + L" auth login", settings.home.wstring(), true).process);
        }
        continue;
      }
      askForPress(false);
      lastLogin = login;
      if (login == Login::unknown) {
        show("down");
        if (waitStop(static_cast<DWORD>(settings.loginCheckSeconds) * 1000)) {
          return;
        }
        continue;
      }

      try {
        const Clock::time_point now = Clock::now();
        starts.push_back(now);
        while (now - starts.front() > std::chrono::minutes(settings.startWindowMinutes)) {
          starts.pop_front();
        }
        if (starts.size() > static_cast<size_t>(settings.maximumStarts)) {
          throw GaveUp("Claude Code Remote Control exited " + std::to_string(starts.size() - 1) + " times in "
            + std::to_string(settings.startWindowMinutes) + " minutes." + serverErrorTail());
        }
        serverSince = now;
        const Start started = startServer(shownNext);
        shownNext = false;
        if (started == Start::needsTerminal) {
          // Finding out that a terminal is needed is not a failure of the server, so it does not count towards giving up.
          starts.pop_back();
          show("down");
          if (!waitForPress()) {
            return;
          }
          shownNext = true;
          continue;
        }
        if (started == Start::wrongEnvironment) {
          show("down");
          if (waitStop(static_cast<DWORD>(settings.failedStartDelaySeconds) * 1000)) {
            return;
          }
          continue;
        }
      } catch (const GaveUp& reason) {
        note("ERROR", std::string(reason.what()) + " Galena has stopped trying; its power button tries again.");
        show("down");
        say(L"gaveUp.wav");
        if (!waitForPress()) {
          return;
        }
        note("INFO", "trying again at the press of the power button");
        starts.clear();
        mismatches = 0;
        continue;
      }
    }

    const HANDLE waits[] = {stopEvent, server};
    if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0) {
      return;
    }
    DWORD exitCode = 0;
    GetExitCodeProcess(server, &exitCode);
    CloseHandle(server);
    server = nullptr;
    removeFile(recordPath);
    show("down");
    const long long ranSeconds = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - serverSince).count();
    const int delaySeconds = ranSeconds < settings.stableRunSeconds ? settings.failedStartDelaySeconds : settings.restartDelaySeconds;
    char code[16];
    sprintf_s(code, "0x%08lX", static_cast<unsigned long>(exitCode));
    note("WARN", std::string("the server exited with code ") + code + " after " + std::to_string(ranSeconds) + " s; restarting in "
      + std::to_string(delaySeconds) + " s." + serverErrorTail());
    if (waitStop(static_cast<DWORD>(delaySeconds) * 1000)) {
      return;
    }
  }
}

// Starts the server hidden, or in a terminal when the person pressed for one or every start is to be shown. No window
// ever opens by itself: a first start that cannot register hidden reports that it needs a terminal.
SessionKeeper::Start SessionKeeper::startServer(bool inTerminal) {
  show("starting");
  const std::string pinned = pinnedEnvironment();
  preparePointer(pinned);
  const std::filesystem::file_time_type writtenAfter = pointerWriteTime();
  const bool visible = diagnostic || inTerminal;
  // The spawn mode is given because, left out, the server asks for it, and that question takes no keys in a terminal
  // Galena opened.
  const std::wstring serverCommand = quotedArgument(settings.claude.wstring()) + L" remote-control --name "
    + quotedArgument(settings.name) + L" --spawn same-dir --capacity 1";
  // Hidden, the server's complaints go to a file. Shown, a server that fails waits for a key, so what it said can be
  // read before the terminal closes.
  const std::wstring ending = visible ? std::wstring(L" || pause") : L" 2> " + quotedArgument(errorLog.wstring());
  wchar_t system[MAX_PATH];
  GetSystemDirectoryW(system, MAX_PATH);
  const std::wstring command = quotedArgument(std::wstring(system) + L"\\cmd.exe") + L" /d /s /c \"" + serverCommand + ending + L"\"";
  const Started started = startConsole(command, settings.home.wstring(), visible);
  server = started.process;
  serverID = started.processID;
  recordServer();
  note("INFO", "started the server (pid " + std::to_string(serverID) + ") in " + shown(settings.home)
    + (visible ? ", shown in a terminal" : ""));

  // Shown with nothing pinned, the wait has no end: the server may be waiting on the person's answer.
  const std::string registered = waitRegistration(writtenAfter, visible && pinned.empty());
  const bool running = WaitForSingleObject(server, 0) != WAIT_OBJECT_0;
  if (waitStop(0)) {
    return Start::running;
  }
  if (registered.empty() && pinned.empty()) {
    const std::string how = running ? "did not register an environment within " + std::to_string(settings.registrationWaitSeconds) + " s"
      : "ended without registering an environment";
    dropServer();
    note("WARN", std::string("the first start, ") + (visible ? "shown in a terminal, " : "hidden, ") + how + "." + serverErrorTail()
      + " Claude Code may need to ask something in a terminal: the power button opens one");
    return Start::needsTerminal;
  }
  if (registered.empty()) {
    if (running) {
      note("WARN", "the server did not rewrite " + shown(pointerPath) + " within " + std::to_string(settings.registrationWaitSeconds)
        + " s, so the environment it joined is unconfirmed; left running");
    }
  } else if (pinned.empty()) {
    std::ofstream(pinPath, std::ios::trunc) << registered << "\n";
    std::filesystem::copy_file(pointerPath, pointerBackup, std::filesystem::copy_options::overwrite_existing);
    note("INFO", "pinned environment " + registered);
  } else if (registered == pinned) {
    std::filesystem::copy_file(pointerPath, pointerBackup, std::filesystem::copy_options::overwrite_existing);
    mismatches = 0;
    note("INFO", "the server joined the pinned environment " + pinned);
  } else {
    mismatches += 1;
    dropServer();
    restorePointer(pinned, "the server registered " + registered + " instead of the pinned " + pinned + " and was stopped (attempt "
      + std::to_string(mismatches) + " of " + std::to_string(settings.maximumMismatches) + ")");
    if (mismatches >= settings.maximumMismatches) {
      throw GaveUp("Claude Code Remote Control registered a new environment instead of the pinned " + pinned + " "
        + std::to_string(mismatches) + " times in a row. To accept a new environment (stranding the sessions of " + pinned
        + "), delete " + shown(pinPath) + ".");
    }
    return Start::wrongEnvironment;
  }
  if (running) {
    show("ready");
  }
  return Start::running;
}

SessionKeeper::Login SessionKeeper::claudeLogin() {
  Captured status{};
  try {
    status = runCaptured(quotedArgument(settings.claude.wstring()) + L" auth status --json", settings.home.wstring(), statusTimeoutSeconds);
  } catch (const std::exception& error) {
    note("WARN", std::string("claude auth status could not be run: ") + error.what());
    return Login::unknown;
  }
  std::smatch found;
  if (!std::regex_search(status.output, found, loggedInPattern)) {
    note("WARN", "claude auth status did not say whether Claude Code is signed in (exit " + std::to_string(status.exitCode) + ")");
    return Login::unknown;
  }
  return found[1] == "true" ? Login::in : Login::out;
}

std::string SessionKeeper::pointerEnvironment(const std::filesystem::path& pointer) {
  const std::optional<std::string> text = readText(pointer);
  std::smatch found;
  if (!text || !std::regex_search(*text, found, environmentPattern)) {
    return {};
  }
  return found[1];
}

std::string SessionKeeper::pinnedEnvironment() {
  const std::optional<std::string> text = readText(pinPath);
  if (!text) {
    return {};
  }
  const std::string pinned = trimmed(*text);
  if (!std::regex_match(pinned, pinPattern)) {
    throw GaveUp(shown(pinPath) + " does not hold an environment ID: \"" + pinned + "\".");
  }
  return pinned;
}

void SessionKeeper::restorePointer(const std::string& pinned, const std::string& reason) {
  if (pointerEnvironment(pointerBackup) != pinned) {
    throw GaveUp(reason + ", and " + shown(pointerBackup) + " does not name the pinned environment " + pinned
      + ", so the server cannot be pointed back at it. To accept a new environment (stranding the sessions of " + pinned
      + "), delete " + shown(pinPath) + ".");
  }
  std::filesystem::create_directories(pointerPath.parent_path());
  std::filesystem::copy_file(pointerBackup, pointerPath, std::filesystem::copy_options::overwrite_existing);
  note("WARN", reason + "; restored it from the backup naming " + pinned);
}

// Refreshing the write time keeps the pointer under the server's 4-hour age limit, past which a reused process ID
// alone makes the server treat the pointer's writer as still running and register a new environment.
void SessionKeeper::preparePointer(const std::string& pinned) {
  if (pinned.empty()) {
    note("INFO", "no environment is pinned yet; the first one the server registers will be");
    return;
  }
  const std::string named = pointerEnvironment(pointerPath);
  if (named.empty()) {
    restorePointer(pinned, "the pointer " + shown(pointerPath) + " is missing or unreadable");
  } else if (named != pinned) {
    restorePointer(pinned, "the pointer named " + named);
  }
  std::filesystem::last_write_time(pointerPath, std::filesystem::file_time_type::clock::now());
}

std::filesystem::file_time_type SessionKeeper::pointerWriteTime() {
  std::error_code missing;
  const std::filesystem::file_time_type written = std::filesystem::last_write_time(pointerPath, missing);
  return missing ? std::filesystem::file_time_type::min() : written;
}

// With nothing pinned the wait has no end: the server is in a terminal, possibly waiting on the person's answer.
std::string SessionKeeper::waitRegistration(std::filesystem::file_time_type writtenAfter, bool forever) {
  const Clock::time_point deadline = Clock::now() + std::chrono::seconds(settings.registrationWaitSeconds);
  for (;;) {
    if (pointerWriteTime() > writtenAfter) {
      const std::string environment = pointerEnvironment(pointerPath);
      if (!environment.empty()) {
        return environment;
      }
    }
    const HANDLE waits[] = {stopEvent, server};
    if (WaitForMultipleObjects(2, waits, FALSE, 500) != WAIT_TIMEOUT || (!forever && Clock::now() >= deadline)) {
      return {};
    }
  }
}

std::string SessionKeeper::serverErrorTail() {
  const std::optional<std::string> text = readText(errorLog);
  if (!text) {
    return {};
  }
  std::string tail = trimmed(*text);
  if (tail.size() > errorTailCharacters) {
    tail.erase(0, tail.size() - errorTailCharacters);
  }
  for (char& character : tail) {
    if (character == '\r' || character == '\n') {
      character = ' ';
    }
  }
  return tail.empty() ? std::string() : " Server said: " + tail;
}

bool SessionKeeper::adoptServer() {
  const std::optional<std::string> text = readText(recordPath);
  if (!text) {
    return false;
  }
  unsigned long processID = 0;
  unsigned long long stamp = 0;
  std::istringstream fields(*text);
  HANDLE process = nullptr;
  if (fields >> processID >> stamp) {
    process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processID);
  }
  if (process != nullptr && (creationStamp(process) != stamp || WaitForSingleObject(process, 0) == WAIT_OBJECT_0)) {
    CloseHandle(process);
    process = nullptr;
  }
  if (process == nullptr) {
    removeFile(recordPath);
    return false;
  }
  server = process;
  serverID = processID;
  // With nothing pinned the recorded server never registered: it is a first start left waiting, not a session to keep.
  if (pinnedEnvironment().empty()) {
    dropServer();
    note("WARN", "stopped the server left by an earlier body (pid " + std::to_string(processID)
      + "): it had not registered an environment");
    return false;
  }
  return true;
}

void SessionKeeper::recordServer() {
  std::ofstream(recordPath, std::ios::trunc) << serverID << " " << creationStamp(server) << "\n";
}
