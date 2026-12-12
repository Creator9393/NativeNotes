#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "DialogAppearance.h"
#include "UiTextLayout.h"
#include "ThemePalette.h"
#include "HelpActions.h"
#include "../resources/AppVersion.h"
#include "AppState.h"
#include "TextUtil.h"
#include "ContextMenus.h"
#include "StoreBuild.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
#include <array>
#include <cstring>

namespace {
constexpr int SearchId=6101, ListId=6102;
HACCEL appAccelerators{};
HWND shortcutWindow{};
HFONT shortcutFont{};
std::vector<ShortcutEntry> entries;

std::array<int,3> shortcutWidths(HDC dc,HFONT font,int dpi) {
    const UINT titles[]{IDS_MUI_HELP_CATEGORY,IDS_MUI_HELP_ACTION,IDS_MUI_HELP_SHORTCUT};
    std::array<int,3> result{};
    for(int i=0;i<3;++i)
        result[i]=(std::max)(uiLayout::scale(i==0?70:i==1?100:110,dpi),
            int(uiLayout::measure(dc,font,tr(titles[i])).cx)+uiLayout::scale(18,dpi));
    for(const auto& entry:entries) {
        const std::wstring* cells[]{&entry.category,&entry.action,&entry.key};
        for(int i=0;i<3;++i)
            result[i]=(std::max)(result[i],int(uiLayout::measure(dc,font,cells[i]->c_str()).cx)+uiLayout::scale(18,dpi));
    }
    return result;
}

void appendShortcut(std::vector<ShortcutEntry>& rows,ShortcutEntry entry) {
    auto row=std::find_if(rows.begin(),rows.end(),[&](const ShortcutEntry& item) {
        return item.category==entry.category && item.action==entry.action;
    });
    if(row==rows.end()) { rows.push_back(std::move(entry)); return; }
    size_t start=0;
    while(start<row->key.size()) {
        size_t end=row->key.find(L", ",start);
        if(row->key.substr(start,end==std::wstring::npos?end:end-start)==entry.key) return;
        if(end==std::wstring::npos) break;
        start=end+2;
    }
    row->key+=L", "+entry.key;
}

std::wstring menuText(HMENU menu,int position,const MENUITEMINFOW& info) {
    if(info.dwItemData) return *reinterpret_cast<const std::wstring*>(info.dwItemData);
    wchar_t buffer[256]{}; GetMenuStringW(menu,position,buffer,256,MF_BYPOSITION); return buffer;
}

bool findMenuAction(HMENU menu,UINT id,std::wstring& action) {
    for(int i=0;i<GetMenuItemCount(menu);++i) {
        MENUITEMINFOW info{}; info.cbSize=sizeof(info); info.fMask=MIIM_ID|MIIM_SUBMENU|MIIM_DATA|MIIM_FTYPE;
        if(!GetMenuItemInfoW(menu,i,TRUE,&info) || (info.fType&MFT_SEPARATOR)) continue;
        if(info.hSubMenu && findMenuAction(info.hSubMenu,id,action)) return true;
        if(!info.hSubMenu && info.wID==id) {
            action=menuText(menu,i,info);
            auto tab=action.find(L'\t'); if(tab!=std::wstring::npos) action.resize(tab);
            return true;
        }
    }
    return false;
}

void appendMenuShortcuts(HMENU menu,const std::wstring& category,std::vector<ShortcutEntry>& rows) {
    for(int i=0;i<GetMenuItemCount(menu);++i) {
        MENUITEMINFOW info{}; info.cbSize=sizeof(info); info.fMask=MIIM_SUBMENU|MIIM_DATA|MIIM_FTYPE;
        if(!GetMenuItemInfoW(menu,i,TRUE,&info) || (info.fType&MFT_SEPARATOR)) continue;
        if(info.hSubMenu) { appendMenuShortcuts(info.hSubMenu,category,rows); continue; }
        auto label=menuText(menu,i,info);
        auto split=label.find(L'\t');
        if(split==std::wstring::npos || split+1>=label.size()) continue;
        ShortcutEntry row{category,label.substr(0,split),label.substr(split+1)};
        appendShortcut(rows,std::move(row));
    }
}

std::wstring keyName(const ACCEL& key) {
    std::wstring name;
    if(key.fVirt&FCONTROL) name+=L"Ctrl+";
    if(key.fVirt&FALT) name+=L"Alt+";
    if(key.fVirt&FSHIFT) name+=L"Shift+";
    if(key.key>=VK_F1 && key.key<=VK_F24) return name+L"F"+std::to_wstring(key.key-VK_F1+1);
    switch(key.key) {
    case VK_TAB: return name+L"Tab";
    case VK_UP: return name+L"↑";
    case VK_DOWN: return name+L"↓";
    case VK_LEFT: return name+L"←";
    case VK_RIGHT: return name+L"→";
    case VK_ADD: return name+L"Num +";
    case VK_SUBTRACT: return name+L"Num -";
    case VK_OEM_PLUS: return name+L"+";
    case VK_OEM_MINUS: return name+L"-";
    case VK_OEM_COMMA: return name+L",";
    case VK_OEM_5: return name+L"\\";
    default: break;
    }
    if((key.key>='A' && key.key<='Z') || (key.key>='0' && key.key<='9')) return name+static_cast<wchar_t>(key.key);
    wchar_t buffer[64]{}; UINT scan=MapVirtualKeyW(key.key,MAPVK_VK_TO_VSC);
    if(GetKeyNameTextW(static_cast<LONG>(scan<<16),buffer,64)) return name+buffer;
    return name+std::to_wstring(key.key);
}

void fillList(HWND window) {
    HWND list=GetDlgItem(window,ListId),search=GetDlgItem(window,SearchId);
    wchar_t query[256]{}; GetWindowTextW(search,query,256);
    std::wstring needle=query;
    std::transform(needle.begin(),needle.end(),needle.begin(),towlower);
    ListView_DeleteAllItems(list);
    for(const auto& entry:entries) {
        std::wstring haystack=entry.category+L" "+entry.action+L" "+entry.key;
        std::transform(haystack.begin(),haystack.end(),haystack.begin(),towlower);
        if(!needle.empty() && haystack.find(needle)==std::wstring::npos) continue;
        LVITEMW item{}; item.mask=LVIF_TEXT; item.iItem=ListView_GetItemCount(list); item.pszText=const_cast<LPWSTR>(entry.category.c_str());
        int row=ListView_InsertItem(list,&item);
        ListView_SetItemText(list,row,1,const_cast<LPWSTR>(entry.action.c_str()));
        ListView_SetItemText(list,row,2,const_cast<LPWSTR>(entry.key.c_str()));
    }
    RECT area{}; GetClientRect(list,&area);
    int width=area.right-area.left;
    if(auto dc=GetDC(list)) {
        auto columns=shortcutWidths(dc,shortcutFont,uiLayout::dpi(window));
        ReleaseDC(list,dc);
        columns[1]+=(std::max)(0,width-columns[0]-columns[1]-columns[2]-2);
        for(int i=0;i<3;++i) ListView_SetColumnWidth(list,i,columns[i]);
    }
}

COLORREF shortcutListBackground() { return themeColor(Tone::Sidebar,dark?RGB(32,32,32):RGB(255,255,255)); }
COLORREF shortcutSearchBackground() { return themeColor(Tone::Body,dark?RGB(42,42,42):RGB(255,255,255)); }
COLORREF shortcutBackground() { return themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(245,245,245)); }
COLORREF shortcutForeground() { return themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31)); }

