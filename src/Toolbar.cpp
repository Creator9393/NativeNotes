#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "ThemePalette.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <string>
#include <array>
#include "AppState.h"
#include "Toolbar.h"
#include "Ids.h"
#include "NoteLinks.h"
#include "../resources/GraphStrings.h"

namespace {
constexpr int centers[]={24,62,100,152,190,242,294,326,358,390,422,454,492,530,568};
constexpr int commands[]={ID_TOOL_NEW,ID_TOOL_OPEN,ID_TOOL_SAVE,ID_TOOL_UNDO,ID_TOOL_REDO,
    ID_TOOL_FIND,ID_READ,ID_THEME,ID_BOLD,ID_LIST,ID_CHECKBOX,ID_LINK,
    ID_VAULT_SEARCH,ID_VIEW_WRAP,ID_VIEW_ALL_SYMBOLS,ID_SETTINGS,ID_RIGHT_PANEL_TOGGLE};
}

RECT toolbarButtonRect(int index,int width) {
    if(index<0 || index>=toolbarButtonCount || width<=0) return {};
    int center=index==15?width-24:index==16?width-60:centers[index];
    if(index<15 && center+16>width-78) return {};
    if(center<16) return {};
    return {center-16,0,center+16,34};
}

int toolbarButtonCommand(int index) {
    return index>=0 && index<toolbarButtonCount?commands[index]:0;
}

bool toolbarButtonActive(int index) {
    return index==13?editorWrap:index==14?(showWhitespace && showLineEnds):index==16 && rightPanelOpen;
}

const wchar_t* toolbarButtonTip(int index) {
    static constexpr UINT tips[]={
        IDS_MUI_TOOLTIP_NEW_NOTE,IDS_MUI_TOOLTIP_OPEN_FILE,IDS_MUI_TOOLTIP_SAVE,
        IDS_MUI_TOOLTIP_UNDO,IDS_MUI_TOOLTIP_REDO,IDS_MUI_TOOLTIP_FIND,
        IDS_MUI_SWITCH_READ_MODE,IDS_MUI_TOOLTIP_THEME,IDS_MUI_TOOLTIP_BOLD,IDS_MUI_LIST,IDS_MUI_CHECKBOX,IDS_MUI_LINK,
        IDS_MUI_TOOLTIP_VAULT_SEARCH,IDS_MUI_TOOLTIP_WORD_WRAP_ON,IDS_MUI_TOOLTIP_SYMBOLS_ON,IDS_MUI_TOOLTIP_SETTINGS};
    if(index<0 || index>=toolbarButtonCount) return L"";
    if(index==16) {
        return tr(rightPanelOpen?IDS_RIGHT_PANEL_CLOSE:IDS_RIGHT_PANEL_OPEN);
    }
    if(index==7) return dark?tr(IDS_MUI_TOOLTIP_LIGHT_MODE):tr(IDS_MUI_TOOLTIP_DARK_MODE);
    if(index==13 && editorWrap) return tr(IDS_MUI_TOOLTIP_WORD_WRAP_OFF);
    if(index==14 && showWhitespace && showLineEnds) return tr(IDS_MUI_TOOLTIP_SYMBOLS_OFF);
    return tr(tips[index]);
}

void updateToolbarTooltips() {
    if(!IsWindow(toolbar) || !IsWindow(findTips)) return;
    RECT area{}; GetClientRect(toolbar,&area);
    for(int i=0;i<toolbarButtonCount;++i) {
        TTTOOLINFOW tip{}; tip.cbSize=TTTOOLINFOW_V2_SIZE;
        tip.hwnd=toolbar; tip.uId=static_cast<UINT_PTR>(i+1);
        tip.rect=toolbarButtonRect(i,area.right);
        tip.lpszText=const_cast<LPWSTR>(toolbarButtonTip(i));
        SendMessageW(findTips,TTM_NEWTOOLRECTW,0,reinterpret_cast<LPARAM>(&tip));
        SendMessageW(findTips,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tip));
    }
}

