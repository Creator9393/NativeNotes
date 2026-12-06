#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "ThemePalette.h"
#include "DialogAppearance.h"
#include "AutoScroll.h"
#include "BacklinkPanel.h"
#include "UiTextLayout.h"
#include "NoteLinks.h"
#include "AppState.h"
#include "Ids.h"
#include "PanelSplitter.h"
#include "ScreenLayout.h"
#include "SettingsSession.h"
#include "SplitView.h"
#include "OutlinePanel.h"
#include "LocalGraphPanel.h"
#include "Toolbar.h"
#include "ViewActions.h"
#include "../resources/WikiStrings.h"
#include "../resources/SplitStrings.h"
#include "../resources/GraphStrings.h"
#include "../resources/LargeDocumentStrings.h"
#include <algorithm>
#include <optional>
#include <uxtheme.h>

namespace {
struct PanelRow { std::wstring text; std::optional<size_t> backlink; bool heading; };
HWND panel{},splitter{},rightTabs{};
int actualWidth{};
std::wstring currentNote;
std::shared_ptr<const VaultIndexSnapshot> index;
std::vector<BacklinkRow> rows;
std::vector<PanelRow> displayRows;
std::optional<BacklinkRow> pending;
constexpr UINT tabLabels[]={IDS_BACKLINKS,IDS_OUTLINE,IDS_GRAPH};
constexpr int tabCommands[]={ID_VIEW_BACKLINKS,ID_VIEW_OUTLINE,ID_VIEW_GRAPH};

RECT itemTextRect(RECT rect,bool snippet) {
    rect.left+=snippet?18:10;
    rect.right=std::max(rect.left+1,rect.right-10);
    rect.top+=4; rect.bottom-=4;
    return rect;
}
void sizeRows() {
    if(!panel) return;
    RECT area{}; GetClientRect(panel,&area);
    auto dc=GetDC(panel);
    if(!dc) return;
    for(size_t i=0;i<displayRows.size();++i) {
        const auto& item=displayRows[i];
        auto old=SelectObject(dc,item.heading && uiBoldFont?uiBoldFont:uiFont);
        auto rect=itemTextRect(area,item.backlink.has_value());
        DrawTextW(dc,item.text.c_str(),-1,&rect,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
        SendMessageW(panel,LB_SETITEMHEIGHT,i,std::clamp<LONG>(rect.bottom-rect.top+8,24,255));
        SelectObject(dc,old);
    }
    ReleaseDC(panel,dc);
}
void dragRightPanel(HWND,int delta) {
    backlinkPanelWidth=std::max(1,actualWidth-delta);
    layout();
    backlinkPanelWidth=actualWidth;
}
void updatePanelMenus(HWND owner) {
    auto view=GetSubMenu(GetMenu(owner),3);
    if(view) {
        for(int i=0;i<3;++i)
            CheckMenuItem(view,tabCommands[i],MF_BYCOMMAND|(rightPanelOpen&&static_cast<int>(rightPanelTab)==i?MF_CHECKED:MF_UNCHECKED));
    }
}
LRESULT CALLBACK panelTabsProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT || msg==WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        auto dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(w);
        if(dc) {
            RECT area{}; GetClientRect(h,&area);
            auto bg=CreateSolidBrush(activePaletteTone(Tone::Sidebar));
            FillRect(dc,&area,bg); DeleteObject(bg);
            for(int i=0;i<TabCtrl_GetItemCount(h);++i) {
                DRAWITEMSTRUCT item{}; item.hwndItem=h; item.hDC=dc; item.itemID=i;
                if(TabCtrl_GetItemRect(h,i,&item.rcItem)) handleBacklinkDraw(item);
            }
        }
        if(msg==WM_PAINT) EndPaint(h,&ps);
        return 0;
    }
    return DefSubclassProc(h,msg,w,l);
}
bool ensurePanel(HWND owner) {
    if(IsWindow(panel) && IsWindow(rightTabs)) return true;
    panel=CreateWindowExW(0,L"LISTBOX",L"",WS_CHILD|WS_CLIPSIBLINGS|WS_VSCROLL|WS_TABSTOP|LBS_NOTIFY|
                          LBS_OWNERDRAWVARIABLE|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT,0,0,0,0,
                          owner,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_BACKLINK_LIST)),GetModuleHandleW(nullptr),nullptr);
    rightTabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_CLIPSIBLINGS|WS_TABSTOP|TCS_OWNERDRAWFIXED|TCS_FIXEDWIDTH|TCS_MULTILINE,
                             0,0,0,0,owner,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_RIGHT_PANEL_TABS)),GetModuleHandleW(nullptr),nullptr);
    if(!panel || !rightTabs || !createOutline(owner) || !createLocalGraph(owner)) {
        if(panel) DestroyWindow(panel);
        if(rightTabs) DestroyWindow(rightTabs);
        panel=rightTabs=nullptr; return false;
    }
    installAutoScroll(panel,AutoScrollSurface::List);
    SetWindowSubclass(rightTabs,panelTabsProc,1,0);
    SetWindowTheme(rightTabs,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    SendMessageW(rightTabs,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
    SendMessageW(rightTabs,TCM_SETMINTABWIDTH,0,1);
    SendMessageW(rightTabs,TCM_SETPADDING,0,MAKELPARAM(0,0));
    for(auto id:tabLabels) {
        auto label=wikiUiText(id);
        TCITEMW item{}; item.mask=TCIF_TEXT; item.pszText=label.data();
        TabCtrl_InsertItem(rightTabs,TabCtrl_GetItemCount(rightTabs),&item);
    }
    splitter=createVerticalSplitter(owner,dragRightPanel,saveSettings);
    TabCtrl_SetCurSel(rightTabs,static_cast<int>(rightPanelTab));
    updatePanelMenus(owner);
    return true;
}
}
void appendRightPanelMenu(HMENU view) {
    for(int i=0;i<3;++i) {
        auto label=wikiUiText(tabLabels[i])+L"\tCtrl+Alt+"+static_cast<wchar_t>(rightPanelShortcuts[i].key);
        AppendMenuW(view,MF_STRING,tabCommands[i],label.c_str());
    }
}
void refreshBacklinks() {
    if(!rightPanelOpen || !IsWindow(panel)) return;
    if(rightPanelTab==RightPanelTab::Graph) { refreshLocalGraph(); return; }
    if(rightPanelTab!=RightPanelTab::Backlinks) return;
    auto latest=currentVaultIndex();
    auto path=active>=0?documents[active].path:std::wstring{};
    if(latest==index && path==currentNote && !displayRows.empty()) return;
    index=std::move(latest); currentNote=std::move(path);
    bool truncated=false;
    rows=index?noteBacklinks(*index,currentNote,&truncated):std::vector<BacklinkRow>{};
    displayRows.clear();
    displayRows.push_back({wikiUiText(IDS_BACKLINKS),{},true});
    if(rows.empty()) displayRows.push_back({wikiUiText(IDS_BACKLINKS_EMPTY),{},false});
    else for(size_t i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        if(!i || row.path!=rows[i-1].path) displayRows.push_back({row.path.filename().wstring(),{},true});
        displayRows.push_back({row.snippet,i,false});
    }
    if(truncated) displayRows.push_back({wikiUiText(IDS_BACKLINK_LIMIT),{},false});
    const bool visible=(GetWindowLongPtrW(panel,GWL_STYLE)&WS_VISIBLE)!=0;
    if(visible) SendMessageW(panel,WM_SETREDRAW,FALSE,0);
    SendMessageW(panel,LB_RESETCONTENT,0,0);
    size_t characters=0;
    for(const auto& row:displayRows) characters+=row.text.size()+1;
    SendMessageW(panel,LB_INITSTORAGE,displayRows.size(),characters*sizeof(wchar_t));
    for(const auto& row:displayRows) SendMessageW(panel,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(row.text.c_str()));
    sizeRows();
    if(visible) SendMessageW(panel,WM_SETREDRAW,TRUE,0);
    InvalidateRect(panel,nullptr,TRUE);
}
void selectRightPanel(HWND owner,RightPanelTab tab,bool toggle) {
    if(!ensurePanel(owner)) return;
    const bool previousOpen=rightPanelOpen;
    const auto previousTab=rightPanelTab;
    rightPanelOpen=!(toggle && rightPanelOpen && rightPanelTab==tab);
    rightPanelTab=tab;
    if(rightPanelOpen && focusMode) {
        capturePaneScrolls(); focusMode=false; updateViewOptionMenus(owner);
    }
    TabCtrl_SetCurSel(rightTabs,static_cast<int>(tab));
    pending.reset();
    if(rightPanelOpen && tab==RightPanelTab::Backlinks) { displayRows.clear(); refreshBacklinks(); }
    else { index.reset(); rows.clear(); displayRows.clear(); }
    updatePanelMenus(owner); layout();
    InvalidateRect(rightTabs,nullptr,TRUE);
    updateToolbarTooltips(); if(toolbar) InvalidateRect(toolbar,nullptr,FALSE);
    if(previousOpen!=rightPanelOpen || previousTab!=rightPanelTab) saveSettings();
}
void toggleBacklinks(HWND owner) { selectRightPanel(owner,RightPanelTab::Backlinks,true); }
void toggleRightPanel(HWND owner) { selectRightPanel(owner,rightPanelTab,true); }
bool handleRightPanelNotify(NMHDR* header,LRESULT& result) {
    if(!rightTabs || header->hwndFrom!=rightTabs) return false;
    if(header->code==TCN_SELCHANGE) {
        int selection=TabCtrl_GetCurSel(rightTabs);
        if(selection>=0 && selection<3) selectRightPanel(GetParent(rightTabs),static_cast<RightPanelTab>(selection));
    }
    result=0; return true;
}
int rightPanelTabMinimumWidth(HDC dc,HFONT font,int dpi) {
    int width=0;
    for(auto id:tabLabels)
        width=std::max(width,static_cast<int>(uiLayout::measure(dc,font,wikiUiText(id).c_str()).cx));
    return width+uiLayout::scale(16,dpi);
}
int rightPanelPreferredWidth(HWND owner) {
    auto dc=GetDC(owner);
    if(!dc) return 140;
    const auto dpi=uiLayout::dpi(owner);
    const auto width=3*rightPanelTabMinimumWidth(dc,uiBoldFont?uiBoldFont:uiFont,dpi)+uiLayout::scale(12,dpi);
    ReleaseDC(owner,dc);
    return std::max(140,width);
}
int layoutBacklinks(int right,int bodyLeft,int top,int height) {
    if(rightPanelOpen && !IsWindow(panel) && (!mainWindow || !ensurePanel(mainWindow))) return 0;
    if(!IsWindow(panel)) return 0;
    const int room=right-bodyLeft;
    const int divider=splitter?4:0;
    const int maximum=std::clamp(room-(splitViewEnabled()?260:128)-divider,0,640);
    const int minimum=std::min(rightPanelPreferredWidth(mainWindow),maximum);
    const int width=rightPanelOpen && !focusMode?std::clamp(backlinkPanelWidth?backlinkPanelWidth:room/3,minimum,maximum):0;
    if(width) {
        const bool changed=actualWidth!=width;
        actualWidth=width;
        const auto dpi=uiLayout::dpi(rightTabs);
        const auto preferred=rightPanelPreferredWidth(mainWindow);
        const int gutter=uiLayout::scale(12,dpi);
        const int columns=std::clamp((width-gutter)/std::max(1,(preferred-gutter)/3),1,3);
        const int rowHeight=std::max(uiLayout::scale(30,dpi),
            static_cast<int>(uiLayout::measureWindow(rightTabs,uiBoldFont?uiBoldFont:uiFont,L"Ag").cy)+uiLayout::scale(10,dpi));
        int header=std::min(height,((3+columns-1)/columns)*rowHeight);
        SetWindowPos(rightTabs,HWND_TOP,right-width,top,width,header,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        SendMessageW(rightTabs,TCM_SETITEMSIZE,0,MAKELPARAM(std::max(1,(width-gutter)/columns),std::max(1,rowHeight-3)));
        // A narrow window can wrap tabs onto multiple rows instead of clipping labels.
        for(int i=0;i<3;++i) {
            RECT item{};
            if(TabCtrl_GetItemRect(rightTabs,i,&item)) header=std::min(height,std::max(header,static_cast<int>(item.bottom)+2));
        }
        SetWindowPos(rightTabs,HWND_TOP,right-width,top,width,header,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        TabCtrl_SetCurSel(rightTabs,static_cast<int>(rightPanelTab));
        SetWindowPos(panel,nullptr,right-width,top+header,width,std::max(1,height-header),
                     SWP_NOZORDER|SWP_NOACTIVATE|(rightPanelTab==RightPanelTab::Backlinks?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
        if(auto outline=outlineWindow()) SetWindowPos(outline,nullptr,right-width,top+header,width,std::max(1,height-header),SWP_NOZORDER|SWP_NOACTIVATE);
        if(auto graph=localGraphWindow()) SetWindowPos(graph,nullptr,right-width,top+header,width,std::max(1,height-header),SWP_NOZORDER|SWP_NOACTIVATE);
        showOutline(rightPanelTab==RightPanelTab::Outline);
        showLocalGraph(rightPanelTab==RightPanelTab::Graph);
        if(rightPanelTab==RightPanelTab::Backlinks && displayRows.empty()) refreshBacklinks();
        if(changed) sizeRows();
        InvalidateRect(panel,nullptr,TRUE);
        if(splitter) SetWindowPos(splitter,HWND_TOP,right-width-divider,top,divider,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    } else {
        actualWidth=0;
        ShowWindow(panel,SW_HIDE);
        ShowWindow(rightTabs,SW_HIDE);
        showOutline(false);
        showLocalGraph(false);
        if(splitter) ShowWindow(splitter,SW_HIDE);
    }
    return width?width+divider:0;
}
bool handleBacklinkDraw(const DRAWITEMSTRUCT& item) {
    if(rightTabs && item.hwndItem==rightTabs) {
        auto rect=item.rcItem;
        const bool selected=static_cast<int>(item.itemID)==TabCtrl_GetCurSel(rightTabs);
        auto bg=CreateSolidBrush(activePaletteTone(selected?Tone::Selection:Tone::Sidebar));
        FillRect(item.hDC,&rect,bg); DeleteObject(bg);
        auto label=item.itemID<3?wikiUiText(tabLabels[item.itemID]):std::wstring{};
        auto old=SelectObject(item.hDC,selected&&uiBoldFont?uiBoldFont:uiFont);
        SetBkMode(item.hDC,TRANSPARENT); SetTextColor(item.hDC,activePaletteTone(Tone::Text));
        DrawTextW(item.hDC,label.c_str(),-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        SelectObject(item.hDC,old);
        if(selected) {
            RECT line{rect.left,rect.bottom-2,rect.right,rect.bottom};
            auto accent=CreateSolidBrush(activePaletteTone(Tone::Link)); FillRect(item.hDC,&line,accent); DeleteObject(accent);
        }
        return true;
    }
    if(item.hwndItem!=panel || !panel) return false;
    auto rect=item.rcItem;
    const auto* row=item.itemID<displayRows.size()?&displayRows[item.itemID]:nullptr;
    const bool selected=row && row->backlink && (item.itemState&ODS_SELECTED);
    HBRUSH background=CreateSolidBrush(selected?themeColor(Tone::Selection,dark?RGB(43,63,82):RGB(208,229,247)):
                                           themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(245,245,245)));
    FillRect(item.hDC,&rect,background); DeleteObject(background);
    if(!row) return true;
    rect=itemTextRect(rect,row->backlink.has_value());
    const auto old=SelectObject(item.hDC,row->heading && uiBoldFont?uiBoldFont:uiFont);
    SetBkMode(item.hDC,TRANSPARENT);
    SetTextColor(item.hDC,row->backlink?(themeColor(Tone::Muted,dark?RGB(171,184,197):RGB(75,89,102),dark)):
                                          (themeColor(Tone::Text,dark?RGB(232,232,232):RGB(30,30,30),dark)));
    DrawTextW(item.hDC,row->text.c_str(),-1,&rect,DT_WORDBREAK|DT_NOPREFIX);
    SelectObject(item.hDC,old);
    if(row->backlink && (item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT))
        drawThemedFocusRect(item.hDC,item.rcItem,dark);
    return true;
}
void queueSelectedBacklink(HWND owner) {
    if(!rightPanelOpen || rightPanelTab!=RightPanelTab::Backlinks || !IsWindow(panel)) return;
    auto row=SendMessageW(panel,LB_GETCURSEL,0,0);
    if(row>=0 && static_cast<size_t>(row)<displayRows.size() && displayRows[row].backlink) {
        pending=rows[*displayRows[row].backlink];
        PostMessageW(owner,backlinkNavigateMessage,0,0);
    }
}
void openSelectedBacklink() {
    if(!rightPanelOpen || rightPanelTab!=RightPanelTab::Backlinks || !pending) return;
    auto target=std::move(*pending);
    pending.reset();
    navigateBacklink(target);
}
bool backlinksOpened() { return rightPanelOpen; }
