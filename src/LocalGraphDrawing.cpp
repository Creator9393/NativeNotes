#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "LocalGraphDrawing.h"
#include "AppState.h"
#include "ThemePalette.h"
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <string_view>

namespace {
constexpr size_t noNode=static_cast<size_t>(-1);
constexpr double pi=3.14159265358979323846;
constexpr LONG labelPadX=4,labelPadY=3,margin=2;
GraphPoint operator+(GraphPoint a,GraphPoint b) { return {a.x+b.x,a.y+b.y}; }
GraphPoint operator-(GraphPoint a,GraphPoint b) { return {a.x-b.x,a.y-b.y}; }
GraphPoint operator*(GraphPoint a,double n) { return {a.x*n,a.y*n}; }
double length(GraphPoint p) { return std::hypot(p.x,p.y); }
GraphPoint unit(GraphPoint p) { auto n=length(p); return n>0.001?p*(1/n):GraphPoint{}; }
GraphPoint point(POINT p) { return {static_cast<double>(p.x),static_cast<double>(p.y)}; }
bool overlaps(const RECT& a,const RECT& b) {
    return a.left<b.right && a.right>b.left && a.top<b.bottom && a.bottom>b.top;
}
RECT bounds(std::initializer_list<GraphPoint> points,LONG padding=0) {
    auto p=*points.begin();
    double left=p.x,top=p.y,right=p.x,bottom=p.y;
    for(auto position:points) {
        left=std::min(left,position.x); top=std::min(top,position.y);
        right=std::max(right,position.x); bottom=std::max(bottom,position.y);
    }
    return {static_cast<LONG>(std::floor(left))-padding,static_cast<LONG>(std::floor(top))-padding,
            static_cast<LONG>(std::ceil(right))+padding+1,static_cast<LONG>(std::ceil(bottom))+padding+1};
}
GraphArrow arrowAt(GraphPoint tip,GraphPoint dir,double arrowLength) {
    auto base=tip-dir*arrowLength;
    GraphPoint side{-dir.y,dir.x};
    return {{tip,base+side*(arrowLength*.52),base-side*(arrowLength*.52)},true};
}
GraphScreenEdge shapeEdge(const GraphEdge& edge,const std::vector<GraphScreenNode>& nodes,RECT area) {
    GraphScreenEdge result;
    const auto& a=nodes[edge.first]; const auto& b=nodes[edge.second];
    const auto ap=point(a.point),bp=point(b.point),center=point(nodes.front().point);
    constexpr double gap=3.5;
    const auto distance=length(bp-ap);
    if(distance<=a.radius+b.radius+2*gap+2) return result;
    const bool central=edge.first==0 || edge.second==0;
    result.curved=!central;
    GraphPoint control,depart,arrive;
    if(central) depart=arrive=unit(bp-ap);
    else {
        // Route a non-central edge around the outside of the center. The
        // angular midpoint also handles opposite nodes without a center
        // crossing (a straight chord would hide the central node).
        auto va=ap-center,vb=bp-center;
        auto angle=std::atan2(va.y,va.x);
        double delta=std::remainder(std::atan2(vb.y,vb.x)-angle,2*pi);
        double middle=angle+delta/2;
        if(std::abs(delta)<.15) middle+=.28;
        double radius=std::max(length(va),length(vb))*(1.14+.55*std::abs(delta)/pi);
        control=center+GraphPoint{std::cos(middle),std::sin(middle)}*radius;
        depart=unit(control-ap); arrive=unit(bp-control);
    }
    result.start=ap+depart*(a.radius+gap);
    result.end=bp-arrive*(b.radius+gap);
    if(central) {
        auto chord=result.end-result.start;
        result.control1=result.start+chord*(1.0/3);
        result.control2=result.start+chord*(2.0/3);
    } else {
        result.control1=result.start+(control-result.start)*(2.0/3);
        result.control2=result.end+(control-result.end)*(2.0/3);
    }
    if(!overlaps(bounds({result.start,result.control1,result.control2,result.end},14),area)) return result;
    auto free=distance-a.radius-b.radius-2*gap;
    const double arrowLength=std::min(central?11.5:9.5,free/(edge.firstToSecond && edge.secondToFirst?2.5:1.7));
    if(arrowLength>=2.5) {
        if(edge.secondToFirst) result.towardFirst=arrowAt(result.start,depart*(-1),arrowLength);
        if(edge.firstToSecond) result.towardSecond=arrowAt(result.end,arrive,arrowLength);
    }
    result.visible=true;
    return result;
}

// Reserve node bodies, arrowheads and placed labels in spatial buckets.
// This prevents labels from masking the directional arrow tips, without a
// quadratic scan when the vault contains many nodes.
class Occupancy {
    static constexpr int cell=24;
    int cols,rows;
    std::vector<std::vector<size_t>> buckets;
    std::vector<RECT> rectangles;
    template<class F> bool visit(RECT rect,F visitCell) {
        int x0=std::max(0L,rect.left)/cell,y0=std::max(0L,rect.top)/cell;
        int x1=std::min(cols-1,static_cast<int>(std::max(0L,rect.right-1)/cell));
        int y1=std::min(rows-1,static_cast<int>(std::max(0L,rect.bottom-1)/cell));
        for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x)
            if(visitCell(buckets[y*cols+x])) return true;
        return false;
    }
public:
    Occupancy(int width,int height):cols(std::max(1,(width+cell-1)/cell)),rows(std::max(1,(height+cell-1)/cell)),buckets(cols*rows) {}
    bool collides(RECT rect) {
        return visit(rect,[&](const auto& bucket){
            for(auto id:bucket) if(overlaps(rect,rectangles[id])) return true;
            return false;
        });
    }
    void add(RECT rect) {
        const auto index=rectangles.size(); rectangles.push_back(rect);
        visit(rect,[&](auto& bucket){bucket.push_back(index); return false;});
    }
};
LONG textWidth(HDC dc,std::wstring_view text) {
    SIZE size{};
    if(!text.empty()) GetTextExtentPoint32W(dc,text.data(),static_cast<int>(text.size()),&size);
    return size.cx;
}
size_t fittingPrefix(HDC dc,std::wstring_view text,LONG width) {
    size_t low=0,high=text.size();
    while(low<high) {
        auto mid=low+(high-low+1)/2;
        if(textWidth(dc,text.substr(0,mid))<=width) low=mid; else high=mid-1;
    }
    // Do not divide a UTF-16 surrogate pair.
    if(low && low<text.size() && text[low-1]>=0xd800 && text[low-1]<=0xdbff) --low;
    return low;
}
std::wstring ellipsize(HDC dc,std::wstring_view text,LONG width) {
    if(textWidth(dc,text)<=width) return std::wstring(text);
    const auto ellipsis=textWidth(dc,L"…");
    if(ellipsis>width) return {};
    auto count=fittingPrefix(dc,text,width-ellipsis);
    while(count && iswspace(text[count-1])) --count;
    return std::wstring(text.substr(0,count))+L'…';
}
struct FittedLabel { std::vector<std::wstring> lines; bool complete{}; };
FittedLabel fitLabel(HDC dc,const std::wstring& title,LONG width,bool wrap) {
    if(width<=0 || title.empty()) return {};
    if(textWidth(dc,title)<=width) return {{title},true};
    if(wrap) {
        auto split=fittingPrefix(dc,title,width);
        if(split>0 && split<title.size()) {
            // Prefer a word boundary, but allow long words (including
            // Korean names without spaces) to break at measured glyphs.
            auto word=title.find_last_of(L" \t",split);
            if(word!=std::wstring::npos && word>0 && textWidth(dc,std::wstring_view(title).substr(word+1))<=width)
                split=word;
            auto next=split;
            while(next<title.size() && iswspace(title[next])) ++next;
            auto first=title.substr(0,split);
            while(!first.empty() && iswspace(first.back())) first.pop_back();
            auto remaining=std::wstring_view(title).substr(next);
            auto second=ellipsize(dc,remaining,width);
            if(!first.empty() && !second.empty()) return {{std::move(first),std::move(second)},textWidth(dc,remaining)<=width};
        }
    }
    auto text=ellipsize(dc,title,width);
    return text.empty()?FittedLabel{}:FittedLabel{{std::move(text)},false};
}
struct LabelSlot { RECT rect{}; LONG width{}; };
LabelSlot labelSlot(const GraphScreenNode& node,RECT area,LONG desired,LONG height,LONG minimum,Occupancy& occupied) {
    LabelSlot best;
    const LONG available=area.right-area.left-2*margin;
    const LONG maximum=std::min(desired,available);
    if(maximum<minimum || height>area.bottom-area.top-2*margin) return best;
    for(LONG gap:{5L,13L,21L,29L,37L}) for(int side=0;side<4;++side) {
        auto candidate=[&](LONG width) {
            auto p=node.point;
            auto r=node.radius+gap;
            LONG x=std::clamp(p.x-width/2,area.left+margin,area.right-margin-width);
            LONG y=std::clamp(p.y-height/2,area.top+margin,area.bottom-margin-height);
            if(side==0) y=p.y+r;
            else if(side==1) y=p.y-r-height;
            else if(side==2) x=p.x+r;
            else x=p.x-r-width;
            return RECT{x,y,x+width,y+height};
        };
        auto fits=[&](LONG width) {
            auto rect=candidate(width);
            return rect.left>=area.left+margin && rect.top>=area.top+margin &&
                   rect.right<=area.right-margin && rect.bottom<=area.bottom-margin && !occupied.collides(rect);
        };
        if(fits(maximum)) return {candidate(maximum),maximum};
        LONG low=std::max(minimum,best.width+1),high=maximum-1;
        if(low>high || !fits(low)) continue;
        while(low<high) {
            LONG mid=low+(high-low+1)/2;
            if(fits(mid)) low=mid; else high=mid-1;
        }
        best={candidate(low),low};
    }
    return best;
}
void placeLabels(HDC dc,RECT area,const LocalGraph& graph,GraphScreenLayout& screen,Occupancy& occupied,HFONT font,HFONT boldFont,double zoom) {
    auto previous=SelectObject(dc,font?font:GetStockObject(DEFAULT_GUI_FONT));
    for(size_t i=0;i<screen.nodes.size();++i) {
        if(i!=0 && zoom<graphOuterLabelsZoom) continue;
        auto& node=screen.nodes[i];
        if(!node.visible || graph.nodes[i].title.empty()) continue;
        if(i==0 && boldFont) SelectObject(dc,boldFont);
        else SelectObject(dc,font?font:GetStockObject(DEFAULT_GUI_FONT));
        TEXTMETRICW metric{}; GetTextMetricsW(dc,&metric);
        LONG lineHeight=std::max(1L,metric.tmHeight+1);
        auto& title=graph.nodes[i].title;
        LONG desired=textWidth(dc,title)+2*labelPadX;
        LONG minimum=std::min(desired,textWidth(dc,L"…")+2*labelPadX);
        auto one=labelSlot(node,area,desired,lineHeight+2*labelPadY,minimum,occupied);
        auto label=fitLabel(dc,title,one.width-2*labelPadX,false);
        auto slot=one;
        if(i==0 && !label.complete) {
            auto two=labelSlot(node,area,desired,2*lineHeight+2*labelPadY,minimum,occupied);
            auto wrapped=fitLabel(dc,title,two.width-2*labelPadX,true);
            if(wrapped.complete || (wrapped.lines.size()==2 && two.width*2>one.width)) {
                label=std::move(wrapped); slot=two;
            }
        }
        if(label.lines.empty()) continue;
        node.label=slot.rect;
        node.labelLines=std::move(label.lines);
        node.label.bottom=node.label.top+static_cast<LONG>(node.labelLines.size())*lineHeight+2*labelPadY;
        RECT outline=node.label; InflateRect(&outline,1,1);
        occupied.add(outline);
    }
    SelectObject(dc,previous);
}

