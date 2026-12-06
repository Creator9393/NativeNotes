#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "ThemePalette.h"
#include "../resources/TabStrings.h"
#include <array>
#include <cmath>
#include <cstdio>

namespace {
constexpr int radius=10, side=radius*2+1;
struct PinSample {
    COLORREF ink=CLR_INVALID,background=CLR_INVALID;
    std::array<bool,side*side> pixels{};
    bool at(int x,int y) const { return pixels[(y+radius)*side+x+radius]; }
};
double luminance(COLORREF rgb) {
    auto linear=[](double s) { s/=255.0; return s<=0.04045?s/12.92:std::pow((s+0.055)/1.055,2.4); };
    return 0.2126*linear(GetRValue(rgb))+0.7152*linear(GetGValue(rgb))+0.0722*linear(GetBValue(rgb));
}
double contrast(COLORREF first,COLORREF second) {
    const auto a=luminance(first),b=luminance(second);
    return ((std::max)(a,b)+0.05)/((std::min)(a,b)+0.05);
}
bool samplePin(bool selected,bool pinned,PinSample& sample) {
    // Render the production tab painter into a memory bitmap, not the desktop.
    const RECT box{0,0,200,30};
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=CreateBitmap(box.right,box.bottom,1,32,nullptr);
    if(!dc || !bitmap) { if(dc) DeleteDC(dc); if(bitmap) DeleteObject(bitmap); return false; }
    const auto previous=SelectObject(dc,bitmap);
    documents[0].pinned=pinned;
    tabHover=-1;
    paintTabItem(dc,box,0,selected);
    sample.background=GetPixel(dc,box.right-3,5);
    bool valid=sample.background!=CLR_INVALID;
    int count=0;
    const int x=box.right-37,y=(box.top+box.bottom)/2;
    for(int dy=-radius;dy<=radius;++dy) for(int dx=-radius;dx<=radius;++dx) {
        const auto color=GetPixel(dc,x+dx,y+dy);
        if(color==sample.background) continue;
        if(sample.ink==CLR_INVALID) sample.ink=color;
        if(color!=sample.ink || color==CLR_INVALID) valid=false;
        sample.pixels[(dy+radius)*side+dx+radius]=true;
        ++count;
    }
    SelectObject(dc,previous); DeleteObject(bitmap); DeleteDC(dc);
    return valid && sample.ink!=CLR_INVALID && count>=20;
}
bool validShapes(const PinSample& upright,const PinSample& diagonal) {
    size_t difference=0;
    for(size_t i=0;i<upright.pixels.size();++i) if(upright.pixels[i]!=diagonal.pixels[i]) ++difference;
    // The needle of the unpinned shape is vertical; the pinned needle leans lower-left.
    return difference>=20 && upright.at(0,5) && !upright.at(-4,4) &&
        !diagonal.at(0,5) && diagonal.at(-4,4) &&
        upright.at(-3,-6) && upright.at(3,-6) &&
        diagonal.at(2,-7) && diagonal.at(6,-3);
}
TTTOOLINFOW toolInfo() {
    TTTOOLINFOW tool{};
    tool.cbSize=TTTOOLINFOW_V2_SIZE;
    tool.hwnd=tabs; tool.uId=IDS_TAB_PIN_ACTION;
    return tool;
}
bool hasPinTip() {
    auto tool=toolInfo();
    wchar_t text[128]{};
    tool.lpszText=text;
    return SendMessageW(findTips,TTM_GETTOOLINFOW,0,reinterpret_cast<LPARAM>(&tool))!=FALSE;
}
POINT pinPoint(int index) {
    RECT item{}; TabCtrl_GetItemRect(tabs,index,&item);
    return {item.right-37,(item.top+item.bottom)/2};
}
void sendTabMessage(UINT message,POINT p) {
    SendMessageW(tabs,message,0,MAKELPARAM(p.x,p.y));
}
bool pinTipMatches(int index,UINT expectedId,bool move=true) {
    const auto p=pinPoint(index);
    if(move) sendTabMessage(WM_MOUSEMOVE,p);
    auto tool=toolInfo();
    wchar_t actual[128]{},expected[128]{};
    tool.lpszText=actual;
    if(!SendMessageW(findTips,TTM_GETTOOLINFOW,0,reinterpret_cast<LPARAM>(&tool)) ||
       !PtInRect(&tool.rect,p)) {
        std::printf("pin tooltip tool missing or wrong bounds: index=%d x=%ld y=%ld tools=%lld rect=%ld,%ld,%ld,%ld\n",
            index,p.x,p.y,static_cast<long long>(SendMessageW(findTips,TTM_GETTOOLCOUNT,0,0)),
            tool.rect.left,tool.rect.top,tool.rect.right,tool.rect.bottom);
        return false;
    }
    tool.lpszText=actual;
    SendMessageW(findTips,TTM_GETTEXTW,std::size(actual),reinterpret_cast<LPARAM>(&tool));
    if(!LoadStringW(GetModuleHandleW(nullptr),expectedId,expected,static_cast<int>(std::size(expected)))) return false;
    if(wcscmp(actual,expected)==0) return true;
    std::printf("tooltip expected %s, actual %s\n",utf8(expected).c_str(),utf8(actual).c_str());
    return false;
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance;
    wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto h=CreateWindowExW(0,wc.lpszClassName,L"Pin test",WS_OVERLAPPEDWINDOW,0,0,850,600,nullptr,nullptr,instance,nullptr);
    if(!h || documents.empty() || !findTips) return 2;
    struct Cleanup { HWND h; ~Cleanup(){if(IsWindow(h)) DestroyWindow(h);} } cleanup{h};
    double minimumState=100,minimumPinned=100,minimumUnpinned=100;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        themePreset=static_cast<ThemePreset>(preset); dark=night;
        for(bool selected:{false,true}) {
            PinSample upright,diagonal;
            if(!samplePin(selected,false,upright) || !samplePin(selected,true,diagonal) ||
               upright.background!=diagonal.background || !validShapes(upright,diagonal)) {
                std::printf("shape failed theme=%d dark=%d selected=%d\n",preset,night,selected);
                return 3;
            }
            const double states=contrast(upright.ink,diagonal.ink);
            const double muted=contrast(upright.ink,upright.background);
            const double accent=contrast(diagonal.ink,diagonal.background);
            minimumState=(std::min)(minimumState,states);
            minimumUnpinned=(std::min)(minimumUnpinned,muted);
            minimumPinned=(std::min)(minimumPinned,accent);
            if(states<1.5 || muted<3.5 || accent<3.5 || accent<=muted) {
                std::printf("contrast failed theme=%d dark=%d selected=%d: %.3f, %.3f, %.3f\n",
                    preset,night,selected,states,muted,accent);
                return 4;
            }
        }
    }
    std::printf("12 themes x 2 tab backgrounds: state=%.3f, muted/bg=%.3f, pinned/bg=%.3f (minimum)\n",
        minimumState,minimumUnpinned,minimumPinned);
    themePreset=ThemePreset::Default; dark=false;
    documents[0].pinned=false;
    const auto first=pinPoint(0);
    if(tabPinHit(tabs,first.x,first.y)!=0) {
        std::printf("pin hit failed: x=%ld y=%ld hit=%d\n",first.x,first.y,tabPinHit(tabs,first.x,first.y));
        return 5;
    }
    if(!pinTipMatches(0,IDS_TAB_PIN_ACTION)) return 5;
    auto click=[&](POINT p) {
        sendTabMessage(WM_LBUTTONDOWN,p); sendTabMessage(WM_LBUTTONUP,p);
    };
    click(first);
    if(!documents[0].pinned || !pinTipMatches(0,IDS_TAB_PIN_STATE,false)) return 6;
    click(first);
    if(documents[0].pinned || !pinTipMatches(0,IDS_TAB_PIN_ACTION,false)) return 7;
    RECT tab{}; TabCtrl_GetItemRect(tabs,0,&tab);
    sendTabMessage(WM_MOUSEMOVE,{tab.left+10,first.y});
    if(hasPinTip()) return 8;
    if(!pinTipMatches(0,IDS_TAB_PIN_ACTION)) return 9;
    SendMessageW(tabs,WM_MOUSELEAVE,0,0);
    if(hasPinTip()) return 10;
    newDocument(L"Another note.md");
    const auto secondEdit=documents[1].edit;
    if(!pinTipMatches(1,IDS_TAB_PIN_ACTION)) return 11;
    click(pinPoint(1));
    if(documents[0].edit!=secondEdit || !documents[0].pinned || active!=0 ||
       !pinTipMatches(0,IDS_TAB_PIN_STATE) || !pinTipMatches(1,IDS_TAB_PIN_ACTION)) return 12;
    SendMessageW(tabs,WM_MOUSELEAVE,0,0);
    if(hasPinTip()) return 13;
    std::puts("Pin shape, contrast, tooltips, pin/unpin and reordered tab state passed");
    return 0;
}
