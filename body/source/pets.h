#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>

#include "usage.h"

inline constexpr std::size_t petValueCount = 3;
inline constexpr std::array<const char*, petValueCount> petValueNames = {"codexSession", "codexWeek", "voice"};
inline constexpr float zoomiesSeconds = 4.0f;
inline constexpr float rewindSeconds = 2.5f;
using PetValues = std::array<std::optional<int>, petValueCount>;

struct CodexPet {
  std::optional<int> session;
  std::optional<int> week;
  UsageBand sessionBand = UsageBand::calm;
  UsageBand weekBand = UsageBand::calm;
  float brightness = 1.0f;
  float pill = 0.0f;
  std::optional<float> zoomies;
};

struct VoicePet {
  std::optional<int> used;
  UsageBand band = UsageBand::calm;
  float pill = 0.0f;
  std::optional<float> rewind;
  int rewindFrom = 100;
};

struct Pets {
  bool awake = false;
  bool speaking = false;
  CodexPet codex;
  VoicePet voice;
};

struct PetMotion {
  float weekBrightness = 1.0f;
  float codexPill = 0.0f;
  float voicePill = 0.0f;
  std::optional<float> zoomies;
  std::optional<float> rewind;
  int rewindFrom = 100;
};

std::size_t petValueIndex(const std::string& name);
Pets petsFrom(const PetValues& values, const UsageSettings& settings, bool awake, bool speaking, const PetMotion& motion);
