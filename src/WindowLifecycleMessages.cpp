#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "UiTextLayout.h"
#include "../resources/MenuUiStrings.h"
#include "FileDrop.h"
#include "AutoScroll.h"
#include "SplitView.h"
#include "OutlinePanel.h"
#include "LocalGraphPanel.h"
#include "ThemePalette.h"
#include <windows.h>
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
#include "PreviewImages.h"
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
#include "VaultIndex.h"
#include "Folding.h"
#include "SyntaxHighlight.h"

namespace {
HWND focusOwner{},lastKeyboardChild{};
HHOOK childFocusHook{};
bool focusRestorePending=false,focusRestorePosted=false,focusMinimized=false;

bool restorableChild(HWND owner,HWND child) {
    if(!owner || !child || !IsWindow(child) || !IsChild(owner,child)) return false;
    // Check the control and its child ancestors, not the owner's visibility:
    // the frame can still be in the middle of being shown/restored.
    for(HWND window=child;window && window!=owner;window=GetParent(window))
        if(!(GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE) || !IsWindowEnabled(window)) return false;
    return true;
}
bool rememberChildFocus(HWND child) {
    if(!restorableChild(focusOwner,child)) return false;
    lastKeyboardChild=child; return true;
}
LRESULT CALLBACK observeChildFocus(int code,WPARAM w,LPARAM l) {
    const auto result=CallNextHookEx(childFocusHook,code,w,l);
    if(result==0 && focusOwner) {
        if(code==HCBT_SETFOCUS) {
            if(!rememberChildFocus(reinterpret_cast<HWND>(w)))
                rememberChildFocus(reinterpret_cast<HWND>(l));
        } else if(code==HCBT_DESTROYWND && reinterpret_cast<HWND>(w)==lastKeyboardChild) {
            HWND parent=GetParent(lastKeyboardChild);
            lastKeyboardChild=nullptr;
            rememberChildFocus(parent);
        }
    }
    return result;
}
void stopFocusTracking() {
    if(childFocusHook) UnhookWindowsHookEx(childFocusHook);
    childFocusHook=nullptr; focusOwner=lastKeyboardChild=nullptr;
    focusRestorePending=focusRestorePosted=focusMinimized=false;
}
void startFocusTracking(HWND owner) {
    stopFocusTracking();
    focusOwner=owner;
    // Observe only this GUI thread's focus/destruction transitions for our
    // own child HWNDs (including dynamically created pane/panel controls).
    // Deactivation messages alone may arrive after focus has been cleared.
    childFocusHook=SetWindowsHookExW(WH_CBT,observeChildFocus,nullptr,GetCurrentThreadId());
}
HWND activeContentFocus(HWND owner) {
    const int pane=activePane(),index=selectedPaneDocument(pane);
    if(index>=0 && index<static_cast<int>(documents.size())) {
        HWND surface=documents[index].readMode?paneReader(pane):documents[index].edit;
        if(restorableChild(owner,surface)) return surface;
    }
    auto frame=paneFrame(pane);
    return restorableChild(owner,frame)?frame:nullptr;
}
void restoreChildFocus(HWND owner) {
    if(owner!=focusOwner || !focusRestorePending || focusMinimized || IsIconic(owner) ||
       !IsWindowEnabled(owner) || GetActiveWindow()!=owner) return;
    auto current=GetFocus();
    // A click, an explicit focus change, or a dialog may already have
    // chosen the correct target. Never override it with a saved HWND.
    if(rememberChildFocus(current) || (current && current!=owner && !IsChild(owner,current))) return;
    HWND target=restorableChild(owner,lastKeyboardChild)?lastKeyboardChild:activeContentFocus(owner);
    if(target) {
        // SetFocus lets Scintilla/RichEdit restore their own caret/focus
        // state, without reselecting a tab or rewriting any selection.
        SetFocus(target);
        rememberChildFocus(GetFocus());
    }
}
void queueChildFocusRestore(HWND owner) {
    if(owner==focusOwner && focusRestorePending && !focusMinimized && !focusRestorePosted)
        focusRestorePosted=PostMessageW(owner,restoreWindowFocusMessage,0,0)!=FALSE;
}
void restoreAfterActivation(HWND owner) {
    restoreChildFocus(owner);
    // Check once more after the native activation/focus messages settle.
    // The callback preserves any child focus chosen in the meantime.
    queueChildFocusRestore(owner);
}
}

