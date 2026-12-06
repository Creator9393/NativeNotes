#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownEditorLexer.h"
#include "BacklinkPanel.h"
#include "DialogAppearance.h"
#include "MarkdownPreviewInternal.h"
#include "MarkdownTags.h"
#include "TagSearch.h"
#include "ThemePalette.h"
#include <cmath>
#include <cstdio>

namespace {
double linearChannel(BYTE byte) {
    const double value=byte/255.0;
    return value<=0.04045?value/12.92:std::pow((value+0.055)/1.055,2.4);
}
double luminance(COLORREF color) {
    return 0.2126*linearChannel(GetRValue(color))+0.7152*linearChannel(GetGValue(color))+0.0722*linearChannel(GetBValue(color));
}
double contrastRatio(COLORREF a,COLORREF b) {
    const double x=luminance(a), y=luminance(b);
    return ((std::max)(x,y)+0.05)/((std::min)(x,y)+0.05);
}
std::array<double,3> labD65(COLORREF color) {
    const double r=linearChannel(GetRValue(color)), g=linearChannel(GetGValue(color)), b=linearChannel(GetBValue(color));
    auto lab=[](double x) { return x>216.0/24389 ? std::cbrt(x) : (24389.0/27*x+16)/116; };
    const double x=lab((0.4124564*r+0.3575761*g+0.1804375*b)/0.95047);
    const double y=lab(0.2126729*r+0.7151522*g+0.0721750*b);
    const double z=lab((0.0193339*r+0.1191920*g+0.9503041*b)/1.08883);
    return {116*y-16,500*(x-y),200*(y-z)};
}
bool distinguishableLink(COLORREF link,COLORREF body,const char* surface) {
    const auto a=labD65(link), b=labD65(body);
    const double delta=std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]); // CIE76
    const double ratio=contrastRatio(link,body);
    std::printf("Link vs body preset=%d dark=%d %s: deltaE=%.2f ratio=%.2f\n",
                static_cast<int>(themePreset),dark,surface,delta,ratio);
    return delta>=20 || ratio>=1.5;
}
struct Contrast {
    int total{},failed{};
    double minimum=21.0;
    void check(COLORREF text,COLORREF background) {
        double ratio=contrastRatio(text,background);
        minimum=(std::min)(minimum,ratio);
        ++total;
        if(ratio<4.5) {
            ++failed;
            std::printf("Contrast preset=%d dark=%d fg=%06lx bg=%06lx: %.3f\n",
                        static_cast<int>(themePreset),dark,text,background,ratio);
        }
    }
};
struct ClientFrame {
    HWND window{};
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ previous{};
    bool printed{};
    explicit ClientFrame(HWND h):window(h) {
        RECT r{}; GetClientRect(h,&r);
        auto screen=GetDC(h);
        bitmap=CreateCompatibleBitmap(screen,r.right,r.bottom);
        ReleaseDC(h,screen);
        if(!bitmap || !dc) return;
        previous=SelectObject(dc,bitmap);
        printed=PrintWindow(h,dc,PW_CLIENTONLY)!=FALSE;
    }
    ~ClientFrame() {
        if(previous) SelectObject(dc,previous);
        DeleteObject(bitmap); DeleteDC(dc);
    }
    bool pixel(HWND control,int x,int y,COLORREF expected,const char* label) const {
        POINT point{x,y};
        if(control!=window) MapWindowPoints(control,window,&point,1);
        const auto found=GetPixel(dc,point.x,point.y);
        if(printed && found==expected) return true;
        std::printf("%s preset=%d dark=%d got %06lx expected %06lx (print=%d; x=%ld y=%ld)\n",
                    label,static_cast<int>(themePreset),dark,found,expected,printed,point.x,point.y);
        return false;
    }
    bool linkInk(HWND view,const CHARRANGE& range,COLORREF ink) const {
        POINTL from{},to{};
        SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&from),range.cpMin);
        SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&to),range.cpMax);
        POINT origin{}; MapWindowPoints(view,window,&origin,1);
        RECT bounds{}; GetClientRect(view,&bounds);
        if(!printed || from.y!=to.y || to.x<=from.x || to.x>bounds.right) return false;
        for(LONG y=from.y;y<(std::min)(bounds.bottom,from.y+MulDiv(editorFontSize,GetDpiForWindow(view),72));++y)
            for(LONG x=from.x;x<to.x;++x) {
                auto c=GetPixel(dc,origin.x+x,origin.y+y);
                if(abs(GetRValue(c)-GetRValue(ink))<=4 && abs(GetGValue(c)-GetGValue(ink))<=4 &&
                   abs(GetBValue(c)-GetBValue(ink))<=4) return true;
            }
        return false;
    }
    bool badgeFill(HWND view,COLORREF fill) const {
        FINDTEXTEXW search{{0,-1},const_cast<wchar_t*>(L"#test"),{}};
        if(SendMessageW(view,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&search))<0) return false;
        POINTL start{};
        SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&start),search.chrgText.cpMin-1);
        POINT origin{}; MapWindowPoints(view,window,&origin,1);
        for(LONG y=start.y;y<start.y+24;++y)
            if(GetPixel(dc,origin.x+start.x+4,origin.y+y)==fill) return true;
        return false;
    }
};
void checkInk(Contrast& test,const ThemePalette& p) {
    const auto text=themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31));
    const auto link=p.documentLink;
    const auto quote=themeColor(Tone::Quote,dark?RGB(22,22,22):RGB(245,245,245));
    const auto code=themeColor(Tone::Code,dark?RGB(47,47,47):RGB(230,230,230));
    for(auto background:{p.body,quote,code}) test.check(text,background);
    for(auto background:{p.body,quote}) test.check(link,background);
    test.check(tagForeground(dark),tagBackground(dark));
    for(auto background:{dialogInputBackground(dark),dialogBackground(dark),dialogButtonBackground(dark),dialogSelection(dark)})
        test.check(dialogText(dark),background);
    if(themePreset==ThemePreset::Default) return;
    for(auto role:{Tone::Body,Tone::Sidebar,Tone::Selection,Tone::Chrome,Tone::Surface,Tone::Hover,
                   Tone::Quote,Tone::Code,Tone::Tag,Tone::Search}) {
        const auto background=paletteTone(p,dark,role);
        for(auto ink:{Tone::Text,Tone::Muted,Tone::Link,Tone::DocumentLink}) test.check(paletteTone(p,dark,ink),background);
    }
    for(auto role:{Tone::Comment,Tone::String,Tone::Keyword,Tone::Number,Tone::Added,Tone::Removed,Tone::Error})
        for(auto background:{p.body,paletteTone(p,dark,Tone::Surface),p.selection})
            test.check(paletteTone(p,dark,role),background);
}
}
int main() {
    constexpr unsigned expected[5][2][3]={
        {{0xefebf7,0xe4dff0,0xd3c7eb},{0x221e2b,0x1b1823,0x3d3452}},
        {{0xebf0f9,0xdfd8f2,0xc7d6f0},{0x1d2230,0x171b27,0x34405a}},
        {{0xf2ecef,0xe6dce1,0xd9c5ce},{0x2a2226,0x221b1f,0x4a3841}},
        {{0xecf2ee,0xdfe8e2,0xc5d9cc},{0x1e2621,0x181f1b,0x34473b}},
        {{0xf4efe6,0xe8e1d5,0xdbd0bd},{0x2a2620,0x221f1a,0x4a4235}}
    };
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    auto lexilla=LoadLibraryW(L"lexilla.dll");
    if(!lexilla) return 1;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexilla,"CreateLexer"));
    if(!createLexer) return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES}; InitCommonControlsEx(&cc);
    const auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-theme-presets-"+std::to_wstring(GetCurrentProcessId()));
    const auto root=base/L"notes";
    if(!std::filesystem::create_directories(root)) return 2;
    struct Cleanup {
        std::filesystem::path dir; HWND window{};
        ~Cleanup() {
            if(IsWindow(window)) DestroyWindow(window);
            std::error_code err; std::filesystem::remove_all(dir,err);
        }
    } cleanup{base};
    sessionPath=base/L"session.bin"; rootFolder=root.wstring();
    const auto note=root/L"Sample.md";
    std::ofstream(note)<< "# Heading\n\n> [[Other|Quoted link]]\n\n[[Other|Body link]] #test\n\n- [x] Checked\n\n~~~\ncode\n~~~\n";
    std::ofstream(root/L"Other.md")<<"A backlink to [[Sample]]\n";
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"Preset test",WS_OVERLAPPEDWINDOW,0,0,1050,730,nullptr,nullptr,instance,nullptr);
    cleanup.window=h;
    if(!h || !loadFile(note.wstring())) return 3;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    const auto deadline=GetTickCount64()+5000;
    while(!currentVaultIndex() && GetTickCount64()<deadline) {
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) if(msg.message!=WM_QUIT) DispatchMessageW(&msg);
        Sleep(10);
    }
    if(!currentVaultIndex()) return 4;
    toggleBacklinks(h);
    HWND backlink=GetDlgItem(h,ID_BACKLINK_LIST);
    showTagSearch(L"test");
    HWND tagWindow=FindWindowExW(nullptr,nullptr,L"NativeNotesTagSearch",nullptr);
    if(!backlink || SendMessageW(backlink,LB_GETCOUNT,0,0)<3 ||
       !tagWindow || SendMessageW(GetDlgItem(tagWindow,3002),LB_GETCOUNT,0,0)!=1) return 5;
    const auto edit=documents[active].edit;
    Contrast contrast;
    int distinctionFailures=0;
    for(int i=0;i<themePresetCount;++i) {
        const auto preset=static_cast<ThemePreset>(i);
        applyThemeSelection(h,preset,false);
        for(bool night:{false,true}) {
            if(night) SendMessageW(h,WM_COMMAND,ID_THEME,0);
            if(themePreset!=preset || dark!=night) return 6;
            const auto& p=themePalettes[i][night];
            for(int role=0;role<static_cast<int>(Tone::Count);++role)
                if(paletteTone(p,night,static_cast<Tone>(role))==CLR_INVALID) return 18;
            for(auto pair:{std::pair{Tone::NoteInk,Tone::NoteFill},std::pair{Tone::TipInk,Tone::TipFill},
                           std::pair{Tone::WarningInk,Tone::WarningFill}}) {
                const auto fill=paletteTone(p,night,pair.second);
                contrast.check(paletteTone(p,night,pair.first),fill);
                contrast.check(p.text,fill);
                contrast.check(p.documentLink,fill);
            }
            if(i && (p.body!=colorHex(expected[i-1][night][0]) || p.sidebar!=colorHex(expected[i-1][night][1]) ||
                     p.selection!=colorHex(expected[i-1][night][2]))) return 15;
            checkInk(contrast,p);
            const auto editorLink=static_cast<COLORREF>(sci(edit,SCI_STYLEGETFORE,markdownLinkStyle));
            const auto editorText=static_cast<COLORREF>(sci(edit,SCI_STYLEGETFORE,STYLE_DEFAULT));
            contrast.check(editorLink,p.body);
            contrast.check(editorLink,static_cast<COLORREF>(sci(edit,SCI_GETCARETLINEBACK)));
            if(!distinguishableLink(editorLink,editorText,"editor")) ++distinctionFailures;
            if(!distinguishableLink(p.documentLink,p.text,"reading")) ++distinctionFailures;
            RECT editArea{},panelArea{};
            GetClientRect(edit,&editArea); GetClientRect(backlink,&panelArea);
            {
                const auto technology=sci(edit,SCI_GETTECHNOLOGY);
                // The on-screen DirectWrite target isn't compatible with PrintWindow.
                // Keep the real editor and styles, but let DirectWrite draw into its DC.
                sci(edit,SCI_SETTECHNOLOGY,SC_TECHNOLOGY_DIRECTWRITEDC);
                ClientFrame editorFrame(edit);
                sci(edit,SCI_SETTECHNOLOGY,technology);
                ClientFrame frame(h);
                if(!editorFrame.pixel(edit,editArea.right-32,editArea.bottom-24,p.body,"editor") ||
                   !frame.pixel(backlink,15,panelArea.bottom-24,themeColor(Tone::Sidebar,night?RGB(31,31,31):RGB(245,245,245)),"backlinks") ||
                   !frame.pixel(sidebarToggle,4,4,themeColor(Tone::Surface,night?RGB(36,36,36):RGB(239,239,239)),"sidebar toggle")) return 7;
            }
            SendMessageW(h,WM_COMMAND,ID_READ,0);
            {
                ClientFrame frame(h);
                RECT area{}; GetClientRect(preview,&area);
                if(!frame.pixel(preview,area.right-32,area.bottom-24,p.body,"reading") ||
                   previewActions.size()<2) return 8;
                if(!frame.badgeFill(preview,tagBackground(night))) {
                    std::printf("Badge fill missing: theme %d dark=%d\n",i,night);
                    return 16;
                }
                for(const auto& action:previewActions)
                    if(action.wiki && !frame.linkInk(preview,action.range,p.documentLink)) {
                        std::printf("Preview link ink missing at %ld: theme %d dark=%d\n",action.range.cpMin,i,night);
                        return 9;
                    }
            }
            SendMessageW(h,WM_COMMAND,ID_READ,0);
            {
                ClientFrame frame(tagWindow);
                if(!frame.pixel(tagWindow,3,3,dialogBackground(night),"tag search")) return 10;
                for(int id:{3001,3002}) {
                    HWND list=GetDlgItem(tagWindow,id);
                    RECT row{},area{};
                    GetClientRect(list,&area);
                    if(SendMessageW(list,LB_GETITEMRECT,0,reinterpret_cast<LPARAM>(&row))==LB_ERR ||
                       !frame.pixel(list,area.right-8,(row.top+row.bottom)/2,dialogSelection(night),"tag search selection") ||
                       !frame.pixel(list,8,area.bottom-8,dialogInputBackground(night),"tag search list")) return 11;
                }
                if(!frame.pixel(GetDlgItem(tagWindow,3003),8,8,dialogButtonBackground(night),"tag search open button")) return 12;
            }
        }
    }
    themePreset=ThemePreset::Default; dark=false; loadSettings();
    if(themePreset!=ThemePreset::WarmSand || !dark) return 13;
    std::printf("12 themes x four client surfaces; contrast failures=%d/%d, lowest %.3f\n",
                contrast.failed,contrast.total,contrast.minimum);
    std::printf("Link distinction failures=%d/24\n",distinctionFailures);
    return contrast.failed || distinctionFailures?14:0;
}
