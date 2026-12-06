#pragma once
#include <windows.h>

inline constexpr UINT restoreWindowFocusMessage=WM_APP+21;

LRESULT handleWindowNotify(HWND h,LPARAM l);
LRESULT handleWindowLifecycleMessage(HWND h,UINT msg,WPARAM w,LPARAM l);
LRESULT handleWindowInputMessage(HWND h,UINT msg,WPARAM w,LPARAM l);
LRESULT handleWindowPaintMessage(HWND h,UINT msg,WPARAM w,LPARAM l);
LRESULT handleWindowAsyncMessage(HWND h,UINT msg,WPARAM w,LPARAM l);
