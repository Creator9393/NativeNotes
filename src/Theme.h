#pragma once
#include <windows.h>
void applyWindowIcon();
void styleMenuItems(HMENU menu);
void themeMenu();
void themeEditor(HWND h);
void themeEditor(HWND h,bool editorReadMode);
void applyEditorViewOptions(HWND h);
HBITMAP treeIconBitmap(int size,bool folder,COLORREF ink);
void updateTreeIcons();
void themeFolder();
