#pragma once

#include <optional>
#include <string>

enum class UsageBand { calm, amber, red };
enum class ReducedMotion { system, on, off };

struct UsageSettings {
  int amberAt = 75;
  int redAt = 90;
  bool ebb = true;
  ReducedMotion reducedMotion = ReducedMotion::system;
  bool calmVisible = true;
  int holdSeconds = 600;
};

struct UsageEbb {
  float depth;
  float period;
};

struct UsageLight {
  std::optional<int> percent;
  UsageBand band = UsageBand::calm;
  float brightness = 1.0f;
  float lit = 0.0f;
  float shown = 0.0f;
  float pill = 0.0f;
  bool pinned = false;
};

std::optional<int> usageValue(const std::string& subject, const std::string& text);
UsageBand usageBand(int percent, const UsageSettings& settings);
UsageEbb usageEbb(int percent, const UsageSettings& settings);
bool motionReduced(const UsageSettings& settings);
float ebbBrightness(const UsageEbb& ebb, float phase, bool moving);
UsageLight usageLight(std::optional<int> percent, const UsageSettings& settings, float brightness, float hover, bool pinned);
