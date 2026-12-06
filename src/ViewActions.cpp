#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include <windows.h>
#include "TagSearch.h"
#include "PreviewTagBadges.h"
#include "LargeDocument.h"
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
#include "FileTree.h"
#include "StatusBar.h"
#include "Commands.h"
#include "ContextMenus.h"
#include "HelpActions.h"
#include "WikiCompletion.h"
#include "PanelSplitter.h"
#include "AutoScroll.h"
#include "SplitView.h"
#include "OutlinePanel.h"
#include "LocalGraphPanel.h"

void applyThemeSelection(HWND h,ThemePreset preset,bool night) {
    themePreset=preset;
    dark=night;
    saveSettings();
    applyWindowIcon();
    for(auto& document:documents) themeEditor(document.edit,document.readMode);
    if(splitViewEnabled()) refreshSplitAppearance(); else if(readMode) updatePreviewKeepingPosition();
    if(findVisible) findNext(false,true);
    themeFolder();
    themeMenu();
    refreshShortcutListTheme();
    updateToolbarTooltips();
    SendMessageW(statusBar,SB_SETBKCOLOR,0,themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243)));
    redrawSidebarToggle();
    redrawPanelSplitters(h);
    redrawPreviewTagBadges();
    rethemeTagSearch();
    themeOutline();
    themeLocalGraph();
    refreshAutoScrollIndicator();
    RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ERASE|RDW_ALLCHILDREN|RDW_FRAME);
}

LRESULT CALLBACK editorWheelProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_SETFOCUS || msg==WM_LBUTTONDOWN || msg==WM_LBUTTONUP || msg==WM_RBUTTONDOWN || msg==WM_CONTEXTMENU)
        activatePaneForWindow(h);
    if(msg==WM_KEYDOWN && w==VK_ESCAPE && sci(h,SCI_AUTOCACTIVE)) {
        sci(h,SCI_AUTOCCANCEL); return 0;
    }
    if(msg==WM_KEYDOWN && (w==VK_BACK || w==VK_DELETE) && !sci(h,SCI_AUTOCACTIVE)) {
        auto result=DefSubclassProc(h,msg,w,l);
        refreshWikiCompletion(h);
        return result;
    }
    if(msg==WM_KEYDOWN && w==VK_ESCAPE && (findVisible || focusMode)) {
        if(findVisible) hideFind();
        else SendMessageW(mainWindow,WM_COMMAND,ID_FOCUS_MODE,0);
        return 0;
    }
    if(msg==WM_LBUTTONUP) {
        auto result=DefSubclassProc(h,msg,w,l);
        openEditorTagAt(h,l);
        return result;
    }
    if(msg==WM_CONTEXTMENU) {
        showEditorContextMenu(h,POINT{GET_X_LPARAM(l),GET_Y_LPARAM(l)});
        return 0;
    }
    if (msg==WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(w)&MK_CONTROL)) {
        static int wheelRemainder=0;
        wheelRemainder+=GET_WHEEL_DELTA_WPARAM(w);
        while (wheelRemainder>=WHEEL_DELTA) {
            SendMessageW(mainWindow,WM_COMMAND,ID_FONT_BIGGER,0);
            wheelRemainder-=WHEEL_DELTA;
        }
        while (wheelRemainder<=-WHEEL_DELTA) {
            SendMessageW(mainWindow,WM_COMMAND,ID_FONT_SMALLER,0);
            wheelRemainder+=WHEEL_DELTA;
        }
        return 0;
    }
    return DefSubclassProc(h,msg,w,l);
}


void updateReadModeMenus(HWND h) {
    HMENU menu=GetMenu(h);
    if(menu) {
        for(int id:{ID_TOOL_SAVE,ID_TOOL_UNDO,ID_TOOL_REDO,ID_BOLD,ID_ITALIC,ID_STRIKE,ID_INLINE_CODE,ID_LIST,ID_CHECKBOX,ID_LINK,
                    ID_EDIT_CUT,ID_EDIT_PASTE,ID_EDIT_DELETE,ID_EDIT_LINE_DUPLICATE,ID_EDIT_LINE_DELETE,
                    ID_EDIT_LINE_UP,ID_EDIT_LINE_DOWN,ID_EDIT_UPPER,ID_EDIT_LOWER,ID_EDIT_INDENT,
                    ID_EDIT_UNINDENT,ID_EDIT_EOL_CRLF,ID_EDIT_EOL_LF,ID_EDIT_EOL_CR,ID_SAVE})
            EnableMenuItem(menu,id,MF_BYCOMMAND|(readMode?MF_GRAYED:MF_ENABLED));
        DrawMenuBar(h);
    }
    if(toolbar) InvalidateRect(toolbar,nullptr,FALSE);
}

