#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "UiTextLayout.h"
#include "../resources/MenuUiStrings.h"
#include "ThemePalette.h"
#include "StatusBar.h"
#include "AppState.h"
#include "Theme.h"
#include "Documents.h"
#include "TextUtil.h"
#include "Scintilla.h"
#include "FileActions.h"
#include "Encoding.h"
#include "Ids.h"
#include "VaultIndex.h"
#include "MarkdownPreview.h"
#include "SyntaxHighlight.h"
#include "LargeDocument.h"
#include "NoteLinks.h"
#include <windowsx.h>

StatusBarTextLayout measureStatusBarText(HDC dc,HFONT font,int dpi,RECT area,const std::array<std::wstring,6>& fields) {
    StatusBarTextLayout result{};
    auto s=[&](int value){return uiLayout::scale(value,dpi);};
    int right=area.right-max(s(24),GetSystemMetricsForDpi(SM_CXVSCROLL,dpi));
    for(int i=static_cast<int>(fields.size())-1;i>=0;--i) {
        const auto extent=uiLayout::measure(dc,font,fields[i].c_str());
        int left=right-extent.cx;
        if(left<area.left+s(80)) break;
        result.fields[i]={left,area.top,right,area.bottom};
        right=left-s(12);
    }
    result.text={area.left+s(8),area.top,max(area.left+s(8),right-s(12)),area.bottom};
    return result;
}

namespace {
int hoveredStatusField=-1;
bool clickableStatusField(int index) { return index==0 || index==2 || index==3 || index==4 || index==5; }

std::wstring statusTooltipText;
std::array<RECT,6> statusFieldRects(HWND h,HDC dc) {
    RECT area{}; GetClientRect(h,&area);
    return measureStatusBarText(dc,uiFont,uiLayout::dpi(h),area,statusFields).fields;
}
void refreshStatusTooltip() {
    if(!statusBar || !findTips) return;
    statusTooltipText=statusText;
    for(const auto& field:statusFields) {
        if(!field.empty()) { statusTooltipText+=L" | "; statusTooltipText+=field; }
    }
    TTTOOLINFOW tool{}; tool.cbSize=TTTOOLINFOW_V2_SIZE; tool.hwnd=mainWindow;
    tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS; tool.uId=reinterpret_cast<UINT_PTR>(statusBar);
    tool.lpszText=statusTooltipText.data();
    SendMessageW(findTips,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));
}
int statusFieldAt(HWND h,POINT point) {
    HDC dc=GetDC(h);
    if(!dc) return -1;
    HFONT old=reinterpret_cast<HFONT>(SelectObject(dc,uiFont));
    auto boxes=statusFieldRects(h,dc);
    SelectObject(dc,old); ReleaseDC(h,dc);
    for(int i=0;i<static_cast<int>(boxes.size());++i)
        if(clickableStatusField(i) && boxes[i].right>boxes[i].left &&
           point.x>=boxes[i].left-4 && point.x<boxes[i].right+4 && point.y>=boxes[i].top && point.y<boxes[i].bottom) return i;
    return -1;
}

int showStatusPopup(HMENU popup,POINT point) {
    size_t labelStart=menuLabels.size();
    styleMenuItems(popup);
    if(menuBrush) { MENUINFO style{}; style.cbSize=sizeof(style); style.fMask=MIM_BACKGROUND|MIM_APPLYTOSUBMENUS; style.hbrBack=menuBrush; SetMenuInfo(popup,&style); }
    int command=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,mainWindow,nullptr);
    DestroyMenu(popup); menuLabels.resize(labelStart);
    return command;
}

HMENU createLineEndingMenu() {
    HMENU menu=CreatePopupMenu();
    const wchar_t* current=active>=0?documents[active].lineEnding.c_str():L"";
    AppendMenuW(menu,MF_STRING|(wcscmp(current,L"CRLF")==0?MF_CHECKED:0),ID_EDIT_EOL_CRLF,tr(IDS_MUI_EOL_WINDOWS));
    AppendMenuW(menu,MF_STRING|(wcscmp(current,L"LF")==0?MF_CHECKED:0),ID_EDIT_EOL_LF,tr(IDS_MUI_EOL_UNIX));
    AppendMenuW(menu,MF_STRING|(wcscmp(current,L"CR")==0?MF_CHECKED:0),ID_EDIT_EOL_CR,tr(IDS_MUI_EOL_MAC));
    return menu;
}
}

size_t statusCharacterCount(std::string_view text) {
    size_t count=0;
    for(size_t i=0;i<text.size();++i) {
        unsigned char byte=static_cast<unsigned char>(text[i]);
        if(byte=='\r' && i+1<text.size() && text[i+1]=='\n') ++i;
        else if((byte&0xC0)==0x80) continue;
        ++count;
    }
    return count;
}