// Keep native header sizing/scrolling, but give its cells the same
// palette as the list instead of a system-white header in dark themes.
LRESULT CALLBACK shortcutListProc(HWND list,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) {
    if(message==WM_NOTIFY && l) {
        auto* header=reinterpret_cast<NMHDR*>(l);
        if(header->hwndFrom==ListView_GetHeader(list) && header->code==NM_CUSTOMDRAW) {
            auto& draw=*reinterpret_cast<NMCUSTOMDRAW*>(l);
            if(draw.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if(draw.dwDrawStage==CDDS_ITEMPREPAINT) {
                RECT rect=draw.rc;
                wchar_t label[64]{}; HDITEMW item{}; item.mask=HDI_TEXT; item.pszText=label; item.cchTextMax=64;
                Header_GetItem(header->hwndFrom,static_cast<int>(draw.dwItemSpec),&item);
                const auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                SetDCBrushColor(draw.hdc,dialogButtonBackground(dark)); FillRect(draw.hdc,&rect,brush);
                SetDCBrushColor(draw.hdc,activePaletteTone(Tone::Border)); FrameRect(draw.hdc,&rect,brush);
                rect.left+=uiLayout::scale(5,uiLayout::dpi(list));
                SetBkMode(draw.hdc,TRANSPARENT); SetTextColor(draw.hdc,dialogText(dark));
                auto old=SelectObject(draw.hdc,shortcutFont);
                DrawTextW(draw.hdc,label,-1,&rect,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
                SelectObject(draw.hdc,old);
                return CDRF_SKIPDEFAULT;
            }
        }
    }
    if(message==WM_NCDESTROY) RemoveWindowSubclass(list,shortcutListProc,id);
    return DefSubclassProc(list,message,w,l);
}
LRESULT drawShortcutList(NMLVCUSTOMDRAW& draw) {
    if(draw.nmcd.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if(draw.nmcd.dwDrawStage!=CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;
    auto list=draw.nmcd.hdr.hwndFrom;
    auto row=static_cast<int>(draw.nmcd.dwItemSpec);
    RECT rect{};
    if(!ListView_GetItemRect(list,row,&rect,LVIR_BOUNDS)) return CDRF_DODEFAULT;
    RECT client{}; GetClientRect(list,&client);
    RECT fill{0,rect.top,client.right,rect.bottom};
    auto dc=draw.nmcd.hdc;
    bool selected=(ListView_GetItemState(list,row,LVIS_SELECTED)&LVIS_SELECTED)!=0;
    SetDCBrushColor(dc,selected?dialogSelection(dark):shortcutListBackground());
    FillRect(dc,&fill,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetBkMode(dc,TRANSPARENT); SetTextColor(dc,shortcutForeground());
    auto old=SelectObject(dc,shortcutFont);
    const auto header=ListView_GetHeader(list);
    const int padding=uiLayout::scale(5,uiLayout::dpi(list));
    for(int column=0;column<3;++column) {
        RECT headerCell{};
        if(!Header_GetItemRect(header,column,&headerCell)) continue;
        MapWindowPoints(header,list,reinterpret_cast<POINT*>(&headerCell),2);
        RECT cell{headerCell.left+padding,rect.top,headerCell.right-padding,rect.bottom};
        wchar_t text[512]{}; ListView_GetItemText(list,row,column,text,512);
        DrawTextW(dc,text,-1,&cell,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    }
    SelectObject(dc,old);
    if(selected && GetFocus()==list && (ListView_GetItemState(list,row,LVIS_FOCUSED)&LVIS_FOCUSED))
        drawThemedFocusRect(dc,fill,dark);
    return CDRF_SKIPDEFAULT;
}

void themeShortcutWindow(HWND window) {
    if(!window) return;
    themeOwnedDialogCaption(window,dark);
    HWND list=GetDlgItem(window,ListId),search=GetDlgItem(window,SearchId);
    SetWindowTheme(list,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    SetWindowTheme(ListView_GetHeader(list),dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    SetWindowTheme(search,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    ListView_SetBkColor(list,shortcutListBackground());
    ListView_SetTextBkColor(list,shortcutListBackground());
    ListView_SetTextColor(list,shortcutForeground());
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_FRAME);
}

LRESULT CALLBACK shortcutProc(HWND window,UINT message,WPARAM w,LPARAM l) {
    switch(message) {
    case WM_CREATE: {
        int dpi=GetDpiForWindow(window); if(dpi<96) dpi=96;
        shortcutFont=CreateFontW(-MulDiv(10,dpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        HWND search=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,
            12,12,400,28,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(SearchId)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(search,WM_SETFONT,reinterpret_cast<WPARAM>(shortcutFont),TRUE);
        SendMessageW(search,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(tr(IDS_MUI_HELP_SEARCH_CUE)));
        HWND list=CreateWindowExW(WS_EX_CLIENTEDGE,WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS,
            12,48,600,390,window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ListId)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(list,WM_SETFONT,reinterpret_cast<WPARAM>(shortcutFont),TRUE);
        ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
        SetWindowSubclass(list,shortcutListProc,1,0);
        for(int i=0;i<3;++i) { LVCOLUMNW column{}; column.mask=LVCF_TEXT|LVCF_WIDTH;
            const wchar_t* title=i==0?tr(IDS_MUI_HELP_CATEGORY):i==1?tr(IDS_MUI_HELP_ACTION):tr(IDS_MUI_HELP_SHORTCUT);
            column.pszText=const_cast<LPWSTR>(title); column.cx=MulDiv(i==0?90:i==1?310:145,dpi,96);
            ListView_InsertColumn(list,i,&column);
        }
        themeShortcutWindow(window); fillList(window); SetFocus(search); return 0;
    }
    case WM_SIZE: {
        int width=LOWORD(l),height=HIWORD(l);
        auto s=[&](int value){return uiLayout::scale(value,uiLayout::dpi(window));};
        MoveWindow(GetDlgItem(window,SearchId),s(12),s(12),(std::max)(1,width-s(24)),s(28),TRUE);
        MoveWindow(GetDlgItem(window,ListId),s(12),s(48),(std::max)(1,width-s(24)),(std::max)(1,height-s(60)),TRUE);
        fillList(window); return 0;
    }
    case WM_COMMAND: if(LOWORD(w)==SearchId && HIWORD(w)==EN_CHANGE) { fillList(window); return 0; } break;
    case WM_NOTIFY: {
        auto* header=reinterpret_cast<NMHDR*>(l);
        if(header && header->hwndFrom==GetDlgItem(window,ListId) && header->code==NM_CUSTOMDRAW)
            return drawShortcutList(*reinterpret_cast<NMLVCUSTOMDRAW*>(l));
        break;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: {
        HDC dc=reinterpret_cast<HDC>(w);
        SetTextColor(dc,shortcutForeground());
        SetBkColor(dc,shortcutSearchBackground());
        SetDCBrushColor(dc,shortcutSearchBackground());
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_ERASEBKGND: {
        RECT area{}; GetClientRect(window,&area);
        HBRUSH brush=CreateSolidBrush(shortcutBackground());
        FillRect(reinterpret_cast<HDC>(w),&area,brush); DeleteObject(brush); return 1;
    }
    case WM_CLOSE: DestroyWindow(window); return 0;
    case WM_DESTROY:
        if(shortcutWindow==window) shortcutWindow=nullptr;
        if(shortcutFont) { DeleteObject(shortcutFont); shortcutFont=nullptr; } return 0;
    }
    return DefWindowProcW(window,message,w,l);
}
}

void setHelpAccelerators(HACCEL table) { appAccelerators=table; }

std::vector<ShortcutEntry> collectShortcuts(HMENU menu,HACCEL table) {
    std::vector<ShortcutEntry> result;
    if(!menu || !table) return result;
    int count=CopyAcceleratorTableW(table,nullptr,0);
    std::vector<ACCEL> accelerators(static_cast<size_t>(count));
    CopyAcceleratorTableW(table,accelerators.data(),count);
    const wchar_t* categories[]={tr(IDS_MUI_CATEGORY_FILE),tr(IDS_MUI_CATEGORY_EDIT),tr(IDS_MUI_CATEGORY_SEARCH),tr(IDS_MUI_CATEGORY_VIEW),tr(IDS_MUI_CATEGORY_NOTE),tr(IDS_MUI_CATEGORY_SETTINGS),tr(IDS_MUI_CATEGORY_HELP)};
    for(const auto& key:accelerators) {
        std::wstring category=tr(IDS_MUI_CATEGORY_OTHER),action;
        for(int i=0;i<7 && i<GetMenuItemCount(menu);++i) {
            HMENU section=GetSubMenu(menu,i);
            if(section && findMenuAction(section,key.cmd,action)) { category=categories[i]; break; }
        }
        if(action.empty()) action=uiFormat(IDS_MUI_HELP_COMMAND_FALLBACK,{std::to_wstring(key.cmd)});
        appendShortcut(result,{category,action,keyName(key)});
    }
    for(int i=0;i<7 && i<GetMenuItemCount(menu);++i) {
        HMENU section=GetSubMenu(menu,i);
        if(section) appendMenuShortcuts(section,categories[i],result);
    }
    std::stable_sort(result.begin(),result.end(),[&](const auto& a,const auto& b) {
        auto order=[&](const std::wstring& name) { for(int i=0;i<7;++i) if(name==categories[i]) return i; return 7; };
        return order(a.category)<order(b.category);
    });
    return result;
}

HWND showShortcutList(HWND owner) {
    if(shortcutWindow && IsWindow(shortcutWindow)) { ShowWindow(shortcutWindow,SW_SHOWNORMAL); SetForegroundWindow(shortcutWindow); return shortcutWindow; }
    static bool registered=false;
    if(!registered) { WNDCLASSW wc{}; wc.hInstance=GetModuleHandleW(nullptr); wc.lpszClassName=L"NativeNotesShortcuts";
        wc.lpfnWndProc=shortcutProc; wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); RegisterClassW(&wc); registered=true; }
    entries=collectShortcuts(GetMenu(owner),appAccelerators);
    HMENU treeMenu=buildTreeContextMenu(false);
    appendMenuShortcuts(treeMenu,tr(IDS_MUI_CATEGORY_NOTE),entries);
    DestroyMenu(treeMenu);
    RECT parent{}; GetWindowRect(owner,&parent);
    int dpi=GetDpiForWindow(owner); if(dpi<96) dpi=96;
    int width=MulDiv(680,dpi,96);
    if(auto dc=GetDC(owner)) {
        auto font=CreateFontW(-MulDiv(10,dpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        const auto columns=shortcutWidths(dc,font,dpi);
        width=(std::max)(width,columns[0]+columns[1]+columns[2]+uiLayout::scale(60,dpi));
        if(font) DeleteObject(font);
        ReleaseDC(owner,dc);
        MONITORINFO monitor{sizeof(monitor)};
        if(GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&monitor))
            width=(std::min)(width,int(monitor.rcWork.right-monitor.rcWork.left));
    }
    shortcutWindow=CreateWindowExW(0,L"NativeNotesShortcuts",tr(IDS_MUI_HELP_TITLE),WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        parent.left+60,parent.top+60,width,MulDiv(520,dpi,96),owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(shortcutWindow) ShowWindow(shortcutWindow,SW_SHOW);
    return shortcutWindow;
}

void refreshShortcutListTheme() { themeShortcutWindow(shortcutWindow); }

const wchar_t* appVersion() { return NN_WIDEN(NN_VERSION_TEXT); }

std::wstring appWindowTitle() { return std::wstring(L"NativeNotes ")+appVersion(); }
std::wstring appBuildTime() {
    std::string built=std::string(__DATE__)+" "+__TIME__;
    return std::wstring(built.begin(),built.end());
}

std::wstring aboutText() {
    auto text=uiFormat(IDS_MUI_ABOUT_DETAILS,{appVersion(),appBuildTime()});
    if constexpr(storeBuild) text+=std::wstring(L"\n")+tr(IDS_MUI_ABOUT_STORE);
    return text;
}

std::wstring windowsDisplayName(unsigned long major,unsigned long minor,unsigned long build) {
    std::wstring name=build>=22000?tr(IDS_MUI_WINDOWS_11):major==10?tr(IDS_MUI_WINDOWS_10):
        uiFormat(IDS_MUI_WINDOWS_VERSION,{std::to_wstring(major),std::to_wstring(minor)});
    return uiFormat(IDS_MUI_WINDOWS_BUILD,{name,std::to_wstring(build)});
}

std::wstring debugInformation(HWND owner) {
    struct OsVersion { DWORD size,major,minor,build,platform; wchar_t servicePack[128]; WORD servicePackMajor,servicePackMinor,suiteMask; BYTE productType,reserved; } os{};
    os.size=sizeof(os);
    HMODULE ntdll=GetModuleHandleW(L"ntdll.dll");
    using VersionFn=LONG (WINAPI *)(void*);
    auto version=ntdll?reinterpret_cast<VersionFn>(GetProcAddress(ntdll,"RtlGetVersion")):nullptr;
    bool known=version && version(&os)==0;
    int dpi=owner?GetDpiForWindow(owner):96; if(dpi<=0) dpi=96;
    return uiFormat(IDS_MUI_DEBUG_INFORMATION,{
        appVersion(),appBuildTime(),known?windowsDisplayName(os.major,os.minor,os.build):tr(IDS_MUI_DEBUG_UNKNOWN),
        std::to_wstring(MulDiv(dpi,100,96)),std::to_wstring(dpi),std::to_wstring(GetSystemMetrics(SM_CMONITORS)),
        dark?tr(IDS_MUI_DARK_THEME):tr(IDS_MUI_LIGHT_THEME),wideUtf8(editorFontName),std::to_wstring(editorFontSize)});
}

namespace {
bool debugInfoToClipboard(HWND owner,const std::wstring& info) {
    size_t bytes=(info.size()+1)*sizeof(wchar_t);
    HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if(!memory) return false;
    void* data=GlobalLock(memory);
    if(!data) { GlobalFree(memory); return false; }
    memcpy(data,info.c_str(),bytes); GlobalUnlock(memory);
    // Allocate the replacement before clearing the existing clipboard.
    if(!OpenClipboard(owner)) { GlobalFree(memory); return false; }
    if(!EmptyClipboard()) { GlobalFree(memory); CloseClipboard(); return false; }
    if(!SetClipboardData(CF_UNICODETEXT,memory)) { GlobalFree(memory); CloseClipboard(); return false; }
    CloseClipboard();
    return true;
}
}
bool copyDebugInformation(HWND owner,bool showConfirmation,DebugClipboardSink sink) {
    auto info=debugInformation(owner);
    if(!(sink?sink:debugInfoToClipboard)(owner,info)) return false;
    if(showConfirmation) themedMessageBox(owner,tr(IDS_MUI_DEBUG_COPIED),tr(IDS_MUI_COPIED),MB_OK|MB_ICONINFORMATION);
    return true;
}
