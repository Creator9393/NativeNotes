#pragma once
#include <windows.h>
#include <string>

HMENU buildTreeContextMenu(bool folder);
HMENU buildEmptyTreeContextMenu();
std::wstring createRootNoteFile();
std::wstring createRootSubfolder();
HMENU buildEditorContextMenu();
HMENU buildPreviewContextMenu(bool hasLink);
void showTreeContextMenu(const std::wstring& path,POINT point);
HMENU buildVaultHeaderMenu();
void showVaultHeaderMenu(POINT point);
bool moveTreeFileToFolder(const std::wstring& path,const std::wstring& folder);
void showEditorContextMenu(HWND editor,POINT point);
void showPreviewContextMenu(HWND view,POINT point);