LRESULT CALLBACK toolbarProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_SIZE) { updateToolbarTooltips(); InvalidateRect(h,nullptr,FALSE); }
    if(msg==WM_LBUTTONUP) {
        int x=GET_X_LPARAM(l);
        RECT area{}; GetClientRect(h,&area);
        for(int i=0;i<toolbarButtonCount;++i) {
            RECT button=toolbarButtonRect(i,area.right);
            if(button.right>button.left && x>=button.left && x<button.right) {
                SendMessageW(mainWindow,WM_COMMAND,toolbarButtonCommand(i),0); return 0;
            }
        }
    }
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(h,&ps); RECT area{}; GetClientRect(h,&area);
        HBRUSH bg=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark)); FillRect(dc,&area,bg); DeleteObject(bg);
        Gdiplus::Graphics graphic(dc);
        graphic.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphic.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        auto color=[](Tone role,COLORREF neutral) {
            auto c=themeColor(role,neutral);
            return Gdiplus::Color(255,GetRValue(c),GetGValue(c),GetBValue(c));
        };
        Gdiplus::Color ink=color(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94));
        Gdiplus::Color edge=color(Tone::Border,dark?RGB(56,56,56):RGB(212,212,212));
        Gdiplus::Pen separator(edge,1.0f);
        for(int x:{123,213,269,342}) if(x<area.right-78)
            graphic.DrawLine(&separator,static_cast<float>(x)+0.5f,7.0f,static_cast<float>(x)+0.5f,27.0f);
        if(474<area.right-78) {
            Gdiplus::Pen groupSeparator(color(Tone::Divider,dark?RGB(82,82,82):RGB(178,178,178)),1.0f);
            graphic.DrawLine(&groupSeparator,474.5f,5.0f,474.5f,29.0f);
        }
        graphic.DrawLine(&separator,0.0f,33.5f,static_cast<float>(area.right),33.5f);
        Gdiplus::Pen pen(ink,2.0f); pen.SetLineJoin(Gdiplus::LineJoinRound); pen.SetStartCap(Gdiplus::LineCapRound); pen.SetEndCap(Gdiplus::LineCapRound);
        for(int i=0;i<toolbarButtonCount;++i) {
            RECT button=toolbarButtonRect(i,area.right);
            if(button.right<=button.left) continue;
            const int center=(button.left+button.right)/2;
            if(toolbarButtonActive(i)) {
                Gdiplus::SolidBrush selected(color(Tone::Selection,dark?RGB(41,69,91):RGB(217,235,249)));
                graphic.FillRectangle(&selected,static_cast<Gdiplus::REAL>(button.left+2),3.0f,28.0f,28.0f);
            }
            Gdiplus::GraphicsState state=graphic.Save();
            graphic.TranslateTransform(static_cast<float>(center)-10.0f,7.0f);
            graphic.ScaleTransform(0.8333f,0.8333f);
            auto line=[&](float a,float b,float c,float d){graphic.DrawLine(&pen,a,b,c,d);};
            auto curve=[](Gdiplus::GraphicsPath& path,float a,float b,float c,float d,float e,float f,float g,float h){path.AddBezier(a,b,c,d,e,f,g,h);};
            auto pathLine=[](Gdiplus::GraphicsPath& path,float a,float b,float c,float d){path.AddLine(a,b,c,d);};
            switch(i) {
            case 0: line(12,5,12,19); line(5,12,19,12); break;
            case 1: {
                Gdiplus::GraphicsPath p; pathLine(p,5,4,9,4); pathLine(p,9,4,12,7); pathLine(p,12,7,19,7);
                curve(p,19,7,20,7,21,8,21,9); pathLine(p,21,9,21,17);
                curve(p,21,17,21,18,20,19,19,19); pathLine(p,19,19,5,19);
                curve(p,5,19,4,19,3,18,3,17); pathLine(p,3,17,3,6);
                curve(p,3,6,3,5,4,4,5,4); graphic.DrawPath(&pen,&p); break;
            }
            case 2: {
                Gdiplus::GraphicsPath p; pathLine(p,6,4,16,4); pathLine(p,16,4,20,8); pathLine(p,20,8,20,18);
                curve(p,20,18,20,19,19,20,18,20); pathLine(p,18,20,6,20);
                curve(p,6,20,5,20,4,19,4,18); pathLine(p,4,18,4,6);
                curve(p,4,6,4,5,5,4,6,4); graphic.DrawPath(&pen,&p);
                graphic.DrawEllipse(&pen,10.0f,12.0f,4.0f,4.0f);
                line(14,4,14,8); line(14,8,8,8); line(8,8,8,4); break;
            }
            case 3: {
                line(9,14,5,10); line(5,10,9,6); line(5,10,16,10);
                Gdiplus::GraphicsPath p; curve(p,16,10,18.2f,10,20,11.8f,20,14);
                curve(p,20,14,20,16.2f,18.2f,18,16,18); pathLine(p,16,18,15,18); graphic.DrawPath(&pen,&p); break;
            }
            case 4: {
                line(15,14,19,10); line(19,10,15,6); line(19,10,8,10);
                Gdiplus::GraphicsPath p; curve(p,8,10,5.8f,10,4,11.8f,4,14);
                curve(p,4,14,4,16.2f,5.8f,18,8,18); pathLine(p,8,18,9,18); graphic.DrawPath(&pen,&p); break;
            }
            case 5: graphic.DrawEllipse(&pen,3.0f,3.0f,14.0f,14.0f); line(15,15,21,21); break;
            case 6: {
                graphic.DrawEllipse(&pen,10.0f,10.0f,4.0f,4.0f);
                Gdiplus::GraphicsPath p; curve(p,3,12,5.4f,8,8.4f,6,12,6);
                curve(p,12,6,15.6f,6,18.6f,8,21,12);
                curve(p,21,12,18.6f,16,15.6f,18,12,18);
                curve(p,12,18,8.4f,18,5.4f,16,3,12); graphic.DrawPath(&pen,&p); break;
            }
            case 7: {
                if(dark) {
                    graphic.DrawEllipse(&pen,8.0f,8.0f,8.0f,8.0f);
                    for(const auto& ray:{std::array<float,4>{3,12,4,12},{12,3,12,4},{20,12,21,12},{12,20,12,21},
                                         {5.6f,5.6f,6.3f,6.3f},{17.7f,5.6f,17.0f,6.3f},
                                         {17.7f,17.7f,17.0f,17.0f},{5.6f,17.7f,6.3f,17.0f}})
                        line(ray[0],ray[1],ray[2],ray[3]);
                } else {
                    Gdiplus::GraphicsPath moon;
                    moon.StartFigure();
                    curve(moon,12,3,12.13f,3,12.26f,3,12.39f,3);
                    curve(moon,12.39f,3,10.3f,7.5f,14.3f,13.2f,20.31f,15.45f);
                    curve(moon,20.31f,15.45f,18.7f,20.6f,12.2f,22.1f,7.1f,18.9f);
                    curve(moon,7.1f,18.9f,1.1f,14.7f,2.7f,5.8f,12,3);
                    graphic.DrawPath(&pen,&moon);
                }
                break;
            }
            case 8: {
                Gdiplus::GraphicsPath p; pathLine(p,7,5,13,5); curve(p,13,5,17.7f,5,17.7f,12,13,12);
                pathLine(p,13,12,7,12); pathLine(p,7,12,7,5); graphic.DrawPath(&pen,&p);
                Gdiplus::GraphicsPath q; pathLine(q,13,12,14,12); curve(q,14,12,18.7f,12,18.7f,19,14,19);
                pathLine(q,14,19,7,19); pathLine(q,7,19,7,12); graphic.DrawPath(&pen,&q); break;
            }
            case 9: { Gdiplus::SolidBrush brush(ink); for(float y:{6.0f,12.0f,18.0f}) { graphic.FillEllipse(&brush,4.0f,y-1.0f,2.0f,2.0f); line(9,y,20,y); } break; }
            case 10: {
                line(9,11,12,14); line(12,14,20,6); line(20,12,20,18);
                Gdiplus::GraphicsPath p; curve(p,20,18,20,19.2f,19.2f,20,18,20);
                pathLine(p,18,20,6,20); curve(p,6,20,4.8f,20,4,19.2f,4,18);
                pathLine(p,4,18,4,6); curve(p,4,6,4,4.8f,4.8f,4,6,4);
                pathLine(p,6,4,15,4); graphic.DrawPath(&pen,&p); break;
            }
            case 11: {
                line(9,15,15,9);
                Gdiplus::GraphicsPath p; pathLine(p,11,6,11.46f,5.46f);
                curve(p,11.46f,5.46f,13.4f,3.5f,16.5f,3.5f,18.54f,5.46f);
                curve(p,18.54f,5.46f,20.5f,7.4f,20.5f,10.5f,18.53f,12.54f);
                pathLine(p,18.53f,12.54f,18,13); graphic.DrawPath(&pen,&p);
                Gdiplus::GraphicsPath q; pathLine(q,13,18,12.6f,18.53f);
                curve(q,12.6f,18.53f,10.6f,20.5f,7.5f,20.5f,5.48f,18.53f);
                curve(q,5.48f,18.53f,3.5f,16.6f,3.5f,13.5f,5.48f,11.46f);
                pathLine(q,5.48f,11.46f,6,11); graphic.DrawPath(&pen,&q); break;
            }
            case 12: {
                Gdiplus::GraphicsPath file;
                pathLine(file,14,3,14,7); curve(file,14,7,14,7.6f,14.4f,8,15,8);
                pathLine(file,15,8,19,8); pathLine(file,19,8,14,3);
                graphic.DrawPath(&pen,&file);
                Gdiplus::GraphicsPath outline;
                pathLine(outline,12,21,7,21); curve(outline,7,21,5.9f,21,5,20.1f,5,19);
                pathLine(outline,5,19,5,5); curve(outline,5,5,5,3.9f,5.9f,3,7,3);
                pathLine(outline,7,3,14,3); pathLine(outline,14,3,19,8); pathLine(outline,19,8,19,12.5f);
                graphic.DrawPath(&pen,&outline);
                graphic.DrawEllipse(&pen,14.0f,15.0f,5.0f,5.0f);
                line(18.5f,19.5f,21,22); break;
            }
            case 13: {
                line(4,6,20,6); line(4,18,9,18); line(4,12,17,12);
                Gdiplus::GraphicsPath wrap;
                curve(wrap,17,12,21,12,21,18,17,18);
                pathLine(wrap,17,18,13,18); graphic.DrawPath(&pen,&wrap);
                line(13,18,15,16); line(15,20,13,18); break;
            }
            case 14: {
                line(13,4,13,20); line(17,4,17,20);
                Gdiplus::GraphicsPath pilcrow;
                pathLine(pilcrow,19,4,9.5f,4);
                curve(pilcrow,9.5f,4,3.5f,4,3.5f,13,9.5f,13);
                pathLine(pilcrow,9.5f,13,13,13); graphic.DrawPath(&pen,&pilcrow); break;
            }
            case 15: {
                Gdiplus::GraphicsPath gear;
                const Gdiplus::PointF points[]={
                    {10,3},{14,3},{15,5},{17,4},{20,7},{19,9},{21,10},{21,14},
                    {19,15},{20,17},{17,20},{15,19},{14,21},{10,21},{9,19},{7,20},
                    {4,17},{5,15},{3,14},{3,10},{5,9},{4,7},{7,4},{9,5}};
                gear.AddPolygon(points,24); graphic.DrawPath(&pen,&gear);
                graphic.DrawEllipse(&pen,9.0f,9.0f,6.0f,6.0f); break;
            }
            case 16: {
                graphic.DrawRectangle(&pen,3.0f,5.0f,18.0f,14.0f);
                line(14,5,14,19);
                if(rightPanelOpen) { line(16.5f,9.5f,19,12); line(19,12,16.5f,14.5f); }
                else { line(19,9.5f,16.5f,12); line(16.5f,12,19,14.5f); }
                break;
            }
            }
            graphic.Restore(state);
        }
        EndPaint(h,&ps); return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}

