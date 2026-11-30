#pragma once

#include <filesystem>
#include <string>

#include <windows.h>

std::filesystem::path localFolder();
bool readPlace(const std::wstring& path, POINT& place);
void writePlace(const std::wstring& path, POINT place);
