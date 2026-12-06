#pragma once
#include <windows.h>
bool isNativeTextInput(HWND window);
bool textInputOwnsShortcut(HWND window,UINT message,WPARAM key,bool controlDown,bool altDown);
void handleEditAction(WPARAM w);
