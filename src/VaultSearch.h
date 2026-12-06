#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>

extern HWND vaultResultsTree, vaultBackButton, vaultCancelButton;
extern HWND vaultCaseButton, vaultWordButton, vaultRegexButton;
void createVaultSearchControls(HWND parent,HINSTANCE instance);
struct VaultSearchHeaderLayout {
    RECT back,cancel,matchCase,word,regex,status,results;
    int minimumWidth{};
};
VaultSearchHeaderLayout measureVaultSearchHeader(HDC dc,HFONT font,int dpi,int side,int treeHeight,const wchar_t* statusText);
int vaultSearchMinimumWidth(HWND owner);
void layoutVaultSearchControls(int sidebarWidth,int treeHeight,bool collapsed);
void themeVaultSearchControls();
void paintVaultSearchHeader(HDC dc,int sidebarWidth);
bool paintVaultSearchButton(const DRAWITEMSTRUCT& item);
LRESULT handleVaultSearchNotify(NMHDR* notification);
bool vaultSearchVisible();
const std::wstring& vaultSearchStatusLine();
void showVaultSearch();
void leaveVaultSearch();
void scheduleVaultSearch();
void runVaultSearch();
void cancelVaultSearch();
void receiveVaultSearchProgress(WPARAM generation);
void receiveVaultSearchResults(WPARAM generation);
void handleVaultSearchNavigation();
void stopVaultSearchWorker();
