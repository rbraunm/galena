#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <shellapi.h>

#include "character.h"
#include "commandPipe.h"
#include "failure.h"
#include "journal.h"
#include "place.h"
#include "pose.h"
#include "question.h"
#include "screen.h"
#include "session.h"
#include "settings.h"
#include "speech.h"
#include "surface.h"
#include "text.h"

namespace {

constexpr UINT quitMenuItem = 1;
constexpr UINT loginMenuItem = 2;
constexpr int volumePerWheelNotch = 5;
constexpr float volumePerDragPixel = 1.0f;
constexpr float knobLingerSeconds = 1.2f;
constexpr float usagePillFadeSeconds = 0.3f;
const wchar_t* const windowClassName = L"galenaBody";
const wchar_t* const claudeUsagePage = L"https://claude.ai/settings/usage";
constexpr float resetWantedSeconds = 30.0f;
constexpr float resetTakenSeconds = 180.0f;
constexpr float resetNewsSeconds = 15.0f;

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
  bool renderQuestion = false;
  float renderLevel = 0.0f;
  float renderSeconds = 0.0f;
  int volume = recordedVolume;
  bool renderTurning = false;
  UsageValues renderUsage;
  bool renderHover = false;
  bool renderPinned = false;
  PetValues renderPets;
  bool renderPetHover = false;
  std::optional<float> renderZoomies;
  std::optional<float> renderRewind;
  OfferValues renderOffers;
  std::optional<std::time_t> renderNow;
  bool renderOfferHover = false;
  std::optional<float> renderArriving;
  std::optional<float> renderOpening;
  std::wstring mixPath;
  std::wstring mixInto;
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

std::vector<std::wstring> commandLine() {
  int count = 0;
  LPWSTR* words = CommandLineToArgvW(GetCommandLineW(), &count);
  if (words == nullptr) {
    throw windowsFailure("read the command line");
  }
  std::vector<std::wstring> arguments(words, words + count);
  LocalFree(words);
  return arguments;
}

// A run that shows no window (hidden, or writing a picture or a recording) reports a failure on its error output only.
bool showsFailures(const std::vector<std::wstring>& arguments) {
  return std::none_of(arguments.begin(), arguments.end(),
    [](const std::wstring& word) { return word == L"--hidden" || word == L"--render" || word == L"--mix"; });
}

Options parseOptions(const std::vector<std::wstring>& arguments) {
  const int count = static_cast<int>(arguments.size());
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
    if (name == L"--question") {
      options.renderQuestion = true;
      continue;
    }
    if (name == L"--turning") {
      options.renderTurning = true;
      continue;
    }
    if (name == L"--hover") {
      options.renderHover = true;
      continue;
    }
    if (name == L"--pinned") {
      options.renderPinned = true;
      continue;
    }
    if (name == L"--petHover") {
      options.renderPetHover = true;
      continue;
    }
    if (name == L"--offerHover") {
      options.renderOfferHover = true;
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
    } else if (name == L"--volume") {
      options.volume = volumeNumber("--volume", narrow(value));
    } else if (name == L"--usageWeek") {
      options.renderUsage[usageIndex("week")] = usageValue("--usageWeek", narrow(value));
    } else if (name == L"--usageFable") {
      options.renderUsage[usageIndex("fable")] = usageValue("--usageFable", narrow(value));
    } else if (name == L"--petSession") {
      options.renderPets[petValueIndex("codexSession")] = usageValue("--petSession", narrow(value));
    } else if (name == L"--petWeek") {
      options.renderPets[petValueIndex("codexWeek")] = usageValue("--petWeek", narrow(value));
    } else if (name == L"--petVoice") {
      options.renderPets[petValueIndex("voice")] = usageValue("--petVoice", narrow(value));
    } else if (name == L"--zoomies") {
      options.renderZoomies = numberOption(name, value, 0.0f, zoomiesSeconds);
    } else if (name == L"--rewind") {
      options.renderRewind = numberOption(name, value, 0.0f, rewindSeconds);
    } else if (name == L"--claudeResets" || name == L"--codexResets" || name == L"--voiceResets" || name == L"--claudeBoost") {
      const std::size_t offered = offerIndex(narrow(name.substr(2)));
      options.renderOffers[offered] = offerValue(offered, narrow(name), narrow(value));
    } else if (name == L"--now") {
      options.renderNow = offerMoment("--now", narrow(value));
    } else if (name == L"--arriving") {
      options.renderArriving = numberOption(name, value, 0.0f, arrivalSeconds);
    } else if (name == L"--opening") {
      options.renderOpening = numberOption(name, value, 0.0f, openingSeconds);
    } else if (name == L"--mix") {
      options.mixPath = value;
    } else if (name == L"--into") {
      options.mixInto = value;
    } else {
      throw std::runtime_error("unknown option: " + narrow(name));
    }
  }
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

struct UsageReading {
  std::optional<int> percent;
  std::chrono::steady_clock::time_point setAt;
  float phase = 0.0f;
};

class Body {
 public:
  Body(const Options& chosen, HINSTANCE instance)
    : options(chosen), pixelScale(chosen.scale * static_cast<float>(GetDpiForSystem()) / 96.0f),
      width(pixels(canvasWidth, pixelScale)), height(pixels(canvasHeight, pixelScale)),
      restingMood(&requireMood("neutral")), link(&requireLink("down")), animator(*restingMood),
      player(chosen.silent, recordedVolume) {
    if (options.placePath.empty()) {
      options.placePath = (localFolder() / L"place.txt").wstring();
    }
    if (options.settingsPath.empty()) {
      options.settingsPath = (localFolder() / L"settings.txt").wstring();
    }
    settings = readSettings(options.settingsPath);
    volume = settings.volume;
    player.setVolume(volume);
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
    const std::optional<SessionSettings>& session = settings.session;
    if (options.diagnostic && !session) {
      throw std::runtime_error("there is no session to show: " + narrow(options.settingsPath) + " names no session");
    }
    const HANDLE pipe = createCommandPipe(options.pipeName);
    std::thread(serveCommands, pipe, window).detach();
    if (!options.hidden) {
      screen.emplace(window, width, height);
    }
    lastTick = std::chrono::steady_clock::now();
    tick();
    if (!options.hidden) {
      ShowWindow(window, SW_SHOWNOACTIVATE);
    }
    if (session) {
      journal.emplace(session->state / L"logs");
      journal->write("INFO", "Galena started; it keeps the Claude session in " + narrow(session->home.wstring()));
      keeper = std::make_unique<SessionKeeper>(*session, options.diagnostic, window, *journal);
    }
    return pace();
  }

