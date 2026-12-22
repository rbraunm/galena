#pragma once

#include <optional>
#include <string>
#include <vector>

#include <windows.h>

#include "secretStore.h"

inline constexpr UINT questionMessage = WM_APP + 5;
inline constexpr UINT secretSavedMessage = WM_APP + 6;
inline constexpr UINT secretReadMessage = WM_APP + 7;

struct QuestionField {
  std::string kind;
  std::string name;
  std::string label;
  std::string initial;
  bool required = true;
  std::vector<std::string> options;
};

struct Question {
  std::string title;
  std::string detail;
  std::vector<QuestionField> fields;
  std::vector<std::string> choices;
  std::optional<SecretTarget> secret;
  SecretEntry notes;
  bool reveals() const;
};

std::string percentEncoded(const std::string& text);
std::string percentDecoded(const std::string& text);
Question parseQuestion(const std::string& spec);

// The window a waiting question opens in, on the person's click. It tells the body it is done with questionMessage and its handle;
// the body then takes the outcome: "cancelled" ("closed" for one that only reveals secrets), or "answered choice=<chosen> field=<name>,<kind>,<value>...", every
// value percent-encoded. A question with a secret answers "answered choice=<chosen> field=... secret=<name>...
// saved=<path>" with no secret's value in it, and hands the entry for OpenBao over apart, by takeEntry.
class QuestionWindow {
 public:
  QuestionWindow(const Question& asked, const SecretEntry& revealed, HWND notified, bool shown);
  ~QuestionWindow();
  QuestionWindow(const QuestionWindow&) = delete;
  QuestionWindow& operator=(const QuestionWindow&) = delete;
  HWND handle() const { return window; }
  std::string takeOutcome();
  SecretEntry takeEntry();

 private:
  static LRESULT CALLBACK route(HWND target, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT handle(HWND target, UINT message, WPARAM wParam, LPARAM lParam);
  HWND addControl(const wchar_t* className, const std::wstring& text, DWORD style, DWORD extendedStyle, int id, HFONT chosenFont);
  int textHeight(const std::wstring& text, HFONT chosenFont, int width) const;
  int textWidth(const std::wstring& text) const;
  void layOut();
  bool complete() const;
  void updateChoices();
  std::string fieldValue(std::size_t index) const;
  void finish(int choice);
  LRESULT colorControl(HDC context, bool field) const;
  void toggleShown(std::size_t index);
  void copyShown(std::size_t index);
  void addTip(HWND button, const wchar_t* words);
  void setTip(HWND button, const wchar_t* words);

  Question question;
  HWND bodyWindow;
  HWND window = nullptr;
  HFONT font = nullptr;
  HFONT titleFont = nullptr;
  HFONT iconFont = nullptr;
  HWND tips = nullptr;
  UINT dpi = 96;
  bool dark = false;
  COLORREF textColor = 0;
  COLORREF backgroundColor = 0;
  COLORREF fieldColor = 0;
  HBRUSH backgroundBrush = nullptr;
  HBRUSH fieldBrush = nullptr;
  HWND titleLabel = nullptr;
  HWND detailLabel = nullptr;
  std::vector<HWND> fieldLabels;
  std::vector<HWND> fieldControls;
  std::vector<HWND> choiceButtons;
  HWND cancelButton = nullptr;
  std::vector<HWND> showButtons;
  std::vector<HWND> copyButtons;
  wchar_t hiddenCharacter = 0;
  bool done = false;
  std::string outcome;
  SecretEntry entry;
};
