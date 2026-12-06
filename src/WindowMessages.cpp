#include "VaultIndex.h"
#include "TagSearch.h"
#include "BacklinkPanel.h"
#include "WindowMessages.h"
#include "WindowMessageHandlers.h"
#include "Commands.h"
#include "FileTree.h"
#include "FileDrop.h"
#include "AutoScroll.h"
#include "SplitView.h"
#include "OutlinePanel.h"
#include "LocalGraphPanel.h"
#include "LargeDocument.h"

LRESULT CALLBACK windowMessageProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    switch(msg) {
    case WM_DROPFILES: receiveLegacyFileDrop(h,reinterpret_cast<HDROP>(w)); return 0;
    case fileDropMessage: dispatchFileDrops(h); return 0;
    case splitReaderRefreshMessage: processSplitReaderRefresh(); return 0;
    case WM_CREATE:
    case WM_ACTIVATE:
    case WM_ACTIVATEAPP:
    case WM_SETFOCUS:
    case restoreWindowFocusMessage:
    case WM_SIZE:
    case WM_GETMINMAXINFO:
    case WM_CLOSE:
    case WM_DESTROY:
        return handleWindowLifecycleMessage(h,msg,w,l);
    case WM_KEYDOWN:
    case WM_LBUTTONUP:
    case WM_MENUCHAR:
    case WM_CONTEXTMENU:
        return handleWindowInputMessage(h,msg,w,l);
    case WM_ERASEBKGND:
    case WM_PAINT:
    case WM_PRINTCLIENT:
    case WM_MEASUREITEM:
    case WM_DRAWITEM:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
        return handleWindowPaintMessage(h,msg,w,l);
    case WM_APP+1:
    case WM_APP+6:
    case WM_APP+7:
    case WM_APP+8:
    case WM_APP+5:
    case WM_APP+4:
    case WM_APP+3:
    case WM_APP+2:
    case tagSearchRefreshMessage:
    case backlinkRefreshMessage:
    case backlinkNavigateMessage:
    case vaultIndexToastMessage:
    case vaultIndexStateMessage:
    case largeDocumentMessage:
    case WM_TIMER:
        if(msg==WM_TIMER && w==outlineRefreshTimer) { KillTimer(h,outlineRefreshTimer); refreshOutline(true); return 0; }
        if(msg==WM_TIMER && w==localGraphRefreshTimer) { KillTimer(h,localGraphRefreshTimer); refreshLocalGraph(); return 0; }
        return handleWindowAsyncMessage(h,msg,w,l);
    case WM_NOTIFY: return handleWindowNotify(h,l);
    case WM_COMMAND: return handleCommand(h,w,l);
    case WM_SETTINGCHANGE: refreshTreeIfHiddenSettingChanged(); break;
    case WM_MOVE: cancelAutoScroll(); break;
    }
    return DefWindowProcW(h,msg,w,l);
}
