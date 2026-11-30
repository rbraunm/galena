#include "journal.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <vector>

#include <windows.h>

namespace {

constexpr auto retention = std::chrono::hours(24 * 90);

}

Journal::Journal(std::filesystem::path logFolder) : folder(std::move(logFolder)) {
  std::filesystem::create_directories(folder);
  removeExpired();
}

void Journal::write(const char* level, const std::string& message) {
  const std::lock_guard<std::mutex> lock(guard);
  SYSTEMTIME now{};
  GetLocalTime(&now);
  char day[16];
  char clock[16];
  sprintf_s(day, "%04u-%02u-%02u", now.wYear, now.wMonth, now.wDay);
  sprintf_s(clock, "%02u:%02u:%02u.%03u", now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
  std::ofstream file(folder / (std::string("galena-") + day + ".log"), std::ios::app);
  file << day << "T" << clock << " [" << level << "] " << message << "\n";
}

void Journal::removeExpired() {
  const auto oldestKept = std::filesystem::file_time_type::clock::now() - retention;
  std::vector<std::filesystem::path> expired;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    const std::wstring name = entry.path().filename().wstring();
    if (entry.is_regular_file() && name.rfind(L"galena-", 0) == 0 && entry.path().extension() == L".log"
        && entry.last_write_time() < oldestKept) {
      expired.push_back(entry.path());
    }
  }
  for (const auto& path : expired) {
    std::filesystem::remove(path);
  }
}