void updateViewOptionMenus(HWND h) {
    HMENU menu=GetMenu(h);
    HMENU view=menu?GetSubMenu(menu,3):nullptr;
    HMENU screenMode=view?GetSubMenu(view,0):nullptr;
    HMENU editorDisplay=view?GetSubMenu(view,1):nullptr;
    if(!screenMode || !editorDisplay) return;
    CheckMenuItem(editorDisplay,ID_VIEW_WRAP,MF_BYCOMMAND|(editorWrap?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(screenMode,ID_VIEW_ALWAYS_ON_TOP,MF_BYCOMMAND|(alwaysOnTop?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(screenMode,ID_FOCUS_MODE,MF_BYCOMMAND|(focusMode?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(screenMode,ID_SPLIT_VIEW,MF_BYCOMMAND|(splitViewEnabled()?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(editorDisplay,ID_VIEW_WHITESPACE,MF_BYCOMMAND|(showWhitespace?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(editorDisplay,ID_VIEW_EOL,MF_BYCOMMAND|(showLineEnds?MF_CHECKED:MF_UNCHECKED));
    CheckMenuItem(editorDisplay,ID_VIEW_ALL_SYMBOLS,MF_BYCOMMAND|((showWhitespace&&showLineEnds)?MF_CHECKED:MF_UNCHECKED));
}

void handleViewAction(HWND h,WPARAM w) {
    switch(LOWORD(w)) {
        case ID_SPLIT_VIEW: toggleSplitView(); break;
        case ID_FOCUS_MODE:
            capturePaneScrolls();
            focusMode=!focusMode;
            updateViewOptionMenus(h);
            layout(); InvalidateRect(h,nullptr,TRUE);
            if(readMode && preview) SetFocus(preview);
            else if(active>=0) SetFocus(documents[active].edit);
            break;
        case ID_SIDEBAR_TOGGLE: {
            sidebarCollapsed=!sidebarCollapsed;
            TTTOOLINFOW tip{}; tip.cbSize=TTTOOLINFOW_V2_SIZE; tip.hwnd=h;
            tip.uId=reinterpret_cast<UINT_PTR>(sidebarToggle);
            tip.lpszText=const_cast<LPWSTR>(sidebarCollapsed?tr(IDS_MUI_VAULT_EXPAND_TIP):tr(IDS_MUI_VAULT_COLLAPSE_TIP));
            SendMessageW(findTips,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tip));
            layout(); InvalidateRect(h,nullptr,TRUE); break;
        }
        case ID_THEME: {
            applyThemeSelection(h,themePreset,!dark); break;
        }
        case ID_FONT_BIGGER: case ID_FONT_SMALLER: case ID_FONT_RESET: {
            int next=LOWORD(w)==ID_FONT_RESET?14:editorFontSize+(LOWORD(w)==ID_FONT_BIGGER?1:-1);
            if(next>=8 && next<=32 && next!=editorFontSize) {
                editorFontSize=next;
                for(auto& d:documents) themeEditor(d.edit,d.readMode);
                if(splitViewEnabled()) refreshSplitReaders(true); else if(readMode) zoomPreviewKeepingPosition();
                if(focusMode) layout();
                saveSettings();
                updateStatus();
            }
            break;
        }
        case ID_VIEW_WRAP:
        case ID_VIEW_WHITESPACE:
        case ID_VIEW_EOL:
        case ID_VIEW_ALL_SYMBOLS:
            if(LOWORD(w)==ID_VIEW_WRAP) editorWrap=!editorWrap;
            else if(LOWORD(w)==ID_VIEW_WHITESPACE) showWhitespace=!showWhitespace;
            else if(LOWORD(w)==ID_VIEW_EOL) showLineEnds=!showLineEnds;
            else { bool showAll=!(showWhitespace&&showLineEnds); showWhitespace=showAll; showLineEnds=showAll; }
            for(auto& document:documents) applyEditorViewOptions(document.edit);
            if(LOWORD(w)==ID_VIEW_WRAP) {
                if(splitViewEnabled()) refreshSplitReaders(); else if(readMode) updatePreviewKeepingPosition();
            }
            updateViewOptionMenus(h); updateToolbarTooltips(); InvalidateRect(toolbar,nullptr,FALSE); saveSettings(); break;
        case ID_VIEW_ALWAYS_ON_TOP: {
            bool next=!alwaysOnTop;
            if(SetWindowPos(h,next?HWND_TOPMOST:HWND_NOTOPMOST,0,0,0,0,
                            SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)) {
                alwaysOnTop=next; updateViewOptionMenus(h); saveSettings();
            }
            break;
        }
        case ID_READ:
            if(active<0) break;
            if(!readMode && largeDocument(documents[active].edit)) { updateStatus(); break; }
            if(readMode && preview) {
                capturePreviewPosition(active,preview);
            }
            readMode=!readMode;
            documents[active].readMode=readMode;
            themeEditor(documents[active].edit,readMode);
            if(splitViewEnabled()) {
                layout(); SetFocus(readMode?preview:documents[active].edit);
                updateReadModeMenus(h); updateTitle(); refreshOutline(true);
                if(findVisible) findNext(false,true); writeSession(); break;
            }
            if(readMode) { updatePreview(); if(active>=0) ShowWindow(documents[active].edit,SW_HIDE); ShowWindow(preview,SW_SHOW); restorePreviewScroll(active); SetFocus(preview); }
            else { ShowWindow(preview,SW_HIDE); if(active>=0) { ShowWindow(documents[active].edit,SW_SHOW); SetFocus(documents[active].edit); } }
            if(focusMode) layout();
            updateReadModeMenus(h); updateTitle(); if(findVisible) findNext(false,true); writeSession(); break;
    }
}
