#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "DialogAppearance.h"
#include "NoteLinks.h"
#include "UiTextLayout.h"
#include "../resources/DialogStrings.h"
#include <vector>

namespace {
HICON nativeNotesIcon(bool night,int size) {
    return reinterpret_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(night?1:2),
                                              IMAGE_ICON,size,size,LR_SHARED));
}
}

void setNativeNotesDialogIcon(HWND window,bool night) {
    // The module owns these shared resource handles; repeated theme
    // changes do not allocate persistent GDI objects.
    auto smallIcon=nativeNotesIcon(night,16);
    auto bigIcon=nativeNotesIcon(night,32);
    if(smallIcon) SendMessageW(window,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(smallIcon));
    if(bigIcon) SendMessageW(window,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(bigIcon));
    const auto ex=GetWindowLongPtrW(window,GWL_EXSTYLE);
    if(ex&WS_EX_DLGMODALFRAME) {
        // A modal-frame caption otherwise suppresses WM_SETICON.
        SetWindowLongPtrW(window,GWL_EXSTYLE,ex&~WS_EX_DLGMODALFRAME);
        SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_FRAMECHANGED);
    }
}

namespace {
constexpr UINT_PTR treeFocusSubclass=0x4e4e46;
LRESULT CALLBACK treeFocusProc(HWND tree,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) {
    if(message==WM_QUERYUISTATE) return DefSubclassProc(tree,message,w,l)|UISF_HIDEFOCUS;
    if(message==WM_UPDATEUISTATE && LOWORD(w)==UIS_CLEAR && (HIWORD(w)&UISF_HIDEFOCUS)) {
        auto flags=HIWORD(w)&~UISF_HIDEFOCUS;
        if(!flags) return 0;
        w=MAKEWPARAM(UIS_CLEAR,flags);
    }
    if(message==WM_NCDESTROY) RemoveWindowSubclass(tree,treeFocusProc,id);
    auto result=DefSubclassProc(tree,message,w,l);
    if(message==WM_SETFOCUS || message==WM_KILLFOCUS) InvalidateRect(tree,nullptr,FALSE);
    if(message==WM_UPDATEUISTATE && LOWORD(w)==UIS_INITIALIZE)
        SendMessageW(tree,WM_UPDATEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
    return result;
}
}
void useThemedTreeFocus(HWND tree) {
    if(!tree) return;
    SetWindowSubclass(tree,treeFocusProc,treeFocusSubclass,0);
    SendMessageW(tree,WM_UPDATEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
}
void drawThemedTreeFocus(HWND tree,HDC dc,HTREEITEM item) {
    if(GetFocus()!=tree || TreeView_GetSelection(tree)!=item) return;
    RECT rect{};
    if(TreeView_GetItemRect(tree,item,&rect,TRUE)) drawThemedFocusRect(dc,rect,dark);
}

namespace {
struct Notice {
    LPCWSTR text,caption;
    UINT flags;
    struct Button { int id; UINT label; };
    std::vector<Button> buttons;
};
constexpr int BodyId=2605;
int closeResult(const Notice& notice) {
    switch(notice.flags&MB_TYPEMASK) {
    case MB_OK: return IDOK;
    case MB_YESNOCANCEL: return IDCANCEL;
    default: return 0; // Yes/No must be an explicit choice.
    }
}
HICON noticeIcon(UINT flags,int size) {
    switch(flags&MB_ICONMASK) {
    case MB_ICONERROR: return LoadIconW(nullptr,IDI_ERROR);
    case MB_ICONWARNING: return LoadIconW(nullptr,IDI_WARNING);
    // Questions are NativeNotes confirmation dialogs, including session
    // recovery. Use the app's theme-specific icon instead of the system's
    // blue question mark; warning and error severity indicators remain.
    case MB_ICONQUESTION: return nativeNotesIcon(dark,size);
    case MB_ICONINFORMATION: return LoadIconW(nullptr,IDI_INFORMATION);
    default: return nullptr;
    }
}
bool buildNotice(HWND window,const Notice& notice) {
    const auto instance=GetModuleHandleW(nullptr);
    const auto owner=GetWindow(window,GW_OWNER);
    const int dpi=GetDpiForWindow(window);
    auto scale=[&](int p){ return MulDiv(p,dpi?dpi:96,96); };
    auto font=reinterpret_cast<HFONT>(SendMessageW(window,WM_GETFONT,0,0));
    if(!font) font=static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    auto icon=noticeIcon(notice.flags,scale(32));
    const int margin=scale(18),gap=scale(8),iconWidth=icon?scale(44):0;
    int buttonWidth=scale(90),buttonHeight=scale(30);
    int textWidth=scale(360);
    MONITORINFO monitor{sizeof(monitor)};
    if(GetMonitorInfoW(MonitorFromWindow(owner?owner:window,MONITOR_DEFAULTTONEAREST),&monitor))
        textWidth=(std::min)(textWidth,(std::max)(scale(180),int(monitor.rcWork.right-monitor.rcWork.left)-margin*4-iconWidth));
    RECT measured{0,0,textWidth,0};
    auto dc=GetDC(window);
    if(!dc) return false;
    for(const auto& button:notice.buttons) {
        const auto label=wikiUiText(button.label);
        buttonWidth=(std::max)(buttonWidth,uiLayout::buttonWidth(dc,font,label.c_str(),90,dpi?dpi:96));
        buttonHeight=(std::max)(buttonHeight,int(uiLayout::measure(dc,font,label.c_str()).cy)+scale(10));
    }
    auto old=SelectObject(dc,font);
    constexpr UINT textFlags=DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT|DT_EDITCONTROL;
    DrawTextW(dc,notice.text?notice.text:L"",-1,&measured,textFlags);
    // Give unusually long messages more room before resorting to a
    // scrollable text control; ordinary notices stay plain static text.
    if(measured.bottom>scale(220)) {
        const int available=(std::max)(textWidth,int(monitor.rcWork.right-monitor.rcWork.left)-margin*4-iconWidth);
        textWidth=(std::min)(scale(620),available);
        measured={0,0,textWidth,0};
        DrawTextW(dc,notice.text?notice.text:L"",-1,&measured,textFlags);
    }
    SelectObject(dc,old); ReleaseDC(window,dc);
    const int maxTextHeight=(std::max)(scale(96),int(monitor.rcWork.bottom-monitor.rcWork.top)-scale(160));
    const bool scroll=measured.bottom>maxTextHeight;
    const int bodyHeight=(std::max)(scale(46),(std::min)(int(measured.bottom)+scale(4),maxTextHeight));
    const int buttonsWidth=static_cast<int>(notice.buttons.size())*(buttonWidth+gap)-gap;
    const int width=(std::max)(textWidth+iconWidth+margin*2,buttonsWidth+margin*2);
    const int height=margin+bodyHeight+margin+buttonHeight+margin;
    const auto add=[&](LPCWSTR cls,LPCWSTR label,DWORD style,int id,int x,int y,int w,int h) {
        auto child=CreateWindowExW(0,cls,label,WS_CHILD|WS_VISIBLE|style,x,y,w,h,window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
        if(child) SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        return child;
    };
    if(icon) {
        HWND badge=add(L"STATIC",L"",SS_ICON,0,margin,margin,scale(32),scale(32));
        if(badge) SendMessageW(badge,STM_SETICON,reinterpret_cast<WPARAM>(icon),0);
    }
    if(!add(scroll?L"EDIT":L"STATIC",notice.text,scroll?WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL:SS_LEFT|SS_NOPREFIX,
            BodyId,margin+iconWidth,margin,width-margin*2-iconWidth,bodyHeight)) return false;
    int x=width-margin-buttonsWidth;
    for(const auto& button:notice.buttons) {
        if(!add(L"BUTTON",wikiUiText(button.label).c_str(),BS_OWNERDRAW|WS_TABSTOP,button.id,
                x,height-margin-buttonHeight,buttonWidth,buttonHeight)) return false;
        x+=buttonWidth+gap;
    }
    SetWindowTextW(window,notice.caption);
    themeOwnedDialogCaption(window,dark);
    RECT bounds{0,0,width,height};
    AdjustWindowRectExForDpi(&bounds,static_cast<DWORD>(GetWindowLongPtrW(window,GWL_STYLE)),FALSE,
                            static_cast<DWORD>(GetWindowLongPtrW(window,GWL_EXSTYLE)),dpi?dpi:96);
    centerOwnedDialog(window,owner,bounds.right-bounds.left,bounds.bottom-bounds.top,false);
    if(!closeResult(notice)) EnableMenuItem(GetSystemMenu(window,FALSE),SC_CLOSE,MF_BYCOMMAND|MF_GRAYED);
    const auto index=(std::min)(static_cast<size_t>((notice.flags&MB_DEFMASK)>>8),notice.buttons.size()-1);
    const int defaultButton=notice.buttons[index].id;
    SendMessageW(window,DM_SETDEFID,defaultButton,0);
    SetFocus(GetDlgItem(window,defaultButton));
    return true;
}
INT_PTR CALLBACK noticeProc(HWND window,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_INITDIALOG) {
        auto* notice=reinterpret_cast<Notice*>(l);
        SetWindowLongPtrW(window,DWLP_USER,reinterpret_cast<LONG_PTR>(notice));
        if(!buildNotice(window,*notice)) EndDialog(window,-1);
        return FALSE;
    }
    auto* notice=reinterpret_cast<Notice*>(GetWindowLongPtrW(window,DWLP_USER));
    if(!notice) return FALSE;
    if(message==WM_COMMAND) {
        int id=LOWORD(w);
        for(const auto& button:notice->buttons) if(id==button.id) { EndDialog(window,id); return TRUE; }
        if(id==IDCANCEL) {
            if(int result=closeResult(*notice)) EndDialog(window,result);
            return TRUE;
        }
    }
    if(message==WM_CLOSE) {
        if(int result=closeResult(*notice)) EndDialog(window,result);
        return TRUE;
    }
    return paintOwnedModal(window,message,w,l,dark,0);
}
}

int themedMessageBox(HWND owner,LPCWSTR text,LPCWSTR caption,UINT flags) {
    Notice notice{text,caption,flags};
    switch(flags&MB_TYPEMASK) {
    case MB_OK: notice.buttons={{IDOK,IDS_DIALOG_OK}}; break;
    case MB_YESNO: notice.buttons={{IDYES,IDS_DIALOG_YES},{IDNO,IDS_DIALOG_NO}}; break;
    case MB_YESNOCANCEL: notice.buttons={{IDYES,IDS_DIALOG_YES},{IDNO,IDS_DIALOG_NO},{IDCANCEL,IDS_DIALOG_CANCEL}}; break;
    // No call site uses other MB types. Let Windows retain their exact
    // semantics if a new caller introduces one.
    default: return MessageBoxW(owner,text,caption,flags);
    }
    const auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_THEMED_NOTICE),owner,
                                      noticeProc,reinterpret_cast<LPARAM>(&notice));
    return result==-1?MessageBoxW(owner,text,caption,flags):static_cast<int>(result);
}
