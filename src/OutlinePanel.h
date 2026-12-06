#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
struct OutlineHeading { int level{},line{}; size_t byteOffset{}; std::wstring text; };
std::vector<OutlineHeading> parseOutline(const std::string& bytes);
HWND createOutline(HWND owner);
void showOutline(bool visible);
HWND outlineWindow();
void themeOutline();
void refreshOutline(bool force=false);
void scheduleOutlineRefresh(HWND edit);
void updateOutlineHighlight();
bool navigateOutlineHeading(size_t index);
bool handleOutlineNotify(NMHDR* header,LRESULT& result);
inline constexpr UINT_PTR outlineRefreshTimer=0x6A15;
