#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "AppState.h"
#include "Documents.h"
#include "SplitView.h"
#include "Theme.h"
#include "ThemePalette.h"
#include "Ids.h"
#include "SettingsSession.h"
#include "NoteLinks.h"
#include "../resources/SplitStrings.h"
#include "../resources/TabStrings.h"
#include <windowsx.h>
#include <algorithm>
#include <array>
#include <cmath>

std::wstring tabLabel(const Document& d) {
    std::wstring full=documentName(d), result=full;
    HWND owner=mainWindow?mainWindow:tabs;
    HDC dc=GetDC(owner);
    if(dc) {
        HFONT old=static_cast<HFONT>(SelectObject(dc,uiFont?uiFont:GetStockObject(DEFAULT_GUI_FONT)));
        SIZE size{};
        while(result.size()>1) {
            auto shown=result==full?result:result+L"…";
            GetTextExtentPoint32W(dc,shown.c_str(),static_cast<int>(shown.size()),&size);
            if(size.cx<=180) break;
            result.pop_back();
        }
        SelectObject(dc,old); ReleaseDC(owner,dc);
    }
    if(result!=full) result+=L"…";
    return result+L"   ";
}

int tabCloseHit(HWND h,int x,int y) {
    TCHITTESTINFO hit{}; hit.pt={x,y}; int index=TabCtrl_HitTest(h,&hit);
    RECT box{};
    return index>=0 && TabCtrl_GetItemRect(h,index,&box) && x>=box.right-24 && x<box.right-3?documentForTab(h,index):-1;
}

static RECT tabPinRect(const RECT& box) {
    return {box.right-49,box.top,box.right-25,box.bottom};
}

int tabPinHit(HWND h,int x,int y) {
    TCHITTESTINFO hit{}; hit.pt={x,y}; int index=TabCtrl_HitTest(h,&hit);
    RECT box{};
    if(index<0 || !TabCtrl_GetItemRect(h,index,&box)) return -1;
    const auto pin=tabPinRect(box);
    return PtInRect(&pin,hit.pt)?documentForTab(h,index):-1;
}

namespace {
double pinLuminance(COLORREF color) {
    auto linear=[](BYTE value) {
        const double s=value/255.0;
        return s<=0.04045?s/12.92:std::pow((s+0.055)/1.055,2.4);
    };
    return 0.2126*linear(GetRValue(color))+0.7152*linear(GetGValue(color))+0.0722*linear(GetBValue(color));
}
COLORREF pinInk(COLORREF background,bool pinned) {
    if(pinned) return themeColor(Tone::Link,dark?RGB(140,196,242):RGB(11,79,138));
    auto muted=themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94));
    const double bg=pinLuminance(background);
    auto readable=[&](COLORREF color) {
        const double ink=pinLuminance(color);
        return (max(bg,ink)+0.05)/(min(bg,ink)+0.05)>=3.5;
    };
    if(!readable(muted)) muted=themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31));
    // Find the softest tint that stays visible against this tab's actual background.
    int low=0,high=100;
    while(low<high) {
        const int weight=(low+high+1)/2;
        if(readable(blendTone(muted,background,weight))) low=weight;
        else high=weight-1;
    }
    return blendTone(muted,background,low);
}
void paintTabPin(HDC dc,int x,int y,bool pinned,COLORREF background) {
    HPEN pen=CreatePen(PS_SOLID,1,pinInk(background,pinned));
    auto previous=SelectObject(dc,pen);
    // The same pushpin silhouette in two orientations: upright or leaning 45 degrees.
    auto stroke=[&](auto points) {
        for(auto& point:points) {
            LONG px=point.x,py=point.y;
            if(pinned) { point.x=MulDiv(px-py,181,256); point.y=MulDiv(px+py,181,256); }
            point.x+=x; point.y+=y;
        }
        Polyline(dc,points.data(),static_cast<int>(points.size()));
    };
    stroke(std::array<POINT,2>{{{-5,-6},{5,-6}}});
    stroke(std::array<POINT,6>{{{-3,-6},{-3,-1},{-5,1},{5,1},{3,-1},{3,-6}}});
    stroke(std::array<POINT,2>{{{0,1},{0,7}}});
    SelectObject(dc,previous); DeleteObject(pen);
}

