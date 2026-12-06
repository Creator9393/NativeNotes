#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "UiTextLayout.h"
#include "../resources/MenuUiStrings.h"
#include "ThemePalette.h"
#include <windows.h>
#include "BacklinkPanel.h"
#include "SplitView.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <richedit.h>
#include <memory>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <algorithm>
#include <array>
#include <regex>
#include <cwctype>
#include <cstdint>
#include "Scintilla.h"
#include "SciLexer.h"
#include "TextUtil.h"
#include "AppState.h"
#include "Theme.h"
#include "Toolbar.h"
#include "ScreenLayout.h"
#include "Ids.h"
#include "SettingsSession.h"
#include "Documents.h"
#include "MarkdownPreview.h"
#include "FindReplace.h"
#include "StatusBar.h"
#include "Commands.h"
#include "WindowMessageHandlers.h"
#include "FileTree.h"
#include "ContextMenus.h"
#include "VaultSearch.h"
#include "Folding.h"
#include "SyntaxHighlight.h"

static void paintWindowClient(HWND h,HDC dc) {
    RECT r{}; GetClientRect(h,&r);
    if (!focusMode && vaultSearchVisible() && !sidebarCollapsed) paintVaultSearchHeader(dc,sidebarWidth(r.right));
    if (!focusMode && !rootFolder.empty() && !sidebarCollapsed && !vaultSearchVisible()) {
        int side=sidebarWidth(r.right);
        auto header=vaultHeaderRects(side);
        SetBkMode(dc,TRANSPARENT); SetTextColor(dc,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
        HFONT old=reinterpret_cast<HFONT>(SelectObject(dc,uiFont));
        auto folderName=std::filesystem::path(rootFolder).filename().wstring();
        std::wstring heading=uiFormat(IDS_MUI_VAULT_HEADING,{folderName});
        if(uiLayout::measure(dc,uiFont,heading.c_str()).cx>header.title.right-header.title.left) heading=folderName;
        DrawTextW(dc,heading.c_str(),-1,&header.title,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);

        SetTextColor(dc,parentVaultFolder().empty()?(themeColor(Tone::Muted,dark?RGB(94,94,94):RGB(166,166,166),dark)):(themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark)));
        DrawTextW(dc,L"↑",-1,&header.parent,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        SetTextColor(dc,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
        DrawTextW(dc,L"＋",-1,&header.add,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        DrawTextW(dc,L"···",-1,&header.more,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        SelectObject(dc,old);
    }
    int side=focusMode?0:sidebarWidth(r.right);
    if(!focusMode) {
        RECT separator{max(0,side-2),34,side,sidebarCollapsed?r.bottom-24:68};
        HBRUSH separatorBrush=CreateSolidBrush(themeColor(Tone::Divider,dark?RGB(78,78,78):RGB(170,170,170),dark));
        FillRect(dc,&separator,separatorBrush); DeleteObject(separatorBrush);
    }
    HBRUSH border=CreateSolidBrush(themeColor(Tone::Border,dark?RGB(56,56,56):RGB(212,212,212),dark));
    if(!focusMode && !sidebarCollapsed) { RECT filterFrame{9,68,sidebarWidth(r.right)-9,99}; FrameRect(dc,&filterFrame,border); }
    if(findVisible) {
        auto count=findRegexError?std::wstring(tr(IDS_MUI_REGEX_ERROR)):std::to_wstring(findCurrent)+L"/"+std::to_wstring(findTotal);
        auto bar=measureDocumentFindBar(dc,uiFont,uiLayout::dpi(h),r.right,side,focusMode?4:72,replaceVisible,count.c_str());
        HBRUSH focus=CreateSolidBrush(themeColor(Tone::Link,dark?RGB(76,162,230):RGB(15,108,189),dark));
        FrameRect(dc,&bar.frame,focus); DeleteObject(focus);
        HBRUSH countBackground=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark));
        FillRect(dc,&bar.count,countBackground); DeleteObject(countBackground);
        SetBkMode(dc,TRANSPARENT); SetTextColor(dc,findRegexError?(themeColor(Tone::Error,dark?RGB(241,112,123):RGB(196,43,28),dark)):(themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark)));
        HFONT old=static_cast<HFONT>(SelectObject(dc,uiFont));
        DrawTextW(dc,count.c_str(),-1,&bar.count,DT_SINGLELINE|DT_VCENTER|DT_RIGHT|DT_NOPREFIX);
        SelectObject(dc,old);
        if(replaceVisible) FrameRect(dc,&bar.replaceFrame,border);
    }
    DeleteObject(border);
}

LRESULT handleWindowPaintMessage(HWND h,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case WM_ERASEBKGND: {
        RECT r{}; GetClientRect(h,&r);
        HBRUSH brush=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark));
        FillRect(reinterpret_cast<HDC>(w),&r,brush); DeleteObject(brush); return 1;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(h,&ps);
        paintWindowClient(h,dc);
        EndPaint(h,&ps); return 0;
    }
    case WM_PRINTCLIENT:
        SendMessageW(h,WM_ERASEBKGND,w,0);
        paintWindowClient(h,reinterpret_cast<HDC>(w)); return 0;
    case WM_MEASUREITEM: {
        auto* item=reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        if(item->CtlType==ODT_MENU) {
            auto* label=reinterpret_cast<std::wstring*>(item->itemData);
            bool top=std::find(topMenuLabels.begin(),topMenuLabels.end(),label)!=topMenuLabels.end();
            HDC dc=GetDC(h); HFONT old=reinterpret_cast<HFONT>(SelectObject(dc,uiFont));
            SIZE left{},right{};
            if(label) {
                auto tab=label->find(L'\t');
                GetTextExtentPoint32W(dc,label->c_str(),static_cast<int>(tab==std::wstring::npos?label->size():tab),&left);
                if(tab!=std::wstring::npos) GetTextExtentPoint32W(dc,label->c_str()+tab+1,static_cast<int>(label->size()-tab-1),&right);
            }
            SelectObject(dc,old); ReleaseDC(h,dc);
            const int dpi=uiLayout::dpi(h);
            auto s=[&](int value){return uiLayout::scale(value,dpi);};
            int width=left.cx+(right.cx?right.cx+s(69):s(53));
            item->itemWidth=top?left.cx+s(18):max(width,s(170));
            item->itemHeight=max(s(top?30:27),max(left.cy,right.cy)+s(8)); return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        auto* item=reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if(item->CtlType==ODT_MENU) {
            auto* label=reinterpret_cast<std::wstring*>(item->itemData);
            bool top=std::find(topMenuLabels.begin(),topMenuLabels.end(),label)!=topMenuLabels.end();
            bool selected=(item->itemState&ODS_SELECTED)!=0, disabled=(item->itemState&ODS_DISABLED)!=0;
            HBRUSH back=CreateSolidBrush(selected?themeColor(Tone::Hover,dark?RGB(47,47,47):RGB(230,230,230)):themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243)));
            FillRect(item->hDC,&item->rcItem,back); DeleteObject(back);
            if(label) {
                const int dpi=uiLayout::dpi(h);
                auto s=[&](int n){return uiLayout::scale(n,dpi);};
                RECT textBox=item->rcItem; textBox.left+=s(top?7:29); textBox.right-=s(top?3:12);
                SetBkMode(item->hDC,TRANSPARENT);
                SetTextColor(item->hDC,disabled?(themeColor(Tone::Muted,dark?RGB(85,85,85):RGB(180,180,180),dark)):(themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark)));
                HFONT old=reinterpret_cast<HFONT>(SelectObject(item->hDC,uiFont));
                if(!top && (item->itemState&ODS_CHECKED)) {
                    RECT check=item->rcItem; check.left+=s(7); check.right=check.left+s(16);
                    DrawTextW(item->hDC,L"✓",-1,&check,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
                }
                auto tab=label->find(L'\t');
                if(tab==std::wstring::npos) DrawTextW(item->hDC,label->c_str(),-1,&textBox,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
                else {
                    std::wstring shortcut=label->substr(tab+1);
                    SIZE shortcutSize{}; GetTextExtentPoint32W(item->hDC,shortcut.c_str(),static_cast<int>(shortcut.size()),&shortcutSize);
                    RECT shortcutBox=textBox; shortcutBox.left=shortcutBox.right-shortcutSize.cx;
                    textBox.right=shortcutBox.left-s(24);
                    DrawTextW(item->hDC,label->substr(0,tab).c_str(),-1,&textBox,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
                    DrawTextW(item->hDC,shortcut.c_str(),-1,&shortcutBox,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
                }
                SelectObject(item->hDC,old);
            }
            return TRUE;
        }
        if(handleBacklinkDraw(*item) || paintVaultSearchButton(*item)) return TRUE;
        if (isPaneTab(item->hwndItem)) {
            int index=documentForTab(item->hwndItem,static_cast<int>(item->itemID));
            bool selected=index>=0 && index==selectedPaneDocument(paneOfTab(item->hwndItem));
            paintTabItem(item->hDC,item->rcItem,index,selected); return TRUE;
        }
        if(paneFromListButton(item->hwndItem)>=0) {
            HBRUSH bg=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(236,236,236),dark));
            FillRect(item->hDC,&item->rcItem,bg); DeleteObject(bg);
            RECT line=item->rcItem; line.right=line.left+1;
            HBRUSH edge=CreateSolidBrush(themeColor(Tone::Border,dark?RGB(56,56,56):RGB(212,212,212),dark));
            FillRect(item->hDC,&line,edge); DeleteObject(edge);
            SetBkMode(item->hDC,TRANSPARENT); SetTextColor(item->hDC,themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark));
            HFONT old=reinterpret_cast<HFONT>(SelectObject(item->hDC,uiFont));
            DrawTextW(item->hDC,L"▾",-1,&item->rcItem,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
            SelectObject(item->hDC,old); return TRUE;
        }
        if(item->hwndItem==sidebarToggle) {
            const bool hot=GetPropW(sidebarToggle,L"NativeNotesSidebarHover") || (item->itemState&ODS_SELECTED);
            HBRUSH bg=CreateSolidBrush(hot?themeColor(Tone::Hover,dark?RGB(57,57,57):RGB(222,232,242)):themeColor(Tone::Surface,dark?RGB(36,36,36):RGB(239,239,239)));
            FillRect(item->hDC,&item->rcItem,bg); DeleteObject(bg);
            HBRUSH edge=CreateSolidBrush(themeColor(Tone::Border,dark?RGB(76,76,76):RGB(188,188,188),dark));
            FrameRect(item->hDC,&item->rcItem,edge); DeleteObject(edge);
            SetBkMode(item->hDC,TRANSPARENT); SetTextColor(item->hDC,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
            HFONT old=reinterpret_cast<HFONT>(SelectObject(item->hDC,uiFont));
            DrawTextW(item->hDC,sidebarCollapsed?L"›":L"‹",-1,&item->rcItem,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
            SelectObject(item->hDC,old); return TRUE;
        }
        for(HWND button:{findPreviousButton,findButton,findCaseButton,findWordButton,findRegexButton,replaceButton,replaceAllButton,findCloseButton}) if(item->hwndItem==button) {
            bool on=(button==findCaseButton&&findCase)||(button==findWordButton&&findWord)||(button==findRegexButton&&findRegex);
            HBRUSH bg=CreateSolidBrush(on?themeColor(Tone::Hover,dark?RGB(47,47,47):RGB(230,230,230)):themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243))); FillRect(item->hDC,&item->rcItem,bg); DeleteObject(bg);
            auto label=uiLayout::windowText(button);
            SetBkMode(item->hDC,TRANSPARENT); SetTextColor(item->hDC,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
            HFONT old=reinterpret_cast<HFONT>(SelectObject(item->hDC,uiFont));
            DrawTextW(item->hDC,label.c_str(),-1,&item->rcItem,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
            SelectObject(item->hDC,old); return TRUE;
        }
        for (int i=0;i<7;++i) if(item->hwndItem==toolbarButtons[i]) {
            bool on=i==6&&readMode, disabled=(item->itemState&ODS_DISABLED)!=0;
            HBRUSH bg=CreateSolidBrush(on?themeColor(Tone::Hover,dark?RGB(47,47,47):RGB(230,230,230)):themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243)));
            FillRect(item->hDC,&item->rcItem,bg); DeleteObject(bg);
            auto label=uiLayout::windowText(item->hwndItem);
            SetBkMode(item->hDC,TRANSPARENT);
            SetTextColor(item->hDC,disabled?(themeColor(Tone::Muted,dark?RGB(85,85,85):RGB(180,180,180),dark)):(themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark)));
            HFONT old=reinterpret_cast<HFONT>(SelectObject(item->hDC,uiFont));
            DrawTextW(item->hDC,label.c_str(),-1,&item->rcItem,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
            SelectObject(item->hDC,old); return TRUE;
        }
        break;
    }
    case WM_CTLCOLORLISTBOX:
        if(l && GetDlgCtrlID(reinterpret_cast<HWND>(l))==ID_BACKLINK_LIST) {
            SetDCBrushColor(reinterpret_cast<HDC>(w),themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(245,245,245),dark));
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        break;
    case WM_CTLCOLOREDIT:
        if (reinterpret_cast<HWND>(l)==filterBox || reinterpret_cast<HWND>(l)==findBox || reinterpret_cast<HWND>(l)==replaceBox) {
            SetTextColor(reinterpret_cast<HDC>(w),themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
            SetBkColor(reinterpret_cast<HDC>(w),themeColor(Tone::Body,dark?RGB(26,26,26):RGB(255,255,255),dark));
            return reinterpret_cast<LRESULT>(filterBrush);
        }
        break;
    }
    return DefWindowProcW(h,msg,w,l);
}
