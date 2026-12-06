#include "PreviewTableResize.h"
#include "ThemePalette.h"
#include "PreviewTheme.h"
#include "PreviewNative.h"
#include <richole.h>
#include <tom.h>
#include <uxtheme.h>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;
HWND guide{};
HWND bufferedPreview{};

ComPtr<ITextRange> rangeAt(HWND h,LONG position) {
    auto document=previewNativeDocument(h);
    ComPtr<ITextRange> range;
    if(document)
        document->Range(position,position,range.GetAddressOf());
    return range;
}
struct Row {
    TABLEROWPARMS params{};
    std::vector<TABLECELLPARMS> cells;
    LONG originalHeight{};
};
bool readRow(HWND h,LONG position,size_t columns,Row& row) {
    if(columns==0 || columns>255) return false;
    row.cells.resize(columns);
    row.params.cbRow=sizeof(TABLEROWPARMS);
    row.params.cbCell=sizeof(TABLECELLPARMS);
    row.params.cCell=static_cast<BYTE>(columns);
    row.params.cRow=1;
    row.params.cpStartRow=position;
    return SendMessageW(h,EM_GETTABLEPARMS,reinterpret_cast<WPARAM>(&row.params),
        reinterpret_cast<LPARAM>(row.cells.data()))==S_OK && row.params.cCell==columns;
}
bool writeRow(HWND h,Row& row) {
    row.params.fIdentCells=FALSE;
    return SendMessageW(h,EM_SETTABLEPARMS,reinterpret_cast<WPARAM>(&row.params),
        reinterpret_cast<LPARAM>(row.cells.data()))==S_OK;
}
bool firstPosition(ITextRange* range,LONG& position) {
    return SUCCEEDED(range->StartOf(tomRow,tomMove,nullptr)) &&
        SUCCEEDED(range->GetStart(&position));
}
LRESULT CALLBACK guideProc(HWND h,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_NCHITTEST) return HTTRANSPARENT;
    if(message==WM_ERASEBKGND) return 1;
    if(message==WM_PAINT) {
        PAINTSTRUCT ps{}; auto dc=BeginPaint(h,&ps);
        SetDCBrushColor(dc,previewTableGuideInk());
        FillRect(dc,&ps.rcPaint,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        EndPaint(h,&ps); return 0;
    }
    if(message==WM_NCDESTROY && h==guide) guide=nullptr;
    return DefWindowProcW(h,message,w,l);
}
}

bool previewNativeRow(HWND h,LONG character,size_t columns) {
    auto range=rangeAt(h,character);
    LONG position=0;
    Row row;
    return range && firstPosition(range.Get(),position) && readRow(h,position,columns,row);
}

