#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "SyntaxHighlight.h"
enum class TextEncoding { Utf8, Utf8Bom, Utf16Le, Utf16Be, Cp949, ShiftJis };
// Revision of the actual file read, not just the path's current timestamp.
struct FileRevision {
    bool known{},exists{};
    DWORD volume{},indexHigh{},indexLow{};
    ULONGLONG size{},write{},change{};
};
struct Document { HWND edit{}; std::wstring path; bool dirty{}; bool bom{}; bool recovered{}; std::vector<std::vector<int>> tableEdges; std::wstring lineEnding{L"CRLF"}; size_t characters{}; bool pinned{}; POINT previewScroll{}; bool previewScrollValid{}; bool readMode{}; TextEncoding encoding{TextEncoding::Utf8}; SyntaxLanguage languageOverride{SyntaxLanguage::Auto}; int pane{}; LONG previewTop{-1},previewTopY{}; FileRevision revision{}; };
LRESULT sci(HWND h, unsigned int msg, WPARAM w=0, LPARAM l=0);
std::wstring editorLineEnding(HWND edit);
std::wstring firstLineTitle(HWND edit);
std::wstring documentName(const Document& d);
std::wstring title(const Document& d);
std::wstring tabLabel(const Document& d);
void updateTitle();
void showTabList(HWND h);
int tabCloseHit(HWND h,int x,int y);
int tabPinHit(HWND h,int x,int y);
void paintTabItem(HDC dc,const RECT& box,int index,bool selected);
LRESULT CALLBACK tabPaintProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR);
void selectDocument(int index);
void restorePreviewScroll(int index);
void capturePreviewPosition(int index,HWND reader);
void switchTab(int direction);
bool moveTab(int from,int to);
void setTabPinned(int index,bool pinned);
void normalizePinnedTabs();
int tabDropSlotAtX(HWND tabControl,int x);
bool scrollTabList(HWND tabControl,int direction);
void themeTabScrollButtons(HWND tabControl);
std::string selectedEditorText(HWND edit);
void newDocument(const std::wstring& path=L"", const std::string& contents="", bool bom=false);
HWND createEditorControl();
bool confirmSave(int i);
void closeDocument(int index=-1);
#include "FileActions.h"
#include "NoteActions.h"
#include "ViewActions.h"
