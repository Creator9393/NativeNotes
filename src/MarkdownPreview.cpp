#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "DialogAppearance.h"
#include "ThemePalette.h"
#include "AppState.h"
#include "PreviewTagBadges.h"
#include "PreviewTableResize.h"
#include "PreviewCheckbox.h"
#include "PreviewImages.h"
#include "PreviewImageCache.h"
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"
#include "PreviewNative.h"
#include "ImageAttachments.h"
#include "Ids.h"
#include "Documents.h"
#include "FindReplace.h"
#include "MarkdownPreview.h"
#include "NoteLinks.h"
#include "ContextMenus.h"
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdlib>

#include "MarkdownPreviewInternal.h"
#include "SplitView.h"
#include "OutlinePanel.h"

size_t hoveredWiki=std::wstring::npos;
static constexpr wchar_t codeCopyPress[]=L"NativeNotesCodeCopyPress";

static void paintPreviewOverlays(HWND reader,HDC dc) {
    paintPreviewCodeBackdrops(reader,dc);
    paintPreviewTagBadges(reader,dc);
    paintPreviewImages(reader,dc);
    paintPreviewCodeControls(reader,dc);
}

void updatePreviewKeepingPosition() {
    if(!preview || active<0) return;
    POINT scroll{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    CHARRANGE selection{}; SendMessageW(preview,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    POINTL topPoint{20,0};
    auto topCharacter=static_cast<LONG>(SendMessageW(preview,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&topPoint)));
    POINTL oldAnchor{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&oldAnchor),topCharacter);
    SendMessageW(preview,WM_SETREDRAW,FALSE,0);
    updatePreview();
    auto length=GetWindowTextLengthW(preview);
    selection.cpMin=min(selection.cpMin,length); selection.cpMax=min(selection.cpMax,length);
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selection));
    POINT origin{}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&origin));
    POINTL anchor{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&anchor),min(topCharacter,length));
    POINT target{scroll.x,max(0,anchor.y-oldAnchor.y)};
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&target));
    SendMessageW(preview,WM_SETREDRAW,TRUE,0);
    RedrawWindow(preview,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    HideCaret(preview);
}
void zoomPreviewKeepingPosition() {
    if(!preview || active<0) return;
    if(!readerImages(preview).empty() || !readerCodeBlocks(preview).empty()) {
        // Recompute picture goals against the current pane width instead of
        // letting native zoom enlarge images past that width.
        updatePreviewKeepingPosition(); return;
    }
    POINT scroll{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    POINTL topPoint{20,0};
    auto topCharacter=static_cast<LONG>(SendMessageW(preview,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&topPoint)));
    POINTL oldAnchor{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&oldAnchor),topCharacter);
    SendMessageW(preview,WM_SETREDRAW,FALSE,0);
    SendMessageW(preview,EM_SETZOOM,editorFontSize,previewBaseFontSize);
    POINT origin{}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&origin));
    POINTL anchor{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&anchor),topCharacter);
    POINT target{scroll.x,max(0,anchor.y-oldAnchor.y)};
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&target));
    SendMessageW(preview,WM_SETREDRAW,TRUE,0);
    RedrawWindow(preview,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    HideCaret(preview);
}
static int tableLeftAt(HWND h,const PreviewTable& table,int dpi) {
    POINTL first{};
    SendMessageW(h,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&first),table.first.cpMin);
    const int inset=max(1,MulDiv(6,dpi,96));
    return first.x-inset-(table.firstColumn>0?MulDiv(table.edges[table.firstColumn-1],dpi,1440):0);
}
bool previewTableHit(HWND h,int x,int y,size_t& tableIndex,size_t& boundary) {
    if(!readMode || active<0) return false;
    for(size_t t=0;t<previewTables.size();++t) {
        const auto& table=previewTables[t];
        if(table.edges.size()<2) continue;
        POINTL first{};
        SendMessageW(h,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&first),table.first.cpMin);
        LONG lastY=first.y;
        for(auto position:table.lastRowPositions) {
            POINTL last{};
            SendMessageW(h,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&last),position);
            lastY=max(lastY,last.y);
        }
        const int dpi=previewEffectiveDpi(h,table.dpi);
        const int tolerance=max(4,MulDiv(6,dpi,96));
        if(y<first.y-tolerance || y>lastY+MulDiv(24,dpi,96)) continue;
        int left=tableLeftAt(h,table,dpi);
        for(size_t i=0;i<table.edges.size();++i) {
            int edge=left+MulDiv(table.edges[i],dpi,1440);
            if(abs(x-edge)<=tolerance) { tableIndex=t; boundary=i; return true; }
        }
    }
    return false;
}
static void paintFocusedPreviewScrollbar(HWND h) {
    if(!dark || !focusMode || !IsWindowVisible(h) || !(GetWindowLongPtrW(h,GWL_STYLE)&WS_VSCROLL)) return;
    RECT window{},client{}; GetWindowRect(h,&window); GetClientRect(h,&client);
    int width=window.right-window.left-client.right;
    if(width<6 || width>64 || client.bottom<1) return;
    SCROLLINFO scroll{}; scroll.cbSize=sizeof(scroll); scroll.fMask=SIF_ALL;
    if(!GetScrollInfo(h,SB_VERT,&scroll)) return;
    HDC dc=GetWindowDC(h);
    if(!dc) return;
    RECT track{client.right,0,client.right+width,window.bottom-window.top};
    HBRUSH background=CreateSolidBrush(previewFocusScrollbarBackground());
    FillRect(dc,&track,background); DeleteObject(background);
    int range=scroll.nMax-scroll.nMin+1;
    if(range>0 && scroll.nPage>0 && scroll.nPage<static_cast<UINT>(range)) {
        int height=track.bottom-track.top;
        int thumbHeight=max(24,static_cast<int>(static_cast<long long>(height)*scroll.nPage/range));
        thumbHeight=min(height,thumbHeight);
        int available=max(0,height-thumbHeight);
        int last=max(1,range-static_cast<int>(scroll.nPage));
        int offset=static_cast<int>(static_cast<long long>(available)*(scroll.nPos-scroll.nMin)/last);
        RECT thumb{track.left+3,track.top+offset,track.right-3,track.top+offset+thumbHeight};
        HBRUSH grip=CreateSolidBrush(previewFocusScrollbarInk());
        FillRect(dc,&thumb,grip); DeleteObject(grip);
    }
    ReleaseDC(h,dc);
}
static void setWikiHover(HWND h,size_t next) {
    if(hoveredWiki==next) return;
    CHARRANGE selection{};
    POINT scroll{};
    SendMessageW(h,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    SendMessageW(h,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    auto readOnly=GetWindowLongPtrW(h,GWL_STYLE)&ES_READONLY;
    bool visible=IsWindowVisible(h)!=FALSE;
    if(visible) SendMessageW(h,WM_SETREDRAW,FALSE,0);
    if(readOnly) SendMessageW(h,EM_SETREADONLY,FALSE,0);
    auto underline=[&](size_t index,bool enable) {
        if(index>=previewActions.size()) return;
        auto range=previewActions[index].range;
        SendMessageW(h,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
        CHARFORMAT2W format{};
        format.cbSize=sizeof(format);
        format.dwMask=CFM_UNDERLINE;
        format.dwEffects=enable?CFE_UNDERLINE:0;
        SendMessageW(h,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
    };
    underline(hoveredWiki,false);
    underline(next,true);
    hoveredWiki=next;
    SendMessageW(h,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selection));
    if(readOnly) SendMessageW(h,EM_SETREADONLY,TRUE,0);
    if(visible) SendMessageW(h,WM_SETREDRAW,TRUE,0);
    SendMessageW(h,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    InvalidateRect(h,nullptr,FALSE);
    HideCaret(h);
}
static size_t wikiAtPoint(HWND h,POINTL point) {
    auto position=SendMessageW(h,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&point));
    for(size_t i=0;i<previewActions.size();++i) {
        const auto& action=previewActions[i];
        if(!action.wiki || position<action.range.cpMin || position>action.range.cpMax) continue;
        POINTL left{},right{};
        SendMessageW(h,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&left),action.range.cpMin);
        SendMessageW(h,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&right),action.range.cpMax);
        if(point.y<left.y || (position==action.range.cpMin && point.x<left.x) ||
           (left.y==right.y && point.x>=right.x) || (position==action.range.cpMax && point.x>=right.x)) continue;
        return i;
    }
    return std::wstring::npos;
}
void cancelPreviewTableDrag(HWND h) {
    if(!tableDrag.active) return;
    tableDrag.active=false;
    clearPreviewTableGuide();
    if(h && GetCapture()==h) ReleaseCapture();
}
LRESULT CALLBACK previewProc(HWND h,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(message==WM_SETFOCUS || message==WM_LBUTTONDOWN || message==WM_LBUTTONUP ||
       message==WM_RBUTTONDOWN || message==WM_CONTEXTMENU || message==WM_KEYDOWN ||
       (message==WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(w)&MK_CONTROL))) activatePaneForWindow(h);
    if(splitViewEnabled() && h!=preview && paneOfReader(h)>=0) {
        ScopedPaneView scope(paneOfReader(h));
        return previewProc(h,message,w,l,0,0);
    }
    if(message==previewImagesReadyMessage) { InvalidateRect(h,nullptr,FALSE); return 0; }
    if(message==WM_TIMER && w==previewCodeCopyTimer) { previewCodeTimer(h); return 0; }
    if(message==WM_NCDESTROY) { clearPreviewImages(h); clearPreviewCodeBlocks(h); clearPreviewInlineCodes(h); }
    if(message==WM_MOUSELEAVE || message==WM_CANCELMODE || message==WM_CAPTURECHANGED ||
       message==WM_SHOWWINDOW || message==WM_NCDESTROY) RemovePropW(h,codeCopyPress);
    if(message==WM_SHOWWINDOW && !w) hidePreviewImages(h);
    if(message==WM_PAINT && (paintBufferedTableUpdate(h) || paintBufferedPreviewImages(h,hasPreviewCodeAppearance(h)))) {
        paintFocusedPreviewScrollbar(h); return 0;
    }
    if(tableDrag.active && (message==WM_CAPTURECHANGED || message==WM_CANCELMODE ||
       message==WM_SHOWWINDOW || message==WM_DESTROY || message==WM_KILLFOCUS || message==WM_SIZE ||
       message==WM_MOUSELEAVE || message==WM_MOUSEWHEEL || message==WM_MOUSEHWHEEL ||
       message==WM_VSCROLL || message==WM_HSCROLL || message==EM_LINESCROLL || message==EM_SETSCROLLPOS ||
       (message==WM_KEYDOWN && w==VK_ESCAPE))) {
        cancelPreviewTableDrag(h);
        if(message==WM_KEYDOWN) return 0;
    }
    if(message==WM_MOUSELEAVE || message==WM_LBUTTONDOWN || message==WM_MOUSEWHEEL || message==WM_VSCROLL || message==EM_LINESCROLL ||
       message==WM_SIZE || message==WM_SHOWWINDOW) setWikiHover(h,std::wstring::npos);
    if(message==WM_MOUSEMOVE && !(w&MK_LBUTTON) && !tableDrag.active) {
        TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,h,0};
        TrackMouseEvent(&leave);
        setWikiHover(h,wikiAtPoint(h,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}));
    }
    if(message==WM_KEYDOWN && w==VK_ESCAPE && (findVisible || focusMode)) {
        if(findVisible) hideFind();
        else SendMessageW(mainWindow,WM_COMMAND,ID_FOCUS_MODE,0);
        return 0;
    }
    if(message==WM_CONTEXTMENU) {
        showPreviewContextMenu(h,POINT{GET_X_LPARAM(l),GET_Y_LPARAM(l)});
        return 0;
    }
    if(message==WM_MOUSEWHEEL) {
        if(GET_KEYSTATE_WPARAM(w)&MK_CONTROL) {
            SendMessageW(mainWindow,WM_COMMAND,GET_WHEEL_DELTA_WPARAM(w)>0?ID_FONT_BIGGER:ID_FONT_SMALLER,0);
            return 0;
        }
        static int wheelRemainder=0;
        UINT lines=3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);
        wheelRemainder+=GET_WHEEL_DELTA_WPARAM(w);
        if(lines==WHEEL_PAGESCROLL) {
            while(abs(wheelRemainder)>=WHEEL_DELTA) {
                SendMessageW(h,WM_VSCROLL,MAKEWPARAM(wheelRemainder>0?SB_PAGEUP:SB_PAGEDOWN,0),0);
                wheelRemainder+=wheelRemainder>0?-WHEEL_DELTA:WHEEL_DELTA;
            }
        } else {
            int amount=static_cast<int>(static_cast<long long>(wheelRemainder)*lines/WHEEL_DELTA);
            if(amount) {
                SendMessageW(h,EM_LINESCROLL,0,-amount);
                wheelRemainder-=static_cast<int>(static_cast<long long>(amount)*WHEEL_DELTA/lines);
            }
        }
        paintFocusedPreviewScrollbar(h);
        return 0;
    }
    if(message==WM_SETCURSOR && LOWORD(l)==HTCLIENT) {
        POINT point{}; GetCursorPos(&point); ScreenToClient(h,&point);
        if(previewCodeCopyHit(h,point)) { SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE; }
        if((GetKeyState(VK_CONTROL)&0x8000) && !previewImageAt(h,point).empty()) {
            SetCursor(LoadCursorW(nullptr,IDC_HAND)); return TRUE;
        }
        size_t table=0,boundary=0;
        if(tableDrag.active || previewTableHit(h,point.x,point.y,table,boundary)) {
            SetCursor(LoadCursorW(nullptr,IDC_SIZEWE)); return TRUE;
        }
    }
    if(message==WM_LBUTTONDOWN) {
        RemovePropW(h,codeCopyPress);
        if(previewCodeCopyHit(h,{GET_X_LPARAM(l),GET_Y_LPARAM(l)})) {
            SetPropW(h,codeCopyPress,reinterpret_cast<HANDLE>(1)); return 0;
        }
        if(((w&MK_CONTROL) || (GetKeyState(VK_CONTROL)&0x8000)) &&
           !previewImageAt(h,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}).empty()) return 0;
        size_t table=0,boundary=0;
        if(previewTableHit(h,GET_X_LPARAM(l),GET_Y_LPARAM(l),table,boundary)) {
            SetFocus(h);
            tableDrag={true,table,boundary,GET_X_LPARAM(l),GET_X_LPARAM(l)};
            SetCapture(h); movePreviewTableGuide(h,tableDrag.currentX);
            SetCursor(LoadCursorW(nullptr,IDC_SIZEWE)); return 0;
        }
    }
    if(message==WM_MOUSEMOVE && tableDrag.active) {
        RECT area{}; GetClientRect(h,&area);
        if(!PtInRect(&area,{GET_X_LPARAM(l),GET_Y_LPARAM(l)})) { cancelPreviewTableDrag(h); return 0; }
        tableDrag.currentX=GET_X_LPARAM(l);
        movePreviewTableGuide(h,tableDrag.currentX); SetCursor(LoadCursorW(nullptr,IDC_SIZEWE)); return 0;
    }
    if(message==WM_LBUTTONUP && tableDrag.active) {
        auto drag=tableDrag; cancelPreviewTableDrag(h);
        if(active>=0 && drag.table<previewTables.size() && drag.boundary<previewTables[drag.table].edges.size()) {
            auto& table=previewTables[drag.table];
            int left=drag.boundary?table.edges[drag.boundary-1]:0;
            int minimum=MulDiv(40,1440,table.dpi);
            int dpi=previewEffectiveDpi(h,table.dpi);
            int changed=table.edges[drag.boundary]+MulDiv(GET_X_LPARAM(l)-drag.startX,1440,dpi);
            if(drag.boundary+1<table.edges.size()) {
                int right=table.edges[drag.boundary+1];
                changed=max(left+minimum,min(right-minimum,changed));
            } else {
                RECT area{}; GetClientRect(h,&area);
                int tableLeft=tableLeftAt(h,table,dpi);
                int available=max(left+minimum,MulDiv(max(1,area.right-20-tableLeft),1440,dpi));
                changed=max(left+minimum,min(available,changed));
            }
            if(changed!=table.edges[drag.boundary] && resizePreviewTable(h,table,drag.boundary,changed)) {
                table.edges[drag.boundary]=changed;
                auto& saved=documents[active].tableEdges;
                if(saved.size()<=table.index) saved.resize(table.index+1);
                saved[table.index]=table.edges;
            }
        }
        return 0;
    }
    if(message==WM_LBUTTONUP && readMode && active>=0) {
        POINTL point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(RemovePropW(h,codeCopyPress) && copyPreviewCodeAt(h,{point.x,point.y})) return 0;
        if(previewCodeCopyHit(h,{point.x,point.y})) return 0;
        if(auto image=previewImageAt(h,{point.x,point.y});!image.empty()) {
            if((w&MK_CONTROL) || (GetKeyState(VK_CONTROL)&0x8000)) openAttachmentImage(mainWindow,image);
            return 0;
        }
        LONG position=static_cast<LONG>(SendMessageW(h,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&point)));
        if(openPreviewTagAt(position)) return 0;
        for(const auto& action:previewActions) {
            if(position<action.range.cpMin || position>=action.range.cpMax) continue;
            if(action.checkbox) {
                togglePreviewCheckbox(h,action);
            } else if(action.internal) {
                openInternalPreviewLink(action.url,action.heading,action.broken,action.block);
            } else if(action.url.rfind(L"https://",0)==0 || action.url.rfind(L"http://",0)==0 || action.url.rfind(L"mailto:",0)==0) {
                auto result=ShellExecuteW(mainWindow,L"open",action.url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
                if(reinterpret_cast<INT_PTR>(result)<=32) themedMessageBox(mainWindow,tr(IDS_DOC_LINK_OPEN_FAILED),tr(IDS_DOC_LINK),MB_ICONWARNING);
            }
            return 0;
        }
    }
    auto result=DefSubclassProc(h,message,w,l);
    if(message==WM_PAINT) {
        HDC dc=GetDC(h);
        paintPreviewOverlays(h,dc);
        if(dc) ReleaseDC(h,dc);
    } else if(message==WM_PRINTCLIENT) {
        paintPreviewOverlays(h,reinterpret_cast<HDC>(w));
    }
    if((!readerImages(h).empty() || hasPreviewCodeAppearance(h)) && (message==WM_VSCROLL || message==WM_HSCROLL || message==EM_LINESCROLL ||
       message==EM_SETSCROLLPOS || message==WM_SIZE || message==EM_SETZOOM))
        InvalidateRect(h,nullptr,FALSE);
    if(message==WM_PAINT || message==WM_NCPAINT || message==WM_VSCROLL || message==WM_NCMOUSEMOVE ||
       message==WM_NCLBUTTONDOWN || message==WM_NCLBUTTONUP || message==WM_SIZE || message==EM_SETSCROLLPOS)
        paintFocusedPreviewScrollbar(h);
    if(message==WM_SETFOCUS || message==WM_LBUTTONDOWN || message==WM_LBUTTONUP || message==WM_KEYDOWN)
        HideCaret(h);
    if(h==preview && !paneContextTemporary() && (message==WM_VSCROLL || message==WM_MOUSEWHEEL ||
       message==EM_SETSCROLLPOS || message==EM_LINESCROLL || message==WM_LBUTTONUP)) updateOutlineHighlight();
    return result;
}
