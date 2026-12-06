#define UNICODE
#define _UNICODE
#include <windows.h>
#include "TagSearch.h"
#include "BacklinkPanel.h"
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
#include "FileActions.h"
#include "ContextMenus.h"
#include "VaultSearch.h"
#include "VaultIndex.h"
#include "Folding.h"
#include "SyntaxHighlight.h"
#include "LargeDocument.h"
#include "SplitView.h"
#include "ViewActions.h"
#include "UpdateCheck.h"

LRESULT handleWindowAsyncMessage(HWND h,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case largeDocumentMessage: {
        auto edit=reinterpret_cast<HWND>(w);
        if(!IsWindow(edit)) return 0;
        bool configured=false;
        for(auto& document:documents) if(sameDocument(document.edit,edit)) {
            markLargeDocument(document.edit);
            document.readMode=false;
            if(!configured) { configureDocumentLexer(edit,document.path,document.languageOverride); configured=true; }
            themeEditor(document.edit,false);
        }
        if(active>=0 && sameDocument(documents[active].edit,edit)) {
            readMode=false; selectDocument(active);
        } else if(splitViewEnabled()) refreshSplitAppearance(false);
        updateStatus(); return 0;
    }
    case WM_APP+1: refreshTree(); return 0;
    case WM_APP+6: receiveVaultSearchProgress(w); return 0;
    case WM_APP+7: receiveVaultSearchResults(w); return 0;
    case WM_APP+8: handleVaultSearchNavigation(); return 0;
    case WM_APP+5: {
        auto item=reinterpret_cast<HTREEITEM>(w);
        if(item && TreeView_GetFirstVisible(tree)!=item) TreeView_SelectSetFirstVisible(tree,item);
        return 0;
    }
    case WM_APP+4: findRefreshPending=false; if(findVisible && active>=0 && findBox && GetWindowTextLengthW(findBox)>0) findNext(false,true,true); return 0;
    case WM_APP+3:
        restoreSession(); loadTreeState(); openStartupPaths(); return 0;
    case WM_APP+2: {
        std::vector<std::wstring> paths;
        {
            std::lock_guard lock(searchMutex);
            if (readyGeneration!=static_cast<unsigned long long>(w) || readyGeneration!=searchGeneration.load()) return 0;
            paths=readyPaths;
        }
        TreeView_DeleteAllItems(tree); treePaths.clear();
        for (const auto& path:paths) addTreeItem(TVI_ROOT,path,false);
        restoreTreeState(refreshState);
        return 0;
    }
    case tagSearchRefreshMessage: refreshTagSearch(); return 0;
    case backlinkRefreshMessage: refreshBacklinks(); return 0;
    case backlinkNavigateMessage: openSelectedBacklink(); return 0;
    case vaultIndexToastMessage: receiveVaultIndexToast(h,w); return 0;
    case vaultIndexStateMessage: updateStatus(); return 0;
    case WM_TIMER:
        if(handleUpdateTimer(h,w)) return 0;
        if(w==vaultIndexToastTimer) { dismissVaultIndexToast(h); return 0; }
        if (w==1) { KillTimer(h,1); refreshTree(); return 0; }
        if (w==2) { writeSession(); return 0; }
        if(w==sessionRecoveryTimer) { finishSessionRecovery(); return 0; }
        if (w==3) { KillTimer(h,3); runVaultSearch(); return 0; }
        break;
    }
    return DefWindowProcW(h,msg,w,l);
}