HWND pinTipTab{};
RECT pinTipBounds{};
UINT pinTipText{};
TTTOOLINFOW pinTool(HWND tab) {
    TTTOOLINFOW tool{};
    tool.cbSize=TTTOOLINFOW_V2_SIZE;
    tool.hwnd=tab; tool.uId=IDS_TAB_PIN_ACTION;
    tool.hinst=GetModuleHandleW(nullptr);
    return tool;
}
void clearTabPinTip(HWND tab) {
    if(pinTipTab!=tab || !pinTipTab) return;
    if(IsWindow(findTips)) {
        auto tool=pinTool(tab);
        SendMessageW(findTips,TTM_POP,0,0);
        SendMessageW(findTips,TTM_DELTOOLW,0,reinterpret_cast<LPARAM>(&tool));
    }
    pinTipTab=nullptr; pinTipBounds={}; pinTipText=0;
}
void hoverTabPin(HWND tab,WPARAM keys,LPARAM point) {
    const int index=tabPinHit(tab,GET_X_LPARAM(point),GET_Y_LPARAM(point));
    if(index<0 || index>=static_cast<int>(documents.size()) || !IsWindow(findTips)) {
        clearTabPinTip(tab); return;
    }
    RECT item{},client{},bounds{};
    TabCtrl_GetItemRect(tab,tabForDocument(index),&item);
    GetClientRect(tab,&client);
    const auto pin=tabPinRect(item);
    if(!IntersectRect(&bounds,&pin,&client)) { clearTabPinTip(tab); return; }
    const UINT text=documents[index].pinned?IDS_TAB_PIN_STATE:IDS_TAB_PIN_ACTION;
    if(pinTipTab!=tab || !EqualRect(&bounds,&pinTipBounds) || text!=pinTipText) {
        clearTabPinTip(pinTipTab);
        auto tool=pinTool(tab);
        tool.rect=bounds;
        tool.lpszText=MAKEINTRESOURCEW(text);
        if(!SendMessageW(findTips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool))) return;
        pinTipTab=tab; pinTipBounds=bounds; pinTipText=text;
    }
    // Relay only after the tool rectangle and string match the pin under the mouse.
    // This avoids automatic subclass ordering and stale tooltips when tabs are reordered.
    MSG mouse{};
    mouse.hwnd=tab; mouse.message=WM_MOUSEMOVE; mouse.wParam=keys; mouse.lParam=point;
    mouse.time=GetMessageTime(); mouse.pt={GET_X_LPARAM(point),GET_Y_LPARAM(point)};
    ClientToScreen(tab,&mouse.pt);
    SendMessageW(findTips,TTM_RELAYEVENT,0,reinterpret_cast<LPARAM>(&mouse));
}
}

void paintTabItem(HDC dc,const RECT& box,int index,bool selected) {
    const COLORREF background=selected?themeColor(Tone::Body,dark?RGB(26,26,26):RGB(255,255,255)):themeColor(Tone::Sidebar,dark?RGB(40,40,40):RGB(236,236,236));
    HBRUSH fill=CreateSolidBrush(background);
    FillRect(dc,&box,fill); DeleteObject(fill);
    if(selected) { RECT line=box; line.bottom=line.top+2; HBRUSH accent=CreateSolidBrush(themeColor(Tone::Link,dark?RGB(76,162,230):RGB(15,108,189),dark)); FillRect(dc,&line,accent); DeleteObject(accent); }
    RECT edge=box; edge.left=edge.right-1;
    HBRUSH border=CreateSolidBrush(themeColor(Tone::Border,dark?RGB(56,56,56):RGB(212,212,212),dark)); FillRect(dc,&edge,border); DeleteObject(border);
    std::wstring name=index<static_cast<int>(documents.size())?documentName(documents[index]):L"";
    bool pinned=index<static_cast<int>(documents.size()) && documents[index].pinned;
    RECT textBox=box; textBox.left+=10; textBox.right-=48;
    SetBkMode(dc,TRANSPARENT); SetTextColor(dc,selected?themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31)):themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94)));
    HFONT old=reinterpret_cast<HFONT>(SelectObject(dc,selected&&uiBoldFont?uiBoldFont:uiFont));
    DrawTextW(dc,name.c_str(),-1,&textBox,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old);
    int cx=box.right-14, cy=(box.top+box.bottom)/2;
    if(index<static_cast<int>(documents.size())) {
        const auto pin=tabPinRect(box);
        paintTabPin(dc,(pin.left+pin.right)/2,cy,pinned,background);
    }
    if(tabHover==index) {
        HPEN pen=CreatePen(PS_SOLID,1,themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark)); HGDIOBJ previous=SelectObject(dc,pen);
        MoveToEx(dc,cx-4,cy-4,nullptr); LineTo(dc,cx+4,cy+4);
        MoveToEx(dc,cx+4,cy-4,nullptr); LineTo(dc,cx-4,cy+4);
        SelectObject(dc,previous); DeleteObject(pen);
    } else if(index<static_cast<int>(documents.size()) && documents[index].dirty) {
        HBRUSH dot=CreateSolidBrush(themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
        HGDIOBJ previous=SelectObject(dc,dot); HPEN pen=CreatePen(PS_NULL,0,0); HGDIOBJ previousPen=SelectObject(dc,pen);
        Ellipse(dc,cx-4,cy-4,cx+4,cy+4);
        SelectObject(dc,previousPen); DeleteObject(pen); SelectObject(dc,previous); DeleteObject(dot);
    }
}