bool graphicsReady() {
    if(graphicsToken) return true;
    // Test executables can construct the graph window without wWinMain.
    struct GraphicsLifetime {
        ULONG_PTR token{};
        GraphicsLifetime() { Gdiplus::GdiplusStartupInput input; Gdiplus::GdiplusStartup(&token,&input,nullptr); }
        ~GraphicsLifetime() { if(token) Gdiplus::GdiplusShutdown(token); }
    };
    static GraphicsLifetime lifetime;
    return lifetime.token!=0;
}
Gdiplus::Color color(COLORREF c) { return {255,GetRValue(c),GetGValue(c),GetBValue(c)}; }
Gdiplus::PointF gdipPoint(GraphPoint p) { return {static_cast<float>(p.x),static_cast<float>(p.y)}; }
void paintArrow(Gdiplus::Graphics& g,const GraphArrow& arrow,COLORREF ink) {
    if(!arrow.visible) return;
    Gdiplus::PointF polygon[]={gdipPoint(arrow.points[0]),gdipPoint(arrow.points[1]),gdipPoint(arrow.points[2])};
    Gdiplus::SolidBrush brush(color(ink));
    g.FillPolygon(&brush,polygon,3);
}
void paintShapes(HDC dc,const LocalGraph& graph,const LocalGraphLayout& world,const GraphScreenLayout& screen,double zoom,size_t hovered) {
    if(!graphicsReady()) return;
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    auto background=activePaletteTone(Tone::Sidebar);
    auto accent=activePaletteTone(Tone::Link),muted=activePaletteTone(Tone::Muted);
    const bool interacting=hovered<screen.nodes.size();
    auto center=screen.nodes.front().point;
    Gdiplus::Pen ring(color(activePaletteTone(Tone::Border)),1.0f);
    ring.SetDashStyle(Gdiplus::DashStyleDot);
    for(int depth=1;depth<=2;++depth) if(auto radius=world.radii[depth]*zoom;radius>4)
        g.DrawEllipse(&ring,static_cast<float>(center.x-radius),static_cast<float>(center.y-radius),
                      static_cast<float>(radius*2),static_cast<float>(radius*2));

    // Paint faint edges first and active edges on top. Both directions use
    // solid arrowheads, even where the connecting shaft is dashed.
    for(int pass=0;pass<2;++pass) for(size_t i=0;i<graph.edges.size();++i) {
        auto& edge=graph.edges[i]; auto& shape=screen.edges[i];
        if(!shape.visible) continue;
        bool connected=interacting && (edge.first==hovered || edge.second==hovered);
        bool central=edge.first==0 || edge.second==0;
        bool strong=interacting?connected:central;
        if(strong!=(pass==1)) continue;
        COLORREF ink=strong?accent:central?blendTone(accent,background,58):blendTone(muted,background,42);
        if(interacting && !connected && !central) ink=blendTone(ink,background,52);
        const float width=strong?(connected?2.6f:2.1f):interacting?0.9f:1.15f;
        Gdiplus::Pen pen(color(ink),width);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        if(graph.nodes[edge.first].missing || graph.nodes[edge.second].missing) pen.SetDashStyle(Gdiplus::DashStyleDash);
        if(shape.curved) g.DrawBezier(&pen,gdipPoint(shape.start),gdipPoint(shape.control1),gdipPoint(shape.control2),gdipPoint(shape.end));
        else g.DrawLine(&pen,gdipPoint(shape.start),gdipPoint(shape.end));
        paintArrow(g,shape.towardFirst,ink); paintArrow(g,shape.towardSecond,ink);
    }
    // Center and hovered nodes are painted last in case nodes are very
    // crowded. Arrow tips are separated from their outlines by a clear gap.
    for(int pass=0;pass<2;++pass) for(size_t i=0;i<screen.nodes.size();++i) {
        const auto& node=graph.nodes[i]; const auto& s=screen.nodes[i];
        if(!s.visible || (i==0 || i==hovered)!=(pass==1)) continue;
        const auto faded=interacting && i!=hovered;
        const auto fill=node.missing?background:activePaletteTone(i==hovered?Tone::Hover:i==0?Tone::Selection:Tone::Surface);
        auto outline=node.missing && i!=hovered?muted:accent;
        Gdiplus::SolidBrush face(color(faded?blendTone(fill,background,60):fill));
        Gdiplus::Pen border(color(faded?blendTone(outline,background,50):outline),i==0 || i==hovered?2.0f:1.3f);
        if(node.missing) border.SetDashStyle(Gdiplus::DashStyleDash);
        const auto p=s.point; const auto r=static_cast<float>(s.radius);
        g.FillEllipse(&face,p.x-r,p.y-r,r*2,r*2);
        g.DrawEllipse(&border,p.x-r,p.y-r,r*2,r*2);
    }
    g.Flush(Gdiplus::FlushIntentionSync);
}
}

