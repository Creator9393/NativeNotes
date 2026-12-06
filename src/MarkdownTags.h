#pragma once
#include "ThemePalette.h"
#include "MarkdownBlocks.h"
#include <windows.h>
#include <string>
#include <vector>

bool markdownTagInFence(const std::string& text,size_t bytePosition);

struct MarkdownTag { size_t first,end; std::wstring name; };
std::vector<MarkdownTag> markdownTags(const std::wstring& line,bool draft=false);
std::vector<std::wstring> markdownDocumentTags(const std::string& text);
inline constexpr int markdownTagStyle=120;
