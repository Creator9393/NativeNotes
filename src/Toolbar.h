#pragma once
#include <windows.h>
constexpr int toolbarButtonCount=17;
RECT toolbarButtonRect(int index,int width);
int toolbarButtonCommand(int index);
bool toolbarButtonActive(int index);
const wchar_t* toolbarButtonTip(int index);
void updateToolbarTooltips();
LRESULT CALLBACK toolbarProc(HWND h,UINT msg,WPARAM w,LPARAM l);
