#include "question.h"

#include <algorithm>
#include <set>
#include <stdexcept>

#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>

#include "failure.h"
#include "text.h"

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

constexpr int fieldBaseID = 100;
constexpr int choiceBaseID = 200;
constexpr int showBaseID = 300;
constexpr int copyBaseID = 400;
// Glyphs of Segoe MDL2 Assets, the icon font Windows 10 and 11 both carry: an eye, a crossed eye, two pages, a tick
// and a warning sign.
const wchar_t* const showGlyph = L"\xE890";
const wchar_t* const hideGlyph = L"\xED1A";
const wchar_t* const copyGlyph = L"\xE8C8";
const wchar_t* const copiedGlyph = L"\xE73E";
const wchar_t* const notCopiedGlyph = L"\xE7BA";
const wchar_t* const iconFontName = L"Segoe MDL2 Assets";
constexpr std::size_t mostFields = 8;
constexpr std::size_t mostChoices = 6;
constexpr std::size_t mostOptions = 30;
constexpr int longestAnswer = 1000;
const wchar_t* const questionClassName = L"galenaQuestion";
const std::set<std::string> fieldKinds = {"pick", "reveal", "secret", "text"};

// Windows keeps the apps' light or dark choice here; with no value written it has never left the light default.
bool appsUseDarkTheme() {
  DWORD light = 1;
  DWORD size = sizeof(light);
  const LSTATUS read = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
    L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  if (read == ERROR_FILE_NOT_FOUND) {
    return false;
  }
  if (read != ERROR_SUCCESS) {
    throw std::runtime_error("could not read whether apps use the dark theme (Windows error " + std::to_string(read) + ")");
  }
  return light == 0;
}

bool unreserved(unsigned char letter) {
  return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') || letter == '-'
    || letter == '.' || letter == '_' || letter == '~';
}

int hexValue(char digit) {
  if (digit >= '0' && digit <= '9') {
    return digit - '0';
  }
  if (digit >= 'A' && digit <= 'F') {
    return digit - 'A' + 10;
  }
  if (digit >= 'a' && digit <= 'f') {
    return digit - 'a' + 10;
  }
  return -1;
}

std::vector<std::string> split(const std::string& text, char separator) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  for (std::size_t at = text.find(separator); at != std::string::npos; at = text.find(separator, start)) {
    parts.push_back(text.substr(start, at - start));
    start = at + 1;
  }
  parts.push_back(text.substr(start));
  return parts;
}