static int tabDragSource=-1,tabDragSlot=-1;
static HWND tabDragTarget{};
static POINT tabPressPoint{};
static bool tabDragging=false;
static int tabWheelRemainder=0,tabHorizontalRemainder=0;

static LRESULT CALLBACK tabScrollButtonProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT) {
        PAINTSTRUCT paint{}; HDC dc=BeginPaint(h,&paint);
        RECT bounds{}; GetClientRect(h,&bounds);
        HBRUSH background=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(236,236,236),dark));
        FillRect(dc,&bounds,background); DeleteObject(background);
        HBRUSH border=CreateSolidBrush(themeColor(Tone::Border,dark?RGB(56,56,56):RGB(212,212,212),dark));
        RECT middle{bounds.right/2,bounds.top,bounds.right/2+1,bounds.bottom};
        FillRect(dc,&middle,border); DeleteObject(border);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark));
        HFONT old=static_cast<HFONT>(SelectObject(dc,uiFont?uiFont:GetStockObject(DEFAULT_GUI_FONT)));
        RECT left=bounds,right=bounds; left.right=bounds.right/2; right.left=left.right;
        DrawTextW(dc,L"◀",-1,&left,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        DrawTextW(dc,L"▶",-1,&right,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        SelectObject(dc,old); EndPaint(h,&paint); return 0;
    }
    return DefSubclassProc(h,msg,w,l);
}

void themeTabScrollButtons(HWND tabControl) {
    if(!tabControl) return;
    HWND buttons=FindWindowExW(tabControl,nullptr,UPDOWN_CLASSW,nullptr);
    if(!buttons) return;
    SetWindowSubclass(buttons,tabScrollButtonProc,1,0);
    InvalidateRect(buttons,nullptr,TRUE);
}

bool scrollTabList(HWND tabControl,int direction) {
    if(!tabControl || !direction || TabCtrl_GetItemCount(tabControl)<2) return false;
    HWND buttons=FindWindowExW(tabControl,nullptr,UPDOWN_CLASSW,nullptr);
    if(!buttons || !IsWindowVisible(buttons)) return false;
    int position=static_cast<int>(SendMessageW(buttons,UDM_GETPOS32,0,0));
    int minimum=0,maximum=0;
    SendMessageW(buttons,UDM_GETRANGE32,reinterpret_cast<WPARAM>(&minimum),reinterpret_cast<LPARAM>(&maximum));
    int next=max(minimum,min(maximum,position+(direction>0?1:-1)));
    if(next==position) return false;
    SendMessageW(buttons,UDM_SETPOS32,0,next);
    SendMessageW(tabControl,WM_HSCROLL,MAKEWPARAM(SB_THUMBPOSITION,next),reinterpret_cast<LPARAM>(buttons));
    InvalidateRect(tabControl,nullptr,FALSE);
    return true;
}