 private:
  // Frames are drawn when the swap chain will take one, which is on the monitor's refresh, and no sooner than
  // framesPerSecond allows; a hidden body has no swap chain and keeps time by the timer alone. Messages are handled as
  // they come.
  int pace() {
    const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer == nullptr) {
      throw windowsFailure("create the frame timer");
    }
    const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
      std::chrono::duration<double>(1.0 / settings.framesPerSecond));
    auto due = std::chrono::steady_clock::now() + interval;
    for (;;) {
      const auto now = std::chrono::steady_clock::now();
      HANDLE awaited = nullptr;
      if (now < due) {
        LARGE_INTEGER relative{};
        relative.QuadPart = -std::max<long long>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(due - now).count() / 100);
        if (!SetWaitableTimer(timer, &relative, 0, nullptr, nullptr, FALSE)) {
          throw windowsFailure("set the frame timer");
        }
        awaited = timer;
      } else if (screen) {
        awaited = screen->frameReady();
      }
      const DWORD count = awaited == nullptr ? 0 : 1;
      const DWORD woke = MsgWaitForMultipleObjectsEx(count, &awaited, count == 0 ? 0 : INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
      if (woke == WAIT_FAILED) {
        throw windowsFailure("wait for the next frame");
      }
      const bool frameDue = count == 0 ? woke == WAIT_TIMEOUT : woke == WAIT_OBJECT_0 && awaited != timer;
      if (frameDue) {
        tick();
        due += interval;
        if (due < lastTick) {
          due = lastTick;
        }
      }
      MSG message{};
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
          CloseHandle(timer);
          return exitCode;
        }
        if ((questionWindow && IsDialogMessageW(questionWindow->handle(), &message))
            || (resetWindow && IsDialogMessageW(resetWindow->handle(), &message))) {
          continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
      }
    }
  }

  struct ResetUse {
    bool taken;
    std::chrono::steady_clock::time_point since;
  };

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
      case questionMessage:
        if (resetWindow && reinterpret_cast<HWND>(wParam) == resetWindow->handle()) {
          const bool confirmed = resetWindow->takeOutcome().starts_with("answered");
          resetWindow.reset();
          if (confirmed) {
            resetUse = ResetUse{false, std::chrono::steady_clock::now()};
          }
          note(confirmed ? "the Codex reset is to be used" : "the Codex reset was kept");
          return 0;
        }
        if (questionWindow) {
          std::string outcome = questionWindow->takeOutcome();
          SecretEntry entry = questionWindow->takeEntry();
          const std::optional<SecretTarget> savedTo = question->reveals() ? std::nullopt : question->secret;
          questionWindow.reset();
          question.reset();
          if (outcome.starts_with("answered") && savedTo) {
            saveAnswer(*savedTo, std::move(entry), std::move(outcome));
          } else {
            questionOutcome = std::move(outcome);
            note(questionOutcome == "cancelled" ? "the question was put off"
              : questionOutcome == "closed" ? "the revealed secret was closed" : "the question was answered");
          }
        }
        return 0;
      case secretSavedMessage:
        if (saving.joinable()) {
          saving.join();
          settleAnswer();
        }
        return 0;
      case secretReadMessage:
        if (revealing.joinable()) {
          revealing.join();
          settleReading();
        }
        return 0;
      case lineMessage: {
        const std::unique_ptr<std::wstring> recording(reinterpret_cast<std::wstring*>(lParam));
        sayRecordedLine(*recording);
        return 0;
      }
      case WM_LBUTTONDOWN: {
        POINT cursor{};
        GetCursorPos(&cursor);
        if (onPowerButton(lParam)) {
          pressing = true;
        } else if (onQuestionLetter(lParam)) {
          pressingQuestion = true;
        } else if (onKnob(lParam)) {
          turning = true;
          turnStartY = cursor.y;
          turnStartVolume = volume;
        } else {
          grabOffset = POINT{cursor.x - position.x, cursor.y - position.y};
          dragging = true;
          pressStart = cursor;
          pressedGift = giftToPress(lParam);
          draggedPastThreshold = !pressedGift && !onUsage(lParam);
        }
        SetCapture(target);
        return 0;
      }
      case WM_MOUSEMOVE: {
        POINT cursor{};
        GetCursorPos(&cursor);
        if (dragging && !draggedPastThreshold) {
          draggedPastThreshold = std::abs(cursor.x - pressStart.x) > GetSystemMetrics(SM_CXDRAG)
            || std::abs(cursor.y - pressStart.y) > GetSystemMetrics(SM_CYDRAG);
        }
        if (dragging && draggedPastThreshold) {
          position = POINT{cursor.x - grabOffset.x, cursor.y - grabOffset.y};
        }
        if (turning) {
          const float turned = static_cast<float>(turnStartY - cursor.y) * volumePerDragPixel;
          setVolume(std::clamp(turnStartVolume + static_cast<int>(std::lround(turned)), 0, loudestVolume));
        }
        if (!watchingLeave) {
          TRACKMOUSEEVENT leave{sizeof(leave), TME_LEAVE, target, 0};
          watchingLeave = TrackMouseEvent(&leave) != 0;
        }
        overKnob = onKnob(lParam);
        overUsage = !overKnob && onUsage(lParam);
        overCodexPet = onCodexPet(shownFrame, pixelScale, clientPoint(lParam));
        overVoicePet = onVoicePet(shownFrame, pixelScale, clientPoint(lParam));
        for (std::size_t index = 0; index < giftCount; ++index) {
          overGift[index] = onGift(shownFrame, pixelScale, clientPoint(lParam), index);
        }
        overBoost = !onQuestionLetter(lParam) && onBoostSign(shownFrame, pixelScale, clientPoint(lParam));
        return 0;
      }
      case WM_MOUSELEAVE:
        watchingLeave = false;
        overKnob = false;
        overUsage = false;
        overCodexPet = false;
        overVoicePet = false;
        overGift.fill(false);
        overBoost = false;
        return 0;
      case WM_MOUSEWHEEL: {
        const POINT onDesktop{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        if (!onKnob(MAKELPARAM(onDesktop.x - position.x, onDesktop.y - position.y))) {
          return DefWindowProcW(target, message, wParam, lParam);
        }
        wheelTurn += GET_WHEEL_DELTA_WPARAM(wParam);
        const int notches = wheelTurn / WHEEL_DELTA;
        wheelTurn -= notches * WHEEL_DELTA;
        if (notches != 0) {
          setVolume(std::clamp(volume + notches * volumePerWheelNotch, 0, loudestVolume));
          keepTurnedVolume();
        }
        return 0;
      }
      case WM_SETCURSOR: {
        POINT cursor{};
        GetCursorPos(&cursor);
        if (LOWORD(lParam) == HTCLIENT && !dragging && giftToPress(MAKELPARAM(cursor.x - position.x, cursor.y - position.y))) {
          SetCursor(LoadCursorW(nullptr, IDC_HAND));
          return TRUE;
        }
        if (LOWORD(lParam) == HTCLIENT && (turning || onKnob(MAKELPARAM(cursor.x - position.x, cursor.y - position.y)))) {
          SetCursor(LoadCursorW(nullptr, IDC_SIZENS));
          return TRUE;
        }
        return DefWindowProcW(target, message, wParam, lParam);
      }
      case WM_LBUTTONUP:
        if (dragging && !draggedPastThreshold && pressedGift) {
          try {
            unwrap(*pressedGift);
          } catch (const std::exception& error) {
            warn(std::string("the present did not open: ") + error.what());
          }
        } else if (dragging && !draggedPastThreshold) {
          usagePinned = !usagePinned;
        } else if (dragging) {
          writePlace(options.placePath, position);
        }
        if (pressing && onPowerButton(lParam)) {
          keeper->press();
        }
        if (pressingQuestion && onQuestionLetter(lParam)) {
          try {
            openQuestion();
          } catch (const std::exception& error) {
            warn(std::string("the question's window did not open: ") + error.what());
          }
        }
        ReleaseCapture();
        return 0;
      case WM_CAPTURECHANGED:
        if (turning) {
          turning = false;
          keepTurnedVolume();
        }
        dragging = false;
        pressing = false;
        pressingQuestion = false;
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
        questionWindow.reset();
        resetWindow.reset();
        if (saving.joinable()) {
          saving.join();
        }
        if (revealing.joinable()) {
          revealing.join();
        }
        wipe(savingOutcome);
        wipe(revealed);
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

  bool onQuestionLetter(LPARAM point) const {
    return questionWaiting() && onLetter(shownFrame, pixelScale, clientPoint(point));
  }

  // ElevenLabs' present has nothing to open: its reset is given by hand.
  std::optional<std::size_t> giftToPress(LPARAM point) const {
    if (onPowerButton(point) || onQuestionLetter(point) || onKnob(point)) {
      return std::nullopt;
    }
    for (const std::size_t index : {codexGift, claudeGift}) {
      if (onGift(shownFrame, pixelScale, clientPoint(point), index)) {
        return index;
      }
    }
    return std::nullopt;
  }

  // Claude's reset can only be used on claude.ai, so its present opens that page. Codex's is used by the tools, once the
  // person has confirmed it in the window.
  void unwrap(std::size_t index) {
    const std::time_t clock = std::time(nullptr);
    if (index == voiceGift) {
      throw std::runtime_error("the voice's present does not open");
    }
    if (openResets(offers[index], clock) == 0) {
      throw std::runtime_error(std::string("there is no present for ") + offerValueNames[index]);
    }
    if (index == claudeGift) {
      if (!options.hidden && reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", claudeUsagePage, nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
        throw windowsFailure("open Claude's usage page");
      }
      note("Claude's usage page was opened from its present");
      return;
    }
    if (resetUse) {
      throw std::runtime_error("the Codex reset is already being used");
    }
    if (resetWindow) {
      if (!options.hidden) {
        SetForegroundWindow(resetWindow->handle());
      }
      return;
    }
    const auto used = [this](const char* name) {
      const std::optional<int>& percent = petReadings[petValueIndex(name)].percent;
      return percent ? std::to_string(*percent) + "% used" : std::string("not known");
    };
    Question confirmation;
    confirmation.title = "Use a free Codex reset?";
    confirmation.detail = "It refills Codex's session (" + used("codexSession") + ") and week (" + used("codexWeek")
      + ") now. It cannot be undone.";
    const std::wstring end = soonestResetEnd(offers[index], clock);
    if (!end.empty()) {
      confirmation.detail += " The reset must be used by " + narrow(end) + ".";
    }
    confirmation.choices = {"Use the reset"};
    resetNews.clear();
    resetWindow = std::make_unique<QuestionWindow>(confirmation, SecretEntry{}, window, !options.hidden);
    note("the Codex present asks whether to use the reset");
  }

  void tellReset(const std::wstring& words) {
    resetUse.reset();
    resetNews = words;
    resetNewsAt = std::chrono::steady_clock::now();
  }

  // A confirmation nobody takes up soon is dropped, so that tools starting later cannot use a reset the person has given
  // up on.
  std::wstring resetWords(std::chrono::steady_clock::time_point now) {
    const auto since = [now](std::chrono::steady_clock::time_point start) { return std::chrono::duration<float>(now - start).count(); };
    if (resetUse && since(resetUse->since) > (resetUse->taken ? resetTakenSeconds : resetWantedSeconds)) {
      warn(resetUse->taken ? "the tools never told how the Codex reset went" : "no tools took up the Codex reset; it was not used");
      tellReset(resetUse->taken ? L"no word on the reset \u00b7 check Codex's usage" : L"not used \u00b7 Galena's tools did not answer");
    }
    if (resetUse) {
      return L"using the Codex reset";
    }
    if (!resetNews.empty() && since(resetNewsAt) > resetNewsSeconds) {
      resetNews.clear();
    }
    return resetNews;
  }

  bool questionWaiting() const {
    return question.has_value() && !questionWindow && !revealing.joinable();
  }

  // What a question reveals is read from OpenBao as soon as it is asked, away from the window's thread; the letter
  // shows once it has been read.
  void readRevealed() {
    std::vector<std::string> names;
    for (const QuestionField& field : question->fields) {
      names.push_back(field.name);
    }
    revealingFailure.clear();
    revealing = std::thread([this, target = *question->secret, names, notified = window]() {
      try {
        revealed = readSecret(target, names);
      } catch (const std::exception& error) {
        revealingFailure = error.what();
      }
      PostMessageW(notified, secretReadMessage, 0, 0);
    });
  }

  void settleReading() {
    if (revealingFailure.empty()) {
      note("the secret to reveal was read from OpenBao; the question is waiting in the slot");
      return;
    }
    question.reset();
    wipe(revealed);
    questionOutcome = "failed reason=" + percentEncoded("the secret could not be read from OpenBao: " + revealingFailure);
    warn("the secret to reveal could not be read from OpenBao: " + revealingFailure);
  }

  // The secret is written to OpenBao away from the window's thread, which a slow or unreachable OpenBao would stall.
  void saveAnswer(const SecretTarget& target, SecretEntry entry, std::string outcome) {
    savingOutcome = std::move(outcome);
    savingFailure.clear();
    note("the question was answered; its secret is being saved to OpenBao");
    saving = std::thread([this, target, entry = std::move(entry), notified = window]() mutable {
      try {
        saveSecret(target, entry);
      } catch (const std::exception& error) {
        savingFailure = error.what();
      }
      wipe(entry);
      PostMessageW(notified, secretSavedMessage, 0, 0);
    });
  }

  void settleAnswer() {
    if (savingFailure.empty()) {
      questionOutcome = std::move(savingOutcome);
      note("the question's secret was saved to OpenBao");
    } else {
      questionOutcome = "failed reason="
        + percentEncoded("the secret was not saved to OpenBao, and has to be asked for again: " + savingFailure);
      warn("the question's secret was not saved to OpenBao: " + savingFailure);
    }
    wipe(savingOutcome);
  }

  void openQuestion() {
    questionWindow = std::make_unique<QuestionWindow>(*question, revealed, window, !options.hidden);
    wipe(revealed);
    note("the question was opened");
  }

  void note(const std::string& event) {
    if (journal) {
      journal->write("INFO", event);
    }
  }

  bool onKnob(LPARAM clientPoint) const {
    const float x = static_cast<float>(static_cast<short>(LOWORD(clientPoint))) - knobAt.x;
    const float y = static_cast<float>(static_cast<short>(HIWORD(clientPoint))) - knobAt.y;
    const float reach = knobReach * pixelScale;
    return x * x + y * y <= reach * reach;
  }

  static D2D1_POINT_2F clientPoint(LPARAM point) {
    return D2D1::Point2F(static_cast<float>(static_cast<short>(LOWORD(point))), static_cast<float>(static_cast<short>(HIWORD(point))));
  }

  bool onUsage(LPARAM point) const {
    return !onKnob(point) && onUsagePanel(shownFrame, pixelScale, clientPoint(point));
  }

  bool awake() const {
    return speaking || std::string_view(link->name) == "ready";
  }

  void setVolume(int next) {
    volume = next;
    player.setVolume(volume);
    lastKnobChange = std::chrono::steady_clock::now();
  }

  void keepTurnedVolume() {
    try {
      keepVolume(options.settingsPath, volume);
    } catch (const std::exception& error) {
      failBody(std::string("the volume could not be kept: ") + error.what());
    }
  }

  void warn(const std::string& reason) {
    std::fprintf(stderr, "galena: %s\n", reason.c_str());
    if (journal) {
      journal->write("WARN", reason);
    }
  }

  void failBody(const std::string& reason) {
    std::fprintf(stderr, "galena: %s\n", reason.c_str());
    if (journal) {
      journal->write("ERROR", reason);
    }
    exitCode = 1;
    DestroyWindow(window);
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
    if (verb == "ask") {
      if (question || questionWindow || saving.joinable() || revealing.joinable() || !questionOutcome.empty()) {
        throw std::runtime_error("a question is already waiting or its answer has not been taken; withdraw it first");
      }
      question = parseQuestion(rest);
      if (question->reveals()) {
        readRevealed();
        note("a question that reveals a secret is reading it from OpenBao");
      } else {
        note("a question is waiting in the slot");
      }
      return "ok";
    }
    if (verb == "question" && rest.empty()) {
      if (!questionOutcome.empty()) {
        std::string reply = "ok " + questionOutcome;
        wipe(questionOutcome);
        return reply;
      }
      return saving.joinable() ? "ok saving" : revealing.joinable() ? "ok reading" : questionWindow ? "ok open"
        : question ? "ok waiting" : "ok none";
    }
    if (verb == "open" && rest.empty()) {
      if (!questionWaiting()) {
        throw std::runtime_error(questionWindow ? "the question is already open" : "there is no question waiting");
      }
      openQuestion();
      return "ok";
    }
    if (verb == "withdraw" && rest.empty()) {
      if (saving.joinable()) {
        throw std::runtime_error("the answer is being saved to OpenBao and cannot be withdrawn");
      }
      if (revealing.joinable()) {
        throw std::runtime_error("the secret is being read from OpenBao; withdraw the question once it is up");
      }
      if (!question && !questionWindow && questionOutcome.empty()) {
        throw std::runtime_error("there is no question to withdraw");
      }
      questionWindow.reset();
      question.reset();
      wipe(questionOutcome);
      wipe(revealed);
      note("the question was withdrawn");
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
    if (verb == "volume") {
      if (rest.empty()) {
        return "ok " + std::to_string(volume);
      }
      const int next = volumeNumber("volume", rest);
      keepVolume(options.settingsPath, next);
      setVolume(next);
      return "ok";
    }
    if (verb == "usage") {
      if (rest.empty()) {
        std::string reply = "ok";
        for (std::size_t index = 0; index < usageLightCount; ++index) {
          const std::optional<int>& percent = usageReadings[index].percent;
          reply += std::string(" ") + usageNames[index] + "=" + (percent ? std::to_string(*percent) : std::string("unknown"));
        }
        return reply;
      }
      const size_t split = rest.find(' ');
      if (split == std::string::npos) {
        throw std::runtime_error("usage takes a light, week or fable, and its whole percent from 0 to 100 or unknown");
      }
      const std::string name = rest.substr(0, split);
      UsageReading& reading = usageReadings[usageIndex(name)];
      reading.percent = usageValue("usage " + name, rest.substr(split + 1));
      reading.setAt = std::chrono::steady_clock::now();
      return "ok";
    }
    if (verb == "pet") {
      if (rest.empty()) {
        std::string reply = "ok";
        for (std::size_t index = 0; index < petValueCount; ++index) {
          const std::optional<int>& percent = petReadings[index].percent;
          reply += std::string(" ") + petValueNames[index] + "=" + (percent ? std::to_string(*percent) : std::string("unknown"));
        }
        return reply;
      }
      const size_t split = rest.find(' ');
      if (split == std::string::npos) {
        throw std::runtime_error("pet takes a value, codexSession, codexWeek or voice, and its whole percent used from 0 to 100 or "
          "unknown, or reset and the window that started over, codexSession or voice");
      }
      const std::string name = rest.substr(0, split);
      const std::string value = rest.substr(split + 1);
      if (name == "reset") {
        startOver(value);
        return "ok";
      }
      UsageReading& reading = petReadings[petValueIndex(name)];
      reading.percent = usageValue("pet " + name, value);
      reading.setAt = std::chrono::steady_clock::now();
      return "ok";
    }
    if (verb == "offer") {
      if (rest.empty()) {
        std::string reply = "ok";
        for (std::size_t index = 0; index < offerValueCount; ++index) {
          reply += std::string(" ") + offerValueNames[index] + "=" + offerText(index, offers[index]);
        }
        return reply;
      }
      const size_t split = rest.find(' ');
      if (split == std::string::npos) {
        throw std::runtime_error("offer takes a value, claudeResets, codexResets, voiceResets or claudeBoost, and what is offered, "
          "none or unknown");
      }
      const std::string name = rest.substr(0, split);
      const std::size_t index = offerIndex(name);
      takeOffer(index, offerValue(index, "offer " + name, rest.substr(split + 1)));
      return "ok";
    }
    if (verb == "unwrap") {
      unwrap(offerIndex(rest));
      return "ok";
    }
    if (verb == "wanted" && rest.empty()) {
      if (!resetUse || resetUse->taken) {
        return "ok none";
      }
      resetUse = ResetUse{true, std::chrono::steady_clock::now()};
      return std::string("ok ") + offerValueNames[codexGift];
    }
    if (verb == "resetDone") {
      if (rest.empty()) {
        throw std::runtime_error("resetDone takes how the reset went, in percent-encoded words");
      }
      if (!resetUse || !resetUse->taken) {
        throw std::runtime_error("no reset is being used");
      }
      tellReset(widen(percentDecoded(rest)));
      return "ok";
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

  // A window starting over is shown only to someone there to see it: the cat runs, or the bird rewinds its tape from what
  // it last showed.
  void startOver(const std::string& startedWindow) {
    const auto now = std::chrono::steady_clock::now();
    if (startedWindow == "codexSession") {
      if (awake()) {
        zoomiesAt = now;
      }
      return;
    }
    if (startedWindow == "voice") {
      if (awake()) {
        rewindAt = now;
        rewindFrom = petReadings[petValueIndex("voice")].percent.value_or(100);
      }
      return;
    }
    throw std::runtime_error("pet reset takes the window that started over, codexSession or voice, not \"" + startedWindow + "\"");
  }

  // A reset gone before its end was used, and one more than before has just come; both are shown only to someone there
  // to see it.
  void takeOffer(std::size_t index, OfferValue next) {
    const std::time_t clock = std::time(nullptr);
    const OfferValue& last = offers[index];
    if (index < giftCount && last.known && next.known && awake() && !motionReduced(settings.usage)) {
      const int before = openResets(last, clock);
      const int after = openResets(next, clock);
      if (after < before) {
        openingAt[index] = std::chrono::steady_clock::now();
      } else if (after > before) {
        arrivingAt[index] = std::chrono::steady_clock::now();
      }
    }
    offers[index] = std::move(next);
    offersSetAt[index] = std::chrono::steady_clock::now();
  }

  void startNextUtterance() {
    Utterance next = std::move(queue.front());
    queue.pop_front();
    player.start(std::move(next.recording));
    animator.setMood(*next.mood);
    speaking = true;
  }

  // A value not refreshed within the hold becomes unknown, so a client that has gone leaves no stale number behind.
  void expire(UsageReading& reading, const std::string& what, std::chrono::steady_clock::time_point now) {
    const int holdSeconds = settings.usage.holdSeconds;
    if (reading.percent && std::chrono::duration<float>(now - reading.setAt).count() > static_cast<float>(holdSeconds)) {
      reading.percent.reset();
      if (journal) {
        journal->write("INFO", "the " + what + " was not refreshed for " + std::to_string(holdSeconds) + " seconds; it is unknown now");
      }
    }
  }

  float advanceEbb(UsageReading& reading, float elapsed, bool moving) {
    const UsageSettings& chosen = settings.usage;
    if (reading.percent && moving) {
      const UsageEbb ebb = usageEbb(*reading.percent, chosen);
      if (ebb.period > 0.0f) {
        reading.phase = std::fmod(reading.phase + elapsed / ebb.period, 1.0f);
      }
    }
    return usageBrightness(reading.percent, chosen, reading.phase, moving);
  }

  static float fade(float shown, bool wanted, float elapsed) {
    return wanted ? std::min(1.0f, shown + elapsed * 8.0f) : std::max(0.0f, shown - elapsed / usagePillFadeSeconds);
  }

  UsageLights advanceUsage(std::chrono::steady_clock::time_point now, float elapsed, bool moving) {
    const UsageSettings& chosen = settings.usage;
    UsageValues percents;
    std::array<float, usageLightCount> brightness{};
    for (std::size_t index = 0; index < usageLightCount; ++index) {
      UsageReading& reading = usageReadings[index];
      expire(reading, std::string(usageNames[index]) + " usage", now);
      brightness[index] = advanceEbb(reading, elapsed, moving);
      percents[index] = reading.percent;
    }
    usagePill = fade(usagePill, overUsage, elapsed);
    return usageLights(percents, chosen, brightness, usagePill, usagePinned);
  }

  static std::optional<float> secondsSince(std::optional<std::chrono::steady_clock::time_point>& start,
      std::chrono::steady_clock::time_point now, float length) {
    if (!start) {
      return std::nullopt;
    }
    const float seconds = std::chrono::duration<float>(now - *start).count();
    if (seconds >= length) {
      start.reset();
      return std::nullopt;
    }
    return seconds;
  }

  Pets advancePets(std::chrono::steady_clock::time_point now, float elapsed, bool moving) {
    PetValues values;
    for (std::size_t index = 0; index < petValueCount; ++index) {
      expire(petReadings[index], std::string(petValueNames[index]) + " value", now);
      values[index] = petReadings[index].percent;
    }
    PetMotion motion;
    motion.weekBrightness = advanceEbb(petReadings[petValueIndex("codexWeek")], elapsed, moving);
    codexPill = fade(codexPill, overCodexPet, elapsed);
    voicePill = fade(voicePill, overVoicePet, elapsed);
    motion.codexPill = codexPill;
    motion.voicePill = voicePill;
    motion.zoomies = secondsSince(zoomiesAt, now, zoomiesSeconds);
    motion.rewind = secondsSince(rewindAt, now, rewindSeconds);
    motion.rewindFrom = rewindFrom;
    return petsFrom(values, settings.usage, awake(), speaking, motion);
  }

  Offers advanceOffers(std::chrono::steady_clock::time_point now, float elapsed, bool moving) {
    const int holdSeconds = settings.usage.holdSeconds;
    for (std::size_t index = 0; index < offerValueCount; ++index) {
      if (offers[index].known && std::chrono::duration<float>(now - offersSetAt[index]).count() > static_cast<float>(holdSeconds)) {
        offers[index] = OfferValue{};
        note(std::string("the ") + offerValueNames[index] + " value was not refreshed for " + std::to_string(holdSeconds)
          + " seconds; it is unknown now");
      }
    }
    OfferMotion motion;
    for (std::size_t index = 0; index < giftCount; ++index) {
      giftPills[index] = fade(giftPills[index], overGift[index], elapsed);
      motion.arriving[index] = secondsSince(arrivingAt[index], now, arrivalSeconds);
      motion.opening[index] = secondsSince(openingAt[index], now, openingSeconds);
    }
    motion.giftPills = giftPills;
    boostPill = fade(boostPill, overBoost, elapsed);
    motion.boostPill = boostPill;
    motion.news[codexGift] = resetWords(now);
    motion.moving = moving;
    return offersFrom(offers, std::time(nullptr), motion);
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
      if (const std::optional<std::string> failure = player.takeFailure()) {
        warn("a line was cut short: " + *failure);
      }
      if (!speaking && !queue.empty()) {
        try {
          startNextUtterance();
        } catch (const std::exception& error) {
          warn(std::string("a queued line was dropped: ") + error.what());
        }
      }
      if (!speaking) {
        animator.setMood(*restingMood);
      }
      const bool isAwake = awake();
      animator.setAwake(isAwake);
      Frame frame = animator.advance(elapsed, speaking ? player.level() : 0.0f);
      frame.link = link;
      frame.powerButton = wantsPress;
      frame.question = questionWaiting();
      const bool knobWanted = overKnob || turning
        || std::chrono::duration<float>(now - lastKnobChange).count() < knobLingerSeconds;
      knobShown = knobWanted ? std::min(1.0f, knobShown + elapsed * 8.0f) : std::max(0.0f, knobShown - elapsed * 3.0f);
      frame.volume = volume;
      frame.knobShown = knobShown;
      const bool moving = settings.usage.ebb && isAwake && !motionReduced(settings.usage);
      frame.usage = advanceUsage(now, elapsed, moving);
      frame.pets = advancePets(now, elapsed, moving);
      frame.offers = advanceOffers(now, elapsed, isAwake && !motionReduced(settings.usage));
      buttonPoint = powerButtonPoint(frame, pixelScale);
      knobAt = knobPoint(frame, pixelScale);
      shownFrame = frame;
      if (screen) {
        screen->present(frame, pixelScale, position);
      }
    } catch (const std::exception& error) {
      failBody(error.what());
    }
  }

  Options options;
  float pixelScale;
  int width;
  int height;
  std::optional<Screen> screen;
  const MoodPose* restingMood;
  const Link* link;
  Animator animator;
  SpeechPlayer player;
  std::deque<Utterance> queue;
  bool speaking = false;
  bool dragging = false;
  bool pressing = false;
  bool pressingQuestion = false;
  bool wantsPress = false;
  bool turning = false;
  bool overKnob = false;
  bool overUsage = false;
  bool usagePinned = false;
  bool draggedPastThreshold = true;
  bool watchingLeave = false;
  std::array<UsageReading, usageLightCount> usageReadings{};
  float usagePill = 0.0f;
  std::array<UsageReading, petValueCount> petReadings{};
  bool overCodexPet = false;
  bool overVoicePet = false;
  float codexPill = 0.0f;
  float voicePill = 0.0f;
  std::optional<std::chrono::steady_clock::time_point> zoomiesAt;
  std::optional<std::chrono::steady_clock::time_point> rewindAt;
  int rewindFrom = 100;
  OfferValues offers;
  std::array<std::chrono::steady_clock::time_point, offerValueCount> offersSetAt{};
  std::array<bool, giftCount> overGift{};
  bool overBoost = false;
  std::array<float, giftCount> giftPills{};
  float boostPill = 0.0f;
  std::array<std::optional<std::chrono::steady_clock::time_point>, giftCount> arrivingAt;
  std::array<std::optional<std::chrono::steady_clock::time_point>, giftCount> openingAt;
  std::optional<std::size_t> pressedGift;
  std::unique_ptr<QuestionWindow> resetWindow;
  std::optional<ResetUse> resetUse;
  std::wstring resetNews;
  std::chrono::steady_clock::time_point resetNewsAt;
  POINT pressStart{};
  Frame shownFrame;
  int volume = recordedVolume;
  int turnStartVolume = recordedVolume;
  long turnStartY = 0;
  int wheelTurn = 0;
  float knobShown = 0.0f;
  std::chrono::steady_clock::time_point lastKnobChange;
  D2D1_POINT_2F buttonPoint{};
  D2D1_POINT_2F knobAt{};
  Settings settings;
  HWND window = nullptr;
  POINT position{};
  POINT grabOffset{};
  std::chrono::steady_clock::time_point lastTick;
  int exitCode = 0;
  std::optional<Journal> journal;
  std::unique_ptr<SessionKeeper> keeper;
  std::optional<Question> question;
  std::unique_ptr<QuestionWindow> questionWindow;
  std::string questionOutcome;
  std::thread saving;
  std::string savingOutcome;
  std::string savingFailure;
  std::thread revealing;
  SecretEntry revealed;
  std::string revealingFailure;
};

void renderStill(const Options& options) {
  const MoodPose& mood = options.renderAsleep ? dormantPose() : requireMood(options.renderMood);
  Surface surface(pixels(canvasWidth, options.scale), pixels(canvasHeight, options.scale));
  Frame frame = stillFrame(mood, options.renderSeconds, options.renderLevel);
  frame.link = &requireLink(options.renderLink);
  frame.powerButton = options.renderButton;
  frame.question = options.renderQuestion;
  frame.volume = options.volume;
  frame.knobShown = options.renderTurning ? 1.0f : 0.0f;
  const UsageSettings chosen = options.settingsPath.empty() ? UsageSettings{} : readSettings(options.settingsPath).usage;
  const bool moving = chosen.ebb && !options.renderAsleep && !motionReduced(chosen);
  std::array<float, usageLightCount> brightness{};
  for (std::size_t index = 0; index < usageLightCount; ++index) {
    const std::optional<int>& percent = options.renderUsage[index];
    const float period = percent ? usageEbb(*percent, chosen).period : 0.0f;
    const float phase = period > 0.0f ? std::fmod(options.renderSeconds / period, 1.0f) : 0.0f;
    brightness[index] = usageBrightness(percent, chosen, phase, moving);
  }
  frame.usage = usageLights(options.renderUsage, chosen, brightness, options.renderHover ? 1.0f : 0.0f, options.renderPinned);
  const std::optional<int>& week = options.renderPets[petValueIndex("codexWeek")];
  const float weekPeriod = week ? usageEbb(*week, chosen).period : 0.0f;
  PetMotion motion;
  motion.weekBrightness = usageBrightness(week, chosen, weekPeriod > 0.0f ? std::fmod(options.renderSeconds / weekPeriod, 1.0f) : 0.0f,
    moving);
  motion.codexPill = options.renderPetHover ? 1.0f : 0.0f;
  motion.voicePill = motion.codexPill;
  motion.zoomies = options.renderZoomies;
  motion.rewind = options.renderRewind;
  frame.pets = petsFrom(options.renderPets, chosen, !options.renderAsleep, options.renderLevel > 0.0f, motion);
  OfferMotion offerMotion;
  offerMotion.giftPills.fill(options.renderOfferHover ? 1.0f : 0.0f);
  offerMotion.boostPill = options.renderOfferHover ? 1.0f : 0.0f;
  offerMotion.moving = !options.renderAsleep && !motionReduced(chosen);
  for (std::size_t index = 0; index < giftCount; ++index) {
    if (options.renderOffers[index].known) {
      offerMotion.arriving[index] = options.renderArriving;
      offerMotion.opening[index] = options.renderOpening;
    }
  }
  frame.offers = offersFrom(options.renderOffers, options.renderNow.value_or(std::time(nullptr)), offerMotion);
  surface.draw(frame, options.scale);
  surface.savePNG(options.renderPath);
}

void mixRecording(const Options& options) {
  if (options.mixInto.empty()) {
    throw std::runtime_error("--mix takes --into <file.wav>, where the mixed recording goes");
  }
  saveRecording(options.mixInto, voiced(loadRecording(options.mixPath), options.volume));
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  bool showFailure = true;
  try {
    const std::vector<std::wstring> arguments = commandLine();
    showFailure = showsFailures(arguments);
    const Options options = parseOptions(arguments);
    if (!options.mixPath.empty()) {
      mixRecording(options);
      return 0;
    }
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
