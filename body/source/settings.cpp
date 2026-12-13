#include "settings.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

#include <windows.h>

#include "failure.h"
#include "text.h"

namespace {

const std::string byteOrderMark = "\xEF\xBB\xBF";

std::string keyOf(const std::string& line) {
  const size_t equals = line.find('=');
  return equals == std::string::npos ? std::string() : trimmed(line.substr(0, equals));
}

int boundedNumber(const std::string& subject, const std::string& text, int lowest, int highest) {
  const bool digits = !text.empty() && text.size() <= 6
    && std::all_of(text.begin(), text.end(), [](char character) { return std::isdigit(static_cast<unsigned char>(character)) != 0; });
  if (!digits || std::stoi(text) < lowest || std::stoi(text) > highest) {
    throw std::runtime_error(subject + " takes a whole number from " + std::to_string(lowest) + " to " + std::to_string(highest)
      + ", not \"" + text + "\"");
  }
  return std::stoi(text);
}

bool onOrOff(const std::string& key, const std::string& value) {
  if (value != "on" && value != "off") {
    throw std::runtime_error("the setting " + key + " takes on or off, not \"" + value + "\"");
  }
  return value == "on";
}

ReducedMotion reducedMotionSetting(const std::string& value) {
  if (value == "system") {
    return ReducedMotion::system;
  }
  if (value == "on") {
    return ReducedMotion::on;
  }
  if (value == "off") {
    return ReducedMotion::off;
  }
  throw std::runtime_error("the setting usageReducedMotion takes system, on or off, not \"" + value + "\"");
}

bool readUsageSetting(UsageSettings& usage, const std::string& key, const std::string& value) {
  const std::string subject = "the setting " + key;
  if (key == "usageAmberAt") {
    usage.amberAt = boundedNumber(subject, value, 1, 99);
  } else if (key == "usageRedAt") {
    usage.redAt = boundedNumber(subject, value, 2, 100);
  } else if (key == "usageEbb") {
    usage.ebb = onOrOff(key, value);
  } else if (key == "usageReducedMotion") {
    usage.reducedMotion = reducedMotionSetting(value);

  } else if (key == "usageHoldSeconds") {
    usage.holdSeconds = boundedNumber(subject, value, 1, 86400);
  } else {
    return false;
  }
  return true;
}

}

int volumeNumber(const std::string& subject, const std::string& text) {
  return boundedNumber(subject, text, 0, loudestVolume);
}

Settings readSettings(const std::filesystem::path& path) {
  Settings settings;
  std::optional<std::string> text = readText(path);
  if (!text) {
    return settings;
  }
  if (text->starts_with(byteOrderMark)) {
    text->erase(0, byteOrderMark.size());
  }
  std::vector<SettingsEntry> sessionEntries;
  bool volumeSeen = false;
  bool framesSeen = false;
  std::set<std::string> usageKeysSeen;
  std::istringstream lines(*text);
  std::string line;
  while (std::getline(lines, line)) {
    line = trimmed(line);
    if (line.empty()) {
      continue;
    }
    const size_t equals = line.find('=');
    if (equals == std::string::npos) {
      throw std::runtime_error("a settings line is not key=value: " + line);
    }
    const std::string key = trimmed(line.substr(0, equals));
    const std::string value = trimmed(line.substr(equals + 1));
    if (key.starts_with("usage")) {
      if (!usageKeysSeen.insert(key).second) {
        throw std::runtime_error("the settings name " + key + " twice");
      }
      if (!readUsageSetting(settings.usage, key, value)) {
        throw std::runtime_error("the settings do not know the key \"" + key + "\"");
      }
      continue;
    }
    if (key == "framesPerSecond") {
      if (framesSeen) {
        throw std::runtime_error("the settings name framesPerSecond twice");
      }
      settings.framesPerSecond = boundedNumber("the setting framesPerSecond", value, 1, 1000);
      framesSeen = true;
      continue;
    }
    if (key != "volume") {
      sessionEntries.emplace_back(key, value);
      continue;
    }
    if (volumeSeen) {
      throw std::runtime_error("the settings name the volume twice");
    }
    settings.volume = volumeNumber("the setting volume", value);
    volumeSeen = true;
  }
  if (settings.usage.redAt <= settings.usage.amberAt) {
    throw std::runtime_error("the setting usageRedAt (" + std::to_string(settings.usage.redAt)
      + ") must be greater than usageAmberAt (" + std::to_string(settings.usage.amberAt) + ")");
  }
  if (!sessionEntries.empty()) {
    settings.session = sessionSettings(sessionEntries);
  }
  return settings;
}

void keepVolume(const std::filesystem::path& path, int volume) {
  const std::string volumeLine = "volume=" + std::to_string(volume);
  std::string text = readText(path).value_or(std::string());
  std::string kept;
  if (text.starts_with(byteOrderMark)) {
    kept = byteOrderMark;
    text.erase(0, byteOrderMark.size());
  }
  bool replaced = false;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = std::min(text.find('\n', start), text.size());
    const std::string line = text.substr(start, end - start);
    if (keyOf(trimmed(line)) == "volume") {
      kept += volumeLine + (line.ends_with('\r') ? "\r" : "");
      replaced = true;
    } else {
      kept += line;
    }
    if (end < text.size()) {
      kept += '\n';
    }
    start = end + 1;
  }
  if (!replaced) {
    const std::string ending = text.empty() || text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    if (!text.empty() && !text.ends_with('\n')) {
      kept += ending;
    }
    kept += volumeLine + ending;
  }
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path());
  }
  const std::filesystem::path writing = path.wstring() + L".writing";
  {
    std::ofstream file(writing, std::ios::binary | std::ios::trunc);
    file << kept;
    if (!file) {
      throw std::runtime_error("the settings file cannot be written");
    }
  }
  if (!MoveFileExW(writing.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    throw windowsFailure("replace the settings file");
  }
}
