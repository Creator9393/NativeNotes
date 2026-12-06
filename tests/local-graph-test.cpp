#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "LocalGraphModel.h"
#include "LocalGraphPanel.h"
#include "BacklinkPanel.h"
#include "VaultIndex.h"
#include "ThemePalette.h"
#include "OutlinePanel.h"
#include "../resources/GraphStrings.h"
#include "../resources/WikiStrings.h"
#include "../resources/SplitStrings.h"
#include <cmath>
#include <cstdio>
#include <functional>

namespace {
namespace fs=std::filesystem;
constexpr size_t none=static_cast<size_t>(-1);
size_t findNode(const LocalGraph& graph,const std::wstring& name,bool missing=false) {
    for(size_t i=0;i<graph.nodes.size();++i)
        if(graph.nodes[i].title==name && graph.nodes[i].missing==missing) return i;
    return none;
}
bool directed(const LocalGraph& graph,size_t from,size_t to) {
    for(const auto& edge:graph.edges)
        if((edge.first==from && edge.second==to && edge.firstToSecond) ||
           (edge.first==to && edge.second==from && edge.secondToFirst)) return true;
    return false;
}
void indexed(VaultIndexSnapshot& snapshot,const fs::path& path,const std::vector<std::wstring>& links) {
    auto file=std::make_shared<IndexedVaultFile>();
    file->path=path; file->searchable=true; file->links=links;
    snapshot.files.emplace(graphNoteKey(path),file);
}
bool modelTest() {
    const std::string source="[[B]] [[C#Heading|alias]] ![[Image]] [[ incomplete [[D]]\r"
        "\x60\x60 inside [[Ignore]] \x60\x60\r\n"
        "\x60\x60\x60md\n[[Fence]]\n\x60\x60\x60\n"
        "    [[Indented]]\n[[#Here]]\n";
    if(markdownDocumentLinks(source)!=std::vector<std::wstring>{L"B",L"C#Heading",L"D",L"#Here"}) return false;
    const fs::path root=L"C:\\local-graph-fixture";
    auto snapshot=std::make_shared<VaultIndexSnapshot>(); snapshot->root=root.wstring();
    auto a=root/L"A.md",b=root/L"B.md",c=root/L"sub"/L"C.md",d=root/L"D.md",e=root/L"E.md";
    indexed(*snapshot,a,{L"B",L"C#Heading",L"B",L"Missing",L"#Here"});
    indexed(*snapshot,b,{L"A",L"D",L"Missing"});
    indexed(*snapshot,c,{});
    indexed(*snapshot,d,{});
    indexed(*snapshot,e,{L"A"});
    indexed(*snapshot,root/L"zzz"/L"C.md",{});
    indexed(*snapshot,root/L"Unrelated.md",{});
    LocalGraphCatalog catalog;
    if(!catalog.update(snapshot,root.wstring(),{})) return false;
    if(catalog.update(snapshot,root.wstring(),{})) return false;
    auto graph=catalog.neighborhood(graphNoteKey(a),1);
    auto nb=findNode(graph,L"B"),nc=findNode(graph,L"C"),ne=findNode(graph,L"E"),nm=findNode(graph,L"Missing",true);
    if(graph.nodes.size()!=5 || graph.nodes[0].path!=a || nb==none || nc==none || ne==none || nm==none ||
       graph.nodes[nc].path!=c || graph.nodes[nm].depth!=1 || graph.nodes[0].incoming!=2 || graph.nodes[0].outgoing!=3 ||
       !directed(graph,0,nb) || !directed(graph,nb,0) || !directed(graph,0,nc) || directed(graph,nc,0) ||
       !directed(graph,ne,0) || !directed(graph,0,nm) || !directed(graph,nb,nm)) return false;
    graph=catalog.neighborhood(graphNoteKey(a),2);
    auto nd=findNode(graph,L"D");
    if(graph.nodes.size()!=6 || nd==none || graph.nodes[nd].depth!=2 ||
       findNode(graph,L"Unrelated")!=none) return false;
    auto layout=radialGraphLayout(graph);
    if(layout.radii[2]<=layout.radii[1]) return false;
    for(size_t i=1;i<graph.nodes.size();++i)
        if(std::abs(std::hypot(layout.points[i].x,layout.points[i].y)-layout.radii[graph.nodes[i].depth])>0.001) return false;
    GraphLiveNote edit{graphNoteKey(a),a,L"A",std::make_shared<const std::vector<std::wstring>>(std::vector<std::wstring>{L"D",L"NewMissing"})};
    if(!catalog.update(snapshot,root.wstring(),{edit})) return false;
    graph=catalog.neighborhood(graphNoteKey(a),1);
    if(findNode(graph,L"C")!=none || findNode(graph,L"Missing",true)!=none ||
       findNode(graph,L"NewMissing",true)==none || !directed(graph,0,findNode(graph,L"D")) ||
       graph.nodes[0].incoming!=2 || graph.nodes[0].outgoing!=2) return false;
    edit.links=std::make_shared<const std::vector<std::wstring>>(std::vector<std::wstring>{L"C"});
    if(!catalog.update(snapshot,root.wstring(),{edit})) return false;
    graph=catalog.neighborhood(graphNoteKey(a),1);
    if(findNode(graph,L"NewMissing",true)!=none || graph.nodes[0].outgoing!=1) return false;
    catalog.update(snapshot,root.wstring(),{});
    graph=catalog.neighborhood(graphNoteKey(a),1);
    if(graph.nodes[0].outgoing!=3) return false;
    auto updated=std::make_shared<VaultIndexSnapshot>(*snapshot);
    indexed(*updated,root/L"Missing.md",{});
    if(!catalog.update(updated,root.wstring(),{})) return false;
    graph=catalog.neighborhood(graphNoteKey(a),1);
    if(findNode(graph,L"Missing")==none || findNode(graph,L"Missing",true)!=none) return false;
    // Dense radial placement reserves at least a label-width chord.
    LocalGraph dense; dense.nodes.resize(401);
    for(size_t i=1;i<dense.nodes.size();++i) dense.nodes[i].depth=1;
    auto radial=radialGraphLayout(dense);
    return std::hypot(radial.points[1].x-radial.points[2].x,radial.points[1].y-radial.points[2].y)>=139.99;
}
bool visible(HWND h) { return h && (GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0; }
bool waitFor(const std::function<bool()>& ready,DWORD timeout=6000) {
    auto end=GetTickCount64()+timeout;
    while(GetTickCount64()<end) {
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        if(ready()) return true;
        Sleep(15);
    }
    return ready();
}
bool labelsSeparate() {
    std::vector<RECT> labels;
    for(size_t i=0;i<displayedLocalGraph().nodes.size();++i) {
        auto label=graphNodeLabelRect(i);
        if(IsRectEmpty(&label)) continue;
        for(auto other:labels) { RECT collision{}; if(IntersectRect(&collision,&label,&other)) return false; }
        labels.push_back(label);
    }
    return !labels.empty();
}
double luminance(COLORREF color) {
    auto linear=[](BYTE c){ auto n=c/255.0; return n<=0.04045?n/12.92:std::pow((n+0.055)/1.055,2.4); };
    return 0.2126*linear(GetRValue(color))+0.7152*linear(GetGValue(color))+0.0722*linear(GetBValue(color));
}
double contrast(COLORREF a,COLORREF b) {
    auto x=luminance(a),y=luminance(b);
    return ((std::max)(x,y)+0.05)/((std::min)(x,y)+0.05);
}
bool drawingGeometryTest() {
    HDC dc=CreateCompatibleDC(nullptr);
    HFONT font=CreateFontW(-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,0,0,L"Segoe UI");
    HFONT bold=CreateFontW(-16,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,0,0,L"Segoe UI");
    if(!dc || !font || !bold) { if(dc) DeleteDC(dc); if(font) DeleteObject(font); if(bold) DeleteObject(bold); return false; }
    auto previous=SelectObject(dc,bold);
    const std::wstring title=L"레시피 - 김치볶음밥 조리 순서 테스트 요리 노트";
    SIZE extent{}; GetTextExtentPoint32W(dc,title.c_str(),static_cast<int>(title.size()),&extent);
    auto stripSpaces=[](std::wstring value) { value.erase(std::remove(value.begin(),value.end(),L' '),value.end()); return value; };
    LocalGraph graph; graph.nodes.resize(2);
    graph.nodes[0].title=graph.nodes[1].title=title; graph.nodes[1].depth=1;
    LocalGraphLayout world; world.points={{0,0},{0,-130}}; world.radii[1]=130;
    const RECT wide{0,0,(std::max)(500L,extent.cx+70),460};
    auto layout=layoutLocalGraph(dc,wide,graph,world,1,0,0,font,bold);
    bool good=extent.cx>150 && layout.nodes[0].labelLines==std::vector<std::wstring>{title} &&
              layout.nodes[1].labelLines==std::vector<std::wstring>{title};
    const RECT narrow{0,0,extent.cx*2/3+10,460};
    layout=layoutLocalGraph(dc,narrow,graph,world,1,0,0,font,bold);
    auto center=layout.nodes[0];
    good=good && center.labelLines.size()==2 && center.label.left>=0 && center.label.right<=narrow.right &&
         stripSpaces(center.labelLines[0]+center.labelLines[1])==stripSpaces(title) &&
         layout.nodes[1].labelLines.size()==1 && layout.nodes[1].labelLines.front().back()==L'…';
    for(const auto& line:center.labelLines) {
        SIZE measured{}; GetTextExtentPoint32W(dc,line.c_str(),static_cast<int>(line.size()),&measured);
        good=good && measured.cx<=center.label.right-center.label.left-8;
    }
    // Same character count, very different glyph widths: only the wide
    // glyph title should need wrapping in the same available rectangle.
    graph.nodes.resize(1); world.points.resize(1);
    graph.nodes[0].title=std::wstring(26,L'W');
    layout=layoutLocalGraph(dc,{0,0,220,460},graph,world,1,0,0,font,bold);
    good=good && layout.nodes[0].labelLines.size()==2;
    graph.nodes[0].title=std::wstring(26,L'i');
    layout=layoutLocalGraph(dc,{0,0,220,460},graph,world,1,0,0,font,bold);
    good=good && layout.nodes[0].labelLines==std::vector<std::wstring>{graph.nodes[0].title};
    // An edge between opposite outer nodes must bend around the center.
    graph.nodes.resize(3); world.points={{0,0},{-100,0},{100,0}};
    graph.nodes[1].title=L"left"; graph.nodes[1].depth=1; graph.nodes[1].incoming=1;
    graph.nodes[2].title=L"right"; graph.nodes[2].depth=1; graph.nodes[2].incoming=12;
    graph.edges={{0,1,true,true},{0,2,true,false},{1,2,true,false}};
    layout=layoutLocalGraph(dc,{0,0,420,420},graph,world,1,0,0,font,bold);
    const auto& curve=layout.edges[2];
    good=good && curve.visible && curve.curved && !layout.edges[0].curved &&
        layout.nodes[0].radius>layout.nodes[2].radius && layout.nodes[2].radius>layout.nodes[1].radius;
    for(int i=0;i<=40;++i) {
        auto t=i/40.0,u=1-t;
        auto x=u*u*u*curve.start.x+3*u*u*t*curve.control1.x+3*u*t*t*curve.control2.x+t*t*t*curve.end.x;
        auto y=u*u*u*curve.start.y+3*u*u*t*curve.control1.y+3*u*t*t*curve.control2.y+t*t*t*curve.end.y;
        good=good && std::hypot(x-layout.nodes[0].point.x,y-layout.nodes[0].point.y)>layout.nodes[0].radius+3;
    }
    LocalGraph dense; dense.nodes.resize(401); dense.nodes[0].title=L"Center";
    for(size_t i=1;i<dense.nodes.size();++i) { dense.nodes[i].depth=1; dense.nodes[i].title=L"Outer "+std::to_wstring(i); }
    auto radial=radialGraphLayout(dense);
    auto minimum=layoutLocalGraph(dc,{0,0,420,420},dense,radial,0.001,0,0,font,bold);
    for(size_t i=0;i<minimum.nodes.size();++i) {
        if(i && !minimum.nodes[i].labelLines.empty()) good=false;
        for(size_t j=0;j<i;++j) {
            const auto& a=minimum.nodes[i]; const auto& b=minimum.nodes[j];
            if(std::hypot(a.point.x-b.point.x,a.point.y-b.point.y)<a.radius+b.radius) good=false;
        }
    }
    SelectObject(dc,previous); DeleteObject(font); DeleteObject(bold); DeleteDC(dc);
    return good;
}
bool arrowInk(HDC dc,const GraphArrow& arrow,COLORREF ink) {
    if(!arrow.visible) return false;
    // Inspect both triangular wings, away from the shaft. A visible shaft
    // alone cannot pass, nor can an arrow whose wings were painted over.
    for(int wing:{1,2}) {
        const auto& tip=arrow.points[0]; const auto& side=arrow.points[wing]; const auto& other=arrow.points[3-wing];
        auto x=tip.x*.16+side.x*.65+other.x*.19,y=tip.y*.16+side.y*.65+other.y*.19;
        bool found=false;
        for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
            auto pixel=GetPixel(dc,std::lround(x)+dx,std::lround(y)+dy);
            if(pixel==ink) found=true;
        }
        if(!found) return false;
    }
    return true;
}
bool arrowClear(const GraphScreenLayout& layout,const GraphArrow& arrow,size_t destination) {
    if(!arrow.visible) return false;
    const auto& target=layout.nodes[destination];
    if(std::hypot(arrow.points[0].x-target.point.x,arrow.points[0].y-target.point.y)<=target.radius+2.0) return false;
    double left=arrow.points[0].x,right=left,top=arrow.points[0].y,bottom=top;
    for(auto p:arrow.points) {
        left=(std::min)(left,p.x); right=(std::max)(right,p.x);
        top=(std::min)(top,p.y); bottom=(std::max)(bottom,p.y);
    }
    RECT area{static_cast<LONG>(std::floor(left)),static_cast<LONG>(std::floor(top)),
              static_cast<LONG>(std::ceil(right))+1,static_cast<LONG>(std::ceil(bottom))+1};
    for(auto& node:layout.nodes) {
        RECT overlap{};
        if(IntersectRect(&overlap,&area,&node.label)) return false;
    }
    return true;
}
bool palettePaint(HWND graph) {
    RECT bounds{}; GetClientRect(graph,&bounds);
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=bounds.right;
    info.bmiHeader.biHeight=-bounds.bottom; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* bits=nullptr; auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!dc || !bitmap || !bits) { if(bitmap) DeleteObject(bitmap); if(dc) DeleteDC(dc); return false; }
    auto old=SelectObject(dc,bitmap);
    SendMessageW(graph,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    auto center=graphNodeClientPoint(0);
    auto bg=activePaletteTone(Tone::Sidebar),ink=activePaletteTone(Tone::Text),muted=activePaletteTone(Tone::Muted),accent=activePaletteTone(Tone::Link);
    bool correct=GetPixel(dc,0,0)==bg && GetPixel(dc,center.x,center.y)==activePaletteTone(Tone::Selection) &&
        contrast(ink,bg)>=4.5 && contrast(muted,bg)>=4.5 && contrast(accent,bg)>=3.0;
    auto reset=graphResetButtonRect();
    bool resetInk=false;
    for(LONG y=reset.top+2;y<reset.bottom-2;++y) for(LONG x=reset.left+2;x<reset.right-2;++x)
        if(GetPixel(dc,x,y)==ink) resetInk=true;
    correct=correct && !IsRectEmpty(&reset) && resetInk &&
        GetPixel(dc,reset.left,reset.top)==activePaletteTone(Tone::Divider) &&
        contrast(ink,activePaletteTone(Tone::Surface))>=4.5;
    auto regular=graphNodeClientPoint(findNode(displayedLocalGraph(),L"B"));
    auto missing=graphNodeClientPoint(findNode(displayedLocalGraph(),L"Missing",true));
    correct=correct && GetPixel(dc,regular.x,regular.y)==activePaletteTone(Tone::Surface) &&
        GetPixel(dc,missing.x,missing.y)==bg;
    auto colorAt=[&](COLORREF wanted) {
        auto rgb=(static_cast<uint32_t>(GetRValue(wanted))<<16)|(static_cast<uint32_t>(GetGValue(wanted))<<8)|GetBValue(wanted);
        auto p=static_cast<const uint32_t*>(bits);
        return std::any_of(p,p+static_cast<size_t>(bounds.right)*bounds.bottom,[&](uint32_t v){return (v&0xffffff)==rgb;});
    };
    correct=correct && colorAt(accent) && colorAt(muted);
    const auto& model=displayedLocalGraph();
    const auto& geometry=displayedGraphGeometry();
    const auto b=findNode(model,L"B"),c=findNode(model,L"C");
    size_t bEdge=none,cEdge=none;
    for(size_t i=0;i<model.edges.size();++i) {
        const auto& edge=model.edges[i];
        if(edge.first==0 && edge.second==b) bEdge=i;
        if(edge.first==0 && edge.second==c) cEdge=i;
    }
    // These reciprocal links are from an actual indexed quote and a
    // paragraph following a quote; inspect both ends of both arrows.
    for(auto i:{bEdge,cEdge}) {
        if(i==none) { correct=false; continue; }
        const auto& edge=model.edges[i]; const auto& shape=geometry.edges[i];
        correct=correct && edge.firstToSecond && edge.secondToFirst &&
            arrowClear(geometry,shape.towardFirst,edge.first) && arrowClear(geometry,shape.towardSecond,edge.second) &&
            arrowInk(dc,shape.towardFirst,accent) && arrowInk(dc,shape.towardSecond,accent);
    }
    // A non-axis circle boundary must contain real blended edge pixels.
    bool smoothed=false;
    const auto radius=geometry.nodes[0].radius;
    const auto fill=activePaletteTone(Tone::Selection);
    for(int y=-radius-1;y<=radius+1;++y) for(int x=-radius-1;x<=radius+1;++x) {
        if(!x || !y || std::abs(std::hypot(x,y)-radius)>1.2) continue;
        auto pixel=GetPixel(dc,center.x+x,center.y+y);
        if(pixel!=bg && pixel!=fill && pixel!=accent && pixel!=CLR_INVALID) smoothed=true;
    }
    correct=correct && smoothed;
    if(bEdge!=none && cEdge!=none) {
        // Run the same painter with a hovered node in an in-memory bitmap.
        // Unrelated central arrows must fade, and the hovered edge stays vivid.
        auto brush=CreateSolidBrush(bg); FillRect(dc,&bounds,brush); DeleteObject(brush);
        auto world=radialGraphLayout(model);
        auto zoom=std::hypot(geometry.nodes[b].point.x-center.x,geometry.nodes[b].point.y-center.y)/world.radii[1];
        drawLocalGraph(dc,bounds,model,world,geometry,zoom,b,uiFont,uiBoldFont);
        auto faded=blendTone(accent,bg,58);
        correct=correct && arrowInk(dc,geometry.edges[bEdge].towardSecond,accent) &&
                           arrowInk(dc,geometry.edges[cEdge].towardSecond,faded) &&
                           GetPixel(dc,regular.x,regular.y)==activePaletteTone(Tone::Hover);
    }
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
    return correct;
}
}

