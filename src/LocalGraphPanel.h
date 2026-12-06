#pragma once
#include "LocalGraphDrawing.h"

HWND createLocalGraph(HWND owner);
HWND localGraphWindow();
void showLocalGraph(bool visible);
void refreshLocalGraph(bool force=false);
void scheduleLocalGraphRefresh(HWND edit=nullptr);
void themeLocalGraph();
const LocalGraph& displayedLocalGraph();
const GraphScreenLayout& displayedGraphGeometry();
RECT graphResetButtonRect();
double graphViewZoom();
void resetLocalGraphView();
POINT graphNodeClientPoint(size_t index);
RECT graphNodeLabelRect(size_t index);
std::wstring graphNodeTooltipText(size_t index);
inline constexpr UINT_PTR localGraphRefreshTimer=0x6A16;
