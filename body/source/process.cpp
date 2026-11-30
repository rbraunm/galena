#include "process.h"

#include <map>
#include <set>
#include <stdexcept>
#include <vector>

#include <tlhelp32.h>
#include <userenv.h>

#include "failure.h"

namespace {

constexpr DWORD pipeBytes = 65536;

// The environment a fresh sign-in gives a program. Galena may itself have been started by a Claude Code session, whose
// own variables would otherwise pass to every program it starts and make a new session take that one's identity.
class SignInEnvironment {
 public:
  SignInEnvironment() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token)) {
      throw windowsFailure("open this process's token");
    }
    const BOOL created = CreateEnvironmentBlock(&block, token, FALSE);
    CloseHandle(token);
    if (!created) {
      throw windowsFailure("read the sign-in environment");
    }
  }

  ~SignInEnvironment() {
    DestroyEnvironmentBlock(block);
  }

  SignInEnvironment(const SignInEnvironment&) = delete;
  SignInEnvironment& operator=(const SignInEnvironment&) = delete;

  void* get() const {
    return block;
  }

 private:
  void* block = nullptr;
};

}

// Enough for paths and plain words, which is all Galena passes: none ends in a backslash or holds one before a quote.
std::wstring quotedArgument(const std::wstring& argument) {
  if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos) {
    return argument;
  }
  std::wstring result = L"\"";
  for (const wchar_t character : argument) {
    if (character == L'"') {
      result += L'\\';
    }
    result += character;
  }
  return result + L"\"";
}

// The program's output must fit the pipe: it is read only after the program has ended, so a wait can be given up on.
Captured runCaptured(const std::wstring& commandLine, const std::wstring& folder, DWORD timeoutSeconds) {
  SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
  HANDLE readEnd = nullptr;
  HANDLE writeEnd = nullptr;
  if (!CreatePipe(&readEnd, &writeEnd, &inheritable, pipeBytes)) {
    throw windowsFailure("create a pipe for a program's output");
  }
  SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
  const HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable, OPEN_EXISTING, 0,
    nullptr);

  // Only these two handles pass to the program; without the list it would inherit every inheritable file Galena has open.
  HANDLE inherited[] = {nothing, writeEnd};
  SIZE_T listBytes = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &listBytes);
  std::vector<char> listMemory(listBytes);
  const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(listMemory.data());
  STARTUPINFOEXW startup{};
  startup.StartupInfo.cb = sizeof(startup);
  startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  startup.StartupInfo.hStdInput = nothing;
  startup.StartupInfo.hStdOutput = writeEnd;
  startup.StartupInfo.hStdError = writeEnd;
  startup.lpAttributeList = list;
  PROCESS_INFORMATION information{};
  std::wstring line = commandLine;
  const SignInEnvironment environment;
  const bool created = nothing != INVALID_HANDLE_VALUE && InitializeProcThreadAttributeList(list, 1, 0, &listBytes)
    && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr)
    && CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
      CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, environment.get(), folder.c_str(),
      &startup.StartupInfo, &information);
  const DWORD failure = GetLastError();
  CloseHandle(writeEnd);
  if (nothing != INVALID_HANDLE_VALUE) {
    CloseHandle(nothing);
  }
  if (!created) {
    CloseHandle(readEnd);
    throw std::runtime_error("could not run a program (Windows error " + std::to_string(failure) + ")");
  }
  DeleteProcThreadAttributeList(list);
  CloseHandle(information.hThread);

  if (WaitForSingleObject(information.hProcess, timeoutSeconds * 1000) != WAIT_OBJECT_0) {
    terminateTree(information.dwProcessId);
    CloseHandle(information.hProcess);
    CloseHandle(readEnd);
    throw std::runtime_error("a program did not finish within " + std::to_string(timeoutSeconds) + " seconds and was stopped");
  }
  Captured captured{};
  GetExitCodeProcess(information.hProcess, &captured.exitCode);
  CloseHandle(information.hProcess);
  char buffer[4096];
  DWORD available = 0;
  DWORD count = 0;
  while (PeekNamedPipe(readEnd, nullptr, 0, nullptr, &available, nullptr) && available > 0
      && ReadFile(readEnd, buffer, sizeof(buffer), &count, nullptr) && count > 0) {
    captured.output.append(buffer, count);
  }
  CloseHandle(readEnd);
  return captured;
}

Started startConsole(const std::wstring& commandLine, const std::wstring& folder, bool visible) {
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESHOWWINDOW;
  startup.wShowWindow = static_cast<WORD>(visible ? SW_SHOWNORMAL : SW_HIDE);
  PROCESS_INFORMATION information{};
  std::wstring line = commandLine;
  DWORD creation = CREATE_NEW_CONSOLE | CREATE_UNICODE_ENVIRONMENT;
  if (visible) {
    // A shown program is hosted by the classic console directly. Left to Windows, a new console may be handed to
    // Windows Terminal, and a tab opened that way does not pass typing to a program reading raw keys.
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    line = quotedArgument(std::wstring(system) + L"\\conhost.exe") + L" " + commandLine;
    creation = CREATE_UNICODE_ENVIRONMENT;
  }
  const SignInEnvironment environment;
  if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, creation, environment.get(), folder.c_str(), &startup,
      &information)) {
    throw windowsFailure("start a program in its own console");
  }
  if (visible) {
    // The click that asked for the terminal went to Galena, so the right to take the keyboard is Galena's to pass on.
    AllowSetForegroundWindow(information.dwProcessId);
  }
  CloseHandle(information.hThread);
  return Started{information.hProcess, information.dwProcessId};
}

unsigned long long creationStamp(HANDLE process) {
  FILETIME created{};
  FILETIME exited{};
  FILETIME kernel{};
  FILETIME user{};
  if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) {
    throw windowsFailure("read a process's start time");
  }
  return (static_cast<unsigned long long>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
}

void terminateTree(DWORD rootID) {
  const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE) {
    throw windowsFailure("list the running processes");
  }
  std::multimap<DWORD, DWORD> children;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
    children.emplace(entry.th32ParentProcessID, entry.th32ProcessID);
  }
  CloseHandle(snapshot);

  std::vector<DWORD> tree{rootID};
  std::set<DWORD> seen{rootID};
  for (size_t index = 0; index < tree.size(); ++index) {
    const auto range = children.equal_range(tree[index]);
    for (auto child = range.first; child != range.second; ++child) {
      if (seen.insert(child->second).second) {
        tree.push_back(child->second);
      }
    }
  }
  for (auto processID = tree.rbegin(); processID != tree.rend(); ++processID) {
    const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, *processID);
    if (process != nullptr) {
      TerminateProcess(process, 1);
      CloseHandle(process);
    }
  }
}
