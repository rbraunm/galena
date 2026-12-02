#include "usage.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>

#include <windows.h>

#include "failure.h"

namespace {

constexpr float pi = 3.14159265f;

}

std::optional<int> usageValue(const std::string& subject, const std::string& text) {
  if (text == "unknown") {
    return std::nullopt;
  }
  const bool digits = !text.empty() && text.size() <= 3
    && std::all_of(text.begin(), text.end(), [](char character) { return std::isdigit(static_cast<unsigned char>(character)) != 0; });
  if (!digits || std::stoi(text) > 100) {
    throw std::runtime_error(subject + " takes a whole number from 0 to 100 or unknown, not \"" + text + "\"");
  }
  return std::stoi(text);
}

UsageBand usageBand(int percent, const UsageSettings& settings) {
  if (percent >= settings.redAt) {
    return UsageBand::red;
  }
  return percent >= settings.amberAt ? UsageBand::amber : UsageBand::calm;
}

UsageEbb usageEbb(int percent, const UsageSettings& settings) {
  const float value = static_cast<float>(std::min(percent, 100));
  const float amber = static_cast<float>(settings.amberAt);
  const float red = static_cast<float>(settings.redAt);
  switch (usageBand(percent, settings)) {
    case UsageBand::amber: {
      const float share = (value - amber) / (red - amber);
      return UsageEbb{0.15f + 0.15f * share, 4.0f - 0.8f * share};
    }
    case UsageBand::red: {
      const float share = red >= 100.0f ? 1.0f : (value - red) / (100.0f - red);
      return UsageEbb{0.35f + 0.15f * share, 3.0f - 0.6f * share};
    }
    default:
      return UsageEbb{0.0f, 0.0f};
  }
}

bool motionReduced(const UsageSettings& settings) {
  if (settings.reducedMotion != ReducedMotion::system) {
    return settings.reducedMotion == ReducedMotion::on;
  }
  BOOL animates = TRUE;
  if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animates, 0)) {
    throw windowsFailure("read whether Windows shows animations");
  }
  return animates == FALSE;
}

float ebbBrightness(const UsageEbb& ebb, float phase, bool moving) {
  if (!moving) {
    return 1.0f - ebb.depth / 2.0f;
  }
  return 1.0f - ebb.depth * (0.5f - 0.5f * std::cos(2.0f * pi * phase));
}

std::size_t usageIndex(const std::string& name) {
  for (std::size_t index = 0; index < usageLightCount; ++index) {
    if (name == usageNames[index]) {
      return index;
    }
  }
  throw std::runtime_error("unknown usage light \"" + name + "\"; known: week,fable");
}

float usageBrightness(std::optional<int> percent, const UsageSettings& settings, float phase, bool moving) {
  return percent ? ebbBrightness(usageEbb(*percent, settings), phase, moving) : 1.0f;
}

// The pill follows the pointer alone; pinning keeps the lights themselves showing and lit. While either light is amber
// or red both are lit, so that their places tell them apart.
UsageLights usageLights(const UsageValues& percents, const UsageSettings& settings, const std::array<float, usageLightCount>& brightness,
    float hover, bool pinned) {
  const bool alerting = std::any_of(percents.begin(), percents.end(),
    [&settings](const std::optional<int>& percent) { return percent && usageBand(*percent, settings) != UsageBand::calm; });
  const float revealed = pinned ? 1.0f : hover;
  UsageLights lights;
  for (std::size_t index = 0; index < usageLightCount; ++index) {
    UsageLight& light = lights[index];
    const std::optional<int>& percent = percents[index];
    light.percent = percent;
    light.brightness = brightness[index];
    light.pill = hover;
    light.pinned = pinned;
    if (!percent) {
      light.shown = revealed;
      continue;
    }
    light.band = usageBand(*percent, settings);
    light.lit = alerting ? 1.0f : revealed;
    light.shown = alerting || settings.calmVisible ? 1.0f : revealed;
  }
  return lights;
}