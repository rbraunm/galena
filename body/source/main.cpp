#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

#include <windows.h>
#include <shellapi.h>

#include "character.h"
#include "commandPipe.h"
#include "failure.h"
#include "journal.h"
#include "place.h"
#include "pose.h"
#include "session.h"
#include "speech.h"
#include "surface.h"
#include "text.h"

namespace {

constexpr UINT_PTR frameTimer = 1;
constexpr UINT quitMenuItem = 1;
constexpr UINT loginMenuItem = 2;
const wchar_t* const windowClassName = L"galenaBody";

struct Options {
  std::wstring pipeName = L"galena";
  bool silent = false;
  bool hidden = false;
  bool diagnostic = false;
  float scale = 0.6f;
  std::wstring placePath;
  std::wstring settingsPath;
  std::wstring renderPath;
  std::string renderMood = "neutral";
  std::string renderLink = "ready";
  bool renderAsleep = false;
  bool renderButton = false;
  float renderLevel = 0.0f;
  float renderSeconds = 0.0f;
};

float numberOption(const std::wstring& name, const std::wstring& value, float lowest, float highest) {
  size_t used = 0;
  float number = 0.0f;
  try {
    number = std::stof(value, &used);
  } catch (const std::exception&) {
    used = 0;
  }
  if (used != value.size() || used == 0 || number < lowest || number > highest) {
    throw std::runtime_error(narrow(name) + " takes a number from " + std::to_string(lowest) + " to " + std::to_string(highest));
  }
  return number;
}

Options parseOptions() {
  int count = 0;
  LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
  if (arguments == nullptr) {
    throw windowsFailure("read the command line");
  }
  Options options;
  for (int index = 1; index < count; ++index) {
    const std::wstring name = arguments[index];
    if (name == L"--silent") {
      options.silent = true;
      continue;
    }
    if (name == L"--hidden") {
      options.hidden = true;
      continue;
    }
    if (name == L"--diagnostic") {
      options.diagnostic = true;
      continue;
    }
    if (name == L"--asleep") {
      options.renderAsleep = true;
      continue;
    }
    if (name == L"--button") {
      options.renderButton = true;
      continue;
    }
    if (index + 1 >= count) {
      throw std::runtime_error("unknown option or missing value: " + narrow(name));
    }
    const std::wstring value = arguments[++index];
    if (name == L"--pipe") {
      options.pipeName = value;
    } else if (name == L"--place") {
      options.placePath = value;
    } else if (name == L"--settings") {
      options.settingsPath = value;
    } else if (name == L"--scale") {
      options.scale = numberOption(name, value, 0.2f, 3.0f);
    } else if (name == L"--render") {
      options.renderPath = value;
    } else if (name == L"--mood") {
      options.renderMood = narrow(value);
    } else if (name == L"--link") {
      options.renderLink = narrow(value);
    } else if (name == L"--level") {
      options.renderLevel = numberOption(name, value, 0.0f, 1.0f);
    } else if (name == L"--seconds") {
      options.renderSeconds = numberOption(name, value, 0.0f, 86400.0f);
    } else {
      throw std::runtime_error("unknown option: " + narrow(name));
    }
  }
  LocalFree(arguments);
  return options;
}

const MoodPose& requireMood(const std::string& name) {
  const MoodPose* mood = findMood(name);
  if (mood == nullptr) {
    throw std::runtime_error("unknown mood \"" + name + "\"; known: " + moodNames());
  }
  return *mood;
}

const Link& requireLink(const std::string& name) {
  const Link* link = findLink(name);
  if (link == nullptr) {
    throw std::runtime_error("unknown link \"" + name + "\"; known: " + linkNames());
  }
  return *link;
}

POINT wholeNumberPair(const std::string& text) {
  size_t used = 0;
  size_t usedAfter = 0;
  long x = 0;
  long y = 0;
  try {
    x = std::stol(text, &used);
    y = std::stol(text.substr(used), &usedAfter);
  } catch (const std::exception&) {
    used = text.size() + 1;
  }
  if (used + usedAfter != text.size()) {
    throw std::runtime_error("move takes two whole numbers, the left and top of the body on the desktop");
  }
  return POINT{x, y};
}

int pixels(float canvasLength, float scale) {
  return static_cast<int>(std::lround(canvasLength * scale));
}

class Body {
 public:
  Body(const Options& chosen, HINSTANCE instance)
    : options(chosen), pixelScale(chosen.scale * static_cast<float>(GetDpiForSystem()) / 96.0f),
      width(pixels(canvasWidth, pixelScale)), height(pixels(canvasHeight, pixelScale)), surface(width, height),
      restingMood(&requireMood("neutral")), link(&requireLink("down")), animator(*restingMood), player(chosen.silent) {
    if (options.placePath.empty()) {
      options.placePath = (localFolder() / L"place.txt").wstring();
    }
    if (options.settingsPath.empty()) {
      options.settingsPath = (localFolder() / L"settings.txt").wstring();
    }
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = route;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_HAND);
    windowClass.lpszClassName = windowClassName;
    if (RegisterClassExW(&windowClass) == 0) {
      throw windowsFailure("register the window class");
    }
    position = startingCorner();
    POINT kept{};
    if (readPlace(options.placePath, kept) && onAScreen(kept)) {
      position = kept;
    }
    window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, windowClassName, L"Galena",
      WS_POPUP, position.x, position.y, width, height, nullptr, nullptr, instance, this);
    if (window == nullptr) {
      throw windowsFailure("create the window");
    }
  }

  int run() {
    const std::optional<SessionSettings> settings = readSessionSettings(options.settingsPath);
    if (options.diagnostic && !settings) {
      throw std::runtime_error("there is no session to show: " + narrow(options.settingsPath) + " does not exist");
    }
    const HANDLE pipe = createCommandPipe(options.pipeName);
    std::thread(serveCommands, pipe, window).detach();
    lastTick = std::chrono::steady_clock::now();
    tick();
    if (!options.hidden) {
      ShowWindow(window, SW_SHOWNOACTIVATE);
    }
    if (SetTimer(window, frameTimer, 16, nullptr) == 0) {
      throw windowsFailure("start the frame timer");
    }
    if (settings) {
      journal.emplace(settings->state / L"logs");
      journal->write("INFO", "Galena started; it keeps the Claude session in " + narrow(settings->home.wstring()));
      keeper = std::make_unique<SessionKeeper>(*settings, options.diagnostic, window, *journal);
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    return exitCode;
  }

 private:
  struct Utterance {
    Recording recording;
    const MoodPose* mood;
  };

  static LRESULT CALLBACK route(HWND target, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
      const auto* creation = reinterpret_cast<CREATESTRUCTW*>(lParam);
      SetWindowLongPtrW(target, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
    }
    auto* body = reinterpret_cast<Body*>(GetWindowLongPtrW(target, GWLP_USERDATA));
    if (body == nullptr) {
      return DefWindowProcW(target, message, wParam, lParam);
    }
    return body->handle(target, message, wParam, lParam);
  }

  LRESULT handle(HWND target, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
      case commandMessage: {
        auto* exchange = reinterpret_cast<Exchange*>(lParam);
        try {
          exchange->reply = answer(exchange->line);
        } catch (const std::exception& error) {
          exchange->reply = std::string("error ") + error.what();
        }
        return 1;
      }
      case linkMessage:
        link = &requireLink(reinterpret_cast<const char*>(lParam));
        return 0;
      case buttonMessage:
        wantsPress = wParam != 0;
        return 0;
      case lineMessage: {
        const std::unique_ptr<std::wstring> recording(reinterpret_cast<std::wstring*>(lParam));
        sayRecordedLine(*recording);
        return 0;
      }
      case WM_TIMER:
        tick();
        return 0;
      case WM_LBUTTONDOWN: {
        if (onPowerButton(lParam)) {
          pressing = true;
          SetCapture(target);
          return 0;
        }
        POINT cursor{};
        GetCursorPos(&cursor);
        grabOffset = POINT{cursor.x - position.x, cursor.y - position.y};
        dragging = true;
        SetCapture(target);
        return 0;
      }
      case WM_MOUSEMOVE:
        if (dragging) {
          POINT cursor{};
          GetCursorPos(&cursor);
          position = POINT{cursor.x - grabOffset.x, cursor.y - grabOffset.y};
        }
        return 0;
      case WM_LBUTTONUP:
        if (dragging) {
          writePlace(options.placePath, position);
        }
        if (pressing && onPowerButton(lParam)) {
          keeper->press();
        }
        ReleaseCapture();
        return 0;
      case WM_CAPTURECHANGED:
        dragging = false;
        pressing = false;
        return 0;
      case WM_RBUTTONUP:
        showMenu();
        return 0;
      case WM_DISPLAYCHANGE:
        if (!onAScreen(position)) {
          position = startingCorner();
          writePlace(options.placePath, position);
        }
        return 0;
      case WM_DESTROY:
        KillTimer(target, frameTimer);
        player.stop();
        keeper.reset();
        PostQuitMessage(0);
        return 0;
      default:
        return DefWindowProcW(target, message, wParam, lParam);
    }
  }

  POINT startingCorner() const {
    RECT workArea{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0)) {
      throw windowsFailure("read the desktop's work area");
    }
    return POINT{workArea.right - width - 24, workArea.bottom - height - 4};
  }

  bool onPowerButton(LPARAM clientPoint) const {
    const float x = static_cast<float>(static_cast<short>(LOWORD(clientPoint))) - buttonPoint.x;
    const float y = static_cast<float>(static_cast<short>(HIWORD(clientPoint))) - buttonPoint.y;
    const float reach = powerButtonReach * pixelScale;
    return wantsPress && keeper && x * x + y * y <= reach * reach;
  }

  bool onAScreen(POINT place) const {
    return MonitorFromPoint(POINT{place.x + width / 2, place.y + height / 2}, MONITOR_DEFAULTTONULL) != nullptr;
  }

  // Closing the body leaves the Claude session running for the next body to pick up; shutting down ends both.
  void shutDown() {
    if (keeper) {
      keeper->stop(true);
    }
    DestroyWindow(window);
  }

  void showMenu() {
    const HMENU menu = CreatePopupMenu();
    if (keeper && std::string_view(link->name) == "login") {
      AppendMenuW(menu, MF_STRING, loginMenuItem, L"Log in to Claude");
    }
    AppendMenuW(menu, MF_STRING, quitMenuItem, L"Quit Galena");
    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(window);
    const BOOL chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, cursor.x, cursor.y, 0, window, nullptr);
    DestroyMenu(menu);
    if (chosen == static_cast<BOOL>(loginMenuItem)) {
      keeper->press();
    } else if (chosen == static_cast<BOOL>(quitMenuItem)) {
      shutDown();
    }
  }

  void sayRecordedLine(const std::wstring& recording) {
    try {
      if (!std::filesystem::exists(recording)) {
        throw std::runtime_error("there is no recording at " + narrow(recording));
      }
      queue.push_back(Utterance{loadRecording(recording), &requireMood("worried")});
      if (!speaking) {
        startNextUtterance();
      }
      journal->write("INFO", "said the recorded line " + narrow(std::filesystem::path(recording).filename().wstring()));
    } catch (const std::exception& error) {
      journal->write("WARN", std::string("a line was not said: ") + error.what());
    }
  }

  std::string answer(const std::string& line) {
    const size_t space = line.find(" ");
    const std::string verb = line.substr(0, space);
    const std::string rest = space == std::string::npos ? std::string() : line.substr(space + 1);
    if (verb == "vocabulary" && rest.empty()) {
      return "ok moods=" + moodNames() + " gestures=" + gestureNames();
    }
    if (verb == "status" && rest.empty()) {
      return std::string("ok mood=") + restingMood->name + " speaking=" + (speaking ? "1" : "0") + " queued="
        + std::to_string(queue.size());
    }
    if (verb == "link" && rest.empty()) {
      return std::string("ok ") + link->name;
    }
    if (verb == "button" && rest.empty()) {
      return wantsPress ? "ok shown" : "ok hidden";
    }
    if (verb == "press" && rest.empty()) {
      if (!wantsPress || !keeper) {
        throw std::runtime_error("there is no power button to press");
      }
      keeper->press();
      return "ok";
    }
    if (verb == "mood") {
      restingMood = &requireMood(rest);
      return "ok";
    }
    if (verb == "gesture") {
      const Gesture* gesture = findGesture(rest);
      if (gesture == nullptr) {
        throw std::runtime_error("unknown gesture \"" + rest + "\"; known: " + gestureNames());
      }
      animator.startGesture(*gesture);
      return "ok";
    }
    if (verb == "say") {
      const size_t split = rest.find(" ");
      if (split == std::string::npos || split + 1 >= rest.size()) {
        throw std::runtime_error("say takes a mood and a recording's path");
      }
      const MoodPose& mood = requireMood(rest.substr(0, split));
      Utterance utterance{loadRecording(widen(rest.substr(split + 1))), &mood};
      const int milliseconds = utterance.recording.milliseconds();
      queue.push_back(std::move(utterance));
      if (!speaking) {
        startNextUtterance();
      }
      return "ok " + std::to_string(milliseconds);
    }
    if (verb == "where" && rest.empty()) {
      return "ok " + std::to_string(position.x) + " " + std::to_string(position.y);
    }
    if (verb == "move") {
      position = wholeNumberPair(rest);
      writePlace(options.placePath, position);
      return "ok";
    }
    if (verb == "stop" && rest.empty()) {
      queue.clear();
      player.stop();
      speaking = false;
      return "ok";
    }
    if (verb == "quit" && rest.empty()) {
      PostMessageW(window, WM_CLOSE, 0, 0);
      return "ok";
    }
    if (verb == "shutdown" && rest.empty()) {
      if (keeper) {
        keeper->stop(true);
      }
      PostMessageW(window, WM_CLOSE, 0, 0);
      return "ok";
    }
    throw std::runtime_error("unknown command \"" + line + "\"");
  }

  void startNextUtterance() {
    Utterance next = std::move(queue.front());
    queue.pop_front();
    player.start(std::move(next.recording));
    animator.setMood(*next.mood);
    speaking = true;
  }

  void tick() {
    try {
      const auto now = std::chrono::steady_clock::now();
      const float elapsed = std::min(std::chrono::duration<float>(now - lastTick).count(), 0.1f);
      lastTick = now;
      if (speaking && !player.playing()) {
        player.stop();
        speaking = false;
      }
      if (!speaking && !queue.empty()) {
        try {
          startNextUtterance();
        } catch (const std::exception& error) {
          std::fprintf(stderr, "galena: a queued line was dropped: %s\n", error.what());
        }
      }
      if (!speaking) {
        animator.setMood(*restingMood);
      }
      animator.setAwake(speaking || std::string_view(link->name) == "ready");
      Frame frame = animator.advance(elapsed, speaking ? player.level() : 0.0f);
      frame.link = link;
      frame.powerButton = wantsPress;
      buttonPoint = powerButtonPoint(frame, pixelScale);
      surface.draw(frame, pixelScale);
      if (!options.hidden) {
        surface.present(window, position);
      }
    } catch (const std::exception& error) {
      std::fprintf(stderr, "galena: %s\n", error.what());
      exitCode = 1;
      DestroyWindow(window);
    }
  }

  Options options;
  float pixelScale;
  int width;
  int height;
  Surface surface;
  const MoodPose* restingMood;
  const Link* link;
  Animator animator;
  SpeechPlayer player;
  std::deque<Utterance> queue;
  bool speaking = false;
  bool dragging = false;
  bool pressing = false;
  bool wantsPress = false;
  D2D1_POINT_2F buttonPoint{};
  HWND window = nullptr;
  POINT position{};
  POINT grabOffset{};
  std::chrono::steady_clock::time_point lastTick;
  int exitCode = 0;
  std::optional<Journal> journal;
  std::unique_ptr<SessionKeeper> keeper;
};

void renderStill(const Options& options) {
  const MoodPose& mood = options.renderAsleep ? dormantPose() : requireMood(options.renderMood);
  Surface surface(pixels(canvasWidth, options.scale), pixels(canvasHeight, options.scale));
  Frame frame = stillFrame(mood, options.renderSeconds, options.renderLevel);
  frame.link = &requireLink(options.renderLink);
  frame.powerButton = options.renderButton;
  surface.draw(frame, options.scale);
  surface.savePNG(options.renderPath);
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  bool showFailure = true;
  try {
    const Options options = parseOptions();
    showFailure = !options.hidden && options.renderPath.empty();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "start COM");
    if (!options.renderPath.empty()) {
      renderStill(options);
      return 0;
    }
    Body body(options, instance);
    return body.run();
  } catch (const std::exception& error) {
    std::fprintf(stderr, "galena: %s\n", error.what());
    if (showFailure) {
      MessageBoxA(nullptr, error.what(), "Galena", MB_ICONERROR);
    }
    return 1;
  }
}