void initializeStatusTooltip(HWND owner) {
    if(!statusBar || !findTips) return;
    TTTOOLINFOW tool{}; tool.cbSize=TTTOOLINFOW_V2_SIZE;
    tool.hwnd=owner; tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
    tool.uId=reinterpret_cast<UINT_PTR>(statusBar); tool.lpszText=statusTooltipText.data();
    SendMessageW(findTips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
}
void updateStatus() {
    if(!statusBar || active<0 || active>=static_cast<int>(documents.size())) return;
    auto& doc=documents[active];
    HWND edit=doc.edit;
    auto position=sci(edit,SCI_GETCURRENTPOS);
    auto line=sci(edit,SCI_LINEFROMPOSITION,position);
    auto lineStart=sci(edit,SCI_POSITIONFROMLINE,line);
    auto column=sci(edit,SCI_COUNTCHARACTERS,lineStart,position)+1;
    auto byteCount=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
    const bool large=largeDocument(edit);
    size_t characters=byteCount;
    if(!large) {
        std::string contents(byteCount+1,'\0');
        sci(edit,SCI_GETTEXT,byteCount+1,reinterpret_cast<LPARAM>(contents.data()));
        contents.resize(byteCount);
        characters=statusCharacterCount(contents);
    }
    statusText=(readMode?tr(IDS_MUI_STATUS_READ_ONLY):doc.dirty?tr(IDS_MUI_STATUS_DIRTY):L"")+
               (doc.path.empty()?std::wstring(tr(IDS_MUI_NEW_NOTE)):doc.path);
    if(readMode && !previewWarning().empty()) statusText=previewWarning();
    if(auto notice=vaultIndexNotice(); !notice.empty()) statusText=std::move(notice);
    if(large) statusText=wikiUiText(IDS_LARGE_MODE);
    statusFields={uiFormat(IDS_MUI_STATUS_POSITION,{std::to_wstring(line+1),std::to_wstring(column)}),
                  large?groupedNumber(characters)+wikiUiText(IDS_LARGE_BYTES):uiFormat(IDS_MUI_STATUS_CHARACTER_COUNT,{groupedNumber(characters)}),
                  languageLabel(large?SyntaxLanguage::Plain:effectiveLanguage(doc)),
                  encodingDisplayName(doc.bom && doc.encoding==TextEncoding::Utf8?TextEncoding::Utf8Bom:doc.encoding),doc.lineEnding,
                  std::to_wstring(MulDiv(editorFontSize,100,14))+L"%"};
    SendMessageW(statusBar,SB_SETTEXTW,0,reinterpret_cast<LPARAM>(statusText.c_str()));
    updateEncodingMenuChecks();
    updateLanguageMenuChecks();
    InvalidateRect(statusBar,nullptr,FALSE);
}

LRESULT CALLBACK statusPaintProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==SB_SETTEXTW) refreshStatusTooltip();
    if(msg==WM_MOUSEMOVE) {
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0}; TrackMouseEvent(&track);
        int next=active>=0?statusFieldAt(h,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}):-1;
        if(next!=hoveredStatusField) { hoveredStatusField=next; InvalidateRect(h,nullptr,FALSE); }
    }
    if(msg==WM_MOUSELEAVE) { hoveredStatusField=-1; InvalidateRect(h,nullptr,FALSE); return 0; }
    if(msg==WM_SETCURSOR && hoveredStatusField>=0) { SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE; }
    if(msg==WM_LBUTTONUP && active>=0) {
        int field=statusFieldAt(h,{GET_X_LPARAM(l),GET_Y_LPARAM(l)});
        if(field==0) { SendMessageW(mainWindow,WM_COMMAND,ID_GO_TO_LINE,0); return 0; }
        if(field==5) { SendMessageW(mainWindow,WM_COMMAND,ID_FONT_RESET,0); return 0; }
        if(field==2 || field==3 || field==4) {
            POINT point{GET_X_LPARAM(l),0}; ClientToScreen(h,&point);
            int command=showStatusPopup(field==2?createLanguageMenu():field==3?createEncodingMenu():createLineEndingMenu(),point);
            if(command) SendMessageW(mainWindow,WM_COMMAND,command,0);
            return 0;
        }
    }
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT || msg==WM_PRINTCLIENT) {
        PAINTSTRUCT ps{}; HDC dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(w);
        if(!dc) return 0;
        RECT area{}; GetClientRect(h,&area);
        HBRUSH back=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark)); FillRect(dc,&area,back); DeleteObject(back);
        HPEN pen=CreatePen(PS_SOLID,1,themeColor(Tone::Border,dark?RGB(56,56,56):RGB(212,212,212),dark)); HGDIOBJ oldPen=SelectObject(dc,pen);
        MoveToEx(dc,0,0,nullptr); LineTo(dc,area.right,0); SelectObject(dc,oldPen); DeleteObject(pen);
        SetBkMode(dc,TRANSPARENT); SetTextColor(dc,themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark));
        HFONT old=reinterpret_cast<HFONT>(SelectObject(dc,uiFont));
        auto measured=measureStatusBarText(dc,uiFont,uiLayout::dpi(h),area,statusFields);
        auto boxes=measured.fields;
        for(int i=static_cast<int>(statusFields.size())-1;i>=0;--i) {
            RECT field=boxes[i];
            if(field.right<=field.left) continue;
            if(i==hoveredStatusField && clickableStatusField(i)) {
                RECT glow{field.left-4,field.top+2,field.right+4,field.bottom-2};
                HBRUSH hover=CreateSolidBrush(themeColor(Tone::Hover,dark?RGB(48,48,48):RGB(255,255,255),dark));
                FillRect(dc,&glow,hover); DeleteObject(hover);
            }
            DrawTextW(dc,statusFields[i].c_str(),-1,&field,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }
        RECT textBox=measured.text;
        if(textBox.right>textBox.left) DrawTextW(dc,statusText.c_str(),-1,&textBox,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,old);
        if(msg==WM_PAINT) EndPaint(h,&ps); return 0;
    }
    return DefSubclassProc(h,msg,w,l);
}
