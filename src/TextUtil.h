#pragma once
#include <cstddef>
#include <string>

std::wstring detectLineEnding(const std::string& text);
std::wstring groupedNumber(size_t number);
std::string utf8(const std::wstring& value);
std::wstring wideUtf8(const std::string& value);
