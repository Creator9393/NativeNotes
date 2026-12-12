#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct ShortcutEntry { std::wstring category,action,key; };
void setHelpAccelerators(HACCEL table);
std::vector<ShortcutEntry> collectShortcuts(HMENU menu,HACCEL table);
HWND showShortcutList(HWND owner);
void refreshShortcutListTheme();
const wchar_t* appVersion();
std::wstring appWindowTitle();
std::wstring appBuildTime();
std::wstring aboutText();
std::wstring windowsDisplayName(unsigned long major,unsigned long minor,unsigned long build);
std::wstring debugInformation(HWND owner);
using DebugClipboardSink=bool(*)(HWND,const std::wstring&);
bool copyDebugInformation(HWND owner,bool showConfirmation=true,DebugClipboardSink sink=nullptr);