bool isName(const std::string& name) {
  if (name.empty() || name[0] < 'a' || name[0] > 'z') {
    return false;
  }
  return std::all_of(name.begin(), name.end(),
    [](char letter) { return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9'); });
}

std::pair<std::string, std::string> parseNote(const std::string& value) {
  const std::vector<std::string> parts = split(value, ',');
  if (parts.size() != 2) {
    throw std::runtime_error("a note for the secret is name,words");
  }
  std::pair<std::string, std::string> note{percentDecoded(parts[0]), percentDecoded(parts[1])};
  if (note.first.empty()) {
    throw std::runtime_error("a note for the secret needs a name");
  }
  return note;
}

QuestionField parseField(const std::string& value) {
  const std::vector<std::string> parts = split(value, ',');
  if (parts.size() < 5) {
    throw std::runtime_error("a question's field is kind,name,label,initial,required, then a pick's options");
  }
  QuestionField field;
  field.kind = percentDecoded(parts[0]);
  field.name = percentDecoded(parts[1]);
  field.label = percentDecoded(parts[2]);
  field.initial = percentDecoded(parts[3]);
  if (!fieldKinds.contains(field.kind)) {
    throw std::runtime_error("unknown field kind \"" + field.kind + "\"; known: pick,reveal,secret,text");
  }
  if (!isName(field.name)) {
    throw std::runtime_error("a field's name is letters and digits starting with a small letter, not \"" + field.name + "\"");
  }
  if (field.label.empty()) {
    throw std::runtime_error("the field " + field.name + " has no label");
  }
  if (parts[4] != "0" && parts[4] != "1") {
    throw std::runtime_error("the field " + field.name + " is required (1) or not (0), not \"" + parts[4] + "\"");
  }
  field.required = parts[4] == "1";
  for (std::size_t index = 5; index < parts.size(); ++index) {
    field.options.push_back(percentDecoded(parts[index]));
  }
  if (static_cast<int>(field.initial.size()) > longestAnswer) {
    throw std::runtime_error("the field " + field.name + " starts with more than " + std::to_string(longestAnswer) + " bytes");
  }
  if (field.kind == "pick") {
    if (field.options.empty() || field.options.size() > mostOptions) {
      throw std::runtime_error("the pick " + field.name + " takes 1 to " + std::to_string(mostOptions) + " options");
    }
    if (std::any_of(field.options.begin(), field.options.end(), [](const std::string& option) { return option.empty(); })) {
      throw std::runtime_error("the pick " + field.name + " has an empty option");
    }
    if (!field.initial.empty() && std::find(field.options.begin(), field.options.end(), field.initial) == field.options.end()) {
      throw std::runtime_error("the pick " + field.name + " starts on \"" + field.initial + "\", which is not one of its options");
    }
    return field;
  }
  if (!field.options.empty()) {
    throw std::runtime_error("only a pick has options; the " + field.kind + " field " + field.name + " was given some");
  }
  if (field.kind == "secret" && !field.initial.empty()) {
    throw std::runtime_error("the secret field " + field.name + " starts empty");
  }
  if (field.kind == "reveal" && !field.initial.empty()) {
    throw std::runtime_error("the reveal field " + field.name + " is read from OpenBao, so it is given no value");
  }
  return field;
}

}

std::string percentEncoded(const std::string& text) {
  static const char digits[] = "0123456789ABCDEF";
  std::string encoded;
  for (const char letter : text) {
    const auto byte = static_cast<unsigned char>(letter);
    if (unreserved(byte)) {
      encoded += letter;
    } else {
      encoded += '%';
      encoded += digits[byte >> 4];
      encoded += digits[byte & 15];
    }
  }
  return encoded;
}

std::string percentDecoded(const std::string& text) {
  std::string decoded;
  for (std::size_t index = 0; index < text.size(); ++index) {
    if (text[index] != '%') {
      if (!unreserved(static_cast<unsigned char>(text[index]))) {
        throw std::runtime_error("a question's words are percent-encoded; \"" + text + "\" is not");
      }
      decoded += text[index];
      continue;
    }
    const int high = index + 2 < text.size() ? hexValue(text[index + 1]) : -1;
    const int low = index + 2 < text.size() ? hexValue(text[index + 2]) : -1;
    if (high < 0 || low < 0) {
      throw std::runtime_error("a question's words are percent-encoded; \"" + text + "\" is not");
    }
    decoded += static_cast<char>(high * 16 + low);
    index += 2;
  }
  widen(decoded);
  return decoded;
}

bool Question::reveals() const {
  return std::any_of(fields.begin(), fields.end(), [](const QuestionField& field) { return field.kind == "reveal"; });
}

Question parseQuestion(const std::string& spec) {
  if (spec.empty()) {
    throw std::runtime_error("ask takes title=, detail=, field= and choice= words, each value percent-encoded");
  }
  Question question;
  bool hasTitle = false;
  bool hasDetail = false;
  std::set<std::string> names;
  SecretTarget target;
  std::optional<bool> replace;
  for (const std::string& word : split(spec, ' ')) {
    const std::size_t equals = word.find('=');
    if (equals == std::string::npos || equals == 0) {
      throw std::runtime_error("ask takes key=value words; \"" + word + "\" is not one");
    }
    const std::string key = word.substr(0, equals);
    const std::string value = word.substr(equals + 1);
    if (key == "title") {
      if (hasTitle) {
        throw std::runtime_error("a question has one title");
      }
      question.title = percentDecoded(value);
      hasTitle = true;
    } else if (key == "detail") {
      if (hasDetail) {
        throw std::runtime_error("a question has at most one detail");
      }
      question.detail = percentDecoded(value);
      hasDetail = true;
    } else if (key == "field") {
      QuestionField field = parseField(value);
      if (!names.insert(field.name).second) {
        throw std::runtime_error("two fields are named " + field.name);
      }
      question.fields.push_back(std::move(field));
    } else if (key == "choice") {
      const std::string choice = percentDecoded(value);
      if (choice.empty()) {
        throw std::runtime_error("a choice has words");
      }
      if (std::find(question.choices.begin(), question.choices.end(), choice) != question.choices.end()) {
        throw std::runtime_error("the choice \"" + choice + "\" is offered twice");
      }
      question.choices.push_back(choice);
    } else if (key == "store" || key == "login" || key == "path") {
      std::string& kept = key == "store" ? target.address : key == "login" ? target.login : target.path;
      if (!kept.empty()) {
        throw std::runtime_error("a question has at most one " + key);
      }
      kept = percentDecoded(value);
      if (kept.empty()) {
        throw std::runtime_error("a question's " + key + " has words");
      }
    } else if (key == "note") {
      question.notes.push_back(parseNote(value));
      if (!names.insert(question.notes.back().first).second) {
        throw std::runtime_error("two fields or notes are named " + question.notes.back().first);
      }
    } else if (key == "replace") {
      if (replace || (value != "0" && value != "1")) {
        throw std::runtime_error("a question's replace is 0 or 1, given once");
      }
      replace = value == "1";
    } else {
      throw std::runtime_error("unknown question word \"" + key + "\"; known: title,detail,field,choice,store,login,path,note,replace");
    }
  }
  if (question.title.empty()) {
    throw std::runtime_error("a question needs a title");
  }
  if (question.fields.size() > mostFields) {
    throw std::runtime_error("a question has at most " + std::to_string(mostFields) + " fields");
  }
  if (question.reveals()) {
    if (std::any_of(question.fields.begin(), question.fields.end(), [](const QuestionField& field) { return field.kind != "reveal"; })) {
      throw std::runtime_error("a question that reveals secrets only shows them; it asks for nothing");
    }
    if (!question.choices.empty()) {
      throw std::runtime_error("a question that reveals secrets offers no choices, only Close");
    }
    if (!question.notes.empty() || replace) {
      throw std::runtime_error("note and replace go with a secret field, not a reveal");
    }
    if (target.address.empty() || target.login.empty() || target.path.empty()) {
      throw std::runtime_error("a question that reveals secrets names the store, login and path they are read from");
    }
    checkSecretAddress(target.address);
    checkSecretPath(target.path);
    question.secret = target;
    return question;
  }
  if (question.choices.empty() || question.choices.size() > mostChoices) {
    throw std::runtime_error("a question offers 1 to " + std::to_string(mostChoices) + " choices");
  }
  const bool asksSecret = std::any_of(question.fields.begin(), question.fields.end(), [](const QuestionField& field) { return field.kind == "secret"; });
  const bool saysWhere = !target.address.empty() || !target.login.empty() || !target.path.empty() || !question.notes.empty() || replace;
  if (!asksSecret) {
    if (saysWhere) {
      throw std::runtime_error("store, login, path, note and replace go with a secret field");
    }
    return question;
  }
  if (target.address.empty() || target.login.empty() || target.path.empty()) {
    throw std::runtime_error("a question with a secret field names the store, login and path its answer is saved to");
  }
  if (question.choices.size() != 1) {
    throw std::runtime_error("a question with a secret field offers one choice, the one that saves it");
  }
  checkSecretAddress(target.address);
  checkSecretPath(target.path);
  target.replace = replace.value_or(false);
  question.secret = target;
  return question;
}

QuestionWindow::QuestionWindow(const Question& asked, const SecretEntry& revealed, HWND notified, bool shown)
    : question(asked), bodyWindow(notified) {
  const HINSTANCE instance = GetModuleHandleW(nullptr);
  INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
  if (!InitCommonControlsEx(&controls)) {
    throw std::runtime_error("could not load the standard window controls");
  }
  WNDCLASSEXW existing{sizeof(existing)};
  if (!GetClassInfoExW(instance, questionClassName, &existing)) {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = route;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = questionClassName;
    if (RegisterClassExW(&windowClass) == 0) {
      throw windowsFailure("register the question's window class");
    }
  }
  dpi = GetDpiForWindow(bodyWindow);
  if (dpi == 0) {
    dpi = GetDpiForSystem();
  }
  NONCLIENTMETRICSW metrics{};
  metrics.cbSize = sizeof(metrics);
  if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)) {
    throw windowsFailure("read the system's message font");
  }
  font = CreateFontIndirectW(&metrics.lfMessageFont);
  LOGFONTW heading = metrics.lfMessageFont;
  heading.lfWeight = FW_SEMIBOLD;
  heading.lfHeight = MulDiv(heading.lfHeight, 6, 5);
  titleFont = CreateFontIndirectW(&heading);
  if (font == nullptr || titleFont == nullptr) {
    throw windowsFailure("make the question's font");
  }
  if (asked.reveals()) {
    LOGFONTW icons = metrics.lfMessageFont;
    icons.lfWeight = FW_NORMAL;
    icons.lfHeight = MulDiv(icons.lfHeight, 6, 5);
    wcscpy_s(icons.lfFaceName, iconFontName);
    iconFont = CreateFontIndirectW(&icons);
    if (iconFont == nullptr) {
      throw windowsFailure("make the icon font");
    }
    const HDC screen = GetDC(nullptr);
    const HGDIOBJ replaced = SelectObject(screen, iconFont);
    wchar_t face[LF_FACESIZE]{};
    GetTextFaceW(screen, LF_FACESIZE, face);
    SelectObject(screen, replaced);
    ReleaseDC(nullptr, screen);
    if (std::wstring(face) != iconFontName) {
      throw std::runtime_error("Windows has no Segoe MDL2 Assets font for the reveal's icons");
    }
  }
  dark = appsUseDarkTheme();
  textColor = dark ? RGB(255, 255, 255) : GetSysColor(COLOR_WINDOWTEXT);
  backgroundColor = dark ? RGB(32, 32, 32) : GetSysColor(COLOR_WINDOW);
  fieldColor = dark ? RGB(45, 45, 45) : GetSysColor(COLOR_WINDOW);
  backgroundBrush = CreateSolidBrush(backgroundColor);
  fieldBrush = CreateSolidBrush(fieldColor);
  if (backgroundBrush == nullptr || fieldBrush == nullptr) {
    throw windowsFailure("make the question's colours");
  }
  // Not owned by the body: when it closes, Windows hands the keyboard back to the window the person was in, never to
  // the body.
  window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST | WS_EX_CONTROLPARENT, questionClassName, L"Galena asks",
    WS_POPUP | WS_CAPTION | WS_SYSMENU, 0, 0, 100, 100, nullptr, nullptr, instance, this);
  if (window == nullptr) {
    throw windowsFailure("create the question's window");
  }
  if (dark) {
    const BOOL darkFrame = TRUE;
    check(DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkFrame, sizeof(darkFrame)), "darken the question's frame");
  }
  titleLabel = addControl(L"STATIC", widen(question.title), SS_LEFT | SS_NOPREFIX, 0, 0, titleFont);
  if (!question.detail.empty()) {
    detailLabel = addControl(L"STATIC", widen(question.detail), SS_LEFT | SS_NOPREFIX, 0, 0, font);
  }
  for (std::size_t index = 0; index < question.fields.size(); ++index) {
    const QuestionField& field = question.fields[index];
    const int id = fieldBaseID + static_cast<int>(index);
    const bool optional = !field.required && field.kind != "reveal";
    fieldLabels.push_back(addControl(L"STATIC", widen(field.label + (optional ? " (optional)" : "")), SS_LEFT | SS_NOPREFIX, 0, 0, font));
    if (field.kind == "pick") {
      const HWND pick = addControl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, id, font);
      for (const std::string& option : field.options) {
        SendMessageW(pick, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(widen(option).c_str()));
      }
      const auto chosen = std::find(field.options.begin(), field.options.end(), field.initial);
      if (!field.initial.empty()) {
        SendMessageW(pick, CB_SETCURSEL, static_cast<WPARAM>(chosen - field.options.begin()), 0);
      }
      fieldControls.push_back(pick);
    } else if (field.kind == "reveal") {
      const auto value = std::find_if(revealed.begin(), revealed.end(), [&](const auto& entry) { return entry.first == field.name; });
      if (value == revealed.end()) {
        throw std::runtime_error("the secret's field " + field.name + " was not read");
      }
      std::wstring shownText = widen(value->second);
      const HWND edit = addControl(L"EDIT", shownText, ES_AUTOHSCROLL | ES_READONLY | ES_PASSWORD | WS_TABSTOP, WS_EX_CLIENTEDGE, id, font);
      SecureZeroMemory(shownText.data(), shownText.size() * sizeof(wchar_t));
      hiddenCharacter = static_cast<wchar_t>(SendMessageW(edit, EM_GETPASSWORDCHAR, 0, 0));
      fieldControls.push_back(edit);
      showButtons.resize(index + 1);
      copyButtons.resize(index + 1);
      showButtons[index] = addControl(L"BUTTON", showGlyph, WS_TABSTOP | BS_PUSHBUTTON, 0, showBaseID + static_cast<int>(index), iconFont);
      copyButtons[index] = addControl(L"BUTTON", copyGlyph, WS_TABSTOP | BS_PUSHBUTTON, 0, copyBaseID + static_cast<int>(index), iconFont);
      addTip(showButtons[index], L"Show");
      addTip(copyButtons[index], L"Copy");
    } else {
      const DWORD style = ES_AUTOHSCROLL | WS_TABSTOP | (field.kind == "secret" ? ES_PASSWORD : 0);
      const HWND edit = addControl(L"EDIT", widen(field.initial), style, WS_EX_CLIENTEDGE, id, font);
      SendMessageW(edit, EM_LIMITTEXT, longestAnswer, 0);
      fieldControls.push_back(edit);
    }
  }
  for (std::size_t index = 0; index < question.choices.size(); ++index) {
    const DWORD style = WS_TABSTOP | (index == 0 ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
    choiceButtons.push_back(addControl(L"BUTTON", widen(question.choices[index]), style, 0, choiceBaseID + static_cast<int>(index), font));
  }
  cancelButton = addControl(L"BUTTON", question.reveals() ? L"Close" : L"Not now", WS_TABSTOP | BS_PUSHBUTTON, 0, IDCANCEL, font);
  if (dark) {
    for (const HWND control : fieldControls) {
      check(SetWindowTheme(control, L"DarkMode_CFD", nullptr), "darken a field");
    }
    for (const HWND button : choiceButtons) {
      check(SetWindowTheme(button, L"DarkMode_Explorer", nullptr), "darken a button");
    }
    check(SetWindowTheme(cancelButton, L"DarkMode_Explorer", nullptr), "darken a button");
    for (const auto& buttons : {showButtons, copyButtons}) {
      for (const HWND button : buttons) {
        if (button != nullptr) {
          check(SetWindowTheme(button, L"DarkMode_Explorer", nullptr), "darken a button");
        }
      }
    }
  }
  layOut();
  updateChoices();
  if (shown) {
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(fieldControls.empty() ? choiceButtons.front() : fieldControls.front());
  }
}