static int pinnedTabCount(int pane=0) {
    int count=0;
    for(int index:paneDocuments(pane)) {
        if(!documents[index].pinned) break;
        ++count;
    }
    return count;
}

static bool reorderTab(int from,int to) {
    if(from<0 || to<0 || from>=static_cast<int>(documents.size()) || to>=static_cast<int>(documents.size()) || from==to) return false;
    HWND selected=active>=0 && active<static_cast<int>(documents.size())?documents[active].edit:nullptr;
    Document moved=std::move(documents[from]);
    documents.erase(documents.begin()+from);
    documents.insert(documents.begin()+to,std::move(moved));
    for(int index=0;index<static_cast<int>(documents.size());++index)
        if(documents[index].edit==selected) { active=index; break; }
    rebuildPaneTabs();
    tabHover=-1;
    updateTitle();
    writeSession();
    return true;
}

void normalizePinnedTabs() {
    for(int pane=0;pane<(splitViewEnabled()?2:1);++pane) {
        int next=0;
        auto indices=paneDocuments(pane);
        for(int local=0;local<static_cast<int>(indices.size());++local)
            if(documents[indices[local]].pinned) {
                if(local!=next) { reorderTab(indices[local],indices[next]); indices=paneDocuments(pane); }
                ++next;
            }
    }
}

void setTabPinned(int index,bool pinned) {
    if(index<0 || index>=static_cast<int>(documents.size())) return;
    HWND target=documents[index].edit;
    normalizePinnedTabs();
    for(int position=0;position<static_cast<int>(documents.size());++position)
        if(documents[position].edit==target) { index=position; break; }
    if(documents[index].pinned==pinned) return;
    int pane=documents[index].pane;
    clearTabPinTip(paneTab(pane));
    auto indices=paneDocuments(pane);
    int boundary=pinnedTabCount(pane);
    documents[index].pinned=pinned;
    int destination=indices[pinned?boundary:boundary-1];
    if(!reorderTab(index,destination)) {
        invalidatePaneTabs();
        writeSession();
    }
}

bool moveTab(int from,int to) {
    if(from<0 || from>=static_cast<int>(documents.size()) || to<0 || to>=static_cast<int>(documents.size())) return false;
    if(documents[from].pane!=documents[to].pane || documents[from].pinned ||
       tabForDocument(to)<pinnedTabCount(documents[from].pane)) return false;
    return reorderTab(from,to);
}

int tabDropSlotAtX(HWND tabControl,int x) {
    int count=TabCtrl_GetItemCount(tabControl);
    int first=pinnedTabCount(paneOfTab(tabControl));
    for(int index=first;index<count;++index) {
        RECT box{};
        if(TabCtrl_GetItemRect(tabControl,index,&box) && x<(box.left+box.right)/2) return index;
    }
    return count;
}

