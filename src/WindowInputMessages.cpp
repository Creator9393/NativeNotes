#define UNICODE
#define _UNICODE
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

LRESULT handleWindowInputMessage(HWND h,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case WM_KEYDOWN:
        if(w==VK_ESCAPE && (findVisible || focusMode)) {
            if(findVisible) hideFind();
            else SendMessageW(h,WM_COMMAND,ID_FOCUS_MODE,0);
            return 0;
        }
        break;
    case WM_LBUTTONUP: {
        RECT client{}; GetClientRect(h,&client); int side=sidebarWidth(client.right);
        if(!focusMode && !sidebarCollapsed && !vaultSearchVisible() && !rootFolder.empty() && GET_Y_LPARAM(l)>=34 && GET_Y_LPARAM(l)<68) {
            const auto header=vaultHeaderRects(side);
            POINT click{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            if(PtInRect(&header.parent,click)) { openParentVaultFolder(); return 0; }
            if(PtInRect(&header.add,click)) { SendMessageW(h,WM_COMMAND,ID_NEW,0); return 0; }
            if(PtInRect(&header.more,click)) {
                POINT point{header.more.left,header.more.bottom}; ClientToScreen(h,&point); showVaultHeaderMenu(point); return 0;
            }
        }
        break;
    }
    case WM_MENUCHAR: {
        HMENU menu=reinterpret_cast<HMENU>(l);
        wchar_t key=static_cast<wchar_t>(towupper(LOWORD(w)));
        for(int i=0;i<GetMenuItemCount(menu);++i) {
            MENUITEMINFOW info{}; info.cbSize=sizeof(info); info.fMask=MIIM_DATA;
            if(!GetMenuItemInfoW(menu,i,TRUE,&info) || !info.dwItemData) continue;
            const auto& label=*reinterpret_cast<const std::wstring*>(info.dwItemData);
            auto mark=label.find(L'&');
            if(mark!=std::wstring::npos && mark+1<label.size() && towupper(label[mark+1])==key)
                return MAKELRESULT(i,MNC_EXECUTE);
        }
        return MAKELRESULT(0,MNC_IGNORE);
    }
    case WM_CONTEXTMENU:
        if (reinterpret_cast<HWND>(w)==tree) {
            POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            if (p.x==-1 && p.y==-1) { GetCursorPos(&p); }
            POINT local=p; ScreenToClient(tree,&local);
            TVHITTESTINFO hit{}; hit.pt=local; auto item=TreeView_HitTest(tree,&hit);
            if (!item || !(hit.flags&(TVHT_ONITEM|TVHT_ONITEMBUTTON|TVHT_ONITEMINDENT))) {
                showTreeContextMenu(L"",p);
                return 0;
            }
            TreeView_SelectItem(tree,item);
            auto path=selectedTreePath(); std::error_code ec;
            if (path.empty() || (!std::filesystem::is_regular_file(path,ec) && !std::filesystem::is_directory(path,ec))) return 0;
            showTreeContextMenu(path,p);
            return 0;
        }
        break;
    }
    return DefWindowProcW(h,msg,w,l);
}
