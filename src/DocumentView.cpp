#define UNICODE
#define _UNICODE
#include "AppState.h"
#include "Documents.h"
#include "Scintilla.h"
#include "SplitView.h"
#include "ScreenLayout.h"
#include "MarkdownPreview.h"
#include "ViewActions.h"
#include "StatusBar.h"
#include "HelpActions.h"
#include "BacklinkPanel.h"
#include "OutlinePanel.h"
#include "TagSearch.h"
#include "FindReplace.h"
#include "LocalGraphPanel.h"
#include "LargeDocument.h"
#include "SettingsSession.h"

void updateTitle() {
    scheduleLocalGraphRefresh();
    if (active < 0) {
        SetWindowTextW(mainWindow,appWindowTitle().c_str()); statusText.clear(); statusFields={};
        if(statusBar) { SendMessageW(statusBar,SB_SETTEXTW,0,reinterpret_cast<LPARAM>(L"")); InvalidateRect(statusBar,nullptr,FALSE); }
        return;
    }
    auto& d=documents[active];
    std::wstring t=title(d)+L" — "+appWindowTitle();
    SetWindowTextW(mainWindow,t.c_str());
    refreshDocumentTab(active);
    updateStatus();
}

void capturePreviewPosition(int index,HWND reader) {
    if(!reader || index<0 || index>=static_cast<int>(documents.size())) return;
    auto& document=documents[index];
    SendMessageW(reader,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&document.previewScroll));
    document.previewScrollValid=true; document.previewTop=-1;
    if(splitViewEnabled()) {
        POINTL top{20,0},position{};
        LONG character=static_cast<LONG>(SendMessageW(reader,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top)));
        if(character>=0) {
            SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&position),character);
            document.previewTop=character; document.previewTopY=position.y;
        }
    }
}
void restorePreviewScroll(int index) {
    if(!preview || index<0 || index>=static_cast<int>(documents.size())) return;
    auto& document=documents[index];
    if(!document.previewScrollValid) {
        auto first=static_cast<int>(sci(document.edit,SCI_GETFIRSTVISIBLELINE));
        auto count=static_cast<int>(sci(document.edit,SCI_GETLINECOUNT));
        auto total=static_cast<int>(sci(document.edit,SCI_VISIBLEFROMDOCLINE,max(0,count-1)))+1;
        auto visible=static_cast<int>(sci(document.edit,SCI_LINESONSCREEN));
        SCROLLINFO range{}; range.cbSize=sizeof(range); range.fMask=SIF_RANGE|SIF_PAGE;
        GetScrollInfo(preview,SB_VERT,&range);
        int maximum=max(0,range.nMax-static_cast<int>(range.nPage)+1);
        int lastFirst=max(1,total-visible);
        document.previewScroll.y=static_cast<LONG>(static_cast<long long>(min(first,lastFirst))*maximum/lastFirst);
        document.previewScrollValid=true;
    }
    POINT target=document.previewScroll;
    if(splitViewEnabled() && document.previewTop>=0) {
        POINT origin{}; POINTL anchor{};
        SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&origin));
        SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&anchor),
                     min(document.previewTop,GetWindowTextLengthW(preview)));
        target.y=max(0,anchor.y-document.previewTopY);
    }
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&target));
    if(splitViewEnabled()) capturePreviewPosition(index,preview);
}

void selectDocument(int index) {
    if (index<0 || index>=static_cast<int>(documents.size())) return;
    if(splitViewEnabled()) { selectSplitDocument(index); return; }
    if (readMode && active>=0 && preview) {
        capturePreviewPosition(active,preview);
    }
    if(active>=0 && active!=index) documents[active].readMode=readMode;
    if (active>=0) ShowWindow(documents[active].edit,SW_HIDE);
    active=index;
    if(largeDocument(documents[index].edit)) documents[index].readMode=false;
    readMode=documents[index].readMode;
    ShowWindow(preview,SW_HIDE);
    layout();
    TabCtrl_SetCurSel(tabs,index); TabCtrl_SetCurFocus(tabs,index);
    if(readMode) {
        updatePreview(); ShowWindow(preview,SW_SHOW);
        restorePreviewScroll(index);
        SetFocus(preview);
    }
    else { ShowWindow(preview,SW_HIDE); ShowWindow(documents[index].edit,SW_SHOW); SetFocus(documents[index].edit); }
    updateReadModeMenus(mainWindow);
    updateTitle();
    syncTreeSelection();
    refreshBacklinks();
    refreshOutline(true);
    scheduleTagSearchRefresh();
    if(findVisible && findBox) findNext(false,true);
    scheduleSessionRecovery();
}