LRESULT CALLBACK tabPaintProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_SIZE || msg==WM_HSCROLL || msg==WM_SHOWWINDOW || msg==WM_NCDESTROY ||
       msg==TCM_INSERTITEMW || msg==TCM_DELETEITEM || msg==TCM_DELETEALLITEMS || msg==TCM_SETITEMW ||
       msg==WM_LBUTTONDOWN || msg==WM_MBUTTONDOWN || msg==WM_RBUTTONDOWN ||
       msg==WM_CONTEXTMENU || msg==WM_CAPTURECHANGED || msg==WM_MOUSELEAVE)
        clearTabPinTip(h);
    if(msg==WM_MOUSEWHEEL || msg==WM_MOUSEHWHEEL) {
        clearTabPinTip(h);
        int& remainder=msg==WM_MOUSEWHEEL?tabWheelRemainder:tabHorizontalRemainder;
        remainder+=GET_WHEEL_DELTA_WPARAM(w);
        while(remainder>=WHEEL_DELTA) {
            scrollTabList(h,msg==WM_MOUSEWHEEL?-1:1);
            remainder-=WHEEL_DELTA;
        }
        while(remainder<=-WHEEL_DELTA) {
            scrollTabList(h,msg==WM_MOUSEWHEEL?1:-1);
            remainder+=WHEEL_DELTA;
        }
        return 0;
    }
    if(msg==WM_CONTEXTMENU) {
        POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(point.x==-1 && active>=0) {
            RECT box{}; TabCtrl_GetItemRect(h,tabForDocument(active),&box);
            point={box.left+16,box.bottom}; ClientToScreen(h,&point);
        }
        POINT local=point; ScreenToClient(h,&local);
        TCHITTESTINFO hit{}; hit.pt=local;
        int index=documentForTab(h,TabCtrl_HitTest(h,&hit));
        if(index>=0 && index<static_cast<int>(documents.size())) {
            HMENU popup=CreatePopupMenu();
            AppendMenuW(popup,MF_STRING,ID_PIN_TAB,documents[index].pinned?tr(IDS_MUI_UNPIN_TAB):tr(IDS_MUI_PIN_TAB));
            if(splitViewEnabled()) AppendMenuW(popup,MF_STRING,ID_DUPLICATE_PANE,wikiUiText(IDS_SPLIT_DUPLICATE).c_str());
            int command=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,mainWindow,nullptr);
            DestroyMenu(popup);
            if(command==ID_PIN_TAB) setTabPinned(index,!documents[index].pinned);
            else if(command==ID_DUPLICATE_PANE) duplicateDocumentInPane(index,1-documents[index].pane);
        }
        return 0;
    }
    if(msg==WM_MOUSEMOVE) {
        if(tabDragSource>=0 && GetCapture()==h && (w&MK_LBUTTON)) {
            int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);
            if(!tabDragging && (abs(x-tabPressPoint.x)>=max(6,GetSystemMetrics(SM_CXDRAG)) ||
                                abs(y-tabPressPoint.y)>=max(6,GetSystemMetrics(SM_CYDRAG)))) tabDragging=true;
            if(tabDragging) {
                POINT screen{x,y}; ClientToScreen(h,&screen);
                int pane=paneAtScreenPoint(screen);
                HWND target=splitViewEnabled()?(pane>=0?paneTab(pane):nullptr):h;
                POINT local=screen; if(target) ScreenToClient(target,&local);
                int slot=target?tabDropSlotAtX(target,local.x):-1;
                if(slot!=tabDragSlot || target!=tabDragTarget) {
                    tabDragSlot=slot; tabDragTarget=target; invalidatePaneTabs();
                }
                return 0;
            }
        }
        TCHITTESTINFO hit{}; hit.pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        int next=documentForTab(h,TabCtrl_HitTest(h,&hit));
        if(next!=tabHover) { tabHover=next; invalidatePaneTabs(); }
        if(!(w&(MK_LBUTTON|MK_MBUTTON|MK_RBUTTON))) hoverTabPin(h,w,l);
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0}; TrackMouseEvent(&track);
    }
    if(msg==WM_MOUSELEAVE) { tabHover=-1; InvalidateRect(h,nullptr,FALSE); return 0; }
    if(msg==WM_LBUTTONDOWN) {
        if(splitViewEnabled()) activatePane(paneOfTab(h),false);
        int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);
        if(tabCloseHit(h,x,y)>=0 || tabPinHit(h,x,y)>=0) return 0;
        TCHITTESTINFO hit{}; hit.pt={x,y};
        int index=documentForTab(h,TabCtrl_HitTest(h,&hit));
        auto result=DefSubclassProc(h,msg,w,l);
        if(index>=0 && index<static_cast<int>(documents.size()) && !documents[index].pinned) {
            tabDragSource=index; tabPressPoint={x,y}; tabDragSlot=-1; tabDragTarget=h; tabDragging=false;
            SetCapture(h);
        }
        return result;
    }
    if(msg==WM_LBUTTONUP) {
        if(tabDragSource>=0) {
            int source=tabDragSource,slot=tabDragSlot;
            HWND target=tabDragTarget;
            bool dragged=tabDragging;
            tabDragSource=tabDragSlot=-1; tabDragTarget=nullptr; tabDragging=false;
            if(GetCapture()==h) ReleaseCapture();
            invalidatePaneTabs();
            if(dragged) {
                if(slot>=0 && target && source>=0 && source<static_cast<int>(documents.size())) {
                    if(target!=h) moveDocumentToPane(source,paneOfTab(target),slot);
                    else {
                        auto indices=paneDocuments(paneOfTab(h)); int local=tabForDocument(source);
                        int to=slot>local?slot-1:slot;
                        if(to>=0 && to<static_cast<int>(indices.size())) moveTab(source,indices[to]);
                    }
                }
                return 0;
            }
            return DefSubclassProc(h,msg,w,l);
        }
        int pin=tabPinHit(h,GET_X_LPARAM(l),GET_Y_LPARAM(l));
        if(pin>=0) { setTabPinned(pin,!documents[pin].pinned); hoverTabPin(h,w,l); return 0; }
        int index=tabCloseHit(h,GET_X_LPARAM(l),GET_Y_LPARAM(l));
        if(index>=0) { closeDocument(index); return 0; }
    }
    if(msg==WM_CAPTURECHANGED) { tabDragSource=tabDragSlot=-1; tabDragTarget=nullptr; tabDragging=false; invalidatePaneTabs(); }
    if(msg==WM_MBUTTONUP) {
        clearTabPinTip(h);
        TCHITTESTINFO hit{}; hit.pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        int index=documentForTab(h,TabCtrl_HitTest(h,&hit));
        if(index>=0) closeDocument(index);
        return 0;
    }
    if (msg==WM_ERASEBKGND) return 1;
    if (msg==WM_PAINT) {
        themeTabScrollButtons(h);
        normalizePinnedTabs();
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(h,&ps); RECT area{}; GetClientRect(h,&area);
        HBRUSH back=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(236,236,236),dark)); FillRect(dc,&area,back); DeleteObject(back);
        for (int i=0;i<TabCtrl_GetItemCount(h);++i) {
            RECT box{}; if(!TabCtrl_GetItemRect(h,i,&box)) continue;
            paintTabItem(dc,box,documentForTab(h,i),i==TabCtrl_GetCurSel(h));
        }
        if(tabDragging && tabDragTarget==h && tabDragSlot>=0 && TabCtrl_GetItemCount(h)>0) {
            RECT box{}; int count=TabCtrl_GetItemCount(h);
            if(TabCtrl_GetItemRect(h,tabDragSlot<count?tabDragSlot:count-1,&box)) {
                int x=tabDragSlot<count?box.left:box.right;
                RECT marker{x-2,area.top+3,x+2,area.bottom-3};
                HBRUSH accent=CreateSolidBrush(themeColor(Tone::Link,dark?RGB(76,162,230):RGB(15,108,189),dark));
                FillRect(dc,&marker,accent); DeleteObject(accent);
            }
        }
        EndPaint(h,&ps); return 0;
    }
    return DefSubclassProc(h,msg,w,l);
}

