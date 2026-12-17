#pragma once

#include <filesystem>
#include <optional>
#include <string>

std::string narrow(const std::wstring& text);
std::wstring widen(const std::string& bytes);
std::optional<std::string> readText(const std::filesystem::path& path);
std::string trimmed(const std::string& text);