QuestionWindow::~QuestionWindow() {
  for (std::size_t index = 0; index < question.fields.size(); ++index) {
    if (question.fields[index].kind == "secret" || question.fields[index].kind == "reveal") {
      SetWindowTextW(fieldControls[index], L"");
    }
  }
  DestroyWindow(window);
  DeleteObject(font);
  DeleteObject(titleFont);
  if (iconFont != nullptr) {
    DeleteObject(iconFont);
  }
  DeleteObject(backgroundBrush);
  DeleteObject(fieldBrush);
  wipe(outcome);
  wipe(entry);
}

SecretEntry QuestionWindow::takeEntry() {
  SecretEntry taken = std::move(entry);
  entry.clear();
  return taken;
}

std::string QuestionWindow::takeOutcome() {
  std::string taken = std::move(outcome);
  outcome.clear();
  return taken;
}

LRESULT CALLBACK QuestionWindow::route(HWND target, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_NCCREATE) {
    const auto* creation = reinterpret_cast<CREATESTRUCTW*>(lParam);
    SetWindowLongPtrW(target, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creation->lpCreateParams));
  }
  auto* asking = reinterpret_cast<QuestionWindow*>(GetWindowLongPtrW(target, GWLP_USERDATA));
  if (asking == nullptr) {
    return DefWindowProcW(target, message, wParam, lParam);
  }
  return asking->handle(target, message, wParam, lParam);
}

