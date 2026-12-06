#define UNICODE
#define _UNICODE
#include <windows.h>
#include "BacklinkPanel.h"
#include "SplitView.h"
#include "PanelSplitter.h"
#include "SettingsSession.h"
#include "VaultIndex.h"
#include "MarkdownPreview.h"
#include <commctrl.h>
#include <string>
#include <utility>
#include "Scintilla.h"
#include "AppState.h"
#include "ScreenLayout.h"
#include "Documents.h"
#include "VaultSearch.h"
#include "UiLanguage.h"
#include "UiTextLayout.h"
#include "../resources/MenuUiStrings.h"

namespace {
HWND vaultSplitter{};
void dragVaultPanel(HWND owner,int delta) {
    RECT area{}; GetClientRect(owner,&area);
    vaultPanelWidth=max(1,sidebarWidth(area.right)+delta);
    vaultPanelWidth=sidebarWidth(area.right);
    layout();
}
LRESULT CALLBACK sidebarHoverProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_MOUSEMOVE && !GetPropW(h,L"NativeNotesSidebarHover")) {
        TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,h,0};
        if(TrackMouseEvent(&event)) {
            SetPropW(h,L"NativeNotesSidebarHover",reinterpret_cast<HANDLE>(1));
            InvalidateRect(h,nullptr,FALSE);
        }
    } else if(msg==WM_MOUSELEAVE || msg==WM_NCDESTROY) {
        RemovePropW(h,L"NativeNotesSidebarHover");
        if(msg==WM_MOUSELEAVE) InvalidateRect(h,nullptr,FALSE);
    }
    return DefSubclassProc(h,msg,w,l);
}
}
VaultHeaderRects vaultHeaderRects(int width) {
    const int edge=max(0,width-4);
    const int button=min(26,edge/3);
    const int first=edge-3*button;
    return {{12,34,max(12,first-4),68},{first,34,first+button,68},
            {first+button,34,first+2*button,68},{first+2*button,34,edge,68}};
}
void redrawVaultHeader(HWND owner) {
    RECT area{}; GetClientRect(owner,&area);
    area.top=34; area.bottom=min(area.bottom,156);
    RedrawWindow(owner,&area,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}
void redrawSidebarToggle() {
    if(sidebarToggle)
        RedrawWindow(sidebarToggle,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
}
static void finishVaultPanelDrag() {
    saveSettings();
    redrawVaultHeader(mainWindow);
}
void initializeVaultPanelSizing(HWND owner) {
    vaultSplitter=createVerticalSplitter(owner,dragVaultPanel,finishVaultPanelDrag);
    if(sidebarToggle) SetWindowSubclass(sidebarToggle,sidebarHoverProc,1,0);
}
int sidebarWidth(int clientWidth) {
    if(sidebarCollapsed) return 18;
    const int reserve=max((splitViewEnabled()?260:128)+(backlinksOpened()?rightPanelPreferredWidth(mainWindow)+4:0),findVisible?300:128);
    const int maximum=max(1,min(640,clientWidth-reserve));
    const int minimum=vaultSearchVisible()?max(160,vaultSearchMinimumWidth(mainWindow)):160;
    return min(maximum,max(min(minimum,maximum),vaultPanelWidth?vaultPanelWidth:min(248,clientWidth/3)));
}

DocumentFindBarLayout measureDocumentFindBar(HDC dc,HFONT font,int dpi,int clientWidth,int side,int top,
                                           bool replacing,const wchar_t* countText) {
    DocumentFindBarLayout r{};
    auto s=[&](int n){return uiLayout::scale(n,dpi);};
    auto ink=[&](const wchar_t* text){return uiLayout::measure(dc,font,text);};
    auto button=[&](const wchar_t* text,int minimum) {
        return max(s(minimum),static_cast<int>(ink(text).cx)+s(14));
    };
    const int left=side+s(8),right=max(left+1,clientWidth-s(8)),gap=s(6);
    const int rowHeight=max(s(36),static_cast<int>(ink(L"Ag").cy)+s(14));
    const int buttonHeight=rowHeight-s(10);
    const int closeWidth=min(button(L"×",27),max(1,(right-left)/3));
    r.close={right-closeWidth,top,right,top+buttonHeight};
    const int firstRight=max(left+1,static_cast<int>(r.close.left)-gap);
    const int available=max(1,firstRight-left);
    const int countWidth=min(max(s(55),max(static_cast<int>(ink(tr(IDS_MUI_REGEX_ERROR)).cx),
                         max(static_cast<int>(ink(L"99999/99999").cx),static_cast<int>(ink(countText).cx)))+s(10)),
                         max(1,available-s(52)));
    const int previousWidth=button(tr(IDS_MUI_FIND_PREVIOUS_BUTTON),55),nextWidth=button(tr(IDS_MUI_FIND_NEXT_BUTTON),55);
    const int cueWidth=max(s(64),static_cast<int>(ink(tr(IDS_MUI_FIND_CUE)).cx)+s(10));
    const int minFrame=min(available,max(s(120),countWidth+cueWidth+s(10)));
    const int frameWidth=min(s(300),available>=minFrame+previousWidth+nextWidth+2*gap?
                                 available-previousWidth-nextWidth-2*gap:available);
    int x=left,row=0;
    auto frame=[&](int w,bool counter) {
        const int y=top+row*rowHeight;
        RECT rect{x,y-s(2),x+w,y+buttonHeight+s(2)};
        if(counter) {
            r.frame=rect;
            r.count={max(rect.left+s(2),rect.right-countWidth-s(3)),rect.top+s(2),rect.right-s(3),rect.bottom-s(2)};
            r.input={rect.left+s(4),rect.top+s(4),max(rect.left+s(5),r.count.left-s(3)),rect.bottom-s(4)};
        } else {
            r.replaceFrame=rect;
            r.replaceInput={rect.left+s(4),rect.top+s(4),max(rect.left+s(5),rect.right-s(4)),rect.bottom-s(4)};
        }
        x+=w+gap;
    };
    auto place=[&](int w) {
        int limit=row?right:firstRight;
        if(x!=left && x+w>limit) { ++row; x=left; limit=right; }
        const int width=max(1,min(w,limit-x));
        int y=top+row*rowHeight;
        RECT rect{x,y,x+width,y+buttonHeight};
        x+=width+gap; return rect;
    };
    frame(frameWidth,true);
    r.previous=place(previousWidth); r.next=place(nextWidth);
    r.matchCase=place(button(L"Aa",36)); r.word=place(button(tr(IDS_MUI_FIND_WORD_BUTTON),44));
    r.regex=place(button(L".*",36));
    if(replacing) {
        ++row; x=left;
        const int replaceWidth=button(tr(IDS_MUI_REPLACE_BUTTON),65);
        const int allWidth=button(tr(IDS_MUI_REPLACE_ALL_BUTTON),70);
        const int remaining=right-left;
        const int replaceFrameWidth=min(s(300),remaining>=s(100)+replaceWidth+allWidth+2*gap?
                                            remaining-replaceWidth-allWidth-2*gap:remaining);
        frame(max(1,replaceFrameWidth),false);
        r.replaceOne=place(replaceWidth); r.replaceAll=place(allWidth);
    }
    r.height=(row+1)*rowHeight;
    return r;
}
void layout() {
    if (!mainWindow) return;
    RECT r{}; GetClientRect(mainWindow,&r);
    SendMessageW(statusBar,WM_SIZE,0,0);
    RECT sr{}; GetWindowRect(statusBar,&sr); int sh=sr.bottom-sr.top;
    RECT previousTabs{};
    GetWindowRect(tabs,&previousTabs);
    MapWindowPoints(nullptr,mainWindow,reinterpret_cast<POINT*>(&previousTabs),2);
    int side=focusMode?0:sidebarWidth(r.right);
    ShowWindow(toolbar,focusMode?SW_HIDE:SW_SHOW);
    ShowWindow(tabs,focusMode?SW_HIDE:SW_SHOW);
    if(tabListButton) ShowWindow(tabListButton,focusMode?SW_HIDE:SW_SHOW);
    if(sidebarToggle) ShowWindow(sidebarToggle,focusMode?SW_HIDE:SW_SHOW);
    MoveWindow(toolbar,0,0,r.right,34,TRUE);
    ShowWindow(tree,focusMode||sidebarCollapsed||vaultSearchVisible()?SW_HIDE:SW_SHOW); ShowWindow(filterBox,focusMode||sidebarCollapsed?SW_HIDE:SW_SHOW);
    if (!focusMode && !sidebarCollapsed) { MoveWindow(filterBox,13,72,side-26,23,TRUE); MoveWindow(tree,0,102,side-2,max(1,r.bottom-sh-126),TRUE); }
    layoutVaultSearchControls(side,max(1,r.bottom-sh-126),sidebarCollapsed||focusMode);
    if(sidebarToggle && !focusMode) {
        MoveWindow(sidebarToggle,max(0,side-18),max(102,(r.bottom-sh+68)/2-16),18,32,TRUE);
    }
    if(findTips) {
        const auto head=vaultHeaderRects(side);
        for(const auto& item:{std::pair{212,head.add},std::pair{238,head.more}}) {
            TTTOOLINFOW tip{}; tip.cbSize=TTTOOLINFOW_V2_SIZE; tip.hwnd=mainWindow;
            tip.uId=static_cast<UINT_PTR>(item.first); tip.rect=item.second;
            SendMessageW(findTips,TTM_NEWTOOLRECTW,0,reinterpret_cast<LPARAM>(&tip));
        }
    }
    if(!focusMode && !splitViewEnabled()) {
        MoveWindow(tabs,side,34,max(1,r.right-side-28),34,TRUE);
        themeTabScrollButtons(tabs);
        if(tabListButton) MoveWindow(tabListButton,r.right-28,34,28,34,TRUE);
    }
    int findY=focusMode?4:72;
    DocumentFindBarLayout findBar{};
    if(findVisible) {
        auto dc=GetDC(mainWindow);
        auto count=findRegexError?std::wstring(tr(IDS_MUI_REGEX_ERROR)):std::to_wstring(findCurrent)+L"/"+std::to_wstring(findTotal);
        findBar=measureDocumentFindBar(dc,uiFont,uiLayout::dpi(mainWindow),r.right,side,findY,replaceVisible,count.c_str());
        ReleaseDC(mainWindow,dc);
    }
    int top=(focusMode?0:68)+findBar.height;
    for(HWND control:{findBox,findButton,findPreviousButton,findCaseButton,findWordButton,findRegexButton,findCloseButton})
        ShowWindow(control,findVisible?SW_SHOW:SW_HIDE);
    for(HWND control:{replaceBox,replaceButton,replaceAllButton}) ShowWindow(control,findVisible&&replaceVisible?SW_SHOW:SW_HIDE);
    if(findVisible) {
        auto move=[](HWND h,RECT box) { MoveWindow(h,box.left,box.top,max(1,box.right-box.left),max(1,box.bottom-box.top),TRUE); };
        move(findBox,findBar.input); move(findPreviousButton,findBar.previous); move(findButton,findBar.next);
        move(findCaseButton,findBar.matchCase); move(findWordButton,findBar.word); move(findRegexButton,findBar.regex);
        move(findCloseButton,findBar.close);
        if(replaceVisible) { move(replaceBox,findBar.replaceInput); move(replaceButton,findBar.replaceOne); move(replaceAllButton,findBar.replaceAll); }
    }
    int bodyX=side,bodyWidth=r.right-side;
    if(focusMode && active>=0) {
        std::string measure(90,'M');
        int textWidth=static_cast<int>(SendMessageW(documents[active].edit,SCI_TEXTWIDTH,STYLE_DEFAULT,reinterpret_cast<LPARAM>(measure.c_str())));
        int maxWidth=textWidth+static_cast<int>(SendMessageW(documents[active].edit,SCI_GETMARGINWIDTHN,0,0))+32;
        if(r.right>maxWidth+24) { bodyWidth=maxWidth; bodyX=(r.right-bodyWidth)/2; }
    }
    bodyWidth=max(1,bodyWidth-layoutBacklinks(r.right,bodyX,top,max(1,r.bottom-top-sh)));
    if(splitViewEnabled()) layoutSplitViews(bodyX,bodyWidth,34,top,max(1,r.bottom-top-sh));
    else for (auto& d:documents) MoveWindow(d.edit,bodyX,top,bodyWidth,max(1,r.bottom-top-sh),TRUE);
    if(preview && !splitViewEnabled()) {
        RECT before{}; GetClientRect(preview,&before);
        MoveWindow(preview,bodyX,top,bodyWidth,max(1,r.bottom-top-sh),TRUE);
        RECT after{}; GetClientRect(preview,&after);
        if(readMode && (GetWindowLongPtrW(preview,GWL_STYLE)&WS_VISIBLE) && before.right!=after.right)
            updatePreviewKeepingPosition();
    }
    if(findTicks) {
        RECT ticks=splitViewEnabled()?activePaneContentRect():RECT{bodyX,top,bodyX+bodyWidth,r.bottom-sh};
        MoveWindow(findTicks,ticks.right-4,ticks.top,4,max(1,ticks.bottom-ticks.top),TRUE);
        SetWindowPos(findTicks,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        ShowWindow(findTicks,findVisible?SW_SHOW:SW_HIDE);
    }
    if(IsWindow(vaultSplitter)) {
        if(!focusMode && !sidebarCollapsed)
            SetWindowPos(vaultSplitter,HWND_TOP,max(0,side-4),68,4,max(1,r.bottom-sh-68),SWP_NOACTIVATE|SWP_SHOWWINDOW);
        else ShowWindow(vaultSplitter,SW_HIDE);
    }
    if(sidebarToggle && !focusMode) {
        SetWindowPos(sidebarToggle,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
        redrawSidebarToggle();
    }
    if(previousTabs.left!=side) redrawVaultHeader(mainWindow);
    positionVaultIndexToast(mainWindow);
}
