#pragma once

#include <stdexcept>
#include <string>

#include <windows.h>

inline void check(HRESULT result, const char* action) {
  if (FAILED(result)) {
    char code[16];
    sprintf_s(code, "%08lX", static_cast<unsigned long>(result));
    throw std::runtime_error(std::string("could not ") + action + " (HRESULT " + code + ")");
  }
}

inline std::runtime_error windowsFailure(const char* action) {
  return std::runtime_error(std::string("could not ") + action + " (Windows error " + std::to_string(GetLastError()) + ")");
}
