#pragma once

#include <atomic>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>

#include "journal.h"

// Posted to the body's window by the session keeper. linkMessage carries the link's name as a const char* in lParam;
// lineMessage carries a recording's path as a std::wstring* the receiver deletes; buttonMessage carries in wParam
// whether the keeper is waiting for its power button to be pressed.
inline constexpr UINT linkMessage = WM_APP + 2;
inline constexpr UINT lineMessage = WM_APP + 3;
inline constexpr UINT buttonMessage = WM_APP + 4;

struct SessionSettings {
  std::filesystem::path home;
  std::filesystem::path claude;
  std::filesystem::path projects;
  std::filesystem::path state;
  std::wstring name = L"Galena";
  int maximumStarts = 5;
  int startWindowMinutes = 10;
  int maximumMismatches = 3;
  int stableRunSeconds = 120;
  int restartDelaySeconds = 10;
  int failedStartDelaySeconds = 60;
  int registrationWaitSeconds = 90;
  int loginCheckSeconds = 15;
};

using SettingsEntry = std::pair<std::string, std::string>;

SessionSettings sessionSettings(const std::vector<SettingsEntry>& entries);

class SessionKeeper {
 public:
  SessionKeeper(SessionSettings chosen, bool showServer, HWND bodyWindow, Journal& sessionJournal);
  ~SessionKeeper();
  SessionKeeper(const SessionKeeper&) = delete;
  SessionKeeper& operator=(const SessionKeeper&) = delete;

  void press();
  void stop(bool withServer);

 private:
  enum class Login { in, out, unknown };
  enum class Start { running, needsTerminal, wrongEnvironment };

  void run();
  void keep();
  Start startServer(bool inTerminal);
  void dropServer();
  void releaseServer();
  Login claudeLogin();
  std::string pointerEnvironment(const std::filesystem::path& pointer);
  std::string pinnedEnvironment();
  void restorePointer(const std::string& pinned, const std::string& reason);
  void preparePointer(const std::string& pinned);
  std::filesystem::file_time_type pointerWriteTime();
  std::string waitRegistration(std::filesystem::file_time_type writtenAfter, bool forever);
  std::string serverErrorTail();
  bool adoptServer();
  void recordServer();
  bool waitStop(DWORD milliseconds);
  bool waitForPress();
  void askForPress(bool asking);
  void show(const char* link);
  void say(const wchar_t* recording);
  void note(const char* level, const std::string& message);

  SessionSettings settings;
  bool diagnostic;
  HWND window;
  Journal& journal;
  std::filesystem::path pointerPath;
  std::filesystem::path pointerBackup;
  std::filesystem::path pinPath;
  std::filesystem::path recordPath;
  std::filesystem::path errorLog;
  HANDLE stopEvent;
  HANDLE pressEvent;
  HANDLE server = nullptr;
  DWORD serverID = 0;
  std::atomic<bool> stopsServer{false};
  int mismatches = 0;
  std::thread thread;
};
