#pragma once
#include <windows.h>
#include <commctrl.h>
#include "Ids.h"

inline constexpr UINT backlinkRefreshMessage=WM_APP+10;
inline constexpr UINT backlinkNavigateMessage=WM_APP+11;
enum class RightPanelTab { Backlinks, Outline, Graph };
inline constexpr ACCEL rightPanelShortcuts[]={
    {FVIRTKEY|FCONTROL|FALT,'B',ID_VIEW_BACKLINKS},
    {FVIRTKEY|FCONTROL|FALT,'O',ID_VIEW_OUTLINE},
    {FVIRTKEY|FCONTROL|FALT,'G',ID_VIEW_GRAPH}
};
void appendRightPanelMenu(HMENU view);
void toggleBacklinks(HWND owner);
void toggleRightPanel(HWND owner);
void selectRightPanel(HWND owner,RightPanelTab tab,bool toggle=false);
bool handleRightPanelNotify(NMHDR* header,LRESULT& result);
void refreshBacklinks();
int rightPanelTabMinimumWidth(HDC dc,HFONT font,int dpi);
int rightPanelPreferredWidth(HWND owner);
int layoutBacklinks(int right,int bodyLeft,int top,int height);
bool handleBacklinkDraw(const DRAWITEMSTRUCT& item);
void queueSelectedBacklink(HWND owner);
void openSelectedBacklink();
bool backlinksOpened();
