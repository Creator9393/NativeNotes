#pragma once
#include <windows.h>

using SplitterDrag = void (*)(HWND owner,int horizontalDelta);
HWND createVerticalSplitter(HWND owner,SplitterDrag drag,void (*finished)()=nullptr);
void redrawPanelSplitters(HWND owner);
