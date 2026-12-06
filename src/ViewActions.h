#pragma once
#include <windows.h>
#include "ThemePalette.h"
LRESULT CALLBACK editorWheelProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR);
void updateReadModeMenus(HWND h);
void updateViewOptionMenus(HWND h);
void handleViewAction(HWND h,WPARAM w);
void applyThemeSelection(HWND h,ThemePreset preset,bool night);
