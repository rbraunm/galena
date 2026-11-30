#pragma once

#include <string>

#include <windows.h>

std::wstring defaultPlacePath();
bool readPlace(const std::wstring& path, POINT& place);
void writePlace(const std::wstring& path, POINT place);
