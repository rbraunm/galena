#pragma once

#include <string>
#include <vector>

#include <windows.h>

inline constexpr UINT questionMessage = WM_APP + 5;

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
};

std::string percentEncoded(const std::string& text);
std::string percentDecoded(const std::string& text);
Question parseQuestion(const std::string& spec);
void wipe(std::string& text);

// The window a waiting question opens in, on the person's click. It tells the body it is done with questionMessage;
// the body then takes the outcome: "cancelled", or "answered choice=<chosen> field=<name>,<kind>,<value>...", every
// value percent-encoded.
class QuestionWindow {
 public:
  QuestionWindow(const Question& asked, HWND notified, bool shown);
  ~QuestionWindow();
  QuestionWindow(const QuestionWindow&) = delete;
  QuestionWindow& operator=(const QuestionWindow&) = delete;
  HWND handle() const { return window; }
  std::string takeOutcome();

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

  Question question;
  HWND bodyWindow;
  HWND window = nullptr;
  HFONT font = nullptr;
  HFONT titleFont = nullptr;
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
  bool done = false;
  std::string outcome;
};
