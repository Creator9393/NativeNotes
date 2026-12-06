#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "LocalGraphPanel.h"
#include "AppState.h"
#include "Ids.h"
#include "NoteLinks.h"
#include "Scintilla.h"
#include "SplitView.h"
#include "ThemePalette.h"
#include "VaultSearchInternal.h"
#include "VaultIndexPolicy.h"
#include "LargeDocument.h"
#include "../resources/GraphStrings.h"
#include <commctrl.h>
#include <windowsx.h>
#include <uxtheme.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>

namespace {
constexpr size_t noNode=static_cast<size_t>(-1);
struct CachedBuffer {
    HWND editor{};
    std::shared_ptr<const std::vector<std::wstring>> links;
};
HWND canvas{},tooltip{};
bool shown=false,geometryDirty=true,userAdjusted=false,pressed=false,dragging=false;
bool resetButtonHover=false,resetButtonPressed=false;
double zoom=1,panX=0,panY=0,pressPanX=0,pressPanY=0;
POINT pressPoint{};
size_t hovered=noNode,pressedNode=noNode;
std::wstring tooltipText,centerKey;
int shownDepth=0;
LocalGraphCatalog catalog;
LocalGraph graph;
LocalGraphLayout world;
GraphScreenLayout screen;
std::unordered_map<UINT_PTR,CachedBuffer> liveBuffers;
std::unordered_set<UINT_PTR> modifiedBuffers;

UINT_PTR bufferIdentity(HWND edit) { return static_cast<UINT_PTR>(sci(edit,SCI_GETDOCPOINTER)); }
std::wstring pathForGraph(const Document& doc) {
    return doc.path.empty()?graphUntitledKey(bufferIdentity(doc.edit)):graphNoteKey(doc.path);
}
std::vector<GraphLiveNote> liveNotes() {
    std::vector<GraphLiveNote> result;
    std::unordered_set<UINT_PTR> retained;
    std::unordered_set<std::wstring> keys;
    for(size_t i=0;i<documents.size();++i) {
        const auto& doc=documents[i];
        if(static_cast<int>(i)!=active && !doc.path.empty() && !vaultIndexNote(doc.path)) continue;
        if(static_cast<int>(i)!=active && doc.path.empty()) continue;
        auto key=pathForGraph(doc);
        auto id=bufferIdentity(doc.edit);
        if(!id || key.empty() || !keys.insert(key).second) continue;
        retained.insert(id);
        auto found=liveBuffers.find(id);
        if(found==liveBuffers.end() || modifiedBuffers.count(id) || !IsWindow(found->second.editor)) {
            std::shared_ptr<const std::vector<std::wstring>> links;
            const auto length=sci(doc.edit,SCI_GETLENGTH);
            if(length>=0 && !largeDocument(doc.edit) && static_cast<size_t>(length)<=maxFileBytes) {
                std::string bytes(static_cast<size_t>(length)+1,'\0');
                sci(doc.edit,SCI_GETTEXT,bytes.size(),reinterpret_cast<LPARAM>(bytes.data())); bytes.resize(length);
                auto parsed=markdownDocumentLinks(bytes);
                if(found!=liveBuffers.end() && found->second.links && *found->second.links==parsed) links=found->second.links;
                else links=std::make_shared<const std::vector<std::wstring>>(std::move(parsed));
            } else {
                // An oversized live buffer must not fall back to stale
                // indexed outgoing links from its previous smaller version.
                links=std::make_shared<const std::vector<std::wstring>>();
            }
            liveBuffers[id]={doc.edit,std::move(links)};
        } else found->second.editor=doc.edit;
        auto title=doc.path.empty()?(largeDocument(doc.edit)?std::wstring{}:firstLineTitle(doc.edit)):std::filesystem::path(doc.path).stem().wstring();
        if(title.empty()) title=wikiUiText(IDS_GRAPH_UNTITLED);
        result.push_back({std::move(key),doc.path,std::move(title),liveBuffers[id].links});
    }
    for(auto it=liveBuffers.begin();it!=liveBuffers.end();) {
        if(!retained.count(it->first)) it=liveBuffers.erase(it); else ++it;
    }
    modifiedBuffers.clear();
    return result;
}
TTTOOLINFOW tooltipTool() {
    TTTOOLINFOW tool{}; tool.cbSize=TTTOOLINFOW_V2_SIZE; tool.hwnd=canvas; tool.uId=1;
    return tool;
}
void hideTooltip() {
    if(tooltip) {
        auto tool=tooltipTool();
        SendMessageW(tooltip,TTM_TRACKACTIVATE,FALSE,reinterpret_cast<LPARAM>(&tool));
    }
}
void resetHover() {
    hideTooltip();
    hovered=noNode;
    resetButtonHover=false;
}
void showTooltipText(std::wstring value,POINT point) {
    if(!tooltip || value.empty()) { hideTooltip(); return; }
    tooltipText=std::move(value);
    auto tool=tooltipTool(); tool.lpszText=tooltipText.data();
    SendMessageW(tooltip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));
    ClientToScreen(canvas,&point);
    SendMessageW(tooltip,TTM_TRACKPOSITION,0,MAKELPARAM(point.x+12,point.y+18));
    SendMessageW(tooltip,TTM_TRACKACTIVATE,TRUE,reinterpret_cast<LPARAM>(&tool));
}
void showTooltip(size_t index,POINT point) {
    showTooltipText(index<graph.nodes.size()?graphNodeTooltipText(index):std::wstring{},point);
}
void fitGraph() {
    RECT area{}; GetClientRect(canvas,&area);
    double radius=std::max(world.radii[1],world.radii[2]);
    zoom=radius>0?std::clamp(std::min((area.right-58)/(radius*2),(area.bottom-64)/(radius*2)),graphMinimumZoom,1.0):1.0;
    panX=panY=0; geometryDirty=true;
}
void invalidateGraph(bool geometry=true) {
    if(geometry) geometryDirty=true;
    if(canvas) InvalidateRect(canvas,nullptr,FALSE);
}
void updateGeometry(HDC dc) {
    if(!geometryDirty) return;
    geometryDirty=false;
    RECT area{}; GetClientRect(canvas,&area);
    screen=layoutLocalGraph(dc,area,graph,world,zoom,panX,panY,uiFont,uiBoldFont);
}
void ensureGeometry() {
    if(!canvas || !geometryDirty) return;
    auto dc=GetDC(canvas);
    if(dc) { updateGeometry(dc); ReleaseDC(canvas,dc); }
}
size_t nodeAt(POINT point) {
    ensureGeometry();
    size_t best=noNode; double distance=1e30;
    for(size_t i=0;i<screen.nodes.size();++i) {
        const auto& s=screen.nodes[i];
        if(!s.visible) continue;
        if(!IsRectEmpty(&s.label) && PtInRect(&s.label,point)) return i;
        const double dx=point.x-s.point.x,dy=point.y-s.point.y;
        auto d=dx*dx+dy*dy;
        if(d<=static_cast<double>(s.radius+3)*(s.radius+3) && d<distance) { distance=d; best=i; }
    }
    return best;
}
void openNode(size_t index) {
    if(index>=graph.nodes.size()) return;
    auto node=graph.nodes[index];
    resetHover();
    if(node.path.empty() && !node.missing) {
        if(active>=0) SetFocus(readMode?preview:documents[active].edit);
        return;
    }
    if(node.missing) {
        std::error_code ec;
        if(std::filesystem::is_regular_file(node.path,ec)) loadFile(node.path.wstring(),true);
        else if(!node.fallbackPath.empty() && std::filesystem::is_regular_file(node.fallbackPath,ec)) loadFile(node.fallbackPath.wstring(),true);
        else openInternalPreviewLink(node.missingTarget,L"",true);
    } else loadFile(node.path.wstring(),true);
}
bool onResetButton(POINT point) {
    auto area=graphResetButtonRect();
    return PtInRect(&area,point)!=FALSE;
}
void paintResetButton(HDC dc) {
    auto rect=graphResetButtonRect();
    if(IsRectEmpty(&rect)) return;
    auto brush=CreateSolidBrush(activePaletteTone(resetButtonPressed?Tone::Selection:resetButtonHover?Tone::Hover:Tone::Surface));
    FillRect(dc,&rect,brush); DeleteObject(brush);
    auto border=CreateSolidBrush(activePaletteTone(Tone::Divider));
    FrameRect(dc,&rect,border); DeleteObject(border);
    const int dpi=GetDpiForWindow(canvas)>0?GetDpiForWindow(canvas):96;
    auto pen=CreatePen(PS_SOLID,std::max(1,MulDiv(2,dpi,96)),activePaletteTone(Tone::Text));
    auto old=SelectObject(dc,pen);
    auto oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
    auto center=POINT{(rect.left+rect.right)/2,(rect.top+rect.bottom)/2};
    int r=std::max(3,MulDiv(7,dpi,96)),corner=std::max(2,MulDiv(4,dpi,96));
    for(int x:{-1,1}) for(int y:{-1,1}) {
        MoveToEx(dc,center.x+x*(r-corner),center.y+y*r,nullptr);
        LineTo(dc,center.x+x*r,center.y+y*r);
        LineTo(dc,center.x+x*r,center.y+y*(r-corner));
    }
    int dot=std::max(1,MulDiv(2,dpi,96));
    Ellipse(dc,center.x-dot,center.y-dot,center.x+dot+1,center.y+dot+1);
    SelectObject(dc,oldBrush); SelectObject(dc,old); DeleteObject(pen);
}
void paintGraph(HDC dc) {
    RECT area{}; GetClientRect(canvas,&area);
    auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,activePaletteTone(Tone::Sidebar)); FillRect(dc,&area,brush);
    updateGeometry(dc);
    if(!graph.nodes.empty()) drawLocalGraph(dc,area,graph,world,screen,zoom,hovered,uiFont,uiBoldFont);
    if(graph.nodes.size()<=1 || graph.truncated) {
        if(!graph.nodes.empty()) area.top=std::max(0L,area.bottom-34);
        auto font=SelectObject(dc,uiFont?uiFont:GetStockObject(DEFAULT_GUI_FONT));
        auto mode=SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,activePaletteTone(Tone::Muted));
        auto text=wikiUiText(graph.truncated?IDS_GRAPH_LIMIT:graph.nodes.empty()?IDS_GRAPH_NO_DOCUMENT:IDS_GRAPH_NO_LINKS);
        if(graph.truncated) {
            SetDCBrushColor(dc,activePaletteTone(Tone::Sidebar));
            FillRect(dc,&area,brush);
        }
        DrawTextW(dc,text.c_str(),-1,&area,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        SetBkMode(dc,mode); SelectObject(dc,font);
    }
    paintResetButton(dc);
}
void cancelPan() {
    pressed=dragging=resetButtonPressed=false; pressedNode=noNode;
    if(GetCapture()==canvas) ReleaseCapture();
}
LRESULT CALLBACK graphProc(HWND h,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_ERASEBKGND) return 1;
    if(message==WM_SIZE) {
        if(!userAdjusted) fitGraph();
        resetHover(); invalidateGraph(); return 0;
    }
    if(message==WM_PAINT) {
        PAINTSTRUCT ps{}; auto dc=BeginPaint(h,&ps);
        RECT r{}; GetClientRect(h,&r);
        HDC memory=CreateCompatibleDC(dc);
        auto bitmap=memory && r.right>0 && r.bottom>0?CreateCompatibleBitmap(dc,r.right,r.bottom):nullptr;
        if(bitmap) {
            auto old=SelectObject(memory,bitmap); paintGraph(memory);
            BitBlt(dc,ps.rcPaint.left,ps.rcPaint.top,ps.rcPaint.right-ps.rcPaint.left,ps.rcPaint.bottom-ps.rcPaint.top,
                   memory,ps.rcPaint.left,ps.rcPaint.top,SRCCOPY);
            SelectObject(memory,old); DeleteObject(bitmap);
        } else paintGraph(dc);
        if(memory) DeleteDC(memory);
        EndPaint(h,&ps); return 0;
    }
    if(message==WM_PRINTCLIENT) { paintGraph(reinterpret_cast<HDC>(w)); return 0; }
    if(message==WM_LBUTTONDOWN) {
        SetFocus(h); cancelPan(); resetHover();
        pressPoint={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(onResetButton(pressPoint)) {
            resetButtonPressed=resetButtonHover=true;
            SetCapture(h); invalidateGraph(false); return 0;
        }
        pressedNode=nodeAt(pressPoint);
        pressPanX=panX; pressPanY=panY;
        SetCapture(h); pressed=GetCapture()==h; invalidateGraph(false); return 0;
    }
    if(message==WM_MOUSEMOVE) {
        POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(resetButtonPressed && GetCapture()==h) {
            resetButtonHover=onResetButton(point); invalidateGraph(false);
        } else if(pressed && GetCapture()==h) {
            LONG dx=point.x-pressPoint.x,dy=point.y-pressPoint.y;
            if(dragging || std::abs(dx)>=GetSystemMetrics(SM_CXDRAG) || std::abs(dy)>=GetSystemMetrics(SM_CYDRAG)) {
                dragging=userAdjusted=true; panX=pressPanX+dx; panY=pressPanY+dy;
                SetCursor(LoadCursorW(nullptr,IDC_SIZEALL)); invalidateGraph();
            }
        } else {
            if(onResetButton(point)) {
                if(!resetButtonHover) {
                    resetHover(); resetButtonHover=true;
                    showTooltipText(wikiUiText(IDS_GRAPH_RESET_VIEW),point); invalidateGraph(false);
                }
            } else {
                const bool wasButton=resetButtonHover;
                if(wasButton) resetHover();
                auto next=nodeAt(point);
                if(next!=hovered || wasButton) { hovered=next; showTooltip(next,point); invalidateGraph(false); }
            }
            TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,h,0}; TrackMouseEvent(&leave);
        }
        return 0;
    }
    if(message==WM_LBUTTONUP) {
        if(resetButtonPressed) {
            const bool click=onResetButton({GET_X_LPARAM(l),GET_Y_LPARAM(l)});
            cancelPan(); resetHover();
            if(click) resetLocalGraphView(); else invalidateGraph(false);
            return 0;
        }
        const auto clicked=pressed && !dragging && nodeAt({GET_X_LPARAM(l),GET_Y_LPARAM(l)})==pressedNode?pressedNode:noNode;
        cancelPan();
        if(clicked!=noNode) openNode(clicked);
        return 0;
    }
    if(message==WM_LBUTTONDBLCLK) {
        POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(onResetButton(point) || nodeAt(point)==noNode) resetLocalGraphView();
        return 0;
    }
    if(message==WM_CANCELMODE) { cancelPan(); resetHover(); invalidateGraph(false); return 0; }
    if(message==WM_CAPTURECHANGED) { pressed=dragging=resetButtonPressed=false; pressedNode=noNode; invalidateGraph(false); return 0; }
    if(message==WM_MOUSELEAVE) { resetHover(); invalidateGraph(false); return 0; }
    if(message==WM_MOUSEWHEEL) {
        RECT area{}; GetClientRect(h,&area);
        POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ScreenToClient(h,&point);
        double next=std::clamp(zoom*std::pow(1.22,GET_WHEEL_DELTA_WPARAM(w)/120.0),graphMinimumZoom,5.0);
        if(next==zoom) return 0;
        const double x=point.x-area.right/2.0,y=point.y-area.bottom/2.0;
        panX=x-(x-panX)*next/zoom; panY=y-(y-panY)*next/zoom; zoom=next;
        userAdjusted=true; resetHover(); invalidateGraph(); return 0;
    }
    if(message==WM_SETCURSOR && LOWORD(l)==HTCLIENT) {
        POINT point{}; GetCursorPos(&point); ScreenToClient(h,&point);
        SetCursor(LoadCursorW(nullptr,dragging?IDC_SIZEALL:onResetButton(point) || nodeAt(point)!=noNode?IDC_HAND:IDC_ARROW)); return TRUE;
    }
    if(message==WM_KILLFOCUS) { resetHover(); cancelPan(); invalidateGraph(false); }
    if(message==WM_NCDESTROY) {
        if(tooltip && IsWindow(tooltip)) DestroyWindow(tooltip);
        tooltip=canvas=nullptr; shown=false; catalog.clear(); graph={}; world={};
        liveBuffers.clear(); modifiedBuffers.clear(); screen={}; centerKey.clear(); shownDepth=0;
        pressed=dragging=userAdjusted=resetButtonHover=resetButtonPressed=false;
    }
    return DefWindowProcW(h,message,w,l);
}
}

