#include "speech.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

#include <wrl/implements.h>

#include "failure.h"
#include "text.h"

namespace {

constexpr size_t largestRecordingBytes = 64 * 1024 * 1024;
constexpr DWORD blocksPerSecond = 20;
constexpr DWORD limiterLookaheadMilliseconds = 2;
constexpr double limiterReleaseMilliseconds = 80.0;
constexpr double fullScale = 32767.0;
constexpr DWORD moveRetryMilliseconds = 250;
constexpr std::chrono::seconds moveLimit{5};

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

void saveRecording(const std::wstring& path, const Recording& recording) {
  const uint32_t dataBytes = static_cast<uint32_t>(recording.samples.size() * 2);
  std::string header = "RIFF";
  const auto number = [&header](uint32_t value, size_t width) {
    for (size_t index = 0; index < width; ++index) {
      header += static_cast<char>((value >> (8 * index)) & 0xff);
    }
  };
  number(36 + dataBytes, 4);
  header += "WAVEfmt ";
  number(16, 4);
  number(WAVE_FORMAT_PCM, 2);
  number(1, 2);
  number(recording.samplesPerSecond, 4);
  number(recording.samplesPerSecond * 2, 4);
  number(2, 2);
  number(16, 2);
  header += "data";
  number(dataBytes, 4);
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.write(header.data(), static_cast<std::streamsize>(header.size()));
  file.write(reinterpret_cast<const char*>(recording.samples.data()), dataBytes);
  if (!file) {
    throw std::runtime_error("the recording cannot be written to " + narrow(path));
  }
}

// Above 100 the gain can push a sample past full scale. Rather than clip, the gain dips ahead of each such peak, reaching
// exactly what the peak allows on it, and comes back over the release.
void Voicing::render(const Recording& recording, size_t first, size_t count, int volume, int16_t* out) {
  const std::vector<int16_t>& samples = recording.samples;
  if (volume == recordedVolume) {
    std::copy_n(samples.begin() + static_cast<std::ptrdiff_t>(first), count, out);
    envelope = 1.0;
    return;
  }
  const double share = static_cast<double>(volume) / recordedVolume;
  const double gain = share * share;
  if (gain < 1.0) {
    for (size_t index = 0; index < count; ++index) {
      out[index] = static_cast<int16_t>(std::lround(samples[first + index] * gain));
    }
    envelope = 1.0;
    return;
  }
  const size_t lookahead = std::max<size_t>(1, recording.samplesPerSecond * limiterLookaheadMilliseconds / 1000);
  const double release = 1.0 - std::exp(-1000.0 / (recording.samplesPerSecond * limiterReleaseMilliseconds));
  for (size_t index = 0; index < count; ++index) {
    const size_t at = first + index;
    const size_t last = std::min(at + lookahead, samples.size() - 1);
    double allowed = 1.0;
    for (size_t ahead = at; ahead <= last; ++ahead) {
      const double peak = std::abs(static_cast<double>(samples[ahead])) * gain;
      if (peak > fullScale) {
        const double needed = fullScale / peak;
        const double distance = static_cast<double>(ahead - at) / static_cast<double>(lookahead + 1);
        allowed = std::min(allowed, needed + (1.0 - needed) * distance);
      }
    }
    envelope = std::min(allowed, envelope + (1.0 - envelope) * release);
    out[index] = static_cast<int16_t>(std::lround(samples[at] * gain * envelope));
  }
}

Recording voiced(const Recording& recording, int volume) {
  Recording result{std::vector<int16_t>(recording.samples.size()), recording.samplesPerSecond};
  Voicing().render(recording, 0, recording.samples.size(), volume, result.samples.data());
  return result;
}

// Windows calls this on a thread of its own, where the audio output must not be touched: it only wakes the feeder.
class SpeechPlayer::OutputWatch : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMMNotificationClient> {
 public:
  explicit OutputWatch(SpeechPlayer& watched) : player(watched) {}

  IFACEMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
    if (flow == eRender && role == eConsole) {
      player.outputChanged = true;
      SetEvent(player.blockDone);
    }
    return S_OK;
  }

  IFACEMETHODIMP OnDeviceAdded(LPCWSTR) override {
    return S_OK;
  }

  IFACEMETHODIMP OnDeviceRemoved(LPCWSTR) override {
    return S_OK;
  }

  IFACEMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override {
    return S_OK;
  }

  IFACEMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
    return S_OK;
  }

 private:
  SpeechPlayer& player;
};

SpeechPlayer::SpeechPlayer(bool playSilence, int startVolume)
  : silent(playSilence), volume(startVolume), blockDone(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
  if (blockDone == nullptr) {
    throw windowsFailure("create the audio output's event");
  }
  check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&outputs)),
    "list the audio outputs");
  watch = Microsoft::WRL::Make<OutputWatch>(*this);
  check(outputs->RegisterEndpointNotificationCallback(watch.Get()), "watch for a change of audio output");
  feeder = std::thread(&SpeechPlayer::serve, this);
}

SpeechPlayer::~SpeechPlayer() {
  outputs->UnregisterEndpointNotificationCallback(watch.Get());
  stop();
  ending = true;
  SetEvent(blockDone);
  feeder.join();
  CloseHandle(blockDone);
}

void SpeechPlayer::start(Recording next) {
  std::lock_guard guard(lock);
  close();
  recording = std::move(next);
  for (Block& block : blocks) {
    block.samples.resize(recording.samplesPerSecond / blocksPerSecond);
  }
  const MMRESULT opened = open();
  if (opened != MMSYSERR_NOERROR) {
    recording = {};
    throw std::runtime_error("no audio output accepted the recording (waveOutOpen " + std::to_string(opened) + ")");
  }
  feed();
  if (lost) {
    close();
    throw std::runtime_error("the audio output refused the recording");
  }
}

