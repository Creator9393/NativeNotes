#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string_view>
#include <string>
#include <array>
size_t statusCharacterCount(std::string_view text);
struct StatusBarTextLayout { RECT text; std::array<RECT,6> fields; };
StatusBarTextLayout measureStatusBarText(HDC dc,HFONT font,int dpi,RECT area,const std::array<std::wstring,6>& fields);
void initializeStatusTooltip(HWND owner);
void updateStatus();
LRESULT CALLBACK statusPaintProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR);
