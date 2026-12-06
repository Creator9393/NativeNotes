#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "SplitView.h"
#include "LargeDocument.h"
#include "AppState.h"
#include "PreviewPaneState.h"
#include "PreviewTableResize.h"
#include "PreviewCheckbox.h"
#include "PanelSplitter.h"
#include "ScreenLayout.h"
#include "Theme.h"
#include "ThemePalette.h"
#include "SettingsSession.h"
#include "FindReplace.h"
#include "FileDrop.h"
#include "AutoScroll.h"
#include "BacklinkPanel.h"
#include "OutlinePanel.h"
#include "TagSearch.h"
#include "Ids.h"
#include "Scintilla.h"
#include "NoteLinks.h"
#include "ViewActions.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <algorithm>
#include <array>

namespace {
struct Pane {
    HWND reader{},tab{},list{},frame{},selected{},rendered{};
    RECT bounds{},content{};
    PreviewPaneState state;
};
std::array<Pane,2> panes;
bool enabled=false, changing=false, refreshing=false, pendingRefresh=false;
int current=0, context=0, temporaryDepth=0, ratio=500, availableWidth=0;
HWND divider{};
std::vector<HWND> refreshEdits;

void switchContext(int next) {
    if(!enabled || context==next) return;
    exchangePreviewPaneState(panes[context].state);
    exchangePreviewPaneState(panes[next].state);
    context=next;
    preview=panes[next].reader;
}
void rememberSelection(int pane) {
    if(pane<0 || pane>1) return;
    auto index=documentIndex(panes[pane].selected);
    if(index>=0 && documents[index].pane==pane) return;
    panes[pane].selected=nullptr;
    for(const auto& doc:documents) if(doc.pane==pane) { panes[pane].selected=doc.edit; break; }
}
void captureScroll(int pane) {
    int index=selectedPaneDocument(pane);
    if(index<0 || !documents[index].readMode || !paneReader(pane)) return;
    if(enabled && panes[pane].rendered!=documents[index].edit) return;
    if((GetWindowLongPtrW(paneReader(pane),GWL_STYLE)&WS_VISIBLE)!=0) capturePreviewPosition(index,paneReader(pane));
}
void redrawFrames() {
    if(!enabled) return;
    for(auto& p:panes) if(p.frame) InvalidateRect(p.frame,nullptr,FALSE);
}
void refreshCurrentUi(bool giveFocus) {
    updateReadModeMenus(mainWindow);
    updateViewOptionMenus(mainWindow);
    updateTitle();
    syncTreeSelection();
    refreshBacklinks();
    refreshOutline(true);
    scheduleTagSearchRefresh();
    if(findVisible && active>=0 && findBox) findNext(false,true,true);
    redrawFrames();
    if(giveFocus) {
        HWND focus=active>=0?(readMode?preview:documents[active].edit):panes[current].frame;
        if(focus) SetFocus(focus);
    }
}
void setCurrent(int pane,int index,bool focus) {
    if(changing) return;
    changing=true;
    if(active>=0) captureScroll(current);
    if(current!=pane || active!=index) clearPaneFindState();
    cancelAutoScroll();
    cancelPreviewTableDrag(preview);
    switchContext(pane);
    current=pane;
    active=index;
    readMode=index>=0 && documents[index].readMode;
    if(index>=0 && largeDocument(documents[index].edit)) {
        documents[index].readMode=false; readMode=false;
    }
    panes[pane].selected=index>=0?documents[index].edit:nullptr;
    if(panes[pane].tab) {
        int local=index>=0?tabForDocument(index):-1;
        TabCtrl_SetCurSel(panes[pane].tab,local);
        TabCtrl_SetCurFocus(panes[pane].tab,local);
    }
    layout();
    refreshCurrentUi(focus);
    changing=false;
    scheduleSessionRecovery();
}
void renderPane(int pane,bool preserve) {
    int index=selectedPaneDocument(pane);
    if(index<0 || !documents[index].readMode || !paneReader(pane)) return;
    ScopedPaneView scope(pane);
    auto& p=panes[pane];
    if(preserve && p.rendered==documents[index].edit) updatePreviewKeepingPosition();
    else { updatePreview(); restorePreviewScroll(index); }
    p.rendered=documents[index].edit;
}
void drawPaneFrame(HWND h,HDC dc,int pane) {
    RECT r{}; GetClientRect(h,&r);
    const auto bg=themeColor(Tone::Body,dark?RGB(26,26,26):RGB(255,255,255));
    auto brush=CreateSolidBrush(bg); FillRect(dc,&r,brush); DeleteObject(brush);
    auto edge=CreateSolidBrush(pane==current?activePaletteTone(Tone::Link):activePaletteTone(Tone::Border));
    FrameRect(dc,&r,edge);
    InflateRect(&r,-1,-1); if(!IsRectEmpty(&r)) FrameRect(dc,&r,edge);
    DeleteObject(edge);
}
LRESULT CALLBACK frameProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE) {
        auto* create=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    const int pane=static_cast<int>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT || msg==WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        HDC dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(w);
        if(dc) drawPaneFrame(h,dc,pane);
        if(msg==WM_PAINT) EndPaint(h,&ps);
        return 0;
    }
    if(msg==WM_LBUTTONDOWN || msg==WM_RBUTTONDOWN) { activatePane(pane,true); return 0; }
    return DefWindowProcW(h,msg,w,l);
}
HWND makeFrame(int pane) {
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesPaneFrame"; wc.lpfnWndProc=frameProc;
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    return CreateWindowExW(0,wc.lpszClassName,L"",WS_CHILD|WS_CLIPSIBLINGS,0,0,1,1,mainWindow,nullptr,instance,
                           reinterpret_cast<void*>(static_cast<INT_PTR>(pane)));
}
void dragSplit(HWND,int delta) {
    if(availableWidth<=0) return;
    const int left=panes[0].bounds.right-panes[0].bounds.left;
    setSplitRatio(MulDiv(left+delta,1000,availableWidth));
}
void finishSplit() { writeSession(); }
void disposeControls() {
    for(HWND child:{panes[0].frame,panes[1].frame,panes[1].tab,panes[1].list,panes[1].reader,divider})
        if(IsWindow(child)) DestroyWindow(child);
    divider=nullptr;
}
void reconcile() {
    rememberSelection(0); rememberSelection(1);
    active=documentIndex(panes[current].selected);
    readMode=active>=0 && documents[active].readMode;
}
void eraseView(int index) {
    auto edit=documents[index].edit;
    for(auto& p:panes) {
        if(p.selected==edit) p.selected=nullptr;
        if(p.rendered==edit) p.rendered=nullptr;
    }
    DestroyWindow(edit);
    documents.erase(documents.begin()+index);
}
}
bool splitViewEnabled() { return enabled; }
int activePane() { return enabled?current:0; }
int splitRatio() { return ratio; }
HWND paneTab(int pane) { return pane==0?tabs:(enabled?panes[1].tab:nullptr); }
HWND paneListButton(int pane) { return pane==0?tabListButton:(enabled?panes[1].list:nullptr); }
HWND paneReader(int pane) { return !enabled?(pane==0?preview:nullptr):panes[pane].reader; }
HWND paneFrame(int pane) { return enabled && pane>=0 && pane<2?panes[pane].frame:nullptr; }
HWND splitDivider() { return divider; }
int paneOfTab(HWND tab) { return tab && tab==tabs?0:enabled && tab && tab==panes[1].tab?1:-1; }
int paneOfReader(HWND reader) { return reader && reader==paneReader(0)?0:enabled && reader && reader==paneReader(1)?1:-1; }
int paneFromListButton(HWND button) { return button && button==tabListButton?0:enabled && button && button==panes[1].list?1:-1; }
bool isPaneTab(HWND h) { return paneOfTab(h)>=0; }
int documentIndex(HWND edit) {
    if(!edit) return -1;
    for(int i=0;i<static_cast<int>(documents.size());++i) if(documents[i].edit==edit) return i;
    return -1;
}
std::vector<int> paneDocuments(int pane) {
    std::vector<int> result;
    for(int i=0;i<static_cast<int>(documents.size());++i) if(documents[i].pane==pane) result.push_back(i);
    return result;
}
int selectedPaneDocument(int pane) {
    if(pane<0 || pane>1) return -1;
    if(!enabled) return pane==0 && active>=0 && active<static_cast<int>(documents.size())?active:-1;
    const auto index=documentIndex(panes[pane].selected);
    return index>=0 && documents[index].pane==pane?index:-1;
}
int documentForTab(HWND tab,int local) {
    const int pane=paneOfTab(tab);
    if(pane<0 || local<0) return -1;
    for(int i=0;i<static_cast<int>(documents.size());++i)
        if(documents[i].pane==pane && local--==0) return i;
    return -1;
}
int tabForDocument(int index) {
    if(index<0 || index>=static_cast<int>(documents.size())) return -1;
    int local=0;
    for(int i=0;i<index;++i) if(documents[i].pane==documents[index].pane) ++local;
    return local;
}
int paneAtScreenPoint(POINT where) {
    if(!enabled) return 0;
    ScreenToClient(mainWindow,&where);
    for(int pane=0;pane<2;++pane) if(PtInRect(&panes[pane].bounds,where)) return pane;
    return -1;
}
void refreshDocumentTab(int index) {
    if(index<0 || index>=static_cast<int>(documents.size())) return;
    auto tab=paneTab(documents[index].pane);
    if(!tab) return;
    TCITEMW item{}; item.mask=TCIF_TEXT;
    auto label=tabLabel(documents[index]); item.pszText=label.data();
    TabCtrl_SetItem(tab,tabForDocument(index),&item);
    InvalidateRect(tab,nullptr,FALSE);
}
void invalidatePaneTabs() {
    for(int pane=0;pane<(enabled?2:1);++pane) if(paneTab(pane)) InvalidateRect(paneTab(pane),nullptr,FALSE);
}
void rebuildPaneTabs() {
    if(enabled) { rememberSelection(0); rememberSelection(1); }
    for(int pane=0;pane<(enabled?2:1);++pane) {
        HWND tab=paneTab(pane);
        if(!tab) continue;
        TabCtrl_DeleteAllItems(tab);
        int local=0;
        for(const auto& doc:documents) if(doc.pane==pane) {
            TCITEMW item{}; item.mask=TCIF_TEXT; auto label=tabLabel(doc); item.pszText=label.data();
            TabCtrl_InsertItem(tab,local++,&item);
        }
        auto selected=tabForDocument(selectedPaneDocument(pane));
        TabCtrl_SetCurSel(tab,selected); TabCtrl_SetCurFocus(tab,selected);
        InvalidateRect(tab,nullptr,FALSE);
    }
}
bool sameDocument(HWND a,HWND b) {
    if(!a || !b) return false;
    if(a==b) return true;
    const auto pointer=sci(a,SCI_GETDOCPOINTER);
    return pointer && pointer==sci(b,SCI_GETDOCPOINTER);
}
int otherDocumentView(int index) {
    if(!enabled || index<0 || index>=static_cast<int>(documents.size())) return -1;
    for(int i=0;i<static_cast<int>(documents.size());++i)
        if(i!=index && sameDocument(documents[i].edit,documents[index].edit)) return i;
    return -1;
}
void synchronizeDocumentMetadata(int source,bool retheme) {
    if(!enabled || source<0 || source>=static_cast<int>(documents.size())) return;
    const auto& original=documents[source];
    for(int i=0;i<static_cast<int>(documents.size());++i) {
        auto& other=documents[i];
        if(i==source || !sameDocument(original.edit,other.edit)) continue;
        other.path=original.path; other.dirty=original.dirty; other.recovered=original.recovered;
        other.bom=original.bom; other.encoding=original.encoding; other.lineEnding=original.lineEnding;
        other.characters=original.characters; other.languageOverride=original.languageOverride;
        other.revision=original.revision;
        if(retheme) themeEditor(other.edit,other.readMode);
        refreshDocumentTab(i);
    }
}
void setSharedReadOnly(HWND edit,bool readOnly) {
    if(readOnly && enabled) for(const auto& doc:documents)
        if(doc.edit!=edit && !doc.readMode && sameDocument(edit,doc.edit)) { readOnly=false; break; }
    sci(edit,SCI_SETREADONLY,readOnly);
}
void refreshSharedReadOnly(HWND edit) {
    int index=documentIndex(edit);
    if(index>=0) setSharedReadOnly(edit,documents[index].readMode);
}
bool paneContextTemporary() { return temporaryDepth!=0; }
ScopedPaneView::ScopedPaneView(int pane) {
    if(!enabled || pane==context || pane<0 || pane>1) return;
    previous=context; previousActive=active; previousRead=readMode;
    ++temporaryDepth; switchContext(pane);
    active=selectedPaneDocument(pane);
    readMode=active>=0 && documents[active].readMode;
}
ScopedPaneView::~ScopedPaneView() {
    if(previous<0) return;
    switchContext(previous); active=previousActive; readMode=previousRead; --temporaryDepth;
}
void selectSplitDocument(int index) {
    if(!enabled || index<0 || index>=static_cast<int>(documents.size())) return;
    setCurrent(documents[index].pane,index,true);
}
void activatePane(int pane,bool focus) {
    if(!enabled || changing || temporaryDepth || pane<0 || pane>1) return;
    if(pane==current) {
        if(focus) {
            HWND target=active>=0?(readMode?preview:documents[active].edit):panes[pane].frame;
            if(target) SetFocus(target);
        }
        return;
    }
    setCurrent(pane,selectedPaneDocument(pane),focus);
}
void activatePaneForWindow(HWND window) {
    if(!enabled || changing || temporaryDepth) return;
    const auto pane=paneOfReader(window);
    if(pane>=0) { activatePane(pane,false); return; }
    int index=documentIndex(window);
    if(index>=0 && documents[index].pane!=current && selectedPaneDocument(documents[index].pane)==index)
        activatePane(documents[index].pane,false);
}
bool enableSplitView(bool duplicateCurrent) {
    if(enabled) return true;
    if(!mainWindow || !tabs || !preview) return false;
    const auto instance=GetModuleHandleW(nullptr);
    Pane& p=panes[1];
    p.tab=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_CLIPSIBLINGS|TCS_TABS|TCS_OWNERDRAWFIXED|TCS_SINGLELINE,
        0,0,100,34,mainWindow,nullptr,instance,nullptr);
    p.list=CreateWindowExW(0,L"BUTTON",L"\u25be",WS_CHILD|WS_CLIPSIBLINGS|BS_OWNERDRAW,0,0,28,34,mainWindow,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_TAB_LIST)),instance,nullptr);
    p.reader=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_CLIPSIBLINGS|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|ES_NOHIDESEL,
        0,0,100,100,mainWindow,nullptr,instance,nullptr);
    panes[0].frame=makeFrame(0); p.frame=makeFrame(1);
    divider=createVerticalSplitter(mainWindow,dragSplit,finishSplit);
    if(!p.tab || !p.list || !p.reader || !panes[0].frame || !p.frame || !divider) {
        disposeControls(); panes={}; return false;
    }
    panes[0].tab=tabs; panes[0].list=tabListButton; panes[0].reader=preview;
    panes[0].selected=active>=0?documents[active].edit:nullptr;
    panes[0].rendered=readMode?panes[0].selected:nullptr;
    enabled=true; current=context=0;
    SetWindowSubclass(p.tab,tabPaintProc,1,0);
    SendMessageW(p.tab,TCM_SETMINTABWIDTH,0,96);
    SendMessageW(p.tab,TCM_SETPADDING,0,MAKELPARAM(6,0));
    SendMessageW(p.tab,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
    SendMessageW(p.list,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
    SetWindowSubclass(p.reader,previewProc,1,0);
    installAutoScroll(p.reader,AutoScrollSurface::Reader);
    for(HWND child:{p.reader,p.tab,p.list}) installFileDropSurface(child);
    if(duplicateCurrent && active>=0 && duplicateDocumentInPane(active,1,false)<0) {
        disableSplitView(); return false;
    }
    rebuildPaneTabs();
    refreshSplitAppearance(false);
    layout(); updateViewOptionMenus(mainWindow);
    return true;
}
int duplicateDocumentInPane(int index,int pane,bool select) {
    if(!enabled || index<0 || index>=static_cast<int>(documents.size()) || pane<0 || pane>1) return -1;
    HWND source=documents[index].edit;
    for(int i=0;i<static_cast<int>(documents.size());++i) if(documents[i].pane==pane && sameDocument(source,documents[i].edit)) {
        if(select) selectSplitDocument(i);
        return i;
    }
    Document duplicate=documents[index];
    duplicate.edit=createEditorControl();
    if(!duplicate.edit) return -1;
    duplicate.pane=pane; duplicate.pinned=false;
    sci(duplicate.edit,SCI_SETDOCPOINTER,0,sci(source,SCI_GETDOCPOINTER));
    if(largeDocument(source)) { markLargeDocument(duplicate.edit); duplicate.readMode=false; }
    documents.push_back(std::move(duplicate));
    int result=static_cast<int>(documents.size()-1);
    themeEditor(documents[result].edit,documents[result].readMode);
    sci(documents[result].edit,SCI_SETSEL,sci(source,SCI_GETANCHOR),sci(source,SCI_GETCURRENTPOS));
    sci(documents[result].edit,SCI_SETFIRSTVISIBLELINE,sci(source,SCI_GETFIRSTVISIBLELINE));
    if(!panes[pane].selected || select) panes[pane].selected=documents[result].edit;
    rebuildPaneTabs();
    if(select) selectSplitDocument(result); else layout();
    return result;
}
void capturePaneScrolls() {
    if(enabled) { captureScroll(0); captureScroll(1); }
}
void disableSplitView() {
    if(!enabled) return;
    capturePaneScrolls(); clearPaneFindState(); cancelAutoScroll(); cancelPreviewTableDrag(preview);
    HWND keepActive=active>=0?documents[active].edit:nullptr;
    switchContext(0);
    changing=true;
    for(int i=static_cast<int>(documents.size())-1;i>=0;--i) if(documents[i].pane==1) {
        int sibling=otherDocumentView(i);
        if(sibling<0) continue;
        const int keep=documents[i].edit==keepActive?i:sibling;
        const int remove=keep==i?sibling:i;
        documents[keep].pinned=documents[keep].pinned||documents[remove].pinned;
        eraseView(remove);
        if(remove<i) --i;
    }
    for(auto& doc:documents) { doc.pane=0; ShowWindow(doc.edit,SW_HIDE); }
    ShowWindow(preview,SW_HIDE);
    enabled=false; current=context=0; disposeControls(); panes={}; refreshEdits.clear();
    active=documentIndex(keepActive);
    if(active<0 && !documents.empty()) active=0;
    for(const auto& doc:documents) refreshSharedReadOnly(doc.edit);
    normalizePinnedTabs(); rebuildPaneTabs();
    int chosen=active; active=-1; readMode=false; changing=false;
    if(documents.empty()) newDocument(); else selectDocument(chosen>=0?chosen:0);
    updateViewOptionMenus(mainWindow); layout();
}
bool toggleSplitView() {
    if(enabled) disableSplitView();
    else {
        if(focusMode) focusMode=false;
        if(!enableSplitView()) return false;
    }
    writeSession(); return true;
}
void setSplitRatio(int value) {
    ratio=std::clamp(value,100,900);
    if(enabled) layout();
}
bool moveDocumentToPane(int from,int pane,int localSlot) {
    if(!enabled || from<0 || from>=static_cast<int>(documents.size()) || pane<0 || pane>1 ||
       documents[from].pane==pane || documents[from].pinned) return false;
    capturePaneScrolls(); clearPaneFindState(); cancelAutoScroll(); cancelPreviewTableDrag(preview);
    HWND moved=documents[from].edit;
    changing=true;
    for(int i=0;i<static_cast<int>(documents.size());++i)
        if(documents[i].pane==pane && sameDocument(documents[i].edit,moved)) {
            documents[from].pinned=documents[i].pinned;
            eraseView(i); from=documentIndex(moved); break;
        }
    const int sourcePane=documents[from].pane;
    Document doc=std::move(documents[from]); documents.erase(documents.begin()+from);
    if(panes[sourcePane].selected==moved) panes[sourcePane].selected=nullptr;
    if(panes[sourcePane].rendered==moved) panes[sourcePane].rendered=nullptr;
    doc.pane=pane;
    auto target=paneDocuments(pane);
    int firstUnpinned=0;
    while(firstUnpinned<static_cast<int>(target.size()) && documents[target[firstUnpinned]].pinned) ++firstUnpinned;
    int slot=doc.pinned?firstUnpinned:std::clamp(localSlot,firstUnpinned,static_cast<int>(target.size()));
    int position=slot<static_cast<int>(target.size())?target[slot]:static_cast<int>(documents.size());
    documents.insert(documents.begin()+position,std::move(doc));
    panes[pane].selected=moved; panes[pane].rendered=nullptr;
    reconcile(); rebuildPaneTabs(); changing=false;
    refreshSharedReadOnly(moved);
    setCurrent(pane,documentIndex(moved),true); writeSession();
    return true;
}
void closeSplitDocument(int index) {
    if(!enabled || index<0 || index>=static_cast<int>(documents.size())) return;
    HWND closing=documents[index].edit;
    HWND oldActive=active>=0?documents[active].edit:nullptr;
    int oldPane=current;
    if(otherDocumentView(index)<0 && !confirmSave(index)) {
        if(documentIndex(oldActive)>=0) selectSplitDocument(documentIndex(oldActive)); else activatePane(oldPane,false);
        return;
    }
    index=documentIndex(closing); if(index<0) return;
    if(otherDocumentView(index)<0 && !documents[index].path.empty()) {
        recentlyClosedFiles.insert(recentlyClosedFiles.begin(),documents[index].path);
        if(recentlyClosedFiles.size()>10) recentlyClosedFiles.resize(10);
    }
    capturePaneScrolls(); clearPaneFindState(); cancelAutoScroll(); cancelPreviewTableDrag(preview);
    HWND sibling=otherDocumentView(index)>=0?documents[otherDocumentView(index)].edit:nullptr;
    changing=true; eraseView(index); refreshSharedReadOnly(sibling);
    reconcile();
    rebuildPaneTabs(); changing=false;
    if(documents.empty()) { active=-1; readMode=false; newDocument(); }
    else {
        int desired=documentIndex(oldActive);
        if(desired>=0) setCurrent(documents[desired].pane,desired,true);
        else setCurrent(oldPane,selectedPaneDocument(oldPane),true);
    }
    writeSession();
}
void restoreSplitSelections(int pane,int leftIndex,int rightIndex,int fraction) {
    ratio=std::clamp(fraction,100,900);
    if(!enabled) return;
    if(leftIndex>=0 && leftIndex<static_cast<int>(documents.size()) && documents[leftIndex].pane==0) panes[0].selected=documents[leftIndex].edit;
    if(rightIndex>=0 && rightIndex<static_cast<int>(documents.size()) && documents[rightIndex].pane==1) panes[1].selected=documents[rightIndex].edit;
    rememberSelection(0); rememberSelection(1);
    rebuildPaneTabs(); setCurrent(std::clamp(pane,0,1),selectedPaneDocument(std::clamp(pane,0,1)),true);
}
void resetSplitViewForSession() {
    if(!enabled) return;
    if(!documents.empty()) { disableSplitView(); return; }
    cancelAutoScroll(); cancelPreviewTableDrag(preview);
    switchContext(0);
    enabled=false; current=context=0; changing=false;
    disposeControls(); panes={}; refreshEdits.clear();
    active=-1; readMode=false;
    updateViewOptionMenus(mainWindow);
}
void layoutSplitViews(int x,int width,int tabTop,int top,int height) {
    if(!enabled) return;
    const int gap=4;
    availableWidth=std::max(2,width-gap);
    const int minimum=std::min(128,availableWidth/2);
    const int left=std::clamp(MulDiv(availableWidth,ratio,1000),minimum,availableWidth-minimum);
    for(int pane=0;pane<2;++pane) {
        auto& p=panes[pane];
        const bool visible=!focusMode || pane==current;
        const int px=focusMode?x:pane==0?x:x+left+gap;
        const int pw=focusMode?width:pane==0?left:availableWidth-left;
        p.bounds=visible?RECT{px,focusMode?top:tabTop,px+pw,top+height}:RECT{};
        const int border=focusMode?0:2;
        p.content={px+border,top+border,px+std::max(border+1,pw-border),top+std::max(border+1,height-border)};
        const auto place=[&](HWND h,const RECT& r,bool show,HWND order=HWND_TOP) {
            if(h) SetWindowPos(h,order,r.left,r.top,std::max(1L,r.right-r.left),std::max(1L,r.bottom-r.top),
                SWP_NOACTIVATE|(show?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
        };
        if(!focusMode) {
            place(p.tab,{px,tabTop,px+std::max(1,pw-28),tabTop+34},true);
            place(p.list,{px+std::max(1,pw-28),tabTop,px+pw,tabTop+34},true);
            themeTabScrollButtons(p.tab);
        } else { ShowWindow(p.tab,SW_HIDE); ShowWindow(p.list,SW_HIDE); }
        place(p.frame,{px,top,px+pw,top+height},visible && !focusMode,HWND_BOTTOM);
        const int selected=selectedPaneDocument(pane);
        const bool reading=selected>=0 && documents[selected].readMode;
        for(int i=0;i<static_cast<int>(documents.size());++i) if(documents[i].pane==pane)
            place(documents[i].edit,p.content,visible && i==selected && !reading);
        RECT before{},after{}; GetClientRect(p.reader,&before);
        const bool wasVisible=(GetWindowLongPtrW(p.reader,GWL_STYLE)&WS_VISIBLE)!=0;
        place(p.reader,p.content,visible && reading); GetClientRect(p.reader,&after);
        if(visible && reading && (!wasVisible || p.rendered!=documents[selected].edit || before.right!=after.right))
            renderPane(pane,wasVisible);
        if(visible && !reading) p.rendered=nullptr;
        InvalidateRect(p.frame,nullptr,FALSE);
    }
    SetWindowPos(divider,HWND_TOP,x+left,tabTop,gap,std::max(1,top+height-tabTop),
        SWP_NOACTIVATE|(focusMode?SWP_HIDEWINDOW:SWP_SHOWWINDOW));
}
RECT activePaneContentRect() { return enabled?panes[current].content:RECT{}; }
void refreshSplitReaders(bool zoom) {
    if(!enabled || refreshing) return;
    refreshing=true;
    for(int pane=0;pane<2;++pane) if((GetWindowLongPtrW(panes[pane].reader,GWL_STYLE)&WS_VISIBLE)!=0) {
        if(zoom) { ScopedPaneView scope(pane); zoomPreviewKeepingPosition(); }
        else renderPane(pane,true);
    }
    refreshing=false;
}
void refreshSplitAppearance(bool render) {
    if(!enabled) return;
    for(auto& p:panes) {
        SetWindowTheme(p.tab,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
        SetWindowTheme(p.reader,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
        themeTabScrollButtons(p.tab);
        InvalidateRect(p.tab,nullptr,TRUE); InvalidateRect(p.list,nullptr,TRUE);
        InvalidateRect(p.frame,nullptr,FALSE);
    }
    if(render) refreshSplitReaders();
    redrawPanelSplitters(mainWindow);
}
void scheduleSplitReaderRefresh(HWND edit) {
    if(!enabled || !edit || refreshing || previewCheckboxMutation()) return;
    for(int pane=0;pane<2;++pane) {
        auto index=selectedPaneDocument(pane);
        if(index>=0 && documents[index].readMode && sameDocument(edit,documents[index].edit) &&
           (GetWindowLongPtrW(panes[pane].reader,GWL_STYLE)&WS_VISIBLE)!=0) {
            if(std::find(refreshEdits.begin(),refreshEdits.end(),documents[index].edit)==refreshEdits.end())
                refreshEdits.push_back(documents[index].edit);
        }
    }
    if(!refreshEdits.empty() && !pendingRefresh) {
        pendingRefresh=PostMessageW(mainWindow,splitReaderRefreshMessage,0,0)!=FALSE;
    }
}
void processSplitReaderRefresh() {
    pendingRefresh=false;
    auto work=std::move(refreshEdits); refreshEdits.clear();
    if(!enabled) return;
    refreshing=true;
    for(int pane=0;pane<2;++pane) if(std::find(work.begin(),work.end(),panes[pane].selected)!=work.end() &&
        (GetWindowLongPtrW(panes[pane].reader,GWL_STYLE)&WS_VISIBLE)!=0) renderPane(pane,true);
    refreshing=false;
    updateOutlineHighlight();
    if(findVisible && active>=0 && readMode) findNext(false,true,true);
}
void stopSplitView() {
    if(enabled) { cancelPreviewTableDrag(preview); switchContext(0); }
    enabled=false; current=context=0; changing=false; temporaryDepth=0;
    refreshEdits.clear(); pendingRefresh=false; divider=nullptr; panes={};
}
