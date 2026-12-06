#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "UiLanguage.h"
#include "UiTextLayout.h"
#include "AppState.h"
#include "ScreenLayout.h"
#include "VaultSearch.h"
#include "BacklinkPanel.h"
#include "StatusBar.h"
#include "Toolbar.h"
#include "ThemePalette.h"
#include "WindowMessageHandlers.h"
#include "../resources/MenuUiStrings.h"
#include "../resources/DocumentUiStrings.h"
#include "../resources/WikiStrings.h"
#include "../resources/SplitStrings.h"
#include "../resources/GraphStrings.h"
#include "../resources/VaultIndexStrings.h"
#include <windows.h>
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <cstdio>
#include <string>
#include <vector>

namespace {
int currentDpi{};
DisplayLanguage currentLanguage{};
int geometryCases{},paintCases{},tipMeasurements{};

int width(RECT r) { return r.right-r.left; }
int height(RECT r) { return r.bottom-r.top; }
int scale(int value) { return uiLayout::scale(value,currentDpi); }
bool fail(const char* part) {
    std::printf("%s, language=%s, logical DPI=%d\n",part,
        currentLanguage==DisplayLanguage::English?"English":"Korean",currentDpi);
    return false;
}
bool inside(RECT r,RECT area) {
    return width(r)>0 && height(r)>0 && r.left>=area.left && r.right<=area.right &&
           r.top>=area.top && r.bottom<=area.bottom;
}
bool separate(const std::vector<RECT>& controls) {
    for(size_t i=0;i<controls.size();++i) {
        if(IsRectEmpty(&controls[i])) return false;
        for(size_t j=i+1;j<controls.size();++j) {
            RECT overlap{};
            if(IntersectRect(&overlap,&controls[i],&controls[j])) return false;
        }
    }
    return true;
}
bool textFits(HDC dc,HFONT font,const wchar_t* label,RECT rect,bool wrap=false,UINT flags=DT_NOPREFIX) {
    auto extent=uiLayout::measure(dc,font,label,wrap?width(rect):0,flags);
    return width(rect)>=extent.cx && height(rect)>=extent.cy;
}

struct Ink {
    size_t count{};
    RECT bounds{};
};
struct Dib {
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ old{};
    std::uint32_t* pixels{};
    int w{},h{};
    Dib(int wValue,int hValue):w(wValue),h(hValue) {
        dc=CreateCompatibleDC(nullptr);
        if(!dc || w<1 || h<1) return;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=w;
        info.bmiHeader.biHeight=-h;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        void* data=nullptr;
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        if(!bitmap || !data) return;
        pixels=static_cast<std::uint32_t*>(data);
        old=SelectObject(dc,bitmap);
        // The test draws directly into this memory surface, never captures a window or screen.
        IntersectClipRect(dc,0,0,w,h);
    }
    ~Dib() {
        if(old) SelectObject(dc,old);
        if(bitmap) DeleteObject(bitmap);
        if(dc) DeleteDC(dc);
    }
    explicit operator bool() const { return pixels && old && old!=HGDI_ERROR; }
    Ink ink(RECT area,std::uint32_t background) const {
        Ink result{};
        result.bounds={w,h,0,0};
        for(int y=std::max(0,static_cast<int>(area.top));y<std::min(h,static_cast<int>(area.bottom));++y)
            for(int x=std::max(0,static_cast<int>(area.left));x<std::min(w,static_cast<int>(area.right));++x) {
                const auto value=pixels[static_cast<size_t>(y)*w+x]&0x00ffffff;
                if(value==background) continue;
                ++result.count;
                result.bounds.left=std::min(result.bounds.left,static_cast<LONG>(x));
                result.bounds.right=std::max(result.bounds.right,static_cast<LONG>(x+1));
                result.bounds.top=std::min(result.bounds.top,static_cast<LONG>(y));
                result.bounds.bottom=std::max(result.bounds.bottom,static_cast<LONG>(y+1));
            }
        return result;
    }
    std::uint32_t background(int x=0,int y=0) const { return pixels[static_cast<size_t>(y)*w+x]&0x00ffffff; }
};
bool sameInk(const Ink& actual,const Ink& reference,bool compareWidth) {
    // Count and height catch missing, elided, and vertically clipped glyphs. The
    // bounds of a two-part menu label can grow with shortcut alignment; only
    // single text runs have matching widths. Allow at most one pixel of rounding
    // in bounds and a small ClearType rasterization difference.
    const auto delta=actual.count>reference.count?actual.count-reference.count:reference.count-actual.count;
    return actual.count && reference.count && delta<=std::max<size_t>(2,reference.count/50) &&
           std::abs(height(actual.bounds)-height(reference.bounds))<=1 &&
           (!compareWidth || std::abs(width(actual.bounds)-width(reference.bounds))<=1);
}

struct NativeControls {
    HWND owner{};
    NativeControls() {
        owner=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    }
    ~NativeControls() {
        if(owner) DestroyWindow(owner);
        findPreviousButton=findButton=findCaseButton=findWordButton=findRegexButton=findCloseButton=replaceButton=replaceAllButton=nullptr;
        vaultBackButton=vaultCancelButton=vaultCaseButton=vaultWordButton=vaultRegexButton=nullptr;
        statusBar=nullptr; mainWindow=nullptr; rightPanelOpen=false;
    }
    HWND child(const wchar_t* kind,const wchar_t* text,DWORD style=0) const {
        return CreateWindowExW(0,kind,text,WS_CHILD|style,0,0,1,1,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    }
    bool buttons() const {
        findPreviousButton=child(L"BUTTON",tr(IDS_MUI_FIND_PREVIOUS_BUTTON),BS_OWNERDRAW);
        findButton=child(L"BUTTON",tr(IDS_MUI_FIND_NEXT_BUTTON),BS_OWNERDRAW);
        findCaseButton=child(L"BUTTON",L"Aa",BS_OWNERDRAW);
        findWordButton=child(L"BUTTON",tr(IDS_MUI_FIND_WORD_BUTTON),BS_OWNERDRAW);
        findRegexButton=child(L"BUTTON",L".*",BS_OWNERDRAW);
        findCloseButton=child(L"BUTTON",L"×",BS_OWNERDRAW);
        replaceButton=child(L"BUTTON",tr(IDS_MUI_REPLACE_BUTTON),BS_OWNERDRAW);
        replaceAllButton=child(L"BUTTON",tr(IDS_MUI_REPLACE_ALL_BUTTON),BS_OWNERDRAW);
        vaultBackButton=child(L"BUTTON",tr(IDS_DOC_SEARCH_BACK_TO_VAULT),BS_OWNERDRAW);
        vaultCancelButton=child(L"BUTTON",tr(IDS_DOC_CANCEL),BS_OWNERDRAW);
        vaultCaseButton=child(L"BUTTON",tr(IDS_DOC_SEARCH_CASE),BS_OWNERDRAW);
        vaultWordButton=child(L"BUTTON",tr(IDS_DOC_SEARCH_WORD),BS_OWNERDRAW);
        vaultRegexButton=child(L"BUTTON",tr(IDS_DOC_SEARCH_REGEX),BS_OWNERDRAW);
        for(auto button:{findPreviousButton,findButton,findCaseButton,findWordButton,findRegexButton,
                         findCloseButton,replaceButton,replaceAllButton,vaultBackButton,vaultCancelButton,
                         vaultCaseButton,vaultWordButton,vaultRegexButton}) if(!button) return false;
        return true;
    }
};
Ink renderItem(HWND owner,DRAWITEMSTRUCT item,int w,int h) {
    Dib surface(w,h);
    if(!surface) return {};
    item.hDC=surface.dc;
    item.rcItem={0,0,w,h};
    if(handleWindowPaintMessage(owner,WM_DRAWITEM,0,reinterpret_cast<LPARAM>(&item))!=TRUE) return {};
    GdiFlush();
    return surface.ink(item.rcItem,surface.background());
}
bool buttonPaint(HWND owner,HWND button,RECT box) {
    DRAWITEMSTRUCT item{};
    item.CtlType=ODT_BUTTON;
    item.hwndItem=button;
    const auto ink=renderItem(owner,item,width(box),height(box));
    const auto reference=renderItem(owner,item,width(box)+scale(80),height(box)+scale(32));
    if(!sameInk(ink,reference,true)) {
        std::printf("Button %ls: ink %zu/%zu, bounds %dx%d/%dx%d, box %dx%d\n",
            uiLayout::windowText(button).c_str(),ink.count,reference.count,width(ink.bounds),height(ink.bounds),
            width(reference.bounds),height(reference.bounds),width(box),height(box));
        return fail("Button offscreen paint clipped");
    }
    ++paintCases;
    return true;
}
bool checkFind(HDC dc,HWND owner,int clientLogical,int sideLogical,bool replacing,const wchar_t* count) {
    const int client=scale(clientLogical),side=scale(sideLogical),top=scale(72);
    const auto r=measureDocumentFindBar(dc,uiFont,currentDpi,client,side,top,replacing,count);
    if(r.height<=0 || !inside(r.input,r.frame) || !inside(r.count,r.frame) ||
       !separate({r.input,r.count}) || !textFits(dc,uiFont,count,r.count))
        return fail("Find input/count frame");
    const RECT area{side,top-scale(2),client,top+r.height};
    std::vector<RECT> boxes{r.frame,r.previous,r.next,r.matchCase,r.word,r.regex,r.close};
    struct Button { HWND hwnd; RECT box; };
    std::vector<Button> buttons{{findPreviousButton,r.previous},{findButton,r.next},{findCaseButton,r.matchCase},
                                {findWordButton,r.word},{findRegexButton,r.regex},{findCloseButton,r.close}};
    if(replacing) {
        boxes.insert(boxes.end(),{r.replaceFrame,r.replaceOne,r.replaceAll});
        buttons.insert(buttons.end(),{{replaceButton,r.replaceOne},{replaceAllButton,r.replaceAll}});
        if(!inside(r.replaceInput,r.replaceFrame)) return fail("Replace input frame");
    }
    for(const auto box:boxes) if(!inside(box,area)) return fail("Find controls outside allocated area");
    if(!separate(boxes)) return fail("Find controls overlapping");
    // At standard wide layouts the fixed cue fits as well. Narrow windows
    // may shorten the hint so the counter and usable input remain available.
    if(clientLogical>=1000 && width(r.input)<uiLayout::measure(dc,uiFont,tr(IDS_MUI_FIND_CUE)).cx)
        return fail("Find input cue fit");
    for(const auto& button:buttons)
        if(!textFits(dc,uiFont,uiLayout::windowText(button.hwnd).c_str(),button.box) ||
           !buttonPaint(owner,button.hwnd,button.box)) return fail("Find button label fit");
    ++geometryCases;
    return true;
}
bool checkVault(HDC dc,HWND owner,int sideLogical) {
    const int requested=scale(sideLogical);
    const int treeHeight=scale(500);
    const auto initial=measureVaultSearchHeader(dc,uiFont,currentDpi,requested,treeHeight,L"");
    const int side=std::max(requested,initial.minimumWidth);
    if(side<=0) return fail("Vault search minimum width");
    if(side-scale(30)<uiLayout::measure(dc,uiFont,tr(IDS_DOC_SEARCH_VAULT_PLACEHOLDER)).cx)
        return fail("Vault filter cue fit");
    const std::array<std::wstring,6> statuses{
        uiText(IDS_DOC_SEARCH_ENTER_TERM), uiText(IDS_DOC_SEARCH_NEED_VAULT), uiText(IDS_DOC_SEARCH_REGEX_ERROR),
        uiText(IDS_VAULT_ROOT_UNSAFE),
        uiFormat(IDS_DOC_SEARCH_PROGRESS,{L"12,345",L"Fixture vault"}),
        uiFormat(IDS_DOC_SEARCH_COUNT,{L"1,000",L"12,345"})+uiText(IDS_DOC_SEARCH_LIMIT_SUFFIX)
    };
    for(const auto& text:statuses) {
        const auto r=measureVaultSearchHeader(dc,uiFont,currentDpi,side,treeHeight,text.c_str());
        const std::array<std::pair<HWND,RECT>,5> controls{
            std::pair{vaultBackButton,r.back},std::pair{vaultCancelButton,r.cancel},std::pair{vaultCaseButton,r.matchCase},
            std::pair{vaultWordButton,r.word},std::pair{vaultRegexButton,r.regex}
        };
        std::vector<RECT> boxes{r.status,r.results};
        for(const auto& c:controls) {
            boxes.push_back(c.second);
            if(!textFits(dc,uiFont,uiLayout::windowText(c.first).c_str(),c.second,false,0) ||
               !buttonPaint(owner,c.first,c.second)) return fail("Vault search button label fit");
        }
        RECT status=r.status;
        InflateRect(&status,0,-scale(3));
        if(!textFits(dc,uiFont,text.c_str(),status,true)) {
            const auto extent=uiLayout::measure(dc,uiFont,text.c_str(),width(status));
            std::printf("Vault status index=%td: requested=%d, effective=%d, status=%dx%d, extent=%ldx%ld\n",
                        &text-statuses.data(),requested,side,width(status),height(status),extent.cx,extent.cy);
            return fail("Vault search status wraps outside its rectangle");
        }
        for(const auto box:boxes) if(!inside(box,{0,0,side,treeHeight+scale(200)}))
            return fail("Vault search controls outside allocated area");
        if(!separate(boxes)) return fail("Vault search controls overlapping");
        ++geometryCases;
    }
    return true;
}
bool checkTabs(HDC dc,int sideLogical) {
    const int minimum=rightPanelTabMinimumWidth(dc,uiBoldFont,currentDpi);
    if(minimum<=0) return fail("Right panel tab minimum width");
    const int gutter=scale(12);
    const int panelWidth=std::max(scale(sideLogical),minimum+gutter);
    // Native fixed-width tabs are placed in multiple rows when the panel
    // doesn't have room for three minimum-width columns.
    const int columns=std::clamp((panelWidth-gutter)/minimum,1,3);
    const RECT cell{0,0,(panelWidth-gutter)/columns,scale(34)};
    for(const auto id:{IDS_BACKLINKS,IDS_OUTLINE,IDS_GRAPH}) {
        if(!textFits(dc,uiBoldFont,tr(id),cell) || !textFits(dc,uiFont,tr(id),cell) ||
           minimum<uiLayout::measure(dc,uiBoldFont,tr(id)).cx+scale(16)) return fail("Right panel tab label fit");
    }
    ++geometryCases;
    return true;
}
Ink renderTabInk(HWND tabs,int id,int w,int h,RECT visible) {
    Dib surface(w,h);
    if(!surface) return {};
    DRAWITEMSTRUCT item{};
    item.hwndItem=tabs; item.itemID=id; item.hDC=surface.dc;
    item.rcItem={0,0,w,h};
    if(!handleBacklinkDraw(item)) return {};
    GdiFlush();
    // The selected tab has a full-width accent underline. It is not glyph ink.
    if(TabCtrl_GetCurSel(tabs)==id) visible.bottom=std::min(visible.bottom,static_cast<LONG>(h-2));
    return surface.ink(visible,surface.background());
}
bool checkNativeTabs(HDC dc,HWND owner,bool narrow) {
    // Use the real panel creation and layout path on an isolated hidden parent.
    // An empty vault/session prevents file discovery and preferences writes.
    mainWindow=owner;
    rootFolder.clear(); sessionPath.clear();
    rightPanelOpen=true; rightPanelTab=RightPanelTab::Backlinks; focusMode=false;
    const int preferred=rightPanelPreferredWidth(owner);
    const auto hostDpi=uiLayout::dpi(owner);
    const int minimum=rightPanelTabMinimumWidth(dc,uiBoldFont,hostDpi);
    const int gutter=uiLayout::scale(12,hostDpi);
    const int target=narrow?std::max(minimum+gutter,std::min(scale(160),preferred-gutter)):
                            std::max(scale(240),preferred);
    backlinkPanelWidth=target;
    // layoutBacklinks reserves 128 pixels of editor + its 4-pixel splitter.
    const int used=layoutBacklinks(target+128+4,0,0,scale(540));
    HWND tabs=GetDlgItem(owner,ID_RIGHT_PANEL_TABS);
    if(!tabs || used!=target+4) return fail("Native right panel initialization");
    SendMessageW(tabs,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),FALSE);
    // Reselecting all three tabs tests the bold selected label and native
    // multiline row reordering without relying on clicks or screen input.
    const UINT labels[]{IDS_BACKLINKS,IDS_OUTLINE,IDS_GRAPH};
    for(int selected=0;selected<3;++selected) {
        TabCtrl_SetCurSel(tabs,selected);
        RECT client{};
        GetClientRect(tabs,&client);
        const int rows=TabCtrl_GetRowCount(tabs);
        if((narrow && rows<2) || (!narrow && rows!=1)) {
            std::printf("Native tab rows %d, target width %d, preferred %d, host dpi %d, tab min %d, client %dx%d\n",
                        rows,target,preferred,hostDpi,minimum,width(client),height(client));
            for(int i=0;i<3;++i) {
                RECT t{}; TabCtrl_GetItemRect(tabs,i,&t);
                std::printf("tab %d rect %ld,%ld-%ld,%ld (%dx%d)\n",i,t.left,t.top,t.right,t.bottom,width(t),height(t));
            }
            return fail("Native tab rows");
        }
        std::vector<RECT> labelBounds;
        for(int i=0;i<3;++i) {
            RECT original{},visible{};
            if(!TabCtrl_GetItemRect(tabs,i,&original) || !IntersectRect(&visible,&original,&client) ||
               !textFits(dc,i==selected?uiBoldFont:uiFont,tr(labels[i]),visible))
                return fail("Native tab label visible area");
            OffsetRect(&visible,-original.left,-original.top);
            const int w=width(original),h=height(original);
            const auto actual=renderTabInk(tabs,i,w,h,visible);
            const int rw=w+scale(80),rh=h+scale(32);
            const auto reference=renderTabInk(tabs,i,rw,rh,{0,0,rw,rh});
            if(!sameInk(actual,reference,true)) {
                std::printf("Native tab %ls: ink %zu/%zu, client %dx%d, cell %dx%d, selected %d\n",
                            tr(labels[i]),actual.count,reference.count,width(client),height(client),w,h,selected);
                return fail("Native tab offscreen paint clipped");
            }
            auto bounds=actual.bounds;
            OffsetRect(&bounds,original.left,original.top);
            if(!inside(bounds,client)) return fail("Native tab ink outside client");
            labelBounds.push_back(bounds);
            ++paintCases;
        }
        if(!separate(labelBounds)) return fail("Native tab label ink overlapping");
        ++geometryCases;
    }
    return true;
}
bool checkMenu(HWND owner,UINT id,bool top) {
    std::wstring label=tr(id);
    if(top) topMenuLabels.push_back(&label);
    MEASUREITEMSTRUCT geometry{};
    geometry.CtlType=ODT_MENU;
    geometry.itemData=reinterpret_cast<ULONG_PTR>(&label);
    const auto measured=handleWindowPaintMessage(owner,WM_MEASUREITEM,0,reinterpret_cast<LPARAM>(&geometry));
    DRAWITEMSTRUCT item{};
    item.CtlType=ODT_MENU;
    item.itemData=geometry.itemData;
    item.itemState=top?0:ODS_CHECKED;
    const auto actual=renderItem(owner,item,geometry.itemWidth,geometry.itemHeight);
    const auto reference=renderItem(owner,item,geometry.itemWidth+scale(80),geometry.itemHeight+scale(32));
    if(top) topMenuLabels.pop_back();
    if(measured!=TRUE || !sameInk(actual,reference,label.find(L'\t')==std::wstring::npos)) {
        std::printf("Menu %ls: ink %zu/%zu, rect %ux%u\n",label.c_str(),actual.count,reference.count,
                    geometry.itemWidth,geometry.itemHeight);
        return fail("Menu offscreen paint clipped");
    }
    ++paintCases;
    return true;
}
std::array<std::wstring,6> testStatusFields() {
    return {uiFormat(IDS_MUI_STATUS_POSITION,{L"123456",L"789"}), uiFormat(IDS_MUI_STATUS_CHARACTER_COUNT,{L"9,999,999"}),
            uiText(IDS_MUI_SYNTAX_PLAIN),uiText(IDS_DOC_ENC_UTF8_BOM),L"CRLF",L"150%"};
}
bool checkStatusGeometry(HDC dc,int clientLogical) {
    const auto fields=testStatusFields();
    const RECT area{0,0,scale(clientLogical),scale(28)};
    const auto r=measureStatusBarText(dc,uiFont,currentDpi,area,fields);
    std::vector<RECT> boxes;
    if(!IsRectEmpty(&r.text)) boxes.push_back(r.text);
    int visible=0;
    bool reachedHidden=false;
    for(int i=static_cast<int>(fields.size())-1;i>=0;--i) {
        if(IsRectEmpty(&r.fields[i])) { reachedHidden=true; continue; }
        if(reachedHidden || !textFits(dc,uiFont,fields[i].c_str(),r.fields[i])) return fail("Status field fit");
        boxes.push_back(r.fields[i]);
        ++visible;
    }
    for(auto box:boxes) if(!inside(box,area)) return fail("Status field outside bounds");
    if(!separate(boxes) || visible<1 || (clientLogical>=1000 && visible!=6)) return fail("Status field geometry");
    ++geometryCases;
    return true;
}
bool checkStatusPaint(HWND owner) {
    statusFields=testStatusFields();
    statusText.clear(); // Test ink of fixed status values, not the intentionally ellipsized file path.
    const int w=scale(1000),h=scale(28);
    statusBar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,w,h,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!statusBar) return fail("Hidden status control creation");
    Dib actual(w,h);
    if(!actual) return fail("Status DIB creation");
    statusPaintProc(statusBar,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(actual.dc),PRF_CLIENT,0,0);
    GdiFlush();
    // The paint proc uses the host's window DPI, but the font and requested
    // size are scaled by our independent test case. No monitor DPI is changed.
    const int hostDpi=uiLayout::dpi(statusBar);
    const auto measured=measureStatusBarText(actual.dc,uiFont,hostDpi,{0,0,w,h},statusFields);
    for(size_t i=0;i<statusFields.size();++i) {
        const auto rect=measured.fields[i];
        if(IsRectEmpty(&rect)) return fail("Status field missing in wide bar");
        const int rw=width(rect)+scale(80),rh=height(rect)+scale(32);
        Dib reference(rw,rh);
        if(!reference) return fail("Status reference DIB creation");
        RECT refBox{0,0,rw,rh};
        const auto bg=themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark);
        HBRUSH brush=CreateSolidBrush(bg);
        FillRect(reference.dc,&refBox,brush);
        DeleteObject(brush);
        SetBkMode(reference.dc,TRANSPARENT);
        SetTextColor(reference.dc,themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark));
        auto oldFont=SelectObject(reference.dc,uiFont);
        DrawTextW(reference.dc,statusFields[i].c_str(),-1,&refBox,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        SelectObject(reference.dc,oldFont);
        GdiFlush();
        RECT textArea=rect; ++textArea.top; // Omit the production top border.
        if(!sameInk(actual.ink(textArea,actual.background(0,1)),reference.ink(refBox,reference.background()),true))
            return fail("Status offscreen field paint clipped");
        ++paintCases;
    }
    DestroyWindow(statusBar); statusBar=nullptr;
    return true;
}

