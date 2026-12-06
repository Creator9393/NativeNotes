#pragma once
#include <windows.h>
#include <algorithm>
#include <cstdlib>

// Capture only an HWND owned by this test into a memory bitmap. No user
// windows, desktop input, image files, or screenshot tools are involved.
class Stage19Frame {
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap{}; HGDIOBJ old{}; const DWORD* pixels{};
    int stride{},rows{}; POINT origin{};
public:
    LONG width{},height{}; bool printed{};
    explicit Stage19Frame(HWND window,HWND child=nullptr,bool fullWindow=false,UINT fullFlags=0) {
        if(!child) child=window;
        RECT area{},outer{};
        if(fullWindow && child==window) {
            GetWindowRect(window,&outer);
            outer={0,0,outer.right-outer.left,outer.bottom-outer.top}; area=outer;
        } else {
            GetClientRect(window,&outer); GetClientRect(child,&area);
        }
        stride=outer.right; rows=outer.bottom; width=area.right; height=area.bottom;
        if(window!=child) MapWindowPoints(child,window,&origin,1);
        if(!dc || stride<=0 || rows<=0 || width<=0 || height<=0 ||
           origin.x<0 || origin.y<0 || origin.x+width>stride || origin.y+height>rows) return;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=stride;
        info.bmiHeader.biHeight=-rows; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void* data=nullptr;
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        if(!bitmap || !data) return;
        pixels=static_cast<const DWORD*>(data); old=SelectObject(dc,bitmap);
        printed=PrintWindow(window,dc,fullWindow?fullFlags:PW_CLIENTONLY)!=FALSE;
        GdiFlush();
    }
    ~Stage19Frame() { if(old) SelectObject(dc,old); if(bitmap) DeleteObject(bitmap); if(dc) DeleteDC(dc); }
    Stage19Frame(const Stage19Frame&)=delete;
    COLORREF pixel(int x,int y) const {
        if(!printed || x<0 || y<0 || x>=width || y>=height) return CLR_INVALID;
        auto value=pixels[static_cast<size_t>(origin.y+y)*stride+origin.x+x];
        return RGB((value>>16)&255,(value>>8)&255,value&255);
    }
    size_t ink(RECT rect,COLORREF color,int tolerance=0) const {
        size_t count=0;
        for(int y=rect.top;y<rect.bottom;++y) for(int x=rect.left;x<rect.right;++x) {
            auto p=pixel(x,y);
            if(p!=CLR_INVALID && std::abs(GetRValue(p)-GetRValue(color))<=tolerance &&
               std::abs(GetGValue(p)-GetGValue(color))<=tolerance &&
               std::abs(GetBValue(p)-GetBValue(color))<=tolerance) ++count;
        }
        return count;
    }
    bool focusEdge(const RECT& rect,COLORREF ink) const {
        if(rect.right-rect.left<10 || rect.bottom-rect.top<4) return false;
        // Flat color over the entire top and bottom edge, not merely
        // a few accent pixels in the text or an alternating XOR line.
        for(int x=rect.left+1;x<rect.right-1;++x)
            if(pixel(x,rect.top)!=ink || pixel(x,rect.bottom-1)!=ink) return false;
        return true;
    }
};
