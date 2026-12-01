#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

struct Recording {
  std::vector<int16_t> samples;
  DWORD samplesPerSecond = 0;

  int milliseconds() const {
    return static_cast<int>(samples.size() * 1000 / samplesPerSecond);
  }
};

inline constexpr int recordedVolume = 100;
inline constexpr int loudestVolume = 200;

Recording loadRecording(const std::wstring& path);
void saveRecording(const std::wstring& path, const Recording& recording);

// Galena's own loudness: 100 leaves the recording as it is, lower is quieter down to silence at 0, higher is louder up to
// four times at 200, held under full scale by a limiter.
class Voicing {
 public:
  void render(const Recording& recording, size_t first, size_t count, int volume, int16_t* out);

 private:
  double envelope = 1.0;
};

Recording voiced(const Recording& recording, int volume);

// A line plays on the default output. When that changes, or the device in use stops answering, the line moves to the
// default output and carries on from where it was heard to.
class SpeechPlayer {
 public:
  SpeechPlayer(bool silent, int volume);
  ~SpeechPlayer();
  SpeechPlayer(const SpeechPlayer&) = delete;
  SpeechPlayer& operator=(const SpeechPlayer&) = delete;

  void start(Recording next);
  void stop();
  bool playing() const;
  float level();
  void setVolume(int next);
  std::optional<std::string> takeFailure();

 private:
  struct Block {
    WAVEHDR header{};
    std::vector<int16_t> samples;
    bool queued = false;
  };

  class OutputWatch;

  void serve();
  MMRESULT open();
  void move();
  void lose();
  void feed();
  void closeDevice();
  void close();
  size_t heard();

  bool silent;
  std::atomic<int> volume;
  Recording recording;
  Voicing voicing;
  size_t fed = 0;
  size_t origin = 0;
  size_t reached = 0;
  bool lost = false;
  std::chrono::steady_clock::time_point lostAt;
  std::array<Block, 4> blocks;
  HWAVEOUT device = nullptr;
  HANDLE blockDone;
  std::atomic<bool> ending{false};
  std::atomic<bool> outputChanged{false};
  std::optional<std::string> failure;
  mutable std::mutex lock;
  Microsoft::WRL::ComPtr<IMMDeviceEnumerator> outputs;
  Microsoft::WRL::ComPtr<IMMNotificationClient> watch;
  std::thread feeder;
};