void SpeechPlayer::stop() {
  std::lock_guard guard(lock);
  close();
}

MMRESULT SpeechPlayer::open() {
  voicing = Voicing();
  WAVEFORMATEX format{};
  format.wFormatTag = WAVE_FORMAT_PCM;
  format.nChannels = 1;
  format.nSamplesPerSec = recording.samplesPerSecond;
  format.wBitsPerSample = 16;
  format.nBlockAlign = 2;
  format.nAvgBytesPerSec = recording.samplesPerSecond * 2;
  const MMRESULT opened = waveOutOpen(&device, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(blockDone), 0, CALLBACK_EVENT);
  if (opened != MMSYSERR_NOERROR) {
    device = nullptr;
  }
  return opened;
}

void SpeechPlayer::lose() {
  if (!lost) {
    lost = true;
    lostAt = std::chrono::steady_clock::now();
  }
}

// A switch can leave a moment with no output to open, so opening is tried again until the limit.
void SpeechPlayer::move() {
  if (!lost) {
    heard();
    lose();
  }
  closeDevice();
  const MMRESULT opened = open();
  if (opened == MMSYSERR_NOERROR) {
    lost = false;
    origin = reached;
    fed = reached;
    feed();
  } else if (std::chrono::steady_clock::now() - lostAt >= moveLimit) {
    failure = "no audio output took the line over (waveOutOpen " + std::to_string(opened) + ")";
    close();
  }
}

void SpeechPlayer::closeDevice() {
  if (device == nullptr) {
    return;
  }
  waveOutReset(device);
  for (Block& block : blocks) {
    if (block.queued) {
      waveOutUnprepareHeader(device, &block.header, sizeof(block.header));
      block.queued = false;
    }
  }
  waveOutClose(device);
  device = nullptr;
}

void SpeechPlayer::close() {
  closeDevice();
  recording = {};
  fed = 0;
  origin = 0;
  reached = 0;
  lost = false;
}

// Blocks are made as they are queued, a few ahead of the device, so a new volume is heard within that much sound.
// Silence of the same length keeps the device's clock, which the mouth follows, without sound.
void SpeechPlayer::feed() {
  for (Block& block : blocks) {
    if (block.queued && (block.header.dwFlags & WHDR_DONE) != 0) {
      waveOutUnprepareHeader(device, &block.header, sizeof(block.header));
      block.queued = false;
    }
  }
  for (Block& block : blocks) {
    if (block.queued || fed >= recording.samples.size()) {
      continue;
    }
    const size_t count = std::min(block.samples.size(), recording.samples.size() - fed);
    if (silent) {
      std::fill_n(block.samples.begin(), count, int16_t{0});
    } else {
      voicing.render(recording, fed, count, volume.load(), block.samples.data());
    }
    block.header = {};
    block.header.lpData = reinterpret_cast<LPSTR>(block.samples.data());
    block.header.dwBufferLength = static_cast<DWORD>(count * 2);
    MMRESULT written = waveOutPrepareHeader(device, &block.header, sizeof(block.header));
    if (written == MMSYSERR_NOERROR) {
      written = waveOutWrite(device, &block.header, sizeof(block.header));
      if (written != MMSYSERR_NOERROR) {
        waveOutUnprepareHeader(device, &block.header, sizeof(block.header));
      }
    }
    if (written != MMSYSERR_NOERROR) {
      lose();
      return;
    }
    block.queued = true;
    fed += count;
  }
}

void SpeechPlayer::serve() {
  DWORD wait = INFINITE;
  while (true) {
    WaitForSingleObject(blockDone, wait);
    if (ending) {
      return;
    }
    std::lock_guard guard(lock);
    const bool changed = outputChanged.exchange(false);
    if (!recording.samples.empty()) {
      if (changed || lost) {
        move();
      } else {
        feed();
      }
    }
    wait = lost ? moveRetryMilliseconds : INFINITE;
  }
}

bool SpeechPlayer::playing() const {
  std::lock_guard guard(lock);
  if (recording.samples.empty()) {
    return false;
  }
  if (lost || fed < recording.samples.size()) {
    return true;
  }
  return std::any_of(blocks.begin(), blocks.end(),
    [](const Block& block) { return block.queued && (block.header.dwFlags & WHDR_DONE) == 0; });
}

void SpeechPlayer::setVolume(int next) {
  volume = next;
}

std::optional<std::string> SpeechPlayer::takeFailure() {
  std::lock_guard guard(lock);
  std::optional<std::string> taken = std::move(failure);
  failure.reset();
  return taken;
}

// How far into the recording has been heard. A device that cannot say is lost, and the feeder moves the line.
size_t SpeechPlayer::heard() {
  MMTIME time{};
  time.wType = TIME_SAMPLES;
  if (waveOutGetPosition(device, &time, sizeof(time)) != MMSYSERR_NOERROR) {
    lose();
    SetEvent(blockDone);
    return reached;
  }
  size_t position = 0;
  if (time.wType == TIME_SAMPLES) {
    position = time.u.sample;
  } else if (time.wType == TIME_BYTES) {
    position = time.u.cb / 2;
  } else {
    throw std::runtime_error("the audio output reports its position in a unit the mouth cannot follow");
  }
  reached = std::min(origin + position, recording.samples.size());
  return reached;
}

float SpeechPlayer::level() {
  std::lock_guard guard(lock);
  if (device == nullptr || lost) {
    return 0.0f;
  }
  const size_t first = heard();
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