HWND createLocalGraph(HWND owner) {
    if(IsWindow(canvas)) return canvas;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.style=CS_DBLCLKS; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesLocalGraph"; wc.lpfnWndProc=graphProc; wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    canvas=CreateWindowExW(0,wc.lpszClassName,L"",WS_CHILD|WS_CLIPSIBLINGS|WS_TABSTOP,
                           0,0,1,1,owner,reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_LOCAL_GRAPH)),instance,nullptr);
    if(!canvas) return nullptr;
    tooltip=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
                            CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,canvas,nullptr,instance,nullptr);
    if(tooltip) {
        auto tool=tooltipTool(); tool.uFlags=TTF_TRACK|TTF_ABSOLUTE; tool.lpszText=const_cast<wchar_t*>(L"");
        SendMessageW(tooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
        SendMessageW(tooltip,TTM_SETMAXTIPWIDTH,0,400);
        SetWindowTheme(tooltip,L"",nullptr);
        if(uiFont) SendMessageW(tooltip,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
    }
    themeLocalGraph(); return canvas;
}
HWND localGraphWindow() { return canvas; }
void showLocalGraph(bool visible) {
    if(!canvas || shown==visible) return;
    shown=visible;
    ShowWindow(canvas,visible?SW_SHOW:SW_HIDE);
    if(visible) refreshLocalGraph(true);
    else {
        cancelPan(); resetHover();
        if(mainWindow) KillTimer(mainWindow,localGraphRefreshTimer);
        // Do not retain a second full index/adjacency structure when hidden.
        catalog.clear(); graph={}; world={}; screen={}; liveBuffers.clear(); modifiedBuffers.clear();
        centerKey.clear(); shownDepth=0; userAdjusted=false; geometryDirty=true;
    }
}
void refreshLocalGraph(bool force) {
    if(!shown || !canvas || paneContextTemporary()) return;
    KillTimer(mainWindow,localGraphRefreshTimer);
    auto center=active>=0 && active<static_cast<int>(documents.size())?pathForGraph(documents[active]):std::wstring{};
    const int depth=std::clamp(localGraphDepth,1,2);
    const auto before=centerKey;
    const bool changed=catalog.update(currentVaultIndex(),rootFolder,liveNotes());
    if(!force && !changed && center==centerKey && depth==shownDepth) return;
    resetHover(); cancelPan();
    const bool reset=center!=before || shownDepth!=depth;
    centerKey=std::move(center); shownDepth=depth; graph=catalog.neighborhood(centerKey,depth);
    // An open note may be outside the vault or the first index may still be
    // loading. Check only explicit local-file candidates for displayed
    // unresolved nodes; never enumerate directories or read their contents.
    for(auto& node:graph.nodes) if(node.missing) {
        for(const auto& candidate:{node.path,node.fallbackPath}) {
            if(!candidate.is_absolute() || candidate.root_name().wstring().size()!=2) continue;
            std::error_code ec;
            if(std::filesystem::is_regular_file(candidate,ec)) { node.path=candidate; node.missing=false; break; }
        }
    }
    world=radialGraphLayout(graph);
    if(reset || !userAdjusted) { userAdjusted=false; fitGraph(); }
    invalidateGraph();
}
void scheduleLocalGraphRefresh(HWND edit) {
    if(!shown || !canvas || !mainWindow) return;
    if(edit) modifiedBuffers.insert(bufferIdentity(edit));
    SetTimer(mainWindow,localGraphRefreshTimer,180,nullptr);
}
void themeLocalGraph() {
    if(tooltip) {
        SendMessageW(tooltip,TTM_SETTIPBKCOLOR,activePaletteTone(Tone::Surface),0);
        SendMessageW(tooltip,TTM_SETTIPTEXTCOLOR,activePaletteTone(Tone::Text),0);
    }
    if(canvas) {
        geometryDirty=true;
        RedrawWindow(canvas,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ERASE);
    }
}
const LocalGraph& displayedLocalGraph() { return graph; }
const GraphScreenLayout& displayedGraphGeometry() { ensureGeometry(); return screen; }
RECT graphResetButtonRect() {
    RECT area{};
    if(!canvas || !GetClientRect(canvas,&area)) return {};
    int dpi=GetDpiForWindow(canvas); if(dpi<=0) dpi=96;
    LONG size=MulDiv(28,dpi,96),inset=MulDiv(7,dpi,96);
    if(area.right<size+2*inset || area.bottom<size+2*inset) return {};
    return {area.right-size-inset,inset,area.right-inset,inset+size};
}
double graphViewZoom() { return zoom; }
void resetLocalGraphView() {
    if(!canvas) return;
    cancelPan(); resetHover(); userAdjusted=false;
    fitGraph(); invalidateGraph();
}
POINT graphNodeClientPoint(size_t index) {
    ensureGeometry(); return index<screen.nodes.size()?screen.nodes[index].point:POINT{};
}
RECT graphNodeLabelRect(size_t index) {
    ensureGeometry(); return index<screen.nodes.size()?screen.nodes[index].label:RECT{};
}
std::wstring graphNodeTooltipText(size_t index) {
    if(index>=graph.nodes.size()) return {};
    const auto& node=graph.nodes[index];
    wchar_t counts[256]{};
    swprintf_s(counts,wikiUiText(IDS_GRAPH_LINK_COUNTS).c_str(),node.outgoing,node.incoming);
    auto text=node.title+L"\n"+counts;
    if(node.missing) text+=L"\n"+wikiUiText(IDS_GRAPH_MISSING);
    return text;
}
