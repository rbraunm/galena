#include "pose.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr float pi = 3.14159265f;
constexpr float blinkLength = 0.14f;

constexpr std::array<MoodPose, 9> moods = {{
  {.name = "neutral", .tiltDegrees = 0.0f, .crouch = 0.0f, .eyeOpen = 1.0f, .eyeSize = 1.0f, .gazeX = 0.0f, .gazeY = 0.0f,
    .mouthCurve = 0.15f, .bobsPerSecond = 0.28f, .bobHeight = 2.5f},
  {.name = "pleased", .tiltDegrees = 2.0f, .crouch = -4.0f, .eyeOpen = 1.0f, .eyeSize = 1.05f, .gazeX = 0.0f, .gazeY = -1.0f,
    .mouthCurve = 0.7f, .bobsPerSecond = 0.34f, .bobHeight = 3.0f},
  {.name = "amused", .tiltDegrees = -4.0f, .crouch = -2.0f, .eyeOpen = 0.72f, .eyeSize = 1.0f, .gazeX = 0.0f, .gazeY = 0.0f,
    .mouthCurve = 0.95f, .bobsPerSecond = 0.5f, .bobHeight = 3.5f},
  {.name = "dry", .tiltDegrees = 3.0f, .crouch = 2.0f, .eyeOpen = 0.5f, .eyeSize = 1.0f, .gazeX = -2.0f, .gazeY = 0.0f,
    .mouthCurve = -0.05f, .bobsPerSecond = 0.2f, .bobHeight = 1.5f},
  {.name = "curious", .tiltDegrees = -8.0f, .crouch = -8.0f, .eyeOpen = 1.0f, .eyeSize = 1.25f, .gazeX = 1.0f, .gazeY = -3.0f,
    .mouthCurve = 0.1f, .bobsPerSecond = 0.3f, .bobHeight = 2.5f},
  {.name = "worried", .tiltDegrees = 1.5f, .crouch = 6.0f, .eyeOpen = 1.0f, .eyeSize = 0.88f, .gazeX = -1.0f, .gazeY = 1.0f,
    .mouthCurve = -0.65f, .bobsPerSecond = 0.6f, .bobHeight = 1.5f},
  {.name = "sorry", .tiltDegrees = 6.0f, .crouch = 10.0f, .eyeOpen = 0.7f, .eyeSize = 0.95f, .gazeX = -2.0f, .gazeY = 3.0f,
    .mouthCurve = -0.4f, .bobsPerSecond = 0.18f, .bobHeight = 1.5f},
  {.name = "excited", .tiltDegrees = 0.0f, .crouch = -10.0f, .eyeOpen = 1.0f, .eyeSize = 1.2f, .gazeX = 0.0f, .gazeY = -1.0f,
    .mouthCurve = 1.0f, .bobsPerSecond = 1.1f, .bobHeight = 5.0f},
  {.name = "sleepy", .tiltDegrees = 4.0f, .crouch = 9.0f, .eyeOpen = 0.24f, .eyeSize = 0.95f, .gazeX = 0.0f, .gazeY = 2.0f,
    .mouthCurve = 0.0f, .bobsPerSecond = 0.13f, .bobHeight = 3.0f},
}};

// How Galena rests with no session to speak for: eye shut, still, breathing slowly. Not a mood a client can ask for.
constexpr MoodPose dormant = {.name = "dormant", .tiltDegrees = 4.0f, .crouch = 9.0f, .eyeOpen = 0.0f, .eyeSize = 0.95f,
  .gazeX = 0.0f, .gazeY = 2.0f, .mouthCurve = 0.0f, .bobsPerSecond = 0.1f, .bobHeight = 1.5f};

constexpr std::array<Gesture, 5> gestures = {{{"nod", 0.7f}, {"tilt", 1.1f}, {"hop", 0.5f}, {"tap", 1.0f}, {"shake", 0.8f}}};

// The mouth's light shows the link to the Claude session: there, on its way, gone, or waiting on a login.
constexpr std::array<Link, 4> links = {{
  {"ready", 0x3aa845, false},
  {"starting", 0xe0a52e, true},
  {"down", 0x8c8a84, false},
  {"login", 0xd9483b, true},
}};

template <typename Entries>
std::string joinedNames(const Entries& entries) {
  std::string names;
  for (const auto& entry : entries) {
    if (!names.empty()) {
      names += ",";
    }
    names += entry.name;
  }
  return names;
}

float approach(float value, float target, float blend) {
  return value + (target - value) * blend;
}

}

const MoodPose* findMood(std::string_view name) {
  const auto found = std::find_if(moods.begin(), moods.end(), [name](const MoodPose& mood) { return name == mood.name; });
  return found == moods.end() ? nullptr : &*found;
}

const Gesture* findGesture(std::string_view name) {
  const auto found = std::find_if(gestures.begin(), gestures.end(), [name](const Gesture& gesture) { return name == gesture.name; });
  return found == gestures.end() ? nullptr : &*found;
}

const Link* findLink(std::string_view name) {
  const auto found = std::find_if(links.begin(), links.end(), [name](const Link& link) { return name == link.name; });
  return found == links.end() ? nullptr : &*found;
}

std::string moodNames() {
  return joinedNames(moods);
}

std::string linkNames() {
  return joinedNames(links);
}

std::string gestureNames() {
  return joinedNames(gestures);
}

const MoodPose& dormantPose() {
  return dormant;
}

