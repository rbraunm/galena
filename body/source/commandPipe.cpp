#include "commandPipe.h"

#include <cstdio>
#include <stdexcept>

#include "failure.h"

namespace {

constexpr size_t longestLine = 8192;

bool writeLine(HANDLE pipe, std::string line) {
  line += "\n";
  DWORD written = 0;
  return WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &written, nullptr) != 0;
}

void serveClient(HANDLE pipe, HWND window) {
  std::string pending;
  char buffer[1024];
  DWORD count = 0;
  while (ReadFile(pipe, buffer, sizeof(buffer), &count, nullptr) && count > 0) {
    pending.append(buffer, count);
    for (size_t end = pending.find("\n"); end != std::string::npos; end = pending.find("\n")) {
      Exchange exchange;
      exchange.line = pending.substr(0, end);
      pending.erase(0, end + 1);
      if (!exchange.line.empty() && exchange.line.back() == 13) {
        exchange.line.pop_back();
      }
      if (SendMessageW(window, commandMessage, 0, reinterpret_cast<LPARAM>(&exchange)) == 0) {
        exchange.reply = "error the body is closing";
      }
      if (!writeLine(pipe, exchange.reply)) {
        return;
      }
    }
    if (pending.size() > longestLine) {
      writeLine(pipe, "error a command line is at most 8192 bytes");
      return;
    }
  }
}

}

HANDLE createCommandPipe(const std::wstring& name) {
  const std::wstring path = L"\\\\.\\pipe\\" + name;
  const HANDLE pipe = CreateNamedPipeW(path.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 4096, 4096, 0, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    if (GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_PIPE_BUSY) {
      throw std::runtime_error("another Galena body already answers on this pipe");
    }
    throw windowsFailure("create the command pipe");
  }
  return pipe;
}

void serveCommands(HANDLE pipe, HWND window) {
  while (IsWindow(window)) {
    if (!ConnectNamedPipe(pipe, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) {
      std::fprintf(stderr, "galena: the command pipe stopped accepting clients (Windows error %lu)\n", GetLastError());
      return;
    }
    serveClient(pipe, window);
    FlushFileBuffers(pipe);
    DisconnectNamedPipe(pipe);
  }
}
