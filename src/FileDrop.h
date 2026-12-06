#pragma once
#include <windows.h>
#include <shellapi.h>
#include <oleidl.h>

bool installFileDrops(HWND owner);
void removeFileDrops(HWND owner);
void installEditorFileDrop(HWND edit);
void installFileDropSurface(HWND window);
// AddRef'd pointer to the actual OLE delegate registered for this window.
IDropTarget* acquireFileDropTarget(HWND window);
void receiveLegacyFileDrop(HWND source,HDROP drop);
void dispatchFileDrops(HWND owner);
inline constexpr UINT fileDropMessage=WM_APP+15;