bool checkTooltips(HDC dc,HWND owner) {
    HWND tips=CreateWindowExW(0,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,
                             0,0,1,1,owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!tips) return fail("Hidden tooltip creation");
    struct Cleanup { HWND window; ~Cleanup() { DestroyWindow(window); } } cleanup{tips};
    const bool savedDark=dark,savedWrap=editorWrap,savedWhitespace=showWhitespace,savedEnds=showLineEnds,savedPanel=rightPanelOpen;
    struct Restore {
        bool darkMode,wrap,white,ends,panel;
        ~Restore() { dark=darkMode; editorWrap=wrap; showWhitespace=white; showLineEnds=ends; rightPanelOpen=panel; }
    } restore{savedDark,savedWrap,savedWhitespace,savedEnds,savedPanel};
    SendMessageW(tips,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),FALSE);
    const int maxTipWidth=scale(400);
    SendMessageW(tips,TTM_SETMAXTIPWIDTH,0,maxTipWidth);
    if(SendMessageW(tips,TTM_GETMAXTIPWIDTH,0,0)!=maxTipWidth) return fail("Hidden tooltip max width");
    for(bool state:{false,true}) {
        dark=editorWrap=showWhitespace=showLineEnds=rightPanelOpen=state;
        for(int index=0;index<toolbarButtonCount;++index) {
            const auto label=toolbarButtonTip(index);
            TTTOOLINFOW tool{};
            tool.cbSize=TTTOOLINFOW_V2_SIZE;
            tool.hwnd=owner; tool.uId=static_cast<UINT_PTR>(index+1);
            tool.rect={0,0,1,1}; tool.lpszText=const_cast<LPWSTR>(label);
            if(!label || !*label || !SendMessageW(tips,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool)))
                return fail("Toolbar tooltip registration");
            // TTM_GETBUBBLESIZE is unsafe for an inactive control on this
            // platform. Don't activate a tooltip on the desktop: validate its
            // registered text against the actual configured max width instead.
            if(SendMessageW(tips,TTM_GETTOOLCOUNT,0,0)!=1) return fail("Toolbar tooltip tool count");
            const auto expected=uiLayout::measure(dc,uiFont,label,maxTipWidth);
            if(expected.cx>maxTipWidth || expected.cy<=0) return fail("Toolbar tooltip wrapping");
            ++tipMeasurements;
            SendMessageW(tips,TTM_DELTOOLW,0,reinterpret_cast<LPARAM>(&tool));
            ++geometryCases;
        }
    }
    return true;
}
struct SyntheticFonts {
    HFONT normal{},bold{};
    SyntheticFonts(int dpi) {
        auto makeFont=[&](int weight) {
            return CreateFontW(-uiLayout::scale(16,dpi),0,0,0,weight,FALSE,FALSE,FALSE,
                DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        };
        normal=makeFont(FW_NORMAL); bold=makeFont(FW_SEMIBOLD);
        uiFont=normal; uiBoldFont=bold;
    }
    ~SyntheticFonts() {
        uiFont=uiBoldFont=nullptr;
        if(normal) DeleteObject(normal);
        if(bold) DeleteObject(bold);
    }
};
}
int main() {
    setvbuf(stdout,nullptr,_IONBF,0);
    INITCOMMONCONTROLSEX controlsInfo{sizeof(controlsInfo),ICC_WIN95_CLASSES};
    if(!InitCommonControlsEx(&controlsInfo)) return 1;
    setActiveDisplayLanguage(DisplayLanguage::Korean);
    themePreset=ThemePreset::Default;
    dark=false; findCase=findWord=findRegex=false;
    for(auto lang:{DisplayLanguage::Korean,DisplayLanguage::English}) {
        currentLanguage=lang; setActiveDisplayLanguage(lang);
        NativeControls controls;
        if(!controls.owner || !controls.buttons()) return 1;
        for(int dpi:{96,120,144}) {
            currentDpi=dpi;
            std::printf("Test language=%s, logical dpi=%d\n",lang==DisplayLanguage::English?"English":"Korean",dpi);
            SyntheticFonts font(dpi);
            Dib measuring(1,1);
            if(!font.normal || !font.bold || !measuring) return 2;
            for(int client:{480,720,1000}) {
            for(int side:{160,240}) {
                    if(!checkFind(measuring.dc,controls.owner,client,side,false,L"999999/999999") ||
                       !checkFind(measuring.dc,controls.owner,client,side,true,tr(IDS_MUI_REGEX_ERROR))) return 3;
                }
                if(!checkStatusGeometry(measuring.dc,client)) return 4;
            }
            for(int side:{160,240}) {
                if(!checkVault(measuring.dc,controls.owner,side) || !checkTabs(measuring.dc,side)) return 5;
            }
            for(auto id:{IDS_MUI_TOP_FILE,IDS_MUI_TOP_EDIT,IDS_MUI_TOP_SEARCH,IDS_MUI_TOP_VIEW,
                         IDS_MUI_TOP_NOTE,IDS_MUI_TOP_SETTINGS,IDS_MUI_TOP_HELP})
                if(!checkMenu(controls.owner,id,true)) return 6;
            for(auto id:{IDS_MUI_TRASH_CURRENT,IDS_MUI_CONTEXT_SHOW_FOLDER,IDS_MUI_FONT_BIGGER,
                         IDS_MUI_VAULT_SEARCH,IDS_MUI_FOLD_ALL,IDS_MUI_CONTEXT_DELETE,IDS_MUI_SAVE_COPY_AS,
                         IDS_MUI_REOPEN_CLOSED,IDS_MUI_WORD_WRAP})
                if(!checkMenu(controls.owner,id,false)) return 7;
            if(!checkStatusPaint(controls.owner)) return 8;
            if(!checkNativeTabs(measuring.dc,controls.owner,true) ||
               !checkNativeTabs(measuring.dc,controls.owner,false)) return 9;
            if(!checkTooltips(measuring.dc,controls.owner)) return 10;
        }
    }
    std::printf("%d geometry cases, %d offscreen actual-painter glyph checks at Korean/English and synthetic 96/120/144 DPI; no screen capture or monitor DPI changes\n",
                geometryCases,paintCases);
    std::printf("%d native registered hidden tooltip texts checked with wrapped font extents (no activation)\n",tipMeasurements);
    return 0;
}
