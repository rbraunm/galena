#pragma once

#include <string>

#include <windows.h>

inline constexpr UINT commandMessage = WM_APP + 1;

struct Exchange {
  std::string line;
  std::string reply;
};

HANDLE createCommandPipe(const std::wstring& name);
void serveCommands(HANDLE pipe, HWND window);