Frame stillFrame(const MoodPose& mood, float seconds, float mouthLevel) {
  Frame frame;
  frame.link = findLink("ready");
  frame.seconds = seconds;
  frame.tiltDegrees = mood.tiltDegrees;
  frame.headDrop = mood.crouch;
  frame.eyeOpen = mood.eyeOpen;
  frame.eyeSize = mood.eyeSize;
  frame.gazeX = mood.gazeX;
  frame.gazeY = mood.gazeY;
  frame.mouthCurve = mood.mouthCurve;
  frame.mouthLevel = mouthLevel;
  return frame;
}

Animator::Animator(const MoodPose& startMood)
  : mood(&startMood), tiltDegrees(startMood.tiltDegrees), crouch(startMood.crouch), eyeOpen(startMood.eyeOpen),
    eyeSize(startMood.eyeSize), gazeX(startMood.gazeX), gazeY(startMood.gazeY), mouthCurve(startMood.mouthCurve),
    bobHeight(startMood.bobHeight) {}

void Animator::setMood(const MoodPose& nextMood) {
  mood = &nextMood;
}

void Animator::startGesture(const Gesture& nextGesture) {
  gesture = &nextGesture;
  gestureSeconds = 0.0f;
}

float Animator::between(float low, float high) {
  return std::uniform_real_distribution<float>(low, high)(random);
}

void Animator::advanceBlink(float elapsedSeconds) {
  if (blinkSeconds >= 0.0f) {
    blinkSeconds += elapsedSeconds;
    if (blinkSeconds >= blinkLength) {
      blinkSeconds = -1.0f;
      secondsUntilBlink = between(2.5f, 6.0f);
    }
    return;
  }
  secondsUntilBlink -= elapsedSeconds;
  if (secondsUntilBlink <= 0.0f) {
    blinkSeconds = 0.0f;
  }
}

void Animator::advanceGlance(float elapsedSeconds) {
  secondsUntilGlance -= elapsedSeconds;
  if (secondsUntilGlance > 0.0f) {
    return;
  }
  const bool looksAway = glanceTargetX == 0.0f && glanceTargetY == 0.0f;
  glanceTargetX = looksAway ? between(-4.0f, 3.0f) : 0.0f;
  glanceTargetY = looksAway ? between(-3.0f, 2.0f) : 0.0f;
  secondsUntilGlance = looksAway ? between(0.8f, 2.2f) : between(3.0f, 8.0f);
}

void Animator::setAwake(bool nowAwake) {
  awake = nowAwake;
}

Frame Animator::advance(float elapsedSeconds, float speechLevel) {
  seconds += elapsedSeconds;
  const MoodPose& pose = awake ? *mood : dormant;
  const float blend = 1.0f - std::exp(-elapsedSeconds * 9.0f);
  tiltDegrees = approach(tiltDegrees, pose.tiltDegrees, blend);
  crouch = approach(crouch, pose.crouch, blend);
  eyeOpen = approach(eyeOpen, pose.eyeOpen, blend);
  eyeSize = approach(eyeSize, pose.eyeSize, blend);
  gazeX = approach(gazeX, pose.gazeX, blend);
  gazeY = approach(gazeY, pose.gazeY, blend);
  mouthCurve = approach(mouthCurve, pose.mouthCurve, blend);
  bobHeight = approach(bobHeight, pose.bobHeight, blend);
  mouthLevel = approach(mouthLevel, speechLevel, 1.0f - std::exp(-elapsedSeconds * 30.0f));
  bobPhase = std::fmod(bobPhase + elapsedSeconds * 2.0f * pi * pose.bobsPerSecond, 2.0f * pi);
  if (awake) {
    advanceBlink(elapsedSeconds);
    advanceGlance(elapsedSeconds);
  } else {
    blinkSeconds = -1.0f;
    glanceTargetX = 0.0f;
    glanceTargetY = 0.0f;
  }
  glanceX = approach(glanceX, glanceTargetX, blend);
  glanceY = approach(glanceY, glanceTargetY, blend);

  Frame frame;
  frame.seconds = seconds;
  frame.tiltDegrees = tiltDegrees + std::sin(seconds * 2.3f) * mouthLevel * 2.0f;
  frame.headDrop = crouch + std::sin(bobPhase) * bobHeight - mouthLevel * 3.0f;
  frame.eyeOpen = eyeOpen;
  if (blinkSeconds >= 0.0f) {
    frame.eyeOpen *= std::abs(2.0f * blinkSeconds / blinkLength - 1.0f);
  }
  frame.eyeSize = eyeSize;
  frame.gazeX = gazeX + glanceX;
  frame.gazeY = gazeY + glanceY;
  frame.mouthCurve = mouthCurve;
  frame.mouthLevel = mouthLevel;
  if (gesture == nullptr) {
    return frame;
  }

  gestureSeconds += elapsedSeconds;
  const float progress = gestureSeconds / gesture->seconds;
  const std::string_view name = gesture->name;
  if (progress >= 1.0f) {
    gesture = nullptr;
  } else if (name == "nod") {
    const float dip = std::sin(2.0f * pi * progress);
    frame.headDrop += 9.0f * dip * dip;
  } else if (name == "tilt") {
    frame.tiltDegrees -= 13.0f * std::sin(pi * progress);
  } else if (name == "hop") {
    frame.hopHeight = 34.0f * 4.0f * progress * (1.0f - progress);
  } else if (name == "tap") {
    const float step = std::sin(2.0f * pi * 3.0f * progress);
    frame.leftFootLift = 12.0f * std::max(0.0f, step);
    frame.rightFootLift = 12.0f * std::max(0.0f, -step);
  } else if (name == "shake") {
    frame.tiltDegrees += 7.0f * std::sin(2.0f * pi * 2.5f * progress) * (1.0f - progress);
  }
  return frame;
}
