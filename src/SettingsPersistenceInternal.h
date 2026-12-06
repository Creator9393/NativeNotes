#pragma once
#include <windows.h>
#include <string>

inline bool validStateUtf8(const std::string& text) {
    return text.find('\0')==std::string::npos && (text.empty() ||
        MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0)>0);
}
