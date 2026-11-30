#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <windows.h>
#include <mmsystem.h>

struct Recording {
  std::vector<int16_t> samples;
  DWORD samplesPerSecond = 0;

  int milliseconds() const {
    return static_cast<int>(samples.size() * 1000 / samplesPerSecond);
  }
};

Recording loadRecording(const std::wstring& path);

class SpeechPlayer {
 public:
  explicit SpeechPlayer(bool silent);
  ~SpeechPlayer();
  SpeechPlayer(const SpeechPlayer&) = delete;
  SpeechPlayer& operator=(const SpeechPlayer&) = delete;

  void start(Recording next);
  void stop();
  bool playing() const;
  float level() const;

 private:
  bool silent;
  Recording recording;
  std::vector<int16_t> silence;
  HWAVEOUT device = nullptr;
  WAVEHDR header{};
};