void switchTab(int direction) {
    if(splitViewEnabled()) {
        auto indices=paneDocuments(activePane()); int count=static_cast<int>(indices.size());
        if(count>1 && active>=0) selectDocument(indices[(tabForDocument(active)+direction+count)%count]);
        return;
    }
    int count=static_cast<int>(documents.size());
    if(count<2 || active<0) return;
    selectDocument((active+direction+count)%count);
}

void showTabList(HWND h) {
            HMENU menu=CreatePopupMenu();
            size_t labelStart=menuLabels.size();
            for(size_t i=0;i<documents.size();++i) {
                if(documents[i].pane!=activePane()) continue;
                auto label=documentName(documents[i])+(documents[i].dirty?L"  ●":L"");
                AppendMenuW(menu,MF_STRING|(static_cast<int>(i)==active?MF_CHECKED:0),3000+static_cast<UINT>(i),label.c_str());
            }
            styleMenuItems(menu);
            MENUINFO appearance{}; appearance.cbSize=sizeof(appearance); appearance.fMask=MIM_BACKGROUND;
            appearance.hbrBack=menuBrush; SetMenuInfo(menu,&appearance);
            RECT button{}; GetWindowRect(paneListButton(activePane()),&button);
            int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN|TPM_TOPALIGN,button.right,button.bottom,0,h,nullptr);
            DestroyMenu(menu);
            menuLabels.resize(labelStart);
            if(choice>=3000 && choice<3000+static_cast<int>(documents.size())) selectDocument(choice-3000);
            }