LRESULT handleWindowLifecycleMessage(HWND h,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case WM_CREATE: {
        mainWindow=h; startFocusTracking(h);
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_TAB_CLASSES|ICC_BAR_CLASSES|ICC_WIN95_CLASSES}; InitCommonControlsEx(&init);
        LoadLibraryW(L"Msftedit.dll");
        toolbar=CreateWindowExW(0,L"NativeNotesToolbar",L"",WS_CHILD|WS_VISIBLE,0,0,100,34,h,nullptr,GetModuleHandleW(nullptr),nullptr);
        tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_VISIBLE|TCS_TABS|TCS_OWNERDRAWFIXED|TCS_SINGLELINE,0,38,100,34,h,nullptr,GetModuleHandleW(nullptr),nullptr);
        tabListButton=CreateWindowExW(0,L"BUTTON",L"▾",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,38,28,34,h,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TAB_LIST)),GetModuleHandleW(nullptr),nullptr);
        sidebarToggle=CreateWindowExW(0,L"BUTTON",L"",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,0,0,20,32,h,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_SIDEBAR_TOGGLE)),GetModuleHandleW(nullptr),nullptr);
        filterBox=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL,8,8,200,26,h,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_FILTER)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(filterBox,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(tr(IDS_MUI_FILTER_CUE)));
        tree=CreateWindowExW(0,WC_TREEVIEWW,L"",WS_CHILD|WS_CLIPSIBLINGS|TVS_HASBUTTONS|TVS_NOHSCROLL|TVS_SHOWSELALWAYS|TVS_EDITLABELS,0,42,248,500,h,nullptr,GetModuleHandleW(nullptr),nullptr);
        TreeView_SetExtendedStyle(tree,TVS_EX_DOUBLEBUFFER,TVS_EX_DOUBLEBUFFER);
        createVaultSearchControls(h,GetModuleHandleW(nullptr));
        statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD|WS_VISIBLE|SBARS_SIZEGRIP,0,0,0,0,h,nullptr,GetModuleHandleW(nullptr),nullptr);
        preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_CLIPSIBLINGS|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|ES_NOHIDESEL,0,0,100,100,h,nullptr,GetModuleHandleW(nullptr),nullptr);
        SetWindowSubclass(preview,previewProc,1,0);
        installAutoScroll(preview,AutoScrollSurface::Reader);
        installAutoScroll(tree,AutoScrollSurface::Tree);
        auto control=[&](const wchar_t* cls,const wchar_t* label,int id,DWORD style) {
            return CreateWindowExW(0,cls,label,WS_CHILD|style,0,0,1,1,h,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        };
        findBox=control(L"EDIT",L"",ID_FIND_FIELD,ES_AUTOHSCROLL);
        SendMessageW(findBox,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(tr(IDS_MUI_FIND_CUE)));
        replaceBox=control(L"EDIT",L"",ID_REPLACE_FIELD,ES_AUTOHSCROLL);
        findPreviousButton=control(L"BUTTON",tr(IDS_MUI_FIND_PREVIOUS_BUTTON),ID_FIND_PREVIOUS,BS_OWNERDRAW);
        findButton=control(L"BUTTON",tr(IDS_MUI_FIND_NEXT_BUTTON),ID_FIND_NEXT,BS_OWNERDRAW);
        findCaseButton=control(L"BUTTON",L"Aa",ID_FIND_CASE,BS_OWNERDRAW);
        findWordButton=control(L"BUTTON",tr(IDS_MUI_FIND_WORD_BUTTON),ID_FIND_WORD,BS_OWNERDRAW);
        findRegexButton=control(L"BUTTON",L".*",ID_FIND_REGEX,BS_OWNERDRAW);
        replaceButton=control(L"BUTTON",tr(IDS_MUI_REPLACE_BUTTON),ID_REPLACE_ONE,BS_OWNERDRAW);
        replaceAllButton=control(L"BUTTON",tr(IDS_MUI_REPLACE_ALL_BUTTON),ID_REPLACE_ALL,BS_OWNERDRAW);
        findCloseButton=control(L"BUTTON",L"×",ID_FIND_CLOSE,BS_OWNERDRAW);
        findTips=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,
            CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,h,nullptr,GetModuleHandleW(nullptr),nullptr);
        for(const auto& tip : {std::pair{findCaseButton,tr(IDS_MUI_FIND_CASE_TIP)},
                               std::pair{findWordButton,tr(IDS_MUI_FIND_WORD_TIP)},
                               std::pair{findRegexButton,tr(IDS_MUI_FIND_REGEX_TIP)},
                               std::pair{findPreviousButton,tr(IDS_MUI_FIND_PREVIOUS_TIP)},
                               std::pair{findButton,tr(IDS_MUI_FIND_NEXT_TIP)},
                               std::pair{findCloseButton,tr(IDS_MUI_FIND_CLOSE_TIP)},
                               std::pair{replaceButton,tr(IDS_MUI_REPLACE_TIP)},
                               std::pair{replaceAllButton,tr(IDS_MUI_REPLACE_ALL_TIP)}}) {
            TTTOOLINFOW tool{}; tool.cbSize=TTTOOLINFOW_V2_SIZE; tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
            tool.hwnd=h; tool.uId=reinterpret_cast<UINT_PTR>(tip.first); tool.lpszText=const_cast<LPWSTR>(tip.second);
            SendMessageW(findTips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
        }
        for(int i=0;i<toolbarButtonCount;++i) {
            TTTOOLINFOW tool{}; tool.cbSize=TTTOOLINFOW_V2_SIZE; tool.uFlags=TTF_SUBCLASS;
            tool.hwnd=toolbar; tool.uId=static_cast<UINT_PTR>(i+1);
            RECT toolbarArea{}; GetClientRect(toolbar,&toolbarArea);
            tool.rect=toolbarButtonRect(i,toolbarArea.right);
            tool.lpszText=const_cast<LPWSTR>(toolbarButtonTip(i));
            SendMessageW(findTips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
        }
        for(const auto& tip : {std::pair{RECT{192,34,214,68},tr(IDS_MUI_NEW_NOTE_TIP)},
                               std::pair{RECT{218,34,242,68},tr(IDS_MUI_VAULT_MENU_TIP)}}) {
            TTTOOLINFOW tool{}; tool.cbSize=TTTOOLINFOW_V2_SIZE; tool.uFlags=TTF_SUBCLASS;
            tool.hwnd=h; tool.uId=static_cast<UINT_PTR>(20+tip.first.left); tool.rect=tip.first;
            tool.lpszText=const_cast<LPWSTR>(tip.second);
            SendMessageW(findTips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
        }
        TTTOOLINFOW tabListTip{}; tabListTip.cbSize=TTTOOLINFOW_V2_SIZE;
        tabListTip.uFlags=TTF_IDISHWND|TTF_SUBCLASS; tabListTip.hwnd=h;
        tabListTip.uId=reinterpret_cast<UINT_PTR>(tabListButton);
        tabListTip.lpszText=const_cast<LPWSTR>(tr(IDS_MUI_TABS_LIST_TIP));
        SendMessageW(findTips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tabListTip));
        TTTOOLINFOW sidebarTip{}; sidebarTip.cbSize=TTTOOLINFOW_V2_SIZE;
        sidebarTip.uFlags=TTF_IDISHWND|TTF_SUBCLASS; sidebarTip.hwnd=h;
        initializeVaultPanelSizing(h);
        sidebarTip.uId=reinterpret_cast<UINT_PTR>(sidebarToggle);
        sidebarTip.lpszText=const_cast<LPWSTR>(tr(IDS_MUI_VAULT_COLLAPSE_TIP));
        SendMessageW(findTips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&sidebarTip));
        SendMessageW(findTips,TTM_SETMAXTIPWIDTH,0,uiLayout::scale(400,uiLayout::dpi(h)));
        initializeStatusTooltip(h);
        findTicks=control(L"STATIC",L"",0,0);
        SetWindowSubclass(findTicks,findTicksProc,1,0);
        uiFont=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        uiBoldFont=CreateFontW(-16,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        SendMessageW(statusBar,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        SendMessageW(statusBar,SB_SETMINHEIGHT,uiLayout::measureWindow(statusBar,uiFont,L"Ag").cy+uiLayout::scale(6,uiLayout::dpi(h)),0);
        styleMenuItems(GetMenu(h)); themeMenu(); updateViewOptionMenus(h);
        SetWindowSubclass(tabs,tabPaintProc,1,0);
        SendMessageW(tabs,TCM_SETMINTABWIDTH,0,96);
        SendMessageW(tabs,TCM_SETPADDING,0,MAKELPARAM(6,0));
        SetWindowSubclass(statusBar,statusPaintProc,1,0);
        SendMessageW(tree,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        for(HWND child:{vaultResultsTree,vaultBackButton,vaultCancelButton,vaultCaseButton,vaultWordButton,vaultRegexButton}) SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        SendMessageW(tabs,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        SendMessageW(tabListButton,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        SendMessageW(filterBox,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        for (HWND child : {findBox,replaceBox,findPreviousButton,findButton,findCaseButton,findWordButton,findRegexButton,replaceButton,replaceAllButton,findCloseButton}) SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        SetWindowSubclass(findBox,findFieldProc,1,0);
        SetWindowSubclass(replaceBox,findFieldProc,2,0);
        searchThread=std::thread(searchWorker);
        themeFolder();
        SetPropW(h,L"NativeNotesVaultIndex",reinterpret_cast<HANDLE>(1));
        refreshTree();
        SendMessageW(statusBar,SB_SETBKCOLOR,0,themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark));
        SetTimer(h,2,15000,nullptr);
        PostMessageW(h,WM_APP+3,0,0);
        installFileDrops(h);
        newDocument(); return 0;
    }
    case WM_ACTIVATE: {
        if(LOWORD(w)==WA_INACTIVE) {
            rememberChildFocus(GetFocus());
            focusRestorePending=false;
            if(HIWORD(w)) focusMinimized=true;
            return DefWindowProcW(h,msg,w,l);
        }
        rememberChildFocus(GetFocus());
        focusMinimized=HIWORD(w)!=0 || IsIconic(h);
        focusRestorePending=true;
        // DefWindowProc normally assigns focus to the frame itself.
        const auto result=DefWindowProcW(h,msg,w,l);
        restoreAfterActivation(h);
        return result;
    }
    case WM_ACTIVATEAPP:
        if(w) {
            refreshTreeIfHiddenSettingChanged();
            if(GetActiveWindow()==h) { focusRestorePending=true; restoreAfterActivation(h); }
        } else {
            rememberChildFocus(GetFocus());
            focusRestorePending=false;
            cancelAutoScroll();
        }
        return DefWindowProcW(h,msg,w,l);
    case WM_SETFOCUS: {
        const auto result=DefWindowProcW(h,msg,w,l);
        queueChildFocusRestore(h);
        return result;
    }
    case restoreWindowFocusMessage:
        focusRestorePosted=false;
        if(!focusMinimized && !IsIconic(h)) {
            restoreChildFocus(h);
            focusRestorePending=false;
        }
        return 0;
    case WM_SIZE: {
        const bool wasMinimized=focusMinimized;
        if(w==SIZE_MINIMIZED) {
            rememberChildFocus(GetFocus());
            focusMinimized=true;
        } else if(w==SIZE_RESTORED || w==SIZE_MAXIMIZED) {
            focusMinimized=false;
            if(wasMinimized && GetActiveWindow()==h) focusRestorePending=true;
        }
        layout();
        if(wasMinimized && !focusMinimized) restoreAfterActivation(h);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        RECT minimum{0,0,480,360};
        AdjustWindowRectEx(&minimum,static_cast<DWORD>(GetWindowLongPtrW(h,GWL_STYLE)),GetMenu(h)!=nullptr,
                           static_cast<DWORD>(GetWindowLongPtrW(h,GWL_EXSTYLE)));
        auto* bounds=reinterpret_cast<MINMAXINFO*>(l);
        bounds->ptMinTrackSize.x=minimum.right-minimum.left;
        bounds->ptMinTrackSize.y=minimum.bottom-minimum.top;
        return 0;
    }
    case WM_CLOSE:
        cancelAutoScroll();
        {
        int selectedBeforeClose=active;
        for (int i=0;i<static_cast<int>(documents.size());++i) if (!confirmSave(i)) return 0;
        if(selectedBeforeClose>=0 && selectedBeforeClose<static_cast<int>(documents.size()) && active!=selectedBeforeClose)
            selectDocument(selectedBeforeClose);
        writeSession();
        saveTreeState();
        saveSettings();
        DestroyWindow(h); return 0;
        }
    case WM_DESTROY:
        stopFocusTracking();
        cancelAutoScroll();
        stopPreviewImages();
        removeFileDrops(h);
        stopSplitView();
        KillTimer(h,outlineRefreshTimer);
        KillTimer(h,localGraphRefreshTimer);
        RemovePropW(h,L"NativeNotesVaultIndex"); dismissVaultIndexToast(h); stopVaultIndex();
        KillTimer(h,1); KillTimer(h,2); KillTimer(h,3); stopVaultSearchWorker(); ++searchGeneration;
        { std::lock_guard lock(searchMutex); searchStop=true; }
        searchWake.notify_one();
        if (searchThread.joinable()) searchThread.join();
        if(treeIcons) ImageList_Destroy(treeIcons);
        if(currentSmallIcon) { DestroyIcon(currentSmallIcon); currentSmallIcon=nullptr; }
        if(currentBigIcon) { DestroyIcon(currentBigIcon); currentBigIcon=nullptr; }
        if (uiBoldFont) DeleteObject(uiBoldFont); if (uiFont) DeleteObject(uiFont); if (filterBrush) DeleteObject(filterBrush); if(menuBrush) DeleteObject(menuBrush); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
