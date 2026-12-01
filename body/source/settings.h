#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "session.h"
#include "speech.h"

struct Settings {
  int volume = recordedVolume;
  std::optional<SessionSettings> session;
};

int volumeNumber(const std::string& subject, const std::string& text);
Settings readSettings(const std::filesystem::path& path);
void keepVolume(const std::filesystem::path& path, int volume);