LRESULT QuestionWindow::handle(HWND target, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_COMMAND: {
      const int id = LOWORD(wParam);
      const int code = HIWORD(wParam);
      if (id == IDCANCEL) {
        finish(-1);
      } else if (id == IDOK) {
        if (complete()) {
          finish(0);
        }
      } else if (id >= choiceBaseID && id < choiceBaseID + static_cast<int>(choiceButtons.size())) {
        if (code == BN_CLICKED && complete()) {
          finish(id - choiceBaseID);
        }
      } else if (id >= showBaseID && id < showBaseID + static_cast<int>(showButtons.size())) {
        toggleShown(static_cast<std::size_t>(id - showBaseID));
      } else if (id >= copyBaseID && id < copyBaseID + static_cast<int>(copyButtons.size())) {
        copyShown(static_cast<std::size_t>(id - copyBaseID));
      } else if (id >= fieldBaseID && id < fieldBaseID + static_cast<int>(fieldControls.size())) {
        if (code == EN_CHANGE || code == CBN_SELCHANGE) {
          updateChoices();
        }
      }
      return 0;
    }
    case WM_CLOSE:
      finish(-1);
      return 0;
    case WM_ERASEBKGND: {
      RECT client{};
      GetClientRect(target, &client);
      FillRect(reinterpret_cast<HDC>(wParam), &client, backgroundBrush);
      return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
      return colorControl(reinterpret_cast<HDC>(wParam), false);
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
      return colorControl(reinterpret_cast<HDC>(wParam), true);
    default:
      return DefWindowProcW(target, message, wParam, lParam);
  }
}