GraphScreenLayout layoutLocalGraph(HDC dc,RECT area,const LocalGraph& graph,const LocalGraphLayout& world,
                                  double zoom,double panX,double panY,HFONT font,HFONT boldFont) {
    GraphScreenLayout screen;
    screen.nodes.resize(graph.nodes.size());
    screen.edges.resize(graph.edges.size());
    if(graph.nodes.empty() || area.right<=area.left || area.bottom<=area.top) return screen;
    zoom=std::max(graphMinimumZoom,zoom);
    const double ox=(area.left+area.right)/2.0+panX,oy=(area.top+area.bottom)/2.0+panY;
    const double scale=std::clamp(zoom,.35,1.6);
    LONG largest=0;
    for(size_t i=0;i<screen.nodes.size();++i) {
        auto& s=screen.nodes[i]; auto p=world.points[i];
        s.point={static_cast<LONG>(std::lround(ox+p.x*zoom)),static_cast<LONG>(std::lround(oy+p.y*zoom))};
        const auto degree=graph.nodes[i].incoming+graph.nodes[i].outgoing;
        s.radius=std::clamp<LONG>(std::lround((7.0+std::min(5.0,1.6*std::sqrt(static_cast<double>(degree))))*scale),4,17);
        if(i) largest=std::max(largest,s.radius);
    }
    screen.nodes.front().radius=std::max(largest+3,std::clamp<LONG>(std::lround(15*scale),9,24));
    Occupancy occupied(area.right,area.bottom);
    for(auto& s:screen.nodes) {
        auto r=s.radius+3;
        RECT rect{s.point.x-r,s.point.y-r,s.point.x+r+1,s.point.y+r+1};
        s.visible=overlaps(rect,area);
        if(s.visible) occupied.add(rect);
    }
    for(size_t i=0;i<graph.edges.size();++i) {
        auto& shape=screen.edges[i]; shape=shapeEdge(graph.edges[i],screen.nodes,area);
        for(const auto* arrow:{&shape.towardFirst,&shape.towardSecond}) if(arrow->visible)
            occupied.add(bounds({arrow->points[0],arrow->points[1],arrow->points[2]},2));
    }
    placeLabels(dc,area,graph,screen,occupied,font,boldFont,zoom);
    return screen;
}
void drawLocalGraph(HDC dc,RECT,const LocalGraph& graph,const LocalGraphLayout& world,
                    const GraphScreenLayout& screen,double zoom,size_t hovered,HFONT font,HFONT boldFont) {
    if(graph.nodes.empty()) return;
    paintShapes(dc,graph,world,screen,zoom,hovered);
    auto previous=SelectObject(dc,font?font:GetStockObject(DEFAULT_GUI_FONT));
    auto oldMode=SetBkMode(dc,TRANSPARENT);
    auto oldColor=GetTextColor(dc);
    const auto background=activePaletteTone(Tone::Sidebar);
    for(size_t i=0;i<screen.nodes.size();++i) {
        const auto& node=screen.nodes[i];
        if(node.labelLines.empty()) continue;
        SelectObject(dc,i==0 && boldFont?boldFont:font?font:GetStockObject(DEFAULT_GUI_FONT));
        auto height=(node.label.bottom-node.label.top-2*labelPadY)/static_cast<LONG>(node.labelLines.size());
        const auto ink=activePaletteTone(graph.nodes[i].missing || (hovered!=noNode && i!=hovered)?Tone::Muted:Tone::Text);
        for(size_t row=0;row<node.labelLines.size();++row) {
            auto y=node.label.top+labelPadY+static_cast<LONG>(row)*height;
            RECT rect{node.label.left+labelPadX,y,node.label.right-labelPadX,y+height};
            const auto& text=node.labelLines[row];
            // A one-pixel background halo around the glyphs keeps letters
            // readable over a line without hiding an entire section of it.
            SetTextColor(dc,background);
            for(int x:{-1,0,1}) for(int dy:{-1,0,1}) if(x || dy) {
                RECT outline=rect; OffsetRect(&outline,x,dy);
                DrawTextW(dc,text.c_str(),-1,&outline,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
            }
            SetTextColor(dc,ink);
            DrawTextW(dc,text.c_str(),-1,&rect,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
        }
    }
    SetTextColor(dc,oldColor); SetBkMode(dc,oldMode); SelectObject(dc,previous);
}
