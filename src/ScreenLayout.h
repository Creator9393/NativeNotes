#pragma once
#include <windows.h>
int sidebarWidth(int clientWidth);
void layout();
void initializeVaultPanelSizing(HWND owner);

struct VaultHeaderRects { RECT title,parent,add,more; };
VaultHeaderRects vaultHeaderRects(int width);
void redrawVaultHeader(HWND owner);
void redrawSidebarToggle();

struct DocumentFindBarLayout {
    RECT frame,input,count,previous,next,matchCase,word,regex,close,replaceFrame,replaceInput,replaceOne,replaceAll;
    int height{};
};
DocumentFindBarLayout measureDocumentFindBar(HDC dc,HFONT font,int dpi,int clientWidth,int side,int top,
                                           bool replacing,const wchar_t* countText);
