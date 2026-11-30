#pragma once

#include <string>

#include <windows.h>

struct Captured {
  DWORD exitCode;
  std::string output;
};

struct Started {
  HANDLE process;
  DWORD processID;
};

std::wstring quotedArgument(const std::wstring& argument);
Captured runCaptured(const std::wstring& commandLine, const std::wstring& folder, DWORD timeoutSeconds);
Started startConsole(const std::wstring& commandLine, const std::wstring& folder, bool visible);
unsigned long long creationStamp(HANDLE process);
void terminateTree(DWORD rootID);