bool resizePreviewTable(HWND h,const PreviewTable& table,size_t boundary,int edge) {
    if(boundary>=table.edges.size() || !table.rowCount) return false;
    const int delta=edge-table.edges[boundary];
    if(!delta) return true;
    auto range=rangeAt(h,table.first.cpMin);
    LONG pos=0;
    if(!range || !firstPosition(range.Get(),pos)) return false;
    if(table.firstRow) {
        LONG moved=0;
        if(FAILED(range->Move(tomRow,-static_cast<LONG>(table.firstRow),&moved)) ||
           moved!=-static_cast<LONG>(table.firstRow) || !firstPosition(range.Get(),pos)) return false;
    }
    std::vector<Row> rows(table.rowCount);
    for(size_t i=0;i<rows.size();++i) {
        if(!readRow(h,pos,table.edges.size(),rows[i])) return false;
        if(i+1<rows.size()) {
            const auto previous=pos;
            LONG moved=0;
            if(FAILED(range->Move(tomRow,1,&moved)) || moved!=1 ||
               !firstPosition(range.Get(),pos) || pos<=previous) return false;
        }
    }
    POINT scroll{};
    SendMessageW(h,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    POINTL top{};
    SendMessageW(h,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&top),rows.front().params.cpStartRow);
    const bool visible=IsWindowVisible(h)!=FALSE;
    const bool readOnly=(GetWindowLongPtrW(h,GWL_STYLE)&ES_READONLY)!=0;
    if(visible) SendMessageW(h,WM_SETREDRAW,FALSE,0);
    if(readOnly) SendMessageW(h,EM_SETREADONLY,FALSE,0);
    size_t changed=0;
    auto adjust=[&](Row& row,int amount) {
        row.cells[boundary].dxWidth+=amount;
        if(boundary+1<row.cells.size()) row.cells[boundary+1].dxWidth-=amount;
    };
    for(auto& row:rows) {
        row.originalHeight=row.params.dyHeight;
        row.params.dyHeight=0; // Markdown rows must grow and shrink to fit wrapped cell text.
        adjust(row,delta);
        if(!writeRow(h,row)) break;
        ++changed;
    }
    if(changed!=rows.size())
        for(size_t i=0;i<changed;++i) {
            rows[i].params.dyHeight=rows[i].originalHeight;
            adjust(rows[i],-delta); writeRow(h,rows[i]);
        }
    if(readOnly) SendMessageW(h,EM_SETREADONLY,TRUE,0);
    SendMessageW(h,EM_EMPTYUNDOBUFFER,0,0);
    SendMessageW(h,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    if(visible) {
        SendMessageW(h,WM_SETREDRAW,TRUE,0);
        RECT dirty{}; GetClientRect(h,&dirty);
        // Rows beneath this table may move if the changed column wraps differently.
        dirty.top=max(0,top.y-2);
        bufferedPreview=h;
        RedrawWindow(h,&dirty,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_UPDATENOW);
        bufferedPreview=nullptr;
    }
    HideCaret(h);
    return changed==rows.size();
}

void movePreviewTableGuide(HWND h,int x) {
    RECT area{}; GetClientRect(h,&area);
    if(area.right<1 || area.bottom<1) return;
    x=max(0,min(x,area.right-1));
    POINT origin{x,0}; ClientToScreen(h,&origin);
    if(!guide) {
        const auto instance=GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.hInstance=instance; wc.lpfnWndProc=guideProc; wc.lpszClassName=L"NativeNotesTableGuide";
        if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
        // A separate layered popup is composited over the reader. It never paints into RichEdit's surface.
        guide=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
            wc.lpszClassName,nullptr,WS_POPUP,origin.x,origin.y,1,area.bottom,GetAncestor(h,GA_ROOT),
            nullptr,instance,nullptr);
        if(!guide) return;
        if(!SetLayeredWindowAttributes(guide,0,255,LWA_ALPHA)) { clearPreviewTableGuide(); return; }
    }
    SetWindowPos(guide,HWND_TOP,origin.x,origin.y,1,area.bottom,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    UpdateWindow(guide);
}

void clearPreviewTableGuide() {
    if(guide) DestroyWindow(guide);
}

bool paintBufferedTableUpdate(HWND h) {
    if(h!=bufferedPreview || !GetUpdateRect(h,nullptr,FALSE)) return false;
    PAINTSTRUCT ps{}; auto dc=BeginPaint(h,&ps);
    RECT client{}; GetClientRect(h,&client);
    HDC buffer=nullptr;
    BufferedPaintInit();
    // RichEdit must lay out into the full viewport, not into a buffer bounded by the dirty rect.
    // BeginPaint still clips the final blit to the affected area.
    BP_PAINTPARAMS params{sizeof(params),BPPF_NOCLIP};
    auto paint=BeginBufferedPaint(dc,&client,BPBF_COMPATIBLEBITMAP,&params,&buffer);
    if(!paint) buffer=dc;
    SendMessageW(h,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(buffer),PRF_CLIENT|PRF_ERASEBKGND);
    if(paint) EndBufferedPaint(paint,TRUE);
    BufferedPaintUnInit();
    EndPaint(h,&ps);
    return true;
}