// Labels sit on the window's own colour and fields on theirs, in the theme the person chose for apps.
LRESULT QuestionWindow::colorControl(HDC context, bool field) const {
  SetTextColor(context, textColor);
  SetBkColor(context, field ? fieldColor : backgroundColor);
  return reinterpret_cast<LRESULT>(field ? fieldBrush : backgroundBrush);
}

HWND QuestionWindow::addControl(const wchar_t* className, const std::wstring& text, DWORD style, DWORD extendedStyle, int id,
    HFONT chosenFont) {
  const HWND control = CreateWindowExW(extendedStyle, className, text.c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, window,
    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
  if (control == nullptr) {
    throw windowsFailure("create a control on the question's window");
  }
  SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(chosenFont), FALSE);
  return control;
}

int QuestionWindow::textHeight(const std::wstring& text, HFONT chosenFont, int width) const {
  const HDC context = GetDC(window);
  const HGDIOBJ replaced = SelectObject(context, chosenFont);
  RECT area{0, 0, width, 0};
  const std::wstring measured = text.empty() ? L" " : text;
  DrawTextW(context, measured.c_str(), static_cast<int>(measured.size()), &area, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
  SelectObject(context, replaced);
  ReleaseDC(window, context);
  return area.bottom;
}

int QuestionWindow::textWidth(const std::wstring& text) const {
  const HDC context = GetDC(window);
  const HGDIOBJ replaced = SelectObject(context, font);
  RECT area{0, 0, 0, 0};
  DrawTextW(context, text.c_str(), static_cast<int>(text.size()), &area, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(context, replaced);
  ReleaseDC(window, context);
  return area.right;
}

void QuestionWindow::layOut() {
  const auto scaled = [this](int length) { return MulDiv(length, static_cast<int>(dpi), 96); };
  const int margin = scaled(18);
  const int gap = scaled(8);
  const int buttonHeight = scaled(30);
  std::vector<int> buttonWidths;
  int buttonsWidth = 0;
  for (const HWND button : choiceButtons) {
    wchar_t words[256]{};
    GetWindowTextW(button, words, 256);
    buttonWidths.push_back(std::max(scaled(88), textWidth(words) + scaled(28)));
  }
  buttonWidths.push_back(std::max(scaled(88), textWidth(L"Not now") + scaled(28)));
  for (const int width : buttonWidths) {
    buttonsWidth += width;
  }
  buttonsWidth += gap * static_cast<int>(buttonWidths.size() - 1);
  const int contentWidth = std::max(scaled(380), buttonsWidth);
  const int lineHeight = textHeight(L"Ag", font, contentWidth);
  const int controlHeight = lineHeight + scaled(12);
  int y = margin;
  const int titleHeight = textHeight(widen(question.title), titleFont, contentWidth);
  MoveWindow(titleLabel, margin, y, contentWidth, titleHeight, FALSE);
  y += titleHeight;
  if (detailLabel != nullptr) {
    y += gap;
    const int detailHeight = textHeight(widen(question.detail), font, contentWidth);
    MoveWindow(detailLabel, margin, y, contentWidth, detailHeight, FALSE);
    y += detailHeight;
  }
  for (std::size_t index = 0; index < fieldControls.size(); ++index) {
    y += index == 0 ? scaled(16) : scaled(10);
    MoveWindow(fieldLabels[index], margin, y, contentWidth, lineHeight, FALSE);
    y += lineHeight + scaled(4);
    const bool pick = question.fields[index].kind == "pick";
    int fieldWidth = contentWidth;
    if (question.fields[index].kind == "reveal") {
      const int buttonWidth = controlHeight;
      fieldWidth = contentWidth - 2 * (buttonWidth + gap);
      MoveWindow(showButtons[index], margin + fieldWidth + gap, y, buttonWidth, controlHeight, FALSE);
      MoveWindow(copyButtons[index], margin + fieldWidth + 2 * gap + buttonWidth, y, buttonWidth, controlHeight, FALSE);
    }
    MoveWindow(fieldControls[index], margin, y, fieldWidth, pick ? controlHeight + scaled(200) : controlHeight, FALSE);
    if (pick) {
      SendMessageW(fieldControls[index], CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), controlHeight - scaled(6));
    }
    y += controlHeight;
  }
  y += scaled(22);
  int x = margin + contentWidth - buttonsWidth;
  for (std::size_t index = 0; index < choiceButtons.size(); ++index) {
    MoveWindow(choiceButtons[index], x, y, buttonWidths[index], buttonHeight, FALSE);
    x += buttonWidths[index] + gap;
  }
  MoveWindow(cancelButton, x, y, buttonWidths.back(), buttonHeight, FALSE);
  y += buttonHeight + margin;
  const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
  const DWORD extendedStyle = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
  RECT frame{0, 0, contentWidth + 2 * margin, y};
  if (!AdjustWindowRectExForDpi(&frame, style, FALSE, extendedStyle, dpi)) {
    throw windowsFailure("size the question's window");
  }
  const int width = frame.right - frame.left;
  const int height = frame.bottom - frame.top;
  RECT body{};
  GetWindowRect(bodyWindow, &body);
  MONITORINFO monitor{sizeof(monitor)};
  if (!GetMonitorInfoW(MonitorFromWindow(bodyWindow, MONITOR_DEFAULTTONEAREST), &monitor)) {
    throw windowsFailure("find the body's monitor");
  }
  const RECT& work = monitor.rcWork;
  int left = body.left - width - scaled(12);
  if (left < work.left) {
    left = body.right + scaled(12);
  }
  left = std::clamp(left, static_cast<int>(work.left), std::max(static_cast<int>(work.left), static_cast<int>(work.right) - width));
  const int top = std::clamp(static_cast<int>(body.top) + scaled(40), static_cast<int>(work.top),
    std::max(static_cast<int>(work.top), static_cast<int>(work.bottom) - height));
  SetWindowPos(window, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE);
}

bool QuestionWindow::complete() const {
  for (std::size_t index = 0; index < question.fields.size(); ++index) {
    if (!question.fields[index].required) {
      continue;
    }
    if (question.fields[index].kind == "pick") {
      if (SendMessageW(fieldControls[index], CB_GETCURSEL, 0, 0) == CB_ERR) {
        return false;
      }
    } else if (GetWindowTextLengthW(fieldControls[index]) == 0) {
      return false;
    }
  }
  return true;
}

void QuestionWindow::updateChoices() {
  const BOOL enabled = complete() ? TRUE : FALSE;
  for (const HWND button : choiceButtons) {
    EnableWindow(button, enabled);
  }
}

std::string QuestionWindow::fieldValue(std::size_t index) const {
  const QuestionField& field = question.fields[index];
  if (field.kind == "pick") {
    const LRESULT chosen = SendMessageW(fieldControls[index], CB_GETCURSEL, 0, 0);
    return chosen == CB_ERR ? std::string() : field.options[static_cast<std::size_t>(chosen)];
  }
  const int length = GetWindowTextLengthW(fieldControls[index]);
  std::wstring typed(static_cast<std::size_t>(length) + 1, L'\0');
  GetWindowTextW(fieldControls[index], typed.data(), length + 1);
  typed.resize(static_cast<std::size_t>(length));
  std::string value = narrow(typed);
  SecureZeroMemory(typed.data(), typed.size() * sizeof(wchar_t));
  return value;
}

void QuestionWindow::finish(int choice) {
  if (done) {
    return;
  }
  done = true;
  if (choice < 0) {
    outcome = question.reveals() ? "closed" : "cancelled";
  } else {
    outcome = "answered choice=" + percentEncoded(question.choices[static_cast<std::size_t>(choice)]);
    for (std::size_t index = 0; index < question.fields.size(); ++index) {
      const QuestionField& field = question.fields[index];
      std::string value = fieldValue(index);
      if (field.kind == "secret") {
        outcome += " secret=" + field.name;
      } else {
        outcome += " field=" + field.name + "," + field.kind + "," + percentEncoded(value);
      }
      if (question.secret && !value.empty()) {
        entry.emplace_back(field.name, value);
      }
      wipe(value);
    }
    if (question.secret) {
      entry.insert(entry.end(), question.notes.begin(), question.notes.end());
      outcome += " saved=" + percentEncoded(question.secret->path);
    }
  }
  for (std::size_t index = 0; index < question.fields.size(); ++index) {
    if (question.fields[index].kind == "secret" || question.fields[index].kind == "reveal") {
      SetWindowTextW(fieldControls[index], L"");
    }
  }
  ShowWindow(window, SW_HIDE);
  PostMessageW(bodyWindow, questionMessage, reinterpret_cast<WPARAM>(window), 0);
}

void QuestionWindow::toggleShown(std::size_t index) {
  const HWND field = fieldControls[index];
  const bool hidden = SendMessageW(field, EM_GETPASSWORDCHAR, 0, 0) != 0;
  SendMessageW(field, EM_SETPASSWORDCHAR, hidden ? 0 : hiddenCharacter, 0);
  SetWindowTextW(showButtons[index], hidden ? hideGlyph : showGlyph);
  setTip(showButtons[index], hidden ? L"Hide" : L"Show");
  InvalidateRect(field, nullptr, TRUE);
}

namespace {

bool putClipboardData(UINT format, const void* data, std::size_t size) {
  const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
  if (memory == nullptr) {
    return false;
  }
  void* target = GlobalLock(memory);
  memcpy(target, data, size);
  GlobalUnlock(memory);
  if (SetClipboardData(format, memory) == nullptr) {
    GlobalFree(memory);
    return false;
  }
  return true;
}

}

// The copy is marked for Windows to keep out of clipboard history and cloud clipboard sync, as password managers do.
void QuestionWindow::copyShown(std::size_t index) {
  const HWND field = fieldControls[index];
  const int length = GetWindowTextLengthW(field);
  std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
  GetWindowTextW(field, text.data(), length + 1);
  bool copied = false;
  if (OpenClipboard(window)) {
    const DWORD refused = 0;
    copied = EmptyClipboard() && putClipboardData(CF_UNICODETEXT, text.data(), text.size() * sizeof(wchar_t))
      && putClipboardData(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"), &refused, sizeof(refused))
      && putClipboardData(RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"), &refused, sizeof(refused))
      && putClipboardData(RegisterClipboardFormatW(L"CanUploadToCloudClipboard"), &refused, sizeof(refused));
    CloseClipboard();
  }
  SecureZeroMemory(text.data(), text.size() * sizeof(wchar_t));
  SetWindowTextW(copyButtons[index], copied ? copiedGlyph : notCopiedGlyph);
  setTip(copyButtons[index], copied ? L"Copied" : L"Not copied: the clipboard was busy; try again");
}

// An icon button says what it does in a tip under the pointer.
void QuestionWindow::addTip(HWND button, const wchar_t* words) {
  if (tips == nullptr) {
    tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT,
      CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (tips == nullptr) {
      throw windowsFailure("create the buttons' tips");
    }
    if (dark) {
      check(SetWindowTheme(tips, L"DarkMode_Explorer", nullptr), "darken the tips");
    }
  }
  TTTOOLINFOW tool{};
  tool.cbSize = sizeof(tool);
  tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
  tool.hwnd = window;
  tool.uId = reinterpret_cast<UINT_PTR>(button);
  tool.lpszText = const_cast<wchar_t*>(words);
  if (!SendMessageW(tips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool))) {
    throw std::runtime_error("could not give a button its tip");
  }
}

void QuestionWindow::setTip(HWND button, const wchar_t* words) {
  TTTOOLINFOW tool{};
  tool.cbSize = sizeof(tool);
  tool.hwnd = window;
  tool.uId = reinterpret_cast<UINT_PTR>(button);
  tool.lpszText = const_cast<wchar_t*>(words);
  SendMessageW(tips, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
}
