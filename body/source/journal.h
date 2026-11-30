#pragma once

#include <filesystem>
#include <mutex>
#include <string>

class Journal {
 public:
  explicit Journal(std::filesystem::path logFolder);
  void write(const char* level, const std::string& message);

 private:
  void removeExpired();

  std::filesystem::path folder;
  std::mutex guard;
};
