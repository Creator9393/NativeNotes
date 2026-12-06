#pragma once
#include <windows.h>

enum class AutoScrollSurface { Editor, Reader, Tree, List };
inline constexpr UINT_PTR autoScrollTimer=0x6A14;
void installAutoScroll(HWND window,AutoScrollSurface surface);
void cancelAutoScroll();
void refreshAutoScrollIndicator();
// One timer step, using screen coordinates of the current pointer.
void advanceAutoScroll(HWND window,POINT pointer);
