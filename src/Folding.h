#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

struct MarkdownFoldLine { int level; bool header; };
std::vector<MarkdownFoldLine> markdownFoldLevels(const std::vector<std::string>& lines);
void configureFolding(HWND edit,bool markdown);
void themeFolding(HWND edit,bool dark,bool readMode);
void refreshMarkdownFolds(HWND edit);
void handleFoldMarginClick(HWND edit,int margin,std::intptr_t position);
void foldActiveDocument(int command);
