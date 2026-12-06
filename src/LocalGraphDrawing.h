#pragma once
#include "LocalGraphModel.h"
#include <array>

inline constexpr double graphMinimumZoom=0.18;
inline constexpr double graphOuterLabelsZoom=0.42;

struct GraphScreenNode {
    POINT point{};
    LONG radius{};
    RECT label{};
    std::vector<std::wstring> labelLines;
    bool visible{};
};
struct GraphArrow {
    std::array<GraphPoint,3> points{};
    bool visible{};
};
struct GraphScreenEdge {
    GraphPoint start,control1,control2,end;
    GraphArrow towardFirst,towardSecond;
    bool visible{},curved{};
};
struct GraphScreenLayout {
    std::vector<GraphScreenNode> nodes;
    std::vector<GraphScreenEdge> edges;
};
GraphScreenLayout layoutLocalGraph(HDC dc,RECT area,const LocalGraph& graph,const LocalGraphLayout& world,
                                  double zoom,double panX,double panY,HFONT font,HFONT boldFont);
void drawLocalGraph(HDC dc,RECT area,const LocalGraph& graph,const LocalGraphLayout& world,
                    const GraphScreenLayout& screen,double zoom,size_t hovered,HFONT font,HFONT boldFont);
