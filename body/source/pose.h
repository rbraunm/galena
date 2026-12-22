#pragma once

#include <random>
#include <string>
#include <string_view>

#include "offers.h"
#include "pets.h"
#include "usage.h"

struct MoodPose {
  const char* name;
  float tiltDegrees;
  float crouch;
  float eyeOpen;
  float eyeSize;
  float gazeX;
  float gazeY;
  float mouthCurve;
  float bobsPerSecond;
  float bobHeight;
};

struct Gesture {
  const char* name;
  float seconds;
};

struct Link {
  const char* name;
  unsigned int lightColor;
  bool pulses;
};

struct Frame {
  const Link* link = nullptr;
  float seconds = 0.0f;
  float tiltDegrees = 0.0f;
  float headDrop = 0.0f;
  float hopHeight = 0.0f;
  float leftFootLift = 0.0f;
  float rightFootLift = 0.0f;
  float eyeOpen = 1.0f;
  float eyeSize = 1.0f;
  float gazeX = 0.0f;
  float gazeY = 0.0f;
  float mouthCurve = 0.0f;
  float mouthLevel = 0.0f;
  bool powerButton = false;
  bool question = false;
  int volume = 100;
  float knobShown = 0.0f;
  UsageLights usage;
  Pets pets;
  Offers offers;
};

const MoodPose* findMood(std::string_view name);
const MoodPose& dormantPose();
const Gesture* findGesture(std::string_view name);
const Link* findLink(std::string_view name);
std::string moodNames();
std::string gestureNames();
std::string linkNames();
Frame stillFrame(const MoodPose& mood, float seconds, float mouthLevel);

class Animator {
 public:
  explicit Animator(const MoodPose& startMood);
  void setMood(const MoodPose& nextMood);
  void setAwake(bool nowAwake);
  void startGesture(const Gesture& nextGesture);
  Frame advance(float elapsedSeconds, float speechLevel);

 private:
  void advanceBlink(float elapsedSeconds);
  void advanceGlance(float elapsedSeconds);
  float between(float low, float high);

  const MoodPose* mood;
  bool awake = true;
  const Gesture* gesture = nullptr;
  float gestureSeconds = 0.0f;
  float seconds = 0.0f;
  float bobPhase = 0.0f;
  float tiltDegrees;
  float crouch;
  float eyeOpen;
  float eyeSize;
  float gazeX;
  float gazeY;
  float mouthCurve;
  float bobHeight;
  float mouthLevel = 0.0f;
  float secondsUntilBlink = 3.0f;
  float blinkSeconds = -1.0f;
  float secondsUntilGlance = 5.0f;
  float glanceTargetX = 0.0f;
  float glanceTargetY = 0.0f;
  float glanceX = 0.0f;
  float glanceY = 0.0f;
  std::mt19937 random{std::random_device{}()};
};