int main() {
    if(!modelTest()) return 1;
    if(!drawingGeometryTest()) return 41;
    if(rightPanelOpen || rightPanelTab!=RightPanelTab::Backlinks || localGraphDepth!=1) return 2;
    if(!LoadLibraryW(L"Scintilla.dll")) return 3;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(lexillaLibrary) createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer"));
    auto base=fs::temp_directory_path()/(L"NativeNotes-local-graph-"+std::to_wstring(GetCurrentProcessId()));
    if(!fs::create_directory(base)) return 4;
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec; fs::remove_all(path,ec);} } cleanup{base};
    auto root=base/L"notes"; fs::create_directory(root);
    auto a=root/L"A.md",b=root/L"B.md",c=root/L"C.md",d=root/L"D.md",e=root/L"E.md";
    std::ofstream(a)<<"# A\n[[B]] [[C#Heading]] [[Missing]]\n";
    std::ofstream(b)<<"# B\n> [[A]]\n[[D]]\n";
    std::ofstream(c)<<"# Heading\n> Quote\n\n[[A]]\n";
    std::ofstream(d)<<"# D\n";
    std::ofstream(e)<<"[[A]]\n";
    sessionPath=base/L"session.bin"; rootFolder=root.wstring(); sidebarCollapsed=true;
    // Start with a saved, open graph to verify lazy creation during WM_CREATE.
    std::ofstream(base/L"settings.txt",std::ios::binary)<<"0\n0 0 1100 750 0\n14\n1 0 0 0\n4 0\nConsolas\n2\n\n0 280\n0\n1 2 2\n";
    loadSettings();
    if(!rightPanelOpen || rightPanelTab!=RightPanelTab::Graph || localGraphDepth!=2) return 5;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HMENU menu=CreateMenu(),view=CreatePopupMenu();
    for(int i=0;i<3;++i) AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(CreatePopupMenu()),L"");
    appendRightPanelMenu(view); AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"View");
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"Graph test",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,1100,750,nullptr,menu,instance,nullptr);
    struct WindowCleanup { HWND handle; ~WindowCleanup(){if(IsWindow(handle)) DestroyWindow(handle);} } windowCleanup{h};
    if(!h || !localGraphWindow()) return 6;
    if(!waitFor([]{auto index=currentVaultIndex(); return index && index->notes==5;}) || !loadFile(a.wstring())) return 7;
    auto canvas=localGraphWindow(),panelTabs=GetDlgItem(h,ID_RIGHT_PANEL_TABS);
    if(!visible(canvas) || TabCtrl_GetItemCount(panelTabs)!=3 || TabCtrl_GetCurSel(panelTabs)!=2 ||
       displayedLocalGraph().nodes.size()!=6 || displayedLocalGraph().nodes[0].path!=a ||
       findNode(displayedLocalGraph(),L"Missing",true)==none) return 8;
    if(!labelsSeparate()) return 9;
    wchar_t counts[256]{};
    swprintf_s(counts,wikiUiText(IDS_GRAPH_LINK_COUNTS).c_str(),size_t{3},size_t{3});
    if(graphNodeTooltipText(0)!=std::wstring(L"A\n")+counts ||
       graphNodeTooltipText(findNode(displayedLocalGraph(),L"Missing",true)).find(wikiUiText(IDS_GRAPH_MISSING))==std::wstring::npos) return 35;
    auto shortcutTable=CreateAcceleratorTableW(const_cast<ACCEL*>(rightPanelShortcuts),3);
    auto shortcuts=collectShortcuts(menu,shortcutTable); DestroyAcceleratorTable(shortcutTable);
    for(auto key:{L"Ctrl+Alt+B",L"Ctrl+Alt+O",L"Ctrl+Alt+G"})
        if(std::none_of(shortcuts.begin(),shortcuts.end(),[&](const auto& entry){return entry.category==L"보기" && entry.key==key;})) return 10;
    auto sendShortcut=[&](int id){SendMessageW(h,WM_COMMAND,MAKEWPARAM(id,1),0);};
    sendShortcut(ID_VIEW_GRAPH);
    if(!rightPanelOpen || !visible(canvas)) return 11;
    RECT toolbarArea{}; GetClientRect(toolbar,&toolbarArea);
    auto icon=toolbarButtonRect(16,toolbarArea.right);
    auto clickToolbar=[&]{SendMessageW(toolbar,WM_LBUTTONUP,0,MAKELPARAM((icon.left+icon.right)/2,17));};
    if(toolbarButtonCommand(16)!=ID_RIGHT_PANEL_TOGGLE || !toolbarButtonActive(16)) return 12;
    clickToolbar();
    if(rightPanelOpen || visible(canvas) || !displayedLocalGraph().nodes.empty() || toolbarButtonActive(16) || rightPanelTab!=RightPanelTab::Graph ||
       std::wstring(toolbarButtonTip(16))!=wikiUiText(IDS_RIGHT_PANEL_OPEN)) return 13;
    clickToolbar();
    if(!rightPanelOpen || !visible(canvas) || std::wstring(toolbarButtonTip(16))!=wikiUiText(IDS_RIGHT_PANEL_CLOSE)) return 14;
    sendShortcut(ID_VIEW_BACKLINKS); sendShortcut(ID_VIEW_BACKLINKS);
    if(!rightPanelOpen || TabCtrl_GetCurSel(panelTabs)!=0 || !visible(GetDlgItem(h,ID_BACKLINK_LIST)) || visible(canvas)) return 15;
    SendMessageW(h,WM_COMMAND,ID_VIEW_BACKLINKS,0);
    if(rightPanelOpen) return 16;
    sendShortcut(ID_VIEW_OUTLINE);
    if(!rightPanelOpen || !visible(outlineWindow()) || TabCtrl_GetCurSel(panelTabs)!=1) return 17;
    TabCtrl_SetCurSel(panelTabs,2);
    NMHDR selected{panelTabs,ID_RIGHT_PANEL_TABS,static_cast<UINT>(TCN_SELCHANGE)};
    SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&selected));
    if(!visible(canvas) || visible(outlineWindow())) return 18;
    localGraphDepth=1; refreshLocalGraph(true);
    if(displayedLocalGraph().nodes.size()!=5 || findNode(displayedLocalGraph(),L"D")!=none) return 19;
    auto bNode=findNode(displayedLocalGraph(),L"B");
    auto point=graphNodeClientPoint(bNode);
    SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(point.x,point.y));
    SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(point.x,point.y));
    if(documents[active].path!=b.wstring() || displayedLocalGraph().nodes[0].path!=b) return 20;
    if(!loadFile(a.wstring())) return 21;
    auto snapshot=currentVaultIndex();
    auto edit=documents[active].edit;
    const std::string link="\n[[LiveMissing]]";
    sci(edit,SCI_APPENDTEXT,link.size(),reinterpret_cast<LPARAM>(link.data()));
    if(findNode(displayedLocalGraph(),L"LiveMissing",true)!=none) return 22;
    if(!waitFor([]{return findNode(displayedLocalGraph(),L"LiveMissing",true)!=none;}) || currentVaultIndex()!=snapshot) return 23;
    sci(edit,SCI_UNDO);
    if(!waitFor([]{return findNode(displayedLocalGraph(),L"LiveMissing",true)==none;})) return 24;
    std::string crowded;
    for(int i=0;i<72;++i) crowded+="\n[[Long crowded note name "+std::to_string(i)+"]]";
    sci(edit,SCI_APPENDTEXT,crowded.size(),reinterpret_cast<LPARAM>(crowded.data()));
    if(!waitFor([]{return displayedLocalGraph().nodes.size()==77;}) || !labelsSeparate()) return 33;
    sci(edit,SCI_UNDO);
    if(!waitFor([]{return displayedLocalGraph().nodes.size()==5;})) return 34;
    // A new disk note resolves a broken node via the existing index notification.
    std::ofstream(root/L"Missing.md")<<"# Created externally\n";
    if(!waitFor([]{return findNode(displayedLocalGraph(),L"Missing")!=none && findNode(displayedLocalGraph(),L"Missing",true)==none;})) return 25;
    // Restore a missing node for the selected- and normal-node theme checks.
    fs::remove(root/L"Missing.md");
    if(!waitFor([]{return findNode(displayedLocalGraph(),L"Missing",true)!=none;})) return 26;
    localGraphDepth=2; refreshLocalGraph(true);
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        applyThemeSelection(h,static_cast<ThemePreset>(preset),night);
        if(!palettePaint(canvas) || !labelsSeparate()) {
            std::printf("graph palette failed %d %d\n",preset,night); return 27;
        }
    }
    auto center=graphNodeClientPoint(0);
    const auto defaultZoom=graphViewZoom();
    SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(center.x,center.y));
    SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(center.x+24,center.y+18));
    SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(center.x+24,center.y+18));
    auto moved=graphNodeClientPoint(0);
    if(moved.x-center.x!=24 || moved.y-center.y!=18 || documents[active].path!=a.wstring()) return 28;
    auto neighbor=graphNodeClientPoint(findNode(displayedLocalGraph(),L"B"));
    auto distance=std::hypot(neighbor.x-moved.x,neighbor.y-moved.y);
    auto screen=moved; ClientToScreen(canvas,&screen);
    SendMessageW(canvas,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),MAKELPARAM(screen.x,screen.y));
    neighbor=graphNodeClientPoint(findNode(displayedLocalGraph(),L"B"));
    auto anchor=graphNodeClientPoint(0);
    if(std::hypot(neighbor.x-anchor.x,neighbor.y-anchor.y)<=distance || std::abs(anchor.x-moved.x)>1 ||
       std::abs(anchor.y-moved.y)>1) return 29;
    auto reset=graphResetButtonRect();
    POINT resetPoint{(reset.left+reset.right)/2,(reset.top+reset.bottom)/2};
    SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(resetPoint.x,resetPoint.y));
    SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(resetPoint.x,resetPoint.y));
    anchor=graphNodeClientPoint(0);
    if(anchor.x!=center.x || anchor.y!=center.y || std::abs(graphViewZoom()-defaultZoom)>1e-7) return 42;
    SendMessageW(canvas,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA*2),MAKELPARAM(screen.x,screen.y));
    RECT canvasArea{}; GetClientRect(canvas,&canvasArea);
    // A double-click in an unoccupied corner resets without opening a note.
    SendMessageW(canvas,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(3,canvasArea.bottom-3));
    anchor=graphNodeClientPoint(0);
    if(anchor.x!=center.x || anchor.y!=center.y || std::abs(graphViewZoom()-defaultZoom)>1e-7 ||
       documents[active].path!=a.wstring()) return 43;
    for(int i=0;i<40;++i)
        SendMessageW(canvas,WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(-WHEEL_DELTA)),MAKELPARAM(screen.x,screen.y));
    if(std::abs(graphViewZoom()-graphMinimumZoom)>1e-7) return 44;
    auto geometry=displayedGraphGeometry();
    for(size_t i=0;i<geometry.nodes.size();++i) {
        if(i && !geometry.nodes[i].labelLines.empty()) return 45;
        for(size_t j=0;j<i;++j) {
            const auto& first=geometry.nodes[i]; const auto& second=geometry.nodes[j];
            if(std::hypot(first.point.x-second.point.x,first.point.y-second.point.y)<first.radius+second.radius) return 46;
        }
    }
    auto minimumCenter=graphNodeClientPoint(0);
    SendMessageW(canvas,WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(-WHEEL_DELTA)),MAKELPARAM(screen.x,screen.y));
    if(graphNodeClientPoint(0).x!=minimumCenter.x || graphNodeClientPoint(0).y!=minimumCenter.y ||
       graphViewZoom()!=graphMinimumZoom) return 47;
    if(!loadFile(b.wstring()) || !loadFile(a.wstring())) return 48;
    anchor=graphNodeClientPoint(0);
    if(anchor.x!=center.x || anchor.y!=center.y || std::abs(graphViewZoom()-defaultZoom)>1e-7) return 49;
    saveSettings();
    rightPanelOpen=false; rightPanelTab=RightPanelTab::Backlinks; localGraphDepth=1; layout();
    loadSettings(); layout();
    if(!rightPanelOpen || localGraphDepth!=2 || rightPanelTab!=RightPanelTab::Graph ||
       !visible(canvas) || TabCtrl_GetCurSel(panelTabs)!=2 || findNode(displayedLocalGraph(),L"D")==none) return 30;
    clickToolbar(); // Closed state also records the last Graph tab.
    rightPanelOpen=true; rightPanelTab=RightPanelTab::Outline; localGraphDepth=1;
    loadSettings(); layout();
    if(rightPanelOpen || rightPanelTab!=RightPanelTab::Graph || localGraphDepth!=2 || visible(canvas)) return 31;
    clickToolbar();
    if(!rightPanelOpen || !visible(canvas) || TabCtrl_GetCurSel(panelTabs)!=2) return 32;
    auto outside=base/L"outside"; fs::create_directory(outside);
    std::ofstream(outside/L"Source.md")<<"[[OutsideTarget]]\n";
    std::ofstream(outside/L"OutsideTarget.md")<<"# Outside the indexed vault\n";
    if(!loadFile((outside/L"Source.md").wstring())) return 36;
    auto outsideNode=findNode(displayedLocalGraph(),L"OutsideTarget");
    if(outsideNode==none || displayedLocalGraph().nodes[outsideNode].path!=outside/L"OutsideTarget.md") return 37;
    auto outsidePoint=graphNodeClientPoint(outsideNode);
    SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(outsidePoint.x,outsidePoint.y));
    SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(outsidePoint.x,outsidePoint.y));
    if(documents[active].path!=(outside/L"OutsideTarget.md").wstring()) return 38;
    newDocument(L"",std::string(2048,'x'));
    if(displayedLocalGraph().nodes.empty() || displayedLocalGraph().nodes[0].title!=std::wstring(80,L'x')) return 40;
    // Legacy settings without the appended panel fields still get safe defaults.
    std::ifstream saved(base/L"settings.txt",std::ios::binary);
    std::string legacy((std::istreambuf_iterator<char>(saved)),{}); saved.close();
    legacy.resize(legacy.find_last_of('\n'));
    std::ofstream(base/L"settings.txt",std::ios::binary|std::ios::trunc)<<legacy;
    auto priorTheme=themePreset; auto priorDark=dark;
    loadSettings(); layout();
    if(rightPanelOpen || rightPanelTab!=RightPanelTab::Backlinks || localGraphDepth!=1 ||
       themePreset!=priorTheme || dark!=priorDark) return 39;
    std::puts("local graph metadata, directions, missing nodes, navigation, live/index refresh, labels, zoom/pan/reset/minimum zoom, 12 palettes and panel settings passed");
    return 0;
}
