#include "speech.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace {

constexpr size_t largestRecordingBytes = 64 * 1024 * 1024;

uint32_t readNumber(const std::vector<char>& bytes, size_t offset, size_t width) {
  uint32_t value = 0;
  for (size_t index = 0; index < width; ++index) {
    value |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[offset + index])) << (8 * index);
  }
  return value;
}

bool hasTag(const std::vector<char>& bytes, size_t offset, const char* tag) {
  return std::memcmp(bytes.data() + offset, tag, 4) == 0;
}

}

Recording loadRecording(const std::wstring& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    throw std::runtime_error("the recording file cannot be opened");
  }
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (bytes.size() > largestRecordingBytes) {
    throw std::runtime_error("the recording is larger than 64 MB");
  }
  if (bytes.size() < 12 || !hasTag(bytes, 0, "RIFF") || !hasTag(bytes, 8, "WAVE")) {
    throw std::runtime_error("the recording is not a WAV file");
  }

  Recording recording;
  bool formatSeen = false;
  bool dataSeen = false;
  size_t offset = 12;
  while (offset + 8 <= bytes.size()) {
    const size_t length = readNumber(bytes, offset + 4, 4);
    const size_t body = offset + 8;
    if (length > bytes.size() - body) {
      throw std::runtime_error("the recording's WAV chunks run past the end of the file");
    }
    if (hasTag(bytes, offset, "fmt ")) {
      if (length < 16) {
        throw std::runtime_error("the recording's WAV format chunk is too short");
      }
      const uint32_t encoding = readNumber(bytes, body, 2);
      const uint32_t channels = readNumber(bytes, body + 2, 2);
      const uint32_t bitsPerSample = readNumber(bytes, body + 14, 2);
      recording.samplesPerSecond = readNumber(bytes, body + 4, 4);
      if (encoding != WAVE_FORMAT_PCM || channels != 1 || bitsPerSample != 16) {
        throw std::runtime_error("the recording must be 16-bit mono PCM; it is encoding " + std::to_string(encoding) + ", "
          + std::to_string(channels) + " channels, " + std::to_string(bitsPerSample) + " bits");
      }
      if (recording.samplesPerSecond < 8000 || recording.samplesPerSecond > 48000) {
        throw std::runtime_error("the recording's sample rate must be 8000 to 48000; it is "
          + std::to_string(recording.samplesPerSecond));
      }
      formatSeen = true;
    } else if (hasTag(bytes, offset, "data")) {
      recording.samples.resize(length / 2);
      std::memcpy(recording.samples.data(), bytes.data() + body, recording.samples.size() * 2);
      dataSeen = true;
    }
    offset = body + length + (length & 1);
  }
  if (!formatSeen || !dataSeen || recording.samples.empty()) {
    throw std::runtime_error("the recording has no sound in it");
  }
  return recording;
}

SpeechPlayer::SpeechPlayer(bool playSilence) : silent(playSilence) {}

SpeechPlayer::~SpeechPlayer() {
  stop();
}

void SpeechPlayer::start(Recording next) {
  stop();
  recording = std::move(next);
  WAVEFORMATEX format{};
  format.wFormatTag = WAVE_FORMAT_PCM;
  format.nChannels = 1;
  format.nSamplesPerSec = recording.samplesPerSecond;
  format.wBitsPerSample = 16;
  format.nBlockAlign = 2;
  format.nAvgBytesPerSec = recording.samplesPerSecond * 2;
  const MMRESULT opened = waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
  if (opened != MMSYSERR_NOERROR) {
    device = nullptr;
    throw std::runtime_error("no audio output accepted the recording (waveOutOpen " + std::to_string(opened) + ")");
  }
  // Silence of the same length keeps the device's clock, which the mouth follows, without sound.
  if (silent) {
    silence.assign(recording.samples.size(), 0);
  }
  std::vector<int16_t>& played = silent ? silence : recording.samples;
  header = {};
  header.lpData = reinterpret_cast<LPSTR>(played.data());
  header.dwBufferLength = static_cast<DWORD>(played.size() * 2);
  MMRESULT written = waveOutPrepareHeader(device, &header, sizeof(header));
  if (written == MMSYSERR_NOERROR) {
    written = waveOutWrite(device, &header, sizeof(header));
  }
  if (written != MMSYSERR_NOERROR) {
    stop();
    throw std::runtime_error("the audio output refused the recording (error " + std::to_string(written) + ")");
  }
}

void SpeechPlayer::stop() {
  if (device == nullptr) {
    return;
  }
  waveOutReset(device);
  waveOutUnprepareHeader(device, &header, sizeof(header));
  waveOutClose(device);
  device = nullptr;
  recording = {};
  silence.clear();
}

bool SpeechPlayer::playing() const {
  return device != nullptr && (header.dwFlags & WHDR_DONE) == 0;
}

float SpeechPlayer::level() const {
  MMTIME time{};
  time.wType = TIME_SAMPLES;
  if (waveOutGetPosition(device, &time, sizeof(time)) != MMSYSERR_NOERROR) {
    throw std::runtime_error("the audio output did not report its position");
  }
  size_t position = 0;
  if (time.wType == TIME_SAMPLES) {
    position = time.u.sample;
  } else if (time.wType == TIME_BYTES) {
    position = time.u.cb / 2;
  } else {
    throw std::runtime_error("the audio output reports its position in a unit the mouth cannot follow");
  }
  const size_t first = std::min(position, recording.samples.size());
  const size_t last = std::min(first + recording.samplesPerSecond / 40, recording.samples.size());
  if (first == last) {
    return 0.0f;
  }
  double squares = 0.0;
  for (size_t index = first; index < last; ++index) {
    const double sample = recording.samples[index] / 32768.0;
    squares += sample * sample;
  }
  const double loudness = std::sqrt(squares / static_cast<double>(last - first));
  return static_cast<float>(std::min(1.0, loudness * 5.5));
}
