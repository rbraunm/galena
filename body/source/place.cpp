#include "place.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>

std::wstring defaultPlacePath() {
  wchar_t folder[MAX_PATH];
  const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", folder, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) {
    throw std::runtime_error("LOCALAPPDATA is not set, so there is nowhere to keep the body's place");
  }
  return (std::filesystem::path(folder) / L"galena" / L"place.txt").wstring();
}

bool readPlace(const std::wstring& path, POINT& place) {
  std::ifstream file(path);
  if (!file) {
    return false;
  }
  long x = 0;
  long y = 0;
  std::string rest;
  if (!(file >> x >> y) || (file >> rest)) {
    throw std::runtime_error("the place file does not hold two whole numbers");
  }
  place = POINT{x, y};
  return true;
}

void writePlace(const std::wstring& path, POINT place) {
  const std::filesystem::path target(path);
  if (target.has_parent_path()) {
    std::filesystem::create_directories(target.parent_path());
  }
  std::ofstream file(target, std::ios::trunc);
  file << place.x << " " << place.y << "\n";
  if (!file) {
    throw std::runtime_error("the place file cannot be written");
  }
}
